#!/usr/bin/env python3
# Map wbprof RIP samples to DSO and (for the game binary) function names.
# usage: report.py <prof_phase_dir> <funcsyms.txt>
import bisect, collections, struct, subprocess, sys

d, symf = sys.argv[1:3]
maps = []
for l in open(f'{d}/maps.txt'):
    p = l.split()
    a, b = (int(x, 16) for x in p[0].split('-'))
    maps.append((a, b, p[5] if len(p) > 5 else '[anon]'))
maps.sort()
mstarts = [m[0] for m in maps]
raw = open(f'{d}/samples.bin', 'rb').read()
rips = struct.unpack(f'{len(raw) // 8}Q', raw)

syms = sorted((int(a, 16), n.strip()) for a, n in (l.split(None, 1) for l in open(symf)))
saddr = [s[0] for s in syms]
dem = dict(zip([s[1] for s in syms], subprocess.run(['c++filt'], input='\n'.join(s[1] for s in syms),
                                                    capture_output=True, text=True).stdout.split('\n')))

def dso(r):
    i = bisect.bisect_right(mstarts, r) - 1
    if i >= 0 and maps[i][0] <= r < maps[i][1]:
        return maps[i][2].rsplit('/', 1)[-1]
    return '?'

import os
tids = struct.unpack(f'{len(rips)}I', open(f'{d}/tids.bin', 'rb').read()[:4 * len(rips)]) if os.path.exists(f'{d}/tids.bin') else [0] * len(rips)
names = {}
if os.path.exists(f'{d}/threads.txt'):
    for l in open(f'{d}/threads.txt'):
        names[int(l.split()[0])] = l[l.index('(') + 1:l.rindex(')')]
want = int(sys.argv[3]) if len(sys.argv) > 3 else None
print('samples per thread:', ', '.join(f'{t}({names.get(t, "?")})={c}' for t, c in collections.Counter(tids).most_common(8)))
rips = [r for r, t in zip(rips, tids) if want is None or t == want]
bydso = collections.Counter()
byfn = collections.Counter()
for r in rips:
    n = dso(r)
    bydso[n] += 1
    if n == 'mb_warband_linux':
        i = bisect.bisect_right(saddr, r) - 1
        byfn[dem.get(syms[i][1], syms[i][1]) if i >= 0 else '?'] += 1

tot = len(rips)
print(f'samples: {tot} (0.5 ms of GL-thread CPU each)')
print('\n== by DSO')
for n, c in bydso.most_common(20):
    print(f'{100 * c / tot:6.2f}%  {n}')
game = bydso['mb_warband_linux']
print(f'\n== top functions in mb_warband_linux (% of game-binary samples, {game} total)')
for n, c in byfn.most_common(40):
    print(f'{100 * c / game:6.2f}%  {n[:110]}')
groups = collections.Counter()
for n, c in byfn.items():
    k = n.split('::')[0] if '::' in n else n.split('(')[0]
    groups[k] += c
print('\n== by class / prefix')
for n, c in groups.most_common(25):
    print(f'{100 * c / game:6.2f}%  {n[:80]}')
