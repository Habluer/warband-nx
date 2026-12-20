#!/usr/bin/env python3
"""Driver: ELF -> analysis -> C sources in an output directory.

usage: lift.py <mb_warband_linux> <outdir> [--only addr,addr,...]
Writes outdir/gen/{wn_decls.h, fn_NNN.c, wn_wrap_NNN.c, wn_tables.c, wn_image.h} and outdir/report.txt"""
import argparse
import os
import pickle
import struct
import sys
import time

sys.setrecursionlimit(100000)
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

import analysis  # noqa: E402
import emit  # noqa: E402
import imports  # noqa: E402
import program  # noqa: E402
import refs  # noqa: E402

LINES_PER_FILE = 60000


def c_import_proto(name, cname, X):
    ret, args, var = imports.parse(name)
    rt = {'v': 'void', 'i': 'uint64_t', 'I': 'wn_ret_rax_rdx', 'f': 'float', 'd': 'double'}[ret]
    if var:
        ps = 'wn_va *'
    else:
        ps = ', '.join({'i': 'uint64_t', 'f': 'float', 'd': 'double'}[c] for c in args) or 'void'
        if name in ('__libc_start_main', 'pthread_create', '__cxa_atexit', 'exit'):
            ps += ', uint64_t'
    base = name.split('@')[0]
    if cname.startswith('wns_'):
        return f'{rt} {cname}({ps});'
    # the platform header may redirect any import to its own implementation (WN_SYM_<name>)
    return (f'#ifndef WN_SYM_{base}\n#define WN_SYM_{base} "{base}"\n#endif\n'
            f'extern {rt} {cname}({ps}) __asm__(WN_SYM_{base});')


def copy_decl(base):
    """declaration of the host object behind an R_X86_64_COPY symbol (platform may redirect it)"""
    return (f'#ifndef WN_SYM_{base}\n#define WN_SYM_{base} "{base}"\n#endif\n'
            f'extern char wnc_{base}[] __asm__(WN_SYM_{base});')


