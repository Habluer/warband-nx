/* Native replacements for game functions whose lifted code is a hot spot (lifter/emit.py NATIVE): same
 * register parameters as the lifted function, same results. */
#include <stdint.h>
#include <string.h>
#include <math.h>
#include <stdio.h>
#include "wn_rt.h"
#include "wn_decls.h"

/* nv_dds (NVIDIA's DDS loader, statically in the game): every texture is flipped vertically after loading, row by
 * row (swap) and, for compressed formats, inside each 4x4 block. Over half of the load time on the Switch. */
void wn_native_dds_swap(uint64_t a, uint64_t b, uint64_t n) {
    uint8_t *p = (uint8_t *)(uintptr_t)a, *q = (uint8_t *)(uintptr_t)b;
    uint32_t len = (uint32_t)n;
    uint8_t tmp[256];
    while (len) {
        uint32_t k = len < sizeof tmp ? len : (uint32_t)sizeof tmp;
        memcpy(tmp, p, k); memcpy(p, q, k); memcpy(q, tmp, k);
        p += k; q += k; len -= k;
    }
}
/* DXTColBlock: uint16 col0, col1; uint8 row[4] */
static void flip_col(uint8_t *blk) { uint8_t t = blk[4]; blk[4] = blk[7]; blk[7] = t; t = blk[5]; blk[5] = blk[6]; blk[6] = t; }
void wn_native_dds_flip_dxtc1(uint64_t self, uint64_t line, uint64_t num) {
    (void)self;
    uint8_t *b = (uint8_t *)(uintptr_t)line;
    for (uint32_t i = 0; i < (uint32_t)num; i++, b += 8) flip_col(b);
}
/* DXT3: DXT3AlphaBlock (uint16 row[4]) then a DXTColBlock */
void wn_native_dds_flip_dxtc3(uint64_t self, uint64_t line, uint64_t num) {
    (void)self;
    uint8_t *b = (uint8_t *)(uintptr_t)line;
    for (uint32_t i = 0; i < (uint32_t)num; i++, b += 16) {
        uint16_t r[4];
        memcpy(r, b, 8);
        uint16_t f[4] = {r[3], r[2], r[1], r[0]};
        memcpy(b, f, 8);
        flip_col(b + 8);
    }
}
/* DXT5AlphaBlock: uint8 alpha0, alpha1, row[6] (16 3-bit indices, rows of 12 bits): the rows in reverse order */
void wn_native_dds_flip_dxt5_alpha(uint64_t block) {
    uint8_t *row = (uint8_t *)(uintptr_t)block + 2;
    uint32_t lo = (uint32_t)row[0] | (uint32_t)row[1] << 8 | (uint32_t)row[2] << 16;
    uint32_t hi = (uint32_t)row[3] | (uint32_t)row[4] << 8 | (uint32_t)row[5] << 16;
    uint32_t r0 = lo & 0xfff, r1 = lo >> 12 & 0xfff, r2 = hi & 0xfff, r3 = hi >> 12 & 0xfff;
    /* the game ORs the flipped rows 3 and 2 into the first three bytes without clearing them first (nv_dds with a
     * 64-bit long): the alpha indices of rows 0-1 came out as the OR of two rows, often 6 or 7, which in a block
     * with alpha0 <= alpha1 mean 0 and 255. In the normal maps (x in alpha) those texels were extreme normals: the
     * white dots on the battle water on the Switch (dark ones in the Linux game; Windows loads through D3D, no
     * flip, none). Verified 12-16: the buggy flip of waterbump_*.dds equals the console's GPU copy byte for byte.
     * Here the rows are swapped as intended. */
    uint32_t nlo = r3 | r2 << 12, nhi = r1 | r0 << 12;
    row[0] = (uint8_t)nlo; row[1] = (uint8_t)(nlo >> 8); row[2] = (uint8_t)(nlo >> 16);
    row[3] = (uint8_t)nhi; row[4] = (uint8_t)(nhi >> 8); row[5] = (uint8_t)(nhi >> 16);
}
void wn_native_dds_flip_dxtc5(uint64_t self, uint64_t line, uint64_t num) {
    (void)self;
    uint8_t *b = (uint8_t *)(uintptr_t)line;
    for (uint32_t i = 0; i < (uint32_t)num; i++, b += 16) {
        wn_native_dds_flip_dxt5_alpha((uint64_t)(uintptr_t)b);
        flip_col(b + 8);
    }
}

