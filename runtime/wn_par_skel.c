/* Stage C: the skeleton ticks of rglScene::tick (0xe02f40) on several threads (build/Makefile PAR_SKEL=1).
 * Probe 6 showed that rglSkeleton::tick (0xe1e420) can run after the rest of rglScene::tick and in any order.
 * While rglScene::tick runs on the logic thread, every rglSkeleton::tick it makes is recorded (arguments and a
 * copy of the frame) instead of run; when rglScene::tick returns, the logic thread and WN_PAR_THREADS-1 workers
 * (default 3 in all) take the recorded ticks in turn, and rglScene::tick's wrapper returns when all are done.
 * setup_frames_dynamic, the bulk of a skeleton tick, only reads animation data and writes its own skeleton; the
 * particle systems of bone-attached meshes (rglParticle_system::tick, 0xe631d0) run one at a time under a lock.
 * Each recorded tick gets the game random seed it would have had in a fixed order (thread-local wn_rand_seed). */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "wn_decls.h"
#include "wn_host.h"

wn_ret_rax_xmm0_xmm1 __real_f_e02f40(uint64_t rdi, uint64_t rsi, uint64_t rsp, v4f xmm0);
wn_ret_rax_xmm0_xmm1 __real_f_e1e420(uint64_t rdi, uint64_t rsi, uint64_t rdx, uint64_t rsp, v4f xmm0);
wn_ret_xmm0_xmm1 __real_f_e631d0(uint64_t rdi, uint64_t rsi, uint64_t rdx, uint64_t rsp);
uint64_t wn_new_stack(size_t size);
void wn_tls_init_thread(void);

#define MAXJ 8192
#define MAXT 8
typedef struct { uint64_t skel, ent; v4f dt; uint8_t frame[64]; } job;
static job jobs[MAXJ];
static int njobs, nthreads, collecting;
static volatile int next_job;
static int finished;     /* workers done with this generation (under mu) */
static unsigned generation;
static uint32_t base_seed;
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER, particle_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t go = PTHREAD_COND_INITIALIZER, done = PTHREAD_COND_INITIALIZER;
static __thread int in_parallel;
static unsigned long particle_calls, frames;

/* WN_PAR_SKEL_GLOBALS=1: the ticks run one by one on the logic thread, and the pages of the game's static data
 * image each of them writes are counted (soft-dirty bits): a page written by many is shared state (a race) */
static int globals = -1;
static unsigned *page_hits;
static unsigned long g_ticks;
#ifndef __SWITCH__
#include <fcntl.h>
#include <unistd.h>
static void clear_sd(void) { int fd = open("/proc/self/clear_refs", O_WRONLY); if (fd >= 0) { if (write(fd, "4", 1) < 0) {} close(fd); } }
static void scan_sd(void) {
    uint64_t lo = (uint64_t)(uintptr_t)S(WN_IMG_LO) >> 12, hi = ((uint64_t)(uintptr_t)S(WN_IMG_HI) + 4095) >> 12;
    int fd = open("/proc/self/pagemap", O_RDONLY);
    static uint64_t buf[4096];
    for (uint64_t p = lo; p < hi && fd >= 0; p += 4096) {
        uint64_t n = hi - p < 4096 ? hi - p : 4096;
        if (pread(fd, buf, n * 8, (off_t)(p * 8)) != (ssize_t)(n * 8)) break;
        for (uint64_t i = 0; i < n; i++) if (buf[i] >> 55 & 1) page_hits[p + i - lo]++;
    }
    if (fd >= 0) close(fd);
    if (++g_ticks % 1000) return;
    fprintf(stderr, "[par] globals: %lu skeleton ticks; image pages written by more than 1%% of them:\n", g_ticks);
    for (uint64_t i = 0; i < hi - lo; i++)
        if (page_hits[i] * 100 > g_ticks) fprintf(stderr, "  %#llx: %u\n", (unsigned long long)(WN_IMG_LO + (i << 12)), page_hits[i]);
}
#else       /* Switch: no /proc */
static void clear_sd(void) {}
static void scan_sd(void) {}
#endif
static void run_jobs(uint64_t rsp) {
    in_parallel = 1;
    for (;;) {
        int i = __atomic_fetch_add(&next_job, 1, __ATOMIC_RELAXED);
        if (i >= njobs) break;
        job *j = &jobs[i];
        wn_rand_seed = base_seed ^ (uint32_t)(i * 2654435761u);
        if (globals > 0) clear_sd();
        __real_f_e1e420(j->skel, j->ent, (uint64_t)(uintptr_t)j->frame, rsp, j->dt);
        if (globals > 0) scan_sd();
    }
    in_parallel = 0;
}
static void *worker(void *p) {
    wn_tls_init_thread();
    extern void wnx_pin_core(int, const char *) __attribute__((weak));
    if (wnx_pin_core) wnx_pin_core(1 + (int)(intptr_t)p % 2, "skeleton worker");    /* cores 1 and 2 (Switch) */
    extern int wnx_prof_thread(const char *) __attribute__((weak));      /* CPU time and the sampler (wn_nx_prof.c) */
    if (wnx_prof_thread) { char n[16]; snprintf(n, sizeof n, "skel %d", (int)(intptr_t)p); wnx_prof_thread(n); }
    uint64_t stack = wn_new_stack(16 << 20);
    unsigned seen = 0;
    for (;;) {
        pthread_mutex_lock(&mu);
        while (generation == seen) pthread_cond_wait(&go, &mu);
        seen = generation;
        pthread_mutex_unlock(&mu);
        run_jobs(stack - 8);
        pthread_mutex_lock(&mu);
        finished++;
        pthread_cond_signal(&done);
        pthread_mutex_unlock(&mu);
    }
    return NULL;
}
static void start(void) {
    nthreads = getenv("WN_PAR_THREADS") ? atoi(getenv("WN_PAR_THREADS")) : 3;
    if (nthreads < 1) nthreads = 1;
    if (nthreads > MAXT) nthreads = MAXT;
    for (int i = 1; i < nthreads; i++) {
        pthread_attr_t a;
        pthread_attr_init(&a);
        pthread_attr_setstacksize(&a, 16 << 20);
        pthread_t t;
        pthread_create(&t, &a, worker, (void *)(intptr_t)(i - 1));
    }
    fprintf(stderr, "[par] skeleton ticks on %d threads\n", nthreads);
}

