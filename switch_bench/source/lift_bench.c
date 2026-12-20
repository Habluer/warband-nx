// Runs the lifted Warband function on the memory image captured from the game on x86:
// verifies the result bit-for-bit against the original x86 run and times it.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <switch.h>
#include "lift_cpu.h"
#include "bench.h"
#include "lift_bench.h"

void O_e1a930(cpu_t *c);
int64_t lift_K, lift_static_delta;
#define STATIC_HI 0x4900000ull

void lift_abort(const char *why) {
    bench_log("lift_abort: %s", why);
    fatalThrow(MAKERESULT(Module_HomebrewAbi, 99));
}

typedef struct { uint64_t page; uint8_t data[4096]; } dpage;

static void *read_file(const char *p, size_t *sz) {
    FILE *f = fopen(p, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); *sz = ftell(f); rewind(f);
    void *b = malloc(*sz);
    fread(b, 1, *sz, f); fclose(f);
    return b;
}

#define GSTACK_PAGES 16

void lift_bench_run(lift_result *r) {
    memset(r, 0, sizeof *r);
    size_t isz, esz;
    uint8_t *img = read_file("romfs:/lift/sfd_image.bin", &isz);
    uint8_t *exp = read_file("romfs:/lift/sfd_expected.bin", &esz);
    if (!img || !exp) { snprintf(r->info, sizeof r->info, "romfs image missing"); return; }
    uint32_t cnt; uint64_t this_ptr;
    memcpy(&cnt, img + 4, 4); memcpy(&this_ptr, img + 8, 8);
    // static data (.rodata/.data, below STATIC_HI) is relocated next to the heap, as a real port would do
    uint64_t *gaddr = malloc(cnt * 8);
    uint64_t hmin = ~0ull, smin = ~0ull;
    for (uint32_t i = 0; i < cnt; i++) {
        memcpy(&gaddr[i], img + 16 + i * 4104ull, 8);
        if (gaddr[i] < STATIC_HI) { if (gaddr[i] < smin) smin = gaddr[i]; }
        else if (gaddr[i] < hmin) hmin = gaddr[i];
    }
    lift_static_delta = smin == ~0ull ? 0 : (int64_t)(hmin - 0x1000000) - (int64_t)smin;
    uint64_t gmin = ~0ull, gmax = 0;
    for (uint32_t i = 0; i < cnt; i++) {
        if (gaddr[i] < STATIC_HI) gaddr[i] += lift_static_delta;   // guest address after relocation
        if (gaddr[i] < gmin) gmin = gaddr[i];
        if (gaddr[i] + 4096 > gmax) gmax = gaddr[i] + 4096;
    }
    u64 sr_addr = 0, sr_size = 0, al_addr = 0, al_size = 0;
    svcGetInfo(&sr_addr, InfoType_StackRegionAddress, CUR_PROCESS_HANDLE, 0);
    svcGetInfo(&sr_size, InfoType_StackRegionSize, CUR_PROCESS_HANDLE, 0);
    svcGetInfo(&al_addr, InfoType_AliasRegionAddress, CUR_PROCESS_HANDLE, 0);
    svcGetInfo(&al_size, InfoType_AliasRegionSize, CUR_PROCESS_HANDLE, 0);
    bench_log("lift: stack region %#lx size %#lx, alias region %#lx size %#lx, static delta %#lx",
              sr_addr, sr_size, al_addr, al_size, lift_static_delta);
    uint64_t gstack = (gmax + 0xffff) & ~0xffffull;
    uint64_t span = gstack + GSTACK_PAGES * 4096 - gmin;
    bench_log("lift: %u pages, guest span %#lx, this %#lx", cnt, span, this_ptr);

    // reserve one block of address space covering the whole guest span, back only the touched pages
    uint8_t *src = aligned_alloc(0x1000, (cnt + GSTACK_PAGES) * 0x1000ull);
    virtmemLock();
    uint8_t *base = virtmemFindStack(span, 0x4000);
    const char *where = "stack region";
    if (!base) { base = virtmemFindAslr(span, 0x4000); where = "ASLR region (fallback)"; }
    bench_log("lift: reserving %#lx in %s -> %p", span, where, base);
    VirtmemReservation *rv = base ? virtmemAddReservation(base, span) : NULL;
    virtmemUnlock();
    if (!base || !rv) { snprintf(r->info, sizeof r->info, "virtmemFindStack(%#lx) failed", span); return; }
    Result rc = 0;
    for (uint32_t i = 0; i < cnt + GSTACK_PAGES && R_SUCCEEDED(rc); i++) {
        uint64_t g = i < cnt ? gaddr[i] : gstack + (i - cnt) * 4096ull;
        rc = svcMapMemory(base + (g - gmin), src + i * 0x1000ull, 0x1000);
    }
    if (R_FAILED(rc)) { snprintf(r->info, sizeof r->info, "svcMapMemory into %s failed %#x", where, rc); return; }
    lift_K = (int64_t)(uintptr_t)base - (int64_t)gmin;
    bench_log("lift: mapped at %p, K=%#lx", base, lift_K);

    #define H(g) ((uint8_t *)(uintptr_t)((g) + lift_K))
    #define RESTORE() do { for (uint32_t i = 0; i < cnt; i++) memcpy(H(gaddr[i]), img + 16 + i * 4104ull + 8, 4096); \
                           memset(H(gstack), 0, GSTACK_PAGES * 4096); } while (0)
    cpu_t c;
    #define CALL() do { memset(&c, 0, sizeof c); c.rdi = this_ptr; c.rsp = gstack + GSTACK_PAGES * 4096 - 64 - 8; \
                        uint64_t fake = 0xdeadbeef; memcpy(H(c.rsp), &fake, 8); O_e1a930(&c); } while (0)

    // correctness: one call from the captured state, compare the pages the x86 original changed
    RESTORE();
    CALL();
    int32_t ne; memcpy(&ne, exp, 4);
    int bad = 0;
    for (int i = 0; i < ne; i++) {
        dpage *d = (dpage *)(exp + 4 + i * sizeof(dpage));
        uint64_t pg = d->page < STATIC_HI ? d->page + lift_static_delta : d->page;
        for (int k = 0; k < 4096; k += 4) {
            if (memcmp(H(pg) + k, d->data + k, 4)) {
                uint32_t a, b; memcpy(&a, d->data + k, 4); memcpy(&b, H(pg) + k, 4);
                if (bad < 8) bench_log("lift: mismatch at %#lx: x86 %08x vs switch %08x", d->page + k, a, b);
                bad++;
            }
        }
    }
    r->mismatch_words = bad;
    r->pages = cnt;

    // timing: restore, then N calls back to back (as on x86)
    const int N = 20000;
    double best = 1e9;
    for (int rep = 0; rep < 3; rep++) {
        RESTORE();
        uint64_t t0 = armGetSystemTick();
        for (int i = 0; i < N; i++) CALL();
        double us = armTicksToNs(armGetSystemTick() - t0) / 1e3 / N;
        if (us < best) best = us;
    }
    r->us_per_call = best;
    r->ok = 1;
    snprintf(r->info, sizeof r->info, "%u guest pages via svcMapMemory (%s), offset model, static data relocated", cnt, where);

    for (uint32_t i = 0; i < cnt + GSTACK_PAGES; i++) {
        uint64_t g = i < cnt ? gaddr[i] : gstack + (i - cnt) * 4096ull;
        svcUnmapMemory(base + (g - gmin), src + i * 0x1000ull, 0x1000);
    }
    virtmemLock(); virtmemRemoveReservation(rv); virtmemUnlock();
    free(src); free(gaddr); free(img); free(exp);
}
