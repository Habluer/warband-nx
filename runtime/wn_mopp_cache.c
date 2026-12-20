/* A cache of compiled Havok MOPP code (collision trees of scene meshes).
 *
 * loadMOPP (0xe5c0e0) builds an hkpSimpleMeshShape from the scene's collision mesh and calls
 * hkpMoppUtility::buildCode (0x120cc00), the only caller. The compile is a pure function of the
 * shape's vertices and triangles and of the compiler input, and it costs 0.5 s of a battle load and
 * 1 s of a town load on the Switch (rc12 tour, 12-18). The result is an hkpMoppCode: 16 bytes of
 * CodeInfo, a byte array and a build type. We key it on a hash of everything the compile reads and
 * keep the result in a file; on a hit we build the hkpMoppCode the way hkpMoppCompiler::compile
 * (0x12c8420..) does: 0x40 bytes from the thread's Havok heap, then the data array reserved with
 * hkContainerHeapAllocator.
 *
 * Storage: one file, <dir>/cache.bin, read into memory at the first compile.
 * Directory: WN_MOPP_DIR (host; unset = off), sdmc:/switch/warband/mopp/ (Switch).
 * WN_MOPP_VERIFY=1, or a file <dir>/verify holding N: compile anyway on the first N hits and compare
 * byte for byte (the check of a cache made elsewhere).
 * WN_MOPP_OFF=1: off. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <sys/stat.h>
#include <time.h>
#include <pthread.h>
#include <unistd.h>
#include "wn_decls.h"
#include "wn_host.h"

wn_ret_rax_rdx __real_f_120cc00(uint64_t rdi, uint64_t rsi, uint64_t rdx, uint64_t r8, uint64_t rsp);

#define SIMPLE_MESH_VT 0x19c2120ull       /* _ZTV18hkpSimpleMeshShape; the container sits at shape+0x18 */
#define MOPP_CODE_VT   0x19ce360ull       /* _ZTV11hkpMoppCode */
#define CONTAINER_ALLOC 0x44e0b10ull      /* hkContainerHeapAllocator::s_alloc */
#define MEM_ROUTER_TLS  0x19daf48ull      /* hkMemoryRouter::s_memoryRouter (TLS offset) */

typedef struct {
    char magic[4];                       /* "WNMC" */
    uint32_t version, nverts, ntris;
    uint64_t h[2];
    uint8_t info[16];                    /* hkpMoppCode::m_info */
    uint32_t size;                       /* m_data.m_size */
    uint8_t build_type, pad[3];
} mc_head;

static int st = -1;                      /* -1 unknown, 0 off, 1 on */
static int verify;                       /* hits still to verify (compile and compare) */
static char dir[256];
static unsigned hits, misses, bad;

static void init(void) {
    const char *off = getenv("WN_MOPP_OFF");
    if (off && *off == '1') { st = 0; return; }
#ifdef __SWITCH__
    snprintf(dir, sizeof dir, "sdmc:/switch/warband/mopp/");
#else
    const char *d = getenv("WN_MOPP_DIR");
    if (!d || !*d) { st = 0; return; }
    snprintf(dir, sizeof dir, "%s/", d);
#endif
    mkdir(dir, 0777);
    const char *v = getenv("WN_MOPP_VERIFY");
    verify = v && *v == '1' ? 1 << 30 : 0;
    {   /* flag files in the cache directory (the Switch has no environment): "off", "verify" */
        char p[300]; struct stat sb;
        snprintf(p, sizeof p, "%soff", dir);
        if (!stat(p, &sb)) { st = 0; fprintf(stderr, "[mopp] cache off (%s)\n", p); return; }
        snprintf(p, sizeof p, "%sverify", dir);
        FILE *vf = fopen(p, "r");
        if (vf) { int n = 0; verify = fscanf(vf, "%d", &n) == 1 && n > 0 ? n : 1 << 30; fclose(vf); }
    }
    fprintf(stderr, "[mopp] cache in %s, verify the first %d hits\n", dir, verify);
    st = 1;
}

