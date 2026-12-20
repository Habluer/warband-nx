#!/usr/bin/env python3
"""mopp_index.py <out_dir> <cache.bin>... : the server-made MOPP cache for the Switch (runtime/wn_mopp_cache.c).
Reads cache.bin files (records: 56-byte head WNMC + code bytes, as the game writes them while it plays) and writes
<out_dir>/all.bin (the code bytes, in the order met: a scene's entries together) and <out_dir>/all.idx ("WNMI", the
count, then per entry the 56-byte head + uint32 offset into all.bin + uint32 0). Duplicates (same hash) kept once."""
import struct, sys, os
out = sys.argv[1]; os.makedirs(out, exist_ok=True)
HEAD = struct.Struct('<4sIII2Q16sIB3x')
assert HEAD.size == 56
seen, idx, data, off = set(), [], bytearray(), 0
for path in sys.argv[2:]:
    b = open(path, 'rb').read(); p = 0
    while p + 56 <= len(b):
        magic, ver, nv, nt, h0, h1, info, size, bt = HEAD.unpack_from(b, p)
        if magic != b'WNMC' or ver != 1 or p + 56 + size > len(b): break
        if (h0, h1) not in seen:
            seen.add((h0, h1)); idx.append(b[p:p + 56] + struct.pack('<II', len(data), 0)); data += b[p + 56:p + 56 + size]
        p += 56 + size
    print('%s: %d bytes read, %d entries so far' % (path, p, len(idx)))
open(os.path.join(out, 'all.bin'), 'wb').write(data)
open(os.path.join(out, 'all.idx'), 'wb').write(b'WNMI' + struct.pack('<I', len(idx)) + b''.join(idx))
print('all.bin %d bytes, all.idx %d entries' % (len(data), len(idx)))
