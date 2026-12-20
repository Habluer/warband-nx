#!/usr/bin/env python3
# Prototype static lifter: x86-64 (objdump -M intel listing) -> portable C using lift_rt.h.
# usage: lift.py out.c func1.intel [func2.intel ...]   (first line of each listing = function entry)
# Registers are C locals, flags are lazy (kind + operands), SSE regs are GCC vectors,
# memory goes through LDxx/STxx (identity on x86, page table on Switch).
import re, sys

GPR = ['rax', 'rbx', 'rcx', 'rdx', 'rsi', 'rdi', 'rbp', 'rsp'] + [f'r{i}' for i in range(8, 16)]
REG = {}
for r in GPR:
    REG[r] = (r, 64)
for b, e, w, l in [('rax', 'eax', 'ax', 'al'), ('rbx', 'ebx', 'bx', 'bl'), ('rcx', 'ecx', 'cx', 'cl'), ('rdx', 'edx', 'dx', 'dl'),
                   ('rsi', 'esi', 'si', 'sil'), ('rdi', 'edi', 'di', 'dil'), ('rbp', 'ebp', 'bp', 'bpl'), ('rsp', 'esp', 'sp', 'spl')]:
    REG[e] = (b, 32); REG[w] = (b, 16); REG[l] = (b, 8)
for i in range(8, 16):
    REG[f'r{i}d'] = (f'r{i}', 32); REG[f'r{i}w'] = (f'r{i}', 16); REG[f'r{i}b'] = (f'r{i}', 8)
SIZE = {'BYTE': 8, 'WORD': 16, 'DWORD': 32, 'QWORD': 64, 'XMMWORD': 128}
UT = {8: 'uint8_t', 16: 'uint16_t', 32: 'uint32_t', 64: 'uint64_t'}
ST = {8: 'int8_t', 16: 'int16_t', 32: 'int32_t', 64: 'int64_t'}
CANARY = '0x5eedc0de5eedc0deull'

class Unsupported(Exception):
    pass

def parse_listing(path):
    out = []
    for line in open(path):
        m = re.match(r'\s*([0-9a-f]+):\t(\S+)\s*(.*)$', line.rstrip('\n'))
        if not m:
            continue
        addr, mn, rest = int(m.group(1), 16), m.group(2), m.group(3)
        comment = None
        if '#' in rest:
            rest, comment = rest.split('#', 1)
        if mn in ('cs', 'ds', 'data16'):          # prefix printed as a separate word
            parts = rest.split(None, 1)
            mn, rest = parts[0], parts[1] if len(parts) > 1 else ''
        ops = split_ops(rest.strip())
        out.append((addr, mn, ops, comment.strip() if comment else None))
    return out

def split_ops(s):
    if not s:
        return []
    ops, depth, cur = [], 0, ''
    for ch in s:
        if ch == '[': depth += 1
        if ch == ']': depth -= 1
        if ch == ',' and depth == 0:
            ops.append(cur.strip()); cur = ''
        else:
            cur += ch
    ops.append(cur.strip())
    return ops

def imm(s):
    v = int(s, 16) if s.startswith('0x') or s.startswith('-0x') else int(s)
    return v

