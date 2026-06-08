#!/usr/bin/env python3
"""
Small 4PC self-play arena for comparing candidate UCI parameters.

The arena plays paired games from the same opening. In one game the candidate
controls RY and in the paired game it controls BG.
"""

from __future__ import annotations

import argparse
import json
import os
import queue
import random
import subprocess
import sys
import threading
import time
from dataclasses import dataclass
from pathlib import Path
from typing import Any


REPO_ROOT = Path(__file__).resolve().parents[1]
DEFAULT_ENGINE = REPO_ROOT / "stockfish_4pc"
TURN_ORDER = ["red", "blue", "yellow", "green"]
TEAM_BY_COLOR = {
    "red": "ry",
    "yellow": "ry",
    "blue": "bg",
    "green": "bg",
}


class EngineError(RuntimeError):
    pass


@dataclass
class SearchResult:
    bestmove: str | None
    last_info: dict[str, Any]


@dataclass
class StartPosition:
    fen: str | None
    opening_moves: list[str]
    source: str


@dataclass
class ArenaConfig:
    engine: Path
    hash_mb: int
    threads: int
    limit_kind: str
    limit_value: int
    search_timeout: float
    max_plies: int
    opening_plies: int
    fens: list[str]
    out: Path | None
    feedback: str


class UciEngine:
    def __init__(
        self,
        path: Path,
        *,
        label: str,
        options: dict[str, int | bool],
        hash_mb: int,
        threads: int,
    ) -> None:
        self.path = path
        self.label = label
        self._queue: queue.Queue[str] = queue.Queue()
        self._closed = False
        self.proc = subprocess.Popen(
            [str(path)],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.DEVNULL,
            text=True,
            bufsize=1,
            cwd=str(path.parent),
            env=os.environ.copy(),
        )
        self._reader = threading.Thread(target=self._read_loop, daemon=True)
        self._reader.start()
        self.send("uci")
        self.wait_for("uciok", timeout=30)
        self.send(f"setoption name Hash value {hash_mb}")
        self.send(f"setoption name Threads value {threads}")
        for name, value in sorted(options.items()):
            text = "true" if value is True else "false" if value is False else str(int(value))
            self.send(f"setoption name {name} value {text}")
        self.sync()

    def __enter__(self) -> "UciEngine":
        return self

    def __exit__(self, exc_type: object, exc: object, tb: object) -> None:
        self.close()

    def _read_loop(self) -> None:
        assert self.proc.stdout is not None
        for raw in self.proc.stdout:
            line = raw.strip()
            if line:
                self._queue.put(line)

    def send(self, command: str) -> None:
        if self._closed:
            raise EngineError(f"{self.label} is closed")
        if self.proc.stdin is None:
            raise EngineError(f"{self.label} stdin is closed")
        self.proc.stdin.write(command + "\n")
        self.proc.stdin.flush()

    def read_line(self, timeout: float) -> str:
        try:
            return self._queue.get(timeout=timeout)
        except queue.Empty as exc:
            raise TimeoutError(f"{self.label} timed out") from exc

    def wait_for(self, prefix: str, timeout: float) -> str:
        deadline = time.time() + timeout
        while True:
            remaining = deadline - time.time()
            if remaining <= 0:
                raise TimeoutError(f"{self.label} timed out waiting for {prefix}")
            line = self.read_line(remaining)
            if line.startswith(prefix):
                return line

    def sync(self) -> None:
        self.send("isready")
        self.wait_for("readyok", timeout=30)

    def new_game(self) -> None:
        self.send("ucinewgame")
        self.sync()

    def set_position(self, moves: list[str], fen: str | None) -> None:
        command = f"position fen {fen}" if fen else "position startpos"
        if moves:
            command += " moves " + " ".join(moves)
        self.send(command)

    def legal_moves(self, moves: list[str], fen: str | None) -> list[str]:
        self.set_position(moves, fen)
        self.send("legalmoves")
        line = self.wait_for("legalmoves", timeout=30)
        parts = line.split(maxsplit=1)
        return [] if len(parts) == 1 else parts[1].split()

    def game_result(self, moves: list[str], fen: str | None) -> str:
        self.set_position(moves, fen)
        self.send("gameresult")
        line = self.wait_for("gameresult", timeout=30)
        parts = line.split(maxsplit=1)
        return parts[1] if len(parts) > 1 else "unknown"

    def search(
        self,
        moves: list[str],
        fen: str | None,
        limit_kind: str,
        limit_value: int,
        timeout: float,
    ) -> SearchResult:
        self.set_position(moves, fen)
        self.send(f"go {limit_kind} {limit_value}")
        deadline = time.time() + timeout
        last_info: dict[str, Any] = {}
        while True:
            remaining = deadline - time.time()
            if remaining <= 0:
                try:
                    self.send("stop")
                except (BrokenPipeError, OSError):
                    pass
                raise TimeoutError(f"{self.label} search timed out")
            line = self.read_line(min(remaining, 1.0))
            if line.startswith("info "):
                last_info.update(parse_info(line))
            elif line.startswith("bestmove"):
                parts = line.split()
                move = parts[1] if len(parts) > 1 else None
                if move in (None, "(none)", "0000"):
                    move = None
                return SearchResult(bestmove=move, last_info=last_info)

    def close(self) -> None:
        if self._closed:
            return
        self._closed = True
        try:
            self.send_raw("quit")
        except (BrokenPipeError, OSError):
            pass
        try:
            self.proc.wait(timeout=2)
        except subprocess.TimeoutExpired:
            self.proc.kill()

    def send_raw(self, command: str) -> None:
        if self.proc.stdin is not None:
            self.proc.stdin.write(command + "\n")
            self.proc.stdin.flush()


