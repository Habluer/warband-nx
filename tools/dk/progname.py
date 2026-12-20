#!/usr/bin/env python3
"""progname.py < tour_result : name the tour's GPU time by program ("k<key>": the deko3d layer's program key, or
"p<hash>"/"<hash>": a fragment shader of the traced sources ~/warband-nx-out/shaders, files named by hash) with the
game's shader file names (GLShadersOptimized, matched by content)."""
import hashlib, json, os, re, sys
tr = os.path.expanduser('~/warband-nx-out/shaders')
game = os.path.expanduser('~/warband_linux')
def fnv(b):
    h = 0xcbf29ce484222325
    for x in b: h = ((h ^ x) * 0x100000001b3) & 0xffffffffffffffff
    return h
orig = {}
for sub in ('GLShadersOptimized', 'GLShaders'):
    for f in sorted(os.listdir(os.path.join(game, sub))):
        orig.setdefault(hashlib.md5(open(os.path.join(game, sub, f), 'rb').read()).hexdigest(), f[3:-5])
def oname(fn):
    return orig.get(hashlib.md5(open(os.path.join(tr, fn), 'rb').read()).hexdigest(), fn[3:-5])
names = {}
for p in json.load(open(os.path.join(tr, 'programs.json'))):
    vs = [s for s in p['shaders'] if s.startswith('vs_')][0]
    fs = [s for s in p['shaders'] if s.startswith('fs_')][0]
    v, f = open(os.path.join(tr, vs), 'rb').read(), open(os.path.join(tr, fs), 'rb').read()
    names['k%016x' % (fnv(v) ^ ((fnv(f) * 31) & 0xffffffffffffffff))] = oname(vs) + '+' + oname(fs)
    names[fs[3:-5]] = oname(fs)
    names['p%016x' % fnv(f)] = oname(fs)
for l in sys.stdin:
    l = re.sub(r'k[0-9a-f]{16}', lambda m: names.get(m.group(0), m.group(0)), l)
    l = re.sub(r'p[0-9a-f]{16}', lambda m: names.get(m.group(0), m.group(0)), l)
    sys.stdout.write(re.sub(r'\b([0-9a-f]{16})\b', lambda m: names.get(m.group(1), m.group(0)), l))
