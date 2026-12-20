/* Benchmark mode: with a bench.cfg in the game directory (Switch) or WN_BENCH_CFG=<file> (Linux test builds)
 * the game plays fixed Custom Battles by itself and measures them, then exits.
 *   armies=60,100     men per side, one battle each (default 60,100: 120 and 200 in total)
 *   warmup=10         seconds after the battle starts before measuring
 *   seconds=60        measured seconds per battle
 *   parallel=both     builds with parallel logic (wn_par_*.c): each battle with it on, then off (or on / off)
 *   a2=both           PAR_RENDER builds: each battle with the object renders on several cores, then without
 *                     (wn_par_render.c only; the rest of the parallel logic as it is)
 * Per battle: main menu -> Custom Battle -> both Army Size sliders (a tap on the slider sets the value) ->
 * Start; measure; Tab -> "Give up the fight?" Yes -> Continue -> main menu. Default factions, map and army
 * composition. Results go to bench_result.txt next to bench.cfg (and to the log); bench.cfg is then renamed
 * to bench.cfg.done so that the next launch is a normal game.
 * Driven once per frame from the input layer (wn_nx_input.c) on the logic thread. Coordinates are for the
 * 1280x720 window. */
#include <SDL2/SDL.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "wn_nx_prof.h"
#include <unistd.h>
#include <sys/time.h>
#include <time.h>
#include "wn_image.h"
#include "wn_rt.h"

void wnx_input_tap(int x, int y);
void wnx_win_size(int *w, int *h);      /* wn_nx_input.c */

/* a tap given in 1280x720 coordinates, scaled to the window */
static void tap(int x, int y) {
    int w, h;
    wnx_win_size(&w, &h);
    wnx_input_tap(x * w / 1280, y * h / 720);
}
void wnx_input_key(int sc, int down);
#ifndef WN_BENCH_TAG      /* the Mesa build (no variant): det_init and the rest use it too */
#define WN_BENCH_TAG ""
#endif
int wnx_input_relative(void);

#ifdef __SWITCH__
#ifdef WN_DKGL      /* the deko3d build has its own: both builds can be benchmarked from one upload */
#ifndef WN_BENCH_TAG      /* a variant build (build/Makefile.nx VARIANT=): files of its own */
#define WN_BENCH_TAG ""
#endif
#define CFG WN_NX_GAMEDIR "bench_dk" WN_BENCH_TAG ".cfg"
#define OUT WN_NX_GAMEDIR "bench_result_dk" WN_BENCH_TAG ".txt"
#else
#define CFG WN_NX_GAMEDIR "bench.cfg"
#define OUT WN_NX_GAMEDIR "bench_result.txt"
#endif
#define RGL "rgl_log.txt"
#endif

static int state = -1, nar, cur, warmup = 10, seconds = 60;
static int armies[16], par_mode[16], a2_mode[16], diag_mode[16];     /* -1 = as built, 1 = on, 0 = off */
int wn_par_enabled = 1;      /* read by runtime/wn_par_skel.c and wn_par_render.c */
int wn_par_render_enabled = 1;      /* read by runtime/wn_par_render.c */
static uint32_t t_at;
static char outpath[512], cfg_path[512];
static struct {
    wnx_prof_totals p;
    double logic, render, other;
    uint32_t ticks;
} snap;

/* Army Size slider: value at x (measured on the 1280x720 custom battle screen, player side) */
static int slider_x(int men) {
    static const int tab[][2] = {{25, 125}, {33, 140}, {41, 155}, {49, 170}, {57, 185}, {65, 200}, {95, 230},
                                 {135, 260}, {200, 310}};
    if (men <= 25) return 125;
    for (int i = 1; i < 9; i++)
        if (men <= tab[i][0])
            return tab[i - 1][1] + (men - tab[i - 1][0]) * (tab[i][1] - tab[i - 1][1]) / (tab[i][0] - tab[i - 1][0]);
    return 310;
}

