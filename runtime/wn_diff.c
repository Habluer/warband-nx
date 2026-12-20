/* Differential tester (x86-64 host only, WN_FIXED + WN_GUESTPTR + WN_DIFF build).
 *
 * The data image sits at its original addresses and keeps the original code pointers, and the
 * original .text is mapped executable at its original address, so the original machine code can run
 * on our memory.  When a selected lifted function is entered we fork(): the child runs the ORIGINAL
 * function on the identical memory, the parent runs the LIFTED one; then both compare return
 * registers and every page either of them dirtied (soft-dirty bits) -- bit for bit.
 *
 *   WN_DIFF=all | addr,addr,...   functions to test      WN_DIFF_N=k   calls tested per function (1)
 *   WN_DIFF_LOG=file              report file (stderr)   WN_DIFF_STOP=1 abort at the first mismatch */
#define _GNU_SOURCE
#include "wn_decls.h"
#include "wn_host.h"
#include "wn_diff.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <poll.h>
#include <sched.h>
#include <signal.h>
#include <dlfcn.h>
#include <sys/mman.h>
#include <sys/wait.h>

#ifdef WN_DIFF
extern const wn_gotslot wn_gotplt[];
extern const wn_copyent wn_copies[];
extern const wn_fentry wn_functab[];
extern const unsigned wn_nfunc;
void wn_call_orig(uint64_t target, const wn_diffregs *in, wn_diffregs *out);

int wn_diff_on;
static void child_arm_blocks(void);
#include <dirent.h>
static void blk_compare(void);
static uint64_t trace_list[4096]; static int ntrace;
static unsigned long trace_cnt[4096];
static void trace_dump(void) {
    const char *o = getenv("WN_TRACE_OUT"); FILE *f = fopen(o ? o : "/tmp/wn_trace.txt", "w");
    for (int i = 0; i < ntrace; i++) fprintf(f, "%llx %lu\n", (unsigned long long)trace_list[i], trace_cnt[i]);
    fclose(f);
}
static int diff_cnt_ok;
uint64_t wns___cxa_atexit(uint64_t fn, uint64_t arg, uint64_t dso, uint64_t rsp);
static int diff_cxa_atexit(void *fn, void *arg, void *dso) { return (int)wns___cxa_atexit((uint64_t)(uintptr_t)fn, (uint64_t)(uintptr_t)arg, (uint64_t)(uintptr_t)dso, 0); }
static void *copy_src[256];
static int diff_all, diff_n = 1, diff_stop;
static uint64_t *diff_list; static int diff_nlist;
static uint64_t diff_skip[4096]; static int diff_nskip;
static unsigned short *diff_count;
static FILE *dlog;
static __thread int in_diff;
static int busy;            /* one test at a time, process wide */
static double t_begin;
#include <time.h>
static int cur_tid, abandoned_tid;
typedef struct { uint64_t a, r[16]; } blkrec;
#define BLKMAX 100000
static blkrec *blk_p, *blk_c;          /* shared mapping: parent half, child half */
static long *blk_n;                    /* [0] parent count, [1] child count */
static struct { int pid, to_child, from_child; uint64_t addr; uint64_t rsp; wn_diffregs in; } cur;
static double now_s(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }
static long tested, mismatched;
static uint64_t exe_lo[16], exe_hi[16]; static int nexe;