def parse_info(line: str) -> dict[str, Any]:
    parts = line.split()
    info: dict[str, Any] = {}
    i = 1
    while i < len(parts):
        key = parts[i]
        if key in {"depth", "seldepth", "nodes", "nps", "hashfull", "time"} and i + 1 < len(parts):
            try:
                info[key] = int(parts[i + 1])
            except ValueError:
                pass
            i += 2
        elif key == "score" and i + 2 < len(parts):
            score_type = parts[i + 1]
            try:
                info["score"] = {"type": score_type, "value": int(parts[i + 2])}
            except ValueError:
                pass
            i += 3
        elif key == "pv":
            info["pv"] = parts[i + 1 :]
            break
        else:
            i += 1
    return info


def load_options(path: str | None, overrides: list[str]) -> dict[str, int | bool]:
    values: dict[str, int | bool] = {}
    if path:
        raw = json.loads(Path(path).read_text())
        if isinstance(raw, dict) and "values" in raw:
            raw = raw["values"]
        if not isinstance(raw, dict):
            raise ValueError(f"Option file must be an object: {path}")
        for name, value in raw.items():
            values[str(name)] = parse_option_value(value)
    for item in overrides:
        if "=" not in item:
            raise ValueError(f"Expected NAME=VALUE option, got: {item}")
        name, value = item.split("=", 1)
        values[name] = parse_option_value(value)
    return values


def parse_option_value(value: Any) -> int | bool:
    if isinstance(value, bool):
        return value
    if isinstance(value, int):
        return value
    text = str(value).strip().lower()
    if text in {"true", "false"}:
        return text == "true"
    return int(text)


def load_fens(path: str | None) -> list[str]:
    if not path:
        return []
    fens: list[str] = []
    seen: set[str] = set()
    for raw in Path(path).read_text().splitlines():
        line = raw.strip()
        if not line or line.startswith("#") or line in seen:
            continue
        seen.add(line)
        fens.append(line)
    return fens


def fen_turn_index(fen: str | None) -> int:
    if not fen:
        return 0
    token = fen.split("-", 1)[0].strip().lower()
    return {"r": 0, "b": 1, "y": 2, "g": 3}.get(token[:1], 0)