/* ---- Game::build_map_mesh (0xfa8ae0): the faces of a map cell (lifter/emit.py BLOCK_PREFIX 0xfa9bf0)
 * For every cell of the world map the game walks all the map's faces (stride 0x90, first vertex index at +4;
 * vertices stride 36, x at +0, y at +4) and takes those whose first vertex is in the cell's box
 * [xlo, xhi) x [ylo, yhi), in face order: cells x faces tests, 1.25 s of the save load on the Switch (12-18,
 * after the native scan of 12-17). Here: the faces sorted by x once per call of build_map_mesh (wn_bmm_gen,
 * bumped at its entry), each box's faces found by binary search on x, kept in face order; the scan from face i
 * returns the first of them >= i (n: none). The same tests as the game's (>=, >, NaN never inside). */
#include <stdlib.h>
#ifndef __SWITCH__
#include <sys/mman.h>
#endif
unsigned wn_bmm_gen;
typedef struct { float x, y; uint32_t i; } bmm_pt;
static bmm_pt *bmm_sx;                       /* the faces with a non-NaN x, by x (then face) */
static uint32_t bmm_nsx, *bmm_cell, bmm_ncell;
static size_t bmm_cap;                       /* entries room in bmm_sx and bmm_cell (one mapping each) */
static unsigned bmm_gen_seen = ~0u;
static const uint8_t *bmm_fb, *bmm_vb;
static uint64_t bmm_n;
static float bmm_box[4];
static int bmm_have_box;
/* a 2D grid over the faces' points (12-20: the x stripe of a box held all its rows of the map, ~60 ms of the console
 * save): GxG buckets, each the faces of its points in face order (CSR); a box looks at the buckets it touches, one more
 * on each side, and keeps exactly the faces the game's tests keep */
