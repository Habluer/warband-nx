#!/usr/bin/env python3
"""gridcmp.py HOST CONSOLE [tolerance] : the draw-by-draw grids of one frame (glplay drawgrid=FRAME on the console
-> grid.txt, GLPLAY_GRID=FRAME on the host -> stderr lines) compared: per draw, how many of the 16x9 sampled
pixels differ by more than the tolerance (per channel, default 8), and where the first differences are. Lines:
"grid DRAW PROG FB W H: RRGGBBAA ..." ."""
import sys


def load(p):
    g = {}
    for l in open(p, errors='replace'):
        if not l.startswith('grid '): continue
        head, px = l.split(':', 1)
        draw, prog, fb, w, h = map(int, head.split()[1:6])
        g[draw] = (prog, fb, w, h, [int(x, 16) for x in px.split()])
    return g


def chan(v): return [(v >> s) & 255 for s in (24, 16, 8, 0)]


host, con = load(sys.argv[1]), load(sys.argv[2])
tol = int(sys.argv[3]) if len(sys.argv) > 3 else 8
first = None
rows = []
for d in sorted(set(host) & set(con)):
    hp, hf, hw, hh, a = host[d]
    cp, cf, cw, ch, b = con[d]
    bad = [i for i, (x, y) in enumerate(zip(a, b)) if max(abs(p - q) for p, q in zip(chan(x), chan(y))) > tol]
    worst = max((max(abs(p - q) for p, q in zip(chan(x), chan(y))) for x, y in zip(a, b)), default=0)
    rows.append((d, hp, hf, hw, hh, len(bad), worst))
    if bad and first is None: first = d
print('%d draws on both (host %d, console %d); first differing draw: %s' % (len(rows), len(host), len(con), first))
print(' draw  prog  fb   size        differing/144  max channel diff')
for d, p, f, w, h, nb, worst in rows:
    if nb or (first is not None and abs(d - first) < 3):
        print('%5d %5d %3d %5dx%-5d %6d %8d' % (d, p, f, w, h, nb, worst))
