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


class Replay(unittest.TestCase):
    def setUp(self):
        for obj, key in [(server, '_read_api_token'),
                         (server.api, 'Api'),
                         (server.uci_wrapper, 'UciWrapper'),
                         (server.Server, '_start_hint_server')]:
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
            meta = server.vcore.metadata(dict(game='121', account='TeamEnigma1', time='2 | 5',
                players=dict(r='TeamEnigma1', b='OtherBot', y='Partner', g='Other'),
                clocks={'r': 120000}))
            self.bot._browser = (server.time.monotonic(), meta)
            self.send(poll())
            self.assertTrue(self.bot._has_engine_opponent)
            self.assertEqual(self.engine._num_threads, 3)
            self.assertFalse(self.bot._give_hint('OtherBot', '121')['ok'])
            self.send({'info': 'no game found'})
            self.send(poll(mine=False))
            meta['players']['b'] = 'Bob'
            self.bot._browser = (server.time.monotonic(), meta)
            self.send(poll())
            self.assertFalse(self.bot._has_engine_opponent)
            self.assertTrue(self.bot._give_hint('Bob', '121')['ok'])
            self.assertFalse(self.bot._give_hint('Bob', '122')['ok'])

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
            meta = server.vcore.metadata(dict(game='121', account='TeamEnigma1', time='2 | 5',
                players=dict(r='TeamEnigma1', b='Other', y='Partner', g='Someone'),
                clocks={'r': 120000}))
            self.bot._browser = (server.time.monotonic(), meta)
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

    def test_metadata(self):
        self.send(poll(mine=False))
        meta = server.vcore.metadata(dict(game='155', account='TeamEnigma1', time='2 | 5',
            players=dict(r='TeamEnigma1', b='Other', y='TeamEnigma1', g='Other'),
            clocks={'r': 120000}))
        self.bot._browser = (server.time.monotonic()-5, meta)
        self.send(poll(mine=False))
        self.assertFalse(self.bot._pgn4_info.players)
        self.bot._browser = (server.time.monotonic(), meta)
        self.send(poll())
        info = self.bot._pgn4_info
        self.assertEqual(info.game_number, '155')
        self.assertEqual(info.my_colors, ['r', 'y'])
        self.assertEqual(info.incr_time_ms, 5000)
        self.engine.new_game.assert_called_once()
        self.bot._browser = (server.time.monotonic(), dict(meta, game='156'))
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
