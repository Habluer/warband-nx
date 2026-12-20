"""Interprocedural register analysis.

For each function F we compute
  F.ins   registers read before written (= C parameters of the lifted function), rsp excluded
  F.outs  registers its callers read after the call (= C return values), subset of OUTS
Model: a call defines OUTS (rax, rdx, xmm0, xmm1) and nothing else.  Callee-clobbered registers that the
caller does not read again are irrelevant; registers the caller keeps across a call (IPA-RA) stay in the
caller's C locals, which is exactly right.  Demand flows callers -> callees, inputs flow callees -> callers;
both only grow, so the fixpoint terminates.

Indirect calls pass the uniform register set.  To keep that from making every register a parameter of
every caller:
  * virtual calls (call [vptr+off] with vptr loaded from [obj]) read only the union of the inputs of the
    functions found at that vtable slot;
  * calls through GLEW pointer variables are typed native calls;
  * other function-pointer calls read everything ("weak" uses): they count for F.ins, which is capped by
    the ABI bound of F's demangled signature, but they do not create return demand on earlier calls,
    except for return registers produced by a call earlier in the same block (f(g()) pass-through)."""
import collections

import abi
import decode
import imports
import stack

B = decode.REGBIT
R = lambda *names: sum(1 << B[n] for n in names)
RSP = 1 << B['rsp']
OUTS = R('rax', 'rdx', 'xmm0', 'xmm1')
UNIFORM_IN = R('rdi', 'rsi', 'rdx', 'rcx', 'r8', 'r9', 'rax') | sum(1 << (16 + i) for i in range(8))
CALLEE_SAVED = R('rbx', 'rbp', 'r12', 'r13', 'r14', 'r15')
DW2REG = {3: 'rbx', 6: 'rbp', 12: 'r12', 13: 'r13', 14: 'r14', 15: 'r15'}


def mask_names(m):
    inv = {v: k for k, v in B.items()}
    return [inv[i] for i in range(32) if m >> i & 1]


def imp_use_def(name):
    regs, _ = imports.arg_regs(name)
    ret = imports.parse(name)[0]
    use = sum(1 << B[r] for r in regs)
    d = {'v': 0, 'i': R('rax'), 'I': R('rax', 'rdx'), 'f': R('xmm0'), 'd': R('xmm0')}[ret]
    return use, d


class Summary:
    __slots__ = ('ins', 'outs', 'addr_taken', 'writes', 'cap')

    def __init__(self):
        self.ins = 0
        self.outs = 0
        self.addr_taken = False
        self.writes = 0
        self.cap = None


