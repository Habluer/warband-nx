#!/usr/bin/env python3
"""compare.py <orig prof dir> <lifted prof dir> <mb_warband_linux> <wb_lifted>
Per guest function: logic-thread CPU ms/frame in the original vs the lifted build (wbprof samples, 0.5 ms each).
The logic thread is the process' main thread (smallest tid)."""
import bisect, collections, struct, subprocess, sys

def load(d):
    rips = struct.unpack_from(f'{len(open(d + "/samples.bin", "rb").read()) // 8}Q', open(d + '/samples.bin', 'rb').read())
    tids = struct.unpack(f'{len(rips)}I', open(d + '/tids.bin', 'rb').read()[:4 * len(rips)])
    frames = sum(1 for _ in open(d + '/frames.txt'))
    maps = []
    for l in open(d + '/maps.txt'):
        p = l.split()
        a, b = (int(x, 16) for x in p[0].split('-'))
        maps.append((a, b, int(p[2], 16), p[5] if len(p) > 5 else ''))
    main = min(t for t in tids)
    return [r for r, t in zip(rips, tids) if t == main], frames, maps

def nm(path):
    out = subprocess.run(['nm', '-n', '--defined-only', path], capture_output=True, text=True).stdout.split('\n')
    s = [(int(l.split()[0], 16), l.split()[2]) for l in out if len(l.split()) == 3 and l.split()[1] in 'tTwW']
    return [x[0] for x in s], [x[1] for x in s]

def resolve(addrs, names, v):
    i = bisect.bisect_right(addrs, v) - 1
    return names[i] if i >= 0 else '?'

od, ld, oexe, lexe = sys.argv[1:5]
orips, ofr, omaps = load(od)
lrips, lfr, lmaps = load(ld)
oa, on = nm(oexe)
ds = subprocess.run(['nm', '-D', '-n', '--defined-only', oexe], capture_output=True, text=True).stdout.split('\n')
dsym = sorted((int(l.split()[0], 16), l.split()[2]) for l in ds if len(l.split()) == 3 and l.split()[1] in 'tTwW')
oa, on = [x[0] for x in dsym], [x[1] for x in dsym]
la, ln = nm(lexe)
base = min(a for a, b, off, p in lmaps if p.endswith('wb_lifted'))
guest_name = dict(zip(oa, on))
oc, lc = collections.Counter(), collections.Counter()
for r in orips:
    oc[resolve(oa, on, r) if 0x400000 <= r < 0x1500000 else 'other(libs)'] += 1
for r in lrips:
    n = resolve(la, ln, r - base) if base <= r < base + (1 << 28) else 'other(libs)'
    if n.startswith('f_') or n.startswith('i_'):
        g = int(n[2:].split('_')[0], 16)
        n = guest_name.get(g, n)
    lc[n] += 1
ms = lambda c, fr: c * 0.5 / fr
print(f'frames: original {ofr}, lifted {lfr}; logic thread total ms/frame: original {ms(len(orips), ofr):.2f}, lifted {ms(len(lrips), lfr):.2f}')
dem = {}
keys = [k for k, _ in (oc + lc).most_common(45)]
d = subprocess.run(['c++filt'], input='\n'.join(keys), capture_output=True, text=True).stdout.split('\n')
print(f'{"orig":>7} {"lifted":>7} {"ratio":>6}  function')
for k, dn in zip(keys, d):
    o, l = ms(oc[k], ofr), ms(lc[k], lfr)
    print(f'{o:7.3f} {l:7.3f} {l / o if o else 0:6.2f}  {dn[:100]}')