def generate_start(config: ArenaConfig, rng: random.Random) -> StartPosition:
    fen = rng.choice(config.fens) if config.fens else None
    moves: list[str] = []
    if config.opening_plies <= 0:
        return StartPosition(fen=fen, opening_moves=moves, source="fen" if fen else "startpos")
    with UciEngine(config.engine, label="opening", options={}, hash_mb=config.hash_mb, threads=1) as arbiter:
        for _ in range(config.opening_plies):
            legal = arbiter.legal_moves(moves, fen)
            if not legal:
                break
            moves.append(rng.choice(legal))
    return StartPosition(fen=fen, opening_moves=moves, source="fen" if fen else "startpos")


def score_for_result(result: str, candidate_team: str) -> float:
    if result == "draw":
        return 0.5
    if result == "ry_win":
        return 1.0 if candidate_team == "ry" else 0.0
    if result == "bg_win":
        return 1.0 if candidate_team == "bg" else 0.0
    return 0.5


def play_game(
    config: ArenaConfig,
    baseline_options: dict[str, int | bool],
    candidate_options: dict[str, int | bool],
    candidate_team: str,
    start: StartPosition,
    game_id: str,
) -> dict[str, Any]:
    ry_options = candidate_options if candidate_team == "ry" else baseline_options
    bg_options = candidate_options if candidate_team == "bg" else baseline_options
    moves = list(start.opening_moves)
    start_turn = fen_turn_index(start.fen)
    record: dict[str, Any] = {
        "game_id": game_id,
        "candidate_team": candidate_team,
        "start_source": start.source,
        "fen": start.fen,
        "opening": list(start.opening_moves),
        "moves": list(moves),
        "result": "draw",
        "candidate_score": 0.5,
        "termination": "unknown",
    }
    with UciEngine(config.engine, label=f"{game_id}:RY", options=ry_options, hash_mb=config.hash_mb, threads=config.threads) as ry_engine, \
         UciEngine(config.engine, label=f"{game_id}:BG", options=bg_options, hash_mb=config.hash_mb, threads=config.threads) as bg_engine, \
         UciEngine(config.engine, label=f"{game_id}:arbiter", options={}, hash_mb=config.hash_mb, threads=1) as arbiter:
        for engine in (ry_engine, bg_engine, arbiter):
            engine.new_game()
        while len(moves) < config.max_plies:
            result = arbiter.game_result(moves, start.fen)
            if result != "ongoing":
                record.update({
                    "moves": list(moves),
                    "result": result,
                    "candidate_score": score_for_result(result, candidate_team),
                    "termination": "game_result",
                })
                return record

            legal = arbiter.legal_moves(moves, start.fen)
            if not legal:
                record.update({
                    "moves": list(moves),
                    "result": "draw",
                    "candidate_score": 0.5,
                    "termination": "no_legal_moves",
                })
                return record

            color = TURN_ORDER[(start_turn + len(moves)) % 4]
            team = TEAM_BY_COLOR[color]
            engine = ry_engine if team == "ry" else bg_engine
            role = "candidate" if team == candidate_team else "baseline"

            if len(legal) == 1:
                bestmove = legal[0]
            else:
                try:
                    search = engine.search(
                        moves,
                        start.fen,
                        config.limit_kind,
                        config.limit_value,
                        config.search_timeout,
                    )
                except TimeoutError:
                    winner = "bg_win" if team == "ry" else "ry_win"
                    record.update({
                        "moves": list(moves),
                        "result": winner,
                        "candidate_score": score_for_result(winner, candidate_team),
                        "termination": f"{role}_timeout",
                    })
                    return record
                bestmove = search.bestmove
                if bestmove is None:
                    winner = "bg_win" if team == "ry" else "ry_win"
                    record.update({
                        "moves": list(moves),
                        "result": winner,
                        "candidate_score": score_for_result(winner, candidate_team),
                        "termination": f"{role}_no_move",
                        "last_info": search.last_info,
                    })
                    return record

            if bestmove not in legal:
                winner = "bg_win" if team == "ry" else "ry_win"
                record.update({
                    "moves": list(moves),
                    "result": winner,
                    "candidate_score": score_for_result(winner, candidate_team),
                    "termination": f"{role}_illegal_{bestmove}",
                    "legal": legal,
                })
                return record

            moves.append(bestmove)
            if config.feedback == "moves":
                print(f"{game_id}: ply {len(moves):03d} {color} {team.upper()} {role} -> {bestmove}", flush=True)

    record.update({
        "moves": list(moves),
        "result": "draw",
        "candidate_score": 0.5,
        "termination": "max_plies",
    })
    return record


