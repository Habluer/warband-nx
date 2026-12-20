/* dkmock.c's interface for the GL layer (wn_dkgl.c, built with -DDKGL_MOCK) and the host replayer */
#pragma once
#include <stdint.h>
void dkmock_alloc(uint64_t gpu, uint64_t size);     /* the layer handed out [gpu, gpu+size) */
void dkmock_free(uint64_t gpu, uint64_t size);      /* ... and takes it back */
int dkmock_report(void);                            /* counts per hazard kind; nonzero if any */
