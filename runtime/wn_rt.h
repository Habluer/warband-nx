/* Runtime contract of the lifted code (included by every generated file).
 * Portable C (GCC/Clang vector extensions); x86-64 and AArch64 hosts. */
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- vector views of an xmm register (all bit-casts are free) */
typedef float v4f __attribute__((vector_size(16)));
typedef double v2d __attribute__((vector_size(16)));
typedef int32_t v4i __attribute__((vector_size(16)));
typedef uint32_t v4u __attribute__((vector_size(16)));
typedef int64_t v2l __attribute__((vector_size(16)));
typedef uint64_t v2q __attribute__((vector_size(16)));
typedef int16_t v8s __attribute__((vector_size(16)));
typedef uint16_t v8w __attribute__((vector_size(16)));
typedef int8_t v16c __attribute__((vector_size(16)));
typedef uint8_t v16b __attribute__((vector_size(16)));
typedef float v2f __attribute__((vector_size(8)));
#define VU(...) ((v4u)(__VA_ARGS__))
#define VI(...) ((v4i)(__VA_ARGS__))
#define VD(...) ((v2d)(__VA_ARGS__))
#define VQ(...) ((v2q)(__VA_ARGS__))
#define VL(...) ((v2l)(__VA_ARGS__))
#define VW(...) ((v8w)(__VA_ARGS__))
#define VS(...) ((v8s)(__VA_ARGS__))
#define VB(...) ((v16b)(__VA_ARGS__))
#define VC(...) ((v16c)(__VA_ARGS__))
#define VU2F(...) ((v4f)(__VA_ARGS__))
#define VQ2F(...) ((v4f)(__VA_ARGS__))

/* ---- memory: guest pointers are host pointers; any alignment */
typedef uint8_t wn_u8u __attribute__((may_alias));
typedef uint16_t wn_u16u __attribute__((aligned(1), may_alias));
typedef uint32_t wn_u32u __attribute__((aligned(1), may_alias));
typedef uint64_t wn_u64u __attribute__((aligned(1), may_alias));
typedef float wn_f32u __attribute__((aligned(1), may_alias));
typedef double wn_f64u __attribute__((aligned(1), may_alias));
typedef v4f wn_v128u __attribute__((aligned(1), may_alias));
/* loads are inline memcpy (plain ldr/mov after optimisation): an under-aligned typedef lvalue passed
 * straight as a call argument crashes GCC's AArch64 backend (aarch64_function_arg_alignment ICE) */
#define WN_LDFN(name, T) static inline T name(uint64_t a) { T v; memcpy(&v, (const void *)(uintptr_t)a, sizeof v); return v; }
WN_LDFN(wn_ld8, uint8_t)
WN_LDFN(wn_ld16, uint16_t)
WN_LDFN(wn_ld32, uint32_t)
WN_LDFN(wn_ld64, uint64_t)
WN_LDFN(wn_ldf, float)
WN_LDFN(wn_ldd, double)
WN_LDFN(wn_ldv, v4f)
#define LD8(a) wn_ld8((uint64_t)(a))
#define LD16(a) wn_ld16((uint64_t)(a))
#define LD32(a) wn_ld32((uint64_t)(a))
#define LD64(a) wn_ld64((uint64_t)(a))
#define LDF(a) wn_ldf((uint64_t)(a))
#define LDD(a) wn_ldd((uint64_t)(a))
#define LDV(a) wn_ldv((uint64_t)(a))
#define WN_STFN(name, T) static inline void name(uint64_t a, T v) { memcpy((void *)(uintptr_t)a, &v, sizeof v); }
WN_STFN(wn_st8, uint8_t)
WN_STFN(wn_st16, uint16_t)
WN_STFN(wn_st32, uint32_t)
WN_STFN(wn_st64, uint64_t)
WN_STFN(wn_stv, v4f)
#define ST8(a, v) wn_st8((uint64_t)(a), (uint8_t)(v))
#define ST16(a, v) wn_st16((uint64_t)(a), (uint16_t)(v))
#define ST32(a, v) wn_st32((uint64_t)(a), (uint32_t)(v))
#define ST64(a, v) wn_st64((uint64_t)(a), (uint64_t)(v))
#define STV(a, v) wn_stv((uint64_t)(a), (v4f)(v))

