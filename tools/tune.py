#!/usr/bin/env python3
"""SPSA tuner for Stockfish 4PC UCI parameters."""

from __future__ import annotations

import argparse
import datetime as dt
import hashlib
import json
import random
import re
import shutil
import sys
from pathlib import Path
from typing import Any

import arena


REPO_ROOT = Path(__file__).resolve().parents[1]
DEFAULT_EVAL_PARAMS = REPO_ROOT / "tuning" / "eval_params.json"
DEFAULT_SEARCH_PARAMS = REPO_ROOT / "tuning" / "search_params.json"
SOURCE_DEFAULTS = REPO_ROOT / "tuned_defaults.h"
PROMOTED_DIR = REPO_ROOT / "tuning" / "promoted"
PROMOTED_VALUES = PROMOTED_DIR / "active.json"
PROMOTED_UCI = PROMOTED_DIR / "active.uci"
SOURCE_DEFAULT_RE = re.compile(
    r"^(\s*inline\s+constexpr\s+int\s+)([A-Za-z_][A-Za-z0-9_]*)(\s*=\s*)(-?\d+)(\s*;.*)$"
)

TUNE_GROUPS: dict[str, tuple[str, ...]] = {
    "eval-core": (
        "EvalTempo",
        "EvalKnightMobilityMgScale",
        "EvalKnightMobilityEgScale",
        "EvalBishopMobilityMgScale",
        "EvalBishopMobilityEgScale",
        "EvalRookMobilityMgScale",
        "EvalRookMobilityEgScale",
        "EvalQueenMobilityMgScale",
        "EvalQueenMobilityEgScale",
        "EvalRookSemiOpenMg",
        "EvalRookSemiOpenEg",
        "EvalRookOpenMg",
        "EvalRookOpenEg",
    ),
    "eval-material": (
        "EvalPawnValueMg",
        "EvalPawnValueEg",
        "EvalKnightValueMg",
        "EvalKnightValueEg",
        "EvalBishopValueMg",
        "EvalBishopValueEg",
        "EvalRookValueMg",
        "EvalRookValueEg",
        "EvalQueenValueMg",
        "EvalQueenValueEg",
    ),
    "eval-threats": (
        "EvalThreatMinorScaleMg",
        "EvalThreatMinorScaleEg",
        "EvalThreatRookScaleMg",
        "EvalThreatRookScaleEg",
        "EvalHangingMg",
        "EvalHangingEg",
        "EvalPawnThreatMinorWeakMg",
        "EvalPawnThreatMinorWeakEg",
        "EvalPawnThreatMinorDefendedMg",
        "EvalPawnThreatMinorDefendedEg",
        "EvalPawnThreatRookWeakMg",
        "EvalPawnThreatRookWeakEg",
        "EvalPawnThreatRookDefendedMg",
        "EvalPawnThreatRookDefendedEg",
        "EvalPawnThreatQueenWeakMg",
        "EvalPawnThreatQueenWeakEg",
        "EvalPawnThreatQueenDefendedMg",
        "EvalPawnThreatQueenDefendedEg",
    ),
    "eval-king-attack": (
        "EvalKingAttackKnight",
        "EvalKingAttackBishop",
        "EvalKingAttackRook",
        "EvalKingAttackQueen",
        "EvalKingAttackCount",
        "EvalKingMultiColorAttack",
        "EvalKingWeakSquare",
        "EvalKingUndefendedSquare",
    ),
    "eval-king-checks": (
        "EvalKingSafeRookCheck",
        "EvalKingSafeQueenCheck",
        "EvalKingSafeBishopCheck",
        "EvalKingSafeKnightCheck",
        "EvalKingUnsafeCheck",
        "EvalKingInCheckMg",
        "EvalKingInCheckEg",
    ),
    "eval-king-shelter": (
        "EvalKingProtectorMg",
        "EvalKingProtectorEg",
        "EvalKingNoPawnShield",
        "EvalKingOnePawnShield",
        "EvalKingNoEnemyQueen",
        "EvalKingDangerThreshold",
        "EvalKingDangerDivisor",
        "EvalKingDangerMax",
        "EvalKingDangerEgDivisor",
    ),
    "eval-phase": (
        "EvalPhaseMidgameLimit",
        "EvalPhaseEndgameLimit",
    ),
    "move-ordering": (
        "MoveOrderCaptureValue",
        "MoveOrderKingCaptureValue",
        "MoveOrderQuietHistory",
        "MoveOrderSafeCheckSee",
        "MoveOrderSafeCheckBonus",
    ),
    "search-aspiration": (
        "SearchAspirationBase",
        "SearchAspirationVarianceDivisor",
        "SearchAspirationGrowthDivisor",
    ),
    "search-rfp": (
        "SearchPriorReductionHigh",
        "SearchPriorReductionLow",
        "SearchPriorReductionEval",
        "SearchReverseFutilityMaxDepth",
        "SearchReverseFutilityMargin",
    ),
    "search-null": (
        "SearchNullMoveMinDepth",
        "SearchNullMoveBaseReduction",
        "SearchNullMoveDepthDivisor",
    ),
    "search-lmp-lmr": (
        "SearchLmpBase",
        "SearchLmpDepthMultiplier",
        "SearchLmrLogScale",
        "SearchLmrTtPv",
        "SearchLmrTtPvBase",
        "SearchLmrPvNode",
        "SearchLmrTtValue",
        "SearchLmrTtDepth",
        "SearchLmrTtDepthCutNode",
        "SearchLmrBase",
        "SearchLmrMoveCount",
        "SearchLmrCutNode",
        "SearchLmrCutNodeNoTtMove",
        "SearchLmrTtCapture",
        "SearchLmrCutoffCount",
        "SearchLmrCutoffCountHigh",
        "SearchLmrAllNode",
        "SearchLmrTtMove",
        "SearchLmrCaptureStat",
        "SearchLmrStatDivisor",
        "SearchLmrAllNodeScale",
        "SearchLmrAllNodeDepthScale",
        "SearchLmrAllNodeOffset",
        "SearchLmrDeeperMargin",
        "SearchLmrShallowerMargin",
        "SearchLmrFullDepthThreshold1",
        "SearchLmrFullDepthThreshold2",
        "SearchLmrNoTtMove",
        "SearchLmrFailHighContinuation",
        "SearchReductionDelta",
        "SearchReductionNonImproving",
        "SearchReductionOffset",
    ),
    "qsearch": (
        "SearchQsearchFutilityMargin",
        "SearchQsearchMoveCount",
        "SearchQsearchSeeThreshold",
    ),
    "history": (
        "HistoryMainAge",
        "HistoryQuietBonusDepth",
        "HistoryQuietBonusOffset",
        "HistoryQuietBonusMax",
        "HistoryQuietMalusDepth",
        "HistoryQuietMalusOffset",
        "HistoryQuietMalusMax",
        "HistoryQuietMalusScale",
        "HistoryQuietMalusDecay",
        "HistoryCaptureBonusScale",
        "HistoryPriorQuietMalusScale",
        "HistoryCaptureMalusScale",
        "HistoryContinuationScale",
        "HistoryTtQuietBonusDepth",
        "HistoryTtQuietBonusOffset",
        "HistoryTtQuietBonusMax",
        "HistoryEarlyQuietMalus",
        "HistoryTtMoveBonus",
        "HistoryTtMoveMalus",
        "HistoryFailLowBase",
        "HistoryFailLowStatDivisor",
        "HistoryFailLowDepth",
        "HistoryFailLowDepthMax",
        "HistoryFailLowMoveCount",
        "HistoryFailLowEval",
        "HistoryFailLowEvalMargin",
        "HistoryFailLowPriorEval",
        "HistoryFailLowPriorEvalMargin",
        "HistoryFailLowBonusDepth",
        "HistoryFailLowBonusOffset",
        "HistoryFailLowBonusMax",
        "HistoryFailLowContinuationScale",
        "HistoryFailLowMainScale",
        "HistoryPriorCaptureBonus",
    ),
    "correction": (
        "CorrectionPawnWeight",
        "CorrectionMinorWeight",
        "CorrectionNonPawnWeight",
        "CorrectionContinuationWeight",
        "CorrectionValueDivisor",
        "CorrectionUpdateScale",
        "CorrectionMinorUpdateScale",
        "CorrectionNonPawnUpdateScale",
        "CorrectionContinuation2UpdateScale",
        "CorrectionContinuation4UpdateScale",
    ),
}