void wn_diff_init(const char *elf) {
    if (getenv("WN_TRACE")) {
        for (const char *p = getenv("WN_TRACE"); *p && ntrace < 4096;) { trace_list[ntrace++] = strtoull(p, (char **)&p, 16); if (*p == ',') p++; }
        wn_diff_on = 1;
        atexit(trace_dump);
    }
    const char *e = getenv("WN_DIFF");
    if (!e) return;
    diff_cnt_ok = 1;
    if (getenv("WN_DIFF_N")) diff_n = atoi(getenv("WN_DIFF_N"));
    diff_stop = getenv("WN_DIFF_STOP") != NULL;
    dlog = getenv("WN_DIFF_LOG") ? fopen(getenv("WN_DIFF_LOG"), "w") : stderr;
    setvbuf(dlog, NULL, _IOLBF, 0);
    if (!strcmp(e, "all")) diff_all = 1;
    else {
        diff_list = calloc(4096, 8);
        for (const char *p = e; *p && diff_nlist < 4096;) {
            diff_list[diff_nlist++] = strtoull(p, (char **)&p, 16);
            if (*p == ',') p++;
        }
    }
    diff_count = mmap(NULL, 1 << 20, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);   /* not compared */
    extern const wn_ufn wn_guest_main, wn_guest_init;
    if (getenv("WN_DIFF_SKIP"))
        for (const char *p = getenv("WN_DIFF_SKIP"); *p && diff_nskip < 4000;) {
            diff_skip[diff_nskip++] = strtoull(p, (char **)&p, 16);
            if (*p == ',') p++;
        }
    /* original code: map .text (page aligned) from the ELF; the tail page shares the image's first page */
    int fd = open(elf, O_RDONLY);
    uint64_t lo = WN_CODE_LO & ~0xfffull, hi = WN_IMG_LO;
    void *p = mmap((void *)(uintptr_t)lo, hi - lo, PROT_READ | PROT_EXEC, MAP_PRIVATE | MAP_FIXED_NOREPLACE, fd, (off_t)(lo - 0x400000));
    if (p != (void *)(uintptr_t)lo) wn_fatal("diff: cannot map original text");
    char *img = (char *)(uintptr_t)WN_IMG_LO;
    if (pread(fd, img, 0xb60, (off_t)(WN_IMG_LO - 0x400000)) != 0xb60) wn_fatal("diff: read .fini page");
    mprotect(img, 4096, PROT_READ | PROT_WRITE | PROT_EXEC);
    close(fd);
    /* GOT.plt -> real host functions (not our shims: the original code uses the real ABI) */
    for (const wn_gotslot *g = wn_gotplt; g->slot; g++) {
        void *f = dlsym(RTLD_DEFAULT, g->name);
        if (!f) f = dlvsym(RTLD_DEFAULT, g->name, "GLIBC_2.2.5");
        if (!f) fprintf(stderr, "[diff] unresolved import %s\n", g->name);
        /* imports whose lifted side is a shim with its own bookkeeping: the original code uses the shim too */
        if (!strcmp(g->name, "__cxa_atexit")) f = (void *)diff_cxa_atexit;
        *(uint64_t *)(uintptr_t)g->slot = (uint64_t)(uintptr_t)f;
    }
    /* our own executable's mappings are not compared */
    char buf[1 << 16]; int mfd = open("/proc/self/maps", O_RDONLY); ssize_t n = read(mfd, buf, sizeof buf - 1); close(mfd);
    buf[n > 0 ? n : 0] = 0;
    char self[512]; ssize_t sl = readlink("/proc/self/exe", self, sizeof self - 1); self[sl > 0 ? sl : 0] = 0;
    for (char *l = buf; *l && nexe < 16;) {
        char *nl = strchr(l, '\n'); if (nl) *nl = 0;
        unsigned long a, b; char perm[8]; int off = 0;
        if (sscanf(l, "%lx-%lx %7s %*s %*s %*s %n", &a, &b, perm, &off) >= 3 && off && !strcmp(l + off, self)) {
            exe_lo[nexe] = a; exe_hi[nexe] = b; nexe++;
        }
        if (!nl) break; l = nl + 1;
    }
    int ci = 0;
    for (const wn_copyent *c = wn_copies; c->addr && ci < 256; c++, ci++) copy_src[ci] = dlsym(RTLD_DEFAULT, c->name);
    wn_diff_on = 1;
    fprintf(dlog, "[diff] armed: %s, %d call(s) per function\n", diff_all ? "all functions" : e, diff_n);
}

