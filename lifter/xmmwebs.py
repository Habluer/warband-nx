"""Scalar typing of xmm values ("webs").

Every definition of an xmm register starts a value; definitions that reach a common use are one web.
Scalar instructions with a register destination (addss, movss r,r, cvtsi2ss, ...) keep the upper lanes
of the destination, so their definition joins the web of the destination's previous value.  A web is
f32 when every instruction that defines or uses it treats it as a lane-0 float; it then lives in the C
float variable xmmN_f instead of the vector xmmN.  At calls and returns a value crosses into vector
form ((v4f){x}): only lane 0 is meaningful there for f32 webs by construction."""
import decode

B = decode.REGBIT
XREGS = [f'xmm{i}' for i in range(16)]

F32_OK = {'addss', 'subss', 'mulss', 'divss', 'minss', 'maxss', 'sqrtss', 'ucomiss', 'comiss', 'cvtsi2ss',
          'cvttss2si', 'cvtss2si', 'movss', 'cmpeqss', 'cmpltss', 'cmpless', 'cmpunordss', 'cmpneqss',
          'cmpnltss', 'cmpnless', 'cmpordss', 'andps', 'andnps', 'orps', 'xorps', 'pxor', 'xorpd', 'movd',
          'rsqrtss', 'rcpss'}
COPY = {'movaps', 'movups', 'movapd', 'movdqa', 'movdqu', 'movupd'}


def xmm_ops(ins):
    return [o[1] for o in ins.ops if o[0] == 'r' and o[1].startswith('xmm')]


def insn_rw(ins):
    """(reads, writes) xmm register names of an ordinary (non-call) instruction"""
    r = [x for x in XREGS if ins.rd >> B[x] & 1]
    w = [x for x in XREGS if ins.wr >> B[x] & 1]
    return r, w


class Webs:
    def __init__(self, f, call_uses, ret_uses, param_xmm):
        """call_uses(ins) -> (list of xmm used as arguments, list defined by the call) for call-like insns,
        or None for ordinary ones; ret_uses(ins) -> xmm read by a return/tail call; param_xmm = inputs"""
        self.f = f
        self.parent = {}
        self.use = {}        # (insn addr, reg) -> def id (representative after finish)
        self.dfn = {}        # (insn addr, reg) -> def id
        self.vec = set()     # def ids that must be vector
        insns = f.insns
        # ---- per instruction reads/writes
        rw = {}
        for ins in insns:
            cu = call_uses(ins)
            if cu is not None:
                rw[ins.addr] = (cu[0], cu[1], 'call')
                continue
            rr = ret_uses(ins)
            if rr is not None:
                rw[ins.addr] = (rr, [], 'ret')
                continue
            r, w = insn_rw(ins)
            rw[ins.addr] = (r, w, 'insn')
        # ---- reaching definitions per register (block level, then within blocks)
        entry_defs = {x: ('entry', x) for x in XREGS}
        gen = {}
        for b in f.blocks:
            g = {}
            for k in range(b.lo, b.hi):
                ins = insns[k]
                for x in rw[ins.addr][1]:
                    g[x] = frozenset([(ins.addr, x)])
            gen[b.start] = g
        rin = {b.start: {} for b in f.blocks}
        rin[f.start] = {x: frozenset([entry_defs[x]]) for x in XREGS}
        work = [f.start]
        inq = {f.start}
        while work:
            a = work.pop()
            inq.discard(a)
            b = f.block_at[a]
            cur = dict(rin[a])
            cur.update(gen[a])
            for s_ in b.succs + b.eh_succs:
                if s_ not in rin:
                    continue
                old = rin[s_]
                changed = False
                new = dict(old)
                for x, ds in cur.items():
                    o = old.get(x)
                    if o is None or not ds <= o:
                        new[x] = (o or frozenset()) | ds
                        changed = True
                if changed:
                    rin[s_] = new
                    if s_ not in inq:
                        work.append(s_)
                        inq.add(s_)
        for b in f.blocks:
            cur = dict(rin[b.start])
            for k in range(b.lo, b.hi):
                ins = insns[k]
                r, w, kind = rw[ins.addr]
                for x in r:
                    ds = cur.get(x, frozenset())
                    ds = [d for d in ds]
                    if not ds:
                        continue
                    self.use[(ins.addr, x)] = ds[0]
                    for d in ds[1:]:
                        self.union(ds[0], d)
                for x in w:
                    d = (ins.addr, x)
                    self.find(d)
                    self.dfn[(ins.addr, x)] = d
                    if x in r and kind == 'insn':        # merge: upper lanes flow through
                        prev = self.use.get((ins.addr, x))
                        if prev is not None:
                            self.union(d, prev)
                    cur[x] = frozenset([d])
        # ---- typing
        for ins in insns:
            r, w, kind = rw[ins.addr]
            if kind != 'insn':
                continue
            mn = ins.mn
            ex = xmm_ops(ins)
            if not ex:
                continue
            if mn in COPY and len(ex) == 2 and ins.ops[0][0] == 'r' and ins.ops[1][0] == 'r':
                # register copy: both sides must have the same representation
                du = self.use.get((ins.addr, ex[1]))
                dd = self.dfn.get((ins.addr, ex[0]))
                if du is not None and dd is not None:
                    self.union(du, dd)
                continue
            if mn == 'cvtss2sd':
                self.mark_vec_def(ins.addr, ex[0])
                continue
            if mn == 'cvtsd2ss':
                if ins.ops[1][0] == 'r':
                    self.mark_vec_use(ins.addr, ex[1])
                continue
            if mn in F32_OK:
                continue
            for x in set(r) | set(w):
                if x in ex:
                    self.mark_vec_use(ins.addr, x)
                    self.mark_vec_def(ins.addr, x)
            for x in r:
                self.mark_vec_use(ins.addr, x)
            for x in w:
                self.mark_vec_def(ins.addr, x)
        bad = {self.find(d) for d in self.vec}
        self.f32_defs = set()
        for d in list(self.parent):
            if self.find(d) not in bad:
                self.f32_defs.add(d)

    def find(self, d):
        p = self.parent
        p.setdefault(d, d)
        root = d
        while p[root] != root:
            root = p[root]
        while p[d] != root:
            p[d], d = root, p[d]
        return root

    def union(self, a, b):
        ra, rb = self.find(a), self.find(b)
        if ra != rb:
            self.parent[ra] = rb

    def mark_vec_use(self, addr, x):
        d = self.use.get((addr, x))
        if d is not None:
            self.vec.add(d)

    def mark_vec_def(self, addr, x):
        d = self.dfn.get((addr, x))
        if d is not None:
            self.vec.add(d)

    # ---- queries for the emitter
    def use_f32(self, addr, x):
        d = self.use.get((addr, x))
        return d is not None and d in self.f32_defs

    def def_f32(self, addr, x):
        d = self.dfn.get((addr, x))
        return d is not None and d in self.f32_defs

    def entry_f32(self, x):
        return ('entry', x) in self.f32_defs and ('entry', x) in self.parent
