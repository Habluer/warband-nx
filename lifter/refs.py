"""Address-taken functions: every function start that appears as a pointer in initialized data
(vtables, function tables, .init_array, GOT) or as an immediate / rip-relative lea in code."""
import struct


def data_func_pointers(P):
    im = P.im
    found = {}
    for name in ('.rodata', '.init_array', '.fini_array', '.data.rel.ro', '.got', '.data'):
        va, sz, off, typ, _ = im.sections[name]
        raw = im.raw[off:off + sz]
        for i in range(0, sz - 7, 8):
            v = struct.unpack_from('<Q', raw, i)[0]
            if v in P.funcs:
                found.setdefault(v, []).append(va + i)
    return found


def code_func_refs(P):
    found = {}
    for f in P.funcs.values():
        for ins in f.insns:
            if ins.mn in ('call', 'jmp') or ins.mn.startswith('j'):
                continue
            for o in ins.ops:
                v = o[1] if o[0] == 'i' else (o[5] if o[0] == 'm' and o[2] == 'abs' and ins.mn == 'lea' else None)
                if v is not None and v in P.funcs:
                    found.setdefault(v, []).append(ins.addr)
    return found


def vtable_slots(P):
    """vtable byte offset (relative to the address point) -> set of functions found at that slot"""
    import collections
    im = P.im
    slot = collections.defaultdict(set)
    for a, n in im.syms.items():
        if not n.startswith('_ZTV'):
            continue
        sz = im.sym_size.get(a, 0)
        w = [im.u64(a + 8 * i) for i in range(sz // 8)]
        if len(w) < 3:
            continue
        ti = w[1]
        base = a + 16
        for i in range(2, len(w)):
            # secondary vtable: (offset_to_top, typeinfo) pair
            if i + 1 < len(w) and w[i + 1] == ti and w[i] is not None and (w[i] >> 63 or w[i] == 0):
                base = a + 8 * (i + 2)
                continue
            if w[i] in P.funcs:
                slot[a + 8 * i - base].add(w[i])
    return dict(slot)