def write_relocs(P, A, X, gen, funcs):
    """pointer slots of the data image: code pointers -> uniform wrappers, data pointers -> relocated,
    pointers into R_X86_64_COPY objects / PLT stubs -> host symbols, GOT slots -> resolved values."""
    im = P.im
    lo = P.data_lo & ~0xfff
    fset = {f.start for f in funcs}
    rel_data, rel_ptr, rel_code = [], [], []
    ptr_decls = set()

    def host_ptr(v):
        c = im.copy_at(v)
        if c:
            base = c[2].split('@')[0]
            ptr_decls.add(copy_decl(base))
            return f'(wnc_{base} + {v - c[0]})'
        return None

    import bisect
    syms = sorted((a, im.sym_size.get(a, 0)) for a in im.syms if P.data_lo <= a < P.data_hi)
    sstarts = [x[0] for x in syms]
    ro_lo, ro_sz = im.sections['.rodata'][0], im.sections['.rodata'][1]
    rejected = []

    def plausible(v):
        """is a qword with a value in the data range really a pointer?  Non-PIE images have no relocations
        for internal pointers, so integers that happen to fall into the range (powers of two, bit masks,
        primes) must be told apart from addresses."""
        few_bits = bin(v).count('1') <= 2 or v % 0x100000 == 0
        if ro_lo <= v < ro_lo + ro_sz:
            return not (few_bits and v % 0x10000 == 0)
        i = bisect.bisect_right(sstarts, v) - 1
        if i >= 0 and syms[i][0] == v:
            return True
        if i >= 0 and v < syms[i][0] + syms[i][1]:
            return not few_bits
        return v % 8 == 0 and not few_bits

    for name in ('.rodata', '.init_array', '.fini_array', '.jcr', '.data.rel.ro', '.data'):
        va, sz, off, typ, _ = im.sections[name]
        raw = im.raw[off:off + sz]
        for i in range(0, sz - 7, 8):
            v = struct.unpack_from('<Q', raw, i)[0]
            a = va + i
            if v in fset:
                rel_code.append((a - lo, f'(char *)&i_{v:x}'))
            elif P.code_lo <= v < P.code_hi and im.fde_at(v) is None and name in ('.init_array', '.fini_array'):
                rel_ptr.append((a - lo, '(char *)&wn_noop_ufn'))      # crt frame_dummy / __do_global_dtors_aux
            elif P.plt_lo <= v < P.plt_hi:
                nm = P.import_at(v)
                X.import_used.add(nm)
                rel_code.append((a - lo, f'(char *)&{emit.imp_cname(nm)}'))
            elif P.data_lo <= v < P.data_hi:
                if not plausible(v):
                    rejected.append((a, v))
                    continue
                hp = host_ptr(v)
                if hp:
                    rel_ptr.append((a - lo, hp))
                else:
                    rel_data.append(a - lo)
    # GOT
    tls_lo, tls_sz, _, tls_al = im.tls
    tls_block = (tls_sz + tls_al - 1) // tls_al * tls_al
    rel_tls = []
    for slot, name in sorted(im.glob_dat.items()):
        base = name.split('@')[0]
        a = im.name2addr.get(base)
        if a in fset:
            rel_ptr.append((slot - lo, f'(char *)WN_FPTR({emit.hx(a)}, i_{a:x})'))
        elif a is not None and P.data_lo <= a < P.data_hi:
            hp = host_ptr(a)
            if hp:
                rel_ptr.append((slot - lo, hp))
            else:
                rel_ptr.append((slot - lo, f'WN_SC({emit.hx(a)})'))
        elif base == '__gmon_start__':
            rel_ptr.append((slot - lo, '(char *)0'))
        else:
            hp = host_ptr(a) if a else None
            if hp is None:
                raise SystemExit(f'GOT slot {slot:x}: cannot resolve {name}')
            rel_ptr.append((slot - lo, hp))
    for slot, name in sorted(im.tpoff.items()):
        v, sz = im.tls_syms[name]
        rel_tls.append((slot - lo, v - tls_block))
    L = ['#include "wn_decls.h"'] + sorted(ptr_decls)
    L.append('const uint32_t wn_rel_data[] = {')
    for k in range(0, len(rel_data), 16):
        L.append('  ' + ', '.join(f'0x{x:x}' for x in rel_data[k:k + 16]) + ',')
    L.append('};')
    L.append(f'const unsigned wn_nrel_data = {len(rel_data)};')
    L.append('const wn_relptr wn_rel_ptr[] = {')
    for o, e in rel_ptr:
        L.append(f'  {{0x{o:x}, {e}}},')
    L.append('};')
    L.append(f'const unsigned wn_nrel_ptr = {len(rel_ptr)};')
    L.append('/* code pointers: uniform wrappers (guest-pointer builds keep the original values) */')
    L.append('#ifndef WN_GUESTPTR')
    L.append('const wn_relptr wn_rel_code[] = {')
    for o, e in rel_code:
        L.append(f'  {{0x{o:x}, {e}}},')
    L.append('};')
    L.append(f'const unsigned wn_nrel_code = {len(rel_code)};')
    L.append('#else')
    L.append('const wn_relptr wn_rel_code[1];')
    L.append('const unsigned wn_nrel_code = 0;')
    L.append('#endif')
    L.append('const wn_reltls wn_rel_tls[] = {')
    for o, e in rel_tls:
        L.append(f'  {{0x{o:x}, {e}}},')
    L.append('};')
    L.append(f'const unsigned wn_nrel_tls = {len(rel_tls)};')
    # segments to copy from the ELF file into the image
    segs = []
    for va, msz, off, fsz, flg in im.segments:
        a, b = max(va, P.data_lo), min(va + fsz, P.data_hi)
        if a < b:
            segs.append((a - lo, off + (a - va), b - a))
    L.append('const wn_imgseg wn_segs[] = {')
    for o, fo, n in segs:
        L.append(f'  {{0x{o:x}, 0x{fo:x}, 0x{n:x}}},')
    L.append('};')
    L.append(f'const unsigned wn_nsegs = {len(segs)};')
    L.append(f'const uint64_t wn_tls_image_size = {tls_block};')
    main_a = im.name2addr['main']
    init_a = im.name2addr['__libc_csu_init']
    fini_a = im.name2addr['__libc_csu_fini']
    L.append(f'const wn_ufn wn_guest_main = &i_{main_a:x}, wn_guest_init = &i_{init_a:x}, wn_guest_fini = &i_{fini_a:x};')
    with open(os.path.join(gen, 'wn_reloc.c'), 'w') as fh:
        fh.write('\n'.join(L) + '\n')
    print(f'relocs: {len(rel_data)} data pointers, {len(rel_ptr)} code/host pointers, {len(rel_tls)} tls, '
          f'{len(rejected)} integers in the data range left alone')
    with open(os.path.join(gen, '..', 'reloc_rejected.txt'), 'w') as fh:
        for a, v in rejected:
            fh.write(f'{a:x} {v:x}\n')


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('elf')
    ap.add_argument('out')
    ap.add_argument('--only', default='')
    ap.add_argument('--blktrace', default='', help='functions instrumented with per-block register records (diff builds)')
    args = ap.parse_args()
    out = args.out
    gen = os.path.join(out, 'gen')
    os.makedirs(gen, exist_ok=True)
    t0 = time.time()
    P = program.load(args.elf, os.path.join(out, 'program.pkl'))
    print(f'program: {len(P.funcs)} functions ({time.time() - t0:.1f}s)', flush=True)
    apkl = os.path.join(out, 'analyzer.pkl')
    if os.path.exists(apkl) and os.path.getmtime(apkl) > max(os.path.getmtime(os.path.join(HERE, f)) for f in
                                                              ('analysis.py', 'abi.py', 'refs.py', 'stack.py', 'program.py', 'decode.py', 'imports.py')):
        A = pickle.load(open(apkl, 'rb'))
    else:
        addr_taken = set(refs.data_func_pointers(P)) | set(refs.code_func_refs(P))
        for slot, name in P.im.glob_dat.items():
            a = P.im.name2addr.get(name)
            if a in P.funcs:
                addr_taken.add(a)
        A = analysis.Analyzer(P, addr_taken, refs.vtable_slots(P))
        A.run()
        pickle.dump(A, open(apkl, 'wb'), protocol=5)
    print(f'analysis done ({time.time() - t0:.1f}s)', flush=True)
    A.P = P
    X = emit.Program(P, A)
    only = {int(x, 16) for x in args.only.split(',') if x}
    X.blktrace = {int(x, 16) for x in args.blktrace.split(',') if x}
    funcs = [P.funcs[a] for a in sorted(P.funcs) if not only or a in only]
    files, cur, n = [], [], 0
    xfiles, xcur, xn = [], [], 0          # functions with exception landing pads: compiled as C++
    failed = []
    for f in funcs:
        fn = emit.Fn(X, f)
        if f.start in emit.NATIVE:
            # replaced by a native implementation (runtime/wn_native.c) with the same register parameters
            rt = emit.ret_type(X.A.S[f.start].outs)
            ps = [r for r in emit.sig_params(X.A.S[f.start].ins) if r != 'rsp']
            call = f'{emit.NATIVE[f.start]}({", ".join(ps)});'
            ret = '' if rt == 'void' else f' {rt} r_; memset(&r_, 0, sizeof r_); return r_;'
            cur.append('\n'.join([f'/* {f.name}: native {emit.NATIVE[f.start]} */',
                                   f'WN_FN {X.proto(f.start, body=True)} {{ (void)rsp; {call}{ret} }}']))
            n += 2
            continue
        try:
            L = fn.lift()
        except emit.Unsupported as e:
            failed.append((f, str(e)))
            L = [f'/* {f.name}: UNSUPPORTED {e} */',
                 f'WN_FN {X.proto(f.start, body=True)} {{ wn_unsupported({emit.hx(f.start)}); }}']
            fn.uses_eh = False
        if fn.uses_eh:
            xcur.append('\n'.join(L))
            xn += len(L)
            if xn > LINES_PER_FILE:
                xfiles.append(xcur); xcur, xn = [], 0
            continue
        cur.append('\n'.join(L))
        n += len(L)
        if n > LINES_PER_FILE:
            files.append(cur); cur, n = [], 0
    if cur:
        files.append(cur)
    if xcur:
        xfiles.append(xcur)
    for old in os.listdir(gen):
        if old.startswith('fn_') or old.startswith('fx_'):
            os.unlink(os.path.join(gen, old))
    for i, body in enumerate(files):
        with open(os.path.join(gen, f'fn_{i:03d}.c'), 'w') as fh:
            fh.write('#include "wn_decls.h"\n\n')
            fh.write('\n\n'.join(body))
            fh.write('\n')
    for i, body in enumerate(xfiles):
        with open(os.path.join(gen, f'fx_{i:03d}.cc'), 'w') as fh:
            fh.write('#include "wn_decls.h"\n\n')
            fh.write('\n\n'.join(body))
            fh.write('\n')
    # uniform wrappers
    wr = []
    for f in funcs:
        s = A.S[f.start]
        fl = emit.ret_fields(s.outs)
        args_ = []
        for r in emit.sig_params(s.ins):
            args_.append(r)
        call = f'{X.fname(f.start)}({", ".join(args_)})'
        lines = [f'WN_UFN wn_uret i_{f.start:x}(WN_UPARAMS) {{', '  wn_uret u_; u_.rax = 0; u_.rdx = 0;']
        if not fl:
            lines.append(f'  {call};')
        elif fl == ['rax']:
            lines.append(f'  u_.rax = {call};')
        elif fl == ['xmm0']:
            lines.append(f'  WN_SETXR0(u_, {call});')
        else:
            lines.append(f'  {emit.ret_type(s.outs)} r_ = {call};')
            for r in fl:
                if r in ('rax', 'rdx'):
                    lines.append(f'  u_.{r} = r_.{r};')
                else:
                    lines.append(f'  WN_SETXR{r[-1]}(u_, r_.{r});')
        lines += ['  return u_;', '}']
        wr.append('\n'.join(lines))
    nw = 0
    for i in range(0, len(wr), 2000):
        with open(os.path.join(gen, f'wn_wrap_{nw:03d}.c'), 'w') as fh:
            fh.write('#include "wn_decls.h"\n\n' + '\n\n'.join(wr[i:i + 2000]) + '\n')
        nw += 1
    write_relocs(P, A, X, gen, funcs)
    im = P.im
    lo = P.data_lo & ~0xfff
    hi = (P.data_hi + 0xfff) & ~0xfff
    with open(os.path.join(gen, 'wn_image.h'), 'w') as fh:
        fh.write(f'#pragma once\n#define WN_IMG_LO 0x{lo:x}ull\n#define WN_IMG_HI 0x{hi:x}ull\n'
                 f'#define WN_CODE_LO 0x{P.code_lo:x}ull\n#define WN_CODE_HI 0x{P.code_hi:x}ull\n')
    # declarations
    D = ['/* generated by lift.py: prototypes of all lifted functions */', '#pragma once', '#include "wn_image.h"', '#include "wn_rt.h"', '#include "wn_platform.h"',
         '#ifdef __cplusplus', 'extern "C" {', '#endif', '']
    for rt in sorted(X.ret_types | {emit.ret_type(A.S[f.start].outs) for f in funcs}):
        if not rt.startswith('wn_ret_') or rt == 'wn_ret_rax_rdx':
            continue
        fl = rt[len('wn_ret_'):].split('_')
        fields = []
        k = 0
        while k < len(fl):
            if fl[k] == 'xmm0' or fl[k] == 'xmm1':
                fields.append(f'v4f {fl[k]};')
            else:
                fields.append(f'uint64_t {fl[k]};')
            k += 1
        D.append(f'typedef struct {{ {" ".join(fields)} }} {rt};')
    D.append('')
    for name in sorted(X.import_used | {'__libc_start_main'}):
        D.append(c_import_proto(name, emit.imp_cname(name), X))
    for name in sorted(X.typedefs):
        ret, a, var = imports.parse(name)
        rt = {'v': 'void', 'i': 'uint64_t', 'I': 'wn_ret_rax_rdx', 'f': 'float', 'd': 'double'}[ret]
        ps = ', '.join({'i': 'uint64_t', 'f': 'float', 'd': 'double'}[c] for c in a) or 'void'
        D.append(f'typedef {rt} (*wnt_{name})({ps});')
    for name in sorted(X.copy_used):
        base = name.split('@')[0]
        D.append(copy_decl(base))
    D.append('')
    D.append('#ifdef WN_DIFF')
    for f in funcs:
        D.append(f'WN_FN {X.proto(f.start, body=True)};')
    D.append('#endif')
    for f in funcs:
        D.append(f'WN_FN {X.proto(f.start)};')
        D.append(f'WN_UFN wn_uret i_{f.start:x}(WN_UPARAMS);')
    D += ['#ifdef __cplusplus', '}', '#endif']
    with open(os.path.join(gen, 'wn_decls.h'), 'w') as fh:
        fh.write('\n'.join(D) + '\n')
    # WN_DIFF builds: f_X = hook + f_X_body (differential testing against the original x86 code)
    DW = ['#include "wn_decls.h"', '#ifdef WN_DIFF', '#include "wn_diff.h"']
    for f in funcs:
        s_ = A.S[f.start]
        ps = emit.sig_params(s_.ins)
        rt = emit.ret_type(s_.outs)
        fl = emit.ret_fields(s_.outs)
        DW.append(f'WN_FN {X.proto(f.start)} {{')
        DW.append(f'  if (__builtin_expect(!wn_diff_on || !wn_diff_want({emit.hx(f.start)}), 1)) return {X.fname(f.start)}_body({", ".join(ps)});')
        DW.append('  wn_diffregs in_ = {0};')
        for r in ps:
            if r == 'rsp':
                DW.append('  in_.rsp = rsp;')
            elif r.startswith('xmm'):
                DW.append(f'  in_.x[{r[3:]}] = {r};')
            else:
                DW.append(f'  in_.g[WN_G_{r}] = {r};')
        DW.append(f'  int tok_ = wn_diff_begin({emit.hx(f.start)}, &in_);')
        DW.append('  wn_diffregs out_ = {0};')
        if rt == 'void':
            DW.append(f'  {X.fname(f.start)}_body({", ".join(ps)});')
        elif rt == 'uint64_t':
            DW.append(f'  uint64_t r_ = {X.fname(f.start)}_body({", ".join(ps)}); out_.g[WN_G_rax] = r_;')
        elif rt == 'v4f':
            DW.append(f'  v4f r_ = {X.fname(f.start)}_body({", ".join(ps)}); out_.x[0] = r_;')
        else:
            DW.append(f'  {rt} r_ = {X.fname(f.start)}_body({", ".join(ps)});')
            for r in fl:
                DW.append(f'  out_.x[{r[3:]}] = r_.{r};' if r.startswith('xmm') else f'  out_.g[WN_G_{r}] = r_.{r};')
        DW.append(f'  wn_diff_end(tok_, {emit.hx(f.start)}, &out_, {s_.outs});')
        if rt != 'void':
            DW.append('  return r_;')
        DW.append('}')
    DW.append('#endif')
    with open(os.path.join(gen, 'wn_diffwrap.c'), 'w') as fh:
        fh.write('\n'.join(DW) + '\n')
    # PLT stub -> host function (guest-pointer builds)
    PT = ['#include "wn_decls.h"', 'const wn_pltent wn_plttab[] = {']
    for a, nm in sorted(P.im.plt.items()):
        if nm in imports.SPEC and nm in X.import_used:
            PT.append(f'  {{{emit.hx(a)}, (void *)&{emit.imp_cname(nm)}}},')
    PT += ['  {0, 0}', '};']
    # differential tester: original GOT.plt slots (filled with the real host functions) and COPY objects
    PT.append('const wn_gotslot wn_gotplt[] = {')
    for slot, nm in sorted(P.im.plt_slots.items()):
        PT.append(f'  {{{emit.hx(slot)}, "{nm.split("@")[0]}"}},')
    PT += ['  {0, 0}', '};', 'const wn_copyent wn_copies[] = {']
    for a, sz, nm in P.im.copies:
        PT.append(f'  {{{emit.hx(a)}, {sz}, "{nm.split("@")[0]}"}},')
    PT += ['  {0, 0, 0}', '};']
    PT.append('const uint64_t wn_blkaddrs[] = {')
    for a in sorted(X.blktrace):
        for b in P.funcs[a].blocks:
            PT.append(f'  {emit.hx(b.start)},')
    PT += ['  0', '};']
    with open(os.path.join(gen, 'wn_plttab.c'), 'w') as fh:
        fh.write('\n'.join(PT) + '\n')
    # function table (guest address -> uniform wrapper), sorted
    T = ['#include "wn_decls.h"', 'const wn_fentry wn_functab[] = {']
    for f in funcs:
        T.append(f'  {{{emit.hx(f.start)}, (wn_ufn)&i_{f.start:x}}},')
    T.append('};')
    T.append(f'const unsigned wn_nfunc = {len(funcs)};')
    with open(os.path.join(gen, 'wn_tables.c'), 'w') as fh:
        fh.write('\n'.join(T) + '\n')
    with open(os.path.join(out, 'report.txt'), 'w') as fh:
        fh.write(f'functions {len(funcs)}, failed {len(failed)}, files {len(files)}\n')
        for f, e in failed:
            fh.write(f'FAILED {f.start:x} {f.name}: {e}\n')
        for p in X.problems:
            fh.write(f'PROBLEM {p}\n')
    print(f'wrote {len(files)} files, {len(failed)} failed ({time.time() - t0:.1f}s)')


if __name__ == '__main__':
    main()
