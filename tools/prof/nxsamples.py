#!/usr/bin/env python3
"""nxsamples.py <samples_N.bin> <warband.elf> [top] : the console sampling profile (runtime/nx/wn_nx_prof.c,
wnx_sample_*) by function, per thread (logic, render): self samples, and for library/runtime leaves (memcpy, malloc,
libm, lifter helpers) the callers by lr. Lifted functions f_xxxxxx are named from the original binary."""
import bisect, collections, os, struct, subprocess, sys

data = open(sys.argv[1], 'rb').read()
magic, anchor, n = struct.unpack_from('<QQQ', data, 0)
names_th = {0: 'logic', 1: 'render'}
if magic >> 56 == 0x33:        # v3: every registered thread, with their names
    nth = struct.unpack_from('<Q', data, 24)[0]
    names_th = {i: data[32 + 16 * i:48 + 16 * i].split(b'\0')[0].decode() for i in range(nth)}
    base = 32 + 16 * nth
else:
    base = 24
if magic >> 56 in (0x32, 0x33):      # frame-record chains (12 return addresses)
    recs = []
    for i in range(n):
        pc, lr, th, k = struct.unpack_from('<QQII', data, base + 120 * i)
        recs.append((pc, lr, th, struct.unpack_from('<%dQ' % k, data, base + 120 * i + 24)))
else:
    recs = [struct.unpack_from('<QQII', data, 24 + 24 * i) + ((),) for i in range(n)]
top = int(sys.argv[3]) if len(sys.argv) > 3 else 40
syms = []
for l in subprocess.run(['nm', '-n', sys.argv[2]], capture_output=True, text=True).stdout.splitlines():
    p = l.split()
    if len(p) == 3 and p[1] in 'tTwW': syms.append((int(p[0], 16), p[2]))
addrs = [a for a, _ in syms]
link = dict((s, a) for a, s in syms).get('wnx_sample_begin')
off = anchor - link
orig = {}
for l in subprocess.run(['nm', '-D', '-C', os.path.expanduser('~/warband_linux/mb_warband_linux')], capture_output=True, text=True).stdout.splitlines():
    p = l.split(' ', 2)
    if len(p) == 3 and p[0] and p[1] in 'tTwW': orig.setdefault(int(p[0], 16), p[2])
def name(pc):
    i = bisect.bisect_right(addrs, pc - off) - 1
    if i < 0: return '?'
    s = syms[i][1]
    if s.startswith('f_'):
        try: return '%s %s' % (s, orig.get(int(s[2:].split('_')[0], 16), '')[:60])
        except ValueError: pass
    return s
render_i = [i for i, nm_ in names_th.items() if nm_ == 'render']
fr = os.environ.get('FRAMES')     # FRAMES=12669,12670: only the samples taken during those tour frames (bits 16-31 of th)
if fr:
    want = {int(x) & 0xffff for x in fr.split(',')}
    recs = [r for r in recs if r[2] >> 16 in want]
    print('frames %s: %d samples' % (fr, len(recs)))
groups = [(i, names_th[i]) for i in sorted(set(r[2] & 0xff for r in recs))]
if render_i: groups.append((0x100 | render_i[0], 'render, phase 1 (the logic thread waits for its end)'))
for th, tn in groups:
    rs = [r for r in recs if (r[2] & 0xffff == th if th & 0x100 else r[2] & 0xff == th)]
    if not rs: continue
    c = collections.Counter(name(r[0]) for r in rs)
    print('== %s thread: %d samples' % (tn, len(rs)))
    for f, k in c.most_common(top): print('%6.2f%%  %s' % (100 * k / len(rs), f[:100]))
    if any(r[3] for r in rs):
        inc = collections.Counter()
        for r in rs:
            seen = set(name(a) for a in (r[0],) + tuple(x - 4 for x in r[3]))
            for f in seen: inc[f] += 1
        print('-- inclusive (the function or something it called was running):')
        for f, k in inc.most_common(top): print('%6.2f%%  %s' % (100 * k / len(rs), f[:100]))
        waits = collections.Counter()
        for r in rs:
            if name(r[0]) not in ('svcWaitProcessWideKeyAtomic', 'svcArbitrateLock', 'svcWaitSynchronization', 'svcSleepThread'): continue
            chain = [name(x - 4) for x in r[3]]
            keep = [f for f in chain if f.startswith(('f_', 'wn', '__wrap', 'run', 'flush', 'serve', 'worker', 'SDL', 'dkgl', 'game', 'gl', '_ZN4FMOD'))]
            waits['%s <- %s' % (name(r[0]), ' <- '.join(x.split(' (')[0][:45] for x in keep[:4]))] += 1
        print('-- waits by call chain:')
        for w, k in waits.most_common(15): print('%6.2f%%  %s' % (100 * k / len(rs), w[:230]))
    lib = [f for f, _ in c.most_common(200) if not f.startswith('f_')]
    groups = collections.Counter()
    for f in lib: groups[f] += c[f]
    print('-- not lifted code (runtime, newlib, libm, libnx, driver): %.1f%%' % (100 * sum(groups.values()) / len(rs)))
    for f, k in groups.most_common(15):
        callers = collections.Counter(name(r[1]) for r in rs if name(r[0]) == f)
        print('%6.2f%%  %-30s callers: %s' % (100 * k / len(rs), f[:30], '; '.join('%s %d' % (cn[:50], cc) for cn, cc in callers.most_common(3))))
