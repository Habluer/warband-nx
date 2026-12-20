/* LD_PRELOAD for the ORIGINAL game: count calls of selected functions (int3 + single step).
 * FCOUNT=addr,addr,...  FCOUNT_OUT=file (written at exit and on SIGUSR1) */
#define _GNU_SOURCE
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <sys/mman.h>
#include <ucontext.h>
#include <pthread.h>
#include <unistd.h>
static uint64_t A[4096]; static unsigned long C[4096]; static uint8_t B[4096]; static int N;
static __thread uint64_t stepping;
static int find(uint64_t a) { for (int i = 0; i < N; i++) if (A[i] == a) return i; return -1; }
static void dump(void) {
    const char *o = getenv("FCOUNT_OUT"); FILE *f = fopen(o ? o : "/tmp/fcount.txt", "w");
    for (int i = 0; i < N; i++) fprintf(f, "%llx %lu\n", (unsigned long long)A[i], C[i]);
    fclose(f);
}
static void on_trap(int s, siginfo_t *si, void *ctx) {
    (void)s; (void)si;
    greg_t *g = ((ucontext_t *)ctx)->uc_mcontext.gregs;
    if (stepping) { *(uint8_t *)stepping = 0xcc; stepping = 0; g[REG_EFL] &= ~0x100; return; }
    uint64_t a = (uint64_t)g[REG_RIP] - 1;
    int i = find(a);
    if (i < 0) return;
    __atomic_add_fetch(&C[i], 1, __ATOMIC_RELAXED);
    *(uint8_t *)a = B[i];
    g[REG_RIP] = (greg_t)a; g[REG_EFL] |= 0x100; stepping = a;
}
static void on_usr1(int s) { (void)s; dump(); }
static void *dumper(void *p) { (void)p; for (;;) { sleep(2); dump(); } return NULL; }
__attribute__((constructor)) static void init(void) {
    const char *e = getenv("FCOUNT");
    if (!e) return;
    char exe[512]; ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1); exe[n > 0 ? n : 0] = 0;
    if (!strstr(exe, "mb_warband_linux")) return;     /* not in child processes */
    fprintf(stderr, "[fcount] armed in %s\n", exe);
    for (const char *p = e; *p && N < 4096;) { A[N++] = strtoull(p, (char **)&p, 16); if (*p == ',') p++; }
    struct sigaction sa; memset(&sa, 0, sizeof sa); sa.sa_sigaction = on_trap; sa.sa_flags = SA_SIGINFO;
    sigaction(SIGTRAP, &sa, NULL);
    signal(SIGUSR1, on_usr1);
    for (int i = 0; i < N; i++) {
        if (mprotect((void *)(A[i] & ~0xfffull), 8192, PROT_READ | PROT_WRITE | PROT_EXEC)) { perror("fcount mprotect"); continue; }
        B[i] = *(uint8_t *)A[i]; *(uint8_t *)A[i] = 0xcc;
    }
    atexit(dump);
    pthread_t t; pthread_create(&t, NULL, dumper, NULL);
}
