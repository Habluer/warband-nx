/* Stage C probe 4 (x86 diff build, PROBE=4): does the Agent::tick loop (0x10cbaa0, dt in xmm0) depend on the agent
 * order? In every WN_PROBE_EVERY-th frame the process forks at the first Agent::tick: the child runs the loop in the
 * original order, the parent defers the calls and runs them in reverse when the loop ends (the first Agent::tick2,
 * 0x10d5220). Both hash every agent object (0x94c0 bytes) in 64-byte pieces; the parent reports the agents and the
 * offsets that differ (WN_PROBE_CONTROL=1: the parent keeps the order: noise level). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include "wn_decls.h"

void __real_f_10cbaa0(uint64_t rdi, uint64_t rsp, v4f xmm0);
void __real_f_10d5220(uint64_t rdi, uint64_t rsp);
wn_ret_xmm0_xmm1 __real_f_fbfe10(uint64_t rdi, uint64_t rsi, uint64_t rsp, v4f xmm0);

#define AGENT_SIZE 0x94c0
#define PIECES (AGENT_SIZE / 64)
enum { IDLE, CHILD, PARENT, DONE };
static int role = IDLE, every = -1, control, pipefd[2], child_pid;
static unsigned long frames, probes, bad_agents, total_agents;
static uint64_t q[4096];
static v4f qdt[4096];
static int nq;
static unsigned piece_bad[PIECES];

static uint64_t h64(const uint8_t *p, size_t n) { uint64_t h = 1469598103934665603ull; for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 1099511628211ull; } return h; }

wn_ret_xmm0_xmm1 __wrap_f_fbfe10(uint64_t rdi, uint64_t rsi, uint64_t rsp, v4f xmm0) {
    if (every < 0) { every = getenv("WN_PROBE_EVERY") ? atoi(getenv("WN_PROBE_EVERY")) : 0; control = getenv("WN_PROBE_CONTROL") != NULL; }
    frames++;
    if (role == DONE) role = IDLE;
    return __real_f_fbfe10(rdi, rsi, rsp, xmm0);
}
void __wrap_f_10cbaa0(uint64_t rdi, uint64_t rsp, v4f xmm0) {
    if (role == IDLE && every > 0 && frames > 100 && frames % (unsigned long)every == 0) {
        if (pipe(pipefd)) { __real_f_10cbaa0(rdi, rsp, xmm0); return; }
        fflush(NULL);
        child_pid = fork();
        if (child_pid == 0) { role = CHILD; close(pipefd[0]); } else { role = PARENT; close(pipefd[1]); }
        nq = 0;
    }
    if (role != CHILD && role != PARENT) { __real_f_10cbaa0(rdi, rsp, xmm0); return; }
    if (nq < 4096) { q[nq] = rdi; qdt[nq] = xmm0; nq++; }
    if (role == CHILD || control) __real_f_10cbaa0(rdi, rsp, xmm0);
}
void __wrap_f_10d5220(uint64_t rdi, uint64_t rsp) {
    if (role == PARENT || role == CHILD) {
        if (role == PARENT && !control)
            for (int i = nq - 1; i >= 0; i--) __real_f_10cbaa0(q[i], rsp - 0x800, qdt[i]);
        if (role == CHILD) {
            for (int i = 0; i < nq; i++)
                for (int k = 0; k < PIECES; k++) { uint64_t h = h64((const uint8_t *)(uintptr_t)q[i] + k * 64, 64); if (write(pipefd[1], &h, 8) != 8) _exit(1); }
            _exit(0);
        }
        int agents_bad = 0;
        for (int i = 0; i < nq; i++) {
            int bad = 0;
            for (int k = 0; k < PIECES; k++) {
                uint64_t hc = 0, hp = h64((const uint8_t *)(uintptr_t)q[i] + k * 64, 64);
                if (read(pipefd[0], &hc, 8) != 8) { fprintf(stderr, "[probe4] child died\n"); i = nq; break; }
                if (hc != hp) { bad = 1; piece_bad[k]++; }
            }
            agents_bad += bad;
        }
        close(pipefd[0]);
        waitpid(child_pid, NULL, 0);
        probes++; total_agents += (unsigned long)nq; bad_agents += (unsigned long)agents_bad;
        fprintf(stderr, "[probe4] %s probe %lu: %d agents, %d differ (total %lu/%lu)\n", control ? "control" : "reverse", probes, nq, agents_bad, bad_agents, total_agents);
        if (probes % 5 == 0) {
            fprintf(stderr, "[probe4] most differing offsets:");
            for (int r = 0; r < 16; r++) {
                int best = -1;
                for (int k = 0; k < PIECES; k++) if (piece_bad[k] && (best < 0 || piece_bad[k] > piece_bad[best])) best = k;
                if (best < 0) break;
                fprintf(stderr, " %#x(%u)", best * 64, piece_bad[best]);
                piece_bad[best] = 0;
            }
            fprintf(stderr, "\n");
            memset(piece_bad, 0, sizeof piece_bad);
        }
        role = DONE;
    }
    __real_f_10d5220(rdi, rsp);
}
