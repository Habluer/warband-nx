// Host (x86-64) runner for the same CPU kernels as the Switch build.
#include <stdio.h>
#include <time.h>
#include "../source/cpu_bench.h"

static uint64_t now_ns(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000ull + t.tv_nsec;
}

int main(void) {
    for (int run = 0; run < 3; run++) {
        cpu_result r;
        cpu_bench_run(&r, now_ns);
        printf("run %d: skel %.3f ms  scene %.3f ms  ai %.3f ms  total %.3f ms  checksum %.3f\n", run,
               r.skel_ms, r.scene_ms, r.ai_ms, r.skel_ms + r.scene_ms + r.ai_ms, r.checksum);
    }
    return 0;
}