static void start_world(void);
void wn_diff_exit(void) { if (ntrace) trace_dump(); }
int wn_diff_want(uint64_t a) {
    if (in_diff && abandoned_tid == gettid() && !__atomic_load_n(&busy, __ATOMIC_ACQUIRE)) {
        in_diff = 0;          /* our test was abandoned (function never returns): this thread may test again */
        abandoned_tid = 0;
    }
    for (int i = 0; i < ntrace; i++)
        if (trace_list[i] == a) { __atomic_add_fetch(&trace_cnt[i], 1, __ATOMIC_RELAXED); break; }
    if (!diff_cnt_ok) return 0;
    if (in_diff) return 0;
    if (__atomic_load_n(&busy, __ATOMIC_ACQUIRE)) {
        if (now_s() - t_begin > 25 && cur.pid > 0) {      /* a test that never returns (main loop...): abandon */
            fprintf(dlog, "[diff] abandoned %#llx (does not return)\n", (unsigned long long)cur.addr);
            diff_count[(unsigned)(wn_func_of(cur.addr) - wn_functab)] = 0xffff;
            kill(cur.pid, SIGKILL); waitpid(cur.pid, NULL, 0); cur.pid = -1;
            close(cur.to_child); close(cur.from_child);
            abandoned_tid = cur_tid;
            start_world();
            __atomic_store_n(&busy, 0, __ATOMIC_RELEASE);
        }
        return 0;
    }
    const wn_fentry *f = wn_func_of(a);
    unsigned idx = (unsigned)(f - wn_functab);
    if (!diff_all) {
        int ok = 0;
        for (int i = 0; i < diff_nlist; i++) if (diff_list[i] == a) ok = 1;
        if (!ok) return 0;
    }
    if (diff_count[idx] >= diff_n) return 0;
    for (int i = 0; i < diff_nskip; i++) if (diff_skip[i] == a) return 0;
    return 1;
}

/* ---------------------------------------------------------------- memory regions + soft-dirty */
#define MAXD (1 << 20)
static uint64_t *dl_p, *dl_c, *un;
static uint64_t live_lo;          /* first live guest-stack byte (return address slot + 8) */
typedef struct { uint64_t lo, hi; } rgn;
static rgn R[4096]; static int nr;
static void read_regions(void) {
    static char buf[1 << 20];
    int fd = open("/proc/self/maps", O_RDONLY);
    ssize_t n = 0, k;
    while ((k = read(fd, buf + n, sizeof buf - 1 - (size_t)n)) > 0) n += k;
    close(fd);
    buf[n] = 0;
    nr = 0;
    int prev_so = 0;
    for (char *l = buf; *l && nr < 4096;) {
        char *nl = strchr(l, '\n'); if (nl) *nl = 0;
        unsigned long a = strtoul(l, &l, 16); unsigned long b = strtoul(l + 1, &l, 16);
        int is_so = strstr(l, ".so") != NULL;
        int anon = strchr(l, '/') == NULL && strchr(l, '[') == NULL;
        /* shared libraries' own data (+ the anonymous .bss right after them): libc/stdio internals, noise */
        int lib = is_so || (anon && prev_so);
        prev_so = is_so;
        if (!lib && l[1] == 'r' && l[2] == 'w' && !strstr(l, "[vvar") && !strstr(l, "[vsyscall") && !strstr(l, "[stack")) {
            int ex = 0;
            for (int i = 0; i < nexe; i++) if (a >= exe_lo[i] && b <= exe_hi[i]) ex = 1;
            extern char __bss_start[], _end[];
            if (a < (uint64_t)(uintptr_t)_end && b > (uint64_t)(uintptr_t)__bss_start) ex = 1;   /* our own .bss */
            if (a < (uint64_t)(uintptr_t)dl_p + 4 * (MAXD * 8ull) && b > (uint64_t)(uintptr_t)dl_p) ex = 1;   /* our buffers */
            if (blk_p && a < (uint64_t)(uintptr_t)(blk_n + 512) && b > (uint64_t)(uintptr_t)blk_p) ex = 1;
            if (a <= (uint64_t)(uintptr_t)diff_count && b > (uint64_t)(uintptr_t)diff_count) ex = 1;
            if (!ex) { R[nr].lo = a; R[nr].hi = b; nr++; }
        }
        if (!nl) break; l = nl + 1;
    }
}
static void clear_soft_dirty(void) { int fd = open("/proc/self/clear_refs", O_WRONLY); if (write(fd, "4", 1) != 1) {} close(fd); }

/* list of dirty page numbers (written into out, returns count) */
static long dirty_pages(uint64_t *out, long cap) {
    int fd = open("/proc/self/pagemap", O_RDONLY);
    static uint64_t ent[4096];
    long n = 0;
    for (int i = 0; i < nr; i++) {
        for (uint64_t pg = R[i].lo >> 12; pg < R[i].hi >> 12;) {
            uint64_t cnt = (R[i].hi >> 12) - pg; if (cnt > 4096) cnt = 4096;
            ssize_t k = pread(fd, ent, cnt * 8, (off_t)(pg * 8));
            if (k <= 0) break;
            for (uint64_t j = 0; j < (uint64_t)k / 8; j++)
                if ((ent[j] >> 55 & 1) && n < cap) out[n++] = pg + j;
            pg += (uint64_t)k / 8;
        }
    }
    close(fd);
    return n;
}

