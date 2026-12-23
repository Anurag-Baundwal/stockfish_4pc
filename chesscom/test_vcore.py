"""Network-free regression tests. Run python chesscom/test_vcore.py."""
import sys
import unittest
from unittest.mock import patch

with patch.object(sys, 'argv', ['server.py']):
    import server
import uci_wrapper

START = "XXX:8:2yRNBKQBNRXXX/XXXPPPPPPPPXXX/XXX8XXX/:2:8bRP10:2:8gPR/NP10PN/BP10PB/QP10PK/KP10PQ/BP10PB/NP10PN/RP10PR/XXX8XXX/XXX:8:2rPPPPPPPPXXX/XXXRNBQKBNRXXX :r rKrQbKbQyKyQgKgQ - 0 1 - - prm/p11qrbn cpt/bg/ry/bg/ry"


def poll(fen=START, clock=119959, mine=True):
    return dict(format='vcore', fen=fen, clock=clock,
                info="it's your turn" if mine else "it's not your turn")


def game(gid=121, names=('TeamEnigma1', 'Other', 'Partner', 'Someone'),
         base=2, bonus=5, delay=False, fen=START):
    return dict(gameNr=gid, gameType='teams', fen=fen,
                players=[dict(username=n, playerId=i+1) for i, n in enumerate(names)],
                q=dict(timeControlInitial=base, increment=bonus, isDelay=delay))


