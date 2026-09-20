from __future__ import annotations

import csv
import gzip
import io
import json
import random
from dataclasses import dataclass
from pathlib import Path
from typing import Iterator, TextIO

import torch
from torch.utils.data import IterableDataset, get_worker_info

from .architecture import LABEL_PAWN_VALUE_EG
from .features import ParsedPosition, parse_fen


@dataclass(slots=True)
class TrainingSample:
    position: ParsedPosition
    score_value: float
    result_probability: float | None
    weight: float


def score_to_value(score: float, unit: str) -> float:
    if unit == "engine":
        return float(score)
    if unit == "cp":
        return float(score) * LABEL_PAWN_VALUE_EG / 100.0
    if unit == "pawn":
        return float(score) * LABEL_PAWN_VALUE_EG
    raise ValueError(f"unknown score unit {unit!r}")


def _absolute_winner_to_probability(winner: str, side_team: int) -> float:
    w = winner.strip().lower().replace("_", "-")
    if w in {"draw", "d", "1/2-1/2", "0.5"}:
        return 0.5
    if w in {"ry", "red-yellow", "red/yellow", "team0", "team-0", "0"}:
        winner_team = 0
    elif w in {"bg", "blue-green", "blue/green", "team1", "team-1", "1"}:
        winner_team = 1
    else:
        raise ValueError(f"unknown absolute winner {winner!r}")
    return 1.0 if winner_team == side_team else 0.0


def parse_result(value, side_team: int, result_perspective: str) -> float | None:
    if value is None or value == "":
        return None
    if result_perspective == "absolute":
        return _absolute_winner_to_probability(str(value), side_team)

    if isinstance(value, str):
        s = value.strip().lower()
        if s in {"win", "w", "+1", "1.0"}:
            return 1.0
        if s in {"draw", "d", "0", "0.0", "0.5", "1/2-1/2"}:
            return 0.5
        if s in {"loss", "l", "-1", "-1.0"}:
            return 0.0
        try:
            value = float(s)
        except ValueError as exc:
            raise ValueError(f"unknown side-to-move result {value!r}") from exc

    number = float(value)
    if number == -1.0:
        return 0.0
    if number == 0.0:
        return 0.5
    if number == 1.0:
        return 1.0
    if 0.0 <= number <= 1.0:
        return number
    raise ValueError(f"result must be -1/0/1 or a probability in [0, 1], got {number}")


def _get_first(mapping: dict, names: tuple[str, ...], default=None):
    for name in names:
        if name in mapping and mapping[name] not in (None, ""):
            return mapping[name]
    return default


def record_to_sample(record: dict, score_unit: str, score_perspective: str, result_perspective: str) -> TrainingSample:
    fen = _get_first(record, ("fen", "position"))
    if fen is None:
        raise ValueError("record is missing 'fen'")
    position = parse_fen(str(fen))

    raw_score = _get_first(record, ("score", "eval", "value", "cp"))
    if raw_score is None:
        raise ValueError("record is missing score/eval/value")
    unit = "cp" if "cp" in record and _get_first(record, ("score", "eval", "value")) is None else score_unit
    score_value = score_to_value(float(raw_score), unit)

    if score_perspective == "red-team" and position.side_team == 1:
        score_value = -score_value

    raw_result = _get_first(record, ("result", "outcome", "winner"))
    result_probability = parse_result(raw_result, position.side_team, result_perspective)
    weight = float(_get_first(record, ("weight", "sample_weight"), 1.0))
    if not weight > 0:
        raise ValueError("sample weight must be positive")
    return TrainingSample(position, score_value, result_probability, weight)


def _open_text(path: Path) -> TextIO:
    if path.suffix.lower() == ".gz":
        return io.TextIOWrapper(gzip.open(path, "rb"), encoding="utf-8", newline="")
    return path.open("r", encoding="utf-8", newline="")


