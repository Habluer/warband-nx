// LD_PRELOAD profiler for Warband: frame timing + RIP sampling on the GL thread.
// Frame stats: thread CPU time and wall time between SDL_GL_SwapWindow calls.
// Samples: timer on CLOCK_THREAD_CPUTIME_ID of the GL thread, SIGPROF -> RIP.
// Dump: create $WBPROF_DIR/dump to write files and reset counters.
#define _GNU_SOURCE
#include <dlfcn.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <ucontext.h>
#include <unistd.h>
#include <sys/syscall.h>
#include <sys/mman.h>
#include <fcntl.h>

#define MAXS (1 << 22)
#define MAXF (1 << 18)
static uint64_t samples[MAXS];
static uint32_t stid[MAXS];
#include <dirent.h>
#include <sys/stat.h>
static int armed_all;
static atomic_uint nsamp;
static struct { double cpu, wall, swap_cpu, swap_wall; unsigned draws, tris; } frames[MAXF];
static unsigned cur_draws, cur_tris;
static unsigned nframes;
static int inited;
static const char *dir;
static double last_cpu, last_wall;

static double now(clockid_t c) { struct timespec t; clock_gettime(c, &t); return t.tv_sec + t.tv_nsec * 1e-9; }

static void on_prof(int sig, siginfo_t *si, void *uc) {
    unsigned i = atomic_fetch_add(&nsamp, 1);
    if (i < MAXS) { samples[i] = ((ucontext_t *)uc)->uc_mcontext.gregs[REG_RIP]; stid[i] = syscall(SYS_gettid); }
}

static void setup(void) {
    dir = getenv("WBPROF_DIR");
    if (!dir) dir = "/tmp";
    struct sigaction sa = {0};
    sa.sa_sigaction = on_prof; sa.sa_flags = SA_SIGINFO | SA_RESTART;
    sigaction(SIGPROF, &sa, 0);
    struct sigevent ev = {0};
    ev.sigev_notify = SIGEV_THREAD_ID; ev.sigev_signo = SIGPROF;
    ev._sigev_un._tid = syscall(SYS_gettid);
    timer_t t;
    if (timer_create(CLOCK_THREAD_CPUTIME_ID, &ev, &t) == 0) {
        struct itimerspec its = {{0, 500000}, {0, 500000}}; // 2 kHz of thread CPU
        timer_settime(t, 0, &its, 0);
    }
    fprintf(stderr, "[wbprof] GL thread %ld\n", (long)syscall(SYS_gettid));
}

static void arm_tid(pid_t tid) {
    struct sigevent ev = {0};
    ev.sigev_notify = SIGEV_THREAD_ID; ev.sigev_signo = SIGPROF; ev._sigev_un._tid = tid;
    clockid_t ck = ((~(clockid_t)tid) << 3) | 6; // CPUCLOCK_SCHED of a thread (MAKE_THREAD_CPUCLOCK)
    timer_t t;
    if (timer_create(ck, &ev, &t) == 0) {
        struct itimerspec its = {{0, 500000}, {0, 500000}};
        timer_settime(t, 0, &its, 0);
    }
}

static void arm_all(void) {
    DIR *d = opendir("/proc/self/task"); struct dirent *e;
    pid_t me = syscall(SYS_gettid);
    while ((e = readdir(d))) {
        pid_t t = atoi(e->d_name);
        if (t <= 0 || t == me) continue;
        char p[64], comm[32] = {0}; snprintf(p, sizeof p, "/proc/self/task/%d/comm", t);
        FILE *f = fopen(p, "r"); if (f) { fgets(comm, sizeof comm, f); fclose(f); }
        if (strncmp(comm, "llvmpipe", 8) == 0) continue;
        arm_tid(t);
    }
    closedir(d);
    fprintf(stderr, "[wbprof] armed all non-llvmpipe threads\n");
}