static uint64_t page_hash(uint64_t pg) {
    const uint64_t *p = (const uint64_t *)(uintptr_t)(pg << 12);
    uint64_t h = 0x9e3779b97f4a7c15ull;
    int i0 = 0;
    if (pg == live_lo >> 12) i0 = (int)((live_lo & 0xfff) / 8);     /* dead stack below rsp */
    for (int i = i0; i < 512; i++) { h ^= p[i]; h *= 0x100000001b3ull; h ^= h >> 29; }
    return h;
}

static int wr_all(int fd, const void *b, size_t n) { const char *c = b; while (n) { ssize_t k = write(fd, c, n); if (k <= 0) return -1; c += k; n -= (size_t)k; } return 0; }
static int rd_all(int fd, void *b, size_t n, int ms) {
    char *c = b;
    while (n) {
        struct pollfd pf = {fd, POLLIN, 0};
        if (poll(&pf, 1, ms) <= 0) return -1;
        ssize_t k = read(fd, c, n); if (k <= 0) return -1; c += k; n -= (size_t)k;
    }
    return 0;
}

/* ---------------------------------------------------------------- child */
/* fork shares file offsets with the parent: give the child private descriptions of regular files */
static void privatize_fds(int keep1, int keep2) {
    DIR *d = opendir("/proc/self/fd"); struct dirent *e;
    char p[64], path[4096];
    while (d && (e = readdir(d))) {
        int fd = atoi(e->d_name);
        if (e->d_name[0] == '.' || fd == dirfd(d) || fd == keep1 || fd == keep2) continue;
        snprintf(p, sizeof p, "/proc/self/fd/%d", fd);
        ssize_t n = readlink(p, path, sizeof path - 1);
        if (n > 7 && !memcmp(path, "socket:", 7)) {      /* X11/GL connection shared with the parent: cut it */
            int z = open("/dev/null", O_RDWR);
            if (z >= 0) { dup2(z, fd); close(z); }
            continue;
        }
        if (n <= 0 || path[0] != '/') continue;
        path[n] = 0;
        int fl = fcntl(fd, F_GETFL);
        off_t off = lseek(fd, 0, SEEK_CUR);
        if (off < 0) continue;
        int nfd = open(path, fl & (O_ACCMODE | O_APPEND));
        if (nfd < 0) continue;
        lseek(nfd, off, SEEK_SET);
        dup2(nfd, fd); close(nfd);
    }
    if (d) closedir(d);
}
void (*wn_diff_child_fn)(void *);
void *wn_diff_child_ctx;
/* WN_DIFF_SELF=1: the child runs the same lifted function with the lifter's BLOCK_PREFIX code off (instead of the
 * original machine code): the native fast paths must leave memory bit for bit as the lifted code without them */
extern int wn_block_prefix_off;     /* runtime/wn_main.c */
static wn_diffregs self_in;
static uint64_t self_addr;
WN_FN void f_fa8ae0_body(uint64_t rdi, uint64_t rsp);
static void self_child(void *p) {
    (void)p;
    wn_block_prefix_off = getenv("WN_DIFF_SELF")[0] == '1';     /* 2: the same code both sides (the noise floor) */
    if (self_addr == 0xfa8ae0) f_fa8ae0_body(self_in.g[WN_G_rdi], self_in.rsp);
}
static void child_main(uint64_t a, const wn_diffregs *in, int to_parent, int from_parent) {
    alarm(20);
    privatize_fds(to_parent, from_parent);
    clear_soft_dirty();
    wn_diffregs out; memset(&out, 0, sizeof out);
    child_arm_blocks();
    if (wn_diff_child_fn) wn_diff_child_fn(wn_diff_child_ctx);     /* a host variant instead of the original */
    else wn_call_orig(a, in, &out);
    long nd = dirty_pages(dl_c, MAXD);
    wr_all(to_parent, &out, sizeof out);
    wr_all(to_parent, &nd, sizeof nd);
    wr_all(to_parent, dl_c, (size_t)nd * 8);
    long np;
    if (rd_all(from_parent, &np, sizeof np, 60000)) _exit(1);
    if (rd_all(from_parent, un, (size_t)np * 8, 60000)) _exit(1);
    for (long i = 0; i < np; i++) { uint64_t h = page_hash(un[i]); wr_all(to_parent, &h, 8); }
    /* page contents on request: index list terminated by -1 */
    for (;;) {
        long i;
        if (rd_all(from_parent, &i, sizeof i, 60000) || i < 0) break;
        wr_all(to_parent, (void *)(uintptr_t)(un[i] << 12), 4096);
    }
    _exit(0);
}