def _iter_records(path: Path) -> Iterator[dict]:
    name = path.name.lower()
    with _open_text(path) as stream:
        if name.endswith(".jsonl") or name.endswith(".jsonl.gz") or name.endswith(".ndjson") or name.endswith(".ndjson.gz"):
            for line_no, line in enumerate(stream, 1):
                line = line.strip()
                if not line or line.startswith("#"):
                    continue
                try:
                    value = json.loads(line)
                except json.JSONDecodeError as exc:
                    raise ValueError(f"{path}:{line_no}: bad JSON: {exc}") from exc
                if not isinstance(value, dict):
                    raise ValueError(f"{path}:{line_no}: JSON record must be an object")
                yield value
            return

        if name.endswith(".csv") or name.endswith(".csv.gz"):
            yield from csv.DictReader(stream)
            return

        # TSV/TXT: FEN<TAB>score<TAB>result(optional)<TAB>weight(optional)
        for line_no, line in enumerate(stream, 1):
            line = line.rstrip("\n\r")
            if not line or line.lstrip().startswith("#"):
                continue
            fields = line.split("\t")
            if len(fields) < 2:
                raise ValueError(f"{path}:{line_no}: expected at least FEN<TAB>score")
            record = {"fen": fields[0], "score": fields[1]}
            if len(fields) >= 3:
                record["result"] = fields[2]
            if len(fields) >= 4:
                record["weight"] = fields[3]
            yield record


class PositionStream(IterableDataset):
    def __init__(
        self,
        paths: list[str],
        *,
        score_unit: str = "engine",
        score_perspective: str = "stm",
        result_perspective: str = "stm",
        shuffle_buffer: int = 32768,
        seed: int = 1,
        max_records: int | None = None,
        skip_bad_records: bool = False,
    ) -> None:
        super().__init__()
        if not paths:
            raise ValueError("at least one data path is required")
        self.paths = [Path(p) for p in paths]
        self.score_unit = score_unit
        self.score_perspective = score_perspective
        self.result_perspective = result_perspective
        self.shuffle_buffer = max(0, int(shuffle_buffer))
        self.seed = int(seed)
        self.max_records = max_records
        self.skip_bad_records = skip_bad_records
        self.epoch = 0

    def set_epoch(self, epoch: int) -> None:
        self.epoch = int(epoch)

    def _base_iterator(self) -> Iterator[TrainingSample]:
        worker = get_worker_info()
        worker_id = worker.id if worker else 0
        worker_count = worker.num_workers if worker else 1
        global_index = 0
        for path in self.paths:
            for record in _iter_records(path):
                record_index = global_index
                global_index += 1
                if self.max_records is not None and record_index >= self.max_records:
                    return
                take = (record_index % worker_count) == worker_id
                if not take:
                    continue
                try:
                    sample = record_to_sample(record, self.score_unit, self.score_perspective, self.result_perspective)
                except Exception:
                    if self.skip_bad_records:
                        continue
                    raise
                yield sample

    def __iter__(self) -> Iterator[TrainingSample]:
        source = self._base_iterator()
        if self.shuffle_buffer <= 1:
            yield from source
            return
        worker = get_worker_info()
        worker_id = worker.id if worker else 0
        rng = random.Random(self.seed + self.epoch * 1000003 + worker_id * 9176)
        buffer: list[TrainingSample] = []
        try:
            for _ in range(self.shuffle_buffer):
                buffer.append(next(source))
        except StopIteration:
            pass
        while buffer:
            index = rng.randrange(len(buffer))
            yield buffer[index]
            try:
                buffer[index] = next(source)
            except StopIteration:
                buffer.pop(index)


def collate_samples(samples: list[TrainingSample]) -> dict[str, torch.Tensor]:
    if not samples:
        raise ValueError("empty batch")

    flat_features: list[int] = []
    offsets: list[int] = []
    for sample in samples:
        for view in range(4):
            offsets.append(len(flat_features))
            flat_features.extend(sample.position.features_by_view[view])

    result = []
    has_result = []
    for sample in samples:
        if sample.result_probability is None:
            result.append(0.5)
            has_result.append(False)
        else:
            result.append(sample.result_probability)
            has_result.append(True)

    return {
        "features": torch.tensor(flat_features, dtype=torch.long),
        "offsets": torch.tensor(offsets, dtype=torch.long),
        "side": torch.tensor([s.position.side_to_move for s in samples], dtype=torch.long),
        "bucket": torch.tensor([s.position.material_bucket for s in samples], dtype=torch.long),
        "score": torch.tensor([s.score_value for s in samples], dtype=torch.float32),
        "result": torch.tensor(result, dtype=torch.float32),
        "has_result": torch.tensor(has_result, dtype=torch.bool),
        "weight": torch.tensor([s.weight for s in samples], dtype=torch.float32),
        "piece_count": torch.tensor([s.position.piece_count for s in samples], dtype=torch.long),
    }
