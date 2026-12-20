"""Whole-program model: functions (from .eh_frame), CFG, jump tables, calls, LSDA landing pads.

Built once and pickled (see load()).  Everything downstream works on Function objects."""
import os
import pickle
import struct
import sys

import decode
import elfinfo

JCC = {'je', 'jne', 'jb', 'jae', 'ja', 'jbe', 'jl', 'jge', 'jg', 'jle', 'js', 'jns', 'jo', 'jno', 'jp', 'jnp'}
NORETURN_IMPORTS = {'__stack_chk_fail', 'exit', 'abort', '_exit', '__assert_fail', '_Unwind_Resume', '__cxa_rethrow',
                    '__cxa_throw', '_ZSt24__throw_out_of_range_fmtPKcz', '_ZSt20__throw_length_errorPKc',
                    '_ZSt19__throw_logic_errorPKc', '_ZSt17__throw_bad_allocv', '__cxa_throw_bad_array_new_length',
                    '__cxa_pure_virtual'}
TRAPS = {'int3', 'ud2', 'hlt'}


class Block:
    __slots__ = ('start', 'end', 'succs', 'preds', 'term', 'lo', 'hi', 'eh_succs')

    def __init__(self, lo, hi, start, end):
        self.lo, self.hi = lo, hi            # insn index range [lo, hi)
        self.start, self.end = start, end    # address range
        self.succs = []
        self.preds = []
        self.eh_succs = []
        self.term = None


class Function:
    def __init__(self, start, end, name, insns, lsda):
        self.start, self.end, self.name, self.insns, self.lsda = start, end, name, insns, lsda
        self.idx = {ins.addr: k for k, ins in enumerate(insns)}
        self.blocks = []
        self.block_at = {}
        self.jtables = {}       # jmp insn addr -> list of target addrs
        self.term = {}          # insn addr -> terminator descriptor
        self.callsites = []     # (insn addr, kind, target)
        self.landing = {}       # call-site range list: (start, end, lp, action)
        self.problems = []


def u_leb(b, p):
    r = s = 0
    while True:
        c = b[p]; p += 1
        r |= (c & 0x7f) << s; s += 7
        if c < 0x80:
            return r, p


def s_leb(b, p):
    r = s = 0
    while True:
        c = b[p]; p += 1
        r |= (c & 0x7f) << s; s += 7
        if c < 0x80:
            if c & 0x40:
                r -= 1 << s
            return r, p


def read_enc(im, b, p, enc, base_addr):
    """read a DW_EH_PE encoded pointer at offset p of bytes b (located at base_addr)"""
    if enc == 0xff:
        return None, p
    fmt = enc & 0x0f
    app = enc & 0x70
    here = base_addr + p
    if fmt == 0x01:
        v, p = u_leb(b, p)
    elif fmt == 0x09:
        v, p = s_leb(b, p)
    elif fmt == 0x03:
        v = struct.unpack_from('<I', b, p)[0]; p += 4
    elif fmt == 0x0b:
        v = struct.unpack_from('<i', b, p)[0]; p += 4
    elif fmt == 0x00 or fmt == 0x04:
        v = struct.unpack_from('<Q', b, p)[0]; p += 8
    elif fmt == 0x02:
        v = struct.unpack_from('<H', b, p)[0]; p += 2
    else:
        raise ValueError(f'enc {enc:x}')
    if app == 0x10:
        v += here
    return v, p


def parse_lsda(im, lsda, fstart):
    b = im.read(lsda, 4096)
    p = 0
    lpenc = b[p]; p += 1
    lpstart = fstart
    if lpenc != 0xff:
        lpstart, p = read_enc(im, b, p, lpenc, lsda)
    ttenc = b[p]; p += 1
    ttbase = None
    if ttenc != 0xff:
        off, p = u_leb(b, p)
        ttbase = lsda + p + off
    csenc = b[p]; p += 1
    cslen, p = u_leb(b, p)
    end = p + cslen
    sites = []
    while p < end:
        s, p = read_enc(im, b, p, csenc, lsda)
        l, p = read_enc(im, b, p, csenc, lsda)
        lp, p = read_enc(im, b, p, csenc, lsda)
        act, p = u_leb(b, p)
        sites.append((lpstart + s, lpstart + s + l, lpstart + lp if lp else 0, act))
    actions_base = lsda + end
    return {'sites': sites, 'ttenc': ttenc, 'ttbase': ttbase, 'actions': actions_base}


