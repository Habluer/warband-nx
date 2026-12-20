#!/usr/bin/env python3
"""GL calls a battle frame makes that change nothing (the same state or uniform value set again).
usage: glredund.py <trace.glr> <first frame> <end frame>"""
import struct, sys, collections
from glstat import NAMES, SIG

def main():
    d = open(sys.argv[1], 'rb').read(); p = 4; frame = 0
    lo, hi = int(sys.argv[2]), int(sys.argv[3])
    cnt = collections.Counter(); red = collections.Counter()
    st = {}; prog = 0; unit = 0; tex = {}; texp = {}; uni = {}; buf = {}
    while p < len(d):
        o = struct.unpack_from('<H', d, p)[0]; p += 2; n = NAMES[o - 1]; s = SIG[n]; args = []
        if s == 'S':
            p += 4; k = struct.unpack_from('<I', d, p)[0]; p += 4
            for _ in range(k): l = struct.unpack_from('<I', d, p)[0]; p += 4 + l
        else:
            for c in s:
                if c == 'q': args.append(struct.unpack_from('<q', d, p)[0]); p += 8
                elif c == 'b': l = struct.unpack_from('<I', d, p)[0]; args.append(d[p + 4:p + 4 + l]); p += 4 + l
                elif c == 'f': args.append(struct.unpack_from('<f', d, p)[0]); p += 4
                elif c == 'i': args.append(struct.unpack_from('<i', d, p)[0]); p += 4
                else: args.append(struct.unpack_from('<I', d, p)[0]); p += 4
        same = False
        if n in ('Enable', 'Disable'):
            key = ('en', args[0]); v = n == 'Enable'; same = st.get(key) == v; st[key] = v
        elif n in ('BlendFunc', 'DepthFunc', 'DepthMask', 'CullFace', 'BlendEquation', 'Viewport', 'Scissor', 'ClearColor'):
            same = st.get(n) == tuple(args); st[n] = tuple(args)
        elif n == 'ActiveTexture': same = unit == args[0]; unit = args[0]
        elif n == 'BindTexture': same = tex.get(unit) == args[1]; tex[unit] = args[1]
        elif n in ('TexParameteri', 'TexParameterf'):
            key = (tex.get(unit), args[1]); same = texp.get(key) == args[2]; texp[key] = args[2]
        elif n == 'TexEnvf':
            key = ('env', unit, args[0], args[1]); same = st.get(key) == args[2]; st[key] = args[2]
        elif n == 'UseProgram': same = prog == args[0]; prog = args[0]
        elif n.startswith('Uniform'):
            key = (prog, args[0]); v = tuple(args[1:]); same = uni.get(key) == v; uni[key] = v
        elif n == 'BindBuffer': same = buf.get(args[0]) == args[1]; buf[args[0]] = args[1]
        elif n in ('EnableVertexAttribArray', 'DisableVertexAttribArray'):
            key = ('va', args[0]); v = n[0] == 'E'; same = st.get(key) == v; st[key] = v
        elif n == 'VertexAttribPointer':
            key = ('vap', args[0]); v = (tuple(args[1:]), buf.get(0x8892)); same = st.get(key) == v; st[key] = v
        if lo <= frame < hi:
            cnt[n] += 1
            if same: red[n] += 1
        if n == 'Swap': frame += 1
    nf = hi - lo
    tot = sum(cnt.values()); tr = sum(red.values())
    print('%d calls/frame, %d of them change nothing (%.0f%%)' % (tot / nf, tr / nf, 100.0 * tr / tot))
    for n, c in cnt.most_common(25):
        print('%-26s %7.0f/frame  same as before: %5.1f%%' % (n, c / nf, 100.0 * red[n] / c))

if __name__ == '__main__':
    main()
