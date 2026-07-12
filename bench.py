#!/usr/bin/env python3
import argparse
import os
import queue
import random
import re
import statistics
import subprocess
import sys
import threading
import time
from dataclasses import dataclass
from pathlib import Path
from typing import Callable, Dict, Iterable, List, Optional, Sequence, Tuple


DEFAULT_FENS = [
    "startpos",
    "R-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-1-{'enPassant':('','c5:d5','','')}-x,x,x,yR,7,x,x,x/x,x,x,yP,1,yP,1,yQ,yP,yP,yP,x,x,x/x,x,x,1,yP,yN,1,yP,3,x,x,x/bR,bP,4,yP,5,gP,gR/1,yB,2,yB,1,rP,rP,3,gP,2/1,bP,bN,3,yR,3,yN,gN,gP,1/1,bB,5,bQ,1,bP,2,gP,gK/bK,bP,10,gP,1/bB,1,bP,5,yK,3,gP,gB/bN,1,gQ,bP,7,gP,1,gN/bR,bP,1,rP,gB,4,rP,2,gP,gR/x,x,x,rN,1,rP,1,rB,rN,2,x,x,x/x,x,x,1,rP,3,rP,rB,rP,x,x,x/x,x,x,rR,2,rQ,rK,2,rR,x,x,x",
    "G-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-0-{'enPassant':('j3','c4','','')}-x,x,x,yR,yN,yB,yK,yQ,1,yN,yR,x,x,x/x,x,x,yP,yP,yP,yP,1,yP,yP,yP,x,x,x/x,x,x,4,yP,3,x,x,x/bR,bP,10,gP,gR/1,bP,10,gP,1/bB,bP,bN,8,gN,gP,gB/bQ,bP,10,gP,gK/bK,bP,10,gP,gQ/bB,bP,bN,9,gP,gB/1,bP,10,gP,gN/bR,2,bP,5,rP,gP,2,gR/x,x,x,2,rN,2,rN,yB,1,x,x,x/x,x,x,rP,rP,rP,rP,rP,rP,1,rP,x,x,x/x,x,x,rR,1,rB,rQ,rK,rB,1,rR,x,x,x",
    "B-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-0-{'enPassant':('d3:d4','','','')}-x,x,x,yR,yN,yB,yK,yQ,yB,yN,yR,x,x,x/x,x,x,yP,yP,yP,yP,yP,yP,yP,yP,x,x,x/x,x,x,8,x,x,x/bR,bP,10,gP,gR/bN,bP,10,gP,gN/bB,bP,10,gP,gB/bQ,bP,10,gP,gK/1,bP,10,gP,gQ/bB,bP,10,gP,gB/bN,bP,bK,9,gP,gN/bR,1,bP,rP,8,gP,gR/x,x,x,8,x,x,x/x,x,x,1,rP,rP,rP,rP,rP,rP,rP,x,x,x/x,x,x,rR,rN,rB,rQ,rK,rB,rN,rR,x,x,x",
    "Y-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-1-x,x,x,yR,yN,yB,yK,yQ,yB,yN,yR,x,x,x/x,x,x,yP,yP,yP,yP,yP,1,yP,yP,x,x,x/x,x,x,5,yP,2,x,x,x/bR,bP,10,gP,gR/bN,bP,10,gP,gN/bB,bP,10,gP,gB/1,bP,9,gP,1,gK/bK,bQ,bP,9,rQ,gQ/bB,bP,10,gP,gB/bN,bP,10,gP,gN/bR,bP,10,gP,gR/x,x,x,4,rP,3,x,x,x/x,x,x,rP,rP,rP,rP,1,rP,rP,rP,x,x,x/x,x,x,rR,rN,rB,1,rK,rB,rN,rR,x,x,x",
    "R-0,0,0,0-1,1,1,1-1,1,1,1-0,0,0,0-0-x,x,x,1,yK,6,x,x,x/x,x,x,8,x,x,x/x,x,x,8,x,x,x/13,bK/14/14/14/14/4,rK,2,rR,3,bQ,2/14/14/x,x,x,8,x,x,x/x,x,x,8,x,x,x/x,x,x,3,gK,4,x,x,x",
    "Y-0,0,0,0-1,0,0,1-1,0,0,1-0,0,0,0-1-x,x,x,1,yK,yR,2,yB,yN,yR,x,x,x/x,x,x,yP,yP,2,yP,1,yP,yP,x,x,x/x,x,x,bP,2,yP,1,yP,2,x,x,x/4,bR,yP,2,yB,gP,3,gR/1,bP,10,gP,1/2,bN,8,gN,gP,1/1,bP,9,gP,1,gK/bK,bQ,bP,9,gP,1/bB,1,bN,7,gB,1,gP,gB/2,rN,8,gP,2/bR,bP,1,rP,5,yQ,2,gP,gR/x,x,x,2,rP,1,rP,rN,2,x,x,x/x,x,x,1,rP,1,rP,1,rP,rP,rP,x,x,x/x,x,x,rR,1,rB,1,rK,2,rR,x,x,x",
]


