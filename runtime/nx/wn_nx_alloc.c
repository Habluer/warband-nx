/* Small allocations (<= 512 bytes) from size classes with per-thread caches (FASTALLOC=1, 12-18).
 *
 * newlib's malloc takes one recursive lock per call and walks its bins: the save load spent 0.5 s of a 0.74 s frame
 * in operator new / delete (malloc, free, memalign and that lock; rc12 console profile). Here a small block comes from
 * the calling thread's cache of its size class (no lock), the cache refills from / flushes to the class's list (one
 * lock per 16 blocks), and the list grows by 1 MB chunks taken from newlib (memalign 1 MB), each chunk one class.
 * Bigger blocks, and alignments above 16, stay with newlib. A pointer is ours when its 1 MB chunk is in the chunk
 * map (two levels, by address bits 20..47); free / realloc / usable_size of anything else go to newlib as before.
 * Chunks are never given back. Off until wnx_alloc_setup() (main, after the card is mounted); the file
 * sdmc:/switch/warband/malloc_newlib keeps it off (newlib for everything, as before). */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <sys/stat.h>
#include <pthread.h>

struct _reent;
void *__real__malloc_r(struct _reent *r, size_t n);
void *__real__memalign_r(struct _reent *r, size_t al, size_t n);
void __real__free_r(struct _reent *r, void *p);

#define CHUNK_SHIFT 20
#define CHUNK (1u << CHUNK_SHIFT)
#define NCLASS 20
#define SMALL_MAX 512
#define TCACHE 32               /* blocks per class in a thread's cache */
#define BATCH 16                /* moved between a thread's cache and the class's list at a time */

static const uint16_t class_size[NCLASS] = {16, 32, 48, 64, 80, 96, 112, 128, 144, 160, 176, 192, 208, 224, 240, 256,
                                            320, 384, 448, 512};
static inline int size_class(size_t n) {
    if (n <= 256) return n ? (int)((n - 1) >> 4) : 0;
    return 16 + (int)((n - 257) >> 6);
}

/* chunk map: top level by address bits 32..47, second level by bits 20..31 (4096 entries: class + 1, 0 = not ours) */
static uint8_t *chunk_map[1 << 16];
static inline int chunk_class_of(const void *p) {
    uintptr_t a = (uintptr_t)p;
    if (a >> 48) return -1;
    const uint8_t *l2 = __atomic_load_n(&chunk_map[a >> 32], __ATOMIC_ACQUIRE);
    if (!l2) return -1;
    return (int)l2[(a >> CHUNK_SHIFT) & 0xfff] - 1;
}

typedef struct blk { struct blk *next; } blk;
static struct {
    pthread_mutex_t mu;
    blk *free;                  /* the class's list */
    uint8_t *bump, *end;        /* the rest of its newest chunk */
} cls[NCLASS];
static __thread blk *tc[NCLASS];
static __thread uint32_t tc_n[NCLASS];

int wnx_alloc_on;
uint64_t wnx_alloc_chunks, wnx_alloc_refills;
static pthread_mutex_t map_mu = PTHREAD_MUTEX_INITIALIZER;

void wnx_alloc_setup(void) {
    for (int i = 0; i < NCLASS; i++) pthread_mutex_init(&cls[i].mu, NULL);
    struct stat st;
    int off = !stat("sdmc:/switch/warband/malloc_newlib", &st);
    fprintf(stderr, "[wn] small allocations: %s\n", off ? "newlib (malloc_newlib)" : "size classes, per-thread caches (wn_nx_alloc.c)");
    __atomic_store_n(&wnx_alloc_on, !off, __ATOMIC_RELEASE);
}

static int new_chunk(struct _reent *r, int c) {      /* under cls[c].mu */
    uint8_t *m = __real__memalign_r(r, CHUNK, CHUNK);
    if (!m) return 0;
    uintptr_t a = (uintptr_t)m;
    pthread_mutex_lock(&map_mu);
    uint8_t *l2 = chunk_map[a >> 32];
    if (!l2) {
        l2 = __real__malloc_r(r, 4096);
        if (!l2) { pthread_mutex_unlock(&map_mu); __real__free_r(r, m); return 0; }
        memset(l2, 0, 4096);
        __atomic_store_n(&chunk_map[a >> 32], l2, __ATOMIC_RELEASE);
    }
    l2[(a >> CHUNK_SHIFT) & 0xfff] = (uint8_t)(c + 1);
    pthread_mutex_unlock(&map_mu);
    cls[c].bump = m; cls[c].end = m + CHUNK;
    __atomic_fetch_add(&wnx_alloc_chunks, 1, __ATOMIC_RELAXED);
    return 1;
}

static void *refill(struct _reent *r, int c) {      /* the thread's cache is empty: BATCH blocks from the class */
    size_t sz = class_size[c];
    pthread_mutex_lock(&cls[c].mu);
    __atomic_fetch_add(&wnx_alloc_refills, 1, __ATOMIC_RELAXED);
    for (int k = 0; k < BATCH; k++) {
        blk *b = cls[c].free;
        if (b) cls[c].free = b->next;
        else {
            if (cls[c].bump + sz > cls[c].end && !new_chunk(r, c)) break;
            b = (blk *)cls[c].bump; cls[c].bump += sz;
        }
        b->next = tc[c]; tc[c] = b; tc_n[c]++;
    }
    pthread_mutex_unlock(&cls[c].mu);
    blk *b = tc[c];
    if (b) { tc[c] = b->next; tc_n[c]--; }
    return b;
}

/* NULL: not handled here (newlib) */
void *wnx_alloc_small(struct _reent *r, size_t n) {
    if (n > SMALL_MAX || !__atomic_load_n(&wnx_alloc_on, __ATOMIC_RELAXED)) return NULL;
    int c = size_class(n);
    blk *b = tc[c];
    if (b) { tc[c] = b->next; tc_n[c]--; return b; }
    return refill(r, c);
}

/* 1: p was ours and is freed */
int wnx_alloc_free(void *p) {
    int c = chunk_class_of(p);
    if (c < 0) return 0;
    blk *b = p;
    b->next = tc[c]; tc[c] = b;
    if (++tc_n[c] > TCACHE) {      /* give BATCH back to the class */
        blk *head = tc[c], *t = head;
        for (int k = 1; k < BATCH; k++) t = t->next;
        tc[c] = t->next; tc_n[c] -= BATCH;
        pthread_mutex_lock(&cls[c].mu);
        t->next = cls[c].free; cls[c].free = head;
        pthread_mutex_unlock(&cls[c].mu);
    }
    return 1;
}

/* the usable size of a block of ours, 0 when not ours */
size_t wnx_alloc_size(const void *p) {
    int c = chunk_class_of(p);
    return c < 0 ? 0 : class_size[c];
}
