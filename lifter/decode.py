"""Capstone -> compact instruction objects.

Operands:  ('r', reg, bits, hi8)   reg = canonical 64-bit name ('rax'..'r15') or 'xmmN'
           ('i', value, bits)      value already sign-extended to python int
           ('m', seg, base, index, scale, disp, bits)   base/index canonical names or None, 'rip' resolved
"""
import capstone
from capstone import x86 as X

GPR64 = ['rax', 'rcx', 'rdx', 'rbx', 'rsp', 'rbp', 'rsi', 'rdi'] + [f'r{i}' for i in range(8, 16)]

_REG = {}


def _build_regmap(md):
    for r in range(1, X.X86_REG_ENDING):
        n = md.reg_name(r)
        if n is None:
            continue
        _REG[r] = _canon(n)


def _canon(n):
    legacy = {'a': 'rax', 'b': 'rbx', 'c': 'rcx', 'd': 'rdx'}
    if n.startswith('xmm'):
        return (n, 128, False)
    if n in GPR64:
        return (n, 64, False)
    if len(n) == 3 and n[0] == 'e' and n[1:] in ('ax', 'bx', 'cx', 'dx', 'si', 'di', 'bp', 'sp'):
        return ('r' + n[1:], 32, False)
    if n in ('ax', 'bx', 'cx', 'dx', 'si', 'di', 'bp', 'sp'):
        return ('r' + n, 16, False)
    if n in ('al', 'bl', 'cl', 'dl'):
        return (legacy[n[0]], 8, False)
    if n in ('ah', 'bh', 'ch', 'dh'):
        return (legacy[n[0]], 8, True)
    if n in ('sil', 'dil', 'bpl', 'spl'):
        return ('r' + n[:2], 8, False)
    if n.startswith('r') and n[1:].rstrip('dwb').isdigit():
        num = n[1:].rstrip('dwb')
        suf = n[1 + len(num):]
        return ('r' + num, {'': 64, 'd': 32, 'w': 16, 'b': 8}[suf], False)
    return (n, 0, False)    # rip, fs, segment regs, ...


REGBIT = {r: i for i, r in enumerate(GPR64)}
REGBIT.update({f'xmm{i}': 16 + i for i in range(16)})
XMM_ALL = 0xffff << 16
RSP_BIT = 1 << 4
ZERO_IDIOM = {'xor', 'sub', 'pxor', 'xorps', 'xorpd', 'pcmpeqd', 'pcmpeqb', 'pcmpeqw', 'psubd', 'psubq'}


class Insn:
    __slots__ = ('addr', 'size', 'mn', 'ops', 'prefix', 'text', 'nxt', 'rd', 'wr')

    def __init__(self, addr, size, mn, ops, prefix, text, rd, wr):
        self.addr, self.size, self.mn, self.ops, self.prefix, self.text = addr, size, mn, ops, prefix, text
        self.nxt = addr + size
        self.rd, self.wr = rd, wr     # register bitmasks (GPR bits 0-15, xmm bits 16-31)

    def __repr__(self):
        return f'{self.addr:x}: {self.text}'


class Decoder:
    def __init__(self):
        md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
        md.detail = True
        self.md = md
        if not _REG:
            _build_regmap(md)

    def decode(self, code, addr):
        out = []
        for i in self.md.disasm(code, addr):
            ops = []
            for o in i.operands:
                bits = o.size * 8
                if o.type == X.X86_OP_REG:
                    r, b, hi = _REG[o.reg]
                    ops.append(('r', r, b, hi))
                elif o.type == X.X86_OP_IMM:
                    v = o.imm
                    ops.append(('i', v, bits))
                elif o.type == X.X86_OP_MEM:
                    m = o.mem
                    seg = i.reg_name(m.segment) if m.segment else None
                    base = _REG[m.base][0] if m.base else None
                    index = _REG[m.index][0] if m.index else None
                    disp = m.disp
                    if base == 'rip':
                        disp = i.address + i.size + disp
                        base = 'abs'
                    ops.append(('m', seg, base, index, m.scale, disp, bits))
                else:
                    raise ValueError(f'operand type {o.type} at {i.address:x}')
            pfx = [p for p in i.prefix if p]
            r, w = i.regs_access()
            rd = wr = 0
            for x in r:
                b = REGBIT.get(_REG[x][0])
                if b is not None:
                    rd |= 1 << b
            for x in w:
                c = _REG[x]
                b = REGBIT.get(c[0])
                if b is not None:
                    wr |= 1 << b        # 8/16-bit writes merge, but the old upper bits are not treated as a use
            if len(ops) == 2 and ops[0][0] == 'r' and ops[0] == ops[1] and i.mnemonic in ZERO_IDIOM:
                rd &= ~(1 << REGBIT[ops[0][1]])
            out.append(Insn(i.address, i.size, i.mnemonic, tuple(ops), tuple(pfx), f'{i.mnemonic} {i.op_str}', rd, wr))
        return out
