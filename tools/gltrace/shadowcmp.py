#!/usr/bin/env python3
"""shadowcmp.py HOST/tex_801.bin CONSOLE/tex_801.bin [out.ppm] : two R32F 2048x2048 shadow-map dumps (glplay dump=FRAME:801)
compared: how many texels differ and by how much, and the same against the console map flipped or shifted by one
texel (a wrong origin or texel centre shows up there); out.ppm: grey = host depth, red = console farther, green = nearer."""
import array, sys

N = 2048
def load(p):
    a = array.array('f'); a.frombytes(open(p, 'rb').read())
    assert len(a) == N * N, p
    return a
a, b = load(sys.argv[1]), load(sys.argv[2])
def differ(get):
    return sum(1 for y in range(N) for x in range(N) if abs(get(x, y) - a[y * N + x]) > 1e-6)
same = lambda x, y: b[y * N + x]
n = differ(same)
print('texels differing: %d of %d (%.2f%%), max |diff| %.6g' % (n, N * N, 100.0 * n / N / N, max(abs(p - q) for p, q in zip(a, b))))
for name, get in (('flipped vertically', lambda x, y: b[(N - 1 - y) * N + x]), ('shifted one row', lambda x, y: b[max(y - 1, 0) * N + x]),
                  ('shifted one column', lambda x, y: b[y * N + max(x - 1, 0)])):
    print('  console %s: %.2f%% differ' % (name, 100.0 * differ(get) / N / N))
if len(sys.argv) > 3:
    out = bytearray()
    for y in range(N - 1, -1, -1):
        for x in range(N):
            p, q = a[y * N + x], b[y * N + x]
            out += b'\xff\x00\x00' if q - p > 1e-6 else b'\x00\xff\x00' if p - q > 1e-6 else bytes([int(min(max(p, 0), 1) * 255)] * 3)
    open(sys.argv[3], 'wb').write(b'P6 %d %d 255\n' % (N, N) + out)
