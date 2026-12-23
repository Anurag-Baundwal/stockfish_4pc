"""Optional read-only Chess.com Variants spectator. Only /bot may play a move.

Watch needs a signed-in Chess.com session separate from the bot API key.
Use --watch-cookies PATH or CHESSCOM_COOKIES for a trusted local Selenium
cookie list from 4pc-pgn-scraper. Never commit or share that file. A sibling
repos7 checkout is detected automatically on the development machine.
Use --watch-account NAME for the exact playing account, not the spectator.
Without cookies, with --no-watch, or for unlisted games the bot estimates
the increment independently. No browser, helper script or local server runs.
"""
import asyncio
import json
import os
from pathlib import Path
import pickle
import random
import re
import threading
import time

import requests

ORIGIN = 'https://www.chess.com'
URL = 'wss://variants.gcp-prod.chess.com/'
COLORS = 'rbyg'
REPO = Path(__file__).resolve().parent.parent
DEFAULT_COOKIES = REPO.parent.parent / 'repos7' / '4pc-pgn-scraper' / 'chess_cookies.pkl'


class CookieList(pickle.Unpickler):
    """The scraper saves a list of simple dictionaries. Never load executable globals."""
    def find_class(self, module, name):
        raise pickle.UnpicklingError('Expected plain cookie data')


def login(path):
    # Let Chess.com refresh the session in memory. Never modify the scraper's file.
    with open(path, 'rb') as f:
        cookies = CookieList(f).load()
    with requests.Session() as session:
        session.headers['User-Agent'] = 'Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/154.0.0.0 Safari/537.36'
        for c in cookies:
            domain = c.get('domain', '').lstrip('.')
            if domain in ('chess.com', 'www.chess.com', 'variants.gcp-prod.chess.com'):
                session.cookies.set(c['name'], c['value'], domain=c['domain'], path=c.get('path', '/'))
        page = session.get(ORIGIN + '/variants', timeout=12, allow_redirects=False)
        page.raise_for_status()
        for m in re.finditer(r'\bcontext\s*=\s*\{', page.text):
            try:
                user = json.JSONDecoder().raw_decode(page.text, m.end()-1)[0].get('user')
            except (ValueError, AttributeError):
                continue
            if user and user.get('id'):
                header = '; '.join(f'{c.name}={c.value}' for c in session.cookies
                                   if c.domain.lstrip('.') in ('chess.com', 'variants.gcp-prod.chess.com'))
                return user, header, session.headers['User-Agent']
    raise ValueError('No signed-in Chess.com session')


def metadata(game, account):
    """Read a four-seat Teams record. Watch uses minutes for base, seconds for bonus."""
    q = game['q']
    seats = game['players']
    if game.get('gameOver') or game.get('gameType') != 'teams' or len(seats) != 4:
        return None
    names = {c: p.get('username', '') if p else '' for c, p in zip(COLORS, seats)}
    if (q.get('ruleVariants') or {}).get('selfPartner'):
        names['y'] = names['y'] or names['r']
        names['g'] = names['g'] or names['b']
    if not all(isinstance(n, str) and n for n in names.values()):
        return None
    colors = [c for c in COLORS if names[c].casefold() == account.casefold()]
    if not colors or (len(colors) > 1 and ''.join(colors) not in ('ry', 'bg')):
        return None
    game_id = str(game['gameNr'])
    if not re.fullmatch(r'[0-9]{1,16}', game_id):
        return None
    base, bonus = float(q['timeControlInitial']), float(q['increment'])
    if not (0 < base <= 1440 and 0 <= bonus <= 3600):
        return None
    delay = q.get('isDelay') not in (None, False, '0', 'false', '')
    ms = round(bonus * 1000)
    return dict(game=game_id, players=names, colors=colors, base=round(base*60000),
                inc=0 if delay else ms, delay=ms if delay else 0,
                time=f'{base*60:g}+{bonus:g}{"D" if delay else ""} (seconds)',
                fen=game.get('fen'), ids={p.get('playerId'): p.get('username') for p in seats
                                          if p and p.get('playerId')})


