/* host test of the deko3d layer's free-list allocator (span_alloc/span_free copied from wn_dkgl.c):
 * random alloc/free against a byte map, ASan + UBSan. cc -fsanitize=address,undefined span_test.c */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
typedef struct { uint32_t off, size; } span;
typedef struct heap { uint32_t size; span *fr; int nfr, cap; } heap;
static int span_alloc(heap *h, uint32_t size, uint32_t align, uint32_t *off) {
    for (int i = 0; i < h->nfr; i++) {
        uint32_t a = (h->fr[i].off + align - 1) & ~(align - 1), pad = a - h->fr[i].off;
        if (h->fr[i].size < pad + size) continue;
        span s = h->fr[i];
        /* the head padding stays free, the tail too */
        if (pad && s.size - pad - size) {
            if (h->nfr == h->cap) { h->cap *= 2; h->fr = realloc(h->fr, sizeof(span) * (size_t)h->cap); }
            memmove(&h->fr[i + 2], &h->fr[i + 1], sizeof(span) * (size_t)(h->nfr - i - 1));
            h->fr[i] = (span){s.off, pad};
            h->fr[i + 1] = (span){a + size, s.size - pad - size};
            h->nfr++;
        } else if (pad) h->fr[i] = (span){s.off, pad};
        else if (s.size - size) h->fr[i] = (span){a + size, s.size - size};
        else { memmove(&h->fr[i], &h->fr[i + 1], sizeof(span) * (size_t)(h->nfr - i - 1)); h->nfr--; }
        *off = a;
        return 1;
    }
    return 0;
}
static void span_free(heap *h, uint32_t off, uint32_t size) {
    int i = 0;
    while (i < h->nfr && h->fr[i].off < off) i++;
    if (h->nfr == h->cap) { h->cap *= 2; h->fr = realloc(h->fr, sizeof(span) * (size_t)h->cap); }
    memmove(&h->fr[i + 1], &h->fr[i], sizeof(span) * (size_t)(h->nfr - i));
    h->fr[i] = (span){off, size};
    h->nfr++;
    if (i + 1 < h->nfr && h->fr[i].off + h->fr[i].size == h->fr[i + 1].off) {
        h->fr[i].size += h->fr[i + 1].size;
        memmove(&h->fr[i + 1], &h->fr[i + 2], sizeof(span) * (size_t)(h->nfr - i - 2));
        h->nfr--;
    }
    if (i > 0 && h->fr[i - 1].off + h->fr[i - 1].size == h->fr[i].off) {
        h->fr[i - 1].size += h->fr[i].size;
        memmove(&h->fr[i], &h->fr[i + 1], sizeof(span) * (size_t)(h->nfr - i - 1));
        h->nfr--;
    }
}


int main(void) {
    heap h = {1u << 24, malloc(sizeof(span) * 64), 1, 64};
    h.fr[0] = (span){0, h.size};
    static uint8_t owner[1 << 24];
    struct { uint32_t off, size; int live; } a[4000] = {0};
    srand(1);
    for (int it = 0; it < 2000000; it++) {
        int i = rand() % 4000;
        if (a[i].live) {
            for (uint32_t k = 0; k < a[i].size; k++) { if (owner[a[i].off + k] != 1) { printf("corrupt\n"); return 1; } owner[a[i].off + k] = 0; }
            span_free(&h, a[i].off, a[i].size); a[i].live = 0;
        } else {
            uint32_t sz = 1 + rand() % 20000, al = 1u << (rand() % 10), off;
            if (span_alloc(&h, sz, al, &off)) {
                if (off % al || off + sz > h.size) { printf("bad alloc\n"); return 1; }
                for (uint32_t k = 0; k < sz; k++) { if (owner[off + k]) { printf("overlap at it %d\n", it); return 1; } owner[off + k] = 1; }
                a[i].off = off; a[i].size = sz; a[i].live = 1;
            }
        }
        /* the free list must be sorted, disjoint and coalesced */
        if (it % 1000 == 0) for (int k = 1; k < h.nfr; k++) if (h.fr[k - 1].off + h.fr[k - 1].size >= h.fr[k].off) { printf("free list broken\n"); return 1; }
    }
    printf("ok, %d free spans\n", h.nfr);
    return 0;
}