static inline uint64_t mix(uint64_t h, uint64_t v) {
    h ^= v * 0x9e3779b97f4a7c15ull;
    h = (h << 27 | h >> 37) * 0xff51afd7ed558ccdull;
    return h ^ (h >> 31);
}
static void hash_words(uint64_t h[2], const uint32_t *p, size_t n, size_t stride, size_t take) {
    /* take the first `take` 32-bit words of every `stride`-word record */
    for (size_t i = 0; i < n; i++, p += stride)
        for (size_t k = 0; k < take; k++) {
            h[0] = mix(h[0], p[k]);
            h[1] = mix(h[1] + 0x632be59bd9b4e019ull, p[k] ^ (uint32_t)i);
        }
}

static double now_ms(void) {
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1e3 + ts.tv_nsec / 1e6;
}

static uint64_t make_code(const mc_head *hd, const uint8_t *data, uint64_t rsp) {
    /* hkpMoppCompiler::compile 0x12c841c..0x12c848e + 0x12c86d3 (the data array) */
    uint64_t router = LD64(LD64(wn_tp()) + LD64(S(MEM_ROUTER_TLS)));
    uint64_t heap = LD64(router + 0x58);
    wn_uret r = wn_ucall(LD64(LD64(heap) + 0x10))(heap, 0x40, 0, 0, 0, 0, rsp - 0x100, 0,
        (v4f){0}, (v4f){0}, (v4f){0}, (v4f){0}, (v4f){0}, (v4f){0}, (v4f){0}, (v4f){0});
    uint64_t o = r.rax;
    if (!o) return 0;
    ST64(o, S(MOPP_CODE_VT) + 0x10);
    ST32(o + 0x8, 0xffff0001u);
    memcpy((void *)(uintptr_t)(o + 0x10), hd->info, 16);
    ST64(o + 0x20, 0); ST32(o + 0x28, 0); ST32(o + 0x2c, 0x80000000u);
    ST8(o + 0x30, hd->build_type);
    if (hd->size) {
        f_10f2d60(S(CONTAINER_ALLOC), o + 0x20, hd->size, 1, 0, 0, rsp - 0x100);
        memcpy((void *)(uintptr_t)LD64(o + 0x20), data, hd->size);
        ST32(o + 0x28, hd->size);
    }
    return o;
}

/* all entries live in one file, dir/cache.bin, records of mc_head + data appended one after another; it is
 * read once into memory (an SD card open costs ~2 ms, and the same mesh is compiled many times per load) */
typedef struct { mc_head h; uint8_t *data; uint32_t off; uint8_t used, lazy; } entry;     /* lazy: data in all.bin at off */
static entry *tab; static unsigned tab_n, tab_cap;      /* open addressing on h[0], tab_cap a power of two */
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static char file[300];

static entry *find(const uint64_t h[2]) {
    if (!tab_cap) return NULL;
    for (unsigned i = (unsigned)h[0] & (tab_cap - 1);; i = (i + 1) & (tab_cap - 1)) {
        if (!tab[i].used) return NULL;
        if (tab[i].h.h[0] == h[0] && tab[i].h.h[1] == h[1]) return &tab[i];
    }
}
static void add_e(const entry *e) {
    if ((tab_n + 1) * 2 > tab_cap) {
        unsigned nc = tab_cap ? tab_cap * 2 : 1024;
        entry *nt = calloc(nc, sizeof *nt), *ot = tab; unsigned oc = tab_cap;
        if (!nt) return;
        tab = nt; tab_cap = nc; tab_n = 0;
        for (unsigned i = 0; i < oc; i++) if (ot[i].used) add_e(&ot[i]);
        free(ot);
    }
    unsigned i = (unsigned)e->h.h[0] & (tab_cap - 1);
    while (tab[i].used) i = (i + 1) & (tab_cap - 1);
    tab[i] = *e; tab[i].used = 1; tab_n++;
}
static void add(const mc_head *hd, uint8_t *data) { entry e = {*hd, data, 0, 1, 0}; add_e(&e); }