static inline int det_on(void);
static int load_cfg(void) {
    const char *cfg;
#ifdef __SWITCH__
    cfg = CFG;
    snprintf(outpath, sizeof outpath, "%s", OUT);
#else
    cfg = getenv("WN_BENCH_CFG");
    if (!cfg) return 0;
    snprintf(outpath, sizeof outpath, "%s", cfg);
    char *sl = strrchr(outpath, '/');
    snprintf(sl ? sl + 1 : outpath, sizeof outpath - (size_t)(sl ? sl + 1 - outpath : 0), "bench_result.txt");
#endif
    FILE *f = fopen(cfg, "r");
    if (!f) return 0;
    snprintf(cfg_path, sizeof cfg_path, "%s", cfg);
    char line[256];
    nar = 0;
    for (int i = 0; i < 16; i++) par_mode[i] = a2_mode[i] = diag_mode[i] = -1;
    armies[nar++] = 60; armies[nar++] = 100;
    int custom = 0;
    while (fgets(line, sizeof line, f)) {
        if (!strncmp(line, "armies=", 7)) {
            nar = 0;
            custom = 1;
            for (char *p = line + 7; *p && nar < 8;) {     /* at most 8: parallel=both doubles them */
                armies[nar++] = atoi(p);
                p = strchr(p, ',');
                if (!p) break;
                p++;
            }
        } else if (!strncmp(line, "parallel=", 9)) {
            int both = !strncmp(line + 9, "both", 4), on = !strncmp(line + 9, "on", 2);
            int n = nar;
            for (int i = n - 1; i >= 0; i--) {
                if (both) { armies[2 * i] = armies[2 * i + 1] = armies[i]; par_mode[2 * i] = 1; par_mode[2 * i + 1] = 0; }
                else par_mode[i] = on;
            }
            if (both) nar = 2 * n;
        } else if (!strncmp(line, "a2=", 3)) {
            int both = !strncmp(line + 3, "both", 4), on = !strncmp(line + 3, "on", 2);
            int n = nar;
            for (int i = n - 1; i >= 0; i--) {
                if (both) {
                    armies[2 * i] = armies[2 * i + 1] = armies[i]; par_mode[2 * i] = par_mode[2 * i + 1] = par_mode[i];
                    a2_mode[2 * i] = 1; a2_mode[2 * i + 1] = 0;
                } else a2_mode[i] = on;
            }
            if (both) nar = 2 * n;
        } else if (!strncmp(line, "diag=", 5)) {      /* diagnostic battles (wn_nx_diag.c): both = each battle clean, then diagnostic */
            int both = !strncmp(line + 5, "both", 4), on = !strncmp(line + 5, "on", 2);
            int n = nar;
            for (int i = n - 1; i >= 0; i--) {
                if (both) {
                    armies[2 * i] = armies[2 * i + 1] = armies[i]; par_mode[2 * i] = par_mode[2 * i + 1] = par_mode[i];
                    a2_mode[2 * i] = a2_mode[2 * i + 1] = a2_mode[i];
                    diag_mode[2 * i] = 0; diag_mode[2 * i + 1] = 1;
                } else diag_mode[i] = on;
            }
            if (both) nar = 2 * n;
        } else if (!strncmp(line, "warmup=", 7)) warmup = atoi(line + 7);
        else if (!strncmp(line, "seconds=", 8)) seconds = atoi(line + 8);
    }
    fclose(f);
    (void)custom;
    /* used up now, not at the end: a benchmark left half-way (the game quit, a crash) used to run again at every
     * launch, tapping the menus by itself (12-12: the cursor "jumped" in the player's games) */
    (void)det_on();      /* det= of the same file, read before it goes */
    {
        char done[600];
        snprintf(done, sizeof done, "%s.done", cfg_path);
        remove(done);
        rename(cfg_path, done);
        snprintf(cfg_path, sizeof cfg_path, "%s", done);
    }
    fprintf(stderr, "[wn] bench: %d battles, warmup %d s, %d s each\n", nar, warmup, seconds);
    FILE *o = fopen(outpath, "w");
    if (o) fclose(o);
    return nar > 0;
}

static int rgl_finished(void) {
#ifdef __SWITCH__
    FILE *f = fopen(RGL, "r");
#else
    FILE *f = fopen("rgl_log.txt", "r");
#endif
    if (!f) return 0;
    char buf[4096];
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, n > (long)sizeof buf - 1 ? n - (long)sizeof buf + 1 : 0, SEEK_SET);
    size_t k = fread(buf, 1, sizeof buf - 1, f);
    buf[k] = 0;
    fclose(f);
    return strstr(buf, "Finished All") != NULL;
}

