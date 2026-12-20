/* frame statistics (wn_nx_prof.c) */
#pragma once
#include <stdint.h>

#define WNX_HIST 400    /* frame-time histogram, 0.5 ms buckets up to 200 ms */
typedef struct {
    uint64_t frames;
    double frame_ms, gl_ms, swap_ms, worst_ms;      /* cumulative since start (worst: since the last reset) */
    uint32_t hist[WNX_HIST];
} wnx_prof_totals;
extern wnx_prof_totals wnx_prof_run;

int wnx_prof_thread(const char *name);       /* register the calling thread, returns its index */
void wnx_prof_set_logic(int i);
uint64_t wnx_prof_ticks(void);
double wnx_prof_ms(uint64_t ticks);
void wnx_prof_cpu(double *logic, double *render, double *other);
