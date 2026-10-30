# v5.6
# A search that outlives get_best_move's timeout is stopped before get_best_move returns (the engine is recreated if
# it does not stop), so its reader thread no longer competes with the next one for the engine's output: a ponder
# thread could read the old search's bestmove as its own and exit while its 'go infinite' ran on, unstoppable, until
# new_game() waited forever for readyok. new_game() now waits at most 15 s for readyok and recreates the engine
# after that, and create_process() reads its own readyok, so no stray readyok is left for a later wait.
#
# Previous in v5.5:
# Arrows wait for a thinking break at the start of each search, then follow every PV (no depth 16 gate):
# get_best_move and ponder take an arrow_callback, held back by DelayedPv for arrow_delay_ms of the move's
# estimated time (estimate_move_ms); pv_callback still gets every PV at once. ponder's move may be None,
# to ponder the given position itself.
#
# Previous in v5.4:
# ponder() takes an optional pv_callback, called with each PV of the ponder search (from depth 16, as in
# get_best_move), so the server can draw arrows while pondering.
#
# Previous in v5.3:
# Moved into chesscom/: the default engine binary is now looked up in the repo root, from any working directory.
#
# Previous in v5.2:
# Added exe_path parameter to UciWrapper to support custom engine binary paths.
# Added new_game() method to send 'ucinewgame' and sync with 'readyok' for hash/heuristic resets.

"""Wrapper for the UCI engine in python."""

from typing import Callable
import time
import os
import subprocess
import threading
import re

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))  # chesscom/
REPO_ROOT = os.path.dirname(SCRIPT_DIR)                  # where the engine binaries are built

def default_exe(name: str = 'stockfish_4pc') -> str:
  """Path of an engine binary in the repo root."""
  return os.path.join(REPO_ROOT, name + ('.exe' if os.name == 'nt' else ''))

# FENs for starting positions.
START_FEN_RBG = "R-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-0-x,x,x,yR,yN,yB,yK,yQ,yB,yN,yR,x,x,x/x,x,x,yP,yP,yP,yP,yP,yP,yP,yP,x,x,x/x,x,x,8,x,x,x/bR,bP,10,gP,gR/bN,bP,10,gP,gN/bB,bP,10,gP,gB/bQ,bP,10,gP,gK/bK,bP,10,gP,gQ/bB,bP,10,gP,gB/bN,bP,10,gP,gN/bR,bP,10,gP,gR/x,x,x,8,x,x,x/x,x,x,rP,rP,rP,rP,rP,rP,rP,rP,x,x,x/x,x,x,rR,rN,rB,rK,rQ,rB,rN,rR,x,x,x"
START_FEN_NEW = "R-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-0-x,x,x,yR,yN,yB,yK,yQ,yB,yN,yR,x,x,x/x,x,x,yP,yP,yP,yP,yP,yP,yP,yP,x,x,x/x,x,x,8,x,x,x/bR,bP,10,gP,gR/bN,bP,10,gP,gN/bB,bP,10,gP,gB/bQ,bP,10,gP,gK/bK,bP,10,gP,gQ/bB,bP,10,gP,gB/bN,bP,10,gP,gN/bR,bP,10,gP,gR/x,x,x,8,x,x,x/x,x,x,rP,rP,rP,rP,rP,rP,rP,rP,x,x,x/x,x,x,rR,rN,rB,rQ,rK,rB,rN,rR,x,x,x"
START_FEN_BYG = "R-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-0-x,x,x,yR,yN,yB,yQ,yK,yB,yN,yR,x,x,x/x,x,x,yP,yP,yP,yP,yP,yP,yP,yP,x,x,x/x,x,x,8,x,x,x/bR,bP,10,gP,gR/bN,bP,10,gP,gN/bB,bP,10,gP,gB/bQ,bP,10,gP,gK/bK,bP,10,gP,gQ/bB,bP,10,gP,gB/bN,bP,10,gP,gN/bR,bP,10,gP,gR/x,x,x,8,x,x,x/x,x,x,rP,rP,rP,rP,rP,rP,rP,rP,x,x,x/x,x,x,rR,rN,rB,rQ,rK,rB,rN,rR,x,x,x"
START_FEN_OLD = "R-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-0-x,x,x,yR,yN,yB,yK,yQ,yB,yN,yR,x,x,x/x,x,x,yP,yP,yP,yP,yP,yP,yP,yP,x,x,x/x,x,x,8,x,x,x/bR,bP,10,gP,gR/bN,bP,10,gP,gN/bB,bP,10,gP,gB/bK,bP,10,gP,gQ/bQ,bP,10,gP,gK/bB,bP,10,gP,gB/bN,bP,10,gP,gN/bR,bP,10,gP,gR/x,x,x,8,x,x,x/x,x,x,rP,rP,rP,rP,rP,rP,rP,rP,x,x,x/x,x,x,rR,rN,rB,rQ,rK,rB,rN,rR,x,x,x"
START_FEN_BY  = "R-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-0-x,x,x,yR,yN,yB,yQ,yK,yB,yN,yR,x,x,x/x,x,x,yP,yP,yP,yP,yP,yP,yP,yP,x,x,x/x,x,x,8,x,x,x/bR,bP,10,gP,gR/bN,bP,10,gP,gN/bB,bP,10,gP,gB/bQ,bP,10,gP,gQ/bK,bP,10,gP,gK/bB,bP,10,gP,gB/bN,bP,10,gP,gN/bR,bP,10,gP,gR/x,x,x,8,x,x,x/x,x,x,rP,rP,rP,rP,rP,rP,rP,rP,x,x,x/x,x,x,rR,rN,rB,rQ,rK,rB,rN,rR,x,x,x"