/* ---- static data: either at its original address (WN_FIXED, x86 test build) or relocated */
#ifdef WN_FIXED
#define S(x) ((uint64_t)(x))
#define WN_SC(x) ((char *)(uintptr_t)(x))
#elif defined(WN_DYNIMG)
/* the image base is chosen at startup (the Switch loader maps the NRO only page-aligned, but the image
 * must keep the original addresses modulo 64 KB). A non-volatile asm with no inputs reads it: GCC
 * CSEs it, one load per function */
extern char *wn_imgp __attribute__((visibility("hidden")));
extern char wn_img_link[];
#define WN_SC(x) (wn_img_link + ((x) - WN_IMG_LO))  /* static initializers, moved to wn_imgp by the loader */
#if defined(__aarch64__)
static inline uint64_t wn_img_base(void) { uint64_t r; __asm__("adrp %0, wn_imgp\n\tldr %0, [%0, #:lo12:wn_imgp]" : "=r"(r)); return r; }
#else
static inline uint64_t wn_img_base(void) { uint64_t r; __asm__("movq wn_imgp(%%rip), %0" : "=r"(r)); return r; }
#endif
#define S(x) (wn_img_base() + ((x) - WN_IMG_LO))
#else
extern char wn_img[];
#define WN_SC(x) (wn_img + ((x) - WN_IMG_LO))      /* static initializers */
#if defined(__aarch64__)
/* AArch64 GCC ICEs (aarch64_function_arg_alignment) on some calls whose arguments are folded
 * `&wn_img[const]` expressions; an empty asm hides the symbol (it is CSE'd: one adrp/add per function) */
static inline uint64_t wn_img_base(void) { uint64_t r; __asm__("" : "=r"(r) : "0"((uint64_t)(uintptr_t)wn_img)); return r; }
#define S(x) (wn_img_base() + ((x) - WN_IMG_LO))
#else
#define S(x) ((uint64_t)(uintptr_t)(wn_img + ((x) - WN_IMG_LO)))
#endif
#endif

/* ---- code pointers: uniform wrappers, or the original guest values (WN_GUESTPTR: memory stays
 * bit-identical to the original process, used by the differential tester) */
#ifdef WN_GUESTPTR
#define WN_FPTR(g, f) ((uint64_t)(g))
#define WN_IPTR(g, f) ((uint64_t)(g))
#else
#define WN_FPTR(g, f) ((uint64_t)(uintptr_t)&f)
#define WN_IPTR(g, f) ((uint64_t)(uintptr_t)&f)
#endif
#ifdef WN_DIFF
#define WN_BODY(f) f##_body
#else
/* functions named in wn_split.h are defined as f_X_body, and f_X (in wn_split.c, another translation unit)
 * calls it: every call of f_X, also from its own generated file, then goes through the symbol f_X, which
 * -Wl,--wrap can take over (stage C: the calls of the object renders that run on several threads) */
#include "wn_split.h"
#define WN_ARG2_(a, b, ...) b
#define WN_ARG2(...) WN_ARG2_(__VA_ARGS__)
#define WN_CAT_(a, b) a##b
#define WN_CAT(a, b) WN_CAT_(a, b)
#define WN_BODY(f) WN_CAT(f, WN_ARG2(WN_SPLIT_##f, , ~))
#endif
typedef struct { uint64_t stub; void *fn; } wn_pltent;
/* block tracing (diff builds): register record at every block entry of instrumented functions */
void wn_blk(uint64_t a, uint64_t rax, uint64_t rcx, uint64_t rdx, uint64_t rbx, uint64_t rsp, uint64_t rbp, uint64_t rsi,
            uint64_t rdi, uint64_t r8, uint64_t r9, uint64_t r10, uint64_t r11, uint64_t r12, uint64_t r13, uint64_t r14, uint64_t r15);
#define WN_BLK(a) wn_blk(a, rax, rcx, rdx, rbx, rsp, rbp, rsi, rdi, r8, r9, r10, r11, r12, r13, r14, r15)
typedef struct { uint64_t slot; const char *name; } wn_gotslot;
typedef struct { uint64_t addr, size; const char *name; } wn_copyent;

