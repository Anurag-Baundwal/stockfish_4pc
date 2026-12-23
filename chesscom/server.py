# v27.8
# New in v27.8:
# - --hints true: human opponents get engine hints when they type !hint in chat (--hints_per_game, default 3),
#   and a greeting at the start of each game that tells them so. The bot API stream has no chat, so the
#   enigma-host userscript in the bot's browser forwards each !hint to a small local HTTP endpoint
#   (--hint_port, default 8790). A hint is the first move of the ponder search on the opponent's position,
#   sent as soon as it is their turn (a !hint asked earlier waits for it). Off against engine opponents.
#
# Previous in v27.7:
# - When the arrows change, only the changed ones are drawn: a stale arrow is removed by drawing it again
#   the same way (same direction), as chess.com toggles it, instead of clearing the board and redrawing
#   all of them (arrows.py marks / mark_toggles). The board is still cleared first after a calibration,
#   when what's on screen isn't known, or when none of the new arrows is drawn already (needs_clear).
# - Arrows on every turn: the ponder search restarts on each other player's move, on the real position, so
#   the arrows show the line of whoever is to move. Moves don't clear the arrows (chess.com keeps them),
#   and neither does our own move any more.
# - A thinking break at the start of each search: arrows wait for 20% of the move's estimated time, at most
#   2.5 s (uci_wrapper's arrow_delay_ms), then follow every PV; the depth 16 gate is gone.
# - Faster drawing: pyautogui.PAUSE 0.01 s instead of its default 0.1 s after every mouse call.
#
# Previous in v27.6:
# - On each of its turns the server checks the calibration against the kings on screen (BoardLocator.verify),
#   before drawing that turn's first arrows, and recalibrates when they aren't where the grid puts them.
#   A calibration taken as a new game was found could see the previous game's board, still turned to the
#   bot's old seat, and drew the whole game's arrows turned by 90 degrees.
#
# Previous in v27.5:
# - Ponder searches draw arrows too (uci_wrapper.ponder's pv_callback).
# - Pushing the mouse into a screen corner stops the arrows for the rest of the run, giving the mouse back:
#   pyautogui's fail-safe on all four corners (it was off), checked before each window switch.
#
# Previous in v27.4:
# - --four_arrows draws one arrow for each player instead of only the best move, and the best move gets
#   lichess-style manoeuvre arrows (the same piece's next moves while the chain lasts); see arrows.py.
#   Arrows are redrawn only when the set changes.
# - Calibration uses the kings' squares in the current FEN, not their start squares, so a server started
#   mid-game can draw arrows; board_locator rejects a grid that isn't axis-aligned with square cells.
#
# Previous in v27.3:
# - Moved into chesscom/. Engine binaries are found in the repo root; API keys, server_dump.txt and
#   assets/kings live next to this script. Works from any working directory.
#
# Previous in v27.2:
# - Defers GUI arrow and Windows OS dependencies to load conditionally only when arrow flags are set.
# - Gracefully disables arrow drawing if required dependencies are missing (enables headless/Android support).
#
# Previous in v27.1:
# - Bypasses fixed movetime & fixed nodes against engine opponents to use full dynamic clock.
# - Dynamically scales max depth (up to 245) against engine opponents.
#

"""Server for playing on chess.com."""

import api
import vcore
from arrows import pv_arrows, marks, mark_toggles, needs_clear
import argparse
import json
import os
import re
import subprocess
import tablebase
import time
import math
import uci_wrapper
import threading

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))  # chesscom/: API keys, log, assets

# --- HARDWARE DETECTION HELPER ---
_CACHED_PHYSICAL_CORES = None

def _get_physical_cores() -> int:
    """Detects and returns the number of physical CPU cores (ignoring hyperthreading/SMT)."""
    global _CACHED_PHYSICAL_CORES
    if _CACHED_PHYSICAL_CORES is not None:
        return _CACHED_PHYSICAL_CORES

    # 1. Try psutil if installed
    try:
        import psutil
        cores = psutil.cpu_count(logical=False)
        if cores and cores > 0:
            _CACHED_PHYSICAL_CORES = cores
            return _CACHED_PHYSICAL_CORES
    except Exception:
        pass

    # 2. Windows fallback via PowerShell or WMIC
    if os.name == 'nt':
        try:
            cmd = 'powershell -NoProfile -Command "(Get-CimInstance Win32_Processor).NumberOfCores"'
            output = subprocess.check_output(cmd, shell=True, text=True, stderr=subprocess.DEVNULL).strip()
            cores = [int(s) for s in output.split() if s.isdigit()]
            if cores:
                _CACHED_PHYSICAL_CORES = sum(cores)
                return _CACHED_PHYSICAL_CORES
        except Exception:
            pass

        try:
            output = subprocess.check_output(['wmic', 'cpu', 'get', 'NumberOfCores'], text=True, stderr=subprocess.DEVNULL)
            cores = [int(s) for s in output.split() if s.isdigit()]
            if cores:
                _CACHED_PHYSICAL_CORES = sum(cores)
                return _CACHED_PHYSICAL_CORES
        except Exception:
            pass

    # 3. Last-resort fallback to logical count
    logical = os.cpu_count() or 4
    _CACHED_PHYSICAL_CORES = max(1, logical)
    return _CACHED_PHYSICAL_CORES
# ---------------------------------

parser = argparse.ArgumentParser(
    prog='Server',
    description='Interacts with chess.com')
def parse_bool(x):
  return x.lower() in ['true', 't', '1']
parser.add_argument('-prod', '--prod', type=parse_bool, required=False,
    default=True)
parser.add_argument('-num_threads', '--num_threads', type=int, required=False,
    default=8)
parser.add_argument('-hash_mb', '--hash_mb', type=int, required=False,
    default=1024)
parser.add_argument('-max_depth', '--max_depth', type=int, required=False,
    default=245)

# --- ARROW ARGS ---
parser.add_argument('-arrows', '--arrows', action='store_true',
    help="Enable drawing PV arrows on the board during search.")
parser.add_argument('-four_arrows', '--four_arrows', action='store_true',
    help="Draw one arrow for each player instead of only the best move (implies --arrows).")
parser.add_argument('-window_title', '--window_title', type=str, required=False,
    default="Bot-1")
parser.add_argument('-king_path', '--king_path', type=str, required=False,
    default=os.path.join(SCRIPT_DIR, "assets", "kings"))
parser.add_argument('-setup', '--setup', type=str, required=False,
    default="modern")
parser.add_argument('-flip_perspective', '--flip_perspective', action='store_true',
    help="Flip the board perspective 180 degrees for coordinate mapping.")
# --------------------------------------

parser.add_argument(
    '-asymmetric_eval', '--asymmetric_eval', type=parse_bool, required=False,
    default=False)
parser.add_argument(
    '-chat_eval', '--chat_eval', type=parse_bool, required=False,
    default=False)
parser.add_argument(
    '-enable_tablebase', '--enable_tablebase', type=parse_bool, required=False,
    default=True)
parser.add_argument(
    '-ponder', '--ponder', type=parse_bool, required=False,
    default=False)
parser.add_argument(
    '-play_fast', '--play_fast', type=parse_bool, required=False,
    default=False)
parser.add_argument(
    '-exe', '--exe', '-exe_path', '--exe_path', type=str, required=False,
    default=None, help="Path to engine executable.")
parser.add_argument(
    '-odds', '--odds', type=parse_bool, nargs='?', const=True, default=False,
    help="Give odds to humans by intelligently blundering pieces until the target eval is reached.")
parser.add_argument(
    '-fixed_movetime', '--fixed_movetime', type=int, required=False,
    default=0, help="Fixed time per move in milliseconds (0 = disabled). Overrides dynamic time management.")
parser.add_argument(
    '-fixed_nodes', '--fixed_nodes', type=int, required=False,
    default=0, help="Fixed nodes per move (0 = disabled). Overrides dynamic time management.")
parser.add_argument(
    '-hints', '--hints', type=parse_bool, required=False,
    default=False, help="Give human opponents engine hints when they type !hint (needs --ponder true).")
parser.add_argument(
    '-hints_per_game', '--hints_per_game', type=int, required=False,
    default=3, help="Hints each opponent may ask for in one game.")
parser.add_argument(
    '-hint_port', '--hint_port', type=int, required=False,
    default=8790, help="Local port the browser userscript sends !hint requests to.")
args = parser.parse_args()

# If perspective is flipped or four arrows are asked for, treat arrows as enabled
if args.flip_perspective or args.four_arrows:
    args.arrows = True

# --- CONDITIONAL GUI ARROWS IMPORTS ---
if args.arrows:
    try:
        import pyautogui
        import win32gui
        import win32con
        import win32process
        import win32api
        from board_locator import BoardLocator, enable_corner_failsafe, mouse_in_corner
        # Pushing the mouse into a screen corner stops the arrows (see Server._stop_arrows)
        enable_corner_failsafe()
        # pyautogui waits 0.1 s after every mouse call by default, 0.3 s for each arrow and its circle
        pyautogui.PAUSE = 0.01
    except Exception as e:
        print(f"[ARROWS] Warning: Missing GUI dependencies ({e}). Disabling arrows.")
        args.arrows = False
# --------------------------------------

_USE_PROD_SERVER = args.prod
_BOT_NAME = 'TeamEnigma'
_BOT_VERSION = 'v0.0.0'
if _USE_PROD_SERVER:
  _API_KEY_FILENAME = os.path.join(SCRIPT_DIR, 'api_key_prod.txt')
  _SERVER_URL = api.MAIN_SERVER_URL
else:
  _API_KEY_FILENAME = os.path.join(SCRIPT_DIR, 'api_key_test.txt')
  _SERVER_URL = api.TEST_SERVER_URL

# --- WINDOW SWITCHING UTILITIES ---
class WindowFinder:
    def __init__(self, partial_title: str):
        self._hwnd = 0
        self.partial_title = partial_title.lower()

    def callback(self, hwnd, extra):
        if win32gui.IsWindowVisible(hwnd):
            window_title = win32gui.GetWindowText(hwnd).lower()
            if self.partial_title in window_title:
                self._hwnd = hwnd
    @property
    def hwnd(self):
        return self._hwnd