/* the cache made on the server for every fixed scene (tools/mopp_index.py from a crawl, 12-18): all.idx (the heads
 * and offsets, read at the start) and all.bin (the code bytes, read in 1 MB windows when hit: a scene's entries
 * lie together, in the order its load asks for them) */
static FILE *all_f;
static struct { uint8_t *mem; uint32_t off, len; uint64_t used; } aw[4];
static uint64_t aw_clock;
static uint8_t *big;                       /* an entry bigger than a window */
static unsigned all_reads;
static void load_all(void) {
    char p[300]; snprintf(p, sizeof p, "%sall.idx", dir);
    double t0 = now_ms();
    FILE *f = fopen(p, "rb");
    if (!f) return;
    struct { char magic[4]; uint32_t n; } ih;
    unsigned n = 0;
    if (fread(&ih, sizeof ih, 1, f) == 1 && !memcmp(ih.magic, "WNMI", 4)) {
        struct { mc_head h; uint32_t off, pad; } r;
        while (n < ih.n && fread(&r, sizeof r, 1, f) == 1) {
            if (!find(r.h.h)) { entry e = {r.h, NULL, r.off, 1, 1}; add_e(&e); }
            n++;
        }
    }
    fclose(f);
    snprintf(p, sizeof p, "%sall.bin", dir);
    all_f = n ? fopen(p, "rb") : NULL;
    if (all_f) setvbuf(all_f, NULL, _IONBF, 0);
    fprintf(stderr, "[mopp] %u server-made entries indexed from all.idx in %.1f ms%s\n", n, now_ms() - t0,
            n && !all_f ? " (no all.bin: not used)" : "");
}
#define AWSZ (1u << 20)
static const uint8_t *lazy_data(const entry *e) {      /* under mu; valid until the next call */
    uint32_t off = e->off, n = e->h.size;
    for (int i = 0; i < 4; i++)
        if (aw[i].mem && off >= aw[i].off && (uint64_t)off + n <= (uint64_t)aw[i].off + aw[i].len) {
            aw[i].used = ++aw_clock; return aw[i].mem + (off - aw[i].off);
        }
    if (!all_f) return NULL;
    all_reads++;
    if (n > AWSZ) {
        free(big); big = malloc(n);
        if (!big || fseek(all_f, off, SEEK_SET) || fread(big, 1, n, all_f) != n) return NULL;
        return big;
    }
    int w = 0;
    for (int i = 1; i < 4; i++) if (aw[i].used < aw[w].used) w = i;
    if (!aw[w].mem && !(aw[w].mem = malloc(AWSZ))) return NULL;
    aw[w].len = 0;
    if (fseek(all_f, off, SEEK_SET)) return NULL;
    size_t k = fread(aw[w].mem, 1, AWSZ, all_f);
    if (k < n) return NULL;
    aw[w].off = off; aw[w].len = (uint32_t)k; aw[w].used = ++aw_clock;
    return aw[w].mem;
}
static void load_file(void) {
    snprintf(file, sizeof file, "%scache.bin", dir);
    double t0 = now_ms();
    FILE *f = fopen(file, "rb");
    if (!f) { fprintf(stderr, "[mopp] no %s yet\n", file); return; }
    long good = 0; unsigned n = 0; mc_head hd;
    while (fread(&hd, sizeof hd, 1, f) == 1) {
        if (memcmp(hd.magic, "WNMC", 4) || hd.version != 1 || hd.size >= (64u << 20)) break;
        uint8_t *d = malloc(hd.size + 1);
        if (!d || fread(d, 1, hd.size, f) != hd.size) { free(d); break; }
        if (!find(hd.h)) add(&hd, d); else free(d);
        good = ftell(f); n++;
    }
    int trailing = !feof(f) || ftell(f) != good;
    fclose(f);
    if (trailing) {     /* a record cut short (the game was closed while writing): keep the good part */
        if (truncate(file, good)) fprintf(stderr, "[mopp] could not cut %s at %ld\n", file, good);
    }
    fprintf(stderr, "[mopp] %u entries (%ld bytes) read from %s in %.1f ms%s\n", n, good, file, now_ms() - t0,
            trailing ? ", a cut record dropped" : "");
}

