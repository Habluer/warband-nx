/* Stage C probe 3 (x86 diff build, PROBE=3): does the Agent::tick2 loop depend on the agent order?
 * In every WN_PROBE_EVERY-th frame the process forks at the first Agent::tick2 (0x10d5220): the child runs the
 * loop in the original order, the parent defers the tick2 calls and runs them in reverse at the end of the loop
 * (the next Fading_out_entity::tick / check_corpse_movements / update_agent_groups / rglScene::tick). Both then
 * hash every agent object (0x94c0 bytes) in 64-byte pieces; the parent compares and reports the agents and
 * offsets that differ (WN_PROBE_CONTROL=1: the parent keeps the original order: noise level). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include "wn_decls.h"

void __real_f_10d5220(uint64_t rdi, uint64_t rsp);
uint64_t __real_f_10768b0(uint64_t rdi, uint64_t rsi, uint64_t rsp);
void __real_f_fefed0(uint64_t rdi, uint64_t rsi, uint64_t rsp);
void __real_f_ef2710(uint64_t rdi, uint64_t rsp);
wn_ret_rax_xmm0_xmm1 __real_f_e02f40(uint64_t rdi, uint64_t rsi, uint64_t rsp, v4f xmm0);
wn_ret_xmm0_xmm1 __real_f_fbfe10(uint64_t rdi, uint64_t rsi, uint64_t rsp, v4f xmm0);

#define AGENT_SIZE 0x94c0
#define PIECES (AGENT_SIZE / 64)
enum { IDLE, CHILD, PARENT };
static int role = IDLE, every = -1, pipefd[2], child_pid, control;
static unsigned long frames, probes, bad_agents, total_agents, bad_pieces;
static uint64_t q[4096];
static int nq;
static unsigned piece_bad[PIECES];

static uint64_t h64(const uint8_t *p, size_t n) { uint64_t h = 1469598103934665603ull; for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 1099511628211ull; } return h; }

wn_ret_xmm0_xmm1 __wrap_f_fbfe10(uint64_t rdi, uint64_t rsi, uint64_t rsp, v4f xmm0) {
    if (every < 0) { every = getenv("WN_PROBE_EVERY") ? atoi(getenv("WN_PROBE_EVERY")) : 0; control = getenv("WN_PROBE_CONTROL") != NULL; }
    frames++;
    return __real_f_fbfe10(rdi, rsi, rsp, xmm0);
}

/* WN_PROBE_GLOBALS=1: which pages of the static data image does one agent's tick2 write? (soft-dirty bits;
 * pages written by many agents are shared state: races once tick2 runs on several cores) */
#include <fcntl.h>
static int globals = -1;
static unsigned *page_hits;
static unsigned long g_calls;
static void clear_sd(void) { int fd = open("/proc/self/clear_refs", O_WRONLY); if (fd >= 0) { if (write(fd, "4", 1) < 0) {} close(fd); } }
static void scan_sd(void) {
    int fd = open("/proc/self/pagemap", O_RDONLY);
    if (fd < 0) return;
    uint64_t lo = WN_IMG_LO >> 12, hi = (WN_IMG_HI + 4095) >> 12;
    static uint64_t buf[4096];
    for (uint64_t p = lo; p < hi; p += 4096) {
        uint64_t n = hi - p < 4096 ? hi - p : 4096;
        if (pread(fd, buf, n * 8, (off_t)(p * 8)) != (ssize_t)(n * 8)) break;
        for (uint64_t i = 0; i < n; i++) if (buf[i] >> 55 & 1) page_hits[p + i - lo]++;
    }
    close(fd);
}
static void globals_report(void) {
    uint64_t lo = WN_IMG_LO >> 12, hi = (WN_IMG_HI + 4095) >> 12;
    fprintf(stderr, "[probe3] globals: %lu tick2 calls; image pages written by > 1%% of them:\n", g_calls);
    for (uint64_t i = 0; i < hi - lo; i++)
        if (page_hits[i] * 100 > g_calls) fprintf(stderr, "  %#llx: %u\n", (unsigned long long)((lo + i) << 12), page_hits[i]);
}