PERFT_NODES_RE = re.compile(r"Nodes searched:\s*(\d+)")
PERFT_TIME_RE = re.compile(r"Time taken:\s*([0-9.eE+-]+)s")
SEARCH_NODES_RE = re.compile(r"\bnodes\s+(\d+)\b")
SEARCH_TIME_RE = re.compile(r"\btime\s+(\d+)\b")
SEARCH_NPS_RE = re.compile(r"\bnps\s+(\d+)\b")


class BenchError(Exception):
    pass


@dataclass(frozen=True)
class EngineSpec:
    label: str
    path: Path


@dataclass
class Sample:
    nodes: int
    time_s: float
    positions: int

    @property
    def nps(self) -> float:
        return self.nodes / self.time_s if self.time_s > 0 else 0.0


@dataclass
class PhaseResult:
    name: str
    depth: int
    positions: int
    iterations: int
    samples: Dict[str, List[Sample]]
    failures: List[str]


class EngineProcess:
    def __init__(self, engine: EngineSpec, timeout: float, verbose: bool = False) -> None:
        self.engine = engine
        self.timeout = timeout
        self.verbose = verbose
        self.lines: "queue.Queue[Optional[str]]" = queue.Queue()
        self.process = subprocess.Popen(
            [str(engine.path)],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            bufsize=1,
        )
        self.reader = threading.Thread(target=self._read_stdout, daemon=True)
        self.reader.start()

    def _read_stdout(self) -> None:
        assert self.process.stdout is not None
        try:
            for line in self.process.stdout:
                self.lines.put(line.rstrip("\n"))
        finally:
            self.lines.put(None)

    def send(self, command: str) -> None:
        if self.process.poll() is not None:
            raise BenchError(f"{self.engine.label} exited before command: {command}")
        if self.verbose:
            print(f"    >> {command}")
        assert self.process.stdin is not None
        self.process.stdin.write(command + "\n")
        self.process.stdin.flush()

    def read_line(self, timeout: float) -> Optional[str]:
        try:
            line = self.lines.get(timeout=timeout)
        except queue.Empty:
            if self.process.poll() is not None:
                raise BenchError(f"{self.engine.label} exited unexpectedly")
            return ""
        if line is not None and self.verbose:
            print(f"    << {line}")
        return line

    def read_until(
        self,
        predicate: Callable[[str], bool],
        context: str,
        timeout: Optional[float] = None,
    ) -> None:
        deadline = time.monotonic() + (timeout if timeout is not None else self.timeout)
        while True:
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                raise BenchError(f"{self.engine.label} timed out waiting for {context}")

            line = self.read_line(min(0.25, remaining))
            if line is None:
                raise BenchError(f"{self.engine.label} closed stdout while waiting for {context}")
            if line == "":
                continue
            if predicate(line.strip()):
                return

    def close(self) -> None:
        if self.process.poll() is None:
            try:
                self.send("quit")
            except Exception:
                pass
            try:
                self.process.wait(timeout=2)
            except subprocess.TimeoutExpired:
                self.process.kill()
                self.process.wait()


def int_with_commas(value: float) -> str:
    return f"{int(round(value)):,}"


def configure_output() -> None:
    try:
        sys.stdout.reconfigure(line_buffering=True)
    except AttributeError:
        pass


def format_seconds(value: float) -> str:
    return f"{value:.3f}"


def load_fens(path: Optional[Path], limit: Optional[int]) -> List[str]:
    if path is None:
        fens = list(DEFAULT_FENS)
    else:
        fens = [
            line.strip()
            for line in path.read_text(encoding="utf-8").splitlines()
            if line.strip() and not line.lstrip().startswith("#")
        ]
    if limit is not None:
        fens = fens[:limit]
    if not fens:
        raise SystemExit("No FENs to benchmark")
    return fens


