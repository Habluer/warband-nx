#!/usr/bin/env python3
"""nxpackz.py [game dir] [out file] [frame KiB] [order file]: dataz.pack, data.pack with zstd-compressed files ("WNPZ",
runtime/nx/wn_nx_pack.c): the same files as tools/nxpack.py's data.pack (Textures/*.dds, CommonRes/*.brf,
Sounds/*.ogg|wav). A file is stored compressed when that saves at least 5%, as independent zstd frames (level 19) of
<frame KiB> (default 128) of the file each, one after another: the console unpacks the frames of one file on several
cores while the rest of it is still being read. Table: "WNPZ", u32 count, u32 end of the table, count x {u32 offset,
u32 size, u32 stored size, u16 name length, name}, the files; stored size == size: the file as it is.
Defaults: ~/warband_linux, ~/warband-nx-out/datz/dataz.pack. Every compressed file is unpacked again and compared.
Order file: packorder.txt recorded on the console (runtime/nx/wn_nx_pack.c, "<ms> <name>" lines): the files are laid
out in the order the game first opened them, the rest after them by name, so the console's 2 MB read windows serve the
next files of a load. The table stays the same (the game sorts it by name).
Uses the system's libzstd (ctypes)."""
import ctypes, ctypes.util, os, struct, sys
from concurrent.futures import ThreadPoolExecutor

game = sys.argv[1] if len(sys.argv) > 1 else os.path.expanduser('~/warband_linux')
out = sys.argv[2] if len(sys.argv) > 2 else os.path.expanduser('~/warband-nx-out/datz/dataz.pack')
FRAME = (int(sys.argv[3]) if len(sys.argv) > 3 else 128) * 1024
LEVEL = 19
z = ctypes.CDLL(ctypes.util.find_library('zstd') or 'libzstd.so.1')
z.ZSTD_compressBound.restype = ctypes.c_size_t
z.ZSTD_compressBound.argtypes = [ctypes.c_size_t]
z.ZSTD_compress.restype = ctypes.c_size_t
z.ZSTD_compress.argtypes = [ctypes.c_void_p, ctypes.c_size_t, ctypes.c_void_p, ctypes.c_size_t, ctypes.c_int]
z.ZSTD_decompress.restype = ctypes.c_size_t
z.ZSTD_decompress.argtypes = [ctypes.c_void_p, ctypes.c_size_t, ctypes.c_void_p, ctypes.c_size_t]
z.ZSTD_isError.restype = ctypes.c_uint
z.ZSTD_isError.argtypes = [ctypes.c_size_t]


def compress(raw):
    """raw -> the frames (independent, each with its content size in the header)"""
    res = b''
    for o in range(0, len(raw), FRAME):
        piece = raw[o:o + FRAME]
        cap = z.ZSTD_compressBound(len(piece))
        buf = ctypes.create_string_buffer(cap)
        n = z.ZSTD_compress(buf, cap, piece, len(piece), LEVEL)
        assert not z.ZSTD_isError(n)
        res += buf.raw[:n]
    return res


def check(raw, c):
    buf = ctypes.create_string_buffer(max(len(raw), 1))
    n = z.ZSTD_decompress(buf, len(raw), c, len(c))     # several frames: unpacked one after another
    assert not z.ZSTD_isError(n) and n == len(raw) and buf.raw[:n] == raw


parts = [('Textures', '.dds'), ('CommonRes', '.brf'), ('Sounds', '.ogg'), ('Sounds', '.wav')]
if os.environ.get('WN_PACK_HD') == '1':     # the game's HD textures too (launcher Graphics > HD textures)
    parts.append(('TexturesHD', '.dds'))
names = []
for d, ext in parts:
    names += [d + '/' + n for n in sorted(os.listdir(os.path.join(game, d)))
              if n.lower().endswith(ext) and os.path.isfile(os.path.join(game, d, n))]


if len(sys.argv) > 4:
    first = {}
    for l in open(sys.argv[4], errors='replace'):
        p = l.strip().split(' ', 1)      # "<ms> <name>" as recorded on the console, or just "<name>" (tools/pack/packorder.txt)
        n = p[1] if len(p) == 2 and p[0].isdigit() else l.strip()
        if n: first.setdefault(n, len(first))
    lower = {n.lower(): n for n in names}
    ordered = [lower[k] for k in sorted(first, key=first.get) if k in lower]
    seen = set(ordered)
    names = ordered + [n for n in names if n not in seen]
    print('order: %d of %d files from %s' % (len(ordered), len(names), sys.argv[4]))


STORE_HD = os.environ.get('WN_PACK_STORE_HD') == '1'     # TexturesHD as they are (no unpacking on the console)
def pack(n):
    raw = open(os.path.join(game, n), 'rb').read()
    if not raw or (STORE_HD and n.startswith('TexturesHD/')):
        return raw, None
    c = compress(raw)
    if len(c) >= len(raw) * 0.95:
        return raw, None
    check(raw, c)
    return raw, c


with ThreadPoolExecutor(os.cpu_count()) as ex:     # ctypes drops the GIL during the calls
    data = list(ex.map(pack, names))
keys = [n.lower().encode() for n in names]
assert len(set(keys)) == len(keys)
table_end = 12 + sum(14 + len(k) for k in keys)
table, off, blobs = b'', table_end, []
for k, (raw, c) in zip(keys, data):
    blob = c if c is not None else raw
    assert c is None or len(c) != len(raw)
    table += struct.pack('<IIIH', off, len(raw), len(blob), len(k)) + k
    blobs.append(blob)
    off += len(blob)
assert off < 1 << 32
os.makedirs(os.path.dirname(out) or '.', exist_ok=True)
with open(out + '.tmp', 'wb') as f:
    f.write(b'WNPZ' + struct.pack('<II', len(keys), table_end) + table)
    for b in blobs:
        f.write(b)
os.replace(out + '.tmp', out)
raw_total = sum(len(r) for r, _ in data)
print('%s: %d files, %.1f MB -> %.1f MB (%d compressed, frames of %d KiB)' % (
    out, len(keys), raw_total / 1048576, off / 1048576, sum(c is not None for _, c in data), FRAME // 1024))
