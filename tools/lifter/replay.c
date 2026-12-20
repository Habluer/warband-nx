// Replay harness: maps a Warband memory snapshot at its original addresses, runs the original
// rglSkeleton::setup_frames_dynamic and the lifted C version on identical memory, diffs all memory,
// times both, and exports the touched pages + expected results for the Switch build.
// usage: replay <snapdir> <outdir>
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <fcntl.h>
#include <unistd.h>
#include <time.h>
#include <math.h>
#include <sys/mman.h>
#include <signal.h>
#include "lift_cpu.h"

#define TARGET 0xe1a930ull
#define GOT_SQRTF 0x19db908ull
#define GOT_STKCHK 0x19db158ull
#define GSTACK_SIZE (1 << 20)

void F_e1a930(cpu_t *c);   // identity memory
void P_e1a930(cpu_t *c);   // page-table memory (as on Switch)
void T_e1a930(cpu_t *c);   // tracing memory
void O_e1a930(cpu_t *c);   // guest + constant offset (as on Switch)
int64_t lift_K = 0, lift_static_delta = 0;

typedef struct { uint64_t a, b, off; int w, x; } region;
static region R[4096];
static int nr;
static int memfd;
static uint64_t this_ptr;
static uint8_t *gstack;

void lift_abort(const char *why) { fprintf(stderr, "lift_abort: %s\n", why); exit(3); }
static void stkchk(void) { lift_abort("original __stack_chk_fail"); }
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }

// ---- page table for the P_ build ----
int64_t *lift_l1[1 << 17];
static int64_t zero_l2_dummy;
static void pt_map(uint64_t guest, uint64_t host, uint64_t size) {
    for (uint64_t g = guest & ~0xfffull; g < guest + size; g += 4096) {
        uint64_t i1 = g >> 30;
        if (!lift_l1[i1]) lift_l1[i1] = calloc(1 << 18, 8);
        lift_l1[i1][(g >> 12) & 0x3ffff] = (int64_t)(host + (g - guest)) - (int64_t)g;
    }
}

// ---- trace build: record touched pages ----
static uint64_t *tpages; static int ntp; static uint8_t *twrite;
uint64_t lift_ip, watch_addr;
void lift_trace(uint64_t a, int size, int write) {
    if (write && watch_addr && a <= watch_addr && watch_addr < a + size) printf("  watch: ip %lx writes %d bytes at %lx\n", lift_ip, size, a);
    for (uint64_t p = a >> 12; p <= (a + size - 1) >> 12; p++) {
        int lo = 0, hi = ntp;
        while (lo < hi) { int m = (lo + hi) / 2; if (tpages[m] < p) lo = m + 1; else hi = m; }
        if (lo < ntp && tpages[lo] == p) { twrite[lo] |= write; continue; }
        memmove(tpages + lo + 1, tpages + lo, (ntp - lo) * 8);
        memmove(twrite + lo + 1, twrite + lo, ntp - lo);
        tpages[lo] = p; twrite[lo] = write; ntp++;
    }
}

static void map_all(void) {
    for (int i = 0; i < nr; i++) {
        int prot = PROT_READ | PROT_WRITE | (R[i].x ? PROT_EXEC : 0);
        void *p = mmap((void *)R[i].a, R[i].b - R[i].a, prot, MAP_PRIVATE | MAP_FIXED, memfd, R[i].off);
        if (p != (void *)R[i].a) { perror("mmap"); exit(1); }
    }
    // PLT targets used by the function: point the GOT at our own sqrtf / abort
    *(uint64_t *)GOT_SQRTF = (uint64_t)(uintptr_t)&sqrtf;
    *(uint64_t *)GOT_STKCHK = (uint64_t)(uintptr_t)&stkchk;
}

