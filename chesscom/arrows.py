"""Which PV moves to draw as arrows, and the board marks that changes (no GUI code, so other scripts can import it)."""

import re

MOVE_RE = re.compile(r'^([a-n]\d+)([a-n]\d+)')

MAX_MANOEUVRE_ARROWS = 3  # as lichess

def _square(sq: str) -> tuple:
    """'h8' -> (col, row) = (7, 7)."""
    return (ord(sq[0]) - ord('a'), int(sq[1:]) - 1)

def _path(from_sq: tuple, to_sq: tuple):
    """Squares an arrow covers after its origin (a knight only its destination), or None for other shapes."""
    dc, dr = to_sq[0] - from_sq[0], to_sq[1] - from_sq[1]
    if (abs(dc), abs(dr)) in ((1, 2), (2, 1)):
        return [to_sq]
    if (dc == 0 and dr == 0) or (dc and dr and abs(dc) != abs(dr)):
        return None
    sc, sr = (dc > 0) - (dc < 0), (dr > 0) - (dr < 0)
    return [(from_sq[0] + k * sc, from_sq[1] + k * sr) for k in range(1, max(abs(dc), abs(dr)) + 1)]

def pv_arrows(pv: list, players: int = 1) -> list:
    """
    The first move of each of the first `players` players (1, or 4 for everyone), then manoeuvre arrows,
    as lichess's (autoShape.ts drawManeuver): a player's next move, 4 plies later, is drawn while it starts
    where that player's previous arrow ended, at most 3 arrows per piece, stopping at an arrow that would
    cross that piece's earlier ones. With one player the others' moves are skipped, as lichess skips the
    replies; with four, the first move that isn't a manoeuvre ends the chain, so the arrows always cover
    an unbroken start of the PV.
    """
    arrows, occupied, prev_to = [], {}, {}
    for i, move in enumerate(pv[:4 * MAX_MANOEUVRE_ARROWS]):
        side = i % 4
        if side >= players:
            continue
        m = MOVE_RE.match(move)
        if not m:
            break
        from_sq, to_sq = _square(m.group(1)), _square(m.group(2))
        path = _path(from_sq, to_sq)
        if i >= 4 and (from_sq != prev_to[side] or path is None or any(sq in occupied[side] for sq in path)):
            break
        occupied.setdefault(side, set()).add(from_sq)
        occupied[side].update(path or [to_sq])
        prev_to[side] = to_sq
        arrows.append(move)
    return arrows or pv[:1]

def marks(moves) -> set:
    """The marks chess.com shows for these moves: an arrow for each move and a circle on each destination."""
    result = set()
    for move in moves:
        m = MOVE_RE.match(move.lower())
        if m:
            result.add(('arrow', m.group(1), m.group(2)))
            result.add(('circle', m.group(2)))
    return result

def mark_toggles(drawn: set, wanted: set) -> list:
    """
    The marks to draw again to turn `drawn` into `wanted`: on chess.com drawing an arrow or circle that is
    already there removes it, so only the changed marks are touched. Stale marks first, then new ones.
    """
    return sorted(drawn - wanted) + sorted(wanted - drawn)

def needs_clear(drawn, wanted: set) -> bool:
    """Whether to clear the board (one click) and draw `wanted` afresh: what's on screen isn't known, or
    none of the wanted arrows is drawn already, so retracing would only cost more gestures."""
    return drawn is None or not any(mark[0] == 'arrow' and mark in drawn for mark in wanted)