def switch_to_window_robust(partial_title: str) -> bool:
    if not args.arrows:
        return False
    try:
        finder = WindowFinder(partial_title)
        win32gui.EnumWindows(finder.callback, None)
        hwnd = finder.hwnd
        if hwnd == 0: return False

        fg_hwnd = win32gui.GetForegroundWindow()
        if fg_hwnd == hwnd: return True

        fg_tid, _ = win32process.GetWindowThreadProcessId(fg_hwnd)
        current_tid = win32api.GetCurrentThreadId()
        win32process.AttachThreadInput(current_tid, fg_tid, True)

        if win32gui.IsIconic(hwnd):
            win32gui.ShowWindow(hwnd, win32con.SW_RESTORE)
        win32gui.BringWindowToTop(hwnd)
        win32gui.SetForegroundWindow(hwnd)

        win32process.AttachThreadInput(current_tid, fg_tid, False)
        time.sleep(0.05)
        return win32gui.GetForegroundWindow() == hwnd
    except Exception:
        return False
# -----------------------------------------

def _read_api_token(filepath: str) -> str:
  with open(filepath) as f:
    return f.read().strip()

def _king_squares_from_fen(fen: str):
  """
  The (col, row) each king stands on, e.g. {'R': (7, 0), ...}, read from a FEN4's board (its last
  '-' field: 14 rows from rank 14 down, tokens like 'rK', 'x' or a count of empty squares). Kings out of
  the game ('dyK', drawn grey) are left out. Returns None for anything else ('4PC' shortcuts).
  """
  rows = fen.replace('\n', '').split('-')[-1].split('/')
  if len(rows) != 14:
    return None
  kings = {}
  for i, row in enumerate(rows):
    col = 0
    for token in row.split(','):
      if token.isdigit():
        col += int(token)
        continue
      if len(token) == 2 and token[1] == 'K' and token[0] in 'rbyg':
        kings[token[0].upper()] = (col, 13 - i)
      col += 1
  return kings

def _piece_at(fen: str, square: str):
  """The piece letter ('N', 'P', ...) on a square like 'j1' in a FEN4's board, or None."""
  m = re.fullmatch(r'([a-n])(\d+)', square)
  rows = fen.replace('\n', '').split('-')[-1].split('/')
  if not m or len(rows) != 14:
    return None
  want_col, want_row = ord(m.group(1)) - ord('a'), 14 - int(m.group(2))
  if not 0 <= want_row < 14:
    return None
  col = 0
  for token in rows[want_row].split(','):
    if token.isdigit():
      col += int(token)
      continue
    if col == want_col:
      return token[-1] if len(token) >= 2 and token[-2] in 'rbyg' else None
    col += 1
  return None

def _standardize_move(pgn_move: str, color: str = 'r', is_classic: bool = False) -> str:
    """
    Converts PGN4 moves like 'b6xBc7', 'h2-h3', 'h10-h11=Q', or 'O-O'
    into standard UCI strings like 'b6c7', 'h2h3', 'h10h11q', 'h1j1'
    to match Stockfish 4PC's internal move format.
    """
    move = pgn_move.replace('+', '').replace('#', '').strip()
    
    if move == 'O-O':
        if color == 'r': return 'h1j1'
        if color == 'y': return 'g14e14'
        if color == 'b': return 'a8a10' if is_classic else 'a7a5'
        if color == 'g': return 'n7n5' if is_classic else 'n8n10'
    elif move == 'O-O-O':
        if color == 'r': return 'h1f1'
        if color == 'y': return 'g14i14'
        if color == 'b': return 'a8a6' if is_classic else 'a7a9'
        if color == 'g': return 'n7n9' if is_classic else 'n8n6'

    # Extract coordinates
    squares = re.findall(r'[a-n]\d+', move.lower())
    if len(squares) >= 2:
        uci = squares[0] + squares[1]
        
        # Parse promotions
        if '=' in move:
            promo = move.split('=')[1][0].lower()
            uci += promo
        elif len(move) > 0 and move[-1] in 'QRBNqrbn':
            uci += move[-1].lower()
            
        return uci
    return pgn_move

def _format_move_for_api(move: str) -> str:
    """
    Converts engine UCI promotion strings (e.g., 'f10f11q')
    into Chess.com 4PC API format (e.g., 'f10-f11=Q').
    """
    if not move:
        return move

    squares = re.findall(r'[a-n]\d+', move.lower())
    if len(squares) >= 2:
        from_sq, to_sq = squares[0], squares[1]
        
        # Check if there is a promotion character at the end (q, r, b, n)
        if len(move) > len(from_sq) + len(to_sq):
            promo_char = move[-1].upper()
            return f"{from_sq}-{to_sq}={promo_char}"

    return move

class Pgn4Info:
  def __init__(self, base_time_ms: int, incr_time_ms: int, delay_time_ms: int,
      last_move: str | None, team: str, played_n_moves: int,
      game_number: str, my_colors: list, is_self_partner: bool,
      time_control_str: str, players: dict, start_color: str = 'r',
      last_raw_move: str | None = None):
    self.base_time_ms = base_time_ms
    self.incr_time_ms = incr_time_ms
    self.delay_time_ms = delay_time_ms
    self.last_move = last_move
    self.team = team
    self.played_n_moves = played_n_moves
    self.game_number = game_number
    self.my_colors = my_colors
    self.is_self_partner = is_self_partner
    self.time_control_str = time_control_str
    self.players = players
    self.start_color = start_color
    self.last_raw_move = last_raw_move or last_move

  @classmethod
  def FromString(cls, pgn4: str):
    m = re.search('TimeControl "(.*?)\\+(.*?)"', pgn4)
    if not m:
      return None
    time_control_str = f"{m.group(1)}+{m.group(2)}"
    
    base_time_mins = float(m.group(1))
    extra_time_secs = m.group(2)
    delay_time_secs = 0
    incr_time_secs = 0
    if extra_time_secs.endswith('D'):
      delay_time_secs = float(extra_time_secs[:-1])
    else:
      incr_time_secs = float(extra_time_secs)

    base_time_ms = int(base_time_mins * 60 * 1000)
    incr_time_ms = int(incr_time_secs * 1000)
    delay_time_ms = int(delay_time_secs * 1000)

    # --- Parse starting turn color from StartFen4 header ---
    start_color = 'r'
    start_fen_match = re.search(r'\[StartFen4 "([RGBYrgby])-', pgn4)
    if start_fen_match:
      start_color = start_fen_match.group(1).lower()

    pattern = r'\[GameNr "([^"]+)"\]'
    game_number = None
    m = re.search(pattern, pgn4)
    if m:
      game_number = m.group(1)
      
    players = {}
    for color_full, color_char in [('Red', 'r'), ('Blue', 'b'), ('Yellow', 'y'), ('Green', 'g')]:
      pm = re.search(f'\\[{color_full} "([^"]+)"\\]', pgn4, re.IGNORECASE)
      if pm:
        players[color_char] = pm.group(1)

    last_move = None
    last_raw_move = None
    lines = pgn4.split('\n')
    last_line = lines[-1]
    pattern = r'^(\d+)\.'
    m = re.match(pattern, last_line, re.DOTALL)
    move_number = 0
    if m is not None:
      game_move = int(m.group(1))

      # Captures full move sequences including optional equal-sign promotion formats
      pattern = r'([+\w=-]+)\s*(?:{.*?})?\s*(?:\.\.\s*|$)'
      matches = re.findall(pattern, last_line, re.DOTALL)
      if matches is not None and len(matches) > 0:
        move_number = 4 * (game_move - 1) + len(matches)
        last_raw_move = matches[-1]
        colors = ['r', 'b', 'y', 'g']
        start_offset = colors.index(start_color) if start_color in colors else 0
        moved_color = colors[(start_offset + move_number - 1) % 4]
        is_classic = ('StartFen4 "4PCo"' in pgn4) or (hasattr(args, 'setup') and args.setup == 'classic')
        last_move = _standardize_move(matches[-1], color=moved_color, is_classic=is_classic)

    is_self_partner = False
    if 'SelfPartner' in pgn4:
      is_self_partner = True

    my_colors = set()
    def check_header(color_name):
      pattern = f'\\[{color_name} "TeamEnigma'
      return bool(re.search(pattern, pgn4, re.IGNORECASE))

    if check_header('Red'):
      my_colors.add('r')
      if is_self_partner: my_colors.add('y')
    if check_header('Blue'):
      my_colors.add('b')
      if is_self_partner: my_colors.add('g')
    if not is_self_partner:
      if check_header('Yellow'): my_colors.add('y')
      if check_header('Green'): my_colors.add('g')
    
    my_colors_list = list(my_colors)

    team = 'no_team'
    if 'r' in my_colors or 'y' in my_colors:
      team = 'red_yellow'
    elif 'b' in my_colors or 'g' in my_colors:
      team = 'blue_green'

    return Pgn4Info(base_time_ms, incr_time_ms, delay_time_ms, last_move, team,
        move_number, game_number, my_colors_list, is_self_partner,
        time_control_str, players, start_color, last_raw_move)


