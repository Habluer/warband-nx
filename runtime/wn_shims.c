/* Shims for imports that cannot be called directly: variadic functions (guest argument registers +
 * guest stack, or a guest va_list), callbacks into guest code, glibc internals, C++ runtime hooks. */
#define _GNU_SOURCE
#include "wn_decls.h"
#include "wn_host.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <pthread.h>
#include <sys/stat.h>
#ifndef __SWITCH__
#include <sys/select.h>
#endif
#include <stdint.h>
#include <unistd.h>

/* ---------------------------------------------------------------- argument sources */
typedef struct {
    int kind;                 /* 0: wn_va (registers + stack), 1: guest SysV va_list */
    wn_va *va;
    int gi, fi;               /* next gp / fp register index */
    uint64_t stack;           /* next stack slot */
    uint64_t gva;             /* guest va_list address */
} argsrc;

static void src_regs(argsrc *s, wn_va *va, int used_gp) {
    s->kind = 0; s->va = va; s->gi = used_gp; s->fi = 0; s->stack = va->stack;
}
static void src_valist(argsrc *s, uint64_t gva) { s->kind = 1; s->gva = gva; }

static uint64_t next_gp(argsrc *s) {
    if (s->kind == 0) {
        if (s->gi < 6) return s->va->gp[s->gi++];
        uint64_t v = LD64(s->stack); s->stack += 8; return v;
    }
    uint32_t gp = LD32(s->gva);
    if (gp < 48) { uint64_t v = LD64(LD64(s->gva + 16) + gp); ST32(s->gva, gp + 8); return v; }
    uint64_t ov = LD64(s->gva + 8); uint64_t v = LD64(ov); ST64(s->gva + 8, ov + 8); return v;
}
static double next_fp(argsrc *s) {
    if (s->kind == 0) {
        if (s->fi < 8) return ((v2d)s->va->fp[s->fi++])[0];
        double v = LDD(s->stack); s->stack += 8; return v;
    }
    uint32_t fp = LD32(s->gva + 4);
    if (fp < 176) { double v = LDD(LD64(s->gva + 16) + fp); ST32(s->gva + 4, fp + 16); return v; }
    uint64_t ov = LD64(s->gva + 8); double v = LDD(ov); ST64(s->gva + 8, ov + 8); return v;
}

/* printf-style formatting of guest arguments: each conversion is handed to the host snprintf */
static int wn_format(char *out, size_t cap, const char *fmt, argsrc *src) {
    size_t n = 0;
    char spec[64];
    char tmp[512];
#define PUT(str, len) do { size_t l_ = (len); if (n < cap) memcpy(out + n, str, (n + l_ < cap) ? l_ : cap - n); n += l_; } while (0)
    for (const char *p = fmt; *p;) {
        if (*p != '%') { const char *q = strchr(p, '%'); size_t l = q ? (size_t)(q - p) : strlen(p); PUT(p, l); p += l; continue; }
        const char *st = p++;
        if (*p == '%') { PUT("%", 1); p++; continue; }
        while (*p && strchr("-+ #0'", *p)) p++;
        int star_w = 0, star_p = 0, wv = 0, pv = 0;
        if (*p == '*') { star_w = 1; p++; } else while (*p >= '0' && *p <= '9') p++;
        if (*p == '.') { p++; if (*p == '*') { star_p = 1; p++; } else while (*p >= '0' && *p <= '9') p++; }
        int lng = 0;
        while (*p && strchr("hlLqjzt", *p)) { if (*p == 'L') lng = 2; p++; }
        char conv = *p ? *p++ : 0;
        size_t sl = (size_t)(p - st);
        if (sl >= sizeof spec) sl = sizeof spec - 1;
        memcpy(spec, st, sl); spec[sl] = 0;
        if (star_w) wv = (int)next_gp(src);
        if (star_p) pv = (int)next_gp(src);
        int k = 0;
        char *buf = tmp; size_t bcap = sizeof tmp;
        switch (conv) {
        case 'd': case 'i': case 'u': case 'x': case 'X': case 'o': case 'c': case 'p': {
            uint64_t v = next_gp(src);
            if (star_w && star_p) k = snprintf(buf, bcap, spec, wv, pv, v);
            else if (star_w) k = snprintf(buf, bcap, spec, wv, v);
            else if (star_p) k = snprintf(buf, bcap, spec, pv, v);
            else k = snprintf(buf, bcap, spec, v);
            break;
        }
        case 's': {
            const char *v = (const char *)(uintptr_t)next_gp(src);
            size_t need = (v ? strlen(v) : 6) + 64 + (star_w ? (size_t)(wv < 0 ? -wv : wv) : 0);
            if (need > bcap) { buf = malloc(need); bcap = need; }
            if (star_w && star_p) k = snprintf(buf, bcap, spec, wv, pv, v);
            else if (star_w) k = snprintf(buf, bcap, spec, wv, v);
            else if (star_p) k = snprintf(buf, bcap, spec, pv, v);
            else k = snprintf(buf, bcap, spec, v);
            break;
        }
        case 'f': case 'F': case 'e': case 'E': case 'g': case 'G': case 'a': case 'A': {
            if (lng == 2) wn_fatal("printf %%L%c not supported", conv);
            double v = next_fp(src);
            if (star_w && star_p) k = snprintf(buf, bcap, spec, wv, pv, v);
            else if (star_w) k = snprintf(buf, bcap, spec, wv, v);
            else if (star_p) k = snprintf(buf, bcap, spec, pv, v);
            else k = snprintf(buf, bcap, spec, v);
            break;
        }
        case 'n': { uint64_t v = next_gp(src); *(int *)(uintptr_t)v = (int)n; break; }
        default: PUT(spec, sl); continue;
        }
        if (k > 0) {
            if ((size_t)k >= bcap) {       /* long conversion: redo with exact size */
                char *b2 = malloc((size_t)k + 1);
                if (conv == 's') { const char *v = NULL; (void)v; }
                memcpy(b2, buf, bcap - 1); b2[bcap - 1] = 0; PUT(b2, bcap - 1); free(b2);
            } else PUT(buf, (size_t)k);
        }
        if (buf != tmp) free(buf);
    }
    if (cap) out[n < cap ? n : cap - 1] = 0;
#undef PUT
    return (int)n;
}