ARROW_DELAY_SHARE = 0.20     # arrows wait for this share of the move's estimated time...
ARROW_DELAY_MAX_MS = 2500    # ...but never longer than this

def estimate_move_ms(time_left_ms: float = None, inc_ms: float = None, movetime_ms: float = None) -> float:
  """A rough guess of a move's thinking time: a 40th of the clock plus the increment, or the movetime."""
  if time_left_ms is not None:
    return max(time_left_ms / 40.0 + (inc_ms or 0), 500)
  return movetime_ms if movetime_ms is not None else 1000

def arrow_delay_ms(estimated_move_ms: float) -> float:
  """How long a search thinks before its arrows are drawn."""
  return min(ARROW_DELAY_SHARE * estimated_move_ms, ARROW_DELAY_MAX_MS)

class DelayedPv:
  """
  Holds a search's PVs back from `callback` until `delay_ms` has passed, then passes on the latest one at
  once and every later one as it comes. Nothing gets through after close().
  """
  def __init__(self, callback: Callable[[list], None], delay_ms: float):
    self._callback = callback
    self._lock = threading.Lock()
    self._latest = None
    self._open = False
    self._closed = False
    self._timer = threading.Timer(delay_ms / 1000.0, self._open_gate)
    self._timer.daemon = True
    self._timer.start()

  def __call__(self, pv: list):
    with self._lock:
      if self._closed:
        return
      if self._open:
        self._callback(pv)
      else:
        self._latest = pv

  def _open_gate(self):
    with self._lock:
      if self._closed:
        return
      self._open = True
      if self._latest:
        self._callback(self._latest)

  def close(self):
    with self._lock:
      self._closed = True
      self._timer.cancel()

def get_move_response(process, response, pv_callback, gameover_callback):
  for line in iter(process.stdout.readline, ''):
    line = line.strip()
    if not line:
      continue

    # Hide secondary MultiPV lines to keep the terminal readable
    is_secondary_pv = False
    if line.startswith('info '):
        m_multipv = re.search(r'multipv (\d+)', line)
        if m_multipv and int(m_multipv.group(1)) > 1:
            is_secondary_pv = True
            
    if not is_secondary_pv:
        print(line)
    
    if 'Game completed' in line:
      response['gameover'] = True
      if gameover_callback:
        gameover_callback()
        
    # Read UCI evaluation parameters
    if line.startswith('info ') and ' score ' in line:
      # Parse current depth
      m_depth = re.search(r'depth (\d+)', line)
      depth = int(m_depth.group(1)) if m_depth else 0
      
      # Parse valuation values
      m_score = re.search(r'score (cp|mate) ([\-\d]+)', line)
      score_kind = m_score.group(1) if m_score else None
      score_val = int(m_score.group(2)) if m_score else None

      # Parse MultiPV index
      m_multipv = re.search(r'multipv (\d+)', line)
      mpv_idx = int(m_multipv.group(1)) if m_multipv else 1

      if 'multipv_list' not in response:
          response['multipv_list'] = {}

      # Parse principal variation (PV)
      m_pv = re.search(r' pv (.*)', line)
      if m_pv:
        pv = m_pv.group(1).split()
        if len(pv) > 0:
          best_move = pv[0]
          
          # Store every evaluated move in case the odds logic needs a blunder
          if score_kind is not None and score_val is not None:
              response['multipv_list'][mpv_idx] = {
                  'score_kind': score_kind,
                  'score_val': score_val,
                  'move': best_move
              }

          # Only the #1 ranked move triggers standard PV callbacks and variables
          if mpv_idx == 1:
            if pv_callback is not None:
              pv_callback(pv)
            response['score_kind'] = score_kind
            response['score_val'] = score_val
            response['best_move'] = best_move
            response['pv'] = pv
            response['depth'] = depth
            
    # Break immediately when final move token is returned
    if line.startswith('bestmove'):
      m = re.search(r'bestmove (\S+)', line)
      if m:
        if 'best_move' not in response:
            response['best_move'] = m.group(1)
      break

