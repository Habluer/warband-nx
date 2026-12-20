/* Probe 5 (stage C): inclusive time per frame of the skeleton and render-list functions of a battle (linked with
 * --wrap of each, build/Makefile PROBE=5; wrappers generated into wn_par_probe5.h). Calls from the same
 * translation unit of the lifted code are not wrapped, so the numbers are lower bounds. Every 10 s: ms per
 * second and calls per second of each, to stderr. */
#include <stdint.h>
#include <stdio.h>
#include <time.h>
#include "wn_decls.h"
#include "wn_par_probe5_names.h"

static double tm_ms[TM_N], t_last, tm_total[TM_N];
/* the benchmark (wn_nx_bench.c): inclusive ms of each function since the start, to subtract per battle */
int wnx_parts(const char *const **names, double *totals) {
    for (int i = 0; i < TM_N; i++) totals[i] = tm_total[i];
    *names = tm_names;
    return TM_N;
}
static unsigned long tm_n[TM_N];
static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
/* Switch builds (build/Makefile.nx PROFILE=1): on only with sdmc:/switch/warband/profile.cfg */
static int tm_on = -1;
static void tm_add(int k, double ms) {
#ifdef __SWITCH__
    if (tm_on < 0) { FILE *f = fopen("sdmc:/switch/warband/profile.cfg", "r"); tm_on = f != NULL; if (f) fclose(f); }
    if (!tm_on) return;
#endif
    __atomic_fetch_add(&tm_n[k], 1, __ATOMIC_RELAXED);
    tm_ms[k] += ms;
    tm_total[k] += ms;
    double t = now_ms();
    if (!t_last) t_last = t;
    if (t - t_last < 10000) return;
    for (int i = 0; i < TM_N; i++) {
        fprintf(stderr, "[probe5] %-36s %8.0f calls/s %8.2f ms/s\n", tm_names[i], tm_n[i] * 1000.0 / (t - t_last), tm_ms[i] * 1000.0 / (t - t_last));
        tm_n[i] = 0; tm_ms[i] = 0;
    }
    t_last = t;
}
#include "wn_par_probe5.h"