/* formats into buf (cap bytes) or a malloc'd block if it does not fit; free with format_free */
static char *format_alloc_buf(char *buf, size_t cap, const char *fmt, argsrc *src, int *len) {
    argsrc save = *src;
    int n = wn_format(buf, cap, fmt, src);
    *len = n;
    if ((size_t)n < cap) return buf;
    char *r = malloc((size_t)n + 1);
    *src = save; wn_format(r, (size_t)n + 1, fmt, src);
    return r;
}
#define format_alloc(fmt, src, len) format_alloc_buf(fbuf_, sizeof fbuf_, fmt, src, len)
#define format_free(b) do { if ((b) != fbuf_) free(b); } while (0)

uint64_t wns_snprintf(wn_va *va) {
    argsrc s; src_regs(&s, va, 3);
    return (uint64_t)(int64_t)wn_format((char *)(uintptr_t)va->gp[0], va->gp[1], (const char *)(uintptr_t)va->gp[2], &s);
}
uint64_t wns___snprintf_chk(wn_va *va) {       /* (s, maxlen, flag, slen, fmt, ...) */
    argsrc s; src_regs(&s, va, 5);
    return (uint64_t)(int64_t)wn_format((char *)(uintptr_t)va->gp[0], va->gp[1], (const char *)(uintptr_t)va->gp[4], &s);
}
uint64_t wns___sprintf_chk(wn_va *va) {        /* (s, flag, slen, fmt, ...) */
    argsrc s; src_regs(&s, va, 4);
    size_t cap = va->gp[2] == (uint64_t)-1 ? (size_t)1 << 30 : va->gp[2];
    return (uint64_t)(int64_t)wn_format((char *)(uintptr_t)va->gp[0], cap, (const char *)(uintptr_t)va->gp[3], &s);
}
uint64_t wns___fprintf_chk(wn_va *va) {        /* (fp, flag, fmt, ...) */
    argsrc s; src_regs(&s, va, 3); char fbuf_[4096];
    int n; char *b = format_alloc((const char *)(uintptr_t)va->gp[2], &s, &n);
    fwrite(b, 1, (size_t)n, (FILE *)(uintptr_t)va->gp[0]); format_free(b);
    return (uint64_t)(int64_t)n;
}
uint64_t wns___printf_chk(wn_va *va) {         /* (flag, fmt, ...) */
    argsrc s; src_regs(&s, va, 2); char fbuf_[4096];
    int n; char *b = format_alloc((const char *)(uintptr_t)va->gp[1], &s, &n);
    fwrite(b, 1, (size_t)n, stdout); format_free(b);
    return (uint64_t)(int64_t)n;
}
uint64_t wns___vsnprintf_chk(uint64_t s_, uint64_t maxlen, uint64_t flag, uint64_t slen, uint64_t fmt, uint64_t ap) {
    (void)flag; (void)slen;
    argsrc s; src_valist(&s, ap);
    return (uint64_t)(int64_t)wn_format((char *)(uintptr_t)s_, maxlen, (const char *)(uintptr_t)fmt, &s);
}
uint64_t wns___vsprintf_chk(uint64_t s_, uint64_t flag, uint64_t slen, uint64_t fmt, uint64_t ap) {
    (void)flag;
    argsrc s; src_valist(&s, ap);
    size_t cap = slen == (uint64_t)-1 ? (size_t)1 << 30 : slen;
    return (uint64_t)(int64_t)wn_format((char *)(uintptr_t)s_, cap, (const char *)(uintptr_t)fmt, &s);
}
void wns__ZSt24__throw_out_of_range_fmtPKcz(wn_va *va) {
    argsrc s; src_regs(&s, va, 1); char fbuf_[4096];
    int n; char *b = format_alloc((const char *)(uintptr_t)va->gp[0], &s, &n);
    wn_fatal("std::out_of_range: %s", b);
}

