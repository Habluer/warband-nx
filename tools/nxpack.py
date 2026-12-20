#!/usr/bin/env python3
"""nxpack.py [game dir] [out dir] [pack name...] : the packs runtime/nx/wn_nx_pack.c reads (format there), next to the game on the card:
  glsl.pack  GLShaders/*.glsl, GLShadersOptimized/*.glsl
  data.pack  Textures/*.dds, CommonRes/*.brf, Sounds/*.ogg, Sounds/*.wav
Defaults: ~/warband_linux, ~/warband-nx-out. A pack is rewritten only when its contents changed."""
import hashlib, os, struct, sys

game = sys.argv[1] if len(sys.argv) > 1 else os.path.expanduser('~/warband_linux')
outdir = sys.argv[2] if len(sys.argv) > 2 else os.path.expanduser('~/warband-nx-out')
PACKS = {'glsl.pack': [('GLShaders', '.glsl'), ('GLShadersOptimized', '.glsl')],
         'data.pack': [('Textures', '.dds'), ('CommonRes', '.brf'), ('Sounds', '.ogg'), ('Sounds', '.wav')],
         'dksh.pack': [('dkshaders', '.dksh')]}
BASE = {'dksh.pack': outdir}     # the deko3d layer's shaders are made in the out dir

only = sys.argv[3:]      # pack names to make (default: all three)
for pack, parts in PACKS.items():
    if only and pack not in only:
        continue
    game_ = game
    game = BASE.get(pack, game_)
    names = []
    for d, ext in parts:     # only the folder itself, as the game opens them
        names += [d + '/' + n for n in sorted(os.listdir(os.path.join(game, d)))
                  if n.lower().endswith(ext) and os.path.isfile(os.path.join(game, d, n))]
    keys = [n.lower().encode() for n in names]
    assert len(set(keys)) == len(keys), 'two files differ only in case'
    table_end = 12 + sum(10 + len(k) for k in keys)
    table, off, sizes = b'', table_end, [os.path.getsize(os.path.join(game, n)) for n in names]
    for k, size in zip(keys, sizes):
        table += struct.pack('<IIH', off, size, len(k)) + k
        off += size
    assert off < 1 << 32
    head = b'WNPK' + struct.pack('<II', len(keys), table_end) + table
    h = hashlib.md5(head)
    for n in names: h.update(open(os.path.join(game, n), 'rb').read())
    out = os.path.join(outdir, pack)
    if os.path.exists(out + '.md5') and open(out + '.md5').read() == h.hexdigest() and os.path.getsize(out) == off:
        print('%s: unchanged, %d files, %.1f MB' % (out, len(keys), off / 1048576)); game = game_; continue
    with open(out + '.tmp', 'wb') as f:
        f.write(head)
        for n in names: f.write(open(os.path.join(game, n), 'rb').read())
    os.replace(out + '.tmp', out)
    open(out + '.md5', 'w').write(h.hexdigest())
    print('%s: %d files, %.1f MB' % (out, len(keys), off / 1048576))
    game = game_
