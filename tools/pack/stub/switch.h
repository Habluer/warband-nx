/* host stand-ins for what runtime/nx/wn_nx_pack.c uses of libnx (pack_test.c) */
#pragma once
#include <stdint.h>
#include <time.h>
static inline uint64_t armGetSystemTick(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec; }
static inline uint64_t armTicksToNs(uint64_t t) { return t; }
