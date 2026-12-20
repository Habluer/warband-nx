/* Stage C probe 6 (PROBE=6, any x86 mode): can the skeleton ticks of rglScene::tick (0xe02f40) be taken out of
 * the entity ticks and run afterwards, in any order?
 * Every WN_PROBE_EVERY-th rglScene::tick (default 50, from frame 300 on) the process forks. The child runs the
 * frame as it is. The parent defers every rglSkeleton::tick (0xe1e420) called during it (arguments and a copy of
 * the frame they get), and runs them in reverse order after rglScene::tick has returned
 * (WN_PROBE_CONTROL=1: in the original order). Both record which pages were written during rglScene::tick plus
 * the deferred work (soft-dirty bits), hash them, and the parent reports the pages that differ.
 * Result lines: "[probe6] frame N: K skeleton ticks, P pages written, D differ". */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include "wn_decls.h"

wn_ret_rax_xmm0_xmm1 __real_f_e02f40(uint64_t rdi, uint64_t rsi, uint64_t rsp, v4f xmm0);
wn_ret_rax_xmm0_xmm1 __real_f_e1e420(uint64_t rdi, uint64_t rsi, uint64_t rdx, uint64_t rsp, v4f xmm0);

enum { IDLE, CHILD, PARENT };
static int role = IDLE, every = -1, control, pfd[2];
static unsigned long frames;
typedef struct { uint64_t skel, ent; v4f dt; uint8_t frame[64]; } job;
static job *jobs;
static int njobs;

static void clear_sd(void) { int fd = open("/proc/self/clear_refs", O_WRONLY); if (fd >= 0) { if (write(fd, "4", 1) < 0) {} close(fd); } }
static uint64_t h64(const uint8_t *p, size_t n) { uint64_t h = 1469598103934665603ull; for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 1099511628211ull; } return h; }

/* pages written since clear_sd(): (address, hash) pairs */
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
                    v[k].a = (p + i) << 12;
                    k++;
                }
        }
    }
    if (m) fclose(m);
    close(pm);
    /* hash after the scan: the scan itself wrote to v and buf */
    for (int i = 0; i < k; i++) v[i].h = h64((const uint8_t *)(uintptr_t)v[i].a, 4096);
    *n = k;
    return v;
}

wn_ret_rax_xmm0_xmm1 __wrap_f_e1e420(uint64_t rdi, uint64_t rsi, uint64_t rdx, uint64_t rsp, v4f xmm0) {
    if (role != PARENT) return __real_f_e1e420(rdi, rsi, rdx, rsp, xmm0);
    if (!jobs) jobs = malloc(sizeof *jobs * 8192);
    if (njobs < 8192) {
        job *j = &jobs[njobs++];
        j->skel = rdi; j->ent = rsi; j->dt = xmm0;
        memcpy(j->frame, (const void *)(uintptr_t)rdx, 64);
    }
    wn_ret_rax_xmm0_xmm1 r;
    memset(&r, 0, sizeof r);
    return r;
}

wn_ret_rax_xmm0_xmm1 __wrap_f_e02f40(uint64_t rdi, uint64_t rsi, uint64_t rsp, v4f xmm0) {
    if (every < 0) {
        const char *e = getenv("WN_PROBE_EVERY");
        every = e ? atoi(e) : 50;
        control = getenv("WN_PROBE_CONTROL") != NULL;
    }
    frames++;
    if (role != IDLE || frames < 300 || frames % (unsigned long)every) return __real_f_e02f40(rdi, rsi, rsp, xmm0);
    if (pipe(pfd)) return __real_f_e02f40(rdi, rsi, rsp, xmm0);
    /* WN_PROBE_ALTERNATE=1: control and reordered probes in turn, in one process (same addresses) */
    static unsigned long nprobe;
    if (getenv("WN_PROBE_ALTERNATE")) control = nprobe % 2 == 0;
    nprobe++;
    fflush(NULL);
    pid_t pid = fork();
    role = pid == 0 ? CHILD : PARENT;
    njobs = 0;
    clear_sd();
    wn_ret_rax_xmm0_xmm1 r = __real_f_e02f40(rdi, rsi, rsp, xmm0);
    int n = njobs;
    if (role == PARENT) {
        role = IDLE;    /* the deferred calls run for real */
        for (int i = 0; i < n; i++) {
            job *j = &jobs[control ? i : n - 1 - i];
            __real_f_e1e420(j->skel, j->ent, (uint64_t)(uintptr_t)j->frame, rsp - 0x1000, j->dt);
        }
    }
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
    /* compare: pages the child wrote vs the same pages here (and pages only the parent wrote) */
    int diff = 0, shown = 0;
    for (int i = 0; i < nc; i++) {
        uint64_t h = h64((const uint8_t *)(uintptr_t)c[i].a, 4096);
        if (h != c[i].h) {
            diff++;
            if (shown++ < 4000) fprintf(stderr, "[probe6]   %s differs: %#llx\n", control ? "control" : "reordered", (unsigned long long)c[i].a);
        }
    }
    fprintf(stderr, "[probe6] frame %lu: %d skeleton ticks%s, %d pages written (child %d), %d differ\n", frames, n,
            control ? " (control: same order)" : " deferred, reversed", np, nc, diff);
    free(c); free(v);
    return r;
}