/* new entries go to cache.bin from a thread of its own, in one append once no new one came for 2 s (after the
 * load): no card writes inside the game's frames. A cut record (the console switched off while writing) is dropped
 * and cut off at the next start (load_file). */
typedef struct { mc_head h; const uint8_t *d; } qrec;
static qrec *wq; static unsigned wq_n, wq_cap;
static pthread_cond_t wq_cv = PTHREAD_COND_INITIALIZER;
static double wq_last;
static int wq_thread;
static void *writer(void *p) {
    (void)p;
    pthread_mutex_lock(&mu);
    for (;;) {
        while (!wq_n) pthread_cond_wait(&wq_cv, &mu);
        double wait = wq_last + 2000.0 - now_ms();
        if (wait > 0) {
            pthread_mutex_unlock(&mu);
            struct timespec ts = {(time_t)(wait / 1000), (long)((wait - (long)(wait / 1000) * 1000) * 1e6)};
            nanosleep(&ts, NULL);
            pthread_mutex_lock(&mu);
            continue;
        }
        qrec *q = wq; unsigned n = wq_n;
        wq = NULL; wq_n = wq_cap = 0;
        pthread_mutex_unlock(&mu);
        double t0 = now_ms(); size_t bytes = 0;
        FILE *w = fopen(file, "ab");
        if (w) {
            for (unsigned i = 0; i < n; i++) {
                fwrite(&q[i].h, sizeof q[i].h, 1, w);
                if (q[i].h.size) fwrite(q[i].d, 1, q[i].h.size, w);
                bytes += sizeof q[i].h + q[i].h.size;
            }
            fclose(w);
        }
        fprintf(stderr, "[mopp] wrote %u new entries (%zu bytes) to %s in %.1f ms (writer thread)\n", n, bytes, file, now_ms() - t0);
        free(q);
        pthread_mutex_lock(&mu);
    }
    return NULL;
}
static void queue_write(const mc_head *h, const uint8_t *d) {     /* under mu */
    if (!wq_thread) {
        pthread_t t;
        wq_thread = pthread_create(&t, NULL, writer, NULL) == 0 ? 1 : -1;
        if (wq_thread > 0) pthread_detach(t);
    }
    if (wq_thread < 0) {        /* no thread: write now */
        FILE *w = fopen(file, "ab");
        if (w) { fwrite(h, sizeof *h, 1, w); if (h->size) fwrite(d, 1, h->size, w); fclose(w); }
        return;
    }
    if (wq_n == wq_cap) {
        unsigned nc = wq_cap ? wq_cap * 2 : 64;
        qrec *nq = realloc(wq, nc * sizeof *nq);
        if (!nq) return;
        wq = nq; wq_cap = nc;
    }
    wq[wq_n].h = *h; wq[wq_n].d = d; wq_n++;
    wq_last = now_ms();
    pthread_cond_signal(&wq_cv);
}