def default_engines() -> List[str]:
    candidates = ["./stockfish_4pc", "./stockfish_4pc_tuned"]
    existing = [path for path in candidates if Path(path).exists()]
    if existing:
        return existing
    return ["./stockfish_4pc"]


def parse_engine(spec: str) -> EngineSpec:
    if "=" in spec:
        label, raw_path = spec.split("=", 1)
        label = label.strip()
    else:
        raw_path = spec
        label = Path(spec).name

    path = Path(raw_path).expanduser()
    if not path.is_absolute():
        path = Path.cwd() / path
    path = path.resolve()

    if not path.exists():
        raise SystemExit(f"Engine not found: {path}")
    if not os.access(str(path), os.X_OK):
        raise SystemExit(f"Engine is not executable: {path}")
    if not label:
        raise SystemExit(f"Missing engine label for: {spec}")

    return EngineSpec(label=label, path=path)


def position_command(fen: str) -> str:
    return "position startpos" if fen == "startpos" else f"position fen {fen}"


def initialize_engine(proc: EngineProcess, hash_mb: int, threads: int) -> None:
    proc.send("uci")
    proc.read_until(has_uciok, "uciok")
    proc.send(f"setoption name Hash value {hash_mb}")
    proc.send(f"setoption name Threads value {threads}")
    wait_ready(proc)


def has_uciok(line: str) -> bool:
    # Some local 4PC builds print uciok without a newline after the final option.
    return line == "uciok" or line.endswith("uciok")


def wait_ready(proc: EngineProcess) -> None:
    proc.send("isready")
    proc.read_until(lambda line: line == "readyok", "readyok")


def clear_for_search(proc: EngineProcess, clear_hash: bool) -> None:
    proc.send("ucinewgame")
    if clear_hash:
        proc.send("setoption name Clear Hash")
    wait_ready(proc)


def run_warmup(proc: EngineProcess, depth: int) -> None:
    if depth <= 0:
        return
    proc.send("position startpos")
    proc.send(f"go depth {depth}")
    proc.read_until(lambda line: line.startswith("bestmove "), "warmup bestmove")


def run_perft_position(proc: EngineProcess, fen: str, depth: int) -> Sample:
    nodes: Optional[int] = None
    time_s: Optional[float] = None

    proc.send(position_command(fen))
    start = time.perf_counter()
    proc.send(f"go perft {depth}")

    def done(line: str) -> bool:
        nonlocal nodes, time_s
        node_match = PERFT_NODES_RE.search(line)
        if node_match:
            nodes = int(node_match.group(1))
        time_match = PERFT_TIME_RE.search(line)
        if time_match:
            time_s = float(time_match.group(1))
        return nodes is not None and time_s is not None

    proc.read_until(done, f"perft depth {depth}")

    elapsed = time.perf_counter() - start
    assert nodes is not None
    measured_time = time_s if time_s and time_s > 0 else elapsed
    return Sample(nodes=nodes, time_s=measured_time, positions=1)


def run_search_position(proc: EngineProcess, fen: str, depth: int) -> Sample:
    nodes = 0
    time_ms = 0
    final_nps = 0

    proc.send(position_command(fen))
    start = time.perf_counter()
    proc.send(f"go depth {depth}")

    def done(line: str) -> bool:
        nonlocal nodes, time_ms, final_nps
        if line.startswith("info "):
            node_match = SEARCH_NODES_RE.search(line)
            if node_match:
                nodes = int(node_match.group(1))
            time_match = SEARCH_TIME_RE.search(line)
            if time_match:
                time_ms = int(time_match.group(1))
            nps_match = SEARCH_NPS_RE.search(line)
            if nps_match:
                final_nps = int(nps_match.group(1))
        return line.startswith("bestmove ")

    proc.read_until(done, f"search depth {depth}")

    elapsed = time.perf_counter() - start
    if nodes <= 0:
        raise BenchError("search produced no node count")
    if time_ms > 0:
        time_s = time_ms / 1000.0
    elif final_nps > 0:
        time_s = nodes / final_nps
    else:
        time_s = elapsed
    return Sample(nodes=nodes, time_s=max(time_s, 0.000001), positions=1)


def combine_samples(samples: Iterable[Sample]) -> Sample:
    samples = list(samples)
    return Sample(
        nodes=sum(sample.nodes for sample in samples),
        time_s=sum(sample.time_s for sample in samples),
        positions=sum(sample.positions for sample in samples),
    )