void __wrap_f_10d5220(uint64_t rdi, uint64_t rsp) {
    if (globals < 0) {
        globals = getenv("WN_PROBE_GLOBALS") != NULL;
        if (globals) page_hits = calloc(((WN_IMG_HI - WN_IMG_LO) >> 12) + 2, sizeof *page_hits);
    }
    if (globals) {
        if (frames < 100) return __real_f_10d5220(rdi, rsp);     /* past loading */
        /* which 8-byte words of the suspicious pages change */
        static const uint64_t watch[] = {0x19dc000, 0x20c1000, 0x448f000, 0x4490000, 0x4491000, 0x449f000};
        static uint64_t before[6][512];
        static unsigned word_hits[6][512];
        for (int i = 0; i < 6; i++) memcpy(before[i], (void *)(uintptr_t)S(watch[i]), 4096);
        clear_sd();
        __real_f_10d5220(rdi, rsp);
        scan_sd();
        for (int i = 0; i < 6; i++) {
            const uint64_t *now = (const uint64_t *)(uintptr_t)S(watch[i]);
            for (int k = 0; k < 512; k++) if (now[k] != before[i][k]) word_hits[i][k]++;
        }
        if ((g_calls + 1) % 1000 == 0)
            for (int i = 0; i < 6; i++) {
                fprintf(stderr, "[probe3] words changed in %#llx:", (unsigned long long)watch[i]);
                for (int k = 0; k < 512; k++) if (word_hits[i][k] * 100 > g_calls) fprintf(stderr, " +%#x(%u)", k * 8, word_hits[i][k]);
                fprintf(stderr, "\n");
            }
        if (++g_calls % 1000 == 0) globals_report();
        return;
    }
    if (role == IDLE && every > 0 && frames % (unsigned long)every == 0 && frames) {
        if (pipe(pipefd)) return __real_f_10d5220(rdi, rsp);
        fflush(NULL);
        child_pid = fork();
        if (child_pid == 0) { role = CHILD; close(pipefd[0]); }
        else { role = PARENT; close(pipefd[1]); }
        nq = 0;
        frames++;       /* not again in this frame */
    }
    if (role == IDLE) return __real_f_10d5220(rdi, rsp);
    if (nq < 4096) q[nq++] = rdi;
    if (role == CHILD || control) __real_f_10d5220(rdi, rsp);
}

static void loop_end(uint64_t rsp) {
    if (role == IDLE) return;
    if (role == PARENT && !control)
        for (int i = nq - 1; i >= 0; i--) __real_f_10d5220(q[i], rsp - 0x800);
    if (role == CHILD) {
        for (int i = 0; i < nq; i++)
            for (int k = 0; k < PIECES; k++) { uint64_t h = h64((const uint8_t *)(uintptr_t)q[i] + k * 64, 64); if (write(pipefd[1], &h, 8) != 8) _exit(1); }
        _exit(0);
    }
    /* parent: compare */
    int agents_bad = 0;
    for (int i = 0; i < nq; i++) {
        int bad = 0;
        for (int k = 0; k < PIECES; k++) {
            uint64_t hc = 0, hp = h64((const uint8_t *)(uintptr_t)q[i] + k * 64, 64);
            if (read(pipefd[0], &hc, 8) != 8) { fprintf(stderr, "[probe3] child died\n"); goto done; }
            if (hc != hp) { bad = 1; piece_bad[k]++; bad_pieces++; }
        }
        agents_bad += bad;
    }
done:
    close(pipefd[0]);
    waitpid(child_pid, NULL, 0);
    probes++; total_agents += (unsigned long)nq; bad_agents += (unsigned long)agents_bad;
    fprintf(stderr, "[probe3] %s probe %lu: %d agents, %d differ (total %lu/%lu agents, %lu pieces)\n",
            control ? "control" : "reverse", probes, nq, agents_bad, bad_agents, total_agents, bad_pieces);
    if (probes % 5 == 0) {
        fprintf(stderr, "[probe3] most differing offsets:");
        for (int r = 0; r < 12; r++) {
            int best = -1;
            for (int k = 0; k < PIECES; k++) if (piece_bad[k] && (best < 0 || piece_bad[k] > piece_bad[best])) best = k;
            if (best < 0) break;
            fprintf(stderr, " %#x(%u)", best * 64, piece_bad[best]);
            piece_bad[best] = 0;
        }
        fprintf(stderr, "\n");
        memset(piece_bad, 0, sizeof piece_bad);
    }
    role = IDLE;
}
uint64_t __wrap_f_10768b0(uint64_t rdi, uint64_t rsi, uint64_t rsp) { loop_end(rsp); return __real_f_10768b0(rdi, rsi, rsp); }
void __wrap_f_fefed0(uint64_t rdi, uint64_t rsi, uint64_t rsp) { loop_end(rsp); __real_f_fefed0(rdi, rsi, rsp); }
void __wrap_f_ef2710(uint64_t rdi, uint64_t rsp) { loop_end(rsp); __real_f_ef2710(rdi, rsp); }
wn_ret_rax_xmm0_xmm1 __wrap_f_e02f40(uint64_t rdi, uint64_t rsi, uint64_t rsp, v4f xmm0) { loop_end(rsp); return __real_f_e02f40(rdi, rsi, rsp, xmm0); }
