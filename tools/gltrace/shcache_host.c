/* GLPLAY_SHCACHE=1 on the host: runtime/nx/wn_nx_shcache.c (compiles and links waiting for the first use) in front
 * of the replayer's GL, through shim/glad/glad.h - the frames must come out the same as without it */
#include <stdint.h>
#include <stdlib.h>
#include <time.h>
#include "glad/glad.h"
#define GLAD_DEF(ret, name, params) ret(*glad_gl##name) params;
GLAD_FUNCS(GLAD_DEF)
uint64_t wnx_prof_ticks(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec; }
double wnx_prof_ms(uint64_t ticks) { return (double)ticks / 1e6; }
void shcache_host_load(void *(*load)(const char *)) {
    extern void wnx_shcache_report(void);
    atexit(wnx_shcache_report);
#define GLAD_LOAD(ret, name, params) glad_gl##name = (ret(*) params)load("gl" #name);
    GLAD_FUNCS(GLAD_LOAD)
}
