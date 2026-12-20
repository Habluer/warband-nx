/* Stage C: Agent::tick2 (0x10d5220) of all agents in parallel (link with -Wl,--wrap for the functions below).
 * Mission::tick runs a loop of Agent::tick2 over all agents; the calls are collected and run at the end of the
 * loop (the next call of Fading_out_entity::tick, Mission::check_corpse_movements, Mission::update_agent_groups,
 * rglScene::tick, or the end of Mission::tick) on the calling thread plus WN_PAR_THREADS-1 workers.
 * Evidence (x86 probes, docs/stage_c.md): the loop is independent of the agent order except rider/horse pairs
 * (Agent::copy_params_from_horse reads the horse by the index at Agent+0x120): a rider and its horse stay in one
 * group, in the original order. Shared state written by tick2 (x86 probe: soft-dirty pages + word diffs): only
 * the game's random seed, made per thread by the lifter and seeded per agent here; sound channel positions and
 * the label banner go through a lock as a precaution.
 * WN_PAR_THREADS=1 disables it. */
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "wn_decls.h"
#include "wn_host.h"

void __real_f_10d5220(uint64_t rdi, uint64_t rsp);
uint64_t __real_f_10768b0(uint64_t rdi, uint64_t rsi, uint64_t rsp);
void __real_f_fefed0(uint64_t rdi, uint64_t rsi, uint64_t rsp);
void __real_f_ef2710(uint64_t rdi, uint64_t rsp);
wn_ret_rax_xmm0_xmm1 __real_f_e02f40(uint64_t rdi, uint64_t rsi, uint64_t rsp, v4f xmm0);
wn_ret_xmm0_xmm1 __real_f_fbfe10(uint64_t rdi, uint64_t rsi, uint64_t rsp, v4f xmm0);
wn_ret_rdx_xmm0 __real_f_e23170(uint64_t rdi, uint64_t rsi, uint64_t rdx, uint64_t rsp);
wn_ret_rax_rdx_xmm0_xmm1 __real_f_1096ff0(uint64_t rdi, uint64_t rsp);

#define MAXA 4096
#define MAXT 8
#define AGENT_SIZE 0x94c0
static int nthreads = -1, collecting, in_parallel;
static uint64_t agents[MAXA];
static int nagents, order[MAXA], group_start[MAXA + 1], ngroups;
/* shared state reached from tick2 (sound, banners, Havok world, corpses, network events): one recursive lock */
static pthread_mutex_t shared_lock;
static pthread_once_t lock_once = PTHREAD_ONCE_INIT;
static void lock_init(void) {
    pthread_mutexattr_t a;
    pthread_mutexattr_init(&a);
    pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&shared_lock, &a);
}
#define LOCK() (pthread_once(&lock_once, lock_init), pthread_mutex_lock(&shared_lock))
#define UNLOCK() pthread_mutex_unlock(&shared_lock)

/* ---------------------------------------------------------------- calls handed to the main thread */
static __thread int is_main;
static pthread_mutex_t rq_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t rq_done = PTHREAD_COND_INITIALIZER;
static struct { void (*fn)(void *, uint64_t); void *ctx; volatile int state; } rq[MAXT];   /* 1 posted, 2 done */
static volatile int rq_pending;
static void on_main(void (*fn)(void *, uint64_t), void *ctx);
static void serve_main(uint64_t rsp) {
    if (!rq_pending) return;
    pthread_mutex_lock(&rq_mu);
    for (int i = 0; i < MAXT; i++)
        if (rq[i].state == 1) {
            pthread_mutex_unlock(&rq_mu);
            rq[i].fn(rq[i].ctx, rsp);
            pthread_mutex_lock(&rq_mu);
            rq[i].state = 2;
            rq_pending--;
            pthread_cond_broadcast(&rq_done);
        }
    pthread_mutex_unlock(&rq_mu);
}

/* ---------------------------------------------------------------- workers */
static struct {
    pthread_t th;
    uint64_t stack;
    int first, last;        /* groups [first, last) */
} w[MAXT];
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t go = PTHREAD_COND_INITIALIZER, done = PTHREAD_COND_INITIALIZER;
static unsigned generation, finished;

/* the game's random seed is per thread (lifter/emit.py THREAD_LOCAL): every agent starts from a seed made of the
 * frame and its place in the loop, so the results do not depend on the number of threads or the scheduling */
static uint32_t frame_seed;
static void run_groups(int first, int last, uint64_t rsp) {
    for (int g = first; g < last; g++)
        for (int k = group_start[g]; k < group_start[g + 1]; k++) {
            if (is_main) serve_main(rsp - 0x10000);
            uint32_t x = frame_seed ^ (uint32_t)order[k] * 0x9E3779B1u;
            x ^= x >> 16; x *= 0x85EBCA6Bu; x ^= x >> 13;
            wn_rand_seed = x;
            __real_f_10d5220(agents[order[k]], rsp);
        }
}
/* Havok keeps per-thread state (memory router, monitor stream): a worker sets it up the way the game's own
 * Havok threads do (hkgpJobQueue::threadStart): hkMemoryRouter(), hkMemorySystem::getInstance()->threadInit(
 * router, name, 3), hkBaseSystem::initThread(router) */