class Replay(unittest.TestCase):
    def attach(self, record, age=0):
        meta = self.bot._watch.matching([record])
        self.bot._watch.snapshot = (server.time.monotonic()-age, meta)
        return meta

    def setUp(self):
        for obj, key in [(server, '_read_api_token'),
                         (server.api, 'Api'),
                         (server.uci_wrapper, 'UciWrapper')]:
            p = patch.object(obj, key)
            p.start()
            self.addCleanup(p.stop)
        options = patch.object(server.args, 'enable_tablebase', False)
        options.start()
        self.addCleanup(options.stop)
        self.bot = server.Server()
        self.engine = self.bot._uci
        self.api = self.bot._api
        self.engine.get_best_move.return_value = {'best_move': 'h2h3'}
        self.api.play.return_value = {'info': 'move played'}
        self.api.get_state.return_value = poll()
        self.send = self.bot._handle_stream_json

    def test_december_23(self):
        self.send({'info': 'no game found'})
        for clock in (119959, 119631, 119292):
            self.send(poll(clock=clock))
        self.api.play.assert_called_once_with('h2h3')
        self.engine.get_best_move.assert_called_once()
        self.engine.set_position.assert_called_once_with(uci_wrapper.START_FEN_NEW)


    def test_resource_detection_and_hints(self):
        with patch.object(server.args, 'hints', True), patch.object(server.args, 'ponder', True), \
                patch.object(server, '_get_physical_cores', return_value=4):
            self.send(poll(mine=False))
            self.attach(game(names=('TeamEnigma1', 'OtherBot', 'Partner', 'Other')))
            self.send(poll())
            self.assertTrue(self.bot._has_engine_opponent)
            self.assertEqual(self.engine._num_threads, 3)
            self.assertFalse(self.bot._give_hint('OtherBot', '121')['ok'])
            self.send({'info': 'no game found'})
            self.send(poll(mine=False))
            self.attach(game(122, names=('TeamEnigma1', 'Bob', 'Partner', 'Other')))
            self.send(poll())
            self.assertFalse(self.bot._has_engine_opponent)
            self.assertTrue(self.bot._give_hint('Bob', '122')['ok'])
            self.assertFalse(self.bot._give_hint('Bob', '121')['ok'])

    def test_arrows_and_fixed_nodes(self):
        with patch.object(server.args, 'arrows', True), patch.object(server.args, 'fixed_nodes', 500), \
                patch.object(self.bot, '_calibrate_board') as calibrate:
            self.api.get_state.return_value = poll(LINE[-1])
            self.send(poll(LINE[-1]))
            calibrate.assert_called_once_with(server.vcore.decode(LINE[-1]).fen)
            self.assertEqual(self.engine.get_best_move.call_args.kwargs['nodes'], 500)

    def test_odds_require_known_players(self):
        with patch.object(server.args, 'odds', True):
            self.send(poll(mine=False))
            self.assertFalse(self.bot._odds_mode_active)
            self.attach(game())
            self.send(poll())
            self.assertTrue(self.bot._odds_mode_active)


    def test_book(self):
        server.args.enable_tablebase = True
        self.send(poll())
        self.api.play.assert_called_once_with('h2h3')
        self.engine.get_best_move.assert_not_called()

    def test_end_then_identical_opening(self):
        for _ in range(2):
            self.send(poll())
            self.send({'info': 'no game found'})
        self.assertEqual(self.engine.new_game.call_count, 2)
        self.assertEqual(self.api.play.call_count, 2)

    def test_changed_game_id(self):
        self.api.get_state.return_value = dict(poll(), gameId=22)
        self.send(dict(poll(), gameId=21))
        self.api.play.assert_not_called()
        self.send(dict(poll(), gameId=22))
        self.api.play.assert_called_once()
        self.assertEqual(self.engine.new_game.call_count, 2)

    def test_stale_search(self):
        self.api.get_state.return_value = {'info': 'no game found'}
        self.send(poll())
        self.api.play.assert_not_called()
        self.assertIsNone(self.bot._vpos)

    def test_off_turn(self):
        self.send(poll(mine=False))
        self.send(poll(START.replace(':r ', ':byg '), mine=False))
        self.send(poll(START.replace(':r ', ':byg ')))
        self.api.play.assert_not_called()
        self.engine.get_best_move.assert_not_called()

    def test_rejection_and_timeout(self):
        self.api.play.side_effect = [server.api.requests.Timeout(), {'error': 'illegal move'}]
        with patch.object(server.time, 'monotonic') as now:
            for now.return_value in (0, 0.5, 2, 4, 7):
                self.send(poll())
        self.assertEqual(self.api.play.call_count, 2)
        self.assertEqual(self.api.get_state.call_count, 2)

    def test_missing_clock(self):
        state = poll()
        del state['clock']
        self.send(state)
        self.assertLessEqual(self.engine.get_best_move.call_args.kwargs['movetime_ms'], 100)

    def test_seats_and_history(self):
        for seats in ('r', 'b', 'y', 'g', 'ry', 'bg'):
            for i, raw in enumerate(LINE):
                color = 'rbyg'[i % 4]
                mine = color in seats
                self.api.get_state.return_value = poll(raw)
                self.api.play.reset_mock()
                self.send(poll(raw, mine=mine))
                self.send(poll(raw, mine=mine))
                self.assertEqual(self.api.play.call_count, int(mine))
                self.assertEqual(self.bot._pgn4_info.played_n_moves, i)
            self.assertEqual(self.bot._moves, ['h2h3', 'b7d7', 'g13g12', 'm8k8'])
            self.assertEqual(self.bot._pgn4_info.is_self_partner, len(seats) == 2)
            self.send({'info': 'game over'})

    def test_skip_history(self):
        self.send(poll(mine=False))
        self.send(poll(LINE[2], mine=False))
        self.assertEqual(self.bot._moves, [])
        self.assertIsNone(self.bot._pgn4_info.last_move)

    def test_legacy(self):
        self.send({'fen4': '4PC', 'pgn4': '[GameNr "123"]\n[TimeControl "2+5"]\n[Red "TeamEnigma1"]\n\n'})
        self.api.play.assert_called_once_with('h2h3')
        self.api.get_state.assert_not_called()

    def test_exact_clock_controls(self):
        for gid, base, bonus in [(145137308, 2, 5), (145178157, 0.1, 5), (145203655, 2, 10)]:
            self.attach(game(gid, base=base, bonus=bonus, fen=LINE[4]))
            self.api.get_state.return_value = poll(LINE[4])
            self.send(poll(LINE[4]))
            self.assertEqual(self.bot._pgn4_info.base_time_ms, round(base*60000))
            self.assertEqual(self.bot._pgn4_info.incr_time_ms, bonus*1000)
            self.assertEqual(self.engine.get_best_move.call_args.kwargs['inc_ms'], bonus*850)
            self.send({'info': 'no game found'})

    def test_missing_cookies_does_not_start_network(self):
        with patch.object(server.variants_watch.Path, 'is_file', return_value=False), \
                patch.object(server.threading, 'Thread') as thread:
            self.bot._watch.start()
            thread.assert_not_called()

    def test_no_websocket_authorization(self):
        self.attach(game())
        self.send(poll(mine=False))
        self.api.play.assert_not_called()
        self.assertIsNone(self.bot._roster)

    def test_delay_is_not_increment(self):
        self.attach(game(delay=True))
        self.send(poll())
        self.assertEqual(self.bot._pgn4_info.incr_time_ms, 0)
        self.assertEqual(self.bot._pgn4_info.delay_time_ms, 5000)

    def test_wrong_game(self):
        self.attach(game(fen=LINE[3]))
        self.send(poll())
        self.assertIsNone(self.bot._roster)
        self.send({'info': 'no game found'})
        self.attach(game())
        self.api.get_state.return_value = dict(poll(), gameId=999)
        self.send(dict(poll(), gameId=999))
        self.assertIsNone(self.bot._roster)

    def test_unlisted_or_ambiguous(self):
        match = self.bot._watch.matching
        self.assertIsNone(match([game(121), game(122)]))
        self.assertIsNone(match([game(names=('TeamEnigma12','Bob','Partner','Other'))]))
        self.assertIsNone(match([{}, None, dict(game(), gameOver=True)]))
        self.assertIsNone(match([dict(game(), q={'timeControlInitial': 2})]))
        self.assertIsNone(match([dict(game(), gameType='singles')]))

    def test_chat_identity_and_deduplication(self):
        watch = self.bot._watch
        watch.hints = True
        meta = self.attach(game())
        self.send(poll())
        event = dict(gameNr=121, playerId=2, username='Other', time=123, message='!hint')
        watch.chat(dict(event, gameNr=122), meta)
        watch.chat(dict(event, playerId=3), meta)
        watch.chat(event, meta)
        watch.chat(event, meta)
        self.assertEqual(self.bot._hint_events.get_nowait(), ('Other', '121'))
        self.assertTrue(self.bot._hint_events.empty())

    def test_estimate_and_exact_override(self):
        # Red and Yellow clocks are independent. The same-seat gains are
        # 4860 ms and 4790 ms. The preflight readings differ from turn start.
        for raw, first, last in [(LINE[0], 120000, 110000), (LINE[2], 120000, 118000),
                                  (LINE[4], 114860, 110000), (LINE[2], 122790, 119000)]:
            self.api.get_state.return_value = poll(raw, last)
            self.send(poll(raw, first))
        self.assertEqual(self.bot._pgn4_info.incr_time_ms, 5000)
        self.assertEqual(self.engine.get_best_move.call_args.kwargs['inc_ms'], 4250)
        self.attach(game(155, ('TeamEnigma1', 'Other')*2, bonus=10, fen=LINE[4]))
        self.api.get_state.return_value = poll(LINE[4])
        self.send(poll(LINE[4]))
        self.assertEqual(self.engine.get_best_move.call_args.kwargs['inc_ms'], 8500)
        self.send({'info': 'no game found'})
        self.api.get_state.return_value = poll()
        self.send(poll())
        self.assertIsNone(self.bot._estimate.ms)
        self.assertEqual(self.bot._pgn4_info.incr_time_ms, 0)

    def test_no_bonus_or_spurious_gain(self):
        est = server.vcore.IncrementEstimate()
        for value in [50100, 39800, 39900]:
            est.played('r', 40000)
            est.observe('r', value)
        self.assertEqual(est.ms, 0)
        est.observe('r', 50000)
        self.assertEqual(len(est.samples), 3)

    def test_unconfirmed_submission_is_not_a_sample(self):
        self.api.play.return_value = {'error': 'rejected'}
        self.send(poll())
        self.assertFalse(self.bot._estimate.before)


    def test_metadata(self):
        self.send(poll(mine=False))
        meta = self.attach(game(155, ('TeamEnigma1', 'Other')*2), age=30)
        self.send(poll(mine=False))
        self.assertFalse(self.bot._pgn4_info.players)
        self.bot._watch.snapshot = (server.time.monotonic(), meta)
        self.send(poll())
        info = self.bot._pgn4_info
        self.assertEqual(info.game_number, '155')
        self.assertEqual(info.my_colors, ['r', 'y'])
        self.assertEqual(info.incr_time_ms, 5000)
        self.engine.new_game.assert_called_once()
        self.bot._watch.snapshot = (server.time.monotonic(), dict(meta, game='156'))
        self.send(poll(LINE[1], mine=False))
        self.assertEqual(self.bot._pgn4_info.game_number, '155')

    def test_no_retries_on_play(self):
        from api import MAIN_SERVER_URL
        client = RealApi(MAIN_SERVER_URL, 'offline')
        self.assertEqual(client.session.get_adapter(MAIN_SERVER_URL+'?token=offline&play=h2h3').max_retries.total, 0)
        self.assertEqual(client.session.get_adapter(MAIN_SERVER_URL+'?token=offline').max_retries.total, 5)
        client.session.close()