class Watch:
    def __init__(self, account, cookies=None, hints=False):
        self.account = account
        self.cookies = cookies or os.environ.get('CHESSCOM_COOKIES') or DEFAULT_COOKIES
        self.hints = hints
        self.snapshot = None
        self.active = False
        self.retired = None
        self._seen = set()
        self.on_hint = None

    def start(self):
        if not Path(self.cookies).is_file():
            print('[Watch] No cookie file. Set CHESSCOM_COOKIES or --watch-cookies. Using clock-based increment estimation.')
            return
        threading.Thread(target=self._run, name='variants-watch', daemon=True).start()

    def _run(self):
        try:
            from websockets.asyncio.client import connect
        except ImportError:
            print('[Watch] Install websockets>=15 for time controls. Using clock-based increment estimation.')
            return
        while True:
            try:
                asyncio.run(self.listen(connect))
            except Exception as exc:
                # Connection errors can contain HTTP headers. Do not print these.
                print(f'[Watch] {type(exc).__name__}. Check the scraper session. Retrying in 30s.')
            finally:
                self.snapshot = None
            time.sleep(30)

    def matching(self, games):
        found = {}
        for game in games:
            try:
                meta = metadata(game, self.account)
            except (KeyError, ValueError, TypeError, AttributeError, OverflowError):
                continue
            if meta and meta['game'] != self.retired:
                found[meta['game']] = meta
        return next(iter(found.values())) if len(found) == 1 else None

    def chat(self, event, meta):
        if not self.hints or not self.on_hint or not self.active or not meta:
            return
        if str(event.get('gameNr')) != meta['game'] or str(event.get('message')).strip().lower() != '!hint':
            return
        player = meta['ids'].get(event.get('playerId'))
        if not player or player != event.get('username') or not event.get('time'):
            return
        key = (meta['game'], player, event['time'])
        if key not in self._seen:
            self._seen.add(key)
            self.on_hint(player, meta['game'])

    async def listen(self, connect):
        user, cookie, agent = login(self.cookies)
        uid = user['id']
        wid = f'{uid}_{random.randrange(100000)}'
        async with connect(URL, origin=ORIGIN, additional_headers={'Cookie': cookie},
                           user_agent_header=agent, max_size=16*1024*1024,
                           open_timeout=12, close_timeout=2) as ws:
            async def send(action, data):
                await ws.send(json.dumps(dict(action=action, data=data, windowId=wid)))

            await send('connect-user', dict(id=uid, username=user['username'],
                                            windowId=wid, clientVersion='0.0.176'))
            ready = False
            current = joined = None
            last_request = time.monotonic()
            while True:
                now = time.monotonic()
                if not ready and now-last_request > 15:
                    raise TimeoutError('login')
                if ready:
                    target = current['game'] if (self.active and current and
                              current['game'] != self.retired) else None
                    if joined != target:
                        if joined:
                            await send('game', dict(gameNr=int(joined), action='exit'))
                        joined = target
                        if joined:
                            self._seen = {event for event in self._seen if event[0] == joined}
                            await send('game', dict(gameNr=int(joined), action='join'))
                    if self.active and not joined and now-last_request > 5:
                        await send('subscribe-watch', 'all')
                        last_request = now
                try:
                    msg = json.loads(await asyncio.wait_for(ws.recv(), 0.4))
                except asyncio.TimeoutError:
                    continue
                key, data = msg.get('mutation'), msg.get('data')
                if key in ('reload_page', 'reload_window'):
                    raise ConnectionError('Server requested reconnect')
                if key == 'ping':
                    await send('pong', dict(timestamp=data, playerId=uid))
                elif key == 'user_connected':
                    ready = True
                    await send('subscribe-watch', 'all')
                    print(f'[Watch] Connected. Looking for {self.account}.')
                elif key in ('watch_games', 'watch_game'):
                    games = data if key == 'watch_games' else [data]
                    candidate = self.matching(games)
                    if not joined and (candidate or key == 'watch_games'):
                        current = candidate
                        self.snapshot = (time.monotonic(), current) if current else None
                elif joined and key in ('live_game', 'update_live_game', 'archive_game', 'chat_message'):
                    if isinstance(data, str):
                        data = json.loads(data)
                    if str(data.get('gameNr')) != joined:
                        continue
                    if key == 'chat_message':
                        self.chat(data, current)
                    elif key == 'archive_game' or data.get('gameOver'):
                        current = self.snapshot = None
                    else:
                        if key == 'live_game':
                            current = self.matching([data])
                        elif current:
                            fen = data.get('fen') or (data.get('movePlayed') or {}).get('fen')
                            if not fen:
                                continue
                            current = dict(current, fen=fen)
                        self.snapshot = (time.monotonic(), current) if current else None