class Program:
    def __init__(self, path):
        self.im = elfinfo.Image(path)
        im = self.im
        self.code_lo, self.code_hi = im.code_range()
        self.data_lo, self.data_hi = im.data_range()
        plt = im.sections['.plt']
        self.plt_lo, self.plt_hi = plt[0], plt[0] + plt[1]
        if '.plt.got' in im.sections:
            self.plt_hi = max(self.plt_hi, im.sections['.plt.got'][0] + im.sections['.plt.got'][1])
        self.funcs = {}
        dec = decode.Decoder()
        for s, e, lsda in im.fdes:
            if not (self.code_lo <= s < self.code_hi) or self.plt_lo <= s < self.plt_hi:
                continue
            name = im.syms.get(s, f'sub_{s:x}')
            insns = dec.decode(im.read(s, e - s), s)
            self.funcs[s] = Function(s, e, name, insns, lsda)
        self.starts = sorted(self.funcs)
        for f in self.funcs.values():
            self.build_cfg(f)

    def import_at(self, a):
        return self.im.plt.get(a)

    # ---------------------------------------------------------------- CFG
    def rel_table(self, f, k):
        """'lea Rb,[T]; ... movsxd Rd,[Rb+Ri*4]; add R,Rd; jmp R' -> (T, Ri, index of movsxd)"""
        r = f.insns[k].ops[0][1]
        j = k - 1
        while j >= 0 and k - j < 12:
            p = f.insns[j]
            if p.mn == 'add' and p.ops[0][0] == 'r' and p.ops[0][1] == r and p.ops[1][0] == 'r':
                break
            if p.wr & (1 << decode.REGBIT[r]):
                return None
            j -= 1
        else:
            return None
        rd = f.insns[j].ops[1][1]
        # one of {r, rd} holds the s32 entry (movsxd e,[b + i*4]); the other one is the table base b
        for m in range(j - 1, max(-1, j - 12), -1):
            p = f.insns[m]
            if p.mn == 'movsxd' and p.ops[0][1] in (r, rd) and p.ops[1][0] == 'm' and p.ops[1][4] == 4 and p.ops[1][5] == 0:
                e = p.ops[0][1]
                other = rd if e == r else r
                rb, ri = p.ops[1][2], p.ops[1][3]
                if rb != other:
                    return None
                # table base: lea/mov into rb, possibly long before (kept in a callee-saved register)
                for walker in (self.walk_back(f, m, 600), range(m - 1, max(-1, m - 600), -1)):
                    for q in walker:
                        pq = f.insns[q]
                        if pq.mn == 'lea' and pq.ops[0][1] == rb and pq.ops[1][2] == 'abs' and pq.ops[1][3] is None:
                            return pq.ops[1][5], ri, m
                        if pq.mn == 'mov' and pq.ops[0][0] == 'r' and pq.ops[0][1] == rb and pq.ops[1][0] == 'i':
                            return pq.ops[1][1], ri, m
                        if pq.wr & (1 << decode.REGBIT[rb]):
                            break
                return None
        return None

    def walk_back(self, f, k, limit):
        """indices of instructions executed before insn k: fallthrough predecessors, jumping to the first
        branch source when the previous instruction cannot fall through (ret/jmp/padding)"""
        if not hasattr(f, '_branch_src'):
            f._branch_src = {}
            for n, q in enumerate(f.insns):
                if (q.mn in JCC or q.mn == 'jmp') and q.ops and q.ops[0][0] == 'i':
                    f._branch_src.setdefault(q.ops[0][1], []).append(n)
        j, last, steps, seen = k - 1, k, 0, set()
        while j >= 0 and steps < limit:
            steps += 1
            p = f.insns[j]
            if p.mn in ('nop', 'xchg') and (p.mn == 'nop' or p.ops[0] == p.ops[1]):
                j -= 1
                continue
            if p.mn in ('ret', 'repz ret', 'jmp') or p.mn in TRAPS or f.term.get(p.addr, ('',))[0] == 'noreturn':
                src = [x for x in f._branch_src.get(f.insns[last].addr, []) if x not in seen]
                if not src:
                    return
                seen.add(src[0])
                j = src[0]
                continue
            last = j
            yield j
            j -= 1

    def find_bound(self, f, k, idx):
        """number of entries of a jump table indexed by register idx at insn k (cmp + ja/jae/jbe/jb).
        Walks backwards along fallthrough, jumping to a branch source when the previous insn cannot fall through."""
        if not hasattr(f, '_branch_src'):
            f._branch_src = {}
            for n, q in enumerate(f.insns):
                if (q.mn in JCC or q.mn == 'jmp') and q.ops and q.ops[0][0] == 'i':
                    f._branch_src.setdefault(q.ops[0][1], []).append(n)
        regs, mems = {idx}, set()
        j, steps, last = k - 1, 0, k
        while j >= 0 and steps < 80:
            steps += 1
            p = f.insns[j]
            if p.mn in ('nop', 'xchg') and (p.mn == 'nop' or p.ops[0] == p.ops[1]):
                j -= 1
                continue
            if p.mn in ('ret', 'repz ret', 'jmp') or p.mn in TRAPS or f.term.get(p.addr, ('',))[0] == 'noreturn':
                src = f._branch_src.get(f.insns[last].addr)
                if not src:
                    return None
                j = src[0]
                continue
            last = j
            if p.mn == 'cmp' and p.ops[1][0] == 'i' and (
                    (p.ops[0][0] == 'r' and p.ops[0][1] in regs) or (p.ops[0][0] == 'm' and p.ops[0][1:6] in mems)):
                for q in f.insns[j + 1:j + 24]:
                    if q.mn in ('ja', 'jbe'):
                        return p.ops[1][1] + 1
                    if q.mn in ('jae', 'jb'):
                        return p.ops[1][1]
                    if q.mn in JCC:
                        break
            for r in list(regs):
                if p.wr & (1 << decode.REGBIT[r]):
                    regs.discard(r)
                    if p.mn in ('mov', 'movzx') and p.ops[1][0] == 'r':
                        regs.add(p.ops[1][1])
                    elif p.mn in ('mov', 'movzx') and p.ops[1][0] == 'm':
                        mems.add(p.ops[1][1:6])
            if not regs and not mems:
                return None
            j -= 1
        return None

    def jump_table(self, f, k):
        """k = index of 'jmp [idx*8 + T]' or relative-table 'jmp R'. Returns list of targets or None."""
        ins = f.insns[k]
        o = ins.ops[0]
        rel = None
        if o[0] == 'r':
            rel = self.rel_table(f, k)
            if rel is None:
                return None
            table, idx, k = rel
        elif o[0] != 'm' or o[3] is None or o[4] != 8 or o[2] is not None:
            return None
        else:
            table, idx = o[5], o[3]
        bound = self.find_bound(f, k, idx)
        targets = []
        n = bound if bound is not None else 4096
        for i in range(n):
            if rel:
                d = self.im.s32(table + 4 * i)
                t = None if d is None else table + d
            else:
                t = self.im.u64(table + 8 * i)
            if t is None or not (f.start <= t < f.end) or t not in f.idx:
                if bound is not None:
                    f.problems.append(f'jtable {ins.addr:x} entry {i} outside function')
                    return None
                break
            targets.append(t)
        if bound is None:
            f.problems.append(f'jtable {ins.addr:x} unbounded, {len(targets)} entries guessed')
        return targets

    def build_cfg(self, f):
        insns = f.insns
        leaders = {f.start}
        term = f.term
        if f.lsda:
            try:
                f.landing = parse_lsda(self.im, f.lsda, f.start)
                for s, e, lp, act in f.landing['sites']:
                    if lp:
                        leaders.add(lp)
            except Exception as ex:
                f.problems.append(f'lsda parse: {ex}')
                f.landing = {}
        for k, ins in enumerate(insns):
            mn = ins.mn
            if mn in ('ret', 'repz ret') or (mn == 'ret' and ins.prefix):
                term[ins.addr] = ('ret',)
            elif mn == 'jmp':
                o = ins.ops[0]
                if o[0] == 'i':
                    t = o[1]
                    if f.start <= t < f.end:
                        term[ins.addr] = ('jmp', t); leaders.add(t)
                    elif t in self.funcs:
                        term[ins.addr] = ('tail', t)
                    elif self.plt_lo <= t < self.plt_hi:
                        term[ins.addr] = ('tailimp', self.import_at(t))
                    else:
                        term[ins.addr] = ('xjump', t)
                        f.problems.append(f'jump into another function {ins.addr:x} -> {t:x}')
                else:
                    tg = self.jump_table(f, k)
                    if tg is not None:
                        f.jtables[ins.addr] = tg
                        term[ins.addr] = ('switch', tg)
                        leaders.update(tg)
                    else:
                        term[ins.addr] = ('tailind',)
            elif mn in JCC:
                t = ins.ops[0][1]
                if f.start <= t < f.end:
                    term[ins.addr] = ('jcc', t); leaders.add(t)
                elif t in self.funcs:
                    term[ins.addr] = ('jcctail', t)
                elif self.plt_lo <= t < self.plt_hi:
                    term[ins.addr] = ('jcctailimp', self.import_at(t))
                else:
                    term[ins.addr] = ('jccx', t)
                    f.problems.append(f'jcc into another function {ins.addr:x} -> {t:x}')
            elif mn == 'call':
                o = ins.ops[0]
                if o[0] == 'i':
                    t = o[1]
                    if self.plt_lo <= t < self.plt_hi:
                        name = self.import_at(t)
                        f.callsites.append((ins.addr, 'imp', name))
                        if name in NORETURN_IMPORTS:
                            term[ins.addr] = ('noreturn', name)
                    elif t in self.funcs:
                        f.callsites.append((ins.addr, 'dir', t))
                    elif t == self.im.sections['.init'][0]:
                        f.callsites.append((ins.addr, 'nop', t))     # _init: only calls __gmon_start__ if set
                    else:
                        f.callsites.append((ins.addr, 'bad', t))
                        f.problems.append(f'call to non-function {ins.addr:x} -> {t:x}')
                else:
                    f.callsites.append((ins.addr, 'ind', None))
            elif mn in TRAPS:
                term[ins.addr] = ('trap',)
            if ins.addr in term and k + 1 < len(insns):
                leaders.add(insns[k + 1].addr)
        # blocks
        starts = sorted(a for a in leaders if a in f.idx)
        for a in leaders:
            if a not in f.idx:
                f.problems.append(f'branch target {a:x} not on an instruction boundary')
        for n, a in enumerate(starts):
            lo = f.idx[a]
            hi = f.idx[starts[n + 1]] if n + 1 < len(starts) else len(insns)
            b = Block(lo, hi, a, insns[hi - 1].nxt)
            f.blocks.append(b)
            f.block_at[a] = b
        for b in f.blocks:
            last = insns[b.hi - 1]
            t = term.get(last.addr)
            fall = last.nxt if last.nxt < f.end else None
            if t is None:
                b.term = ('fall',)
                b.succs = [fall] if fall is not None else []
                if fall is None:
                    b.term = ('falloff',)
            else:
                b.term = t
                k = t[0]
                if k == 'jmp':
                    b.succs = [t[1]]
                elif k == 'jcc':
                    b.succs = [t[1]] + ([fall] if fall is not None else [])
                elif k in ('jcctail', 'jcctailimp', 'jccx'):
                    b.succs = [fall] if fall is not None else []
                elif k == 'switch':
                    b.succs = list(dict.fromkeys(t[1]))
                else:
                    b.succs = []
        if f.landing:
            for s, e, lp, act in f.landing['sites']:
                if not lp or lp not in f.block_at:
                    continue
                for b in f.blocks:
                    if b.start < e and s < b.end:
                        if any(insns[j].mn == 'call' and s <= insns[j].addr < e for j in range(b.lo, b.hi)):
                            b.eh_succs.append(lp)
        for b in f.blocks:
            for s in b.succs + b.eh_succs:
                if s in f.block_at:
                    f.block_at[s].preds.append(b.start)


def load(path, cache):
    if os.path.exists(cache) and os.path.getmtime(cache) > max(os.path.getmtime(path), os.path.getmtime(__file__),
                                                               os.path.getmtime(decode.__file__)):
        with open(cache, 'rb') as fh:
            return pickle.load(fh)
    sys.setrecursionlimit(100000)
    p = Program(path)
    with open(cache, 'wb') as fh:
        pickle.dump(p, fh, protocol=5)
    return p