RealApi = server.api.Api
# Opening sequence from the migration report. Only the start is a raw bot poll.
LINE = [START]
for old, new, turn, ep in [
    ('XXX8XXX/XXX:8:2rPPPPPPPP', 'XXX4:rP3XXX/XXX:8:2rPPPP1PPP', 'b', '-'),
    ('KP10PQ', 'K2:bP8PQ', 'y', 'c7'),
    ('XXXPPPPPPPPXXX/XXX8XXX', 'XXXPPP1PPPPXXX/XXX3:yP4XXX', 'g', 'c7'),
    ('QP10PK', 'QP8:gP2K', 'r', 'c7d7r:l8'),
]:
    fields = LINE[-1].split()
    fields[0] = fields[0].replace(old, new)
    fields[1], fields[3], fields[5] = ':' + turn, ep, '2' if turn == 'r' else '1'
    LINE.append(' '.join(fields))


class Formats(unittest.TestCase):
    def test_ep(self):
        self.assertIn("{'enPassant':('','c7:d7','','l8:k8')}", server.vcore.decode(LINE[-1]).fen)

    def test_invalid(self):
        for raw in (START.replace('XXX', 'XX'), START.replace('p11qrbn', 'p8d'),
                    START.replace(' - 0', ' z1 0'), START.replace('K', 'P')):
            with self.assertRaises(ValueError):
                server.vcore.decode(raw)

    def test_castling(self):
        fen = server.vcore.decode(START.replace('rK', '').replace('gQ ', ' ')).fen
        self.assertIn('-0,1,1,1-1,1,1,0-', fen)

    def test_moves(self):
        for move, expected in [('h1j1','h1j1'), ('h10h11q','h10-h11=Q'), ('g1m7','g1m7')]:
            self.assertEqual(server._format_move_for_api(move), expected)


if __name__ == '__main__':
    unittest.main()
