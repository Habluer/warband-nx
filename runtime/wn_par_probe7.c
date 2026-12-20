/* Stage C probe 7 (PROBE=7, any x86 mode): can the objects of rglScene::render_in_passes (0xe00a80) prepare
 * their drawing in any order, if their additions to the frame's list are made in the original order?
 * render_in_passes walks the scene's objects and calls each one's render (virtual): rglStrategic_entity::render
 * (0xdfb900: level of detail, skinning, its meshes) adds the meshes through rglRenderer::add_mesh_to_render
 * (0xe26e10). Every WN_PROBE_EVERY-th render_in_passes (default 50, from call 300 on) the process forks. The
 * child runs it as it is. The parent defers every rglStrategic_entity::render made in it (arguments, a copy of
 * the prerequisites on the caller's stack) and records every add_mesh_to_render with its place in the original
 * order; after render_in_passes the deferred renders run in reverse order (WN_PROBE_CONTROL=1: in order), then
 * the additions are made in the original order. Both sides hash the pages written (soft-dirty bits) and the
 * parent reports the pages that differ: none means the plan of stage C step A2 keeps the game's state as it is.
 * Result lines: "[probe7] call N: K renders deferred, A additions, P pages written, D differ". */
#define _GNU_SOURCE
#include <stdint.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include <sys/mman.h>
static void *mmap_alloc(void) { void *m = mmap(NULL, sizeof(uint64_t) * 3 * (1u << 22), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); return m == MAP_FAILED ? NULL : m; }
#include <dlfcn.h>
#include "wn_decls.h"

/* who owns a page: the live allocations of the game (malloc, operator new) with the lifted function that made them
 * (-Wl,--wrap of malloc/free/_Znwm/_Znam/_ZdlPv/_ZdaPv; names through dladdr, the probe build links -rdynamic) */
void *__real_malloc(size_t n), __real_free(void *p), *__real__Znwm(size_t n), *__real__Znam(size_t n), __real__ZdlPv(void *p), __real__ZdaPv(void *p);
#define AN (1u << 22)
typedef struct { uintptr_t p; size_t n; void *by; } alloc_t;
static alloc_t *at;
static void at_add(void *p, size_t n, void *by) {
    if (!p) return;
    if (!at) { at = mmap_alloc(); if (!at) return; }
    uintptr_t h = ((uintptr_t)p >> 4) * 2654435761u;
    for (unsigned k = 0; k < 64; k++) {
        alloc_t *e = &at[(h + k) & (AN - 1)];
        if (!e->p || e->p == (uintptr_t)p) { e->p = (uintptr_t)p; e->n = n; e->by = by; return; }
    }
}
static void at_del(void *p) {
    if (!p || !at) return;
    uintptr_t h = ((uintptr_t)p >> 4) * 2654435761u;
    for (unsigned k = 0; k < 64; k++) {
        alloc_t *e = &at[(h + k) & (AN - 1)];
        if (e->p == (uintptr_t)p) { e->p = 1; e->n = 0; return; }     /* 1: a dead slot */
    }
}
void *__wrap_malloc(size_t n) { void *p = __real_malloc(n); at_add(p, n, __builtin_return_address(0)); return p; }
void __wrap_free(void *p) { at_del(p); __real_free(p); }
void *__wrap__Znwm(size_t n) { void *p = __real__Znwm(n); at_add(p, n, __builtin_return_address(0)); return p; }
void *__wrap__Znam(size_t n) { void *p = __real__Znam(n); at_add(p, n, __builtin_return_address(0)); return p; }
void __wrap__ZdlPv(void *p) { at_del(p); __real__ZdlPv(p); }
void __wrap__ZdaPv(void *p) { at_del(p); __real__ZdaPv(p); }
/* the allocations on a page, for the report */
static void owners(uintptr_t page, char *out, size_t on) {
    size_t len = 0;
    out[0] = 0;
    if (!at) return;
    for (unsigned i = 0; i < AN && len + 80 < on; i++) {
        alloc_t *e = &at[i];
        if (e->p <= 1 || e->p + e->n <= page || e->p >= page + 4096) continue;
        /* the caller as an offset from __wrap_malloc (resolved with nm of the binary afterwards) */
        long off = (long)((uintptr_t)e->by - (uintptr_t)&__wrap_malloc);
        len += (size_t)snprintf(out + len, on - len, " @%ld(%zu)", off, e->n);
    }
}

