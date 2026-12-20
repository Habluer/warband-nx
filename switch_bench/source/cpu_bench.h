#pragma once
#include <stdint.h>

typedef struct {
    double skel_ms, scene_ms, ai_ms; // per simulated frame (150 agents)
    float checksum;
} cpu_result;

void cpu_bench_run(cpu_result *r, uint64_t (*now_ns)(void));