/* ---------------------------------------------------------------- block traces */
static int blk_active;
extern const uint64_t wn_blkaddrs[];
void wn_blk(uint64_t a, uint64_t rax, uint64_t rcx, uint64_t rdx, uint64_t rbx, uint64_t rsp, uint64_t rbp, uint64_t rsi,
            uint64_t rdi, uint64_t r8, uint64_t r9, uint64_t r10, uint64_t r11, uint64_t r12, uint64_t r13, uint64_t r14, uint64_t r15) {
    if (!blk_active || gettid() != cur_tid || blk_n[0] >= BLKMAX) return;
    blkrec *b = &blk_p[blk_n[0]++];
    uint64_t v[16] = {rax, rcx, rdx, rbx, rsp, rbp, rsi, rdi, r8, r9, r10, r11, r12, r13, r14, r15};
    b->a = a; memcpy(b->r, v, sizeof v);
}
/* child: int3 at every traced block start, record, step over with TF */
#include <ucontext.h>
static uint64_t step_addr;
static uint8_t orig_byte(uint64_t a) {
    int fd = open("/proc/self/exe", O_RDONLY); (void)fd; close(fd);
    return 0;
}
static uint8_t saved_bytes[65536];
static int blk_index(uint64_t a) { for (int i = 0; wn_blkaddrs[i]; i++) if (wn_blkaddrs[i] == a) return i; return -1; }
static void on_trap(int sig, siginfo_t *si, void *ctx) {
    (void)sig; (void)si;
    ucontext_t *uc = ctx;
    greg_t *g = uc->uc_mcontext.gregs;
    if (step_addr) {                       /* single step done: re-arm the breakpoint */
        *(uint8_t *)(uintptr_t)step_addr = 0xcc;
        step_addr = 0;
        g[REG_EFL] &= ~0x100;
        return;
    }
    uint64_t a = (uint64_t)g[REG_RIP] - 1;
    int i = blk_index(a);
    if (i < 0) return;
    if (blk_n[1] < BLKMAX) {
        blkrec *b = &blk_c[blk_n[1]++];
        b->a = a;
        uint64_t v[16] = {g[REG_RAX], g[REG_RCX], g[REG_RDX], g[REG_RBX], g[REG_RSP], g[REG_RBP], g[REG_RSI], g[REG_RDI],
                          g[REG_R8], g[REG_R9], g[REG_R10], g[REG_R11], g[REG_R12], g[REG_R13], g[REG_R14], g[REG_R15]};
        memcpy(b->r, v, sizeof v);
    }
    *(uint8_t *)(uintptr_t)a = saved_bytes[i];
    g[REG_RIP] = (greg_t)a;
    g[REG_EFL] |= 0x100;
    step_addr = a;
}
static void child_arm_blocks(void) {
    if (!wn_blkaddrs[0]) return;
    struct sigaction sa; memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = on_trap; sa.sa_flags = SA_SIGINFO;
    sigaction(SIGTRAP, &sa, NULL);
    for (int i = 0; wn_blkaddrs[i]; i++) {
        uint64_t a = wn_blkaddrs[i];
        mprotect((void *)(uintptr_t)(a & ~0xfffull), 8192, PROT_READ | PROT_WRITE | PROT_EXEC);
        saved_bytes[i] = *(uint8_t *)(uintptr_t)a;
        *(uint8_t *)(uintptr_t)a = 0xcc;
    }
    (void)orig_byte;
}
static void blk_compare(void) {
    long np = blk_n[0], nc = blk_n[1];
    if (!np && !nc) return;
    static const char *gn[16] = {"rax", "rcx", "rdx", "rbx", "rsp", "rbp", "rsi", "rdi", "r8", "r9", "r10", "r11", "r12", "r13", "r14", "r15"};
    long n = np < nc ? np : nc;
    for (long i = 0; i < n; i++) {
        blkrec *p = &blk_p[i], *c = &blk_c[i];
        int d = p->a != c->a;
        if (d || memcmp(p->r, c->r, sizeof p->r)) {
            fprintf(dlog, "  block #%ld: lifted %#llx original %#llx\n", i, (unsigned long long)p->a, (unsigned long long)c->a);
            if (i) fprintf(dlog, "    previous block %#llx\n", (unsigned long long)blk_p[i - 1].a);
            for (int r = 0; r < 16; r++)
                if (p->r[r] != c->r[r]) fprintf(dlog, "    %s: lifted %#llx original %#llx\n", gn[r], (unsigned long long)p->r[r], (unsigned long long)c->r[r]);
            if (!d) { /* registers differ but path is the same: keep looking for the first path divergence */
                for (long j = i + 1; j < n; j++) if (blk_p[j].a != blk_c[j].a) {
                    fprintf(dlog, "  path diverges at #%ld: lifted %#llx original %#llx (after %#llx)\n", j,
                            (unsigned long long)blk_p[j].a, (unsigned long long)blk_c[j].a, (unsigned long long)blk_p[j - 1].a);
                    break;
                }
            }
            return;
        }
    }
    if (np != nc) fprintf(dlog, "  block traces: lifted %ld blocks, original %ld\n", np, nc);
    else fprintf(dlog, "  block traces identical (%ld blocks)\n", np);
}

