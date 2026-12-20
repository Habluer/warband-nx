#!/usr/bin/env python3
"""hostframes.py <samples.bin> <wb_lifted> [frames A-B | slow N,M,..] : the host sampler's profile (runtime/wn_main.c,
WN_SAMPLE + WN_SAMPLE_FRAMES: 24-byte records pc, thread, frame) by function, samples in libraries named through
<samples.bin>.maps (written at exit). Without a range: the whole file; "A-B": frames A..B; "slow 9536,11567": the
work before each of those frames (tour's "slow frames" list), one table each. Busiest thread only, unless THREADS=all."""
import bisect, collections, os, struct, subprocess, sys

path, exe = sys.argv[1], sys.argv[2]
data = open(path, 'rb').read()
recs = [struct.unpack_from('<QQQ', data, i) for i in range(0, len(data) - 23, 24)]
base = 0
maps = []      # (start, end, offset, file)
if os.path.exists(path + '.maps'):
    for l in open(path + '.maps'):
        p = l.split()
        if p[0] == 'base': base = int(p[1], 16); continue
        if len(p) >= 6 and 'x' in p[1] and p[5].startswith('/'):
            a, b = (int(x, 16) for x in p[0].split('-'))
            maps.append((a, b, int(p[2], 16), p[5]))


def symtab(f, dyn):
    out = []
    args = ['nm', '-n', '-C'] + (['-D'] if dyn else []) + [f]
    for l in subprocess.run(args, capture_output=True, text=True).stdout.splitlines():
        p = l.split(' ', 2)
        if len(p) == 3 and p[0] and p[1] in 'tTwWi': out.append((int(p[0], 16), p[2]))
    return out


exe_syms = symtab(exe, False)
exe_addrs = [a for a, _ in exe_syms]
orig = dict(symtab(os.path.expanduser('~/warband_linux/mb_warband_linux'), True)[::-1])
libs = {}


def lib_name(f, off):
    if f not in libs:
        s = symtab(f, False) or symtab(f, True)
        # file offset -> address: first PT_LOAD of a shared library starts at 0 for the libraries here
        libs[f] = (s, [a for a, _ in s])
    s, a = libs[f]
    i = bisect.bisect_right(a, off) - 1
    return os.path.basename(f) + ':' + (s[i][1][:80] if i >= 0 else '?')


def name(pc):
    if base and maps:
        absolute = pc + base
        for a, b, o, f in maps:
            if a <= absolute < b and not f.endswith(os.path.basename(exe)):
                return lib_name(f, absolute - a + o)
    i = bisect.bisect_right(exe_addrs, pc) - 1
    if i < 0: return '?'
    n = exe_syms[i][1]
    if n[:2] in ('f_', 'i_'):
        try: n += ' ' + orig.get(int(n[2:].split('.')[0], 16), '')[:70]
        except ValueError: pass
    return n


tids = collections.Counter(t for _, t, _ in recs)
main = tids.most_common(1)[0][0]
use = (lambda t: True) if os.environ.get('THREADS') == 'all' else (lambda t: t == main)
print('threads (samples):', tids.most_common(6), '| frames', min(f for *_, f in recs), '-', max(f for *_, f in recs))


def table(sel, title, top=40):
    c = collections.Counter(name(pc) for pc, t, f in recs if use(t) and sel(f))
    tot = sum(c.values()) or 1
    print('==', title, tot, 'samples (~ms CPU)')
    for n, k in c.most_common(top): print('%5.1f%% %5d  %s' % (100 * k / tot, k, n))


if len(sys.argv) > 4 and sys.argv[3] == 'slow':
    for w in (int(x) for x in sys.argv[4].split(',')): table(lambda f, w=w: f == w - 1, 'before frame %d:' % w, 15)
elif len(sys.argv) > 3:
    a, b = (int(x) for x in sys.argv[3].split('-'))
    table(lambda f: a <= f <= b, 'frames %d-%d:' % (a, b))
else:
    table(lambda f: True, 'all:')