void __real_f_e01170(uint64_t rdi, uint64_t rsi, uint64_t rdx, uint64_t rsp);
void __real_f_e05120(uint64_t rdi, uint64_t rsp);
wn_ret_rdx_xmm0_xmm1 __real_f_ddcee0(uint64_t rdi, uint64_t rsp);
void __real_f_e26af0(uint64_t rdi, uint64_t rsi, uint64_t rsp);
wn_ret_rax_rdx_xmm0_xmm1 __real_f_dfb900(uint64_t rdi, uint64_t rsi, uint64_t rdx, uint64_t rsp);
wn_ret_rax_rdx __real_f_e26e10(uint64_t rdi, uint64_t rsi, uint64_t rdx, uint64_t rsp);

enum { IDLE, CHILD, PARENT };
static int role = IDLE, every = -1, control, pfd[2];
static unsigned long calls;
typedef struct { uint64_t ent, rc; uint8_t pre[16]; unsigned slot; } job;
typedef struct { uint64_t ren, rc, mesh; unsigned slot, sub; } add;
static job *jobs;
static add *adds;
static int njobs, nadds, running = -1;     /* running: the deferred job being run, -1 none */
static unsigned next_slot, sub_of_job;
static int total_jobs, total_adds;

static void clear_sd(void) { int fd = open("/proc/self/clear_refs", O_WRONLY); if (fd >= 0) { if (write(fd, "4", 1) < 0) {} close(fd); } }
static uint64_t h64(const uint8_t *p, size_t n) { uint64_t h = 1469598103934665603ull; for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 1099511628211ull; } return h; }
typedef struct { uint64_t a, h; } pg;
static pg *dirty_pages(int *n) {
    int cap = 1 << 16, k = 0;
    pg *v = malloc(sizeof *v * (size_t)cap);
    FILE *m = fopen("/proc/self/maps", "r");
    int pm = open("/proc/self/pagemap", O_RDONLY);
    char l[512];
    static uint64_t buf[4096];
    while (m && fgets(l, sizeof l, m)) {
        unsigned long lo, hi; char perm[8];
        if (sscanf(l, "%lx-%lx %7s", &lo, &hi, perm) != 3 || perm[1] != 'w') continue;
        if (strstr(l, "[stack") || strstr(l, "[vvar")) continue;
        for (uint64_t p = lo >> 12; p < hi >> 12; p += 4096) {
            uint64_t c = (hi >> 12) - p < 4096 ? (hi >> 12) - p : 4096;
            if (pread(pm, buf, c * 8, (off_t)(p * 8)) != (ssize_t)(c * 8)) break;
            for (uint64_t i = 0; i < c; i++)
                if (buf[i] >> 55 & 1) {
                    if (k == cap) { cap *= 2; v = realloc(v, sizeof *v * (size_t)cap); }
                    v[k++].a = (p + i) << 12;
                }
        }
    }
    if (m) fclose(m);
    close(pm);
    for (int i = 0; i < k; i++) v[i].h = h64((const uint8_t *)(uintptr_t)v[i].a, 4096);
    *n = k;
    return v;
}

wn_ret_rax_rdx_xmm0_xmm1 __wrap_f_dfb900(uint64_t rdi, uint64_t rsi, uint64_t rdx, uint64_t rsp) {
    if (role != PARENT || running >= 0 || njobs == 8192) return __real_f_dfb900(rdi, rsi, rdx, rsp);
    job *j = &jobs[njobs++];
    j->ent = rdi; j->rc = rsi; j->slot = next_slot++;
    memcpy(j->pre, (const void *)(uintptr_t)rdx, sizeof j->pre);
    wn_ret_rax_rdx_xmm0_xmm1 r;
    memset(&r, 0, sizeof r);
    return r;
}

wn_ret_rax_rdx __wrap_f_e26e10(uint64_t rdi, uint64_t rsi, uint64_t rdx, uint64_t rsp) {
    if (role != PARENT || nadds == 65536) return __real_f_e26e10(rdi, rsi, rdx, rsp);
    add *a = &adds[nadds++];
    a->ren = rdi; a->rc = rsi; a->mesh = rdx;
    if (running >= 0) { a->slot = jobs[running].slot; a->sub = sub_of_job++; }
    else { a->slot = next_slot++; a->sub = 0; }
    wn_ret_rax_rdx r;
    memset(&r, 0, sizeof r);
    return r;
}