class Server:

  def __init__(self):
    self._token = _read_api_token(_API_KEY_FILENAME)
    if args.odds:
      exe_path = uci_wrapper.default_exe('stockfish_4pc_hce')
      if args.exe and os.path.normcase(os.path.abspath(args.exe)) != os.path.normcase(exe_path):
        print(f"[ODDS] Overriding specified engine '{args.exe}' with HCE engine ('{exe_path}') for odds mode.")
    else:
      exe_path = args.exe or uci_wrapper.default_exe()

    self._uci = uci_wrapper.UciWrapper(
        args.num_threads, args.max_depth, args.ponder, args.hash_mb, exe_path=exe_path
    )
    self._api = api.Api(_SERVER_URL, self._token, _BOT_NAME, _BOT_VERSION)
    self._pgn4_info = None
    self._gameoverchat = False
    self._game_number = None

    # Track recent poll latencies
    self.recent_latencies = []

    # State for odds mode
    self._odds_mode_active = False
    self._odds_achieved = False
    self._has_engine_opponent = False
    self._target_cp = -1000  # Target eval drop

    # --- GUI ARROW STATE & PV TRACKING ---
    self.arrow_lock = threading.Lock()
    self.drawn_marks = None  # arrows and circles on screen; None = unknown, cleared before the next drawing
    self._board_changed = False  # a calibration since the marks were drawn
    self._queued_arrows = None
    self.board_config = None
    self.last_calibration_time = 0
    self._locator = None
    self._kings_to_verify = None  # Live kings of the position on our turn, checked once before drawing

    self._current_search_pvs = []  # Stack of PVs received during the active search
    self._pv_callback = self._on_pv_update
    self._ponder_on = False  # pondering the other players' turns until our next one
    self._ponder_ply = None  # the ply the ponder search is on
    self._ponder_fen = None  # the position the ponder search is on

    # --- FEEDBACK TRACKING STATE ---
    self._evals = {}
    self._feedback_given = {}
    self._played_moves_history = {}
    self._played_raw_moves_history = {}

    # --- HINTS (--hints): the browser userscript forwards an opponent's "!hint" here ---
    self._hints_used = {}  # game number -> {opponent name (lower case): hints given}
    self._greeted = set()  # game numbers greeted (a flaky connection can report a game as new twice)
    self._hint_pending = {}  # (game number, opponent name lower case) -> {'colors', 'ply'}: hints not sent yet
    self._hint_lock = threading.Lock()
    self._last_fen = None  # the latest position and its ply, for hints
    self._last_ply = None
    self._serial = 0
    self._vpos = self._browser = self._bad_fen = None
    # The same loopback listener supplies seats even when !hint is off.
    self._start_hint_server()

  def _apply_engine_resources(self, threads: int, hash_mb: int, max_depth: int):
    """Dynamically updates the engine's Threads, Hash options, and search Max Depth."""
    self._uci.maybe_recreate_process()
    self._uci.maybe_stop_ponder_thread()

    # Send UCI options directly to the active process
    if self._uci._process and self._uci._process.stdin:
      try:
        self._uci._process.stdin.write(f'setoption name Threads value {threads}\n')
        self._uci._process.stdin.write(f'setoption name Hash value {hash_mb}\n')
        self._uci._process.stdin.flush()
      except Exception as e:
        print(f"[RESOURCES] Warning: Failed to send options to engine: {e}")

    # Synchronize internal wrapper state
    self._uci._num_threads = threads
    self._uci._hash_mb = hash_mb
    self._uci._max_depth = max_depth

  def _on_pv_update(self, pv: list):
    """Saves PV history for fallback logic (arrows come from get_best_move's arrow_callback)."""
    if pv and isinstance(pv, list):
      self._current_search_pvs.append(pv)

  def _move_estimate_ms(self, json_response, color: str, fallback_clock_ms: float) -> float:
    """Estimated thinking time of `color`'s move, from its clock in the PGN, for the arrows' thinking break."""
    base_time_ms = self._pgn4_info.base_time_ms
    clock_ms = fallback_clock_ms
    if 'pgn4' in json_response:
      clock_ms = self._get_clock_from_pgn(json_response['pgn4'], color, base_time_ms, self._pgn4_info.start_color)
    return uci_wrapper.estimate_move_ms(clock_ms, self._pgn4_info.incr_time_ms)

  def _ponder(self, fen: str, move, estimated_move_ms: float):
    # The ponder search draws arrows too (display_arrows returns when --arrows is off)
    self._uci.ponder(fen, move, self._handle_gameover, arrow_callback=self.display_arrows,
                     estimated_move_ms=estimated_move_ms)

  def _stop_arrows(self):
    """The mouse was pushed into a screen corner: stop all arrow drawing for the rest of this run."""
    if args.arrows:
      args.arrows = False
      print("[ARROWS] Mouse in a screen corner: arrows stopped for the rest of this run (the bot keeps playing).")

  def _calibrate_board(self, fen: str = ''):
    if mouse_in_corner():
      self._stop_arrows()
      return
    print(f"Calibrating board for arrow drawing in window '{args.window_title}'...")
    if not switch_to_window_robust(args.window_title):
      print(f"[ARROWS] Warning: Could not activate window '{args.window_title}'.")
      return

    # The kings' squares in the current position, so a server started mid-game can calibrate too
    if self._locator is None:
      self._locator = BoardLocator(king_png_path=args.king_path, window_title=args.window_title)
    kings = _king_squares_from_fen(fen)
    self._board_changed = True
    self.board_config = self._locator.calibrate(setup=args.setup, king_squares=kings if kings and len(kings) == 4 else None)
    
    if not self.board_config:
      print("[ARROWS] Warning: Board calibration failed. Ensure the board is fully visible.")
    else:
      print("[ARROWS] Board calibrated successfully for GUI arrow drawing.")

  def algebraic_to_pixels(self, algebraic_pos: str) -> tuple:
    if not self.board_config:
      return (0, 0)
    col = ord(algebraic_pos[0]) - ord('a')
    row = int(algebraic_pos[1:]) - 1

    # Adjust coordinates if the board perspective is inverted.
    if args.flip_perspective:
        col = 13 - col
        row = 13 - row

    px = (self.board_config['origin_a1_center_px'] + 
          col * self.board_config['unit_vec_col'] + 
          row * self.board_config['unit_vec_row'])
    return tuple(px.astype(int))

  def clear_arrows(self):
    if not args.arrows or not self.board_config:
      return
    with self.arrow_lock:
      if mouse_in_corner():
        self._stop_arrows()
        return
      if switch_to_window_robust(args.window_title):
        try:
          clear_px = self.algebraic_to_pixels("h8")
          pyautogui.click(clear_px)
          time.sleep(0.01)
          self.drawn_marks = None
          self._queued_arrows = None
        except pyautogui.FailSafeException:
          self._stop_arrows()
        except Exception:
          pass

  def display_arrows(self, pv: list):
    if not args.arrows or not self.board_config or not pv:
      return

    # The best move and its manoeuvre, or one move for each player with --four_arrows
    arrows = tuple(pv_arrows(pv, 4 if args.four_arrows else 1))

    # Only redraw when the arrows change
    if arrows == self._queued_arrows:
      return
    self._queued_arrows = arrows

    threading.Thread(target=self._draw_pv_arrows_thread, args=(arrows,), daemon=True).start()

  def _draw_pv_arrows_thread(self, arrows: tuple):
    with self.arrow_lock:
      # If newer arrows got queued while waiting for lock, skip these older ones
      if arrows != self._queued_arrows:
        return
      # A move on the board may have cleared the marks, and a new calibration puts them elsewhere
      if self._board_changed:
        self._board_changed = False
        self.drawn_marks = None
      # Check if already drawn
      wanted = marks(arrows)
      if wanted == self.drawn_marks:
        return
      # Stopped while waiting for the lock, or the mouse is in a corner: leave the mouse and window alone
      if not args.arrows or not self.board_config:
        return
      if mouse_in_corner():
        self._stop_arrows()
        return

      if not switch_to_window_robust(args.window_title):
        return

      # Once per turn: the board may have turned since calibrating (a calibration on the previous game's board)
      kings, self._kings_to_verify = self._kings_to_verify, None
      if kings and not self._locator.verify(self.board_config, kings):
        print("[ARROWS] The kings on screen aren't where the calibration puts them (the board has turned or moved). Recalibrating.")
        self.board_config = None
        self.last_calibration_time = 0
        return

      # Unknown until every gesture below has gone through
      drawn, self.drawn_marks = self.drawn_marks, None
      if needs_clear(drawn, wanted):
        try:
          clear_px = self.algebraic_to_pixels("h8")
          pyautogui.click(clear_px)
          time.sleep(0.01)
        except pyautogui.FailSafeException:
          self._stop_arrows()
          return
        except Exception:
          pass
        drawn = set()

      # Only the changed arrows and circles: drawing one again removes it
      complete = True
      for mark in mark_toggles(drawn, wanted):
        try:
          if mark[0] == 'arrow':
            from_px = self.algebraic_to_pixels(mark[1])
            to_px = self.algebraic_to_pixels(mark[2])
            pyautogui.moveTo(from_px)
            pyautogui.dragTo(to_px[0], to_px[1], duration=0.001, button='right')
          else:
            # Right click the destination to circle it
            to_px = self.algebraic_to_pixels(mark[1])
            pyautogui.click(to_px[0], to_px[1], button='right')
        except pyautogui.FailSafeException:
          self._stop_arrows()
          return
        except Exception as e:
          print(f"[ARROWS] Failed to draw {mark[0]} {''.join(mark[1:])}: {e}")
          complete = False

      if complete:
        self.drawn_marks = wanted

  # ---------- hints ----------
  # The bot API stream has no chat, so the enigma-host userscript (in the bot's browser) sees an opponent
  # type "!hint" and calls GET http://127.0.0.1:<hint_port>/hint?player=NAME&game=GAMENR. The hint is the
  # first move of the ponder search, which runs on the opponent's real position during their turn.
  def _start_hint_server(self):
    from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
    from urllib.parse import urlparse, parse_qs
    server = self

    class HintHandler(BaseHTTPRequestHandler):
      def _send(self, code, body):
        data = json.dumps(body).encode()
        self.send_response(code)
        self.send_header('Content-Type', 'application/json')
        self.send_header('Content-Length', str(len(data)))
        self.send_header('Access-Control-Allow-Origin', 'https://www.chess.com')
        self.send_header('Access-Control-Allow-Methods', 'GET, POST, OPTIONS')
        self.send_header('Access-Control-Allow-Private-Network', 'true')
        self.end_headers()
        self.wfile.write(data)

      def do_OPTIONS(self):
        self._send(204, {})

      def do_POST(self):
        if self.path != '/game' or self.headers.get('Origin') != 'https://www.chess.com':
          return self._send(403, {'ok': False})
        try:
          size = int(self.headers.get('Content-Length', 0))
          if not 0 < size <= 4096:
            raise ValueError()
          meta = vcore.metadata(json.loads(self.rfile.read(size)))
          server._browser = (time.monotonic(), meta)
          self._send(200, {'ok': True})
        except (ValueError, KeyError, TypeError, AttributeError):
          self._send(400, {'ok': False})

      def do_GET(self):
        url = urlparse(self.path)
        if url.path != '/hint':
          return self._send(404, {'ok': False, 'why': 'unknown path'})
        q = parse_qs(url.query)
        try:
          self._send(200, server._give_hint(q.get('player', [''])[0], q.get('game', [''])[0]))
        except Exception as e:
          print(f"[HINT] Error: {e}")
          self._send(500, {'ok': False, 'why': str(e)})

      def log_message(self, *a):
        pass

    try:
      httpd = ThreadingHTTPServer(('127.0.0.1', args.hint_port), HintHandler)
    except OSError as e:
      print(f"[HINT] Could not listen on port {args.hint_port} ({e}). Hints and browser metadata are off.")
      args.hints = False
      return
    threading.Thread(target=httpd.serve_forever, daemon=True).start()
    print(f'[V3] Listening for optional game metadata on localhost:{args.hint_port}')
    if not args.hints:
      return
    threading.Thread(target=self._hint_loop, daemon=True).start()
    print(f"[HINT] Hints on: {args.hints_per_game} per game, requests on http://127.0.0.1:{args.hint_port}/hint")
    if not args.ponder:
      print("[HINT] Warning: hints come from the ponder search; without --ponder true there are none.")

  def _hint_chat(self, msg: str):
    """Sends a hint reply through the poll loop's API session: a second session got "bot player not
    found" from the bot API. A failed send is tried once more."""
    for attempt in (1, 2):
      try:
        r = self._api.chat(msg)
        print(f"[HINT] chat: {msg!r} -> {r}")
        if 'sent' in str(r.get('info', '')):
          return
      except Exception as e:
        print(f"[HINT] chat failed: {msg!r} ({e})")
      time.sleep(0.5)

  def _give_hint(self, player: str, game: str) -> dict:
    """Takes an opponent's !hint. The hint goes to chat as soon as it is their turn and the ponder search
    has a move (_serve_hints); a second !hint before that gets "please wait". Returns what happened, for
    the userscript's log."""
    info = self._pgn4_info
    if not args.hints:
      return {'ok': False, 'why': 'hints are off'}
    if info is None or not player or (game and str(game) != str(info.game_number)):
      return {'ok': False, 'why': 'not the current game'}
    if self._has_engine_opponent:
      return {'ok': False, 'why': 'engine opponent'}
    their_colors = [c for c, name in info.players.items()
                    if c not in info.my_colors and name and name.lower() == player.lower()]
    # A self-partner PGN4 names only Red and Blue; their partners are Yellow and Green
    if info.is_self_partner:
      their_colors += [{'r': 'y', 'b': 'g'}[c] for c in their_colors if c in 'rb']
    if not their_colors:
      return {'ok': False, 'why': f'{player} is not playing this game'}
    key = (str(info.game_number), player.lower())
    with self._hint_lock:
      used = self._hints_used.get(key[0], {}).get(key[1], 0)
      if used >= args.hints_per_game:
        self._hint_chat('No hints left in this game.')
        return {'ok': False, 'why': 'no hints left'}
      if key in self._hint_pending:
        self._hint_chat('Please wait, your hint is coming.')
        return {'ok': False, 'why': 'a hint is already on its way'}
      # ply: the turn the hint is for; asked before their turn, it is set when that turn comes
      fen = self._last_fen
      ply = self._last_ply if fen and fen.split('-')[0].lower() in their_colors else None
      self._hint_pending[key] = {'colors': their_colors, 'ply': ply}
    print(f"[HINT] {player} asked for a hint")
    return {'ok': True, 'queued': True}

  def _hint_loop(self):
    while True:
      time.sleep(0.2)
      try:
        self._serve_hints()
      except Exception as e:
        print(f"[HINT] Error: {e}")

  def _serve_hints(self):
    """Sends each waiting hint once it is that opponent's turn and the ponder search (on their position)
    has a move at depth 12 or more. A turn that passes before then gets an apology instead."""
    if not self._hint_pending:
      return
    info, fen, ply = self._pgn4_info, self._last_fen, self._last_ply
    with self._hint_lock:
      for key, p in list(self._hint_pending.items()):
        if info is None or key[0] != str(info.game_number):
          del self._hint_pending[key]
          continue
        if p['ply'] is not None and p['ply'] != ply:
          del self._hint_pending[key]
          self._hint_chat('Sorry, no hint was ready in time.')
          continue
        if not fen or fen.split('-')[0].lower() not in p['colors']:
          continue
        p['ply'] = ply
        if not (self._ponder_on and self._ponder_ply == ply):
          continue
        res = dict(self._uci._ponder_result)
        move = res.get('best_move')
        if not move or res.get('depth', 0) < 12 or self._last_ply != ply:
          continue
        # 'j1i3' -> 'Nj1-i3', 'e11e12q' -> 'e11-e12=Q'
        squares = re.findall(r'[a-n]\d+', move)
        if len(squares) >= 2:
          piece = _piece_at(fen, squares[0])
          promo = f'={move[-1].upper()}' if move[-1] in 'qrbn' else ''
          text = ('' if piece in (None, 'P') else piece) + f'{squares[0]}-{squares[1]}{promo}'
        else:
          text = move
        used_in_game = self._hints_used.setdefault(key[0], {})
        used_in_game[key[1]] = used_in_game.get(key[1], 0) + 1
        del self._hint_pending[key]
        msg = f'Hint ({used_in_game[key[1]]}/{args.hints_per_game}): {text}'
        print(f"[HINT] {msg} for {key[1]} (depth {res.get('depth')})")
        self._hint_chat(msg)

  def _handle_gameover(self):
    if not self._gameoverchat:
      self._gameoverchat = True
      self._ponder_on = False
      self._api.chat('gg')
      self._uci.maybe_stop_ponder_thread()

  def _get_clock_from_pgn(self, pgn: str, active_color: str, base_time_ms: int, start_color: str = 'r') -> float:
      colors = ['r', 'b', 'y', 'g']
      if active_color not in colors:
          return float(base_time_ms)
      
      start_offset = colors.index(start_color.lower()) if start_color.lower() in colors else 0
      matches = re.findall(r'clock=(\d+)', pgn)
      
      for i in range(len(matches) - 1, -1, -1):
          ply_color = colors[(start_offset + i) % 4]
          if ply_color == active_color:
              return float(matches[i])
              
      return float(base_time_ms)

  def _calculate_live_clock(self, pgn: str, active_color: str, base_time_ms: int, start_color: str = 'r', delay_time_ms: int = 0) -> float:
      """Calculates the true live remaining clock time accounting for elapsed thinking time."""
      start_turn_clock = self._get_clock_from_pgn(pgn, active_color, base_time_ms, start_color)
      
      # Extract the timestamp of the last played move
      date_matches = re.findall(r'date=([^\s}]+)', pgn)
      if not date_matches:
          return start_turn_clock

      try:
          from datetime import datetime, timezone
          last_move_iso = date_matches[-1].replace('Z', '+00:00')
          last_move_time = datetime.fromisoformat(last_move_iso)
          now_utc = datetime.now(timezone.utc)
          
          elapsed_sec = (now_utc - last_move_time).total_seconds()
          elapsed_ms = max(0.0, elapsed_sec * 1000.0)
          
          # Deduct elapsed time (accounting for delay if applicable)
          deduct_ms = max(0.0, elapsed_ms - delay_time_ms)
          live_clock_ms = max(100.0, start_turn_clock - deduct_ms)
          
          if elapsed_ms > 1000:
              print(f"[TIME] Turn in progress ({elapsed_ms/1000:.1f}s elapsed). Live Clock: {live_clock_ms/1000:.2f}s remaining.")
              
          return live_clock_ms
      except Exception:
          # If anything fails to parse, safely fall back to the unadjusted PGN clock
          return start_turn_clock

  def _verify_move_safely(self, cand_move: str, movetime_ms: int):
      """Robustly handles multipv=1 candidate verifications bypassing UCI formatting TypeErrors."""
      try:
          return self._uci.get_best_move(
              movetime_ms=movetime_ms,
              gameover_callback=self._handle_gameover,
              pv_callback=None,
              last_move=self._pgn4_info.last_move,
              multipv=1,
              searchmoves=[cand_move]
          )
      except TypeError:
          try:
              return self._uci.get_best_move(
                  movetime_ms=movetime_ms,
                  gameover_callback=self._handle_gameover,
                  pv_callback=None,
                  last_move=self._pgn4_info.last_move,
                  multipv=1,
                  searchmoves=cand_move
              )
          except Exception:
              return None
      except Exception:
          return None

  def _check_feedback(self, curr_ply):
      if not args.chat_eval: return
      if self._has_engine_opponent: return  # Suppress feedback when playing against bots
      
      # Suppress move feedback while actively trying to blunder/give odds
      if self._odds_mode_active and not self._odds_achieved:
          return
      
      # Determine whether we are judging a gap of 1 (continuous searches) or gap of 2 (alternating plies)
      prev_ply = None
      gap = 0
      if (curr_ply - 1) in self._evals:
          prev_ply = curr_ply - 1
          gap = 1
      elif (curr_ply - 2) in self._evals:
          prev_ply = curr_ply - 2
          gap = 2
      else:
          return
          
      judged_ply = curr_ply - 1
      if self._feedback_given.get(judged_ply):
          return
          
      self._feedback_given[judged_ply] = True
      
      move_str = self._played_moves_history.get(judged_ply)
      if not move_str: return
      
      prev_eval = self._evals[prev_ply]
      curr_eval = self._evals[curr_ply]
      
      pv_list = prev_eval.get('pv', [])
      expected_move = 'unknown'
      if len(pv_list) > (gap - 1):
          expected_move = pv_list[gap - 1]
          
      # Never criticize the move if they actually played exactly what the engine expected
      if move_str == expected_move:
          return
      
      # If the PV is still unknown after fallback logic, skip feedback to avoid blank messages
      if expected_move == 'unknown':
          return

      team_colors = self._pgn4_info.my_colors
      colors = ['r', 'b', 'y', 'g']
      start_offset = colors.index(self._pgn4_info.start_color) if (self._pgn4_info and hasattr(self._pgn4_info, 'start_color')) else 0
      moved_color = colors[(start_offset + judged_ply) % 4]
      
      def to_pov(kind, val, active_color):
          # Is the active_color evaluating from the same team's perspective as the moved_color?
          same_team = (active_color in team_colors) == (moved_color in team_colors)
          pov_val = val if same_team else -val
          
          if kind == 'mate':
              return 10000 - abs(pov_val) if pov_val > 0 else -10000 + abs(pov_val)
          return pov_val
          
      cp_prev = to_pov(prev_eval['score_kind'], prev_eval['score_val'], prev_eval['active_color'])
      cp_curr = to_pov(curr_eval['score_kind'], curr_eval['score_val'], curr_eval['active_color'])
      
      loss = cp_prev - cp_curr
      judgment = None
      
      prev_kind_pov = 'mate' if prev_eval['score_kind'] == 'mate' else 'cp'
      curr_kind_pov = 'mate' if curr_eval['score_kind'] == 'mate' else 'cp'
      
      prev_is_mate_for = (prev_kind_pov == 'mate' and cp_prev > 0)
      prev_is_mate_against = (prev_kind_pov == 'mate' and cp_prev < 0)
      curr_is_mate_for = (curr_kind_pov == 'mate' and cp_curr > 0)
      curr_is_mate_against = (curr_kind_pov == 'mate' and cp_curr < 0)

      # Mates transitions mapped cleanly from Lichess Advice model
      if prev_kind_pov == 'mate' and curr_kind_pov == 'mate':
          if prev_is_mate_for and curr_is_mate_against:
              judgment = "Blunder"
      elif prev_is_mate_for and curr_kind_pov == 'cp':
          # Mate lost
          if cp_curr > 500: judgment = "Inaccuracy"
          elif cp_curr > 300: judgment = "Mistake"
          else: judgment = "Blunder"
      elif prev_kind_pov == 'cp' and curr_is_mate_against:
          # Mate created (they blundered into a mate)
          if cp_prev < -500: judgment = "Inaccuracy"
          elif cp_prev < -300: judgment = "Mistake"
          else: judgment = "Blunder"
      else:
          # Standard Centipawn Eval Loss with a dynamic scaling factor 
          # so dropping 2 pawns at +12 eval doesn't trigger aggressively
          abs_prev = abs(cp_prev)
          t_inaccuracy = 30 + (abs_prev * 0.075)
          t_mistake = 70 + (abs_prev * 0.1)
          t_blunder = 240 + (abs_prev * 0.1)
          
          if loss >= t_blunder: judgment = "Blunder"
          elif loss >= t_mistake: judgment = "Mistake"
          elif loss >= t_inaccuracy: judgment = "Inaccuracy"
          
      if judgment:
          pv_str = " ".join(pv_list[(gap - 1) : (gap - 1) + 5])
          
          # Format PV and expected move in Long Algebraic Notation (LAN)
          prev_fen = prev_eval.get('fen')
          if prev_fen and pv_list:
              formatted_lan = self._uci.format_pv(prev_fen, pv_list[: (gap - 1) + 5])
              if formatted_lan:
                  formatted_moves = formatted_lan.split()
                  if len(formatted_moves) > (gap - 1):
                      expected_move = formatted_moves[gap - 1]
                      pv_str = " ".join(formatted_moves[(gap - 1) : (gap - 1) + 5])

          # Use natural LAN move from PGN4 if available
          played_raw = self._played_raw_moves_history.get(judged_ply)
          if played_raw:
              move_str = played_raw
          
          best_val = prev_eval['score_val']
          # Convert evaluation to Red/Yellow relative perspective
          if self._pgn4_info and self._pgn4_info.team == 'blue_green':
              best_val = -best_val
          
          if prev_eval['score_kind'] == 'cp':
              val = best_val / 100.0
              if val > 0:
                  # Use standard '+' (or Unicode 'Ã¯Â¼â€¹' / 'Ã¯Â¹Â¢' if chess.com strips ASCII '+')
                  eval_str = f"+{val:.2f}"
              else:
                  eval_str = f"{val:.2f}"
          else:
              # Checkmates remain M3 or -M3 (no '+' sign)
              eval_str = f"M{best_val}" if best_val > 0 else f"-M{abs(best_val)}"

          full_move = (judged_ply // 4) + 1
          prefix = f"{full_move}.{moved_color}"
          
          # Use "an" for inaccuracy, "a" for mistake and blunder
          article = "an" if judgment.lower() == "inaccuracy" else "a"
          
          msg = f"{prefix}: {move_str} is {article} {judgment.lower()}. {expected_move} was best (eval {eval_str}). pv: {pv_str}"

          print(f"[FEEDBACK] {msg}")
          self._api.chat(msg)

  def _end_vcore(self):
    if self._vpos is None:
      return
    self._uci.maybe_stop_ponder_thread()
    self._ponder_on = False
    self._last_fen = self._last_ply = self._pgn4_info = None
    self._vpos = self._pending = self._game_number = None
    self._browser = None
    with self._hint_lock:
      self._hint_pending.clear()
    if args.arrows:
      self.clear_arrows()

  def _vcore_info(self, data, pos, mine):
    previous = self._vpos
    if previous is None:
      self._serial += 1
      self._origin, self._moves = pos.fen, []
      self._pending = None
      self._seen_colors = set()
      self._api_id = data.get('gameNr') or data.get('gameId')
      self._bound_id = None
      self._roster = None
      self._started = time.monotonic()
      self._ply = 4*(pos.round-1) + vcore.COLORS.index(pos.color)
      # No increment or delay can be inferred from a single clock reading.
      self._base = max(1000, int(data.get('clock') or 1000))
      print('[V3] API turn detection active. Waiting for verified seats and time control.')
    if not previous or pos.fen != previous.fen or pos.round != previous.round:
      self._pending = None
      self._attempts = 0
      self._last_move = pos.move_from(previous)
      if previous:
        delta = (vcore.COLORS.index(pos.color)-vcore.COLORS.index(previous.color)) % 4 or 4
        self._ply += delta
        if pos.round > previous.round + 1:
          self._last_move = None
          self._ply = 4*(pos.round-1) + vcore.COLORS.index(pos.color)
        if self._last_move:
          self._moves.append(self._last_move)
        else:
          self._origin, self._moves = pos.fen, []
          print('[V3] History gap. Resuming from the current position.')
      self._vpos = pos
    self._raw = data['fen']
    if mine:
      self._seen_colors.add(pos.color)
      self._base = max(self._base, int(data.get('clock') or 0))
    if self._roster and not self._seen_colors.issubset(self._roster['colors']):
      print('[V3] Discarding conflicting seat data.')
      self._roster = self._bound_id = None
    self._accept_metadata(data)
    meta = self._roster or {}
    colors = meta.get('colors', sorted(self._seen_colors))
    team = 'no_team'
    if colors:
      team = 'red_yellow' if colors[0] in 'ry' else 'blue_green'
    game = self._bound_id or str(self._api_id or f'local-{self._serial}')
    return Pgn4Info(meta.get('base', self._base), meta.get('inc', 0), meta.get('delay', 0),
                    self._last_move, team, self._ply, game, colors, len(colors) == 2,
                    meta.get('time', 'API clock only'), meta.get('players', {}))

  def _accept_metadata(self, data):
    sample = self._browser
    if not sample:
      return
    received, meta = sample
    if received < self._started or time.monotonic()-received > 3:
      return
    game = str(self._api_id or self._bound_id or '')
    if game and game != meta['game']:
      return
    # Without an API game ID, require a live clock and seat match. Never
    # infer our turn from the browser, even when it supplies the roster.
    if not game:
      if not self._seen_colors or not data.get('clock') or data['info'].lower() != "it's your turn":
        return
      clock = meta['clocks'].get(self._vpos.color)
      if clock is None or abs(clock-float(data['clock'])) > 2500:
        return
    if self._roster and self._roster['players'] != meta['players']:
      return
    if self._seen_colors and self._seen_colors.issubset(meta['colors']):
      self._bound_id, self._roster = meta['game'], meta

  def _submit_vcore(self, data, move):
    # The search is synchronous. A game may have ended while it ran.
    latest = self._api.get_state()
    if (not latest or latest.get('fen') != data['fen'] or latest.get('gameOver')
        or latest.get('info', '').strip().lower() != "it's your turn"
        or any(latest.get(k) != data.get(k) for k in ('gameNr', 'gameId'))):
      print('[V3] Discarding stale search result.')
      if latest:
        self._handle_stream_json(latest, observe_only=True)
      return False
    # A fresh response can arrive during the search. Bind metadata against
    # this turn so hints can work on the very next opponent's turn.
    self._accept_metadata(latest)
    self._attempts += 1
    self._pending = 'waiting'
    try:
      reply = self._api.play(move)
    except (api.requests.RequestException, ValueError) as error:
      print('[V3] Submission uncertain:', type(error).__name__)
      self._pending = time.monotonic()+1.5
      return False
    status = str(reply.get('info', '')) if isinstance(reply, dict) else ''
    if isinstance(reply, dict) and (reply.get('error') or re.search(
        r'illegal|invalid|not your turn|rejected|failed|no game|not allowed', status, re.I)):
      print('[V3] Move rejected:', move, status[:100])
      self._pending = time.monotonic()+0.5
      return False
    print('[V3] Submitted', move, status[:100])
    return True

  def _handle_stream_json(self, json_response, observe_only=False):
    info = str(json_response.get('info', '')).strip().lower()
    if ('no game found' in info or 'game starting' in info or
        info in ('game over', 'game ended') or json_response.get('gameOver')):
      if self._vpos and (info in ('game over', 'game ended') or json_response.get('gameOver')):
        self._handle_gameover()
      self._end_vcore()
      return False
    received_at = time.monotonic()
    modern = json_response.get('format') == 'vcore'
    pgn4_info = None
    if modern:
      game_id = json_response.get('gameNr') or json_response.get('gameId')
      if self._vpos and game_id:
        known = self._api_id or self._bound_id
        if known and str(game_id) != str(known):
          self._end_vcore()
        else:
          self._api_id = game_id
      if info not in ("it's your turn", "it's not your turn"):
        if info != getattr(self, '_unknown_status', None):
          print('[V3] Unrecognized turn status:', info[:80])
          self._unknown_status = info
        return False
      mine = info == "it's your turn"
      raw = json_response.get('fen')
      if not isinstance(raw, str):
        return False
      try:
        pos = self._vpos if self._vpos and self._raw == raw else vcore.decode(raw)
      except ValueError as error:
        if raw != self._bad_fen:
          print('[V3] Skipping unresolved position:', error)
          self._bad_fen = raw
        self._last_fen = self._last_ply = None
        if self._ponder_on:
          self._uci.maybe_stop_ponder_thread()
          self._ponder_ply = None
        return False
      if (self._vpos and self._vpos.fen == pos.fen and self._vpos.round == pos.round
          and self._pending is not None):
        if (not mine or self._pending == 'waiting' or self._attempts >= 2
            or time.monotonic() < self._pending):
          return False
      pgn4_info = self._vcore_info(json_response, pos, mine)
    elif 'pgn4' in json_response:
      self._end_vcore()
      pgn4_info = Pgn4Info.FromString(json_response['pgn4'])
    if pgn4_info is not None:
      previous_info = self._pgn4_info
      self._pgn4_info = pgn4_info
      new_game = (previous_info is None or (not modern and
                  pgn4_info.game_number is not None and self._game_number != pgn4_info.game_number))
      if new_game:
        self._gameoverchat = False

        # Reset latency polling history so startup/calibration spikes don't inflate move overhead
        self.recent_latencies.clear()

        print(f"\n[INFO] New game detected (Game {pgn4_info.game_number}).")
        print(f"[INFO] Time Control: {pgn4_info.time_control_str}")

        self._uci.new_game()

        if self._game_number is not None:
          print("[INFO] Forcing arrow recalibration...")

        self.board_config = None
        self.drawn_marks = None
        self._queued_arrows = None
        # Ponder from the first opponent turn (1.r when we are Blue/Green), not only after our own move
        self._ponder_on = args.ponder
        self._ponder_ply = None
        self._kings_to_verify = None

        self._evals.clear()
        self._feedback_given.clear()
        self._played_moves_history.clear()
        self._played_raw_moves_history.clear()
        self._last_fen = self._last_ply = None

      if new_game or previous_info.players != pgn4_info.players:
        self._game_number = pgn4_info.game_number
        if not new_game:
          print(f'[V3] Updated seats for {self._game_number}. Time control: {pgn4_info.time_control_str}')
        opponents = set()
        for c, name in pgn4_info.players.items():
          if c not in pgn4_info.my_colors and name:
            opponents.add(name)

        opp_list = list(opponents)
        if len(opp_list) == 1:
          print(f"[INFO] Opponent: {opp_list[0]}")
        elif len(opp_list) > 1:
          print(f"[INFO] Opponents: {', '.join(opp_list)}")

        # Detect if opponents are engines
        engine_keywords = [
            "team", "nexus", "titan", "terminator", "zenith", "phoenix", "maswabe", "lelouch", "blackknight",
            "bot", "engine", "stockfish", "leela", "sf", "computer", "cpu"
        ]
        self._has_engine_opponent = any(any(kw in opp.lower() for kw in engine_keywords) for opp in opp_list)

        # Adjust Engine Resources (Threads, Hash, & Max Depth)
        if self._has_engine_opponent:
            physical_cores = _get_physical_cores()
            target_threads = max(1, physical_cores - 1)
            target_hash = 2048
            target_depth = 245
            print(f"[RESOURCES] Engine opponent detected! Adjusting engine resources -> Threads: {target_threads} ({physical_cores}-1 cores) | Hash: {target_hash} MB | Depth: {target_depth}")
            self._apply_engine_resources(target_threads, target_hash, target_depth)
        else:
            print(f"[RESOURCES] Using configured resources -> Threads: {args.num_threads} | Hash: {args.hash_mb} MB | Depth: {args.max_depth}")
            self._apply_engine_resources(args.num_threads, args.hash_mb, args.max_depth)

        # Odds Mode Logic
        self._odds_mode_active = False
        self._odds_achieved = False
        if args.odds and not self._has_engine_opponent and (not modern or opp_list):
            self._odds_mode_active = True
            print("[INFO] Human opponents detected. Odds mode activated.")

            x = abs(self._target_cp)
            # greeting = f"Hello! Odds mode is enabled for this game. The engine will aim to sac pieces till the evaluation is about {x} cp ({x/100:.2f}) in favor of the opponent. Good luck!"
            greeting = f"Odds mode is enabled for this game. Good luck!"
            # self._api.chat(greeting)

        # Tell human opponents about !hint, at the start of a game (not when the server joins one midway)
        if (args.hints and args.ponder and (not modern or opp_list) and not self._has_engine_opponent and pgn4_info.played_n_moves <= 2
            and pgn4_info.game_number not in self._greeted):
            self._greeted.add(pgn4_info.game_number)
            self._api.chat(f"Hi, good luck! Type !hint in chat for a hint ({args.hints_per_game} per game).")

      if args.asymmetric_eval and pgn4_info.team != 'no_team':
        self._uci.set_team(pgn4_info.team)

    if observe_only:
      return False
    fen = None
    if modern:
      fen = pos.fen
    elif 'fen4' in json_response:
      fen = json_response['fen4']
    elif 'move' in json_response and 'fen' in json_response['move']:
      fen = json_response['move']['fen']

    if fen:
        fen = fen.replace('\n', '')

        # Lazily calibrate once a valid board FEN is detected
        if args.arrows and not self.board_config:
            if time.time() - self.last_calibration_time > 5.0:
                self._calibrate_board(fen)
                self.last_calibration_time = time.time()

        if 'gameOver' in fen:
          if args.arrows:
            self.clear_arrows()
          self._handle_gameover()
          return True
        
        if fen == '4PCo': fen = uci_wrapper.START_FEN_OLD
        elif fen == '4PC': fen = uci_wrapper.START_FEN_NEW
        elif fen == '4PCb': fen = uci_wrapper.START_FEN_BY
        elif fen == '4PCn': fen = uci_wrapper.START_FEN_BYG

        if self._pgn4_info is None:
            return False
        is_my_turn = False
        active_color = fen.split('-')[0].lower()
        
        if self._pgn4_info and self._pgn4_info.my_colors:
             if active_color in self._pgn4_info.my_colors:
                 is_my_turn = True
                 
        if modern:
            is_my_turn = mine
        current_ply = self._pgn4_info.played_n_moves
        self._last_fen, self._last_ply = fen, current_ply
        if current_ply > 0 and self._pgn4_info.last_move:
            self._played_moves_history[current_ply - 1] = self._pgn4_info.last_move
            self._played_raw_moves_history[current_ply - 1] = getattr(self._pgn4_info, 'last_raw_move', self._pgn4_info.last_move)
        
        if not is_my_turn:
            # Another player's turn: ponder their position, so the arrows show their line
            if self._ponder_on and current_ply != self._ponder_ply:
              self._uci.maybe_stop_ponder_thread()
              self._ponder(fen, None, self._move_estimate_ms(json_response, active_color, self._pgn4_info.base_time_ms))
              # Only now: until _ponder has replaced the result, it holds the previous player's move (hints read it)
              self._ponder_ply, self._ponder_fen = current_ply, fen
            return False

        # As Blue/Green we never search 1.r ourselves: the ponder search on it stands in, so 1.r gets feedback too.
        # Its score is Red's; _evals keeps scores for the side we search for.
        if current_ply == 1 and self._ponder_on and self._ponder_ply == 0 and 0 not in self._evals:
          res = dict(self._uci._ponder_result)
          if res.get('score_val') is not None and res.get('pv') and res.get('depth', 0) >= 12:
            self._evals[0] = {
                'score_kind': res.get('score_kind'),
                'score_val': -res['score_val'],
                'best_move': res['pv'][0],
                'pv': res['pv'],
                'active_color': active_color,
                'fen': self._ponder_fen
            }
        self._ponder_on = False

        # The first arrows drawn this turn check the calibration against the kings on screen first
        if args.arrows and self.board_config:
          self._kings_to_verify = _king_squares_from_fen(fen)

        move = None
        is_playing_seriously = True # default for tablebase/instant moves; overwritten below when we actually search
        if modern:
          self._uci.maybe_stop_ponder_thread()
        if args.enable_tablebase:
          raw_move = tablebase.FEN_TO_BEST_MOVE.get(fen)
          if raw_move is not None:
            # Standardize 'h2-h3' to 'h2h3' for safety
            move = _standardize_move(raw_move)
            print(f"[TABLEBASE] Found move: {move}")
          
        if move is None:
          if modern and self._moves:
              self._uci.set_position(self._origin, self._moves)
          else:
              self._uci.set_position(fen)

          assert self._pgn4_info is not None
          base_time_ms = self._pgn4_info.base_time_ms
          incr_ms = self._pgn4_info.incr_time_ms
          delay_ms = self._pgn4_info.delay_time_ms
          
          clock_ms = None
          if 'clock' in json_response:
              clock_ms = float(json_response['clock'])
          elif 'move' in json_response and 'clock' in json_response['move']:
              clock_ms = float(json_response['move']['clock'])
          elif 'pgn4' in json_response:
              start_col = self._pgn4_info.start_color if self._pgn4_info else 'r'
              clock_ms = self._calculate_live_clock(
                  json_response['pgn4'], active_color, base_time_ms, start_col, delay_ms
              )

          if modern:
              # Loading the engine, hash allocation and calibration consume clock time.
              elapsed = (time.monotonic()-received_at)*1000
              clock_ms = max(1, (clock_ms if clock_ms is not None else 1000)-elapsed)
          if clock_ms is None:
              clock_ms = float(base_time_ms)
              print("[TIME] (Clock missing, using base time). ", end='')
          
          # Adjust Move Overhead dynamically based on recent RTTs
          if self.recent_latencies:
              max_recent_lag = max(self.recent_latencies)
              # Prevent overhead from exceeding 10% of total game time in fast blitz/bullet
              overhead_cap = min(1500, max(200, int(base_time_ms * 0.10))) if base_time_ms > 0 else 1500
              dynamic_overhead = max(200, min(overhead_cap, max_recent_lag + 100))
              self._uci.update_move_overhead(dynamic_overhead)
          
          # Reset search PV history stack before starting engine calculation
          self._current_search_pvs = []

          # --- ANTI-ABORT LOGIC ---
          is_first_round = self._pgn4_info.played_n_moves < 4
          apply_anti_abort = False
          was_odds_blunder_turn = False

          if is_first_round:
              if self._pgn4_info.is_self_partner:
                  # In self-partner, only the 1st mover of each team (Ply 0 and Ply 1) needs anti-abort
                  colors_cycle = ['r', 'b', 'y', 'g']
                  start_col = self._pgn4_info.start_color.lower() if self._pgn4_info else 'r'
                  start_idx = colors_cycle.index(start_col) if start_col in colors_cycle else 0
                  
                  team_first_movers = [colors_cycle[start_idx], colors_cycle[(start_idx + 1) % 4]]
                  
                  if active_color in team_first_movers:
                      apply_anti_abort = True
              else:
                  # 2v2 teams: all 4 separate players must move quickly on round 1
                  apply_anti_abort = True
          
          if modern and clock_ms < 2000:
              # Bound fixed-node and odds searches too when flagging is imminent.
              apply_anti_abort = True
          if apply_anti_abort:
              abort_safe_movetime_ms = max(250, min(15000, int(base_time_ms * 0.05)))
              
              if modern:
                  abort_safe_movetime_ms = min(abort_safe_movetime_ms, max(1, int(clock_ms*0.1)))
              if args.fixed_movetime > 0:
                  abort_safe_movetime_ms = min(abort_safe_movetime_ms, args.fixed_movetime)
                  
              print(f"Anti-Abort Triggered (Move 1). Forcing strict movetime: {abort_safe_movetime_ms}ms")
              
              res = self._uci.get_best_move(
                  movetime_ms=abort_safe_movetime_ms,
                  gameover_callback=self._handle_gameover,
                  pv_callback=self._pv_callback,
                  arrow_callback=self.display_arrows,
                  last_move=self._pgn4_info.last_move)
          elif self._odds_mode_active and not self._odds_achieved:
              was_odds_blunder_turn = True
              multipv_req = 100
              odds_movetime_ms = max(500, min(3500, int(base_time_ms / 15)))
              
              if args.fixed_movetime > 0:
                  odds_movetime_ms = args.fixed_movetime
                  
              print(f"[ODDS] Searching for blunder... (Fast movetime: {odds_movetime_ms/1000:.2f}s)")
              res = self._uci.get_best_move(
                  movetime_ms=odds_movetime_ms,
                  gameover_callback=self._handle_gameover,
                  pv_callback=self._pv_callback,
                  arrow_callback=self.display_arrows,
                  last_move=self._pgn4_info.last_move,
                  multipv=multipv_req)
          else:
              # Only apply fixed time/nodes if we are NOT playing against an engine
              if args.fixed_movetime > 0 and not self._has_engine_opponent:
                  print(f"Passing to Engine -> Fixed Movetime: {args.fixed_movetime}ms (Human Opponent)")
                  res = self._uci.get_best_move(
                      movetime_ms=min(args.fixed_movetime, max(1, int(clock_ms-500))) if modern else args.fixed_movetime,
                      gameover_callback=self._handle_gameover,
                      pv_callback=self._pv_callback,
                      arrow_callback=self.display_arrows,
                      last_move=self._pgn4_info.last_move,
                      multipv=1)
              elif args.fixed_nodes > 0 and not self._has_engine_opponent:
                  print(f"Passing to Engine -> Fixed Nodes: {args.fixed_nodes} (Human Opponent)")
                  res = self._uci.get_best_move(
                      nodes=args.fixed_nodes,
                      movetime_ms=max(1, int(clock_ms-500)) if modern else None,
                      gameover_callback=self._handle_gameover,
                      pv_callback=self._pv_callback,
                      arrow_callback=self.display_arrows,
                      last_move=self._pgn4_info.last_move,
                      multipv=1)
              else:
                  if not self._has_engine_opponent:
                      if args.odds:
                          multiplier = 0.75
                      else:
                          multiplier = 0.85 # Can be set to 0.50 for faster play
                  else:
                      if args.fixed_movetime > 0 or args.fixed_nodes > 0:
                          print(f"[RESOURCES] Engine opponent detected: Bypassing fixed movetime/nodes limits to utilize full clock.")
                      time_ratio = clock_ms / float(base_time_ms) if base_time_ms > 0 else 1.0
                      multiplier = 0.45 if time_ratio < 0.10 else (0.65 if time_ratio < 0.20 else 0.90)
                          
                  scaled_clock_ms = clock_ms * multiplier
                  scaled_incr_ms = incr_ms * multiplier
                  
                  print(f"Passing to Engine (Scaled {multiplier}) -> Clock: {scaled_clock_ms/1000:.2f}s | Inc: {scaled_incr_ms/1000:.2f}s")
                  
                  res = self._uci.get_best_move(
                      time_left_ms=int(scaled_clock_ms),
                      inc_ms=int(scaled_incr_ms),
                      gameover_callback=self._handle_gameover,
                      pv_callback=self._pv_callback,
                      arrow_callback=self.display_arrows,
                      last_move=self._pgn4_info.last_move,
                      multipv=1)
              
          if res.get('gameover'):
            self._handle_gameover()
            return True
            
          move = res['best_move']

          # --- PV FALLBACK LOGIC ---
          if 'pv' in res and isinstance(res['pv'], list) and res['pv']:
              final_pv = res['pv']
              if len(final_pv) < 2 and self._current_search_pvs:
                  root_move = final_pv[0]
                  for past_pv in reversed(self._current_search_pvs):
                      if len(past_pv) > len(final_pv) and past_pv[0] == root_move:
                          res['pv'] = past_pv
                          if len(past_pv) >= 2:
                              break

          # Override move selection if odds logic is active and target not reached
          if self._odds_mode_active and not self._odds_achieved and not apply_anti_abort:
              best_eval = res.get('score_val', 0)
              best_kind = res.get('score_kind', 'cp')
              target_cp = self._target_cp  # Target eval drop (approx -13.0 pawns)
              
              def to_num_eval(kind, val):
                  if kind == 'mate':
                      return 10000 - val if val > 0 else -10000 - val
                  return val
                  
              num_best_eval = to_num_eval(best_kind, best_eval)
              
              if (best_kind == 'cp' and best_eval <= target_cp) or (best_kind == 'mate' and best_eval <= 0):
                  self._odds_achieved = True
                  self._evals.clear()  # Clear evals so feedback isn't triggered on the transition turn
                  print(f"[INFO] Target odds ({self._target_cp/100:.2f}) achieved! Verifying move and resuming optimal play.")
                  
                  # Re-search the transition move cleanly with standard multipv=1 time limits
                  if not self._has_engine_opponent:
                      reverify_mult = 0.85 # Can be set to 0.50 for faster play
                  else:
                      time_ratio = clock_ms / float(base_time_ms) if base_time_ms > 0 else 1.0
                      reverify_mult = 0.45 if time_ratio < 0.10 else (0.65 if time_ratio < 0.20 else 0.90)
                  
                  reverify_res = self._uci.get_best_move(
                      time_left_ms=int(clock_ms * reverify_mult),
                      inc_ms=int(incr_ms * reverify_mult),
                      gameover_callback=self._handle_gameover,
                      pv_callback=self._pv_callback,
                      arrow_callback=self.display_arrows,
                      last_move=self._pgn4_info.last_move,
                      multipv=1
                  )
                  if reverify_res and 'best_move' in reverify_res:
                      move = reverify_res['best_move']
                      res = reverify_res
              else:
                  global_verifications = 0
                  MAX_GLOBAL_VERIFICATIONS = 5
                  
                  effective_min_drop = 250
                  danger_buffer = 100
                  
                  # Allow overshooting up to 250 cp past target.
                  # If we are already low, dynamically lower the min bound so a 250cp drop is always mathematically allowed.
                  min_allowed_eval = min(target_cp - 250, num_best_eval - effective_min_drop - 50)
                  max_allowed_eval = num_best_eval - effective_min_drop
                  
                  def is_safe_from_danger_zone(ev):
                      # A move must either cross the target, or stay safely above the danger zone
                      return (ev <= target_cp) or (ev >= target_cp + danger_buffer)
                  
                  valid_blunders_pre_see = []
                  if 'multipv_list' in res:
                      for idx, data in res['multipv_list'].items():
                          if data['score_kind'] == 'cp':
                              ev = data['score_val']
                              if min_allowed_eval <= ev <= max_allowed_eval:
                                  if is_safe_from_danger_zone(ev):
                                      valid_blunders_pre_see.append(data)
                  
                  valid_blunders = []
                  if valid_blunders_pre_see:
                      cand_moves = [c['move'] for c in valid_blunders_pre_see]
                      see_dict = self._uci.get_seelist(fen, cand_moves)
                      
                      for c in valid_blunders_pre_see:
                          if see_dict.get(c['move'], 0) < -200:
                              valid_blunders.append(c)
                  
                  verified_chosen = None
                  
                  if valid_blunders:
                      # PRIORITY SORT for Piece Sacs:
                      # Group 0: Crosses target. Group 1: Doesn't cross.
                      # Tie-breaker: Closeness to target_cp
                      valid_blunders.sort(key=lambda x: (0 if x['score_val'] <= target_cp else 1, abs(x['score_val'] - target_cp)))
                      
                      base_verif_ms = max(100, int(clock_ms * 0.02))
                      multipliers = [1.25, 1.1, 1.0, 0.9, 0.8]
                      tested_blunders = set()
                      
                      for candidate in valid_blunders:
                          if global_verifications >= MAX_GLOBAL_VERIFICATIONS: break
                          
                          cand_move = candidate['move']
                          if cand_move in tested_blunders: continue
                          tested_blunders.add(cand_move)
                          
                          approx_eval = candidate['score_val']
                          mult = multipliers[global_verifications] if global_verifications < len(multipliers) else 0.75
                          verif_movetime_ms = int(base_verif_ms * mult)
                          
                          print(f"[ODDS] Verifying candidate blunder {cand_move} with single-PV search ({verif_movetime_ms}ms)...")
                          
                          verif_res = self._verify_move_safely(cand_move, verif_movetime_ms)
                          global_verifications += 1

                          if verif_res and 'score_val' in verif_res:
                              v_kind = verif_res.get('score_kind', 'cp')
                              v_eval = verif_res.get('score_val', 0)
                              
                              if v_kind == 'mate' and v_eval <= 0:
                                  print(f"[ODDS] Candidate {cand_move} rejected: leads to forced mate ({v_eval}).")
                                  continue
                              
                              if v_kind == 'cp' and (min_allowed_eval <= v_eval <= max_allowed_eval) and is_safe_from_danger_zone(v_eval):
                                  verified_chosen = (cand_move, verif_res, approx_eval, v_eval)
                                  break
                              else:
                                  eval_str = f"{v_eval/100.0:.2f}" if v_kind == 'cp' else f"{v_kind}{v_eval}"
                                  print(f"[ODDS] Candidate {cand_move} rejected: eval ({eval_str}) outside range or in danger zone.")
                          else:
                              print(f"[ODDS] Single-PV verification unavailable for {cand_move}; trying next.")
                              continue

                  if verified_chosen:
                      cand_move, verif_res, approx_eval, v_eval = verified_chosen
                      move = cand_move
                      res = verif_res
                      print(f"[INFO] Tactical piece blunder verified & selected: {move} (Shallow: {approx_eval/100.0:.2f} -> Single-PV Verified: {v_eval/100.0:.2f})")
                      
                      if v_eval <= target_cp:
                          self._odds_achieved = True
                          self._evals.clear()
                          print(f"[INFO] Verified blunder {move} crossed target eval ({v_eval/100.0:.2f} <= {target_cp/100.0:.2f}). Odds target has been achieved!")
                  else:
                      if best_kind == 'cp':
                          # --- STALLING MOVE LOGIC ---
                          print("[INFO] No safe piece-blunder found/verified. Seeking stalling move to avoid progressing...")
                          stalling_candidates = []
                          
                          if 'multipv_list' in res:
                              for idx, data in res['multipv_list'].items():
                                  if str(idx) == '1' and len(res['multipv_list']) > 1:
                                      continue
                                  if data['score_kind'] == 'cp':
                                      ev = data['score_val']
                                      # Stalling moves target the current eval bounds
                                      if (num_best_eval - 200) <= ev <= (num_best_eval + 200):
                                          if is_safe_from_danger_zone(ev):
                                              stalling_candidates.append(data)
                          
                          # PRIORITY SORT for Stalls: Pick the move that best maintains the current evaluation
                          stalling_candidates.sort(key=lambda x: abs(x['score_val'] - num_best_eval))
                          
                          verified_stall = None
                          stall_verif_ms = max(100, int(clock_ms * 0.015))
                          tested_stalls = set()
                          
                          for candidate in stalling_candidates:
                              if verified_stall or global_verifications >= MAX_GLOBAL_VERIFICATIONS: break
                              
                              cand_move = candidate['move']
                              if cand_move in tested_stalls: continue
                              
                              tested_stalls.add(cand_move)
                              approx_eval = candidate['score_val']
                              
                              print(f"[ODDS] Verifying stall candidate {cand_move} (Shallow: {approx_eval/100.0:.2f}) with {stall_verif_ms}ms...")
                              verif_res = self._verify_move_safely(cand_move, stall_verif_ms)
                              global_verifications += 1
                              
                              if verif_res and 'score_val' in verif_res:
                                  v_kind = verif_res.get('score_kind', 'cp')
                                  v_eval = verif_res.get('score_val', 0)
                                  
                                  if v_kind == 'mate' and v_eval <= 0:
                                      print(f"[ODDS] Stall candidate {cand_move} rejected: leads to forced mate against us.")
                                      continue
                                  
                                  if v_kind == 'cp' and (num_best_eval - 200) <= v_eval <= (num_best_eval + 200) and is_safe_from_danger_zone(v_eval):
                                      verified_stall = (cand_move, verif_res, approx_eval, v_eval)
                                      break
                                  else:
                                      eval_str = f"{v_eval/100.0:.2f}" if v_kind == 'cp' else f"{v_kind}{v_eval}"
                                      print(f"[ODDS] Stall candidate {cand_move} rejected: verified eval ({eval_str}) outside range or in danger zone.")
                              else:
                                  print(f"[ODDS] Verification unavailable for {cand_move}; trying next.")
                          
                          if verified_stall:
                              cand_move, verif_res, approx_eval, v_eval = verified_stall
                              move = cand_move
                              res = verif_res
                              print(f"[INFO] Stalling move verified & selected: {move} (Shallow: {approx_eval/100.0:.2f} -> Single-PV Verified: {v_eval/100.0:.2f})")
                              
                              if v_eval <= target_cp:
                                  self._odds_achieved = True
                                  self._evals.clear()
                                  print(f"[INFO] Verified stall move {move} crossed target eval ({v_eval/100.0:.2f} <= {target_cp/100.0:.2f}). Odds target has been achieved!")
                          else:
                              print(f"[INFO] All stall candidates failed verification or unavailable. Playing standard best move: {move}")
                      else:
                          # --- SAFE MATE AVOIDANCE LOGIC ---
                          print(f"[INFO] Current eval is a mate score ({best_eval}). Seeking safe non-mating move...")
                          
                          safe_non_mating_move = None
                          if 'multipv_list' in res:
                              candidates = []
                              for idx, data in res['multipv_list'].items():
                                  kind = data.get('score_kind')
                                  val = data.get('score_val', 0)
                                  
                                  if kind == 'mate': continue
                                  if kind == 'cp' and val < min_allowed_eval: continue
                                  if kind == 'cp' and not is_safe_from_danger_zone(val): continue
                                      
                                  candidates.append(data)
                              
                              # Sort by highest eval to avoid mate safely
                              candidates.sort(key=lambda x: (0 if x['score_val'] <= target_cp else 1, abs(x['score_val'] - target_cp)))
                              
                              verif_ms = max(100, int(clock_ms * 0.015))
                              for candidate in candidates:
                                  if global_verifications >= MAX_GLOBAL_VERIFICATIONS: break

                                  cand_move = candidate['move']
                                  verif_res = self._verify_move_safely(cand_move, verif_ms)
                                  global_verifications += 1
                                  
                                  if verif_res and 'score_val' in verif_res:
                                      v_kind = verif_res.get('score_kind', 'cp')
                                      v_val = verif_res.get('score_val', 0)
                                      
                                      if v_kind == 'cp' and v_val >= min_allowed_eval and is_safe_from_danger_zone(v_val):
                                          safe_non_mating_move = (cand_move, verif_res, v_val)
                                          break
                          
                          if safe_non_mating_move:
                              cand_move, verif_res, v_val = safe_non_mating_move
                              move = cand_move
                              res = verif_res 
                              print(f"[INFO] Safe non-mating move verified & selected: {move} (Verified eval: {v_val/100.0:.2f})")
                              if v_val <= target_cp:
                                  self._odds_achieved = True
                                  self._evals.clear()
                          else:
                              print(f"[INFO] No safe non-mating move available (all other moves lead to loss or mate). Playing standard move: {move}")

          # Draw the final PV arrow locked in right before we play the move
          if args.arrows and 'pv' in res:
              self.display_arrows(res['pv'])

          # Update True evaluation AFTER any possible reverification searches
          is_playing_seriously = not self._odds_mode_active or (self._odds_achieved and not was_odds_blunder_turn)

          if 'score_val' in res:
              self._evals[current_ply] = {
                  'score_kind': res.get('score_kind'),
                  'score_val': res.get('score_val'),
                  'best_move': move,
                  'pv': res.get('pv', []),
                  'active_color': active_color,
                  'fen': fen
              }
              self._check_feedback(current_ply)

          # Guarded evaluation chat relative to Red/Yellow's perspective
          if args.chat_eval and 'score_val' in res and is_playing_seriously:
            team = self._pgn4_info.team
            kind = res['score_kind']
            val = res['score_val']
            depth = res.get('depth', 0)
            
            # Check if evaluation is positive from bot's perspective
            bot_perspective_val = res['score_val']
            if res.get('ponder_hit', False):
                bot_perspective_val = -bot_perspective_val
            is_bot_mating = (bot_perspective_val > 0)

            # Flip relative to our playing perspective
            if team == 'blue_green':
                val = -val
            # Flip active color's perspective on ponder calculations
            if res.get('ponder_hit', False):
                val = -val
                
            if kind == 'cp':
                score_str = f"{val / 100.0:.2f}"
                # score_str = f"{val / 100.0:+.2f}" # Show + sign
                self._api.chat(f'eval: {score_str}, depth: {depth}')
            else:
                score_str = f"M{val}" if val > 0 else f"-M{abs(val)}"
                chat_msg = f'eval: {score_str}, depth: {depth}'
                
                # If a mate is found, append the PV to the chat message, but only if the bot is the one delivering the mate.
                if is_bot_mating and 'pv' in res and isinstance(res['pv'], list):
                    formatted_pv = self._uci.format_pv(fen, res['pv'])
                    pv_str = formatted_pv if formatted_pv else " ".join(res['pv'])
                    chat_msg += f', pv: {pv_str}'
                    
                self._api.chat(chat_msg)

        # self._api.play(move)
        
        # Fix for promotion moves:
        api_move = _format_move_for_api(move)
        if modern:
            if not api_move or not self._submit_vcore(json_response, api_move):
                return False
        else:
            self._api.play(api_move)

        # The arrows stay: they change only when a later PV does

        # Skip pondering if actively searching for bad moves to avoid TT pollution
        if args.ponder and is_playing_seriously:
          # The next player's turn; each later move restarts the ponder search on the real position
          colors = ['r', 'b', 'y', 'g']
          next_color = colors[(colors.index(active_color) + 1) % 4] if active_color in colors else active_color
          self._ponder_on = True
          self._ponder(fen, move, self._move_estimate_ms(json_response, next_color, self._pgn4_info.base_time_ms))
          self._ponder_ply = current_ply + 1

    return False

  def run(self):
    print(f"Connecting to {_SERVER_URL} via polling...")
    log_file = os.path.join(SCRIPT_DIR, "server_dump.txt")
    last_logged_str = None

    while True:
      try:
        # Measure polling round-trip time (RTT)
        start_poll = time.time()
        response = self._api.get_state()
        poll_duration_ms = int((time.time() - start_poll) * 1000)

        # Keep a rolling window of the last 15 polls
        self.recent_latencies.append(poll_duration_ms)
        if len(self.recent_latencies) > 15:
            self.recent_latencies.pop(0)

        if response:
            try:
                current_str = json.dumps(response)
                with open(log_file, "a", encoding="utf-8") as f:
                    if current_str == last_logged_str:
                        f.write('.')
                    else:
                        timestamp = time.strftime("%Y-%m-%d %H:%M:%S")
                        if last_logged_str is not None: f.write("\n")
                        f.write(f"[{timestamp}] {current_str}")
                        last_logged_str = current_str
            except Exception as log_error:
                pass
            self._handle_stream_json(response)
      except Exception as e:
        # Request errors can include the full authenticated URL.
        print("Error in poll loop:", type(e).__name__, '' if isinstance(e, api.requests.RequestException) else str(e))
      time.sleep(0.025)

if __name__ == '__main__':
  Server().run()

# Usage (from the repo root):
# python chesscom/server.py --enable_tablebase false --ponder true --chat_eval true  # normal
# python chesscom/server.py --enable_tablebase false --ponder true --chat_eval true --hints true  # with !hint for opponents
# python chesscom/server.py --enable_tablebase false --ponder true --chat_eval true --fixed_movetime 650  # fast play
# python chesscom/server.py --enable_tablebase false --ponder true --chat_eval true --odds  # odds (uses stockfish_4pc_hce)
# python chesscom/server.py --enable_tablebase false --ponder true --chat_eval true --num_threads 4 --hash_mb 256  # for low resource usage

# todo: make feedback controlled separately from chat_eval. disabled by default unless --enable_move_feedback is passed.