/* scanf family: every argument is a pointer, so forward up to 24 of them */
#define SC_N 24
static void scan_ptrs(argsrc *s, uint64_t *p) { for (int i = 0; i < SC_N; i++) p[i] = next_gp(s); }
#define SC_ARGS(p) (void *)p[0], (void *)p[1], (void *)p[2], (void *)p[3], (void *)p[4], (void *)p[5], (void *)p[6], \
    (void *)p[7], (void *)p[8], (void *)p[9], (void *)p[10], (void *)p[11], (void *)p[12], (void *)p[13], (void *)p[14], \
    (void *)p[15], (void *)p[16], (void *)p[17], (void *)p[18], (void *)p[19], (void *)p[20], (void *)p[21], (void *)p[22], (void *)p[23]
static int count_conv(const char *f) {
    int n = 0;
    for (; *f; f++) if (*f == '%') { if (f[1] == '%') { f++; continue; } if (f[1] != '*') n++; }
    return n;
}
uint64_t wns_sscanf(wn_va *va) {
    const char *fmt = (const char *)(uintptr_t)va->gp[1];
    if (count_conv(fmt) > SC_N) wn_fatal("sscanf with too many conversions: %s", fmt);
    argsrc s; src_regs(&s, va, 2); uint64_t p[SC_N]; scan_ptrs(&s, p);
    return (uint64_t)(int64_t)sscanf((const char *)(uintptr_t)va->gp[0], fmt, SC_ARGS(p));
}
uint64_t wns_fscanf(wn_va *va) {
    const char *fmt = (const char *)(uintptr_t)va->gp[1];
    if (count_conv(fmt) > SC_N) wn_fatal("fscanf with too many conversions: %s", fmt);
    argsrc s; src_regs(&s, va, 2); uint64_t p[SC_N]; scan_ptrs(&s, p);
    return (uint64_t)(int64_t)fscanf((FILE *)(uintptr_t)va->gp[0], fmt, SC_ARGS(p));
}

/* ---------------------------------------------------------------- process start / exit / atexit */
typedef struct { uint64_t fn, arg; } atexit_ent;
static atexit_ent atexit_list[16384];    /* static: no heap traffic the original would not have */
static int atexit_n;
static pthread_mutex_t atexit_lock = PTHREAD_MUTEX_INITIALIZER;

uint64_t wns___cxa_atexit(uint64_t fn, uint64_t arg, uint64_t dso, uint64_t rsp) {
    (void)dso; (void)rsp;
    pthread_mutex_lock(&atexit_lock);
    if (atexit_n == 16384) wn_fatal("too many atexit handlers");
    atexit_list[atexit_n++] = (atexit_ent){fn, arg};
    pthread_mutex_unlock(&atexit_lock);
    return 0;
}

static void run_atexit(uint64_t rsp) {
    while (atexit_n > 0) {
        atexit_ent e = atexit_list[--atexit_n];
        wn_ucall_args(e.fn, e.arg, 0, 0, 0, rsp);
    }
}

void wns_exit(uint64_t status, uint64_t rsp) {
#ifdef __SWITCH__
    /* the game's render and other threads are still running: its destructors would free what they use, and
     * returning to the loader unmaps the code they execute (Instruction Abort at quit). End the process. */
    extern void wnx_exit_process(int) __attribute__((noreturn));
    (void)rsp;
    wnx_exit_process((int)status);
#endif
    run_atexit(rsp - 512);
    fflush(NULL);
#ifdef WN_DIFF
    extern void wn_diff_exit(void);
    wn_diff_exit();
    _exit((int)status);
#endif
    exit((int)status);
}

