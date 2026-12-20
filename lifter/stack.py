"""Stack height analysis: rsp offset relative to the function entry (entry rsp = 0, return address at 0)
at every instruction, when it is statically known.  Also tracks rbp when it is a frame pointer copy.

Uses: CFI save/restore detection (callee-saved registers stored by mov), and later stack slot promotion."""

UNKNOWN = None


def heights(f):
    """returns dict insn addr -> (rsp_height, rbp_height or None) BEFORE the insn executes"""
    insns = f.insns
    state_in = {f.start: (0, None)}
    out = {}
    work = [f.start]
    seen = set()
    while work:
        a = work.pop()
        b = f.block_at[a]
        st = state_in[a]
        for k in range(b.lo, b.hi):
            ins = insns[k]
            out[ins.addr] = st
            st = step(ins, st)
        for s in b.succs + b.eh_succs:
            if s not in f.block_at:
                continue
            nst = st
            if s not in state_in:
                state_in[s] = nst
                work.append(s)
            elif state_in[s] != nst:
                old = state_in[s]
                merged = (old[0] if old[0] == nst[0] else UNKNOWN, old[1] if old[1] == nst[1] else UNKNOWN)
                if merged != old:
                    state_in[s] = merged
                    work.append(s)
    return out


def step(ins, st):
    h, bp = st
    mn = ins.mn
    ops = ins.ops
    if h is None and mn not in ('mov', 'lea', 'leave'):
        return (None, bp)
    if mn == 'push':
        return (h - 8, bp)
    if mn == 'pop':
        if ops[0][0] == 'r' and ops[0][1] == 'rbp':
            return (h + 8, None)
        return (h + 8, bp)
    if mn in ('call',):
        return st
    if mn in ('sub', 'add') and ops[0][0] == 'r' and ops[0][1] == 'rsp':
        if ops[1][0] == 'i':
            d = ops[1][1]
            return (h - d if mn == 'sub' else h + d, bp)
        return (None, bp)
    if mn == 'leave':
        if bp is None:
            return (None, None)
        return (bp + 8, None)
    if mn == 'mov' and ops[0][0] == 'r':
        if ops[0][1] == 'rbp':
            if ops[1][0] == 'r' and ops[1][1] == 'rsp' and ops[1][2] == 64:
                return (h, h)
            return (h, None)
        if ops[0][1] == 'rsp':
            if ops[1][0] == 'r' and ops[1][1] == 'rbp' and bp is not None:
                return (bp, bp)
            return (None, bp)
    if mn == 'lea' and ops[0][0] == 'r':
        m = ops[1]
        if ops[0][1] == 'rsp':
            if m[2] == 'rbp' and m[3] is None and bp is not None:
                return (bp + m[5], bp)
            if m[2] == 'rsp' and m[3] is None and h is not None:
                return (h + m[5], bp)
            return (None, bp)
        if ops[0][1] == 'rbp':
            if m[2] == 'rsp' and m[3] is None and h is not None:
                return (h, h + m[5])
            return (h, None)
    if ins.wr & (1 << 5):        # rbp clobbered otherwise
        bp = None
    if ins.wr & (1 << 4) and mn not in ('ret', 'repz ret'):
        return (None, bp)
    return (h, bp)


def slot_of(op, st):
    """entry-relative stack offset addressed by memory operand op, or None"""
    if op[0] != 'm' or op[3] is not None or op[1]:
        return None
    h, bp = st
    if op[2] == 'rsp' and h is not None:
        return h + op[5]
    if op[2] == 'rbp' and bp is not None:
        return bp + op[5]
    return None