int wnx_parts(const char *const **names, double *totals) __attribute__((weak));     /* wn_par_probe5.c (PROFILE=1) */
static double parts0[64];
void wnx_sample_begin(int diag);     /* wn_nx_prof.c: the console's sampling profiler (diagnostic battles, or sample.cfg on the card) */
void wnx_sample_end(int n);
#ifndef __SWITCH__
extern volatile int wn_sample_gate;      /* runtime/wn_main.c: WN_SAMPLE only in the measured seconds */
#endif
extern volatile int wnx_diag;      /* wn_nx_diag.c */
void wnx_diag_begin(void);
void wnx_diag_report(FILE *o, double frames);
int wnx_prof_nthreads(void);
const char *wnx_prof_name(int i);
double wnx_prof_thread_ms(int i);
static double th0[48];
static void take(void) {
    wnx_diag = diag_mode[cur] == 1;
    if (wnx_diag) wnx_diag_begin();
    for (int i = 0; i < wnx_prof_nthreads() && i < 48; i++) th0[i] = wnx_prof_thread_ms(i);
    wnx_sample_begin(wnx_diag);
#ifndef __SWITCH__
    if (getenv("WN_SAMPLE_BENCH")) wn_sample_gate = 1;
#endif
    if (wnx_parts) { const char *const *nm; wnx_parts(&nm, parts0); }
    snap.p = wnx_prof_run;
    wnx_prof_cpu(&snap.logic, &snap.render, &snap.other);
    snap.ticks = SDL_GetTicks();
    wnx_prof_run.worst_ms = 0;
}

static double pct(const uint32_t *h, uint64_t n, double q) {
    uint64_t want = (uint64_t)(n * q), acc = 0;
    for (int i = 0; i < WNX_HIST; i++) { acc += h[i]; if (acc > want) return (i + 1) * 0.5; }
    return WNX_HIST * 0.5;
}

static void report(int men) {
    wnx_sample_end(cur);
#ifndef __SWITCH__
    if (getenv("WN_SAMPLE_BENCH")) wn_sample_gate = 0;
#endif
    wnx_prof_totals e = wnx_prof_run;
    double logic, render, other;
    wnx_prof_cpu(&logic, &render, &other);
    uint64_t n = e.frames - snap.p.frames;
    uint32_t h[WNX_HIST];
    for (int i = 0; i < WNX_HIST; i++) h[i] = e.hist[i] - snap.p.hist[i];
    double wall = (SDL_GetTicks() - snap.ticks) / 1000.0, f = n ? (double)n : 1;
    char line[600];
    snprintf(line, sizeof line,
             "battle %dv%d (%d men)%s%s%s: %.1f s, %llu frames, %.1f fps | frame ms avg %.2f p50 %.1f p90 %.1f p99 %.1f worst %.1f"
             " | per frame ms: logic %.2f, render %.2f (gl %.2f), swap wait %.2f, other threads %.2f",
             men, men, 2 * men, par_mode[cur] < 0 ? "" : par_mode[cur] ? ", parallel logic on" : ", parallel logic off",
             a2_mode[cur] < 0 ? "" : a2_mode[cur] ? ", object renders on cores" : ", object renders on one thread",
             diag_mode[cur] < 0 ? "" : diag_mode[cur] ? " [diagnostic: profiler, timeline and counters on - not the honest frame rate]" : " [clean]", wall, (unsigned long long)n, n / wall, (e.frame_ms - snap.p.frame_ms) / f,
             pct(h, n, 0.5), pct(h, n, 0.9), pct(h, n, 0.99), e.worst_ms, (logic - snap.logic) / f,
             (render - snap.render) / f, (e.gl_ms - snap.p.gl_ms) / f, (e.swap_ms - snap.p.swap_ms) / f,
             (other - snap.other) / f);
    fprintf(stderr, "[wn] bench %s\n", line);
    FILE *o = fopen(outpath, "a");
    if (o) { fprintf(o, "%s\n", line); fclose(o); }
    {   /* the slow frames: 1% low (the frame rate of the slowest 1% of frames), hitches, the histogram */
        uint64_t want = n / 100 ? n / 100 : 1, got = 0;
        double sum = 0;
        for (int i = WNX_HIST - 1; i >= 0 && got < want; i--) {
            uint64_t take_ = h[i] < want - got ? h[i] : want - got;
            sum += take_ * (i + 0.75) * 0.5;      /* the bucket's middle */
            got += take_;
        }
        double p50 = pct(h, n, 0.5);
        uint64_t hitch = 0, over50 = 0;
        for (int i = 0; i < WNX_HIST; i++) { if ((i + 1) * 0.5 > 2 * p50) hitch += h[i]; if (i * 0.5 >= 50) over50 += h[i]; }
        char hl[2600];
        int k = snprintf(hl, sizeof hl, "  slow frames: 1%% low %.1f fps (slowest 1%% average %.1f ms); frames over twice the median %llu, over 50 ms %llu; histogram (ms:frames)",
                         got ? 1000.0 / (sum / got) : 0, got ? sum / got : 0, (unsigned long long)hitch, (unsigned long long)over50);
        for (int i = 0; i < WNX_HIST && k < (int)sizeof hl - 24; i++) if (h[i]) k += snprintf(hl + k, sizeof hl - (size_t)k, " %.1f:%u", i * 0.5, h[i]);
        fprintf(stderr, "[wn] bench%s\n", hl);
        o = fopen(outpath, "a");
        if (o) { fprintf(o, "%s\n", hl); fclose(o); }
        k = snprintf(hl, sizeof hl, "  CPU per thread, ms per frame:");
        for (int i = 0; i < wnx_prof_nthreads() && i < 48; i++) {
            double ms = (wnx_prof_thread_ms(i) - th0[i]) / f;
            if (ms >= 0.01) k += snprintf(hl + k, sizeof hl - (size_t)k, " %s %.2f;", wnx_prof_name(i), ms);
        }
        fprintf(stderr, "[wn] bench%s\n", hl);
        o = fopen(outpath, "a");
        if (o) { fprintf(o, "%s\n", hl); fclose(o); }
    }
    if (wnx_diag) {
        o = fopen(outpath, "a");
        wnx_diag_report(o, f);
        if (o) fclose(o);
        wnx_diag = 0;
    }
    if (wnx_parts) {     /* the parts of the logic, ms per frame (inclusive: a part includes the parts it calls) */
        const char *const *nm;
        double t[64];
        int k = wnx_parts(&nm, t);
        char pl[2000];
        int len = snprintf(pl, sizeof pl, "  parts, ms per frame:");
        for (int i = 0; i < k && i < 64; i++) {
            double ms = (t[i] - parts0[i]) / f;
            if (ms >= 0.05) len += snprintf(pl + len, sizeof pl - (size_t)len, " %s %.2f;", nm[i], ms);
        }
        fprintf(stderr, "[wn] bench%s\n", pl);
        o = fopen(outpath, "a");
        if (o) { fprintf(o, "%s\n", pl); fclose(o); }
    }
}