uint64_t wns___libc_start_main(uint64_t main_, uint64_t argc, uint64_t argv, uint64_t init, uint64_t fini,
                               uint64_t rtld_fini, uint64_t stack_end, uint64_t rsp) {
    (void)fini; (void)rtld_fini; (void)stack_end;
    uint64_t envp = argv + 8 * (argc + 1);
    if (init) wn_ucall_args(init, argc, argv, envp, 0, rsp);
    if (wn_verbose) fprintf(stderr, "[wn] constructors done, entering main\n");
    wn_uret r = wn_ucall_args(main_, argc, argv, envp, 0, rsp);
    wns_exit((uint32_t)r.rax, rsp);
    return 0;
}

/* ---------------------------------------------------------------- threads */
typedef struct { uint64_t fn, arg; size_t stack; } thr_start;
static void *thr_tramp(void *p) {
    thr_start t = *(thr_start *)p;
    free(p);
    wn_tls_init_thread();
    extern void wnx_det_seed_register(uint32_t *) __attribute__((weak));     /* wn_nx_bench.c: det mode */
    if (wnx_det_seed_register) wnx_det_seed_register(&wn_rand_seed);
    extern int wnx_prof_thread(const char *) __attribute__((weak));
    if (wnx_prof_thread) wnx_prof_thread("thread");
    extern void wnx_pin_core(int, const char *) __attribute__((weak));
    if (wnx_pin_core) wnx_pin_core(2, "game");      /* the render thread moves to core 1 at its first frame */
    uint64_t top = wn_new_stack(t.stack);
    wn_uret r = wn_ucall_args(t.fn, t.arg, 0, 0, 0, top - 8);
    return (void *)(uintptr_t)r.rax;
}
uint64_t wns_pthread_create(uint64_t th, uint64_t attr, uint64_t fn, uint64_t arg, uint64_t rsp) {
    (void)rsp;
    thr_start *t = malloc(sizeof *t);
    t->fn = fn; t->arg = arg; t->stack = 16 << 20;
#ifdef __SWITCH__
    pthread_attr_t a;      /* native stack for the lifted code (the guest attr has no size) */
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, 16 << 20);
    (void)attr;
    return (uint64_t)(int64_t)pthread_create((pthread_t *)(uintptr_t)th, &a, thr_tramp, t);
#endif
    return (uint64_t)(int64_t)pthread_create((pthread_t *)(uintptr_t)th, (const pthread_attr_t *)(uintptr_t)attr, thr_tramp, t);
}

/* ---------------------------------------------------------------- C++ runtime (exceptions: wn_eh.cc) */
void wns___cxa_pure_virtual(void) { wn_fatal("pure virtual function called"); }

void wns___stack_chk_fail(void) { wn_fatal("stack smashing detected"); }

/* ---------------------------------------------------------------- glibc internals */
extern const uint64_t wn_tls_image_size;
uint64_t wns___tls_get_addr(uint64_t ti) { return wn_tp() - wn_tls_image_size + LD64(ti + 8); }
uint64_t wns___popcountdi2(uint64_t v) { return (uint64_t)__builtin_popcountll(v); }
uint64_t wns___xstat(uint64_t ver, uint64_t path, uint64_t buf) {
    (void)ver;
#if defined(__x86_64__) && defined(__linux__)
    return (uint64_t)(int64_t)stat((const char *)(uintptr_t)path, (struct stat *)(uintptr_t)buf);
#else
    /* x86-64 glibc struct stat (144 bytes): st_mode @24, st_size @48, st_blksize @56, st_blocks @64,
     * st_atim @72, st_mtim @88, st_ctim @104 */
    struct stat st;
    int r = stat((const char *)(uintptr_t)path, &st);
    if (r == 0) {
        uint8_t *g = (uint8_t *)(uintptr_t)buf;
        memset(g, 0, 144);
        uint32_t mode = (uint32_t)st.st_mode;
        memcpy(g + 24, &mode, 4);
        uint64_t sz = (uint64_t)st.st_size, nl = 1, at = (uint64_t)st.st_atime, mt = (uint64_t)st.st_mtime, ct = (uint64_t)st.st_ctime;
        memcpy(g + 16, &nl, 8);
        memcpy(g + 48, &sz, 8);
        memcpy(g + 72, &at, 8); memcpy(g + 88, &mt, 8); memcpy(g + 104, &ct, 8);
    }
    return (uint64_t)(int64_t)r;
#endif
}
uint64_t wns___fdelt_chk(uint64_t d) { return d / (8 * sizeof(long)); }
float wns___atan2f_finite(float y, float x) { return atan2f(y, x); }
float wns___powf_finite(float x, float y) { return powf(x, y); }
uint64_t wns__IO_putc(uint64_t c, uint64_t f) { return (uint64_t)(int64_t)putc((int)c, (FILE *)(uintptr_t)f); }
uint64_t wns_backtrace(uint64_t buf, uint64_t n) { (void)buf; (void)n; return 0; }
uint64_t wns_backtrace_symbols(uint64_t buf, uint64_t n) { (void)buf; (void)n; return 0; }

