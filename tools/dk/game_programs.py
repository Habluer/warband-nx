#!/usr/bin/env python3
"""game_programs.py <Warband dir> <out dir>: the shader programs of the game for tools/dk/glsl2dk.py, without a GL trace.

The Linux build links its programs from GLShadersOptimized/: technique T = vs_T.glsl + fs_T.glsl, the files' bytes
passed to glShaderSource as they are (checked against a trace of the running game: all 193 traced programs are among
these pairs). Every attribute is bound to the same location in every program (below). Writes <out>/vs_T.glsl,
<out>/fs_T.glsl (copies of your game's files: never commit them) and <out>/programs.json in the format of
tools/gltrace/glshaders.py. Programs with identical sources come out once (glsl2dk dedups by the runtime's key)."""
import json, os, shutil, sys

ATTRIBS = {'inPosition': 0, 'inNormal': 1, 'inColor0': 2, 'inColor1': 3, 'inTexCoord': 4, 'inTangent': 5,
           'inBinormal': 6, 'inBlendWeight': 7, 'inBlendIndices': 8}

game, out = sys.argv[1], sys.argv[2]
src = os.path.join(game, 'GLShadersOptimized')
os.makedirs(out, exist_ok=True)
names = sorted(os.listdir(src))
techs = [n[3:] for n in names if n.startswith('vs_') and n.endswith('.glsl') and 'fs_' + n[3:] in names]
progs = []
for i, t in enumerate(techs):
    for p in ('vs_', 'fs_'):
        shutil.copyfile(os.path.join(src, p + t), os.path.join(out, p + t))
    progs.append({'program': i + 1, 'attribs': ATTRIBS, 'shaders': ['vs_' + t, 'fs_' + t], 'uniforms': []})
json.dump(progs, open(os.path.join(out, 'programs.json'), 'w'), indent=1)
print('%d techniques from %s' % (len(techs), src))