class Fn:
    def __init__(self, name, insns, known_funcs):
        self.name, self.insns, self.known = name, insns, known_funcs
        self.static_disps = set()
        self.lo = insns[0][0]
        self.hi = insns[-1][0] + 16
        self.addrs = {i[0] for i in insns}
        self.next_addr = {insns[i][0]: (insns[i + 1][0] if i + 1 < len(insns) else None) for i in range(len(insns))}

    # ---- operands ----
    def is_xmm(self, o): return re.fullmatch(r'xmm\d+', o) is not None
    def is_reg(self, o): return o in REG
    def is_mem(self, o): return '[' in o or o.startswith('fs:') or 'PTR fs:' in o
    def is_imm(self, o): return re.fullmatch(r'-?(0x[0-9a-f]+|\d+)', o) is not None

    def mem(self, o, addr, comment):
        size = None
        m = re.match(r'(BYTE|WORD|DWORD|QWORD|XMMWORD) PTR (.*)', o)
        if m:
            size, o = SIZE[m.group(1)], m.group(2)
        if o.startswith('fs:'):
            if imm(o[3:]) != 0x28: raise Unsupported('fs access ' + o)
            return size, 'FS28'
        inner = re.fullmatch(r'\[(.*)\]', o).group(1)
        if inner.startswith('rip'):
            tgt = int(comment.split()[0], 16)
            return size, f'LIFT_STATIC(0x{tgt:x}ull)'
        terms, disp = [], 0
        for sign, t in re.findall(r'([+-]?)([^+-]+)', inner):
            if '*' in t:
                r, sc = t.split('*')
                terms.append(f'{self.rd(r)}*{sc}ull' if r in REG else f'{imm(r)}*{sc}')
            elif t in REG:
                terms.append(self.rd(t))
            else:
                v = imm(t); disp += -v if sign == '-' else v
        if 0x400000 <= disp < 0x4900000:          # non-PIE absolute address of static data (table/global)
            terms.append(f'LIFT_STATIC(0x{disp:x}ull)')
            self.static_disps.add(disp)
        elif disp:
            terms.append(f'(uint64_t){disp}ll')
        return size, '(uint64_t)(' + ' + '.join(terms or ['0']) + ')'

    def rd(self, r):
        base, bits = REG[r]
        return base if bits == 64 else f'(uint64_t)({UT[bits]}){base}'

    def wr(self, r, val):
        base, bits = REG[r]
        if bits == 64: return f'{base} = {val};'
        if bits == 32: return f'{base} = (uint64_t)(uint32_t)({val});'
        m = (1 << bits) - 1
        return f'{base} = ({base} & ~0x{m:x}ull) | (({val}) & 0x{m:x}ull);'

    def bits_of(self, o, addr, comment, default=None):
        if self.is_reg(o): return REG[o][1]
        if self.is_mem(o):
            s, _ = self.mem(o, addr, comment); return s or default
        return default

    def val(self, o, addr, comment, bits):
        """read operand as uint64 expression truncated to bits"""
        if self.is_reg(o): return self.rd(o)
        if self.is_imm(o):
            v = imm(o) & ((1 << bits) - 1) if bits < 64 else imm(o) & ((1 << 64) - 1)
            return f'0x{v:x}ull'
        s, a = self.mem(o, addr, comment)
        if a == 'FS28': return CANARY
        return f'(uint64_t)LD{s or bits}({a})'

    def store(self, o, addr, comment, bits, v):
        if self.is_reg(o): return self.wr(o, v)
        s, a = self.mem(o, addr, comment)
        return f'ST{s or bits}({a}, ({UT[s or bits]})({v}));'

    def xval(self, o, addr, comment):
        """xmm source as v4u"""
        if self.is_xmm(o): return o
        s, a = self.mem(o, addr, comment)
        return f'LD128({a})'

    def fval(self, o, addr, comment):
        """scalar float source"""
        if self.is_xmm(o): return f'SS0({o})'
        s, a = self.mem(o, addr, comment)
        return f'U2F(LD32({a}))'

    def target(self, ops, comment):
        return int(ops[0].split()[0], 16)

    # ---- instructions ----
    def emit(self, ins):
        addr, mn, ops, cm = ins
        A = lambda o: o
        if mn in ('nop', 'nopw', 'nopl', 'xchg') and (mn != 'xchg' or ops[0] == ops[1]):
            return []
        if mn == 'mov' or mn == 'movabs':
            d, s = ops
            bits = self.bits_of(d, addr, cm) or self.bits_of(s, addr, cm)
            v = self.val(s, addr, cm, bits)
            if self.is_imm(s) and bits == 64:   # imm32 sign-extended to 64
                iv = imm(s)
                v = f'0x{iv & (2**64 - 1):x}ull' if mn == 'movabs' or iv >= 0 else f'(uint64_t){iv}ll'
            return [self.store(d, addr, cm, bits, v)]
        if mn == 'movsxd':
            d, s = ops
            return [self.wr(d, f'(uint64_t)(int64_t)(int32_t){self.val(s, addr, cm, 32)}')]
        if mn == 'movzx':
            d, s = ops
            sb = self.bits_of(s, addr, cm)
            return [self.wr(d, f'(uint64_t)({UT[sb]}){self.val(s, addr, cm, sb)}')]
        if mn == 'cdqe':
            return ['rax = (uint64_t)(int64_t)(int32_t)rax;']
        if mn == 'lea':
            d, s = ops
            _, a = self.mem(s, addr, cm)
            return [self.wr(d, a)]
        if mn in ('add', 'sub', 'cmp', 'and', 'or', 'xor', 'test'):
            d, s = ops
            bits = self.bits_of(d, addr, cm) or self.bits_of(s, addr, cm)
            if self.is_imm(s):
                iv = imm(s)
                vs = f'(uint64_t){iv}ll' if iv < 0 else f'0x{iv & ((1 << bits) - 1) if bits < 64 else iv:x}ull'
            else:
                vs = self.val(s, addr, cm, bits)
            vd = self.val(d, addr, cm, bits)
            m = f'0x{(1 << bits) - 1:x}ull' if bits < 64 else '~0ull'
            kind = {'add': 'ADD', 'sub': 'SUB', 'cmp': 'SUB', 'and': 'LOG', 'or': 'LOG', 'xor': 'LOG', 'test': 'LOG'}[mn]
            op = {'add': '+', 'sub': '-', 'cmp': '-', 'and': '&', 'or': '|', 'xor': '^', 'test': '&'}[mn]
            if bits == 8 and kind == 'SUB': k = 'K_SUB8'
            elif bits == 8 and kind == 'LOG': k = 'K_LOG8'
            elif bits in (32, 64): k = f'K_{kind}{bits}'
            else: raise Unsupported(f'{mn} {bits}-bit at {addr:x}')
            lines = [f'{{ uint64_t a_ = ({vd}) & {m}, b_ = ({vs}) & {m}, r_ = (a_ {op} b_) & {m};',
                     f'  fl = (flags_t){{ {k}, a_, b_, r_ }};']
            if mn not in ('cmp', 'test'):
                lines.append('  ' + self.store(d, addr, cm, bits, 'r_'))
            lines.append('}')
            return lines
        if mn in ('shl', 'shr', 'sar'):
            d = ops[0]
            bits = self.bits_of(d, addr, cm)
            cnt = imm(ops[1]) if len(ops) > 1 and self.is_imm(ops[1]) else (1 if len(ops) == 1 else None)
            mask = 63 if bits == 64 else 31
            c = str(cnt & mask) if cnt is not None else f'({self.rd("cl")} & {mask})'
            vd = self.val(d, addr, cm, bits)
            m = f'0x{(1 << bits) - 1:x}ull' if bits < 64 else '~0ull'
            if mn == 'shl': expr = f'(a_ << c_) & {m}'
            elif mn == 'shr': expr = f'(a_ >> c_)'
            else: expr = f'(uint64_t)(({ST[bits]})a_ >> c_) & {m}'
            k = f'K_{mn.upper()}{bits}'
            return [f'{{ uint64_t a_ = ({vd}) & {m}, c_ = {c}; if (c_) {{ uint64_t r_ = {expr};',
                    f'  fl = (flags_t){{ {k}, a_, c_, r_ }}; {self.store(d, addr, cm, bits, "r_")} }} }}']
        if mn == 'push':
            return [f'rsp -= 8; ST64(rsp, {self.val(ops[0], addr, cm, 64)});']
        if mn == 'pop':
            return [self.wr(ops[0], 'LD64(rsp)'), 'rsp += 8;']
        if mn == 'setne':
            return [self.store(ops[0], addr, cm, 8, '!F_ZF(fl)')]
        if mn == 'jmp':
            t = self.target(ops, cm)
            if t in self.addrs: return [f'goto L_{t:x};']
            raise Unsupported(f'jmp out of function {t:x}')
        cond = {'je': 'F_ZF(fl)', 'jne': '!F_ZF(fl)', 'js': 'F_SF(fl)', 'jns': '!F_SF(fl)',
                'jg': '(!F_ZF(fl) && F_SF(fl) == F_OF(fl))', 'jge': '(F_SF(fl) == F_OF(fl))',
                'jl': '(F_SF(fl) != F_OF(fl))', 'jle': '(F_ZF(fl) || F_SF(fl) != F_OF(fl))',
                'ja': '(!F_CF(fl) && !F_ZF(fl))', 'jae': '!F_CF(fl)', 'jb': 'F_CF(fl)', 'jbe': '(F_CF(fl) || F_ZF(fl))',
                'jp': 'F_PF(fl)', 'jnp': '!F_PF(fl)'}
        if mn in cond:
            t = self.target(ops, cm)
            if t not in self.addrs: raise Unsupported(f'{mn} out of function {t:x}')
            return [f'if ({cond[mn]}) goto L_{t:x};']
        if mn == 'call':
            t = self.target(ops, cm)
            name = ops[0]
            if 'sqrtf@plt' in name:
                return ['xmm0 = SS_SET0(xmm0, sqrtf(SS0(xmm0)));']
            if '__stack_chk_fail' in name:
                return ['lift_abort("stack_chk_fail");']
            if t in self.known:
                ret = self.next_addr[addr]
                return [f'rsp -= 8; ST64(rsp, 0x{ret:x}ull);', 'SPILL(c);', f'FN(_{t:x})(c);', 'RELOAD(c);']
            raise Unsupported(f'call to unknown {name}')
        if mn == 'ret':
            return ['rsp += 8; SPILL(c); return;']
        # ---- SSE ----
        if mn == 'movss':
            d, s = ops
            if self.is_xmm(d) and self.is_xmm(s): return [f'{d}[0] = {s}[0];']
            if self.is_xmm(d):
                _, a = self.mem(s, addr, cm); return [f'{d} = MOVSS_LD(LD32({a}));']
            _, a = self.mem(d, addr, cm); return [f'ST32({a}, {s}[0]);']
        if mn in ('movaps', 'movups'):
            d, s = ops
            if self.is_xmm(d): return [f'{d} = {self.xval(s, addr, cm)};']
            _, a = self.mem(d, addr, cm); return [f'memcpy(HP({a}, 16, 1), &{s}, 16);']
        if mn in ('addss', 'subss', 'mulss', 'divss'):
            d, s = ops
            op = {'addss': '+', 'subss': '-', 'mulss': '*', 'divss': '/'}[mn]
            return [f'{d} = SS_SET0({d}, SS0({d}) {op} {self.fval(s, addr, cm)});']
        if mn == 'sqrtss':
            d, s = ops
            return [f'{d} = SS_SET0({d}, sqrtf({self.fval(s, addr, cm)}));']
        if mn == 'minss':
            d, s = ops
            return [f'{d} = SS_MIN({d}, {self.fval(s, addr, cm)});']
        if mn in ('cmpless', 'cmpltss'):
            d, s = ops
            f = 'SS_CMPLE' if mn == 'cmpless' else 'SS_CMPLT'
            return [f'{d} = {f}({d}, {self.fval(s, addr, cm)});']
        if mn in ('pxor', 'xorps', 'orps', 'andps', 'andnps'):
            d, s = ops
            if mn in ('pxor', 'xorps') and d == s: return [f'{d} = (v4u){{0, 0, 0, 0}};']
            sv = self.xval(s, addr, cm)
            if mn == 'andnps': return [f'{d} = ~{d} & {sv};']
            op = {'pxor': '^', 'xorps': '^', 'orps': '|', 'andps': '&'}[mn]
            return [f'{d} = {d} {op} {sv};']
        if mn in ('ucomiss', 'comiss'):
            a, b = ops
            return [f'fl = F_ucomiss(SS0({a}), {self.fval(b, addr, cm)});']
        if mn in ('cvtsi2ss', 'cvtsi2ssl', 'cvtsi2ssq'):
            d, s = ops
            bits = self.bits_of(s, addr, cm, 32)
            return [f'{d} = SS_SET0({d}, (float)({ST[bits]}){self.val(s, addr, cm, bits)});']
        if mn == 'movd':
            d, s = ops
            if self.is_reg(d): return [self.wr(d, f'{s}[0]')]
            return [f'{d} = (v4u){{ (uint32_t){self.val(s, addr, cm, 32)}, 0, 0, 0 }};']
        if mn == 'movq':
            d, s = ops
            if self.is_reg(d): return [self.wr(d, f'((v2u){s})[0]')]
            if self.is_xmm(d) and self.is_mem(s):
                _, a = self.mem(s, addr, cm); return [f'{d} = (v4u)(v2u){{ LD64({a}), 0 }};']
            if self.is_xmm(d) and self.is_reg(s): return [f'{d} = (v4u)(v2u){{ {self.rd(s)}, 0 }};']
        raise Unsupported(f'{mn} {ops} at {addr:x}')

    def gen(self):
        body = []
        unsupported = []
        for ins in self.insns:
            body.append(f'L_{ins[0]:x}: LIFT_IP(0x{ins[0]:x});')
            try:
                for l in self.emit(ins):
                    body.append('  ' + l)
            except Unsupported as e:
                unsupported.append(str(e))
                body.append(f'  lift_abort("unsupported: {e}");')
        out = [f'void FN(_{self.lo:x})(cpu_t *c) {{ // {self.name}',
               '  uint64_t ' + ', '.join(GPR) + ';',
               '  v4u ' + ', '.join(f'xmm{i}' for i in range(16)) + ';',
               '  flags_t fl = { K_NONE, 0, 0, 0 };',
               '  LIFT_PROLOGUE',
               '  RELOAD(c);'] + body + ['  lift_abort("fell off end");', '}']
        return out, unsupported

def main():
    outp, listings = sys.argv[1], sys.argv[2:]
    fns = []
    for p in listings:
        ins = parse_listing(p)
        fns.append((p, ins))
    known = {ins[0][0] for _, ins in fns}
    code = ['// generated by lift.py - do not edit', '#include "lift_cpu.h"', '']
    for p, ins in fns:
        code.append(f'void FN(_{ins[0][0]:x})(cpu_t *c);')
    total_unsup = []
    for p, ins in fns:
        f = Fn(p, ins, known)
        lines, uns = f.gen()
        code += [''] + lines
        total_unsup += uns
        print(f'{p}: {len(ins)} instructions, {len(uns)} unsupported, absolute static disps: {[hex(x) for x in sorted(f.static_disps)]}', file=sys.stderr)
    for u in total_unsup:
        print('  UNSUPPORTED', u, file=sys.stderr)
    open(outp, 'w').write('\n'.join(code) + '\n')

if __name__ == '__main__':
    main()