#define BMM_G 256
static uint32_t bmm_gstart[BMM_G * BMM_G + 1], *bmm_gidx;
static float bmm_gx0, bmm_gy0, bmm_gsx, bmm_gsy;     /* origin and buckets per unit */
static int bmm_grid_ok;
static bmm_pt *bmm_sx_tmp;                   /* the radix sorts' other buffer (qsort would allocate in the game's heap) */
static uint32_t *bmm_cell_tmp;
static uint32_t bmm_cnt[2][65536];
static inline uint32_t bmm_fkey(float f) {    /* float -> uint32 in the same order (non-NaN) */
    uint32_t u; memcpy(&u, &f, 4);
    return (u & 0x80000000u) ? ~u : u | 0x80000000u;
}
/* stable LSD radix sorts, two passes of 16 bits: by x, the faces' order kept among equal keys */
static void bmm_sort_x(bmm_pt *a, bmm_pt *t, uint32_t n) {
    memset(bmm_cnt, 0, sizeof bmm_cnt);
    for (uint32_t k = 0; k < n; k++) { uint32_t key = bmm_fkey(a[k].x); bmm_cnt[0][key & 0xffff]++; bmm_cnt[1][key >> 16]++; }
    for (int p = 0; p < 2; p++) {
        uint32_t sum = 0;
        for (uint32_t d = 0; d < 65536; d++) { uint32_t c = bmm_cnt[p][d]; bmm_cnt[p][d] = sum; sum += c; }
        bmm_pt *src = p ? t : a, *dst = p ? a : t;
        for (uint32_t k = 0; k < n; k++) {
            uint32_t key = bmm_fkey(src[k].x), d = p ? key >> 16 : key & 0xffff;
            dst[bmm_cnt[p][d]++] = src[k];
        }
    }
}
static void bmm_sort_u(uint32_t *a, uint32_t *t, uint32_t n) {
    memset(bmm_cnt, 0, sizeof bmm_cnt);
    for (uint32_t k = 0; k < n; k++) { bmm_cnt[0][a[k] & 0xffff]++; bmm_cnt[1][a[k] >> 16]++; }
    for (int p = 0; p < 2; p++) {
        uint32_t sum = 0;
        for (uint32_t d = 0; d < 65536; d++) { uint32_t c = bmm_cnt[p][d]; bmm_cnt[p][d] = sum; sum += c; }
        uint32_t *src = p ? t : a, *dst = p ? a : t;
        for (uint32_t k = 0; k < n; k++) { uint32_t d = p ? src[k] >> 16 : src[k] & 0xffff; dst[bmm_cnt[p][d]++] = src[k]; }
    }
}
#ifdef __SWITCH__
static void *bmm_map(size_t bytes) { return malloc(bytes); }
static void bmm_unmap(void *p, size_t bytes) { (void)bytes; free(p); }
#else
static void *bmm_map(size_t bytes) {        /* outside the game's heap (the diff tester compares that) */
    void *p = mmap(NULL, bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    return p == MAP_FAILED ? NULL : p;
}
static void bmm_unmap(void *p, size_t bytes) { munmap(p, bytes); }
#endif
static inline int bmm_gcell(float v, float v0, float per) {
    float c = (v - v0) * per;
    if (!(c > 0)) return 0;            /* also NaN */
    if (c >= (float)(BMM_G - 1)) return BMM_G - 1;
    return (int)c;
}
static void bmm_grid_build(void) {      /* after bmm_sx is filled; the points of non-finite coordinates: no grid */
    bmm_grid_ok = 0;
    if (!bmm_nsx) return;
    float x0 = INFINITY, x1 = -INFINITY, y0 = INFINITY, y1 = -INFINITY;
    for (uint32_t k = 0; k < bmm_nsx; k++) {
        float x = bmm_sx[k].x, y = bmm_sx[k].y;
        if (!isfinite(x) || !isfinite(y)) return;
        if (x < x0) x0 = x;
        if (x > x1) x1 = x;
        if (y < y0) y0 = y;
        if (y > y1) y1 = y;
    }
    if (!bmm_gidx && !(bmm_gidx = bmm_map(bmm_cap * sizeof *bmm_gidx))) return;
    bmm_gx0 = x0; bmm_gy0 = y0;
    bmm_gsx = x1 > x0 ? (float)BMM_G / (x1 - x0) : 0;
    bmm_gsy = y1 > y0 ? (float)BMM_G / (y1 - y0) : 0;
    memset(bmm_gstart, 0, sizeof bmm_gstart);
    for (uint32_t k = 0; k < bmm_nsx; k++)
        bmm_gstart[bmm_gcell(bmm_sx[k].y, y0, bmm_gsy) * BMM_G + bmm_gcell(bmm_sx[k].x, x0, bmm_gsx) + 1]++;
    for (uint32_t b = 0; b < BMM_G * BMM_G; b++) bmm_gstart[b + 1] += bmm_gstart[b];
    static uint32_t fill[BMM_G * BMM_G];
    memcpy(fill, bmm_gstart, sizeof fill);
    for (uint32_t k = 0; k < bmm_nsx; k++)        /* positions in bmm_sx (any order: a box's faces get sorted) */
        bmm_gidx[fill[bmm_gcell(bmm_sx[k].y, y0, bmm_gsy) * BMM_G + bmm_gcell(bmm_sx[k].x, x0, bmm_gsx)]++] = k;
    bmm_grid_ok = 1;
}
static uint64_t bmm_slow(const uint8_t *fb, const uint8_t *vb, uint64_t n, uint64_t i,
                         float xlo, float xhi, float ylo, float yhi) {
    for (; i < n; i++) {
        int32_t vi; memcpy(&vi, fb + i * 144 + 4, 4);
        float x, y; memcpy(&x, vb + (int64_t)vi * 36, 4); memcpy(&y, vb + (int64_t)vi * 36 + 4, 4);
        if (x >= xlo && xhi > x && y >= ylo && yhi > y) break;
    }
    return i;
}
static uint64_t bmm_fast(const uint8_t *fb, const uint8_t *vb, uint64_t n, uint64_t i,
                         float xlo, float xhi, float ylo, float yhi);
uint64_t wn_bmm_next(const uint8_t *fb, const uint8_t *vb, uint64_t n, uint64_t i,
                     float xlo, float xhi, float ylo, float yhi) {
#ifndef __SWITCH__
    static int check = -1;
    if (check < 0) { const char *c = getenv("WN_BMM_CHECK"); check = c && *c == '1'; }
    if (check) {        /* host check: the index against the game's walk, every call */
        static unsigned long calls, bad;
        uint64_t a = bmm_fast(fb, vb, n, i, xlo, xhi, ylo, yhi), b = bmm_slow(fb, vb, n, i, xlo, xhi, ylo, yhi);
        calls++;
        if (a != b && ++bad <= 20)
            fprintf(stderr, "[bmm] call %lu: from %llu box %g..%g x %g..%g: index %llu, walk %llu\n", calls,
                    (unsigned long long)i, xlo, xhi, ylo, yhi, (unsigned long long)a, (unsigned long long)b);
        if (calls % 20000 == 0) fprintf(stderr, "[bmm] %lu calls, %lu differ\n", calls, bad);
        return b;
    }
#endif
    return bmm_fast(fb, vb, n, i, xlo, xhi, ylo, yhi);
}
static uint64_t bmm_fast(const uint8_t *fb, const uint8_t *vb, uint64_t n, uint64_t i,
                         float xlo, float xhi, float ylo, float yhi) {
    if (bmm_gen_seen != wn_bmm_gen || fb != bmm_fb || vb != bmm_vb || n != bmm_n) {
        if (n > 0xffffffffu) goto slow;
        if (n > bmm_cap) {
            size_t cap = n + n / 4 + 1024;
            if (bmm_sx) bmm_unmap(bmm_sx, bmm_cap * sizeof *bmm_sx);
            if (bmm_sx_tmp) bmm_unmap(bmm_sx_tmp, bmm_cap * sizeof *bmm_sx_tmp);
            if (bmm_cell) bmm_unmap(bmm_cell, bmm_cap * sizeof *bmm_cell);
            if (bmm_cell_tmp) bmm_unmap(bmm_cell_tmp, bmm_cap * sizeof *bmm_cell_tmp);
            if (bmm_gidx) { bmm_unmap(bmm_gidx, bmm_cap * sizeof *bmm_gidx); bmm_gidx = NULL; }
            bmm_sx = bmm_map(cap * sizeof *bmm_sx); bmm_sx_tmp = bmm_map(cap * sizeof *bmm_sx_tmp);
            bmm_cell = bmm_map(cap * sizeof *bmm_cell); bmm_cell_tmp = bmm_map(cap * sizeof *bmm_cell_tmp);
            bmm_cap = (bmm_sx && bmm_sx_tmp && bmm_cell && bmm_cell_tmp) ? cap : 0;
            if (!bmm_cap) { bmm_sx = bmm_sx_tmp = NULL; bmm_cell = bmm_cell_tmp = NULL; bmm_gen_seen = ~0u; goto slow; }
        }
        bmm_nsx = 0;
        for (uint64_t k = 0; k < n; k++) {
            int32_t vi; memcpy(&vi, fb + k * 144 + 4, 4);
            float x, y; memcpy(&x, vb + (int64_t)vi * 36, 4); memcpy(&y, vb + (int64_t)vi * 36 + 4, 4);
            if (x != x) continue;
            bmm_sx[bmm_nsx].x = x; bmm_sx[bmm_nsx].y = y; bmm_sx[bmm_nsx].i = (uint32_t)k; bmm_nsx++;
        }
        bmm_sort_x(bmm_sx, bmm_sx_tmp, bmm_nsx);
        bmm_grid_build();
        bmm_gen_seen = wn_bmm_gen; bmm_fb = fb; bmm_vb = vb; bmm_n = n; bmm_have_box = 0;
    }
    if ((!bmm_have_box || memcmp(bmm_box, (float[4]){xlo, xhi, ylo, yhi}, sizeof bmm_box)) && bmm_grid_ok &&
        isfinite(xlo) && isfinite(xhi) && isfinite(ylo) && isfinite(yhi)) {
        int bx0 = bmm_gcell(xlo, bmm_gx0, bmm_gsx) - 1, bx1 = bmm_gcell(xhi, bmm_gx0, bmm_gsx) + 1;
        int by0 = bmm_gcell(ylo, bmm_gy0, bmm_gsy) - 1, by1 = bmm_gcell(yhi, bmm_gy0, bmm_gsy) + 1;
        if (bx0 < 0) bx0 = 0;
        if (by0 < 0) by0 = 0;
        if (bx1 > BMM_G - 1) bx1 = BMM_G - 1;
        if (by1 > BMM_G - 1) by1 = BMM_G - 1;
        bmm_ncell = 0;
        for (int by = by0; by <= by1; by++)
            for (int bx = bx0; bx <= bx1; bx++) {
                uint32_t b = (uint32_t)(by * BMM_G + bx);
                for (uint32_t k = bmm_gstart[b]; k < bmm_gstart[b + 1]; k++) {
                    const bmm_pt *p = &bmm_sx[bmm_gidx[k]];
                    if (p->x >= xlo && xhi > p->x && p->y >= ylo && yhi > p->y) bmm_cell[bmm_ncell++] = p->i;
                }
            }
        bmm_sort_u(bmm_cell, bmm_cell_tmp, bmm_ncell);
        bmm_box[0] = xlo; bmm_box[1] = xhi; bmm_box[2] = ylo; bmm_box[3] = yhi; bmm_have_box = 1;
    }
    if (!bmm_have_box || memcmp(bmm_box, (float[4]){xlo, xhi, ylo, yhi}, sizeof bmm_box)) {
        uint32_t lo = 0, hi = bmm_nsx;             /* the first x >= xlo */
        while (lo < hi) { uint32_t m = lo + (hi - lo) / 2; if (bmm_sx[m].x >= xlo) hi = m; else lo = m + 1; }
        bmm_ncell = 0;
        for (uint32_t k = lo; k < bmm_nsx && xhi > bmm_sx[k].x; k++)
            if (bmm_sx[k].y >= ylo && yhi > bmm_sx[k].y) bmm_cell[bmm_ncell++] = bmm_sx[k].i;
        bmm_sort_u(bmm_cell, bmm_cell_tmp, bmm_ncell);
        bmm_box[0] = xlo; bmm_box[1] = xhi; bmm_box[2] = ylo; bmm_box[3] = yhi; bmm_have_box = 1;
    }
    {
        uint32_t lo = 0, hi = bmm_ncell;           /* the first face >= i */
        while (lo < hi) { uint32_t m = lo + (hi - lo) / 2; if (bmm_cell[m] >= i) hi = m; else lo = m + 1; }
        return lo < bmm_ncell ? bmm_cell[lo] : n;
    }
slow:
    return bmm_slow(fb, vb, n, i, xlo, xhi, ylo, yhi);
}

/* ---- the vector Perlin noise under rgl_turbulance / rgl_recursive_turbulance (0xe61f90; the flora of a scene's
 * terrain calls it ~1e5 times: 0.25 s of a town load on the Switch, 12-18). rdi: the point (3 floats), rsi: the
 * result (3 floats, the caller zeroed it), xmm0: the scale. The same float operations in the same order as the
 * game's code (x86 at 0xe61f90..0xe625bd): each result component is a sum, from 0, over the 8 corners of
 * (gradient component * offset) * ((weight a * weight b) * weight c); weights 1 - 3t^2 +/- 2t^3. */
#define NZ_PERM 0x19dc640ull                  /* uint8_t[256+] */
#define NZ_GRAD 0x19dba40ull                  /* float[3] per entry */
#define NZ_SEED 0x20c225cull                  /* rgl_perlin_seed */
static inline int32_t nz_cvtt(float f) {    /* cvttss2si: INT_MIN when out of range or NaN */
    return (f >= -2147483648.0f && f < 2147483648.0f) ? (int32_t)f : INT32_MIN;
}
static inline float nz_w0(float t) { float t2 = t * t, a = 1.0f - t2 * 3.0f, b = (t2 + t2) * t; return a + b; }
static inline float nz_w1(float t) { float t2 = t * t, a = 1.0f - t2 * 3.0f, b = (t2 + t2) * t; return a - b; }
static void noise3(uint64_t rdi, float *out, float s) {
    const uint8_t *P = (const uint8_t *)(uintptr_t)S(NZ_PERM);
    const float *G = (const float *)(uintptr_t)S(NZ_GRAD);
    int32_t seed; memcpy(&seed, (const void *)(uintptr_t)S(NZ_SEED), 4);
    float p[3], o[3] = {0.0f, 0.0f, 0.0f};
    memcpy(p, (const void *)(uintptr_t)rdi, 12);
    float vx = (p[0] + 1.0f) / s, vy = (p[1] + 1.0f) / s, vz = (1.0f + p[2]) / s;
    int32_t ix = nz_cvtt(floorf(vx)), iy = nz_cvtt(floorf(vy)), iz = nz_cvtt(floorf(vz));
    float fx = vx - (float)ix, fy = vy - (float)iy, fz = vz - (float)iz;
    float fx1 = fx - 1.0f, fy1 = fy - 1.0f, fz1 = fz - 1.0f;
    float wx0 = nz_w0(fx), wy0 = nz_w0(fy), wz0 = nz_w0(fz);
    float wx1 = nz_w1(fx1), wy1 = nz_w1(fy1), wz1 = nz_w1(fz1);
    uint32_t a = P[ix & 0xff], b = P[(uint32_t)(ix + 1) & 0xff];
    uint32_t aa = P[(uint32_t)(iy + a) & 0xff], ab = P[(uint32_t)(iy + 1 + a) & 0xff];
    uint32_t ba = P[(uint32_t)(iy + b) & 0xff], bb = P[(uint32_t)(iy + 1 + b) & 0xff];
    uint32_t z0 = (uint32_t)iz & 0xff, z1 = (uint32_t)(iz + 1) & 0xff;
    /* corners in the game's order: 000 001 010 011 100 101 110 111 (x y z bits) */
    const uint32_t base[8] = {aa + z0, aa + z1, ab + z0, ab + z1, ba + z0, ba + z1, bb + z0, bb + z1};
    const float wxy[4] = {wx0 * wy0, wx0 * wy1, wy0 * wx1, wx1 * wy1};
    for (int c = 0; c < 8; c++) {
        const float *g = G + 3 * P[(base[c] + (uint32_t)seed) & 0xff];
        float w = (c & 1) ? wxy[c >> 1] * wz1 : wz0 * wxy[c >> 1];
        float dx = (c & 4) ? fx1 : fx, dy = (c & 2) ? fy1 : fy, dz = (c & 1) ? fz1 : fz;
        o[0] = o[0] + (g[0] * dx) * w;
        o[1] = o[1] + (g[1] * dy) * w;
        o[2] = o[2] + (g[2] * dz) * w;
    }
    memcpy(out, o, 12);
}
/* lifter/emit.py BLOCK_PREFIX 0xe61f90: 1 = done here (the lifted body is skipped). WN_NOISE_CHECK=1 (host): the
 * lifted body is also run, on a buffer of ours, and the two compared bit for bit on every call */
int wn_noise_native(uint64_t rdi, uint64_t rsi, float s, uint64_t rsp) {
#ifndef __SWITCH__
    static int check = -1;
    static __thread int inside;
    if (check < 0) { const char *c = getenv("WN_NOISE_CHECK"); check = c && *c == '1'; }
    if (check) {
        if (inside) return 0;
        static unsigned long calls, bad;
        float a[3] = {0.0f, 0.0f, 0.0f}, b[3];
        inside = 1;
        f_e61f90(rdi, (uint64_t)(uintptr_t)a, rsp, (v4f){s});
        inside = 0;
        noise3(rdi, b, s);
        calls++;
        if (memcmp(a, b, 12) && ++bad <= 20) {
            const float *p = (const float *)(uintptr_t)rdi;
            fprintf(stderr, "[noise] call %lu: p %a %a %a s %a: game %a %a %a, native %a %a %a\n", calls, p[0], p[1], p[2], s,
                    a[0], a[1], a[2], b[0], b[1], b[2]);
        }
        if (calls % 100000 == 0) fprintf(stderr, "[noise] %lu calls, %lu differ\n", calls, bad);
    }
#endif
    (void)rsp;
    noise3(rdi, (float *)(uintptr_t)rsi, s);
    return 1;
}
size_t wn_bmm_mem(void) { return bmm_cap * (2 * sizeof(bmm_pt) + 2 * sizeof(uint32_t)); }    /* the tour's memory lines */
