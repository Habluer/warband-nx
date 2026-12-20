#!/usr/bin/env python3
"""samples.py <samples.bin> <wb_lifted> [thread] : the WN_SAMPLE profile (runtime/wn_main.c) by function.
Without a thread: samples per thread; with one (its tid, or 'top' for the busiest): its top functions by self
samples, lifted functions f_xxxxxx named from the original binary's symbols (~/warband_linux/mb_warband_linux)."""
import bisect, collections, os, struct, subprocess, sys

data = open(sys.argv[1], 'rb').read()
recs = [struct.unpack_from('<QQ', data, i) for i in range(0, len(data) - 15, 16)]
syms = []
for l in subprocess.run(['nm', '-n', sys.argv[2]], capture_output=True, text=True).stdout.splitlines():
    p = l.split()
    if len(p) == 3 and p[1] in 'tTwW': syms.append((int(p[0], 16), p[2]))
addrs = [a for a, _ in syms]
orig = {}
for l in subprocess.run(['nm', '-D', '-C', os.path.expanduser('~/warband_linux/mb_warband_linux')], capture_output=True, text=True).stdout.splitlines():
    p = l.split(' ', 2)
    if len(p) == 3 and p[0] and p[1] in 'tTwW': orig.setdefault(int(p[0], 16), p[2])
def name(pc):
    i = bisect.bisect_right(addrs, pc) - 1
    if i < 0: return '?'
    n = syms[i][1]
    if n.startswith('f_'):
        base = n[2:].split('_')[0]
        try: return '%s %s' % (n, orig.get(int(base, 16), '')[:70])
        except ValueError: pass
    return n
by_tid = collections.Counter(t for _, t in recs)
if len(sys.argv) < 4:
    for t, n in by_tid.most_common(8): print('thread %d: %d samples (%.1f s)' % (t, n, n / 1000))
    sys.exit()
tid = by_tid.most_common(1)[0][0] if sys.argv[3] == 'top' else int(sys.argv[3])
c = collections.Counter(name(pc) for pc, t in recs if t == tid)
tot = sum(c.values())
print('thread %d: %d samples' % (tid, tot))
for n, k in c.most_common(int(os.environ.get('TOP', '40'))): print('%6.2f%%  %s' % (100 * k / tot, n))