/* ---- calling convention */
#ifdef __cplusplus      /* C linkage also for what generated C++ files define under another name (wn_split.h) */
#define WN_FN extern "C" __attribute__((visibility("hidden")))
#else
#define WN_FN __attribute__((visibility("hidden")))
#endif
#define WN_UFN __attribute__((visibility("hidden"), section("wn_ui")))
typedef struct { uint64_t rax, rdx; } wn_ret_rax_rdx;
#if defined(__aarch64__)
/* AArch64: the uniform return carries xmm0/xmm1 too (returned through x8 = sret): no TLS round trip,
 * which on libnx costs a call to __aarch64_read_tp on each side of every virtual call returning a float */
typedef struct { uint64_t rax, rdx; v4f xmm0, xmm1; } wn_uret;
#define WN_XR0(r) ((r).xmm0)
#define WN_XR1(r) ((r).xmm1)
#define WN_SETXR0(u, v) ((u).xmm0 = (v))
#define WN_SETXR1(u, v) ((u).xmm1 = (v))
#else
typedef struct { uint64_t rax, rdx; } wn_uret;      /* rax:rdx in registers; xmm0/1 through TLS wn_xr */
#define WN_XR0(r) (wn_xr[0])
#define WN_XR1(r) (wn_xr[1])
#define WN_SETXR0(u, v) (wn_xr[0] = (v))
#define WN_SETXR1(u, v) (wn_xr[1] = (v))
#endif
#define WN_UPARAMS uint64_t rdi, uint64_t rsi, uint64_t rdx, uint64_t rcx, uint64_t r8, uint64_t r9, uint64_t rsp, \
    uint64_t rax, v4f xmm0, v4f xmm1, v4f xmm2, v4f xmm3, v4f xmm4, v4f xmm5, v4f xmm6, v4f xmm7
typedef wn_uret (*wn_ufn)(WN_UPARAMS);
wn_uret wn_noop_ufn(WN_UPARAMS);
typedef struct { uint64_t guest; wn_ufn fn; } wn_fentry;
typedef struct { uint32_t off; char *p; } wn_relptr;
typedef struct { uint32_t off; int64_t v; } wn_reltls;
typedef struct { uint64_t off, fileoff, size; } wn_imgseg;
extern __thread v4f wn_xr[2];           /* xmm0/xmm1 results of uniform (indirect) calls */
extern char __start_wn_ui[], __stop_wn_ui[];
wn_ufn wn_ucall_slow(uint64_t t);
static inline wn_ufn wn_ucall(uint64_t t) {
    if (__builtin_expect(t - (uint64_t)(uintptr_t)__start_wn_ui < (uint64_t)(__stop_wn_ui - __start_wn_ui), 1))
        return (wn_ufn)(uintptr_t)t;
    return wn_ucall_slow(t);
}
/* variadic import arguments: guest registers + guest stack */
typedef struct { uint64_t gp[6]; v4f fp[8]; uint64_t stack; } wn_va;

/* ---- fs: segment (TLS); canary */
extern __thread uint8_t wn_tls_block[];
#define WN_TP_OFF 4096
#ifdef WN_DIFF
/* differential tester: guest TLS lives in the real thread pointer's static TLS so that the original code
 * (run natively in the child) and the lifted code see the same memory */
static inline uint64_t wn_tp(void) { uint64_t v; __asm__("mov %%fs:0, %0" : "=r"(v)); return v; }
#elif defined(__SWITCH__)
/* libnx keeps the thread pointer at [tpidrro_el0 + 0x1f8] (what __aarch64_read_tp returns); inline it:
 * Havok reads fs:0 on every allocation (2650 sites) */
static inline uint64_t wn_tp(void) {
    uint64_t t;
    __asm__("mrs %0, tpidrro_el0\n\tldr %0, [%0, #504]\n\t"
            "add %0, %0, #:tprel_hi12:wn_tls_block, lsl #12\n\tadd %0, %0, #:tprel_lo12_nc:wn_tls_block" : "=r"(t));
    return t + WN_TP_OFF;
}
#else
static inline uint64_t wn_tp(void) { return (uint64_t)(uintptr_t)(wn_tls_block + WN_TP_OFF); }
#endif
#define WN_CANARY 0x2f1e0d3c4b5a6978ull