/* ---------------------------------------------------------------- callbacks into guest code (TODO) */
#if !defined(__SWITCH__) && !defined(WN_NX_STUBS)
uint64_t wns_curl_easy_setopt(uint64_t h, uint64_t opt, uint64_t v) {
    extern int curl_easy_setopt(void *, int, ...);
    if (opt >= 20000 && opt < 30000) {
        if (wn_verbose) fprintf(stderr, "[wn] curl callback option %llu ignored\n", (unsigned long long)opt);
        return 0;
    }
    return (uint64_t)(int64_t)curl_easy_setopt((void *)(uintptr_t)h, (int)opt, v);
}
#endif
uint64_t wns__ZN4FMOD7Channel11setCallbackEPF11FMOD_RESULTP12FMOD_CHANNEL25FMOD_CHANNEL_CALLBACKTYPEPvS5_E(uint64_t ch, uint64_t cb) {
    /* the FMOD replacement (runtime/nx/wn_fmod.c) calls end callbacks; with the real FMOD they are dropped */
    extern int wn_fmod_set_callback(uint64_t, uint64_t) __attribute__((weak));
    if (wn_fmod_set_callback) return (uint64_t)(int64_t)wn_fmod_set_callback(ch, cb);
    if (wn_verbose) fprintf(stderr, "[wn] FMOD channel callback ignored\n");
    return 0;
}

/* the game chdirs to SDL_GetBasePath(): that must be the game directory, not ours */
uint64_t wns_SDL_GetBasePath(void) {
    const char *d = getenv("WN_GAMEDIR");
    char buf[4096];
#ifdef __SWITCH__
    if (!d) d = WN_NX_GAMEDIR;
#endif
    if (!d) { if (!getcwd(buf, sizeof buf - 2)) buf[0] = 0; d = buf; }
    size_t n = strlen(d);
    char *r = malloc(n + 2);
    memcpy(r, d, n);
    if (n == 0 || d[n - 1] != '/') r[n++] = '/';
    r[n] = 0;
    return (uint64_t)(uintptr_t)r;
}

/* ---------------------------------------------------------------- CPU */
uint64_t wn_rdtsc(void) {
#if defined(__x86_64__)
    return __builtin_ia32_rdtsc();
#else
    /* Horizon traps cntvct_el0 at EL0, Linux traps cntpct_el0 */
    uint64_t v;
#ifdef __SWITCH__
    __asm__ volatile("mrs %0, cntpct_el0" : "=r"(v));
#else
    __asm__ volatile("mrs %0, cntvct_el0" : "=r"(v));
#endif
    return v;
#endif
}
void wn_cpuid(uint64_t *a, uint64_t *b, uint64_t *c, uint64_t *d) {
    uint32_t leaf = (uint32_t)*a;
    if (leaf == 0) { *a = 1; *b = 0x756e6547; *d = 0x49656e69; *c = 0x6c65746e; return; }   /* GenuineIntel */
    if (leaf == 1) { *a = 0x000306a9; *b = 0x00010800; *c = 0; *d = (1u << 25) | (1u << 26) | (1u << 23) | (1u << 15) | 1u; return; }
    *a = *b = *c = *d = 0;
}
static uint32_t mxcsr = 0x1f80;
uint32_t wn_get_mxcsr(void) { return mxcsr; }
void wn_set_mxcsr(uint32_t v) {
    if (v != mxcsr && wn_verbose) fprintf(stderr, "[wn] ldmxcsr %#x\n", v);
    mxcsr = v;
#if defined(__x86_64__)
    __builtin_ia32_ldmxcsr(v);
#endif
}
