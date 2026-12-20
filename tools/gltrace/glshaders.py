#!/usr/bin/env python3
"""Extract the shader programs of a GL trace (glrec.c): unique shader sources (vs_<hash>.glsl, fs_<hash>.glsl)
and programs.json: per program the shaders, attribute bindings and the uniform names the game queries.
usage: glshaders.py <trace.glr> <outdir>"""
import hashlib, json, os, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from glstat import NAMES, SIG

def main():
    tr, out = sys.argv[1], sys.argv[2]
    os.makedirs(out, exist_ok=True)
    d = open(tr, 'rb').read()
    p = 4
    shaders = {}     # rec name -> {type, src}
    progs = {}       # rec name -> {shaders, attribs, uniforms}
    linked = []
    def u32():
        nonlocal p; v = struct.unpack_from('<I', d, p)[0]; p += 4; return v
    def blob():
        nonlocal p; n = u32(); b = d[p:p + n]; p += n; return b
    while p < len(d):
        o = struct.unpack_from('<H', d, p)[0]; p += 2
        n = NAMES[o - 1]
        if n == 'CreateShader': t = u32(); s = u32(); shaders[s] = {'type': t, 'src': ''}
        elif n == 'CreateProgram': g = u32(); progs[g] = {'shaders': [], 'attribs': {}, 'uniforms': []}
        elif n == 'ShaderSource':
            s = u32(); k = u32(); shaders[s]['src'] = ''.join(blob().decode() for _ in range(k))
        elif n == 'AttachShader': g = u32(); s = u32(); progs[g]['shaders'].append(s)
        elif n == 'BindAttribLocation': g = u32(); i = u32(); progs[g]['attribs'][blob().rstrip(b'\0').decode()] = i
        elif n == 'GetUniformLocation': g = u32(); nm = blob().rstrip(b'\0').decode(); loc = struct.unpack_from('<i', d, p)[0]; p += 4; progs.setdefault(g, {'shaders': [], 'attribs': {}, 'uniforms': []})['uniforms'].append([nm, loc])
        elif n == 'LinkProgram':
            g = u32()
            pr = progs[g]
            ent = {'program': g, 'attribs': pr['attribs'], 'shaders': []}
            for s in pr['shaders']:
                src = shaders[s]['src']; h = hashlib.sha1(src.encode()).hexdigest()[:16]
                kind = 'vs' if shaders[s]['type'] == 0x8B31 else 'fs'
                fn = '%s_%s.glsl' % (kind, h)
                if not os.path.exists(os.path.join(out, fn)): open(os.path.join(out, fn), 'w', newline='').write(src)
                ent['shaders'].append(fn)
            ent['uniforms'] = pr['uniforms']
            linked.append(ent)
        else:
            for c in SIG[n]:
                if c == 'q': p += 8
                elif c == 'b': blob()
                elif c == 'S': pass
                else: p += 4
    # uniforms are queried after linking: fill them in from the final program state
    for e in linked: e['uniforms'] = progs[e['program']]['uniforms']
    json.dump(linked, open(os.path.join(out, 'programs.json'), 'w'), indent=1)
    print(len(linked), 'programs,', len([f for f in os.listdir(out) if f.endswith('.glsl')]), 'unique shaders')

if __name__ == '__main__':
    main()