/* stop the world: other threads park in a signal handler while a test runs */
#include <dirent.h>
static volatile int world_stopped;
static int parked;
static uint64_t parked_sp[256]; static int nparked_sp;
static void park(int sig) {
    (void)sig;
    int i = __atomic_fetch_add(&nparked_sp, 1, __ATOMIC_SEQ_CST);
    if (i < 256) parked_sp[i] = (uint64_t)(uintptr_t)&i;
    __atomic_add_fetch(&parked, 1, __ATOMIC_SEQ_CST);
    /* bounded: a tested function may wait for a parked thread (render queue); release after 3 s */
    double t0 = now_s();
    while (__atomic_load_n(&world_stopped, __ATOMIC_ACQUIRE) && now_s() - t0 < 3) sched_yield();
    __atomic_sub_fetch(&parked, 1, __ATOMIC_SEQ_CST);
}
static void stop_world(void) {
    static int inst;
    if (!inst) { struct sigaction sa; memset(&sa, 0, sizeof sa); sa.sa_handler = park; sa.sa_flags = SA_RESTART; sigaction(SIGRTMIN + 3, &sa, NULL); inst = 1; }
    world_stopped = 1;
    nparked_sp = 0;
    int me = gettid(), n = 0;
    DIR *d = opendir("/proc/self/task"); struct dirent *e;
    while (d && (e = readdir(d))) {
        int t = atoi(e->d_name);
        if (t > 0 && t != me && !tgkill(getpid(), t, SIGRTMIN + 3)) n++;
    }
    if (d) closedir(d);
    double t0 = now_s();
    while (__atomic_load_n(&parked, __ATOMIC_ACQUIRE) < n && now_s() - t0 < 2) sched_yield();
}
static void start_world(void) { __atomic_store_n(&world_stopped, 0, __ATOMIC_RELEASE); }

