from __future__ import annotations

from dataclasses import dataclass
from typing import Iterable

from .architecture import INPUT_DIMENSIONS, MATERIAL_BUCKET_DIVISOR, PSQT_BUCKET_COUNT, SQUARE_DIMENSIONS

RED, BLUE, YELLOW, GREEN = range(4)
COLOR_FROM_CHAR = {"r": RED, "b": BLUE, "y": YELLOW, "g": GREEN}
STM_FROM_CHAR = {"R": RED, "B": BLUE, "Y": YELLOW, "G": GREEN}
PIECE_TYPE_FROM_CHAR = {"P": 1, "N": 2, "B": 3, "R": 4, "Q": 5, "K": 6}


@dataclass(slots=True)
class ParsedPosition:
    fen: str
    side_to_move: int
    piece_count: int
    features_by_view: tuple[tuple[int, ...], tuple[int, ...], tuple[int, ...], tuple[int, ...]]

    @property
    def material_bucket(self) -> int:
        return min((max(self.piece_count, 1) - 1) // MATERIAL_BUCKET_DIVISOR, PSQT_BUCKET_COUNT - 1)

    @property
    def side_team(self) -> int:
        return 0 if self.side_to_move in (RED, YELLOW) else 1


def is_legal_square(file_: int, rank: int) -> bool:
    if not (1 <= file_ <= 14 and 1 <= rank <= 14):
        return False
    if rank <= 3 or rank >= 12:
        return 4 <= file_ <= 11
    return True


def relative_rank(viewpoint: int, file_: int, rank: int) -> int:
    if viewpoint == RED:
        return rank - 1
    if viewpoint == YELLOW:
        return 14 - rank
    if viewpoint == BLUE:
        return file_ - 1
    return 14 - file_


def relative_file(viewpoint: int, file_: int, rank: int) -> int:
    if viewpoint == RED:
        return file_ - 1
    if viewpoint == YELLOW:
        return 14 - file_
    if viewpoint == BLUE:
        return 14 - rank
    return rank - 1


def compact_square(viewpoint: int, file_: int, rank: int) -> int:
    if not is_legal_square(file_, rank) or viewpoint not in range(4):
        return -1
    f = relative_file(viewpoint, file_, rank)
    r = relative_rank(viewpoint, file_, rank)
    if not (0 <= f < 14 and 0 <= r < 14):
        return -1
    if r < 3:
        return r * 8 + (f - 3) if 3 <= f < 11 else -1
    if r < 11:
        return 24 + (r - 3) * 14 + f
    return 136 + (r - 11) * 8 + (f - 3) if 3 <= f < 11 else -1


def relative_owner(owner: int, viewpoint: int) -> int:
    return (owner - viewpoint + 4) % 4


def feature_index(owner: int, piece_type: int, file_: int, rank: int, viewpoint: int) -> int:
    sq = compact_square(viewpoint, file_, rank)
    if sq < 0 or owner not in range(4) or not (1 <= piece_type <= 6):
        raise ValueError("invalid 4PC NNUE feature")
    idx = ((relative_owner(owner, viewpoint) * 6 + (piece_type - 1)) * SQUARE_DIMENSIONS) + sq
    if not 0 <= idx < INPUT_DIMENSIONS:
        raise AssertionError(f"feature index out of range: {idx}")
    return idx


def _extract_board(fen: str) -> tuple[int, str]:
    parts = fen.strip().split("-")
    if not parts or parts[0] not in STM_FROM_CHAR:
        raise ValueError("FEN must start with R-, B-, Y-, or G-")
    side = STM_FROM_CHAR[parts[0]]
    board = ""
    # The engine accepts both seven- and eight-part forms. The board is the part
    # containing '/' separators; taking the last such part is robust to EP text.
    for part in reversed(parts[1:]):
        if "/" in part:
            board = part.strip()
            break
    if not board:
        raise ValueError("FEN has no 14-row board section")
    return side, board


def parse_fen(fen: str) -> ParsedPosition:
    side, board = _extract_board(fen)
    rows = board.split("/")
    if len(rows) != 14:
        raise ValueError(f"expected 14 board rows, found {len(rows)}")

    pieces: list[tuple[int, int, int, int]] = []
    rank = 14
    for row in rows:
        file_ = 1
        for raw_cell in row.split(","):
            cell = raw_cell.strip().rstrip("\r")
            if not cell:
                continue
            if cell == "x":
                file_ += 1
                continue
            if cell[0].isdigit():
                try:
                    run = int(cell)
                except ValueError as exc:
                    raise ValueError(f"bad empty-square run {cell!r}") from exc
                if run <= 0:
                    raise ValueError(f"bad empty-square run {cell!r}")
                file_ += run
                continue
            if len(cell) != 2 or cell[0] not in COLOR_FROM_CHAR or cell[1] not in PIECE_TYPE_FROM_CHAR:
                raise ValueError(f"bad board token {cell!r}")
            if file_ > 14:
                raise ValueError("board row expands past file N")
            if not is_legal_square(file_, rank):
                raise ValueError(f"piece {cell} is on a dead square at file={file_}, rank={rank}")
            pieces.append((COLOR_FROM_CHAR[cell[0]], PIECE_TYPE_FROM_CHAR[cell[1]], file_, rank))
            file_ += 1
        if file_ != 15:
            raise ValueError(f"rank {rank} expands to {file_ - 1} files instead of 14")
        rank -= 1

    views: list[tuple[int, ...]] = []
    for viewpoint in range(4):
        views.append(tuple(feature_index(owner, pt, file_, rank_, viewpoint) for owner, pt, file_, rank_ in pieces))

    return ParsedPosition(fen, side, len(pieces), (views[0], views[1], views[2], views[3]))


def view_order(side_to_move: int) -> tuple[int, int, int, int]:
    return side_to_move, (side_to_move + 2) % 4, (side_to_move + 1) % 4, (side_to_move + 3) % 4


def self_test() -> None:
    assert compact_square(RED, 4, 1) == 0  # D1
    assert feature_index(RED, 1, 4, 1, RED) == 0
    assert feature_index(BLUE, 1, 4, 1, RED) == 6 * 160
    assert feature_index(YELLOW, 6, 11, 14, RED) < INPUT_DIMENSIONS
    for viewpoint in range(4):
        seen = set()
        for rank in range(1, 15):
            for file_ in range(1, 15):
                if is_legal_square(file_, rank):
                    seen.add(compact_square(viewpoint, file_, rank))
        assert seen == set(range(160)), (viewpoint, len(seen))


self_test()