/* ---- globals made thread-local by the lifter (lifter/emit.py THREAD_LOCAL) */
extern __thread uint32_t wn_rand_seed;
/* native replacements (lifter/emit.py NATIVE, runtime/wn_native.c) */
void wn_native_dds_swap(uint64_t a, uint64_t b, uint64_t n);
void wn_native_dds_flip_dxtc1(uint64_t self, uint64_t line, uint64_t num);
void wn_native_dds_flip_dxtc3(uint64_t self, uint64_t line, uint64_t num);
void wn_native_dds_flip_dxtc5(uint64_t self, uint64_t line, uint64_t num);
void wn_native_dds_flip_dxt5_alpha(uint64_t block);        /* vc_rand_seed: the game's LCG */

/* ---- C++ exceptions entering a guest landing pad (wn_eh.cc) */
uint64_t wn_eh_enter(void);

/* ---- traps */
__attribute__((noreturn)) void wn_trap(uint64_t addr);
__attribute__((noreturn)) void wn_unreachable(uint64_t addr);
__attribute__((noreturn)) void wn_bad_switch(uint64_t addr);
__attribute__((noreturn)) void wn_unsupported(uint64_t addr);

/* spin-wait hint + compiler memory barrier */
#if defined(__x86_64__)
#define WN_PAUSE() __asm__ volatile("pause" ::: "memory")
#else
#define WN_PAUSE() __asm__ volatile("yield" ::: "memory")
#endif

#define WN_LOOPHEAD() __asm__ volatile("" ::: "memory")

/* ---- integer helpers */
static inline int wn_parity(uint8_t v) { return !__builtin_parity(v); }
static inline uint8_t wn_rol8(uint8_t a, unsigned c) { c &= 7; return (uint8_t)((a << c) | (a >> ((8 - c) & 7))); }
static inline uint16_t wn_rol16(uint16_t a, unsigned c) { c &= 15; return (uint16_t)((a << c) | (a >> ((16 - c) & 15))); }
static inline uint32_t wn_rol32(uint32_t a, unsigned c) { c &= 31; return (a << c) | (a >> ((32 - c) & 31)); }
static inline uint64_t wn_rol64(uint64_t a, unsigned c) { c &= 63; return (a << c) | (a >> ((64 - c) & 63)); }
static inline uint8_t wn_ror8(uint8_t a, unsigned c) { c &= 7; return (uint8_t)((a >> c) | (a << ((8 - c) & 7))); }
static inline uint16_t wn_ror16(uint16_t a, unsigned c) { c &= 15; return (uint16_t)((a >> c) | (a << ((16 - c) & 15))); }
static inline uint32_t wn_ror32(uint32_t a, unsigned c) { c &= 31; return (a >> c) | (a << ((32 - c) & 31)); }
static inline uint64_t wn_ror64(uint64_t a, unsigned c) { c &= 63; return (a >> c) | (a << ((64 - c) & 63)); }
static inline void wn_movs(void *d, const void *s, size_t n) { memcpy(d, s, n); }
uint64_t wn_rdtsc(void);
void wn_cpuid(uint64_t *a, uint64_t *b, uint64_t *c, uint64_t *d);
uint32_t wn_get_mxcsr(void);
void wn_set_mxcsr(uint32_t v);

