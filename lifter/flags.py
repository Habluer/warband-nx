"""Lazy flags: which instructions define/use which flags, liveness, and producer -> consumer resolution.

A producer saves its operands in locals (fa_/fb_/fr_<addr>).  A consumer with exactly one reaching
producer evaluates its condition straight from those operands (GCC turns `cmp; jl` back into one compare).
Consumers reached by several producers make each of them materialise the needed flags into the shared
locals cf/pf/zf/sf/of."""
CF, PF, ZF, SF, OF = 1, 2, 4, 8, 16
ALLF = 31
NAMES = {CF: 'cf', PF: 'pf', ZF: 'zf', SF: 'sf', OF: 'of'}

CC_USE = {'o': OF, 'no': OF, 'b': CF, 'ae': CF, 'e': ZF, 'ne': ZF, 'be': CF | ZF, 'a': CF | ZF, 's': SF, 'ns': SF,
          'p': PF, 'np': PF, 'l': SF | OF, 'ge': SF | OF, 'le': ZF | SF | OF, 'g': ZF | SF | OF}
CC_ALIAS = {'z': 'e', 'nz': 'ne', 'c': 'b', 'nc': 'ae', 'nae': 'b', 'nb': 'ae', 'na': 'be', 'nbe': 'a', 'nge': 'l',
            'nl': 'ge', 'ng': 'le', 'nle': 'g', 'pe': 'p', 'po': 'np'}

FULL = {'add', 'sub', 'cmp', 'neg', 'adc', 'sbb', 'and', 'or', 'xor', 'test', 'imul', 'mul', 'div', 'idiv',
        'bt', 'bts', 'btr', 'btc', 'bsf', 'bsr', 'ucomiss', 'comiss', 'ucomisd', 'comisd', 'lock cmpxchg',
        'cmpxchg', 'lock xadd', 'xadd', 'lock add', 'lock sub', 'lock and', 'lock or', 'lock xor',
        'repe cmpsb', 'repne scasb', 'popcnt'}


def cc_of(mn):
    """'jle' -> 'le', 'setne' -> 'ne', 'cmovb' -> 'b'; None if not a condition consumer"""
    for p in ('cmov', 'set', 'j'):
        if mn.startswith(p):
            c = mn[len(p):]
            c = CC_ALIAS.get(c, c)
            if c in CC_USE and not (p == 'j' and mn in ('jmp',)):
                return c
    return None


def use_def(ins):
    mn = ins.mn
    c = cc_of(mn)
    if c is not None and mn != 'jmp':
        return CC_USE[c], 0
    if mn in ('adc', 'sbb'):
        return CF, ALLF
    if mn in ('repe cmpsb', 'repne scasb'):
        return ALLF, ALLF          # rcx == 0 leaves the flags unchanged
    if mn in FULL:
        return 0, ALLF
    if mn in ('inc', 'dec', 'lock inc', 'lock dec'):
        return 0, ALLF & ~CF
    if mn in ('shl', 'shr', 'sar', 'sal'):
        o = ins.ops[1] if len(ins.ops) > 1 else ('i', 1, 8)
        if o[0] == 'i':
            n = o[1] & (63 if ins.ops[0][2] == 64 else 31)
            return (0, ALLF) if n else (0, 0)
        return 0, ALLF             # count may be 0 (flags unchanged): GCC never reads them; the emitter checks
    if mn in ('rol', 'ror'):
        o = ins.ops[1] if len(ins.ops) > 1 else ('i', 1, 8)
        if o[0] == 'i':
            return 0, CF | OF
        return 0, CF | OF
    if mn in ('call', 'ret', 'repz ret'):
        return 0, ALLF
    return 0, 0