/* ---------------------------------------------------------------- deterministic mode (det=1 in the bench cfg)
 * For comparing builds (e.g. PGO vs plain) bit for bit: the game's clocks (SDL_GetTicks,
 * SDL_GetPerformanceCounter, time, gettimeofday, clock: its only time imports, runtime/nx/wn_platform.h) advance
 * by exactly 1/60 s per frame of the input layer, so every frame's dt, every seed taken from the time and every
 * timed step of this script fall on the same frame in every run. From the battle's start to its end the state of
 * all agents (the Agent objects without their pointer fields, det_mask) and the logic thread's random seed are
 * hashed every frame into det<tag>.txt: "frame agents seed hash". */
static int det = -1, det_dump;
static uint64_t det_frame;
static FILE *det_out;
static char det_path[512];
static void det_init(void) {
    const char *cfg;
#ifdef __SWITCH__
    cfg = CFG;
    snprintf(det_path, sizeof det_path, "%s", WN_NX_GAMEDIR "det_dk" WN_BENCH_TAG ".txt");
#else
    cfg = getenv("WN_BENCH_CFG");
    if (!cfg) { det = 0; return; }
    snprintf(det_path, sizeof det_path, "%s", cfg);
    char *sl = strrchr(det_path, '/');
    snprintf(sl ? sl + 1 : det_path, sizeof det_path - (size_t)(sl ? sl + 1 - det_path : 0), "det.txt");
#endif
    det = 0;
    FILE *f = fopen(cfg, "r");
    if (!f) return;
    char line[256];
    while (fgets(line, sizeof line, f)) {
        if (!strncmp(line, "det=", 4)) det = atoi(line + 4) > 0;
        if (!strncmp(line, "det_dump=", 9)) det_dump = atoi(line + 9);
    }
    fclose(f);
    if (det) fprintf(stderr, "[wn] det: deterministic clocks (1/60 s per frame), state hashes to %s\n", det_path);
}
static inline int det_on(void) { if (det < 0) det_init(); return det; }
#define DET_HZ 60
/* the virtual time in microseconds, one clock for all threads: 1/60 s per frame, plus 1 us per clock read of the
 * game's main thread (the first to read one; it runs the frames) within the frame, so that a loop of the main
 * thread waiting for the time to pass without frames (start-up, loading) still ends; other threads' reads do
 * not move it, so the main thread sees the same times in every run */
