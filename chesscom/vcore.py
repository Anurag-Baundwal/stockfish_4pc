"""Chess.com vcore Teams positions. Keep the engine's FEN4 interface."""
from dataclasses import dataclass
import re

COLORS = 'rbyg'
AREA = re.compile(r':(\d*)(?::(\d*))?([rbyg])')
SQUARE = re.compile(r'[a-n](?:1[0-4]|[1-9])')


def square(x, y):
    return chr(97 + x) + str(14 - y)


def board(text):
    rows = text.split('/')
    if len(rows) != 14:
        raise ValueError('expected 14 ranks')
    colors, pieces, ranks = {}, {}, []
    for y, row in enumerate(rows):
        x = i = 0
        tokens = []
        while i < len(row):
            area = AREA.match(row, i)
            if area:
                w, h = int(area[1] or 1), int(area[2] or 1)
                if not (0 < w <= 14-x and 0 < h <= 14-y):
                    raise ValueError('invalid color rectangle')
                for col in range(x, x+w):
                    for rank in range(y, y+h):
                        colors[col, rank] = area[3]
                i = area.end()
                continue
            run = re.match(r'\d+', row[i:])
            token = run[0] if run else row[i]
            i += len(token)
            width = int(token) if run else 1
            if not 0 < width <= 14-x:
                raise ValueError('invalid rank width')
            for col in range(x, x+width):
                corner = (col < 3 or col >= 11) and (y < 3 or y >= 11)
                if corner != (token == 'X'):
                    raise ValueError('unexpected board shape')
            if token == 'X':
                token = 'x'
            elif not run:
                if token not in 'KQRBNP' or (x, y) not in colors:
                    raise ValueError('unknown piece or missing color')
                token = colors[x, y] + token
                pieces[square(x, y)] = token
            tokens.append(token)
            x += width
        if x != 14:
            raise ValueError('short rank')
        ranks.append(','.join(tokens))
    if any(list(pieces.values()).count(c+'K') != 1 for c in COLORS):
        raise ValueError('expected four kings')
    return '/'.join(ranks), pieces


def en_passant(field, pieces):
    if field == '-':
        return ''
    # A skipped square identifies the moving color by its home edge. Some
    # records include the pawn square and a color suffix, e.g. c7d7r:l8.
    rights = dict.fromkeys(COLORS, '')
    for item in field.split(':'):
        target = SQUARE.match(item)
        if not target:
            raise ValueError('unknown en passant field')
        sq = target[0]
        x, y = ord(sq[0])-97, 14-int(sq[1:])
        choices = []
        for color, edge, dx, dy in [('r', 13-y, 0, -1), ('b', x, 1, 0),
                                    ('y', y, 0, 1), ('g', 13-x, -1, 0)]:
            dest = square(x+dx, y+dy)
            if edge == 2 and pieces.get(dest) == color+'P' and sq not in pieces:
                choices.append((color, dest))
        if len(choices) != 1:
            raise ValueError('unresolved en passant target')
        color, dest = choices[0]
        if rights[color] or not re.fullmatch(sq+'(?:'+dest+')?[rbyg]*', item):
            raise ValueError('ambiguous en passant rights')
        rights[color] = sq + ':' + dest
    return "{'enPassant':(" + ','.join(repr(rights[c]) for c in COLORS) + ")}-"


@dataclass
class Position:
    fen: str
    color: str
    pieces: dict
    round: int

    def move_from(self, prev):
        if prev is None or self.color != COLORS[(COLORS.index(prev.color)+1) % 4]:
            return None
        old, new = prev.pieces, self.pieces
        src = [s for s, p in old.items() if p[0] == prev.color and new.get(s) != p]
        dst = [s for s, p in new.items() if p[0] == prev.color and old.get(s) != p]
        if len(src) == len(dst) == 2:
            if sorted(old[s][1] for s in src) != ['K', 'R']:
                return None
            src = [s for s in src if old[s][1] == 'K']
            dst = [s for s in dst if new[s][1] == 'K']
        if len(src) != 1 or len(dst) != 1:
            return None
        a, b = src[0], dst[0]
        # Outside the moving side, only the captured piece may disappear.
        # A pawn can capture off the destination square via en passant.
        for sq in old.keys() | new.keys():
            before, after = old.get(sq), new.get(sq)
            if before == after or sq == b:
                continue
            if (after or before)[0] != prev.color:
                if after or before[1] != 'P' or old[a][1] != 'P':
                    return None
        if old[a] != new[b] and not (old[a][1] == 'P' and new[b][1] in 'QRBN'):
            return None
        suffix = new[b][1].lower() if old[a][1] == 'P' and new[b][1] != 'P' else ''
        return a + b + suffix


def decode(raw):
    fields = raw.split()
    if len(fields) < 8:
        raise ValueError('incomplete vcore position')
    grid, turn, rights, ep, half, full, extra, defs, *rules = fields
    if not re.fullmatch(r':[rbyg]', turn):
        raise ValueError('unresolved turn '+turn[:10])
    if set(rules) != {'prm/p11qrbn', 'cpt/bg/ry/bg/ry'} or (extra, defs) != ('-', '-'):
        raise ValueError('unsupported Teams rules')
    if not re.fullmatch(r'-|(?:[rbyg][KQ])+', rights):
        raise ValueError('invalid castling field')
    if not half.isdecimal() or not full.isdecimal() or int(full) < 1:
        raise ValueError('bad counters')
    ranks, pieces = board(grid)
    flags = [','.join('1' if c+k in rights else '0' for c in COLORS) for k in 'KQ']
    header = '-'.join([turn[1].upper(), '0,0,0,0', *flags, '0,0,0,0', half])
    return Position(header+'-'+en_passant(ep, pieces)+ranks, turn[1], pieces, int(full))


class IncrementEstimate:
    """Estimate a Fischer bonus only from consecutive observations of the same seat.

    After a confirmed move, the next reading for that color includes its bonus
    minus submission and polling lag. Never compare partners' independent clocks.
    Delay, a clock adjustment and a short increment can look alike. Wait for
    consistent gains, prefer a conservative estimate, and let Watch override it.
    """
    def __init__(self):
        self.before = {}
        self.samples = []
        self.ms = None

    def played(self, color, clock):
        if type(clock) is int and clock > 0:
            self.before[color] = clock

    def observe(self, color, clock):
        before = self.before.pop(color, None)
        if before is None or type(clock) is not int or clock <= 0:
            return
        gain = clock - before
        if not -3000 <= gain <= 60000:
            return
        self.samples = self.samples[-4:] + [max(0, gain)]
        if len(self.samples) < 2:
            return
        ordered = sorted(self.samples)
        # Require two close observations. Discard lone spikes and round up to
        # a whole second only if the measured gain is within 400 ms of it.
        pairs = [(a, b) for a, b in zip(ordered, ordered[1:]) if b-a <= 500]
        if not pairs:
            return
        center = ordered[(len(ordered)-1)//2]
        a, b = min(pairs, key=lambda pair: abs(sum(pair)/2-center))
        gain = (a+b)//2
        self.ms = ((gain+400)//1000)*1000