void f_10f9450(uint64_t rdi, uint64_t rsp);         /* hkMemoryRouter::hkMemoryRouter() */
uint64_t f_10f9760(uint64_t rsp);                   /* hkMemorySystem::getInstance() */
void f_10f3440(uint64_t rdi, uint64_t rsp);         /* hkBaseSystem::initThread(hkMemoryRouter*) */
static void havok_thread_init(uint64_t rsp) {
    uint64_t router = (uint64_t)(uintptr_t)aligned_alloc(64, 0x100);
    memset((void *)(uintptr_t)router, 0, 0x100);
    static const char name[] = "wn_par";
    f_10f9450(router, rsp);
    uint64_t ms = f_10f9760(rsp);
    uint64_t vt = *(uint64_t *)(uintptr_t)ms;
    v4f z = {0};
    wn_ucall(*(uint64_t *)(uintptr_t)(vt + 0x20))(ms, router, (uint64_t)(uintptr_t)name, 3, 0, 0, rsp, 0, z, z, z, z, z, z, z, z);
    f_10f3440(router, rsp);
}
static __thread int my_id;
static void on_main(void (*fn)(void *, uint64_t), void *ctx) {
    pthread_mutex_lock(&rq_mu);
    rq[my_id].fn = fn; rq[my_id].ctx = ctx; rq[my_id].state = 1;
    rq_pending++;
    while (rq[my_id].state != 2) pthread_cond_wait(&rq_done, &rq_mu);
    rq[my_id].state = 0;
    pthread_mutex_unlock(&rq_mu);
}
static void *worker(void *p) {
    int id = (int)(intptr_t)p;
    my_id = id;
    wn_tls_init_thread();
    w[id].stack = wn_new_stack(16 << 20);
    havok_thread_init(w[id].stack - 8);
    unsigned seen = 0;
    for (;;) {
        pthread_mutex_lock(&mu);
        while (generation == seen) pthread_cond_wait(&go, &mu);
        seen = generation;
        pthread_mutex_unlock(&mu);
        run_groups(w[id].first, w[id].last, w[id].stack - 8);
        pthread_mutex_lock(&mu);
        finished++;
        pthread_cond_signal(&done);
        pthread_mutex_unlock(&mu);
    }
    return NULL;
}
static void start_workers(void) {
    nthreads = getenv("WN_PAR_THREADS") ? atoi(getenv("WN_PAR_THREADS")) : 3;
    if (nthreads > MAXT) nthreads = MAXT;
    for (int i = 1; i < nthreads; i++) {
        pthread_attr_t a;
        pthread_attr_init(&a);
        pthread_attr_setstacksize(&a, 16 << 20);       /* lifted code recurses on native frames */
        pthread_create(&w[i].th, &a, worker, (void *)(intptr_t)i);
    }
    fprintf(stderr, "[par] Agent::tick2 on %d threads\n", nthreads);
}

/* ---------------------------------------------------------------- groups: rider + horse together */
static int parent[MAXA];
static int find(int x) { while (parent[x] != x) x = parent[x] = parent[parent[x]]; return x; }
static uint64_t agent_by_index(int idx) {
    uint64_t mission = *(uint64_t *)(uintptr_t)S(0x40f5b40);     /* cur_mission */
    if (!mission) return 0;
    int count = *(int32_t *)(uintptr_t)(mission + 0x8);
    if (idx < 0 || idx >= count) return 0;
    uint64_t chunk = *(uint64_t *)(uintptr_t)(*(uint64_t *)(uintptr_t)(mission + 0x28) + (uint64_t)(idx >> 4) * 8);
    return chunk + (uint64_t)(idx & 15) * AGENT_SIZE;
}
static void make_groups(void) {
    for (int i = 0; i < nagents; i++) parent[i] = i;
    for (int i = 0; i < nagents; i++) {
        uint64_t h = agent_by_index(*(int32_t *)(uintptr_t)(agents[i] + 0x120));
        if (!h) continue;
        for (int j = 0; j < nagents; j++) if (agents[j] == h) { int a = find(i), b = find(j); if (a != b) parent[a < b ? b : a] = a < b ? a : b; break; }
    }
    /* groups in order of their first agent, agents of a group in the original order */
    static int head[MAXA], cnt[MAXA];
    ngroups = 0;
    for (int i = 0; i < nagents; i++) if (find(i) == i) { head[i] = ngroups++; cnt[head[i]] = 0; }
    for (int i = 0; i < nagents; i++) cnt[head[find(i)]]++;
    group_start[0] = 0;
    for (int g = 0; g < ngroups; g++) group_start[g + 1] = group_start[g] + cnt[g];
    static int fill[MAXA];
    for (int g = 0; g < ngroups; g++) fill[g] = group_start[g];
    for (int i = 0; i < nagents; i++) order[fill[head[find(i)]]++] = i;
}