static int by_place(const void *x, const void *y);
/* the deferred renders (reverse order unless control), then the additions in the original order */
static void flush(uint64_t rsp) {
    if (role != PARENT) return;
    int nj = njobs;
    for (int i = 0; i < nj; i++) {
        int k = control ? i : nj - 1 - i;
        running = k; sub_of_job = 0;
        __real_f_dfb900(jobs[k].ent, jobs[k].rc, (uint64_t)(uintptr_t)jobs[k].pre, rsp - 0x2000);
    }
    running = -1;
    qsort(adds, (size_t)nadds, sizeof *adds, by_place);
    int saved = role;
    role = IDLE;
    for (int i = 0; i < nadds; i++) __real_f_e26e10(adds[i].ren, adds[i].rc, adds[i].mesh, rsp - 0x2000);
    role = saved;
    total_jobs += nj; total_adds += nadds;
    njobs = nadds = 0;
}
/* the points inside rglScene::render after which the frame's lists are used or reset: pending work first */
void __wrap_f_e05120(uint64_t rdi, uint64_t rsp) { flush(rsp); __real_f_e05120(rdi, rsp); }
wn_ret_rdx_xmm0_xmm1 __wrap_f_ddcee0(uint64_t rdi, uint64_t rsp) { flush(rsp); return __real_f_ddcee0(rdi, rsp); }
void __wrap_f_e26af0(uint64_t rdi, uint64_t rsi, uint64_t rsp) { flush(rsp); __real_f_e26af0(rdi, rsi, rsp); }
static int by_place(const void *x, const void *y) {
    const add *a = x, *b = y;
    if (a->slot != b->slot) return a->slot < b->slot ? -1 : 1;
    return a->sub < b->sub ? -1 : a->sub > b->sub;
}

void __wrap_f_e01170(uint64_t rdi, uint64_t rsi, uint64_t rdx, uint64_t rsp) {
    if (every < 0) {
        const char *e = getenv("WN_PROBE_EVERY");
        every = e ? atoi(e) : 50;
        control = getenv("WN_PROBE_CONTROL") != NULL;
        jobs = malloc(sizeof *jobs * 8192);
        adds = malloc(sizeof *adds * 65536);
    }
    calls++;
    if (getenv("WN_PROBE_DEBUG") && calls % 100 == 0) fprintf(stderr, "[probe7] %lu calls\n", calls);
    static unsigned long start = 0;
    if (!start) start = getenv("WN_PROBE_START") ? (unsigned long)atol(getenv("WN_PROBE_START")) : 300;
    if (role != IDLE || calls < start || calls % (unsigned long)every) { __real_f_e01170(rdi, rsi, rdx, rsp); return; }
    if (pipe(pfd)) { __real_f_e01170(rdi, rsi, rdx, rsp); return; }
    fflush(NULL);
    pid_t pid = fork();
    role = pid == 0 ? CHILD : PARENT;
    njobs = nadds = 0; next_slot = 0; total_jobs = total_adds = 0;
    clear_sd();
    __real_f_e01170(rdi, rsi, rdx, rsp);
    flush(rsp);
    int nj = total_jobs;
    nadds = total_adds;
    if (role == PARENT) role = IDLE;
    int np;
    pg *v = dirty_pages(&np);
    if (pid == 0) {
        close(pfd[0]);
        if (write(pfd[1], &np, sizeof np) < 0 || write(pfd[1], v, sizeof *v * (size_t)np) < 0) {}
        _exit(0);
    }
    close(pfd[1]);
    int nc = 0;
    if (read(pfd[0], &nc, sizeof nc) != sizeof nc) nc = 0;
    pg *c = malloc(sizeof *c * (size_t)(nc ? nc : 1));
    size_t got = 0, want = sizeof *c * (size_t)nc;
    while (got < want) { ssize_t k = read(pfd[0], (char *)c + got, want - got); if (k <= 0) break; got += (size_t)k; }
    close(pfd[0]);
    waitpid(pid, NULL, 0);
    int diff = 0, shown = 0;
    for (int i = 0; i < nc; i++) {
        uint64_t h = h64((const uint8_t *)(uintptr_t)c[i].a, 4096);
        if (h != c[i].h) {
            diff++;
            if (shown++ < 40) {
                static char own[2048];
                owners((uintptr_t)c[i].a, own, sizeof own);
                fprintf(stderr, "[probe7]   %s differs: %#llx:%s\n", control ? "control" : "reordered", (unsigned long long)c[i].a, own);
            }
        }
    }
    fprintf(stderr, "[probe7] call %lu: %d renders deferred%s, %d additions, %d pages written (child %d), %d differ\n", calls, nj,
            control ? " (control: same order)" : ", reversed", nadds, np, nc, diff);
    free(c); free(v);
}