def analyse(f, Fx):
    """Fx: emitter-like object with .term.  Returns (live_out per insn addr, consumers -> resolution)."""
    insns = f.insns
    ud = {ins.addr: use_def(ins) for ins in insns}
    # backward liveness per block
    blive = {b.start: 0 for b in f.blocks}
    changed = True
    rev = list(reversed(f.blocks))
    bud = {}
    for b in f.blocks:
        use = dfn = 0
        for k in range(b.hi - 1, b.lo - 1, -1):
            u, d = ud[insns[k].addr]
            use = (use & ~d) | u
            dfn |= d
        bud[b.start] = (use, dfn)
    while changed:
        changed = False
        for b in rev:
            out = 0
            for s in b.succs:
                out |= blive.get(s, 0)
            u, d = bud[b.start]
            li = u | (out & ~d)
            if li != blive[b.start]:
                blive[b.start] = li
                changed = True
    live_out = {}
    for b in f.blocks:
        live = 0
        for s in b.succs:
            live |= blive.get(s, 0)
        for k in range(b.hi - 1, b.lo - 1, -1):
            a = insns[k].addr
            live_out[a] = live
            u, d = ud[a]
            live = (live & ~d) | u
    # consumers
    consumers = [ins for ins in insns if ud[ins.addr][0]]
    if not consumers:
        return live_out, {}, set()
    res = {}
    need_global = []
    for b in f.blocks:
        for k in range(b.lo, b.hi):
            ins = insns[k]
            u = ud[ins.addr][0]
            if not u:
                continue
            # in-block backward search
            found = {}
            for j in range(k - 1, b.lo - 1, -1):
                d = ud[insns[j].addr][1]
                for fl in (CF, PF, ZF, SF, OF):
                    if u & fl and fl not in found and d & fl:
                        found[fl] = insns[j].addr
                if all(fl in found for fl in (CF, PF, ZF, SF, OF) if u & fl):
                    break
            if all(fl in found for fl in (CF, PF, ZF, SF, OF) if u & fl):
                res[ins.addr] = {fl: {a} for fl, a in found.items()}
            else:
                need_global.append((b, k, u, found))
    if need_global:
        reach = reaching(f, ud)
        for b, k, u, found in need_global:
            st = dict(reach[b.start])
            for j in range(b.lo, k):
                d = ud[insns[j].addr][1]
                for fl in (CF, PF, ZF, SF, OF):
                    if d & fl:
                        st[fl] = frozenset([insns[j].addr])
            res[insns[k].addr] = {fl: set(st.get(fl, ())) - {'entry'} for fl in (CF, PF, ZF, SF, OF) if u & fl}
    # resolution: single producer or materialise
    single = {}
    materialise = {}     # producer addr -> flags mask to write into shared vars
    for c, m in res.items():
        prods = set()
        for s in m.values():
            prods |= s
        if len(prods) == 1 and all(len(s) == 1 for s in m.values()):
            single[c] = next(iter(prods))
        else:
            single[c] = None
            for fl, s in m.items():
                for p in s:
                    materialise[p] = materialise.get(p, 0) | fl
    return live_out, single, materialise


def reaching(f, ud):
    insns = f.insns
    init = {fl: frozenset(['entry']) for fl in (CF, PF, ZF, SF, OF)}
    st_in = {f.start: init}
    gen = {}
    for b in f.blocks:
        g = {}
        for k in range(b.lo, b.hi):
            d = ud[insns[k].addr][1]
            for fl in (CF, PF, ZF, SF, OF):
                if d & fl:
                    g[fl] = frozenset([insns[k].addr])
        gen[b.start] = g
    work = [f.start]
    while work:
        a = work.pop()
        b = f.block_at[a]
        cur = dict(st_in[a])
        cur.update(gen[a])
        for s in b.succs:
            if s not in f.block_at:
                continue
            old = st_in.get(s)
            if old is None:
                st_in[s] = dict(cur)
                work.append(s)
            else:
                new = {fl: old.get(fl, frozenset()) | cur.get(fl, frozenset()) for fl in (CF, PF, ZF, SF, OF)}
                if new != old:
                    st_in[s] = new
                    work.append(s)
    for b in f.blocks:
        st_in.setdefault(b.start, {})
    return st_in