/* ---------------------------------------------------------------- the loop */
void __wrap_f_10d5220(uint64_t rdi, uint64_t rsp) {
    if (nthreads < 0) start_workers();
    if (nthreads <= 1 || in_parallel || nagents >= MAXA) { __real_f_10d5220(rdi, rsp); return; }
    collecting = 1;
    agents[nagents++] = rdi;
}
#include <time.h>
static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
static double phase_ms;
/* time of the frame's parts on the main thread (printed with the round statistics) */
static double tm[4];
static void tm_add(int i, double ms) { if (!in_parallel || is_main) tm[i] += ms; }
static void run_collected(uint64_t rsp) {
    if (!collecting) return;
    collecting = 0;
    double t0 = now_ms();
    make_groups();
    /* split the groups into nthreads ranges of about equal agent counts */
    int per = (nagents + nthreads - 1) / nthreads, g = 0;
    for (int t = 0; t < nthreads; t++) {
        w[t].first = g;
        int n = 0;
        while (g < ngroups && (n < per || t == nthreads - 1)) { n += group_start[g + 1] - group_start[g]; g++; }
        w[t].last = g;
    }
    uint32_t main_seed = wn_rand_seed;
    frame_seed = main_seed;
    static unsigned long rounds;
    if (++rounds % 200 == 0) {
        fprintf(stderr, "[par] round %lu: %d agents, %d groups, tick2 phase %.2f ms/frame, ranges", rounds, nagents, ngroups, phase_ms / 200);
        phase_ms = 0;
        for (int t = 0; t < nthreads; t++) fprintf(stderr, " [%d,%d)", w[t].first, w[t].last);
        fprintf(stderr, "\n[par] main thread per frame: FrameMove %.2f, Agent::tick %.2f, physics %.2f ms\n", tm[0] / 200, tm[1] / 200, tm[2] / 200);
        memset(tm, 0, sizeof tm);
    }
    in_parallel = 1;
    pthread_mutex_lock(&mu);
    finished = 0;
    generation++;
    pthread_cond_broadcast(&go);
    pthread_mutex_unlock(&mu);
    is_main = 1;
    run_groups(w[0].first, w[0].last, rsp - 0x800);
    /* then serve the workers' main-thread calls until they are done */
    for (;;) {
        serve_main(rsp - 0x10000);
        pthread_mutex_lock(&mu);
        int all = finished >= (unsigned)(nthreads - 1);
        pthread_mutex_unlock(&mu);
        if (all) break;
        sched_yield();
    }
    serve_main(rsp - 0x10000);
    in_parallel = 0;
    /* the main thread's sequence moves on as if it had drawn once per agent */
    wn_rand_seed = main_seed;
    for (int i = 0; i < nagents; i++) wn_rand_seed = wn_rand_seed * 0x343fdu + 0x269ec3u;
    nagents = 0;
    phase_ms += now_ms() - t0;
}
uint64_t __wrap_f_10768b0(uint64_t rdi, uint64_t rsi, uint64_t rsp) { run_collected(rsp); return __real_f_10768b0(rdi, rsi, rsp); }
void __wrap_f_fefed0(uint64_t rdi, uint64_t rsi, uint64_t rsp) { run_collected(rsp); __real_f_fefed0(rdi, rsi, rsp); }
void __wrap_f_ef2710(uint64_t rdi, uint64_t rsp) { run_collected(rsp); __real_f_ef2710(rdi, rsp); }
wn_ret_rax_xmm0_xmm1 __wrap_f_e02f40(uint64_t rdi, uint64_t rsi, uint64_t rsp, v4f xmm0) { run_collected(rsp); return __real_f_e02f40(rdi, rsi, rsp, xmm0); }
wn_ret_xmm0_xmm1 __wrap_f_fbfe10(uint64_t rdi, uint64_t rsi, uint64_t rsp, v4f xmm0) {
    wn_ret_xmm0_xmm1 r = __real_f_fbfe10(rdi, rsi, rsp, xmm0);
    run_collected(rsp);
    return r;
}

/* shared state touched by tick2: one at a time while the loop runs in parallel */
wn_ret_rdx_xmm0 __wrap_f_e23170(uint64_t rdi, uint64_t rsi, uint64_t rdx, uint64_t rsp) {
    if (!in_parallel) return __real_f_e23170(rdi, rsi, rdx, rsp);
    LOCK();
    wn_ret_rdx_xmm0 r = __real_f_e23170(rdi, rsi, rdx, rsp);
    UNLOCK();
    return r;
}
wn_ret_rax_rdx_xmm0_xmm1 __wrap_f_1096ff0(uint64_t rdi, uint64_t rsp) {
    if (!in_parallel) return __real_f_1096ff0(rdi, rsp);
    LOCK();
    wn_ret_rax_rdx_xmm0_xmm1 r = __real_f_1096ff0(rdi, rsp);
    UNLOCK();
    return r;
}

/* Havok world, corpses, network events, errors (generated list) */
#include "wn_par_locked.h"

#include "wn_par_timing.h"
