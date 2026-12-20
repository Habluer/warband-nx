// CPU state passed between lifted functions (registers live in C locals inside a function).
#pragma once
#include "lift_rt.h"

typedef struct {
    uint64_t rax, rbx, rcx, rdx, rsi, rdi, rbp, rsp, r8, r9, r10, r11, r12, r13, r14, r15;
    v4u xmm[16];
} cpu_t;

void lift_abort(const char *why);

#define SPILL(c) do { c->rax = rax; c->rbx = rbx; c->rcx = rcx; c->rdx = rdx; c->rsi = rsi; c->rdi = rdi; \
    c->rbp = rbp; c->rsp = rsp; c->r8 = r8; c->r9 = r9; c->r10 = r10; c->r11 = r11; c->r12 = r12; c->r13 = r13; \
    c->r14 = r14; c->r15 = r15; c->xmm[0] = xmm0; c->xmm[1] = xmm1; c->xmm[2] = xmm2; c->xmm[3] = xmm3; \
    c->xmm[4] = xmm4; c->xmm[5] = xmm5; c->xmm[6] = xmm6; c->xmm[7] = xmm7; c->xmm[8] = xmm8; c->xmm[9] = xmm9; \
    c->xmm[10] = xmm10; c->xmm[11] = xmm11; c->xmm[12] = xmm12; c->xmm[13] = xmm13; c->xmm[14] = xmm14; \
    c->xmm[15] = xmm15; } while (0)
#define RELOAD(c) do { rax = c->rax; rbx = c->rbx; rcx = c->rcx; rdx = c->rdx; rsi = c->rsi; rdi = c->rdi; \
    rbp = c->rbp; rsp = c->rsp; r8 = c->r8; r9 = c->r9; r10 = c->r10; r11 = c->r11; r12 = c->r12; r13 = c->r13; \
    r14 = c->r14; r15 = c->r15; xmm0 = c->xmm[0]; xmm1 = c->xmm[1]; xmm2 = c->xmm[2]; xmm3 = c->xmm[3]; \
    xmm4 = c->xmm[4]; xmm5 = c->xmm[5]; xmm6 = c->xmm[6]; xmm7 = c->xmm[7]; xmm8 = c->xmm[8]; xmm9 = c->xmm[9]; \
    xmm10 = c->xmm[10]; xmm11 = c->xmm[11]; xmm12 = c->xmm[12]; xmm13 = c->xmm[13]; xmm14 = c->xmm[14]; \
    xmm15 = c->xmm[15]; } while (0)

// lifted function names: FN(_e1a930) -> <LIFT_PFX>_e1a930, so several memory-model builds can coexist
#ifndef LIFT_PFX
#define LIFT_PFX F
#endif
#define LIFT_CAT2(a, b) a##b
#define LIFT_CAT(a, b) LIFT_CAT2(a, b)
#define FN(x) LIFT_CAT(LIFT_PFX, x)