def append_jsonl(path: Path | None, payload: dict[str, Any]) -> None:
    if path is None:
        return
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("a", encoding="utf-8") as f:
        f.write(json.dumps(payload, sort_keys=True) + "\n")


def run_arena(args: argparse.Namespace) -> int:
    baseline_options = load_options(args.baseline, args.baseline_option)
    candidate_options = load_options(args.candidate, args.candidate_option)
    config = ArenaConfig(
        engine=Path(args.engine).resolve(),
        hash_mb=args.hash,
        threads=args.threads,
        limit_kind=args.limit_kind,
        limit_value=args.limit_value,
        search_timeout=args.timeout,
        max_plies=args.max_plies,
        opening_plies=args.opening_plies,
        fens=load_fens(args.fens),
        out=Path(args.out) if args.out else None,
        feedback=args.feedback,
    )
    rng = random.Random(args.seed)
    records: list[dict[str, Any]] = []
    for pair_idx in range(1, args.pairs + 1):
        start = generate_start(config, rng)
        for candidate_team in ("ry", "bg"):
            game_id = f"pair{pair_idx:04d}-{candidate_team}"
            record = play_game(
                config,
                baseline_options,
                candidate_options,
                candidate_team,
                start,
                game_id,
            )
            records.append(record)
            append_jsonl(config.out, record)
            print(
                f"{game_id}: result={record['result']} "
                f"candidate_score={record['candidate_score']:.1f} "
                f"termination={record['termination']}",
                flush=True,
            )
    score = sum(float(r["candidate_score"]) for r in records) / max(1, len(records))
    print(f"Candidate score: {score:.3f} over {len(records)} games", flush=True)
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(description="Run paired 4PC candidate-vs-baseline arena games")
    parser.add_argument("--engine", default=str(DEFAULT_ENGINE))
    parser.add_argument("--baseline", default="", help="JSON object or {'values': object} baseline options")
    parser.add_argument("--candidate", default="", help="JSON object or {'values': object} candidate options")
    parser.add_argument("--baseline-option", action="append", default=[], metavar="NAME=VALUE")
    parser.add_argument("--candidate-option", action="append", default=[], metavar="NAME=VALUE")
    parser.add_argument("--pairs", type=int, default=1)
    parser.add_argument("--nodes", dest="limit_value", type=int, default=None)
    parser.add_argument("--movetime", dest="movetime", type=int, default=None)
    parser.add_argument("--max-plies", type=int, default=200)
    parser.add_argument("--opening-plies", type=int, default=4)
    parser.add_argument("--fens", default="")
    parser.add_argument("--hash", type=int, default=16)
    parser.add_argument("--threads", type=int, default=1)
    parser.add_argument("--timeout", type=float, default=30.0)
    parser.add_argument("--seed", type=int, default=1)
    parser.add_argument("--out", default="arena/games.jsonl")
    parser.add_argument("--feedback", choices=("summary", "moves"), default="summary")
    args = parser.parse_args()
    if args.movetime is not None and args.limit_value is not None:
        parser.error("Use either --nodes or --movetime, not both")
    if args.movetime is not None:
        args.limit_kind = "movetime"
        args.limit_value = args.movetime
    else:
        args.limit_kind = "nodes"
        args.limit_value = args.limit_value if args.limit_value is not None else 10000
    return run_arena(args)


if __name__ == "__main__":
    sys.exit(main())
