/* Stage C probe (x86 diff build, linked with -Wl,--wrap=f_dfd4f0,--wrap=f_e1e420): may the skeleton ticks of an
 * entity tick run after the rest of it? Every WN_PROBE_EVERY-th rglStrategic_entity::tick (0xdfd4f0) is run
 * twice from the same memory through the differential tester: the child in the original order, the parent with
 * every rglSkeleton::tick (0xe1e420) of the entity deferred to the end (arguments copied, the frame matrix too),
 * then the memory both changed is compared bit for bit (the tester's log: WN_DIFF_LOG). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "wn_decls.h"
#include "wn_diff.h"

typedef wn_ret_rax_rdx_xmm0_xmm1 ent_ret;
typedef wn_ret_rax_xmm0_xmm1 skel_ret;
ent_ret __real_f_dfd4f0(uint64_t rdi, uint64_t rsi, uint64_t rsp, v4f xmm0);
skel_ret __real_f_e1e420(uint64_t rdi, uint64_t rsi, uint64_t rdx, uint64_t rsp, v4f xmm0);

static int defer, every = -1;
static unsigned long calls, probes;
static unsigned long skel_calls, skel_deferred, begin_fail;
static void stats(void) {
    fprintf(stderr, "[probe] entity ticks %lu, probes %lu (begin refused %lu), skeleton ticks %lu, deferred %lu\n",
            calls, probes, begin_fail, skel_calls, skel_deferred);
}
static struct { uint64_t skel, ent; v4f dt; uint8_t frame[64]; } q[64];
static int nq;
static struct { uint64_t rdi, rsi, rsp; v4f xmm0; } args;

skel_ret __wrap_f_e1e420(uint64_t rdi, uint64_t rsi, uint64_t rdx, uint64_t rsp, v4f xmm0) {
    if (++skel_calls % 500 == 0) stats();
    if (!defer || nq == 64) return __real_f_e1e420(rdi, rsi, rdx, rsp, xmm0);
    skel_deferred++;
    q[nq].skel = rdi; q[nq].ent = rsi; q[nq].dt = xmm0;
    memcpy(q[nq].frame, (void *)(uintptr_t)rdx, 64);
    nq++;
    skel_ret r;
    memset(&r, 0, sizeof r);
    return r;
}

static void serial(void *ctx) {
    (void)ctx;
    __real_f_dfd4f0(args.rdi, args.rsi, args.rsp, args.xmm0);
}

ent_ret __wrap_f_dfd4f0(uint64_t rdi, uint64_t rsi, uint64_t rsp, v4f xmm0) {
    if (every < 0) { every = getenv("WN_PROBE_EVERY") ? atoi(getenv("WN_PROBE_EVERY")) : 0; atexit(stats); }
    if (calls % 2000 == 0) stats();
    if (!every || ++calls % (unsigned long)every || defer) return __real_f_dfd4f0(rdi, rsi, rsp, xmm0);
    args.rdi = rdi; args.rsi = rsi; args.rsp = rsp; args.xmm0 = xmm0;
    wn_diffregs in;
    memset(&in, 0, sizeof in);
    in.rsp = rsp;
    wn_diff_child_fn = serial;
    int tok = wn_diff_begin(0xdfd4f0, &in);
    if (tok < 0) { begin_fail++; wn_diff_child_fn = NULL; return __real_f_dfd4f0(rdi, rsi, rsp, xmm0); }
    /* WN_PROBE_CONTROL: the parent runs the original order too (the tester's noise level) */
    defer = !getenv("WN_PROBE_CONTROL"); nq = 0;
    ent_ret r = __real_f_dfd4f0(rdi, rsi, rsp, xmm0);
    defer = 0;
    /* the deferred skeleton ticks, on the guest stack below the entity tick's frame */
    for (int i = 0; i < nq; i++) {
        uint8_t *fr = (uint8_t *)(uintptr_t)(rsp - 0x200);
        memcpy(fr, q[i].frame, 64);
        __real_f_e1e420(q[i].skel, q[i].ent, (uint64_t)(uintptr_t)fr, rsp - 0x240, q[i].dt);
    }
    wn_diffregs out;
    memset(&out, 0, sizeof out);
    wn_diff_end(tok, 0xdfd4f0, &out, 0);
    wn_diff_child_fn = NULL;
    probes++;
    if (probes % 200 == 0) fprintf(stderr, "[probe] %lu entity ticks probed (%d skeleton ticks deferred in the last)\n", probes, nq);
    return r;
}