static uint64_t det_main_calls, det_calls_frame;
static __thread int det_thread;     /* 1: the game's main thread */
static int det_main_claimed;
static int det_this_thread(void) {     /* claimed by det_start, which runs in the main thread's frame */
    if (!det_thread) det_thread = __sync_bool_compare_and_swap(&det_main_claimed, 0, 1) ? 1 : -1;
    return det_thread > 0;
}
static int det_live;     /* the virtual clocks run from the main menu on (with them the loading hung: its threads
                          * wait for real time); they continue from the real values of that moment (a jump made the
                          * game catch up thousands of seconds), only time() starts from a fixed date */
static uint64_t det_frame0, det_mframe0, det_base_ticks_ms, det_base_perf, det_base_clock_us;
static int64_t det_base_tod_us;
#define DET_EPOCH 1900000000ll          /* time(): 2030-03-17 */
static uint64_t det_us(void) {     /* microseconds since the clocks took over */
    uint64_t f = det_frame - det_frame0;
    if (det_this_thread()) {
        if (f != det_calls_frame) { det_calls_frame = f; det_main_calls = 0; }
        return f * 1000000 / DET_HZ + det_main_calls++;
    }
    return f * 1000000 / DET_HZ + (det_calls_frame == f ? det_main_calls : 0);
}
uint64_t wnx_det_SDL_GetTicks(void) { return det_live ? (uint32_t)(det_base_ticks_ms + det_us() / 1000) : SDL_GetTicks(); }
uint64_t wnx_det_SDL_GetPerformanceCounter(void) {
    if (!det_live) return SDL_GetPerformanceCounter();
    uint64_t us = det_us(), fq = SDL_GetPerformanceFrequency();
    return det_base_perf + us / 1000000 * fq + us % 1000000 * fq / 1000000;
}
int wnx_det_time_us(int64_t *us, int which) {     /* wn_nx_libc.c: 0 clock, 1 gettimeofday; 2 time */
    if (!det_live) return 0;
    *us = (which == 0 ? (int64_t)det_base_clock_us : which == 1 ? det_base_tod_us : DET_EPOCH * 1000000) + (int64_t)det_us();
    return 1;
}
long wnx_clock(void);
int wnx_gettimeofday(struct timeval *tv, void *tz);
/* the game's threads' random seeds (thread-local since the lifter made vc_rand_seed per thread): det mode sets them all */
static uint32_t *det_seeds[64];
static int det_nseeds;
void wnx_det_seed_register(uint32_t *p) { int i = __sync_fetch_and_add(&det_nseeds, 1); if (i < 64) det_seeds[i] = p; }
static void det_seed_all(uint32_t v) {
    wn_rand_seed = v;
    for (int i = 0; i < det_nseeds && i < 64; i++) *(volatile uint32_t *)det_seeds[i] = v;
}
static void det_start(void) {
    det_frame0 = det_frame;
    det_base_ticks_ms = SDL_GetTicks();
    det_base_perf = SDL_GetPerformanceCounter();
    det_base_clock_us = (uint64_t)wnx_clock();
    struct timeval tv; wnx_gettimeofday(&tv, NULL);
    det_base_tod_us = (int64_t)tv.tv_sec * 1000000 + tv.tv_usec;
    det_this_thread();      /* the main thread (this runs in its frame) */
    det_seed_all(12345);     /* the game's random seeds: not the ones the loading left */
    extern int wn_fmod_det;
    wn_fmod_det = 1;
    __sync_synchronize();
    det_live = 1;
    fprintf(stderr, "[wn] det: virtual clocks from now on (frame %llu), random seed reset\n", (unsigned long long)det_frame);
}
long wnx_time(long *t) {
    int64_t us;
    long r = wnx_det_time_us(&us, 2) ? (long)(us / 1000000) : (long)time(NULL);
    if (t) *t = r;
    return r;
}
static uint32_t now_ms(void) { return det_on() ? (uint32_t)(det_frame * 1000 / DET_HZ) : SDL_GetTicks(); }