class UciWrapper:

  def __init__(self, num_threads, max_depth, ponder, hash_mb=512, move_overhead_ms=300, exe_path=None):
    self._num_threads = num_threads
    self._hash_mb = hash_mb
    self._move_overhead_ms = move_overhead_ms
    self._exe_path = exe_path or default_exe()
    self._process = None
    self.create_process(num_threads, hash_mb, move_overhead_ms)
    self._max_depth = max_depth
    self._ponder_thread = None
    self._ponder_arrows = None  # the ponder search's DelayedPv
    self._ponder_result = {}
    self._ponder_state = {'ponder_time': 0}
    self._team = None
    self._ponder = ponder

  def create_process(self, num_threads, hash_mb=512, move_overhead_ms=300, exe_path=None):
    if exe_path is not None:
      self._exe_path = exe_path
    exe_name = self._exe_path or default_exe()
    
    self._process = subprocess.Popen(
        [exe_name],
        universal_newlines=True,
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        bufsize=1)
    
    self._process.stdin.write(f'setoption name Threads value {num_threads}\n')
    self._process.stdin.write(f'setoption name Hash value {hash_mb}\n')
    self._process.stdin.write(f'setoption name Move Overhead value {move_overhead_ms}\n')
    self._process.stdin.write('isready\n')
    self._process.stdin.flush()

    # Read this readyok here: left in the pipe, it would end a later readyok wait too early
    for line in iter(self._process.stdout.readline, ''):
      if line.strip() == 'readyok':
        break

  def __del__(self):
    if self._process is not None:
      self._process.terminate()

  def maybe_recreate_process(self):
    if self._process is None or self._process.poll() is not None:
      print('Recreating engine process...')
      self.create_process(self._num_threads, self._hash_mb, self._move_overhead_ms)

  def update_move_overhead(self, move_overhead_ms: int):
    self.maybe_recreate_process()
    self.maybe_stop_ponder_thread()
    if move_overhead_ms != self._move_overhead_ms:
      self._move_overhead_ms = move_overhead_ms
      self._process.stdin.write(f'setoption name Move Overhead value {move_overhead_ms}\n')
      self._process.stdin.flush()
      print(f"[LATENCY] Dynamic Move Overhead updated to {move_overhead_ms}ms")

  def get_seelist(self, fen: str, moves: list) -> dict:
    self.maybe_recreate_process()
    self.maybe_stop_ponder_thread() 
    self.set_position(fen)
    moves_str = " ".join(moves)
    self._process.stdin.write(f'seelist {moves_str}\n')
    self._process.stdin.flush()
    
    see_dict = {}
    for line in iter(self._process.stdout.readline, ''):
        line = line.strip()
        if not line:
            continue
        if line == "seelistok":
            break
        parts = line.split()
        if len(parts) >= 3 and parts[1] == "see":
            see_dict[parts[0]] = int(parts[2])
            
    return see_dict

  def format_pv(self, fen: str, pv_list: list) -> str:
    """Takes a fen and a list of standard UCI moves and returns a formatted LAN string."""
    if not pv_list:
      return ""
    self.maybe_recreate_process()
    self.maybe_stop_ponder_thread() 
    self.set_position(fen)
    moves_str = " ".join(pv_list)
    self._process.stdin.write(f'format_pv {moves_str}\n')
    self._process.stdin.flush()
    
    for line in iter(self._process.stdout.readline, ''):
      line = line.strip()
      if not line:
        continue
      if line.startswith("pv_formatted"):
        return line[len("pv_formatted"):].strip()
      if line.startswith("Unknown command:"):
        return moves_str
            
    return moves_str # Fallback in case of failure

  # def maybe_stop_ponder_thread(self):
  #   if self._ponder_thread is not None and self._ponder_thread.is_alive():
  #     self._process.stdin.write('stop\n')
  #     self._process.stdin.flush()
  #     self._ponder_thread.join()  # Wait cleanly for the worker thread to exit
  #     self._ponder_thread = None

  def maybe_stop_ponder_thread(self):
    if self._ponder_arrows is not None:
      self._ponder_arrows.close()
      self._ponder_arrows = None
    if self._ponder_thread is not None and self._ponder_thread.is_alive():
      self._process.stdin.write('stop\n')
      self._process.stdin.flush()
      
      # Wait up to 5 seconds for the engine to cleanly stop
      self._ponder_thread.join(timeout=5.0)
      
      if self._ponder_thread.is_alive():
          print("[WARNING] Ponder thread did not stop in time! Engine may be deadlocked. Recreating process.")
          self._kill_and_recreate()

      self._ponder_thread = None

  def _kill_and_recreate(self):
    """Replaces a stuck engine. Threads reading the old one's output see EOF and exit."""
    self._process.kill()  # Forcefully terminate the stuck engine
    self._process.wait()  # Reap the zombie process
    self.create_process(self._num_threads, self._hash_mb, self._move_overhead_ms)

  def _wait_readyok(self, timeout_sec: float) -> bool:
    """Waits at most timeout_sec for readyok. On False the caller must recreate the engine: that ends the reader
    thread (it holds the old process), which would otherwise compete with later readers."""
    process = self._process
    ready = threading.Event()

    def read():
      for line in iter(process.stdout.readline, ''):
        if line.strip() == 'readyok':
          ready.set()
          return

    threading.Thread(target=read, daemon=True).start()
    return ready.wait(timeout_sec)

  def new_game(self):
    """Signals UCI engine to reset TT, history tables, and internal state."""
    self.maybe_recreate_process()
    self.maybe_stop_ponder_thread()
    self._process.stdin.write('ucinewgame\n')
    self._process.stdin.write('isready\n')
    self._process.stdin.flush()

    # Wait for readyok to ensure memory reallocation completes. The engine answers only once no search is
    # running, so a search nothing can stop would make this wait forever.
    if not self._wait_readyok(15.0):
      print("[WARNING] No readyok 15 s after ucinewgame! Engine may be deadlocked. Recreating process.")
      self._kill_and_recreate()

  def set_team(self, team):
    self._team = team

  def ponder(self, fen: str, move: str, gameover_callback, arrow_callback: Callable[[list], None] = None,
             estimated_move_ms: float = 1000):
    """Searches fen after move (or fen itself when move is None) until stopped."""
    if self._ponder_thread is not None and self._ponder_thread.is_alive():
      return

    print('Pondering...')
    self.set_position(fen, [move] if move else None)
    self._process.stdin.write('go infinite\n')
    self._process.stdin.flush()

    self._ponder_result = {}
    self._ponder_state['ponder_time'] = 0
    start = time.time()
    if arrow_callback is not None:
      self._ponder_arrows = DelayedPv(arrow_callback, arrow_delay_ms(estimated_move_ms))
    arrows = self._ponder_arrows

    def on_ponder_pv(pv):
      self._ponder_state['ponder_time'] = time.time() - start
      if arrows is not None:
        arrows(pv)

    self._ponder_thread = threading.Thread(
        target=get_move_response,
        args=(self._process, self._ponder_result, on_ponder_pv, gameover_callback))
    self._ponder_thread.start()

  def set_position(self, fen: str, moves: list = None):
    self.maybe_recreate_process()
    self.maybe_stop_ponder_thread()
    fen = fen.replace('\n', '')
    parts = [f'position fen {fen}']
    if moves:
      parts.append('moves')
      parts.extend(moves)
    msg = ' '.join(parts)
    self._process.stdin.write(msg + '\n')
    self._process.stdin.flush()

  def get_best_move(
      self,
      time_limit_ms: int = None,
      gameover_callback: Callable[[], None] = None,
      pv_callback: Callable[[list], None] = None,
      last_move: str = None,
      time_left_ms: int = None,
      inc_ms: int = None,
      movetime_ms: int = None,
      nodes: int = None,
      multipv: int = 1,
      searchmoves: list = None,
      arrow_callback: Callable[[list], None] = None):

    self.maybe_recreate_process()
    self.maybe_stop_ponder_thread()

    # Pass MultiPV setting to standard input
    self._process.stdin.write(f'setoption name MultiPV value {multipv}\n')

    # Calculate an estimated move time to validate ponder hit safety, and for the arrows' thinking break
    if time_left_ms is not None and inc_ms is not None:
        estimated_move_ms = estimate_move_ms(time_left_ms, inc_ms)
    else:
        estimated_move_ms = estimate_move_ms(movetime_ms=movetime_ms if movetime_ms is not None else time_limit_ms)

    # ===== moving instantly is bad, hence commented out =====
    # if (self._ponder
    #     and last_move is not None
    #     and 1000 * self._ponder_state['ponder_time'] >= 1.5 * estimated_move_ms
    #     and 'best_move' in self._ponder_result
    #     and last_move == self._ponder_result['best_move']
    #     and len(self._ponder_result.get('pv', [])) >= 2):
    #   print('Ponder hit!')
    #   response = dict(self._ponder_result)
    #   response['best_move'] = response['pv'][1]
    #   response['pv'] = response['pv'][1:]
    #   response['ponder_hit'] = True
    #   return response
    # ========================================================
    start = time.time()

    msg = 'go'
    if time_left_ms is not None and inc_ms is not None:
        # Feed all 4 clocks with the active player's time limit
        # The engine will figure out whose turn it is and drop the rest.
        msg += f' rtime {time_left_ms} btime {time_left_ms} ytime {time_left_ms} gtime {time_left_ms}'
        msg += f' rinc {inc_ms} binc {inc_ms} yinc {inc_ms} ginc {inc_ms}'
    else:
        # Revert to standard movetime
        actual_movetime = movetime_ms if movetime_ms is not None else time_limit_ms
        if actual_movetime is not None:
            # We buffer it by 50ms here so python doesn't timeout before the engine
            safe_movetime = max(actual_movetime - 50, 10)
            msg += f' movetime {safe_movetime}'

    if self._max_depth is not None:
      msg += f' depth {self._max_depth}'

    if nodes is not None and nodes > 0:
      msg += f' nodes {nodes}'

    # Append searchmoves to UCI go command if provided
    if searchmoves:
        if isinstance(searchmoves, list):
            sm_str = " ".join(searchmoves)
        else:
            sm_str = str(searchmoves)
        msg += f' searchmoves {sm_str}'
      
    self._process.stdin.write(msg + '\n')
    self._process.stdin.flush()

    response = {}
    arrows = DelayedPv(arrow_callback, arrow_delay_ms(estimated_move_ms)) if arrow_callback is not None else None
    on_pv = pv_callback
    if arrows is not None:
      def on_pv(pv):
        if pv_callback is not None:
          pv_callback(pv)
        arrows(pv)
    t = threading.Thread(
        target=get_move_response,
        args=(self._process, response, on_pv, gameover_callback))
    t.start()
    
    # Configure the python thread timeout slightly larger than the expected thinking time
    if time_left_ms is not None:
        timeout_sec = time_left_ms / 1000.0 + 10.0
    else:
        actual_movetime = movetime_ms if movetime_ms is not None else time_limit_ms
        timeout_sec = (actual_movetime / 1000.0) + 5.0 if actual_movetime is not None else 10.0

    t.join(timeout_sec)
    if arrows is not None:
      arrows.close()

    if t.is_alive():
      # Stop the search before returning: left running, its thread would keep reading the engine's output
      print('Warning: UCI subprocess timed out. Stopping the search.')
      self._process.stdin.write('stop\n')
      self._process.stdin.flush()
      t.join(timeout=5.0)  # t reads the bestmove and exits
      if t.is_alive():
        print("[WARNING] Search did not stop in time! Engine may be deadlocked. Recreating process.")
        self._kill_and_recreate()

    if not response.get('gameover') and 'best_move' not in response:
      raise ValueError('Best move not found in process response:', response)
      
    return response