static void dump(void) {
    char p[512];
    snprintf(p, sizeof p, "%s/maps.txt", dir);
    FILE *o = fopen(p, "w"), *m = fopen("/proc/self/maps", "r");
    int c; while ((c = fgetc(m)) != EOF) fputc(c, o); fclose(m); fclose(o);
    snprintf(p, sizeof p, "%s/frames.txt", dir);
    o = fopen(p, "w");
    for (unsigned i = 0; i < nframes; i++)
        fprintf(o, "%.6f %.6f %.6f %.6f %u %u\n", frames[i].cpu, frames[i].wall, frames[i].swap_cpu, frames[i].swap_wall, frames[i].draws, frames[i].tris);
    fclose(o);
    snprintf(p, sizeof p, "%s/samples.bin", dir);
    o = fopen(p, "wb");
    unsigned n = atomic_load(&nsamp); if (n > MAXS) n = MAXS;
    fwrite(samples, 8, n, o); fclose(o);
    snprintf(p, sizeof p, "%s/tids.bin", dir);
    o = fopen(p, "wb"); fwrite(stid, 4, n, o); fclose(o);
    snprintf(p, sizeof p, "%s/threads.txt", dir);
    o = fopen(p, "w");
    DIR *dd = opendir("/proc/self/task"); struct dirent *e;
    while ((e = readdir(dd))) if (atoi(e->d_name) > 0) {
        char q[96], line[1024]; snprintf(q, sizeof q, "/proc/self/task/%s/stat", e->d_name);
        FILE *f = fopen(q, "r"); if (f && fgets(line, sizeof line, f)) fputs(line, o); if (f) fclose(f);
    }
    closedir(dd); fclose(o);
    if (!armed_all) { arm_all(); armed_all = 1; }
    fprintf(stderr, "[wbprof] dumped %u frames %u samples\n", nframes, n);
    nframes = 0; atomic_store(&nsamp, 0);
}


// ---- one-shot memory snapshot at a function entry (for lifter verification) ----
// $WBPROF_DIR/arm_snap containing a hex address arms it; next call of that function forks,
// the child dumps all readable memory (regions.txt + mem.bin) and _exit()s, the parent continues.
static uint8_t snap_orig[12];
static uintptr_t snap_target;
void snap_stub(void);

static void wr(int fd, const void *p, size_t n) {
    const char *c = p;
    while (n) { ssize_t w = write(fd, c, n); if (w <= 0) return; c += w; n -= w; }
}

void snap_c(uint64_t rdi, uint64_t rsi, uint64_t rsp) {
    memcpy((void *)snap_target, snap_orig, sizeof snap_orig);
    __builtin___clear_cache((char *)snap_target, (char *)snap_target + 12);
    pid_t pid = fork();
    if (pid != 0) return;
    char p[512], q[512];
    snprintf(p, sizeof p, "%s/snap/regions.txt", dir);
    snprintf(q, sizeof q, "%s/snap/mem.bin", dir);
    int rf = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0644), mf = open(q, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    char hdr[256];
    int n = snprintf(hdr, sizeof hdr, "regs rdi=%lx rsi=%lx rsp=%lx target=%lx\n", rdi, rsi, rsp, snap_target);
    wr(rf, hdr, n);
    FILE *m = fopen("/proc/self/maps", "r");
    char line[1024];
    uint64_t off = 0;
    while (fgets(line, sizeof line, m)) {
        unsigned long a, b; char perm[8] = {0}, path[512] = {0};
        sscanf(line, "%lx-%lx %7s %*s %*s %*s %511s", &a, &b, perm, path);
        if (perm[0] != 'r') continue;
        if (strstr(path, "[vvar") || strstr(path, "[vdso]") || strstr(path, "[vsyscall]")) continue;
        if (path[0] == '/' && perm[1] != 'w' && !strstr(path, "mb_warband_linux")) continue;
        // page by page: some readable mappings have unreadable holes (EFAULT) -> write zeros there
        static char zero[4096];
        for (unsigned long pg = a; pg < b; pg += 4096) {
            ssize_t w = write(mf, (void *)pg, 4096);
            if (w != 4096) { if (w > 0) lseek(mf, 4096 - w, SEEK_CUR); else wr(mf, zero, 4096); }
        }
        n = snprintf(hdr, sizeof hdr, "%lx %lx %s %lx %s\n", a, b, perm, off, path[0] ? path : "-");
        wr(rf, hdr, n);
        off += b - a;
    }
    close(rf); close(mf);
    _exit(0);
}