def run_engine_phase(
    engine: EngineSpec,
    phase: str,
    fens: Sequence[str],
    args: argparse.Namespace,
) -> Sample:
    proc = EngineProcess(engine, timeout=args.timeout, verbose=args.verbose_uci)
    try:
        initialize_engine(proc, hash_mb=args.hash, threads=args.threads_per_engine)

        if phase == "search":
            run_warmup(proc, args.warmup_depth)

        position_samples: List[Sample] = []
        for fen in fens:
            if phase == "search":
                clear_for_search(proc, clear_hash=not args.no_clear_hash)
                position_samples.append(run_search_position(proc, fen, args.search_depth))
            else:
                position_samples.append(run_perft_position(proc, fen, args.perft_depth))

        return combine_samples(position_samples)
    finally:
        proc.close()


def run_phase(
    name: str,
    engines: Sequence[EngineSpec],
    fens: Sequence[str],
    args: argparse.Namespace,
    rng: random.Random,
) -> PhaseResult:
    depth = args.perft_depth if name == "perft" else args.search_depth
    samples: Dict[str, List[Sample]] = {engine.label: [] for engine in engines}
    failures: List[str] = []

    print()
    print(f"{name.upper()} depth {depth}: {args.iterations} iterations, {len(fens)} positions")
    print("-" * 78)

    for iteration in range(1, args.iterations + 1):
        order = list(engines)
        rng.shuffle(order)
        print(f"{name} iteration {iteration}/{args.iterations}")

        for engine in order:
            started = time.perf_counter()
            try:
                sample = run_engine_phase(engine, name, fens, args)
                samples[engine.label].append(sample)
                wall = time.perf_counter() - started
                print(
                    f"  {engine.label:<24} "
                    f"{int_with_commas(sample.nps):>14} nps  "
                    f"{format_seconds(sample.time_s):>8}s engine  "
                    f"{format_seconds(wall):>8}s wall"
                )
            except Exception as exc:
                message = f"{name} iteration {iteration}, {engine.label}: {exc}"
                failures.append(message)
                print(f"  {engine.label:<24} ERROR: {exc}")

    return PhaseResult(
        name=name,
        depth=depth,
        positions=len(fens),
        iterations=args.iterations,
        samples=samples,
        failures=failures,
    )


def summarize_samples(samples: Sequence[Sample]) -> Dict[str, float]:
    if not samples:
        return {
            "runs": 0,
            "nodes": 0,
            "time": 0.0,
            "weighted_nps": 0.0,
            "mean_nps": 0.0,
            "median_nps": 0.0,
            "stdev_pct": 0.0,
            "best_nps": 0.0,
            "worst_nps": 0.0,
        }

    nps_values = [sample.nps for sample in samples]
    total_nodes = sum(sample.nodes for sample in samples)
    total_time = sum(sample.time_s for sample in samples)
    mean_nps = statistics.mean(nps_values)
    stdev = statistics.stdev(nps_values) if len(nps_values) > 1 else 0.0
    return {
        "runs": float(len(samples)),
        "nodes": float(total_nodes),
        "time": total_time,
        "weighted_nps": total_nodes / total_time if total_time > 0 else 0.0,
        "mean_nps": mean_nps,
        "median_nps": statistics.median(nps_values),
        "stdev_pct": (stdev / mean_nps * 100.0) if mean_nps > 0 else 0.0,
        "best_nps": max(nps_values),
        "worst_nps": min(nps_values),
    }


def format_phase_result(result: PhaseResult) -> str:
    rows: List[Tuple[str, Dict[str, float]]] = [
        (label, summarize_samples(samples))
        for label, samples in result.samples.items()
    ]
    rows.sort(key=lambda item: item[1]["weighted_nps"], reverse=True)

    lines: List[str] = []
    lines.append("")
    lines.append("=" * 96)
    lines.append(
        f"{result.name.upper()} SUMMARY  depth={result.depth}  "
        f"positions={result.positions}  iterations={result.iterations}"
    )
    lines.append("=" * 96)
    lines.append(
        f"{'Engine':<24} {'Runs':>4} {'Total Nodes':>16} {'Time(s)':>10} "
        f"{'Weighted NPS':>15} {'Median NPS':>15} {'Stdev':>8}"
    )
    lines.append("-" * 96)
    for label, stats in rows:
        lines.append(
            f"{label:<24} "
            f"{int(stats['runs']):>4} "
            f"{int(stats['nodes']):>16,} "
            f"{stats['time']:>10.3f} "
            f"{int(stats['weighted_nps']):>15,} "
            f"{int(stats['median_nps']):>15,} "
            f"{stats['stdev_pct']:>7.2f}%"
        )

    if result.failures:
        lines.append("")
        lines.append("Failures:")
        for failure in result.failures:
            lines.append(f"  - {failure}")

    return "\n".join(lines)