wn_ret_rax_rdx __wrap_f_120cc00(uint64_t rdi, uint64_t rsi, uint64_t rdx, uint64_t r8, uint64_t rsp) {
    if (st < 0) { pthread_mutex_lock(&mu); if (st < 0) { init(); if (st) { load_file(); load_all(); } } pthread_mutex_unlock(&mu); }
    uint64_t shape = rdi - 0x18;
    if (!st || rdx || LD64(shape) != S(SIMPLE_MESH_VT) + 0x10 || LD32(shape + 0x50))    /* +0x50: material indices */
        return __real_f_120cc00(rdi, rsi, rdx, r8, rsp);
    double t0 = now_ms();
    mc_head hd = {{'W', 'N', 'M', 'C'}, 1, LD32(shape + 0x30), LD32(shape + 0x40), {0x243f6a8885a308d3ull, 0x13198a2e03707344ull}};
    hash_words(hd.h, (const uint32_t *)(uintptr_t)LD64(shape + 0x28), hd.nverts, 4, 3);   /* x y z of each vertex */
    hash_words(hd.h, (const uint32_t *)(uintptr_t)LD64(shape + 0x38), hd.ntris, 4, 3);    /* a b c of each triangle */
    hash_words(hd.h, (const uint32_t *)(uintptr_t)(shape + 0x58), 1, 1, 2);              /* radius, type byte */
    hash_words(hd.h, (const uint32_t *)(uintptr_t)rsi, 1, 8, 8);                         /* compiler input 0x00..0x20 */
    { uint8_t b = LD8(rsi + 0x20); hd.h[0] = mix(hd.h[0], b); }

    pthread_mutex_lock(&mu);      /* held while the bytes are used: a server-made entry's point into a window */
    entry *e = find(hd.h);
    mc_head fh; const uint8_t *data = NULL;
    if (e && e->h.nverts == hd.nverts && e->h.ntris == hd.ntris) { fh = e->h; data = e->lazy ? lazy_data(e) : e->data; }
    if (data) {
        if (verify > 0) {
            verify--;
            wn_ret_rax_rdx r = __real_f_120cc00(rdi, rsi, rdx, r8, rsp);
            uint64_t o = r.rax;
            int same = o && LD32(o + 0x28) == fh.size && LD8(o + 0x30) == fh.build_type &&
                !memcmp((void *)(uintptr_t)(o + 0x10), fh.info, 16) &&
                !memcmp((void *)(uintptr_t)LD64(o + 0x20), data, fh.size);
            if (same) hits++; else bad++;
            pthread_mutex_unlock(&mu);
            fprintf(stderr, "[mopp] verify %016llx: %u verts, %u tris, %u bytes: %s (same %u, different %u)\n",
                    (unsigned long long)hd.h[0], hd.nverts, hd.ntris, fh.size, same ? "same" : "DIFFERENT", hits, bad);
            return r;
        }
        uint64_t o = make_code(&fh, data, rsp);
        pthread_mutex_unlock(&mu);
        if (o) {
            hits++;
            if (hits % 50 == 1) fprintf(stderr, "[mopp] hit: %u verts, %u tris, %u bytes in %.2f ms (hits %u, misses %u, all.bin reads %u)\n",
                                        hd.nverts, hd.ntris, fh.size, now_ms() - t0, hits, misses, all_reads);
            wn_ret_rax_rdx r = {o, 0};
            return r;
        }
    } else pthread_mutex_unlock(&mu);

    wn_ret_rax_rdx r = __real_f_120cc00(rdi, rsi, rdx, r8, rsp);
    uint64_t o = r.rax;
    misses++;
    double t1 = now_ms();
    if (o) {
        memcpy(hd.info, (void *)(uintptr_t)(o + 0x10), 16);
        hd.size = LD32(o + 0x28);
        hd.build_type = LD8(o + 0x30);
        uint8_t *d = malloc(hd.size + 1);
        if (d) {
            if (hd.size) memcpy(d, (void *)(uintptr_t)LD64(o + 0x20), hd.size);
            pthread_mutex_lock(&mu);
            if (!find(hd.h)) {
                add(&hd, d);
                queue_write(&hd, d);        /* written by the writer thread, 2 s after the last new one */
            } else free(d);
            pthread_mutex_unlock(&mu);
        }
    }
    if (misses % 20 == 1) fprintf(stderr, "[mopp] miss: %u verts, %u tris, %u bytes, compile %.1f ms, store %.1f ms (hits %u, misses %u)\n",
            hd.nverts, hd.ntris, hd.size, t1 - t0, now_ms() - t1, hits, misses);
    return r;
}

/* bytes this cache holds (the tour's memory lines) */
size_t wn_mopp_mem(void) {
    size_t b = (size_t)tab_cap * sizeof(entry) + (size_t)wq_cap * sizeof(qrec);
    for (unsigned i = 0; i < tab_cap; i++) if (tab[i].used && !tab[i].lazy && tab[i].data) b += tab[i].h.size + 1;
    for (int i = 0; i < 4; i++) if (aw[i].mem) b += AWSZ;
    return b;
}