class Analyzer:
    def __init__(self, prog, addr_taken, vslots):
        self.P = prog
        self.S = {a: Summary() for a in prog.funcs}
        self.vslots = vslots              # vtable offset -> set of functions
        self.saves = {}                   # insn addr -> 'save' | 'restore'
        self.icall = {}                   # insn addr -> ('glew', name) | ('vslot', off) | ('fptr',)
        self.heights = {}
        caps = abi.caps({a: f.name for a, f in prog.funcs.items()})
        for a, f in prog.funcs.items():
            s = self.S[a]
            s.cap = caps.get(a)
            w = 0
            for ins in f.insns:
                w |= ins.wr
            s.writes = w
            self.find_saves(f)
            self.classify_indirect(f)
        # variadic functions read al (number of vector registers) in their prologue: test al,al
        self.reads_al = {}
        for a, f in prog.funcs.items():
            ok = False
            for ins in f.insns[:24]:
                if ins.wr & R('rax') and not (ins.mn == 'test' and ins.ops[0][1] == 'rax'):
                    break
                if ins.mn in ('test', 'cmp', 'movzx') and any(o[0] == 'r' and o[1] == 'rax' and o[2] == 8 for o in ins.ops):
                    ok = True
                    break
                if ins.mn in ('call', 'ret', 'jmp'):
                    break
            self.reads_al[a] = ok
        for a in addr_taken:
            if a in self.S:
                s = self.S[a]
                s.addr_taken = True
                s.outs |= R('rax', 'rdx') | (s.writes & R('xmm0', 'xmm1'))
        self.ind_consume = {}

    # ---- callee-saved register spills recognised through the CFI rules
    def find_saves(self, f):
        cs = self.P.im.cfi_saves.get(f.start, {})
        slots = {8 + off: DW2REG[r] for r, off in cs.items() if r in DW2REG}
        if not slots:
            return
        hs = stack.heights(f)
        self.heights[f.start] = hs
        for ins in f.insns:
            st = hs.get(ins.addr)
            if st is None:
                continue
            if ins.mn == 'push' and ins.ops[0][0] == 'r' and st[0] is not None:
                if slots.get(st[0] - 8) == ins.ops[0][1]:
                    self.saves[ins.addr] = 'save'
            elif ins.mn == 'pop' and ins.ops[0][0] == 'r' and st[0] is not None:
                if slots.get(st[0]) == ins.ops[0][1]:
                    self.saves[ins.addr] = 'restore'
            elif ins.mn == 'mov' and len(ins.ops) == 2:
                d, s_ = ins.ops
                if d[0] == 'm' and s_[0] == 'r' and s_[2] == 64:
                    if slots.get(stack.slot_of(d, st)) == s_[1]:
                        self.saves[ins.addr] = 'save'
                elif d[0] == 'r' and s_[0] == 'm' and d[2] == 64:
                    if slots.get(stack.slot_of(s_, st)) == d[1]:
                        self.saves[ins.addr] = 'restore'

    # ---- indirect call / jump classification
    def classify_indirect(self, f):
        P = self.P
        for k, ins in enumerate(f.insns):
            if ins.mn not in ('call', 'jmp') or ins.ops[0][0] == 'i':
                continue
            if ins.mn == 'jmp' and f.term.get(ins.addr, ('',))[0] != 'tailind':
                continue
            o = ins.ops[0]
            if o[0] == 'm' and o[2] in ('abs', None) and o[3] is None:
                c = P.im.copy_at(o[5])
                if c and c[2].startswith('__glew'):
                    self.icall[ins.addr] = ('glew', c[2]); continue
                self.icall[ins.addr] = ('fptr',); continue
            if o[0] == 'r':
                # call reg where reg = [GLEW pointer variable], loaded possibly much earlier (callee-saved reg)
                g = self.glew_source(f, k, o[1])
                if g:
                    self.icall[ins.addr] = ('glew', g); continue
            off, vreg = None, None
            if o[0] == 'm' and o[3] is None and o[2] not in ('abs', None):
                off, vreg, j = o[5], o[2], k - 1
            elif o[0] == 'r':
                # mov R,[V+off] ; call R
                j = k - 1
                while j >= 0 and k - j < 8:
                    p = f.insns[j]
                    if p.wr & (1 << B[o[1]]):
                        if p.mn == 'mov' and p.ops[1][0] == 'm' and p.ops[1][3] is None and p.ops[1][2] not in ('abs', None):
                            off, vreg = p.ops[1][5], p.ops[1][2]
                        break
                    j -= 1
                j -= 1
            if off is not None:
                # vreg must come from a load at offset 0 of an object: mov V,[X]
                while j >= 0 and k - j < 16:
                    p = f.insns[j]
                    if p.wr & (1 << B[vreg]):
                        if p.mn == 'mov' and p.ops[1][0] == 'm' and p.ops[1][5] == 0 and p.ops[1][3] is None \
                                and p.ops[1][2] not in ('abs', None) and off in self.vslots:
                            self.icall[ins.addr] = ('vslot', off)
                        break
                    if p.addr in f.block_at and j != k - 1:
                        break
                    j -= 1
            self.icall.setdefault(ins.addr, ('fptr',))

    def glew_source(self, f, k, reg):
        """linear backward search for `mov reg, [__glewX]` with no other write to reg in between"""
        bit = 1 << B[reg]
        for j in range(k - 1, max(-1, k - 400), -1):
            p = f.insns[j]
            if p.wr & bit:
                if p.mn == 'mov' and p.ops[1][0] == 'm' and p.ops[1][2] in ('abs', None) and p.ops[1][3] is None:
                    c = self.P.im.copy_at(p.ops[1][5])
                    if c and c[2].startswith('__glew'):
                        return c[2]
                return None
            if p.mn == 'call' and reg in ('rax', 'rcx', 'rdx', 'rsi', 'rdi', 'r8', 'r9', 'r10', 'r11'):
                return None
        return None

    def may_write(self):
        """OUTS registers each function can change: its own writes, its direct callees' outputs (fixpoint),
        everything for indirect calls and imports returning values"""
        W = {}
        for a, f in self.P.funcs.items():
            w = self.S[a].writes & OUTS
            for ins in f.insns:
                if ins.mn == 'call' and ins.ops[0][0] != 'i':
                    w |= OUTS
                elif ins.mn == 'call' and ins.ops[0][1] not in self.S:
                    name = self.P.import_at(ins.ops[0][1])
                    if name:
                        w |= imp_use_def(name)[1]
            W[a] = w
        changed = True
        while changed:
            changed = False
            for a, f in self.P.funcs.items():
                w = W[a]
                for ca, kind, tg in f.callsites:
                    if kind == 'dir':
                        w |= self.S[tg].outs & W[tg]
                for b in f.blocks:
                    if b.term[0] in ('tail', 'jcctail'):
                        w |= W[b.term[1]]
                    elif b.term[0] in ('tailind', 'tailimp', 'jcctailimp'):
                        w |= OUTS
                if w != W[a]:
                    W[a] = w
                    changed = True
        return W

    def slot_ins(self, off):
        m = 0
        for g in self.vslots[off]:
            m |= self.S[g].ins
        return m & UNIFORM_IN

    def passthrough_strong(self, f, k):
        """float result of an earlier call in the same block, not redefined since: f(g()) passes it in xmm0
        without any instruction (integer results need an explicit mov into rdi.., which is a strong use)"""
        m = 0
        live = R('xmm0')
        j = k - 1
        while j >= 0 and live:
            p = f.insns[j]
            if p.mn == 'call':
                m |= live
                break
            live &= ~p.wr
            if p.addr in f.block_at:
                break
            j -= 1
        return m

    # per-instruction (use, def); weak=True includes uniform-call weak uses
    def use_def(self, f, k, weak):
        ins = f.insns[k]
        mn = ins.mn
        t = f.term.get(ins.addr)
        s = self.S[f.start]
        sv = self.saves.get(ins.addr)
        if sv == 'save':
            return 0, 0
        if sv == 'restore':
            return 0, ins.wr & ~RSP
        if mn == 'call' or (t and t[0] == 'tailind'):
            o = ins.ops[0]
            if mn == 'call' and o[0] == 'i':
                tg = o[1]
                if tg in self.S:
                    # phase 2: the call only defines what the callee can change; other registers stay live
                    # across it (GCC's IPA-RA keeps values in caller-saved registers around such calls)
                    w = self.wmask[tg] if getattr(self, 'wmask', None) is not None else OUTS
                    return self.S[tg].ins, w
                name = self.P.import_at(tg)
                if name:
                    u, d = imp_use_def(name)
                    return u, OUTS
                return 0, OUTS
            opregs = ins.rd & ~RSP & ~(UNIFORM_IN if o[0] == 'r' and False else 0)
            ic = self.icall.get(ins.addr, ('fptr',))
            if ic[0] == 'glew':
                u, d = imp_use_def(ic[1])
                use = u | opregs
            elif ic[0] == 'vslot':
                use = self.slot_ins(ic[1]) | opregs
            else:
                use = (UNIFORM_IN if weak else self.passthrough_strong(f, k)) | opregs
            if mn == 'call':
                return use, OUTS
            return use | (s.outs & ~OUTS), 0
        if t:
            kd = t[0]
            if kd == 'ret':
                return s.outs, 0
            if kd in ('tail', 'jcctail'):
                return self.S[t[1]].ins, 0      # the callee returns (at least) everything F has to return
            if kd in ('tailimp', 'jcctailimp'):
                u, d = imp_use_def(t[1])
                return u | (s.outs & ~d), 0
            if kd == 'noreturn':
                u, d = imp_use_def(t[1])
                return u, 0
        return ins.rd & ~RSP, ins.wr & ~RSP

    def block_ud(self, f, weak):
        ud = {}
        for b in f.blocks:
            use = dfn = 0
            for k in range(b.hi - 1, b.lo - 1, -1):
                u, d = self.use_def(f, k, weak)
                use = (use & ~d) | u
                dfn |= d
            ud[b.start] = (use, dfn)
        return ud

    def liveness(self, f, weak):
        ud = self.block_ud(f, weak)
        live_in = {b.start: 0 for b in f.blocks}
        changed = True
        order = list(reversed(f.blocks))
        while changed:
            changed = False
            for b in order:
                out = 0
                for sa in b.succs:
                    out |= live_in.get(sa, 0)
                for sa in b.eh_succs:
                    out |= live_in.get(sa, 0)
                use, dfn = ud[b.start]
                li = use | (out & ~dfn)
                if li != live_in[b.start]:
                    live_in[b.start] = li
                    changed = True
        return live_in

    def call_demands(self, f, live_in):
        res = []
        for b in f.blocks:
            live = 0
            for sa in b.succs + b.eh_succs:
                live |= live_in.get(sa, 0)
            for k in range(b.hi - 1, b.lo - 1, -1):
                ins = f.insns[k]
                if ins.mn == 'call':
                    res.append((ins, live & OUTS))
                u, d = self.use_def(f, k, False)
                live = (live & ~d) | u
        return res

    def run(self, max_iter=60):
        funcs = list(self.P.funcs.values())
        dirty = set(self.P.funcs)
        callers = collections.defaultdict(set)
        for f in funcs:
            for a, kind, tg in f.callsites:
                if kind == 'dir':
                    callers[tg].add(f.start)
            for b in f.blocks:
                if b.term[0] in ('tail', 'jcctail'):
                    callers[b.term[1]].add(f.start)
        slot_users = collections.defaultdict(set)
        for a, ic in self.icall.items():
            if ic[0] == 'vslot':
                pass
        fn_of_site = {}
        for f in funcs:
            for ins in f.insns:
                ic = self.icall.get(ins.addr)
                if ic and ic[0] == 'vslot':
                    slot_users[ic[1]].add(f.start)
        slot_of_fn = collections.defaultdict(set)
        for off, fs in self.vslots.items():
            for g in fs:
                slot_of_fn[g].add(off)
        for it in range(max_iter):
            changed = 0
            todo = [f for f in funcs if f.start in dirty]
            dirty = set()
            for f in todo:
                s = self.S[f.start]
                li_strong = self.liveness(f, False)
                li_weak = self.liveness(f, True)
                # only SysV argument registers can carry a value into a function; anything else live at
                # entry is a callee-saved spill we did not recognise or a maybe-uninitialized read
                ins = (li_strong[f.start] | li_weak[f.start]) & UNIFORM_IN
                if s.cap is not None:
                    ins &= s.cap | R('rax')
                if not self.reads_al[f.start]:
                    ins &= ~R('rax')        # al only carries the vector-register count of a variadic call
                if ins | s.ins != s.ins:
                    s.ins |= ins
                    changed += 1
                    dirty |= callers[f.start]
                    for off in slot_of_fn.get(f.start, ()):
                        dirty |= slot_users[off]
                for ins_, dem in self.call_demands(f, li_strong):
                    o = ins_.ops[0]
                    if o[0] == 'i' and o[1] in self.S:
                        g = self.S[o[1]]
                        if getattr(self, 'wmask', None) is not None:
                            dem &= self.wmask[o[1]]
                        if dem | g.outs != g.outs:
                            g.outs |= dem
                            changed += 1
                            dirty.add(o[1])
                    elif o[0] != 'i':
                        self.ind_consume[ins_.addr] = dem
                for b in f.blocks:
                    t = b.term
                    if t[0] in ('tail', 'jcctail'):
                        g = self.S[t[1]]
                        want = s.outs if getattr(self, 'wmask', None) is None else s.outs & self.wmask[t[1]]
                        if want | g.outs != g.outs:
                            g.outs |= want
                            changed += 1
                            dirty.add(t[1])
            print(f'  analysis iteration {it}: {len(todo)} functions, {changed} changes', flush=True)
            if not dirty:
                if getattr(self, 'wmask', None) is not None:
                    break
                # phase 2: a function only returns registers it can change (directly or through its calls);
                # a caller's local keeps every other register across the call anyway
                self.wmask = self.may_write()
                for a, s_ in self.S.items():
                    s_.ins = 0
                    s_.outs &= self.wmask[a]
                dirty = set(self.P.funcs)
                print('  phase 2: outputs limited to registers the callee can change', flush=True)
