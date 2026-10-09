"""Check an engine's perft counts against movegen_positions.txt.

    python tests/perft_check.py <engine> [max_nodes]

Runs every recorded depth whose expected count is at most max_nodes (default 10,000,000)
and prints each position whose count differs. Exits with status 1 if any count differs.
"""
import os
import re
import subprocess
import sys
import time


def load_positions(path):
    positions, name = [], ''
    for line in open(path):
        line = line.strip()
        if line.startswith('# ') and re.match(r'# \d+\. ', line):
            name = line[2:]
        elif line and not line.startswith('#'):
            fen, *fields = line.split(';')
            counts = {int(f.split()[0][1:]): int(f.split()[1]) for f in fields}
            positions.append((name, fen.strip(), counts))
    return positions


class Engine:
    def __init__(self, exe):
        self.p = subprocess.Popen([os.path.abspath(exe)], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                  stderr=subprocess.STDOUT, text=True, bufsize=1)

    def perft(self, fen, depth):
        self.p.stdin.write(f'position fen {fen}\ngo perft {depth}\nisready\n')
        self.p.stdin.flush()
        nodes = None
        while True:
            line = self.p.stdout.readline()
            if not line:
                raise RuntimeError('engine exited')
            m = re.match(r'Nodes searched: (\d+)', line.strip())
            if m:
                nodes = int(m.group(1))
            if line.strip() == 'readyok':
                return nodes


def main():
    exe = sys.argv[1]
    max_nodes = int(sys.argv[2]) if len(sys.argv) > 2 else 10_000_000
    positions = load_positions(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'movegen_positions.txt'))
    engine = Engine(exe)
    start, failed, runs = time.time(), 0, 0
    for name, fen, counts in positions:
        depths = [d for d in sorted(counts) if counts[d] <= max_nodes] or [min(counts)]
        diff = []
        for d in depths:
            nodes = engine.perft(fen, d)
            runs += 1
            if nodes != counts[d]:
                diff.append(f'D{d} {nodes} (expected {counts[d]})')
        if diff:
            failed += 1
            print(f'FAIL {name}: ' + ', '.join(diff), flush=True)
    engine.p.stdin.write('quit\n')
    engine.p.stdin.flush()
    print(f'{len(positions) - failed}/{len(positions)} positions OK ({runs} perft runs, '
          f'{time.time() - start:.0f} s)')
    sys.exit(1 if failed else 0)


if __name__ == '__main__':
    main()
