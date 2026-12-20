/* Generated (lock list in the commit "stage C: shared calls on the main thread"): functions of shared state
 * (Havok world, corpses, network events, errors) reached from Agent::tick2. While tick2 runs on several threads,
 * a worker hands such a call to the main thread (Havok has per-thread state; the main thread runs them between
 * its own agents) and waits for the result. Included by wn_par_tick2.c. */
wn_ret_rdx_xmm0_xmm1 __real_f_126bde0(uint64_t rdi, uint64_t rsi, uint64_t rdx, uint64_t r8, uint64_t rsp, v4f xmm0);
typedef struct { uint64_t rdi; uint64_t rsi; uint64_t rdx; uint64_t r8; v4f xmm0; wn_ret_rdx_xmm0_xmm1 r; } ctx_126bde0;
static void call_126bde0(void *p, uint64_t rsp) { ctx_126bde0 *c = p; c->r = __real_f_126bde0(c->rdi, c->rsi, c->rdx, c->r8, rsp, c->xmm0); }
wn_ret_rdx_xmm0_xmm1 __wrap_f_126bde0(uint64_t rdi, uint64_t rsi, uint64_t rdx, uint64_t r8, uint64_t rsp, v4f xmm0) { if (!in_parallel || is_main) return __real_f_126bde0(rdi, rsi, rdx, r8, rsp, xmm0); ctx_126bde0 c = {.rdi = rdi, .rsi = rsi, .rdx = rdx, .r8 = r8, .xmm0 = xmm0}; on_main(call_126bde0, &c); return c.r; }
void __real_f_e5dc00(uint64_t rsi, uint64_t rdx, uint64_t rsp);
typedef struct { uint64_t rsi; uint64_t rdx; } ctx_e5dc00;
static void call_e5dc00(void *p, uint64_t rsp) { ctx_e5dc00 *c = p; __real_f_e5dc00(c->rsi, c->rdx, rsp); }
void __wrap_f_e5dc00(uint64_t rsi, uint64_t rdx, uint64_t rsp) { if (!in_parallel || is_main) { __real_f_e5dc00(rsi, rdx, rsp); return; } ctx_e5dc00 c = {.rsi = rsi, .rdx = rdx}; on_main(call_e5dc00, &c); }
void __real_f_10cdba0(uint64_t rdi, uint64_t rsi, uint64_t rdx, uint64_t rsp);
typedef struct { uint64_t rdi; uint64_t rsi; uint64_t rdx; } ctx_10cdba0;
static void call_10cdba0(void *p, uint64_t rsp) { ctx_10cdba0 *c = p; __real_f_10cdba0(c->rdi, c->rsi, c->rdx, rsp); }
void __wrap_f_10cdba0(uint64_t rdi, uint64_t rsi, uint64_t rdx, uint64_t rsp) { if (!in_parallel || is_main) { __real_f_10cdba0(rdi, rsi, rdx, rsp); return; } ctx_10cdba0 c = {.rdi = rdi, .rsi = rsi, .rdx = rdx}; on_main(call_10cdba0, &c); }
void __real_f_e5d160(uint64_t rdi, uint64_t rdx, uint64_t rsp);
typedef struct { uint64_t rdi; uint64_t rdx; } ctx_e5d160;
static void call_e5d160(void *p, uint64_t rsp) { ctx_e5d160 *c = p; __real_f_e5d160(c->rdi, c->rdx, rsp); }
void __wrap_f_e5d160(uint64_t rdi, uint64_t rdx, uint64_t rsp) { if (!in_parallel || is_main) { __real_f_e5d160(rdi, rdx, rsp); return; } ctx_e5d160 c = {.rdi = rdi, .rdx = rdx}; on_main(call_e5d160, &c); }
void __real_f_10b7680(uint64_t rdi, uint64_t rsi, uint64_t rsp);
typedef struct { uint64_t rdi; uint64_t rsi; } ctx_10b7680;
static void call_10b7680(void *p, uint64_t rsp) { ctx_10b7680 *c = p; __real_f_10b7680(c->rdi, c->rsi, rsp); }
void __wrap_f_10b7680(uint64_t rdi, uint64_t rsi, uint64_t rsp) { if (!in_parallel || is_main) { __real_f_10b7680(rdi, rsi, rsp); return; } ctx_10b7680 c = {.rdi = rdi, .rsi = rsi}; on_main(call_10b7680, &c); }
void __real_f_10b61a0(uint64_t rdi, uint64_t rsp);
typedef struct { uint64_t rdi; } ctx_10b61a0;
static void call_10b61a0(void *p, uint64_t rsp) { ctx_10b61a0 *c = p; __real_f_10b61a0(c->rdi, rsp); }
void __wrap_f_10b61a0(uint64_t rdi, uint64_t rsp) { if (!in_parallel || is_main) { __real_f_10b61a0(rdi, rsp); return; } ctx_10b61a0 c = {.rdi = rdi}; on_main(call_10b61a0, &c); }
wn_ret_xmm0_xmm1 __real_f_fef880(uint64_t rdi, uint64_t rsi, uint64_t rdx, uint64_t rcx, uint64_t r8, uint64_t rsp);
typedef struct { uint64_t rdi; uint64_t rsi; uint64_t rdx; uint64_t rcx; uint64_t r8; wn_ret_xmm0_xmm1 r; } ctx_fef880;
static void call_fef880(void *p, uint64_t rsp) { ctx_fef880 *c = p; c->r = __real_f_fef880(c->rdi, c->rsi, c->rdx, c->rcx, c->r8, rsp); }
wn_ret_xmm0_xmm1 __wrap_f_fef880(uint64_t rdi, uint64_t rsi, uint64_t rdx, uint64_t rcx, uint64_t r8, uint64_t rsp) { if (!in_parallel || is_main) return __real_f_fef880(rdi, rsi, rdx, rcx, r8, rsp); ctx_fef880 c = {.rdi = rdi, .rsi = rsi, .rdx = rdx, .rcx = rcx, .r8 = r8}; on_main(call_fef880, &c); return c.r; }
wn_ret_xmm0_xmm1 __real_f_e5d970(uint64_t rdi, uint64_t rsi, uint64_t rsp);
typedef struct { uint64_t rdi; uint64_t rsi; wn_ret_xmm0_xmm1 r; } ctx_e5d970;
static void call_e5d970(void *p, uint64_t rsp) { ctx_e5d970 *c = p; c->r = __real_f_e5d970(c->rdi, c->rsi, rsp); }
wn_ret_xmm0_xmm1 __wrap_f_e5d970(uint64_t rdi, uint64_t rsi, uint64_t rsp) { if (!in_parallel || is_main) return __real_f_e5d970(rdi, rsi, rsp); ctx_e5d970 c = {.rdi = rdi, .rsi = rsi}; on_main(call_e5d970, &c); return c.r; }
uint64_t __real_f_e5cb90(uint64_t rdi, uint64_t rsi, uint64_t rsp);
typedef struct { uint64_t rdi; uint64_t rsi; uint64_t r; } ctx_e5cb90;
static void call_e5cb90(void *p, uint64_t rsp) { ctx_e5cb90 *c = p; c->r = __real_f_e5cb90(c->rdi, c->rsi, rsp); }
uint64_t __wrap_f_e5cb90(uint64_t rdi, uint64_t rsi, uint64_t rsp) { if (!in_parallel || is_main) return __real_f_e5cb90(rdi, rsi, rsp); ctx_e5cb90 c = {.rdi = rdi, .rsi = rsi}; on_main(call_e5cb90, &c); return c.r; }
void __real_f_10b78b0(uint64_t rdi, uint64_t rsi, uint64_t rsp);
typedef struct { uint64_t rdi; uint64_t rsi; } ctx_10b78b0;
static void call_10b78b0(void *p, uint64_t rsp) { ctx_10b78b0 *c = p; __real_f_10b78b0(c->rdi, c->rsi, rsp); }
void __wrap_f_10b78b0(uint64_t rdi, uint64_t rsi, uint64_t rsp) { if (!in_parallel || is_main) { __real_f_10b78b0(rdi, rsi, rsp); return; } ctx_10b78b0 c = {.rdi = rdi, .rsi = rsi}; on_main(call_10b78b0, &c); }
void __real_f_10d0200(uint64_t rdi, uint64_t rsp);
typedef struct { uint64_t rdi; } ctx_10d0200;
static void call_10d0200(void *p, uint64_t rsp) { ctx_10d0200 *c = p; __real_f_10d0200(c->rdi, rsp); }
void __wrap_f_10d0200(uint64_t rdi, uint64_t rsp) { if (!in_parallel || is_main) { __real_f_10d0200(rdi, rsp); return; } ctx_10d0200 c = {.rdi = rdi}; on_main(call_10d0200, &c); }
v4f __real_f_131aad0(uint64_t rdi, uint64_t rsi, uint64_t rsp);
typedef struct { uint64_t rdi; uint64_t rsi; v4f r; } ctx_131aad0;
static void call_131aad0(void *p, uint64_t rsp) { ctx_131aad0 *c = p; c->r = __real_f_131aad0(c->rdi, c->rsi, rsp); }
v4f __wrap_f_131aad0(uint64_t rdi, uint64_t rsi, uint64_t rsp) { if (!in_parallel || is_main) return __real_f_131aad0(rdi, rsi, rsp); ctx_131aad0 c = {.rdi = rdi, .rsi = rsi}; on_main(call_131aad0, &c); return c.r; }
void __real_f_e9eb00(uint64_t rsi, uint64_t rdx, uint64_t rsp);
typedef struct { uint64_t rsi; uint64_t rdx; } ctx_e9eb00;
static void call_e9eb00(void *p, uint64_t rsp) { ctx_e9eb00 *c = p; __real_f_e9eb00(c->rsi, c->rdx, rsp); }
void __wrap_f_e9eb00(uint64_t rsi, uint64_t rdx, uint64_t rsp) { if (!in_parallel || is_main) { __real_f_e9eb00(rsi, rdx, rsp); return; } ctx_e9eb00 c = {.rsi = rsi, .rdx = rdx}; on_main(call_e9eb00, &c); }
wn_ret_rax_rdx_xmm0_xmm1 __real_f_e67f20(uint64_t rdi, uint64_t rsi, uint64_t rdx, uint64_t rcx, uint64_t r8, uint64_t r9, uint64_t rsp, uint64_t rax, v4f xmm0, v4f xmm1, v4f xmm2, v4f xmm3, v4f xmm4, v4f xmm5, v4f xmm6, v4f xmm7);
typedef struct { uint64_t rdi; uint64_t rsi; uint64_t rdx; uint64_t rcx; uint64_t r8; uint64_t r9; uint64_t rax; v4f xmm0; v4f xmm1; v4f xmm2; v4f xmm3; v4f xmm4; v4f xmm5; v4f xmm6; v4f xmm7; wn_ret_rax_rdx_xmm0_xmm1 r; } ctx_e67f20;
static void call_e67f20(void *p, uint64_t rsp) { ctx_e67f20 *c = p; c->r = __real_f_e67f20(c->rdi, c->rsi, c->rdx, c->rcx, c->r8, c->r9, rsp, c->rax, c->xmm0, c->xmm1, c->xmm2, c->xmm3, c->xmm4, c->xmm5, c->xmm6, c->xmm7); }
wn_ret_rax_rdx_xmm0_xmm1 __wrap_f_e67f20(uint64_t rdi, uint64_t rsi, uint64_t rdx, uint64_t rcx, uint64_t r8, uint64_t r9, uint64_t rsp, uint64_t rax, v4f xmm0, v4f xmm1, v4f xmm2, v4f xmm3, v4f xmm4, v4f xmm5, v4f xmm6, v4f xmm7) { if (!in_parallel || is_main) return __real_f_e67f20(rdi, rsi, rdx, rcx, r8, r9, rsp, rax, xmm0, xmm1, xmm2, xmm3, xmm4, xmm5, xmm6, xmm7); ctx_e67f20 c = {.rdi = rdi, .rsi = rsi, .rdx = rdx, .rcx = rcx, .r8 = r8, .r9 = r9, .rax = rax, .xmm0 = xmm0, .xmm1 = xmm1, .xmm2 = xmm2, .xmm3 = xmm3, .xmm4 = xmm4, .xmm5 = xmm5, .xmm6 = xmm6, .xmm7 = xmm7}; on_main(call_e67f20, &c); return c.r; }