def format_two_engine_comparison(results: Sequence[PhaseResult], engines: Sequence[EngineSpec]) -> str:
    if len(engines) != 2:
        return ""

    left, right = engines[0].label, engines[1].label
    lines = ["", "Two-engine comparison:", "-" * 78]
    for result in results:
        left_stats = summarize_samples(result.samples[left])
        right_stats = summarize_samples(result.samples[right])
        left_nps = int(left_stats["weighted_nps"])
        right_nps = int(right_stats["weighted_nps"])
        delta = ((left_nps / right_nps) - 1.0) * 100.0 if right_nps else 0.0
        lines.append(
            f"{result.name:<6} {left}: {left_nps:,} nps - "
            f"{right}: {right_nps:,} nps ({delta:+.2f}%)"
        )
    return "\n".join(lines)


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="Benchmark Stockfish 4PC engines with perft and fixed-depth search.",
        formatter_class=argparse.ArgumentDefaultsHelpFormatter,
    )
    parser.add_argument(
        "engines",
        nargs="*",
        help="Engine paths. Use label=path to set a custom label.",
    )
    parser.add_argument("--iterations", "-n", type=int, default=10)
    parser.add_argument("--perft-depth", type=int, default=5)
    parser.add_argument("--search-depth", type=int, default=16)
    parser.add_argument("--warmup-depth", type=int, default=8)
    parser.add_argument("--hash", type=int, default=64, help="Hash in MB")
    parser.add_argument("--threads-per-engine", type=int, default=1)
    parser.add_argument("--timeout", type=float, default=120.0, help="Per command timeout in seconds")
    parser.add_argument("--seed", type=int, default=None)
    parser.add_argument("--fens", type=Path, default=None, help="Optional FEN file")
    parser.add_argument("--positions", type=int, default=None, help="Limit number of positions")
    parser.add_argument("--output", "-o", type=Path, default=Path("combined_benchmark_results.txt"))
    parser.add_argument("--no-perft", action="store_true")
    parser.add_argument("--no-search", action="store_true")
    parser.add_argument("--no-clear-hash", action="store_true")
    parser.add_argument("--verbose-uci", action="store_true")
    return parser


def main(argv: Optional[Sequence[str]] = None) -> int:
    configure_output()

    parser = build_parser()
    args = parser.parse_args(argv)

    if args.iterations <= 0:
        parser.error("--iterations must be positive")
    if args.perft_depth <= 0:
        parser.error("--perft-depth must be positive")
    if args.search_depth <= 0:
        parser.error("--search-depth must be positive")
    if args.no_perft and args.no_search:
        parser.error("At least one phase must be enabled")

    engine_specs = args.engines or default_engines()
    engines = [parse_engine(spec) for spec in engine_specs]
    labels = [engine.label for engine in engines]
    if len(set(labels)) != len(labels):
        parser.error("Engine labels must be unique; use label=path")

    fens = load_fens(args.fens, args.positions)
    rng = random.Random(args.seed)

    print(f"Engines: {', '.join(engine.label for engine in engines)}")
    print(f"Positions: {len(fens)}")
    print(f"Iterations: {args.iterations}")
    print(f"Hash: {args.hash} MB, Threads/engine: {args.threads_per_engine}")
    if args.seed is not None:
        print(f"Random seed: {args.seed}")

    results: List[PhaseResult] = []
    if not args.no_perft:
        results.append(run_phase("perft", engines, fens, args, rng))
    if not args.no_search:
        results.append(run_phase("search", engines, fens, args, rng))

    output_parts = [format_phase_result(result) for result in results]
    comparison = format_two_engine_comparison(results, engines)
    if comparison:
        output_parts.append(comparison)

    output = "\n".join(output_parts)
    print(output)

    args.output.write_text(output + "\n", encoding="utf-8")
    print(f"\nSaved summary to {args.output}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