wn_ret_rax_xmm0_xmm1 __wrap_f_e1e420(uint64_t rdi, uint64_t rsi, uint64_t rdx, uint64_t rsp, v4f xmm0) {
    if (!collecting || njobs == MAXJ) return __real_f_e1e420(rdi, rsi, rdx, rsp, xmm0);
    job *j = &jobs[njobs++];
    j->skel = rdi; j->ent = rsi; j->dt = xmm0;
    memcpy(j->frame, (const void *)(uintptr_t)rdx, 64);
    wn_ret_rax_xmm0_xmm1 r;
    memset(&r, 0, sizeof r);
    return r;
}

wn_ret_xmm0_xmm1 __wrap_f_e631d0(uint64_t rdi, uint64_t rsi, uint64_t rdx, uint64_t rsp) {
    if (!in_parallel) return __real_f_e631d0(rdi, rsi, rdx, rsp);
    pthread_mutex_lock(&particle_mu);
    particle_calls++;
    wn_ret_xmm0_xmm1 r = __real_f_e631d0(rdi, rsi, rdx, rsp);
    pthread_mutex_unlock(&particle_mu);
    return r;
}

wn_ret_rax_xmm0_xmm1 __wrap_f_e02f40(uint64_t rdi, uint64_t rsi, uint64_t rsp, v4f xmm0) {
    static int off = -1;
    if (off < 0) {
        off = getenv("WN_PAR_SKEL_OFF") != NULL;
        globals = getenv("WN_PAR_SKEL_GLOBALS") != NULL;
        if (globals) { setenv("WN_PAR_THREADS", "1", 1); page_hits = calloc(((WN_IMG_HI - WN_IMG_LO) >> 12) + 2, sizeof *page_hits); }
        if (!off) start();
    }
    extern int wn_par_enabled __attribute__((weak));     /* the benchmark switches it per battle (wn_nx_bench.c) */
    if (off || collecting || (&wn_par_enabled && !wn_par_enabled)) return __real_f_e02f40(rdi, rsi, rsp, xmm0);
    njobs = 0;
    collecting = 1;
    wn_ret_rax_xmm0_xmm1 r = __real_f_e02f40(rdi, rsi, rsp, xmm0);
    collecting = 0;
    if (!njobs) return r;
    uint32_t main_seed = wn_rand_seed;
    base_seed = main_seed;
    next_job = 0;
    if (nthreads > 1) {
        pthread_mutex_lock(&mu);
        finished = 0;
        generation++;
        pthread_cond_broadcast(&go);
        pthread_mutex_unlock(&mu);
    }
    run_jobs(rsp - 0x2000);
    /* every worker has left run_jobs before the next rglScene::tick records new jobs */
    pthread_mutex_lock(&mu);
    while (finished < nthreads - 1) pthread_cond_wait(&done, &mu);
    pthread_mutex_unlock(&mu);
    wn_rand_seed = main_seed;
    if (++frames % 1000 == 0) fprintf(stderr, "[par] %lu frames, %d skeleton ticks in the last, %lu particle ticks under the lock\n", frames, njobs, particle_calls);
    return r;
}
