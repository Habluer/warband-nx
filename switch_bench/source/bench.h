#pragma once
#include "scene.h"

void bench_stats(const double *v, int n, double *avg, double *p95);
void gl_bench_run(const scene_data *sc, gfx_result *per_mesh, gfx_result *batched);
void dk_bench_run(const scene_data *sc, gfx_result *per_mesh, gfx_result *batched);

// progress trace, appended to sdmc:/warband_bench.txt immediately (survives crashes)
void bench_log(const char *fmt, ...);
