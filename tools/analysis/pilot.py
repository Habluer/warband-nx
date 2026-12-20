#!/usr/bin/env python3
# Recompilation pilot: function boundaries, indirect branches, jump tables.
# usage: pilot.py <objdump.asm> <fde.txt> <funcsyms.txt> <out_dir>
import re, sys, collections, bisect, subprocess

asm_path, fde_path, sym_path, out = sys.argv[1:5]

fdes = sorted((int(a, 16), int(b, 16)) for a, b in (l.split() for l in open(fde_path)))
syms = {}
for l in open(sym_path):
    a, n = l.split(None, 1)
    syms.setdefault(int(a, 16), n.strip())

# parse instructions: addr -> (mnemonic, operands)
ins = []
rx = re.compile(r'^\s*([0-9a-f]+):\t(\S+)\s*(.*)$')
for l in open(asm_path):
    m = rx.match(l)
    if m:
        ins.append((int(m.group(1), 16), m.group(2), m.group(3)))
addrs = [i[0] for i in ins]
text_lo, text_hi = 0x9dd4f0, 0x9dd4f0 + 0xa39339

# coverage of .text by FDE ranges
fde_txt = [(a, b) for a, b in fdes if text_lo <= a < text_hi]
covered = sum(b - a for a, b in fde_txt)
starts = {a for a, _ in fde_txt}
named = sum(1 for a in starts if a in syms)
sym_in_text = {a for a in syms if text_lo <= a < text_hi}
sym_no_fde = len(sym_in_text - starts)

# instructions outside any FDE (excluding nop padding)
fstarts = [a for a, _ in fde_txt]
def owner(a):
    i = bisect.bisect_right(fstarts, a) - 1
    return fde_txt[i] if i >= 0 and fde_txt[i][0] <= a < fde_txt[i][1] else None
uncov = [x for x in ins if text_lo <= x[0] < text_hi and owner(x[0]) is None
         and not x[1].startswith(('nop', 'xchg')) and x[1] != 'data16']
uncov_funcs = collections.Counter()
for a, m, o in uncov:
    i = bisect.bisect_right(sorted(sym_in_text), a)
uncov_bytes_est = len(uncov)

# jump tables: jmp *reg preceded within 3 insns by a scaled table load
jt_abs = jt_reg = tailv = other_jreg = 0
for k, (a, m, o) in enumerate(ins):
    if m == 'jmp' and o.startswith('*'):
        ctx = ' | '.join(x[1] + ' ' + x[2] for x in ins[max(0, k - 4):k])
        if re.match(r'\*0x[0-9a-f]+\(,%\w+,8\)', o):
            jt_abs += 1
        elif re.match(r'\*%\w+$', o):
            if re.search(r'\(,%\w+,8\),%\w+', ctx) or re.search(r'\(%\w+,%\w+,4\)', ctx):
                jt_reg += 1
            elif re.search(r'mov\s+0x[0-9a-f]+\(%\w+\),%\w+|mov\s+\(%\w+\),%\w+', ctx):
                tailv += 1
            else:
                other_jreg += 1

ext = collections.Counter()
for a, m, o in ins:
    if m in ('cpuid', 'rdtsc', 'int3', 'syscall', 'ud2', 'hlt', 'pause', 'lock', 'xchg',
             'cmpxchg', 'prefetcht0', 'prefetchnta', 'sfence', 'mfence', 'lfence') or m.startswith('lock'):
        ext[m] += 1

with open(f'{out}/pilot_global.txt', 'w') as f:
    p = lambda *x: print(*x, file=f)
    p(f'.text bytes: {text_hi - text_lo}')
    p(f'FDE functions in .text: {len(fde_txt)}  bytes covered: {covered} ({100 * covered / (text_hi - text_lo):.2f}%)')
    p(f'FDE starts that have a dynsym name: {named} ({100 * named / len(fde_txt):.1f}%)')
    p(f'named text symbols without FDE: {sym_no_fde}')
    p(f'real (non-nop) instructions outside any FDE: {len(uncov)} of {len(ins)}')
    p(f'indirect jmp: absolute jump tables *tbl(,reg,8): {jt_abs}; reg jmp after table load: {jt_reg}; '
      f'tail calls via vtable/ptr: {tailv}; other jmp *reg: {other_jreg}')
    p('special instructions:', dict(ext))
    p('\nfirst uncovered instructions:')
    for a, m, o in uncov[:40]:
        p(f'  {a:x} {m} {o}')

# per-function pilot on subset
names = list(syms.values())
dem = dict(zip(names, subprocess.run(['c++filt'], input='\n'.join(names), capture_output=True, text=True).stdout.split('\n')))
pat = re.compile(r'^(rglVec3::|rglVec2::|rglMatrix|rglFrame|rglQuat|Agent::)')
rows = []
fmap = dict(fde_txt)
for a, n in sorted(syms.items()):
    if not (text_lo <= a < text_hi):
        continue
    dn = dem.get(n, n)
    if not pat.match(dn):
        continue
    end = fmap.get(a)
    i0 = bisect.bisect_left(addrs, a)
    body = []
    j = i0
    while j < len(ins) and (end is None and j < i0 + 2000 or end is not None and ins[j][0] < end):
        body.append(ins[j]); j += 1
        if end is None and ins[j - 1][1] == 'ret':
            break
    ind_call = sum(1 for x in body if x[1] == 'call' and x[2].startswith('*'))
    ind_jmp = sum(1 for x in body if x[1] == 'jmp' and x[2].startswith('*'))
    calls = sum(1 for x in body if x[1] == 'call')
    sse = sum(1 for x in body if re.search(r'(ss|sd|ps|pd)$', x[1]) or x[1] in ('shufps', 'unpcklps', 'movaps', 'movups'))
    # branch targets that leave the function (other than calls) = tail calls / shared code
    out_br = 0
    if end is not None:
        for x in body:
            if x[1].startswith('j') and not x[2].startswith('*'):
                t = re.match(r'([0-9a-f]+)', x[2])
                if t and not (a <= int(t.group(1), 16) < end):
                    out_br += 1
    rows.append((dn, a, (end or 0) - a, len(body), calls, ind_call, ind_jmp, sse, out_br, end is not None))

with open(f'{out}/pilot_subset.txt', 'w') as f:
    p = lambda *x: print(*x, file=f)
    p('subset: rglVec2/rglVec3/rglMatrix*/rglFrame*/rglQuat*/Agent::*')
    p(f'functions: {len(rows)}  with FDE: {sum(r[9] for r in rows)}')
    tot = lambda k: sum(r[k] for r in rows)
    p(f'insns {tot(3)} calls {tot(4)} indirect calls {tot(5)} indirect jmps {tot(6)} sse-float {tot(7)} '
      f'branches leaving function {tot(8)}')
    p('\nname\taddr\tbytes\tinsns\tcalls\tind_call\tind_jmp\tsse\tout_br')
    for r in sorted(rows, key=lambda r: -r[3]):
        p(f'{r[0][:90]}\t{r[1]:x}\t{r[2]}\t{r[3]}\t{r[4]}\t{r[5]}\t{r[6]}\t{r[7]}\t{r[8]}')