#define AGENT_SIZE 0x94c0
#include "wn_nx_detmask.h"      /* det_mask[]: dword offsets in an Agent that hold pointers (learned on the host) */

static uint64_t det_agents(int *n) {
    uint64_t mission = *(uint64_t *)(uintptr_t)S(0x40f5b40);     /* cur_mission */
    *n = 0;
    if (!mission) return 0;
    int count = *(int32_t *)(uintptr_t)(mission + 0x8);
    uint64_t chunks = *(uint64_t *)(uintptr_t)(mission + 0x28);
    if (count <= 0 || count > 4096 || !chunks) return 0;
    *n = count;
    return chunks;
}
static uint8_t det_skip[AGENT_SIZE / 4];
static void det_frame_hash(uint64_t bframe) {
    static int mask_ready;
    if (!mask_ready) { for (unsigned i = 0; i < sizeof det_mask / sizeof det_mask[0]; i++) if (det_mask[i] / 4 < AGENT_SIZE / 4) det_skip[det_mask[i] / 4] = 1; mask_ready = 1; }
    int n;
    uint64_t chunks = det_agents(&n);
    uint64_t h = 1469598103934665603ull;
    for (int i = 0; i < n; i++) {
        const uint32_t *a = (const uint32_t *)(uintptr_t)(*(uint64_t *)(uintptr_t)(chunks + (uint64_t)(i >> 4) * 8) + (uint64_t)(i & 15) * AGENT_SIZE);
        for (int k = 0; k < AGENT_SIZE / 4; k++) if (!det_skip[k]) { h ^= a[k]; h *= 1099511628211ull; }
    }
    if (!det_out) det_out = fopen(det_path, cur ? "a" : "w");
    if (det_out) {
        fprintf(det_out, "%d %llu %d %08x %016llx\n", cur, (unsigned long long)bframe, n, wn_rand_seed, (unsigned long long)h);
        if (bframe % 600 == 599) { fflush(det_out); fsync(fileno(det_out)); }
    }
#ifndef __SWITCH__
    if (det_dump && (bframe <= 2 || bframe == 60 || bframe == 300 || bframe == 900)) {     /* raw Agent objects, for learning det_mask */
        char p[600];
        snprintf(p, sizeof p, "%s.dump%d_%llu", det_path, cur, (unsigned long long)bframe);
        FILE *f = fopen(p, "wb");
        if (f) {
            for (int i = 0; i < n; i++) fwrite((void *)(uintptr_t)(*(uint64_t *)(uintptr_t)(chunks + (uint64_t)(i >> 4) * 8) + (uint64_t)(i & 15) * AGENT_SIZE), 1, AGENT_SIZE, f);
            fclose(f);
        }
    }
#endif
}
static void det_close(void) {
    if (det_out) { fflush(det_out); fsync(fileno(det_out)); fclose(det_out); det_out = NULL; }
}

/* 10 consecutive seconds with at least 50 frames each, after 20 s: the loading screen is over */
static int menu_settled(void) {
    static uint64_t last_frames;
    static int good;
    uint64_t f = wnx_prof_run.frames;
    int ok = now_ms() > 20000 && f - last_frames >= 50;
    last_frames = f;
    good = ok ? good + 1 : 0;
    return good >= 10;
}

#define AT(ms) (t_at = now_ms() + (ms))
#define DUE() ((int32_t)(now_ms() - t_at) >= 0)

