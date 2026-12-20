/* Stage C probe 2 (x86 diff build, PROBE=2): may Agent::tick2 (0x10d5220) run for all agents in any order?
 * Every WN_PROBE_EVERY-th Mission::tick (0xfbfe10) runs twice from the same memory through the differential
 * tester: the child in the original order, the parent with every Agent::tick2 of the frame deferred to the end
 * of the agent loop (the next call of Fading_out_entity::tick, Mission::check_corpse_movements,
 * Mission::update_agent_groups or rglScene::tick) and run there in REVERSE order. Same memory afterwards =
 * the loop does not depend on the order (WN_PROBE_CONTROL=1: no reordering, the tester's noise). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "wn_decls.h"
#include "wn_diff.h"

wn_ret_xmm0_xmm1 __real_f_fbfe10(uint64_t rdi, uint64_t rsi, uint64_t rsp, v4f xmm0);
void __real_f_10d5220(uint64_t rdi, uint64_t rsp);
uint64_t __real_f_10768b0(uint64_t rdi, uint64_t rsi, uint64_t rsp);
void __real_f_fefed0(uint64_t rdi, uint64_t rsi, uint64_t rsp);
void __real_f_ef2710(uint64_t rdi, uint64_t rsp);
wn_ret_rax_xmm0_xmm1 __real_f_e02f40(uint64_t rdi, uint64_t rsi, uint64_t rsp, v4f xmm0);

static int every = -1, deferring;
static unsigned long ticks, probes, agents_deferred;
static uint64_t q[4096];
static int nq;
static struct { uint64_t rdi, rsi, rsp; v4f xmm0; } args;

void __wrap_f_10d5220(uint64_t rdi, uint64_t rsp) {
    if (deferring && nq < 4096) { q[nq++] = rdi; return; }
    __real_f_10d5220(rdi, rsp);
}
static void flush_agents(uint64_t rsp) {
    if (!deferring) return;
    deferring = 0;
    for (int i = nq - 1; i >= 0; i--) __real_f_10d5220(q[i], rsp - 0x800);
    agents_deferred += (unsigned long)nq;
    nq = 0;
}
uint64_t __wrap_f_10768b0(uint64_t rdi, uint64_t rsi, uint64_t rsp) { flush_agents(rsp); return __real_f_10768b0(rdi, rsi, rsp); }
void __wrap_f_fefed0(uint64_t rdi, uint64_t rsi, uint64_t rsp) { flush_agents(rsp); __real_f_fefed0(rdi, rsi, rsp); }
void __wrap_f_ef2710(uint64_t rdi, uint64_t rsp) { flush_agents(rsp); __real_f_ef2710(rdi, rsp); }
wn_ret_rax_xmm0_xmm1 __wrap_f_e02f40(uint64_t rdi, uint64_t rsi, uint64_t rsp, v4f xmm0) { flush_agents(rsp); return __real_f_e02f40(rdi, rsi, rsp, xmm0); }

static void serial(void *ctx) { (void)ctx; __real_f_fbfe10(args.rdi, args.rsi, args.rsp, args.xmm0); }

wn_ret_xmm0_xmm1 __wrap_f_fbfe10(uint64_t rdi, uint64_t rsi, uint64_t rsp, v4f xmm0) {
    if (every < 0) every = getenv("WN_PROBE_EVERY") ? atoi(getenv("WN_PROBE_EVERY")) : 0;
    ticks++;
    if (!every || ticks % (unsigned long)every) return __real_f_fbfe10(rdi, rsi, rsp, xmm0);
    args.rdi = rdi; args.rsi = rsi; args.rsp = rsp; args.xmm0 = xmm0;
    wn_diffregs in;
    memset(&in, 0, sizeof in);
    in.rsp = rsp;
    wn_diff_child_fn = serial;
    int tok = wn_diff_begin(0xfbfe10, &in);
    if (tok < 0) { wn_diff_child_fn = NULL; return __real_f_fbfe10(rdi, rsi, rsp, xmm0); }
    deferring = !getenv("WN_PROBE_CONTROL"); nq = 0;
    wn_ret_xmm0_xmm1 r = __real_f_fbfe10(rdi, rsi, rsp, xmm0);
    flush_agents(rsp);
    wn_diffregs out;
    memset(&out, 0, sizeof out);
    wn_diff_end(tok, 0xfbfe10, &out, 0);
    wn_diff_child_fn = NULL;
    probes++;
    fprintf(stderr, "[probe2] mission ticks %lu, probes %lu, agents reordered %lu\n", ticks, probes, agents_deferred);
    return r;
}