__asm__(
    ".globl snap_stub\n"
    "snap_stub:\n"
    "  push %rdi; push %rsi; push %rdx; push %rcx; push %r8; push %r9\n"
    "  lea 48(%rsp), %rdx\n"
    "  sub $8, %rsp\n"
    "  call snap_c\n"
    "  add $8, %rsp\n"
    "  pop %r9; pop %r8; pop %rcx; pop %rdx; pop %rsi; pop %rdi\n"
    "  mov snap_target(%rip), %rax\n"
    "  jmp *%rax\n");

static void snap_arm(void) {
    char p[512]; snprintf(p, sizeof p, "%s/arm_snap", dir);
    FILE *f = fopen(p, "r");
    if (!f) return;
    unsigned long a = 0;
    if (fscanf(f, "%lx", &a) != 1) a = 0;
    fclose(f); unlink(p);
    if (!a) return;
    snprintf(p, sizeof p, "%s/snap", dir); mkdir(p, 0755);
    snap_target = a;
    mprotect((void *)(a & ~0xfffUL), 0x2000, PROT_READ | PROT_WRITE | PROT_EXEC);
    memcpy(snap_orig, (void *)a, 12);
    uint8_t patch[12] = { 0x48, 0xb8 };
    uint64_t h = (uint64_t)snap_stub;
    memcpy(patch + 2, &h, 8); patch[10] = 0xff; patch[11] = 0xe0;
    memcpy((void *)a, patch, 12);
    fprintf(stderr, "[wbprof] snapshot armed at %lx\n", a);
}

void SDL_GL_SwapWindow(void *w) {
    static void (*real)(void *);
    if (!real) real = dlsym(RTLD_NEXT, "SDL_GL_SwapWindow");
    if (!inited) { setup(); inited = 1; last_cpu = now(CLOCK_THREAD_CPUTIME_ID); last_wall = now(CLOCK_MONOTONIC); }
    double c0 = now(CLOCK_THREAD_CPUTIME_ID), w0 = now(CLOCK_MONOTONIC);
    real(w);
    double c1 = now(CLOCK_THREAD_CPUTIME_ID), w1 = now(CLOCK_MONOTONIC);
    if (nframes < MAXF) {
        frames[nframes].cpu = c1 - last_cpu; frames[nframes].wall = w1 - last_wall;
        frames[nframes].swap_cpu = c1 - c0; frames[nframes].swap_wall = w1 - w0; frames[nframes].draws = cur_draws; frames[nframes].tris = cur_tris; nframes++;
    }
    last_cpu = c1; last_wall = w1; cur_draws = cur_tris = 0;
    char p[512]; snprintf(p, sizeof p, "%s/dump", dir);
    if (access(p, F_OK) == 0) { unlink(p); dump(); }
    snap_arm();
}

void glDrawElements(unsigned mode, int count, unsigned type, const void *idx) {
    static void (*real)(unsigned, int, unsigned, const void *);
    if (!real) real = dlsym(RTLD_NEXT, "glDrawElements");
    cur_draws++; cur_tris += count / 3;
    real(mode, count, type, idx);
}
void glDrawArrays(unsigned mode, int first, int count) {
    static void (*real)(unsigned, int, int);
    if (!real) real = dlsym(RTLD_NEXT, "glDrawArrays");
    cur_draws++; cur_tris += count / 3;
    real(mode, first, count);
}