int wn_diff_begin(uint64_t a, wn_diffregs *in) {
    int z = 0;
    if (!__atomic_compare_exchange_n(&busy, &z, 1, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return -1;
    in_diff = 1;
    t_begin = now_s();
    cur_tid = gettid();
    if (!blk_p) {
        blk_p = mmap(NULL, 2 * BLKMAX * sizeof(blkrec) + 4096, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
        blk_c = blk_p + BLKMAX; blk_n = (long *)(blk_c + BLKMAX);
    }
    blk_n[0] = blk_n[1] = 0;
    blk_active = wn_blkaddrs[0] != 0;
    if (!dl_p) {
        dl_p = mmap(NULL, 4 * MAXD * 8ull, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        dl_c = dl_p + MAXD; un = dl_p + 2 * MAXD;
    }
    live_lo = in->rsp + 8;
    /* R_X86_64_COPY objects: the original code reads them from the image, the lifted code from the host */
    int ci = 0;
    for (const wn_copyent *c = wn_copies; c->addr; c++, ci++)
        if (copy_src[ci] && c->size) memcpy((void *)(uintptr_t)c->addr, copy_src[ci], c->size);
    stop_world();
    read_regions();
    int p2c[2], c2p[2];
    if (pipe(p2c) || pipe(c2p)) wn_fatal("diff: pipe");
    if (getenv("WN_DIFF_SELF") && *getenv("WN_DIFF_SELF") >= '1') { self_in = *in; self_addr = a; wn_diff_child_fn = self_child; }
    fflush(NULL);
    int pid = fork();
    if (pid == 0) { close(p2c[1]); close(c2p[0]); child_main(a, in, c2p[1], p2c[0]); }
    close(p2c[0]); close(c2p[1]);
    cur.pid = pid; cur.to_child = p2c[1]; cur.from_child = c2p[0]; cur.addr = a; cur.in = *in;
    clear_soft_dirty();
    return pid;
}

static int cmp_u64(const void *a, const void *b) { uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b; return x < y ? -1 : x > y; }

static const char *gname[16] = {"rax", "rcx", "rdx", "rbx", "rsp", "rbp", "rsi", "rdi", "r8", "r9", "r10", "r11", "r12", "r13", "r14", "r15"};

void wn_diff_end(int tok, uint64_t a, wn_diffregs *out, uint64_t outmask) {
    if (tok < 0) return;
    if (cur.pid < 0 || cur.addr != a || cur_tid != gettid()) { in_diff = 0; return; }   /* abandoned */
    if (tok < 0) return;
    diff_count[(unsigned)(wn_func_of(a) - wn_functab)]++;
    long ndp = dirty_pages(dl_p, MAXD);
    wn_diffregs co; long ndc;
    int bad = 0;
    tested++;
    if (rd_all(cur.from_child, &co, sizeof co, 30000) || rd_all(cur.from_child, &ndc, sizeof ndc, 30000) ||
        rd_all(cur.from_child, dl_c, (size_t)ndc * 8, 30000)) {
        fprintf(dlog, "[diff] %#llx: original crashed or timed out\n", (unsigned long long)a);
        kill(cur.pid, SIGKILL); waitpid(cur.pid, NULL, 0); close(cur.to_child); close(cur.from_child);
        in_diff = 0; start_world(); __atomic_store_n(&busy, 0, __ATOMIC_RELEASE); return;
    }
    /* union of dirty pages, minus the dead part of the guest stack (below the return-address slot) */
    /* native (host) thread stacks are not guest state */
    uint64_t sps[260]; int nsp = 0;
    sps[nsp++] = (uint64_t)(uintptr_t)&nsp;
    for (int i = 0; i < nparked_sp && i < 256; i++) sps[nsp++] = parked_sp[i];
    long nu = 0;
    for (long i = 0; i < ndp; i++) un[nu++] = dl_p[i];
    for (long i = 0; i < ndc; i++) un[nu++] = dl_c[i];
    qsort(un, (size_t)nu, 8, cmp_u64);
    long k = 0;
    uint64_t stk_dead_lo = (cur.in.rsp - (1 << 20)) >> 12, stk_dead_hi = (cur.in.rsp + 8) >> 12;
    for (long i = 0; i < nu; i++) {
        if (k && un[k - 1] == un[i]) continue;
        if (un[i] >= stk_dead_lo && un[i] < stk_dead_hi) continue;
        int native = 0;
        for (int q = 0; q < nr && !native; q++)
            if ((un[i] << 12) >= R[q].lo && (un[i] << 12) < R[q].hi)
                for (int z = 0; z < nsp; z++) if (sps[z] >= R[q].lo && sps[z] < R[q].hi) { native = 1; break; }
        if (native) continue;
        un[k++] = un[i];
    }
    nu = k;
    wr_all(cur.to_child, &nu, sizeof nu);
    wr_all(cur.to_child, un, (size_t)nu * 8);
    /* registers */
    /* rdx/xmm1 are compared only as secondary results: address-taken functions return them even
     * when they are just clobbered scratch registers (noise), so they never fail a test alone */
    int minor = 0;
    if ((outmask >> WN_G_rdx & 1) && out->g[WN_G_rdx] != co.g[WN_G_rdx]) minor++;
    if ((outmask >> 17 & 1) && memcmp(&out->x[1], &co.x[1], 16)) minor++;
    for (int r = 0; r < 16; r++)
        if (r != WN_G_rdx && (outmask >> r & 1) && out->g[r] != co.g[r]) {
            if (!bad++) fprintf(dlog, "[diff] MISMATCH %#llx\n", (unsigned long long)a);
            fprintf(dlog, "  %s: lifted %#llx original %#llx\n", gname[r], (unsigned long long)out->g[r], (unsigned long long)co.g[r]);
        }
    for (int x = 0; x < 1; x++)
        if ((outmask >> (16 + x) & 1) && memcmp(&out->x[x], &co.x[x], 16)) {
            v4u l = VU(out->x[x]), o = VU(co.x[x]);
            if (!bad++) fprintf(dlog, "[diff] MISMATCH %#llx\n", (unsigned long long)a);
            fprintf(dlog, "  xmm%d: lifted %08x %08x %08x %08x original %08x %08x %08x %08x\n", x, l[0], l[1], l[2], l[3], o[0], o[1], o[2], o[3]);
        }
    /* pages */
    int shown = 0;
    for (long i = 0; i < nu; i++) {
        uint64_t h;
        if (rd_all(cur.from_child, &h, 8, 30000)) break;
        if (h != page_hash(un[i])) {
            if (!bad++) fprintf(dlog, "[diff] MISMATCH %#llx\n", (unsigned long long)a);
            if (shown < 64) {
                static uint64_t pg[512];
                long req = i;
                /* contents are fetched after all hashes are read */
                (void)req;
            }
            un[nu + shown] = (uint64_t)i;   /* remember index */
            shown++;
        }
    }
    for (int s = 0; s < shown && s < 64; s++) {
        long idx = (long)un[nu + s];
        static uint64_t pg[512];
        wr_all(cur.to_child, &idx, sizeof idx);
        if (rd_all(cur.from_child, pg, 4096, 30000)) break;
        const uint64_t *mine = (const uint64_t *)(uintptr_t)(un[idx] << 12);
        int lines = 0;
        for (int q = 0; q < 512 && lines < 6; q++)
            if (pg[q] != mine[q] && (un[idx] != live_lo >> 12 || (un[idx] << 12) + 8 * (uint64_t)q >= live_lo)) {
                fprintf(dlog, "  mem %#llx: lifted %016llx original %016llx\n", (unsigned long long)((un[idx] << 12) + 8 * (uint64_t)q),
                        (unsigned long long)mine[q], (unsigned long long)pg[q]);
                lines++;
            }
    }
    if (shown > 4) fprintf(dlog, "  ... %d differing pages\n", shown);
    long end = -1; wr_all(cur.to_child, &end, sizeof end);
    close(cur.to_child); close(cur.from_child);
    waitpid(cur.pid, NULL, 0);
    if (bad && minor) fprintf(dlog, "  (rdx/xmm1 also differ)\n");
    blk_active = 0;
    if (bad) blk_compare();
    if (bad) {
        mismatched++;
        fprintf(dlog, "  args: rdi %#llx rsi %#llx rdx %#llx rcx %#llx r8 %#llx r9 %#llx rsp %#llx\n",
                (unsigned long long)cur.in.g[WN_G_rdi], (unsigned long long)cur.in.g[WN_G_rsi], (unsigned long long)cur.in.g[WN_G_rdx],
                (unsigned long long)cur.in.g[WN_G_rcx], (unsigned long long)cur.in.g[WN_G_r8], (unsigned long long)cur.in.g[WN_G_r9],
                (unsigned long long)cur.in.rsp);
        if (diff_stop) { fprintf(dlog, "[diff] stop\n"); fflush(dlog); _exit(3); }
    } else if (wn_verbose > 1) fprintf(dlog, "[diff] ok %#llx (%ld pages)\n", (unsigned long long)a, nu);
    if (tested % 200 == 0) fprintf(dlog, "[diff] %ld tested, %ld mismatched\n", tested, mismatched);
    in_diff = 0;
    start_world();
    __atomic_store_n(&busy, 0, __ATOMIC_RELEASE);
}
#endif