static void load_regions(const char *dir) {
    char p[512]; snprintf(p, sizeof p, "%s/regions.txt", dir);
    FILE *f = fopen(p, "r");
    char line[1024];
    fgets(line, sizeof line, f);
    sscanf(line, "regs rdi=%lx", &this_ptr);
    while (fgets(line, sizeof line, f)) {
        char perm[8], path[512];
        region *r = &R[nr];
        if (sscanf(line, "%lx %lx %7s %lx %511s", &r->a, &r->b, perm, &r->off, path) != 5) continue;
        r->w = perm[1] == 'w'; r->x = perm[2] == 'x';
        // check that the address range is free in this process
        void *q = mmap((void *)r->a, r->b - r->a, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
        if (q != (void *)r->a) { fprintf(stderr, "collision at %lx-%lx (%s), skipped\n", r->a, r->b, path); if (q != MAP_FAILED) munmap(q, r->b - r->a); continue; }
        nr++;
    }
    fclose(f);
    snprintf(p, sizeof p, "%s/mem.bin", dir);
    memfd = open(p, O_RDONLY);
}

// changed bytes vs the snapshot file, as a list of dirty pages
typedef struct { uint64_t page; uint8_t data[4096]; } dpage;
static dpage *diff_pages(int *n) {
    static uint8_t buf[4096];
    dpage *out = NULL; int cnt = 0, cap = 0;
    for (int i = 0; i < nr; i++) {
        if (!R[i].w && !R[i].x) continue;
        for (uint64_t a = R[i].a; a < R[i].b; a += 4096) {
            if (a == (GOT_SQRTF & ~0xfffull) || a == (GOT_STKCHK & ~0xfffull)) continue;
            pread(memfd, buf, 4096, R[i].off + (a - R[i].a));
            if (memcmp(buf, (void *)a, 4096) == 0) continue;
            if (cnt == cap) { cap = cap ? cap * 2 : 64; out = realloc(out, cap * sizeof(dpage)); }
            out[cnt].page = a; memcpy(out[cnt].data, (void *)a, 4096); cnt++;
        }
    }
    *n = cnt;
    return out;
}

// call fn(arg) with rsp switched to stack_top (so the original sees the same, zeroed stack as the lifted code)
void call_on_stack(uint64_t fn, uint64_t arg, uint64_t stack_top);
__asm__(".globl call_on_stack\ncall_on_stack:\n"
        "  push %rbx\n  mov %rsp, %rbx\n  mov %rdx, %rsp\n  mov %rdi, %rax\n  mov %rsi, %rdi\n"
        "  call *%rax\n  mov %rbx, %rsp\n  pop %rbx\n  ret\n");
static uint8_t *ostack;
static void call_original(void) {
    call_on_stack(TARGET, this_ptr, (uint64_t)(uintptr_t)(ostack + GSTACK_SIZE - 64));
}

static void call_lifted(void (*f)(cpu_t *)) {
    cpu_t c; memset(&c, 0, sizeof c);
    c.rdi = this_ptr;
    c.rsp = (uint64_t)(uintptr_t)(gstack + GSTACK_SIZE - 64);
    c.rsp -= 8; *(uint64_t *)(uintptr_t)c.rsp = 0xdeadbeefull;  // fake return address
    f(&c);
}

static int compare(const char *name, dpage *a, int na, dpage *b, int nb) {
    int bad = 0;
    if (na != nb) { printf("  %s: dirty page count differs: %d vs %d\n", name, na, nb); bad = 1; }
    for (int i = 0; i < na && i < nb; i++) {
        if (a[i].page != b[i].page) { printf("  %s: page %d addr %lx vs %lx\n", name, i, a[i].page, b[i].page); bad = 1; continue; }
        for (int k = 0; k < 4096; k++)
            if (a[i].data[k] != b[i].data[k]) {
                if (bad < 12 && (k & 3) == 0 + (k & 3)) {
                    int w = k & ~3; uint32_t x, y; memcpy(&x, a[i].data + w, 4); memcpy(&y, b[i].data + w, 4);
                    float fx, fy; memcpy(&fx, &x, 4); memcpy(&fy, &y, 4);
                    printf("  %s: word at %lx: orig %08x (%g) vs %08x (%g)\n", name, a[i].page + w, x, fx, y, fy);
                    k = w + 3;
                }
                bad++;
            }
    }
    printf("%s: %d dirty pages, %s\n", name, nb, bad ? "MISMATCH" : "bit-identical to original");
    return bad;
}

static void on_segv(int sig, siginfo_t *si, void *uc) {
    char b[128]; int n = snprintf(b, sizeof b, "SIGSEGV at address %p\n", si->si_addr);
    write(2, b, n); _exit(4);
}

int main(int argc, char **argv) {
    struct sigaction sa = {0}; sa.sa_sigaction = on_segv; sa.sa_flags = SA_SIGINFO; sigaction(SIGSEGV, &sa, 0);
    const char *dir = argv[1], *outdir = argv[2];
    setvbuf(stdout, NULL, _IONBF, 0);
    load_regions(dir);
    printf("snapshot: %d regions, this=%lx\n", nr, this_ptr);
    gstack = aligned_alloc(4096, GSTACK_SIZE);
    ostack = aligned_alloc(4096, GSTACK_SIZE);
    memset(gstack, 0, GSTACK_SIZE); memset(ostack, 0, GSTACK_SIZE);

    map_all(); printf("mapped, calling original\n"); call_original(); printf("original returned\n");
    int n_orig; dpage *orig = diff_pages(&n_orig);
    call_original();
    int n_orig2; dpage *orig2 = diff_pages(&n_orig2);
    compare("original run 2 vs run 1 (idempotence)", orig, n_orig, orig2, n_orig2);

    map_all(); memset(gstack, 0, GSTACK_SIZE); call_lifted(F_e1a930);
    int n_l; dpage *lf = diff_pages(&n_l);
    int bad = compare("lifted (identity memory)", orig, n_orig, lf, n_l);

    // trace: which guest pages does the function touch
    if (getenv("WATCH")) watch_addr = strtoull(getenv("WATCH"), 0, 16);
    tpages = malloc(8 * 1000000); twrite = malloc(1000000);
    map_all(); memset(gstack, 0, GSTACK_SIZE); call_lifted(T_e1a930);
    int ns = 0, nw = 0;
    for (int i = 0; i < ntp; i++) { uint64_t a = tpages[i] << 12; if (a >= (uint64_t)(uintptr_t)gstack && a < (uint64_t)(uintptr_t)gstack + GSTACK_SIZE) ns++; if (twrite[i]) nw++; }
    printf("trace: %d pages touched (%d written, %d on guest stack)\n", ntp, nw, ns);

    // page-table build: identity deltas, measures translation cost on x86
    map_all();
    for (int i = 0; i < ntp; i++) pt_map(tpages[i] << 12, tpages[i] << 12, 4096);
    pt_map((uint64_t)(uintptr_t)gstack, (uint64_t)(uintptr_t)gstack, GSTACK_SIZE);
    memset(gstack, 0, GSTACK_SIZE); call_lifted(P_e1a930);
    int n_p; dpage *pf = diff_pages(&n_p);
    bad += compare("lifted (page-table memory)", orig, n_orig, pf, n_p);

    // offset model with static data relocated: copy the touched static pages to STATIC_NEW, make the
    // originals inaccessible (any stray absolute access faults), run, move the static pages back, diff.
    map_all(); memset(gstack, 0, GSTACK_SIZE);
    const uint64_t STATIC_LO = 0x400000, STATIC_HI = 0x4900000, STATIC_NEW = 0x3a0000000000ull;
    lift_static_delta = (int64_t)STATIC_NEW - (int64_t)STATIC_LO;
    int nst = 0;
    for (int i = 0; i < ntp; i++) {
        uint64_t a = tpages[i] << 12;
        if (a < STATIC_LO || a >= STATIC_HI) continue;
        void *q = mmap((void *)(uintptr_t)(a + lift_static_delta), 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
        if (q == MAP_FAILED) { perror("mmap static"); exit(5); }
        memcpy(q, (void *)a, 4096); mprotect((void *)a, 4096, PROT_NONE); nst++;
    }
    call_lifted(O_e1a930);
    for (int i = 0; i < ntp; i++) {
        uint64_t a = tpages[i] << 12;
        if (a < STATIC_LO || a >= STATIC_HI) continue;
        mprotect((void *)a, 4096, PROT_READ | PROT_WRITE); memcpy((void *)a, (void *)(a + lift_static_delta), 4096);
        munmap((void *)(a + lift_static_delta), 4096);
    }
    lift_static_delta = 0;
    int n_o; dpage *of = diff_pages(&n_o);
    printf("offset model: %d static pages relocated to %lx\n", nst, STATIC_NEW);
    bad += compare("lifted (offset memory, static data relocated)", orig, n_orig, of, n_o);

    // export image for the Switch: initial content of every touched non-stack page + expected dirty pages
    char p[512];
    map_all();
    snprintf(p, sizeof p, "%s/sfd_image.bin", outdir);
    FILE *o = fopen(p, "wb");
    uint32_t magic = 0x57424d49, cnt = 0;  // 'WBMI'
    fwrite(&magic, 4, 1, o); fwrite(&cnt, 4, 1, o); fwrite(&this_ptr, 8, 1, o);
    for (int i = 0; i < ntp; i++) {
        uint64_t a = tpages[i] << 12;
        if (a >= (uint64_t)(uintptr_t)gstack && a < (uint64_t)(uintptr_t)gstack + GSTACK_SIZE) continue;
        fwrite(&a, 8, 1, o); fwrite((void *)a, 4096, 1, o); cnt++;
    }
    fseek(o, 4, SEEK_SET); fwrite(&cnt, 4, 1, o); fclose(o);
    snprintf(p, sizeof p, "%s/sfd_expected.bin", outdir);
    o = fopen(p, "wb");
    fwrite(&n_orig, 4, 1, o);
    for (int i = 0; i < n_orig; i++) fwrite(&orig[i], sizeof(dpage), 1, o);
    fclose(o);
    printf("exported %u input pages, %d expected dirty pages\n", cnt, n_orig);

    printf("export done, timing...\n");
    // timing: restore the snapshot before each loop; inside a loop no restore (state drifts like in the game)
    const int N = 20000;
    double best[4] = {1e9, 1e9, 1e9, 1e9};
    void (*fns[4])(cpu_t *) = { NULL, F_e1a930, O_e1a930, P_e1a930 };
    for (int rep = 0; rep < 3; rep++)
        for (int v = 0; v < 4; v++) {
            map_all();
            double t0 = now();
            for (int i = 0; i < N; i++) { if (v == 0) call_original(); else call_lifted(fns[v]); }
            double t = (now() - t0) / N * 1e6;
            if (t < best[v]) best[v] = t;
        }
    printf("timing (best of 3 x %d calls, us/call): original %.3f | lifted identity %.3f (%.2fx) | lifted offset %.3f (%.2fx) | lifted page-table %.3f (%.2fx)\n",
           N, best[0], best[1], best[1] / best[0], best[2], best[2] / best[0], best[3], best[3] / best[0]);
    return bad ? 1 : 0;
}
