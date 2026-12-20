"""Stack slot promotion: guest stack bytes whose address never escapes the function become a C local
array (fr_), so GCC's SRA keeps spill slots in host registers.

A byte at entry-relative offset k (< 0) of function F is promotable when
  * the stack height is known at every instruction of F,
  * no instruction takes the address of the frame at or below k (lea r,[rsp+x] / mov r,rsp / rbp copies of
    a frame pointer); such an object may extend upwards, so everything at and above it stays in memory,
  * k is not in the outgoing-argument area of a call ([rsp_call, rsp_call + 64)) nor touched by push/pop,
  * every memory access overlapping k lies completely in promotable bytes (accesses are all-or-nothing).
Incoming arguments and the return address (k >= 0) always stay in guest memory."""
import stack

OUTGOING = 64


_argbytes = {}


def stack_arg_bytes(P, g):
    """bytes of incoming stack arguments function g reads (above its return address); 64 if unknown"""
    if g in _argbytes:
        return _argbytes[g]
    _argbytes[g] = OUTGOING                 # recursion guard
    f = P.funcs[g]
    hs = stack.heights(f)
    n = 0
    for ins in f.insns:
        st = hs.get(ins.addr)
        if st is None:
            continue
        for o in ins.ops:
            if o[0] == 'm' and o[2] in ('rsp', 'rbp') and o[1] is None:
                if o[2] == 'rbp' and st[1] is None:
                    continue
                off = stack.slot_of(('m', None, o[2], None, 1, o[5], o[6]), st)
                if off is None:
                    if o[2] == 'rsp':
                        _argbytes[g] = OUTGOING
                        return OUTGOING
                    continue
                if off >= 8:
                    if ins.mn == 'lea' or o[3] is not None:
                        _argbytes[g] = OUTGOING
                        return OUTGOING
                    n = max(n, off + max((o[6] or 64) // 8, 1) - 8)
    _argbytes[g] = min(n, OUTGOING) if n <= OUTGOING else n
    return _argbytes[g]


def callee_args(P, f, ins):
    """stack argument bytes read by the target of call/tail-jump ins"""
    import imports
    t = f.term.get(ins.addr, ('',))
    o = ins.ops[0] if ins.ops else None
    if ins.mn == 'call' and o and o[0] == 'i':
        if o[1] in P.funcs:
            return stack_arg_bytes(P, o[1])
        name = P.import_at(o[1])
        if name and name in imports.SPEC:
            ret, args, var = imports.parse(name)
            if var:
                return OUTGOING
            return 8 * max(0, args.count('i') - 6)
        return 0
    if t[0] in ('tail', 'jcctail'):
        return stack_arg_bytes(P, t[1])
    return OUTGOING


def analyse(f, P=None):
    hs = stack.heights(f)
    insns = f.insns
    insns = [ins for ins in insns if ins.addr in hs]          # reachable code only
    if any(hs[ins.addr][0] is None for ins in insns):
        return None
    lowest = min(h for h, bp in hs.values())
    if lowest >= 0:
        return None
    lo = lowest - 128                      # red zone of leaf code below the lowest rsp
    blocked = set()                        # offsets (bytes) that must stay in guest memory
    escape_top = None                      # lowest escaped offset: everything >= it stays in memory

    def escape(off):
        nonlocal escape_top
        if off is None:
            return False
        escape_top = off if escape_top is None else min(escape_top, off)
        return True

    accesses = []                          # (insn addr, op index, off, size)
    for ins in insns:
        h, bp = hs[ins.addr]
        mn = ins.mn
        if mn in ('push', 'pop'):
            o = h - 8 if mn == 'push' else h
            blocked.update(range(o, o + 8))
        if mn == 'call' or f.term.get(ins.addr, ('',))[0] in ('tail', 'jcctail', 'tailind', 'tailimp', 'jcctailimp'):
            n = callee_args(P, f, ins) if P is not None else OUTGOING
            at = h if mn == 'call' else h + 8
            blocked.update(range(at, at + n))
        for i, o in enumerate(ins.ops):
            if o[0] == 'r' and o[1] in ('rsp', 'rbp'):
                is_frame = o[1] == 'rsp' or bp is not None
                if not is_frame:
                    continue
                reading = (i > 0) or mn in ('push', 'cmp', 'test', 'xchg')
                if mn in ('push', 'pop', 'leave', 'ret', 'call'):
                    continue
                if i == 0 and mn in ('sub', 'add', 'and') and o[1] == 'rsp':
                    if mn == 'and':
                        return None          # dynamic realignment
                    continue
                if mn == 'mov' and i == 1 and ins.ops[0][0] == 'r' and ins.ops[0][1] == 'rbp' and o[1] == 'rsp':
                    continue                 # frame pointer setup
                if mn == 'mov' and i == 1 and ins.ops[0][0] == 'r' and ins.ops[0][1] == 'rsp' and o[1] == 'rbp':
                    continue                 # frame pointer teardown
                if reading:
                    if not escape(h if o[1] == 'rsp' else bp):
                        return None
            elif o[0] == 'm' and o[2] in ('rsp', 'rbp') and o[1] is None:
                if o[2] == 'rbp' and bp is None:
                    continue
                if o[3] is not None:         # indexed access into the frame: an array, keep in memory
                    off = stack.slot_of(('m', None, o[2], None, 1, o[5], o[6]), (h, bp))
                    if not escape(off):
                        return None
                    continue
                off = stack.slot_of(o, (h, bp))
                if mn == 'lea':
                    if not escape(off):
                        return None
                    continue
                size = (o[6] or 0) // 8
                if size == 0:
                    continue
                accesses.append((ins.addr, i, off, size))
    top = 0 if escape_top is None else min(0, escape_top)
    ok = set(range(lo, top)) - blocked
    # the stack-protector canary slot sits above every frame object: only a buffer overflow could reach it,
    # so it is promoted even above escaped objects and the check folds away (store const, reload, compare)
    canary_reg = {}
    for ins in insns:
        h, bp = hs[ins.addr]
        if ins.mn == 'mov' and len(ins.ops) == 2:
            d, s_ = ins.ops
            if d[0] == 'r' and s_[0] == 'm' and s_[1] == 'fs' and s_[5] == 0x28 and s_[2] is None:
                canary_reg[d[1]] = ins.addr
                continue
            if d[0] == 'm' and s_[0] == 'r' and s_[1] in canary_reg and d[2] in ('rsp', 'rbp') and d[3] is None and d[6] == 64:
                off = stack.slot_of(d, (h, bp))
                if off is not None and off < 0 and not any(b in blocked for b in range(off, off + 8)):
                    ok.update(range(off, off + 8))
        for r in list(canary_reg):
            if ins.wr & (1 << __import__('decode').REGBIT[r]) and not (ins.mn == 'mov' and ins.ops[1][0] == 'm' and ins.ops[1][1] == 'fs'):
                del canary_reg[r]
    changed = True
    while changed:
        changed = False
        for a, i, off, size in accesses:
            r = range(off, off + size)
            inside = [b in ok for b in r]
            if any(inside) and not all(inside):
                ok.difference_update(r)
                changed = True
    prom = {}
    for a, i, off, size in accesses:
        if off in ok:
            prom[(a, i)] = off
    if not prom:
        return None
    base = min(prom.values())
    size = max(off + s for a, i, off, s in accesses if (a, i) in prom) - base
    return {'promoted': prom, 'base': base, 'size': (size + 15) & ~15}