void wnx_bench_frame(void) {
    extern int wnx_tour_frame(void) __attribute__((weak));     /* wn_nx_tour.c: the tour instead of the benchmark */
    if (wnx_tour_frame && wnx_tour_frame()) return;
    if (det_on()) {
        det_frame++;
        extern void wn_fmod_det_tick(int hz);
        if (det_live) wn_fmod_det_tick(DET_HZ);
    }
    if (state == -1) state = load_cfg() ? 0 : -2;
    if (state < 0) return;
    static uint32_t last_check;
    static uint64_t battle_frame;
    if (det && (state == 6 || state == 7)) det_frame_hash(battle_frame++);
#ifndef __SWITCH__
    if (det && det_dump && det_mframe0 && state == 5 && det_frame - det_mframe0 < 70) {     /* every frame of the mission's start */
        int n; uint64_t chunks = det_agents(&n);
        char p[600];
        snprintf(p, sizeof p, "%s.m%03llu", det_path, (unsigned long long)(det_frame - det_mframe0));
        FILE *f = fopen(p, "wb");
        if (f) {
            fwrite(&wn_rand_seed, 4, 1, f);
            for (int i = 0; i < n; i++) fwrite((void *)(uintptr_t)(*(uint64_t *)(uintptr_t)(chunks + (uint64_t)(i >> 4) * 8) + (uint64_t)(i & 15) * AGENT_SIZE), 1, AGENT_SIZE, f);
            fclose(f);
        }
    }
#endif
    if (det && det_live && state >= 4 && state <= 5) {     /* the mission appears: the seed again, before its agents spawn */
        static uint64_t seen_mission;
        uint64_t m = *(uint64_t *)(uintptr_t)S(0x40f5b40);
        if (m && m != seen_mission) {
            int n; det_agents(&n);
            det_seed_all(54321);
            seen_mission = m;
            det_mframe0 = det_frame;
            fprintf(stderr, "[wn] det: mission at frame %llu (%d agents), random seed reset\n", (unsigned long long)det_frame, n);
        }
    }
    switch (state) {
    case 0:     /* loading: wait for "Finished All" */
        if (now_ms() - last_check < 1000) return;
        last_check = now_ms();
        if (det) {      /* rgl_log's timing is the real one: only the frame count decides */
            if (menu_settled()) { fprintf(stderr, "[wn] bench: main menu reached (det: frame %llu)\n", (unsigned long long)det_frame); det_start(); AT(3000); state = 1; }
            return;
        }
        /* rgl_log.txt may sit in a stdio buffer (newlib): also start once the menu has run smoothly for 10 s
         * (60 good frames per second, measured by the input layer's frame count) */
        if (rgl_finished() || menu_settled()) {
            fprintf(stderr, "[wn] bench: main menu reached (%s)\n", rgl_finished() ? "rgl_log" : "frame times");
            AT(3000); state = 1;
        }
        return;
    case 1:
        if (DUE()) {
            if (par_mode[cur] >= 0) wn_par_enabled = par_mode[cur];
            if (a2_mode[cur] >= 0) wn_par_render_enabled = a2_mode[cur];
            tap(186, 405); AT(8000); state = 2;     /* Custom Battle (the Mesa build needs longer than 4 s: its 2nd battle kept the 1st army size) */
        }
        return;
    case 2: if (DUE()) { tap(slider_x(armies[cur]), 638); AT(1000); state = 3; } return;
    case 3: if (DUE()) { tap(826 + slider_x(armies[cur]), 638); AT(1000); state = 4; } return;
    case 4: if (DUE()) { tap(532, 690); AT(180000); state = 5; } return;          /* Start */
    case 5:     /* wait for the battle: the game captures the mouse */
        if (wnx_input_relative()) {
            AT(warmup * 1000); state = 6; battle_frame = 0;
            if (det) fprintf(stderr, "[wn] det: battle started at frame %llu\n", (unsigned long long)det_frame);
        }
        else if (DUE()) { fprintf(stderr, "[wn] bench: battle did not start\n"); state = 10; }
        return;
    case 6: if (DUE()) { take(); AT(seconds * 1000); state = 7; } return;
    case 7: if (DUE()) { report(armies[cur]); if (det) { det_close(); state = 10; return; }      /* det: one battle (leaving it hangs: its unloading waits for real time) */
         wnx_input_key(SDL_SCANCODE_TAB, 1); AT(200); state = 8; } return;
    case 8: if (DUE()) { wnx_input_key(SDL_SCANCODE_TAB, 0); AT(3000); state = 9; } return;
    case 9: if (DUE()) { tap(532, 464); AT(5000); state = 11; } return;            /* Yes */
    case 11: if (DUE()) { tap(430, 484); AT(15000); state = ++cur < nar ? 1 : 10; } return;   /* Continue */
    case 10: {
        /* the next launch is a normal game */
        det_close();
        fprintf(stderr, "[wn] bench: done\n");
#ifdef WN_PGO      /* the profile-recording build (build/Makefile.nx PGO=gen): the counters to sdmc:/switch/warband/pgo */
        extern void __gcov_dump(void);
        __gcov_dump();
        fprintf(stderr, "[wn] PGO: profile written\n");
#endif
        fflush(NULL);
#ifdef __SWITCH__
        extern void wnx_exit_process(int) __attribute__((noreturn));
        wnx_exit_process(0);
#endif
        exit(0);
    }
    }
}