/* ---- scalar SSE */
static inline uint32_t wn_f2u(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
static inline float wn_u2f(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }
static inline v4f SETF0(v4f x, float f) { x[0] = f; return x; }
static inline v4f SETD0(v4f x, double d) { v2d t = (v2d)x; t[0] = d; return (v4f)t; }
/* x86 truncating conversions: out of range / NaN -> "integer indefinite" (INT_MIN) */
static inline int32_t wn_cvtt_f2i32(float f) { return (f > -2147483904.0f && f < 2147483648.0f) ? (int32_t)f : INT32_MIN; }
static inline int64_t wn_cvtt_f2i64(float f) { return (f >= -9223372036854775808.0f && f < 9223372036854775808.0f) ? (int64_t)f : INT64_MIN; }
static inline int32_t wn_cvtt_d2i32(double d) { return (d > -2147483649.0 && d < 2147483648.0) ? (int32_t)d : INT32_MIN; }
static inline int64_t wn_cvtt_d2i64(double d) { return (d >= -9223372036854775808.0 && d < 9223372036854775808.0) ? (int64_t)d : INT64_MIN; }

/* ---- packed SSE */
static inline v4f wn_sel(v4i m, v4f a, v4f b) { return (v4f)((m & (v4i)a) | (~m & (v4i)b)); }
static inline v4f wn_minps(v4f a, v4f b) { return wn_sel(a < b, a, b); }
static inline v4f wn_maxps(v4f a, v4f b) { return wn_sel(a > b, a, b); }
static inline v4f wn_minpd(v4f a, v4f b) { v2l m = VD(a) < VD(b); return (v4f)((m & VL(a)) | (~m & VL(b))); }
static inline v4f wn_maxpd(v4f a, v4f b) { v2l m = VD(a) > VD(b); return (v4f)((m & VL(a)) | (~m & VL(b))); }
#if defined(__x86_64__)
#include <immintrin.h>
static inline v4f wn_sqrtps(v4f a) { return (v4f)_mm_sqrt_ps((__m128)a); }
static inline v4f wn_rsqrtps(v4f a) { return (v4f)_mm_rsqrt_ps((__m128)a); }
static inline v4f wn_rcpps(v4f a) { return (v4f)_mm_rcp_ps((__m128)a); }
static inline v4f wn_sqrtpd(v4f a) { return (v4f)_mm_sqrt_pd((__m128d)a); }
static inline float wn_rsqrtf(float a) { return _mm_cvtss_f32(_mm_rsqrt_ss(_mm_set_ss(a))); }
static inline float wn_rcpf(float a) { return _mm_cvtss_f32(_mm_rcp_ss(_mm_set_ss(a))); }
#elif defined(__aarch64__)
#include <arm_neon.h>
static inline v4f wn_sqrtps(v4f a) { return (v4f)vsqrtq_f32((float32x4_t)a); }
/* full-precision substitutes for the ~12-bit x86 estimates (differs in low bits, never worse) */
static inline v4f wn_rsqrtps(v4f a) { return (v4f){1.0f, 1.0f, 1.0f, 1.0f} / (v4f)vsqrtq_f32((float32x4_t)a); }
static inline v4f wn_rcpps(v4f a) { return (v4f){1.0f, 1.0f, 1.0f, 1.0f} / a; }
static inline v4f wn_sqrtpd(v4f a) { return (v4f)vsqrtq_f64((float64x2_t)a); }
static inline float wn_rsqrtf(float a) { return 1.0f / __builtin_sqrtf(a); }
static inline float wn_rcpf(float a) { return 1.0f / a; }
#endif
#define WN_CMPPS(name, expr) static inline v4f wn_cmp##name##ps(v4f a, v4f b) { return (v4f)(expr); } \
    static inline v4f wn_cmp##name##pd(v4f a_, v4f b_) { v2d a = VD(a_), b = VD(b_); return (v4f)(expr); }
WN_CMPPS(eq, a == b)
WN_CMPPS(lt, a < b)
WN_CMPPS(le, a <= b)
WN_CMPPS(neq, ~(a == b))
WN_CMPPS(nlt, ~(a < b))
WN_CMPPS(nle, ~(a <= b))
WN_CMPPS(unord, (a != a) | (b != b))
WN_CMPPS(ord, (a == a) & (b == b))
static inline v4f wn_cvtpd2ps(v4f a) { v2d d = VD(a); return (v4f){(float)d[0], (float)d[1], 0.0f, 0.0f}; }
static inline v4f wn_cvttps2dq(v4f a) {
    return (v4f)(v4i){wn_cvtt_f2i32(a[0]), wn_cvtt_f2i32(a[1]), wn_cvtt_f2i32(a[2]), wn_cvtt_f2i32(a[3])};
}
static inline v4f wn_cvttpd2dq(v4f a) { v2d d = VD(a); return (v4f)(v4i){wn_cvtt_d2i32(d[0]), wn_cvtt_d2i32(d[1]), 0, 0}; }
static inline uint32_t wn_movmskps(v4f a) { v4u u = VU(a); return (u[0] >> 31) | (u[1] >> 31 << 1) | (u[2] >> 31 << 2) | (u[3] >> 31 << 3); }
static inline uint32_t wn_movmskpd(v4f a) { v2q u = VQ(a); return (uint32_t)((u[0] >> 63) | (u[1] >> 63 << 1)); }
static inline v4f wn_pslld(v4f a, uint64_t c) { return c > 31 ? (v4f){0} : (v4f)(VU(a) << (uint32_t)c); }
static inline v4f wn_psrld(v4f a, uint64_t c) { return c > 31 ? (v4f){0} : (v4f)(VU(a) >> (uint32_t)c); }
static inline v4f wn_psrad(v4f a, uint64_t c) { return (v4f)(VI(a) >> (int32_t)(c > 31 ? 31 : c)); }
static inline v4f wn_psllq(v4f a, uint64_t c) { return c > 63 ? (v4f){0} : (v4f)(VQ(a) << c); }
static inline v4f wn_psrlq(v4f a, uint64_t c) { return c > 63 ? (v4f){0} : (v4f)(VQ(a) >> c); }
static inline v4f wn_pslldq(v4f a, uint64_t c) {
    uint8_t t[32] = {0}; if (c > 16) c = 16; memcpy(t + 16, &a, 16); v4f r; memcpy(&r, t + 16 - c, 16); return r;
}
static inline v4f wn_psrldq(v4f a, uint64_t c) {
    uint8_t t[32] = {0}; if (c > 16) c = 16; memcpy(t, &a, 16); v4f r; memcpy(&r, t + c, 16); return r;
}
static inline v4f wn_pcmpeqb(v4f a, v4f b) { return (v4f)(VB(a) == VB(b)); }
static inline v4f wn_pcmpeqw(v4f a, v4f b) { return (v4f)(VW(a) == VW(b)); }
static inline v4f wn_pcmpeqd(v4f a, v4f b) { return (v4f)(VU(a) == VU(b)); }
static inline v4f wn_pcmpgtb(v4f a, v4f b) { return (v4f)(VC(a) > VC(b)); }
static inline v4f wn_pcmpgtw(v4f a, v4f b) { return (v4f)(VS(a) > VS(b)); }
static inline v4f wn_pcmpgtd(v4f a, v4f b) { return (v4f)(VI(a) > VI(b)); }
static inline v4f wn_paddusw(v4f a, v4f b) {
    v8w x = VW(a), y = VW(b), s = x + y; return (v4f)(s | (v8w)(s < x));
}
static inline v4f wn_pmuludq(v4f a, v4f b) {
    v4u x = VU(a), y = VU(b); return (v4f)(v2q){(uint64_t)x[0] * y[0], (uint64_t)x[2] * y[2]};
}
static inline int16_t wn_sat16(int32_t v) { return v > 32767 ? 32767 : v < -32768 ? -32768 : (int16_t)v; }
static inline uint8_t wn_satu8(int16_t v) { return v > 255 ? 255 : v < 0 ? 0 : (uint8_t)v; }
static inline v4f wn_packssdw(v4f a, v4f b) {
    v4i x = VI(a), y = VI(b);
    return (v4f)(v8s){wn_sat16(x[0]), wn_sat16(x[1]), wn_sat16(x[2]), wn_sat16(x[3]), wn_sat16(y[0]), wn_sat16(y[1]), wn_sat16(y[2]), wn_sat16(y[3])};
}
static inline v4f wn_packuswb(v4f a, v4f b) {
    v8s x = VS(a), y = VS(b); v16b r;
    for (int i = 0; i < 8; i++) { r[i] = wn_satu8(x[i]); r[8 + i] = wn_satu8(y[i]); }
    return (v4f)r;
}

#ifdef __cplusplus
}
#endif