def run_dir(prefix: str) -> Path:
    stamp = dt.datetime.now().strftime("%Y%m%d-%H%M%S")
    return REPO_ROOT / "tuning" / "runs" / f"{prefix}-{stamp}"


def read_json(path: Path) -> Any:
    return json.loads(path.read_text(encoding="utf-8"))


def write_json(path: Path, payload: Any) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    temp = path.with_suffix(path.suffix + ".tmp")
    temp.write_text(json.dumps(payload, indent=2, sort_keys=True) + "\n", encoding="utf-8")
    temp.replace(path)


def append_jsonl(path: Path, payload: dict[str, Any]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("a", encoding="utf-8") as f:
        f.write(json.dumps(payload, sort_keys=True) + "\n")


def load_specs(paths: list[Path]) -> list[dict[str, Any]]:
    specs: list[dict[str, Any]] = []
    seen: set[str] = set()
    for path in paths:
        raw = read_json(path)
        if not isinstance(raw, list):
            raise ValueError(f"Parameter spec must be a list: {path}")
        for item in raw:
            if not isinstance(item, dict) or "name" not in item:
                raise ValueError(f"Invalid parameter spec in {path}")
            name = str(item["name"])
            if name in seen:
                raise ValueError(f"Duplicate parameter spec: {name}")
            for key in ("default", "min", "max", "step", "perturb"):
                if key not in item:
                    raise ValueError(f"Parameter {name} missing {key}")
            seen.add(name)
            specs.append(item)
    return specs


def specs_by_name(specs: list[dict[str, Any]]) -> dict[str, dict[str, Any]]:
    return {str(spec["name"]): spec for spec in specs}


def load_source_defaults() -> dict[str, int]:
    values: dict[str, int] = {}
    for line in SOURCE_DEFAULTS.read_text(encoding="utf-8").splitlines():
        match = SOURCE_DEFAULT_RE.match(line)
        if match:
            values[match.group(2)] = int(match.group(4))
    return values


def defaults_from_specs(specs: list[dict[str, Any]]) -> dict[str, int]:
    source = load_source_defaults()
    values: dict[str, int] = {}
    for spec in specs:
        name = str(spec["name"])
        values[name] = int(source.get(name, spec["default"]))
    return values


def raw_values(path: Path) -> dict[str, int]:
    raw = read_json(path)
    if isinstance(raw, dict) and "values" in raw:
        raw = raw["values"]
    if not isinstance(raw, dict):
        raise ValueError(f"Values file must be an object: {path}")
    return {str(k): int(v) for k, v in raw.items()}


def load_values(path_text: str, specs: list[dict[str, Any]]) -> dict[str, int]:
    values = defaults_from_specs(specs)
    if path_text:
        values.update(raw_values(Path(path_text)))
    return {str(spec["name"]): int(values[str(spec["name"])]) for spec in specs}


def selected_specs(
    specs: list[dict[str, Any]],
    groups: list[str],
) -> tuple[list[dict[str, Any]], list[str]]:
    spec_map = specs_by_name(specs)
    if not groups:
        train = [spec for spec in specs if spec.get("train", True)]
        return train, [str(spec["name"]) for spec in train]
    names: list[str] = []
    for group in groups:
        for name in TUNE_GROUPS[group]:
            if name in spec_map and name not in names:
                names.append(name)
    return [spec_map[name] for name in names if spec_map[name].get("train", True)], names


def clamp_float(value: float, spec: dict[str, Any]) -> float:
    return min(max(value, float(spec["min"])), float(spec["max"]))


def clamp_round(value: float, spec: dict[str, Any]) -> int:
    step = max(1, int(spec["step"]))
    minv = int(spec["min"])
    maxv = int(spec["max"])
    anchor = int(spec["default"])
    rounded = int(anchor + round((value - anchor) / step) * step)
    return min(max(rounded, minv), maxv)


def scheduled_perturb(spec: dict[str, Any], ck: float) -> int:
    return max(int(spec["step"]), int(round(float(spec["perturb"]) * ck)))


def spec_scale(spec: dict[str, Any]) -> float:
    return max(float(spec["perturb"]), float(spec["step"]), 1.0)


def apply_fixed(values: dict[str, int], fixed: dict[str, int]) -> dict[str, int]:
    merged = dict(values)
    merged.update(fixed)
    return merged


def load_fixed(paths: list[str]) -> dict[str, int]:
    fixed: dict[str, int] = {}
    for path_text in paths:
        fixed.update(raw_values(Path(path_text)))
    return fixed


def arena_namespace(
    args: argparse.Namespace,
    *,
    baseline_file: Path,
    candidate_file: Path,
    games_path: Path,
    seed: int,
) -> argparse.Namespace:
    return argparse.Namespace(
        engine=args.engine,
        baseline=str(baseline_file),
        candidate=str(candidate_file),
        baseline_option=[],
        candidate_option=[],
        pairs=args.pairs_per_iter,
        limit_value=args.movetime if args.movetime is not None else args.nodes,
        movetime=args.movetime,
        max_plies=args.max_plies,
        opening_plies=args.opening_plies,
        fens=args.fens,
        hash=args.hash,
        threads=args.threads,
        workers=args.workers,
        timeout=args.timeout,
        seed=seed,
        out=str(games_path),
        feedback=args.feedback,
        resume=True,
        fresh=False,
        continue_on_error=False,
        progress=False,
        limit_kind="nodes" if args.movetime is None else "movetime",
    )


def run_iteration_arena(
    args: argparse.Namespace,
    out_dir: Path,
    iteration: int,
    minus: dict[str, int],
    plus: dict[str, int],
    seed: int,
) -> tuple[float, dict[str, Any]]:
    iter_dir = out_dir / f"iter{iteration:04d}"
    iter_dir.mkdir(parents=True, exist_ok=True)
    minus_file = iter_dir / "minus.json"
    plus_file = iter_dir / "plus.json"
    games_path = iter_dir / "games.jsonl"
    write_json(minus_file, {"values": minus})
    write_json(plus_file, {"values": plus})
    arena_args = arena_namespace(
        args,
        baseline_file=minus_file,
        candidate_file=plus_file,
        games_path=games_path,
        seed=seed,
    )
    arena.run_arena(arena_args)
    summary = read_json(Path(str(games_path) + ".summary.json"))
    return float(summary["candidate_score"]), summary


def rebuild_games_index(out_dir: Path) -> None:
    combined: list[dict[str, Any]] = []
    for games_path in sorted(out_dir.glob("iter*/games.jsonl")):
        iteration = int(games_path.parent.name.removeprefix("iter"))
        for record in arena.load_jsonl(games_path):
            item = dict(record)
            item["iteration"] = iteration
            item["iteration_game_id"] = item["game_id"]
            item["game_id"] = f"iter{iteration:04d}:{item['game_id']}"
            combined.append(item)
    path = out_dir / "games.jsonl"
    temp = path.with_suffix(".jsonl.tmp")
    with temp.open("w", encoding="utf-8") as f:
        for record in combined:
            f.write(json.dumps(record, sort_keys=True) + "\n")
    temp.replace(path)


def history_records(path: Path) -> list[dict[str, Any]]:
    if not path.is_file():
        return []
    records: list[dict[str, Any]] = []
    with path.open(encoding="utf-8") as f:
        for line_number, line in enumerate(f, 1):
            if not line.strip():
                continue
            try:
                record = json.loads(line)
            except json.JSONDecodeError as exc:
                raise ValueError(f"Invalid JSON in {path} at line {line_number}") from exc
            if not isinstance(record, dict) or "iteration" not in record:
                raise ValueError(f"Invalid SPSA history record in {path} at line {line_number}")
            records.append(record)
    return records


def spsa_run_config(
    args: argparse.Namespace,
    spec_paths: list[Path],
    specs: list[dict[str, Any]],
    fixed: dict[str, int],
    train_names: list[str],
) -> dict[str, Any]:
    payload = {
        "optimizer": "normalized_spsa",
        "engine": str(Path(args.engine).resolve()),
        "params": [str(path.resolve()) for path in spec_paths],
        "specs": specs,
        "fixed": fixed,
        "initial": str(Path(args.initial).resolve()) if args.initial else "",
        "initial_active": args.initial_active,
        "train_params": train_names,
        "tune_groups": args.tune_group,
        "pairs_per_iter": args.pairs_per_iter,
        "nodes": None if args.movetime is not None else args.nodes,
        "movetime": args.movetime,
        "max_plies": args.max_plies,
        "opening_plies": args.opening_plies,
        "fens": str(Path(args.fens).resolve()) if args.fens else "",
        "hash": args.hash,
        "threads": args.threads,
        "timeout": args.timeout,
        "feedback": args.feedback,
        "learning_rate": args.learning_rate,
        "stability": args.stability,
        "alpha": args.alpha,
        "gamma": args.gamma,
        "seed": args.seed,
    }
    encoded = json.dumps(payload, sort_keys=True, separators=(",", ":")).encode()
    return {
        "fingerprint": hashlib.sha256(encoded).hexdigest(),
        "config": payload,
    }


def command_groups(_: argparse.Namespace) -> None:
    for group, names in TUNE_GROUPS.items():
        print(f"{group}:")
        for name in names:
            print(f"  {name}")


def command_spsa(args: argparse.Namespace) -> None:
    spec_paths = [Path(path) for path in (args.params or [str(DEFAULT_EVAL_PARAMS)])]
    specs = load_specs(spec_paths)
    fixed = load_fixed(args.fixed)
    train_specs, train_names = selected_specs(specs, args.tune_group)
    train_specs = [spec for spec in train_specs if str(spec["name"]) not in fixed]
    train_names = [str(spec["name"]) for spec in train_specs]
    if not train_specs:
        raise ValueError("No parameters selected for SPSA")

    out_dir = Path(args.out_dir) if args.out_dir else run_dir("spsa")
    if args.fresh and out_dir.exists():
        shutil.rmtree(out_dir)
    elif out_dir.exists() and not args.resume and any(out_dir.iterdir()):
        raise ValueError(f"Output directory is not empty: {out_dir}. Use --fresh to replace it.")
    out_dir.mkdir(parents=True, exist_ok=True)
    run_config = spsa_run_config(args, spec_paths, specs, fixed, train_names)
    run_config_path = out_dir / "run.json"
    if run_config_path.is_file():
        existing_config = read_json(run_config_path)
        if existing_config.get("fingerprint") != run_config["fingerprint"]:
            raise ValueError(
                f"Existing SPSA configuration differs from this command: {run_config_path}. "
                "Use the original options, a new --out-dir, or --fresh."
            )
    else:
        write_json(run_config_path, run_config)

    history_path = out_dir / "history.jsonl"
    prior = history_records(history_path) if args.resume else []
    completed = max((int(record["iteration"]) for record in prior), default=0)

    if completed and not (out_dir / "latest.json").is_file():
        raise ValueError(f"Missing latest.json for resumable run: {out_dir}")
    if completed:
        latest = read_json(out_dir / "latest.json")
        theta = {str(k): int(v) for k, v in latest["tuned_values"].items()}
        theta_float = {str(k): float(v) for k, v in latest["theta_float"].items()}
        print(f"Resuming SPSA from iteration {completed}", flush=True)
    else:
        initial_path = str(PROMOTED_VALUES) if args.initial_active else args.initial
        theta = load_values(initial_path, specs)
        theta_float = {str(spec["name"]): float(theta[str(spec["name"])]) for spec in train_specs}
        write_json(out_dir / "initial.json", {
            "values": apply_fixed(theta, fixed),
            "fixed": fixed,
            "params": [str(path) for path in spec_paths],
            "initial": initial_path,
            "optimizer": "normalized_spsa",
            "tune_groups": args.tune_group,
            "train_params": train_names,
        })

    print("Training: " + ", ".join(train_names), flush=True)

    for iteration in range(completed + 1, args.iterations + 1):
        rng = random.Random(args.seed * 1_000_003 + iteration)
        ck = 1.0 / (iteration ** args.gamma)
        ak = args.learning_rate / ((iteration + args.stability) ** args.alpha)
        delta: dict[str, int] = {}
        perturb: dict[str, int] = {}
        actual_delta: dict[str, int] = {}
        scales: dict[str, float] = {}
        plus = apply_fixed(theta, fixed)
        minus = apply_fixed(theta, fixed)

        for spec in train_specs:
            name = str(spec["name"])
            p = scheduled_perturb(spec, ck)
            d = rng.choice((-1, 1))
            center = theta_float[name]
            plus_value = clamp_round(center + d * p, spec)
            minus_value = clamp_round(center - d * p, spec)
            plus[name] = plus_value
            minus[name] = minus_value
            delta[name] = d
            perturb[name] = p
            actual_delta[name] = plus_value - minus_value
            scales[name] = spec_scale(spec)

        score, summary = run_iteration_arena(
            args,
            out_dir,
            iteration,
            minus,
            plus,
            seed=args.seed * 10_000 + iteration,
        )
        direction = 2.0 * (score - 0.5)
        gradients: dict[str, float | None] = {}
        updates: dict[str, float] = {}
        for spec in train_specs:
            name = str(spec["name"])
            tested_delta = actual_delta[name]
            if tested_delta == 0:
                gradients[name] = None
                updates[name] = 0.0
                continue
            scale = scales[name]
            gradient = direction * scale / float(tested_delta)
            update = ak * gradient * scale
            gradients[name] = gradient
            updates[name] = update
            theta_float[name] = clamp_float(theta_float[name] + update, spec)
            theta[name] = clamp_round(theta_float[name], spec)

        payload = {
            "iteration": iteration,
            "score_plus": score,
            "direction": direction,
            "learning_rate": ak,
            "theta": theta,
            "theta_float": theta_float,
            "fixed": fixed,
            "plus": plus,
            "minus": minus,
            "delta": delta,
            "perturb": perturb,
            "actual_delta": actual_delta,
            "scale": scales,
            "gradient": gradients,
            "update": updates,
            "summary": summary,
            "tune_groups": args.tune_group,
            "train_params": train_names,
        }
        append_jsonl(history_path, payload)
        write_json(out_dir / "latest.json", {
            "values": apply_fixed(theta, fixed),
            "tuned_values": theta,
            "theta_float": theta_float,
            "fixed": fixed,
            "iteration": iteration,
            "optimizer": "normalized_spsa",
            "tune_groups": args.tune_group,
            "train_params": train_names,
        })
        rebuild_games_index(out_dir)
        print(
            f"iteration {iteration}/{args.iterations}: "
            f"score={score:.3f} direction={direction:+.3f}",
            flush=True,
        )

    write_json(out_dir / "final.json", {
        "values": apply_fixed(theta, fixed),
        "tuned_values": theta,
        "theta_float": theta_float,
        "fixed": fixed,
        "iterations": args.iterations,
        "optimizer": "normalized_spsa",
        "tune_groups": args.tune_group,
        "train_params": train_names,
    })
    rebuild_games_index(out_dir)
    print(f"Final values written to {out_dir / 'final.json'}", flush=True)


def newest_spsa_run() -> Path:
    runs = sorted((REPO_ROOT / "tuning" / "runs").glob("spsa-*"))
    if not runs:
        raise ValueError("No SPSA runs found")
    return runs[-1]


def resolve_values_path(path_text: str) -> Path:
    if path_text:
        path = Path(path_text)
        if path.is_dir():
            for name in ("final.json", "latest.json"):
                candidate = path / name
                if candidate.is_file():
                    return candidate
            raise ValueError(f"No final.json/latest.json in {path}")
        return path
    return resolve_values_path(str(newest_spsa_run()))


def command_promote(args: argparse.Namespace) -> None:
    param_paths = args.params or [str(DEFAULT_EVAL_PARAMS), str(DEFAULT_SEARCH_PARAMS)]
    specs = load_specs([Path(path) for path in param_paths])
    known = {str(spec["name"]) for spec in specs}
    source_values = raw_values(resolve_values_path(args.values))
    active_values = load_source_defaults()
    active_values.update({k: v for k, v in source_values.items() if k in known})

    changed = {
        name: {"old": old, "new": active_values[name]}
        for name, old in load_source_defaults().items()
        if name in active_values and old != active_values[name]
    }

    lines: list[str] = []
    for line in SOURCE_DEFAULTS.read_text(encoding="utf-8").splitlines():
        match = SOURCE_DEFAULT_RE.match(line)
        if match and match.group(2) in active_values:
            line = f"{match.group(1)}{match.group(2)}{match.group(3)}{active_values[match.group(2)]}{match.group(5)}"
        lines.append(line)

    payload = {
        "values": {name: active_values[name] for name in sorted(known) if name in active_values},
        "source": str(resolve_values_path(args.values)),
        "changed": changed,
        "promoted_at": dt.datetime.now().astimezone().isoformat(timespec="seconds"),
    }
    uci_lines = [
        "# Generated by tools/tune.py promote",
        "",
        *[
            f"setoption name {name} value {payload['values'][name]}"
            for name in sorted(payload["values"])
        ],
    ]

    if not args.dry_run:
        PROMOTED_DIR.mkdir(parents=True, exist_ok=True)
        write_json(PROMOTED_VALUES, payload)
        PROMOTED_UCI.write_text("\n".join(uci_lines) + "\n", encoding="utf-8")
        if not args.no_source_defaults:
            SOURCE_DEFAULTS.write_text("\n".join(lines) + "\n", encoding="utf-8")

    action = "Would promote" if args.dry_run else "Promoted"
    print(f"{action} {len(changed)} changed value(s)", flush=True)
    print(f"Active values: {PROMOTED_VALUES}", flush=True)
    print(f"UCI script: {PROMOTED_UCI}", flush=True)
    print(f"Source defaults: {'skipped' if args.no_source_defaults else SOURCE_DEFAULTS}", flush=True)


def add_match_args(parser: argparse.ArgumentParser) -> None:
    parser.add_argument("--engine", default=str(arena.DEFAULT_ENGINE))
    parser.add_argument("--threads", type=int, default=1)
    parser.add_argument("--workers", type=int, default=max(1, min(4, arena.os.cpu_count() or 1)))
    parser.add_argument("--hash", type=int, default=16)
    limit = parser.add_mutually_exclusive_group()
    limit.add_argument("--nodes", type=int, default=10000)
    limit.add_argument("--movetime", type=int, default=None)
    parser.add_argument("--max-plies", type=int, default=200)
    parser.add_argument("--opening-plies", type=int, default=6)
    parser.add_argument("--fens", default="")
    parser.add_argument("--timeout", type=float, default=30.0)
    parser.add_argument("--feedback", choices=("summary", "moves"), default="summary")


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description="Stockfish 4PC tuning tools")
    sub = parser.add_subparsers(dest="command", required=True)

    groups = sub.add_parser("groups", help="list tune groups")
    groups.set_defaults(func=command_groups)

    spsa = sub.add_parser("spsa", help="run SPSA tuning")
    add_match_args(spsa)
    spsa.add_argument("--params", action="append", default=None)
    spsa.add_argument("--fixed", action="append", default=[])
    spsa.add_argument("--initial", default="")
    spsa.add_argument("--initial-active", action="store_true")
    spsa.add_argument("--iterations", type=int, default=20)
    spsa.add_argument("--pairs-per-iter", type=int, default=4)
    spsa.add_argument("--learning-rate", type=float, default=1.5)
    spsa.add_argument("--stability", type=float, default=4.0)
    spsa.add_argument("--alpha", type=float, default=0.602)
    spsa.add_argument("--gamma", type=float, default=0.101)
    spsa.add_argument("--seed", type=int, default=20260608)
    spsa.add_argument("--out-dir", default="")
    spsa.add_argument("--resume", action=argparse.BooleanOptionalAction, default=True)
    spsa.add_argument("--fresh", action="store_true")
    spsa.add_argument("--tune-group", action="append", choices=tuple(TUNE_GROUPS), default=[])
    spsa.set_defaults(func=command_spsa)

    promote = sub.add_parser("promote", help="promote final/latest values into defaults")
    promote.add_argument("values", nargs="?", default="")
    promote.add_argument("--params", action="append", default=None)
    promote.add_argument("--dry-run", action="store_true")
    promote.add_argument("--no-source-defaults", action="store_true")
    promote.set_defaults(func=command_promote)
    return parser


def main() -> int:
    args = build_parser().parse_args()
    try:
        args.func(args)
    except (arena.EngineError, TimeoutError, OSError, ValueError) as exc:
        print(f"tune: error: {exc}", file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main())
