/* Frame timeline (in the benchmark's diagnostic battles, wnx_diag; nothing but one test otherwise): when the logic thread waits for the render thread and what each does
 * meanwhile. The console profile of 12-10 showed the logic thread 14% of the time in
 * CD3DApplication::Render3DEnvironment -> neosmart::WaitForEvent while the render thread idled 58%. Wrapped
 * (-Wl,--wrap, the functions split): neosmart::WaitForEvent (0xeba4c0) and SetEvent (0xeba5b0) on every thread,
 * directx_thread_step (0xec4da0, the render thread's frame), CMyD3DApplication::FrameMove (0xec8ab0) and
 * rglWindow_manager::display (0xdcfed0, the render lists). Every 5 s: per frame averages, and one frame's events in
 * order with times relative to the logic thread's frame start (the end of its wait). */
#include <stdint.h>
#include <stdio.h>
#include "wn_decls.h"

static uint64_t tnow(void) { uint64_t v; __asm__ volatile("mrs %0, cntpct_el0" : "=r"(v)); return v; }
static double ms(uint64_t t) { return t / 19200.0; }      /* the Switch counter runs at 19.2 MHz */
extern int wnx_prof_is_logic(void) __attribute__((weak));
extern volatile int wnx_diag;      /* wn_nx_diag.c */

enum { E_WAIT0, E_WAIT1, E_FM0, E_FM1, E_DISP0, E_DISP1, E_SET, E_STEP0, E_STEP1, E_RWAIT0, E_RWAIT1, E_N };
static const char *en[E_N] = {"logic wait", "logic wait end", "FrameMove", "FrameMove end", "display", "display end",
                              "SetEvent", "render step", "render step end", "render wait", "render wait end"};
static __thread int is_render;
volatile int wnx_render_phase;      /* 1 from the render step's start until the logic thread's wait returns (or the step ends) */
static volatile uint64_t ev[64][2];       /* this frame's events: time, kind */
static volatile int nev;
static uint64_t acc[6], acc_last[6], frames, t_log;     /* logic wait, FrameMove, display, render step, render wait, frame */
static uint64_t t_frame0, t_mark[E_N];
static uint64_t bacc[6], bframes;     /* the whole diagnostic battle (wnx_tl_reset .. wnx_tl_report) */
void wnx_tl_reset(void) { for (int i = 0; i < 6; i++) bacc[i] = 0; bframes = 0; }
void wnx_tl_report(char *out, size_t n) {
    double f = bframes ? (double)bframes : 1;
    snprintf(out, n, "  frame timeline, ms per frame: frame %.2f = logic waits for the render thread %.2f + FrameMove %.2f + display "
             "(render lists) %.2f + rest; render thread: step %.2f, idle %.2f", ms(bacc[5]) / f, ms(bacc[0]) / f, ms(bacc[1]) / f,
             ms(bacc[2]) / f, ms(bacc[3]) / f, ms(bacc[4]) / f);
}
static void mark(int k) {
    uint64_t t = tnow();
    int i = __atomic_fetch_add(&nev, 1, __ATOMIC_RELAXED);
    if (i < 64) { ev[i][0] = t; ev[i][1] = (uint64_t)k; }
    t_mark[k] = t;
}
static void frame_done(uint64_t t) {     /* at the end of the logic thread's wait: one frame */
    if (t_frame0) { acc[5] += t - t_frame0; bacc[5] += t - t_frame0; bframes++; for (int i = 0; i < 5; i++) bacc[i] += acc[i] - acc_last[i]; }
    for (int i = 0; i < 5; i++) acc_last[i] = acc[i];
    frames++;
    if (!t_log) t_log = t;
    if (ms(t - t_log) >= 5000 && frames > 1) {
        double f = (double)frames;
        fprintf(stderr, "[tl] per frame: %.2f ms; logic wait %.2f, FrameMove %.2f, display %.2f; render step %.2f, render idle %.2f\n",
                ms(acc[5]) / f, ms(acc[0]) / f, ms(acc[1]) / f, ms(acc[2]) / f, ms(acc[3]) / f, ms(acc[4]) / f);
        int n = nev < 64 ? nev : 64;
        fprintf(stderr, "[tl] one frame:");
        for (int i = 0; i < n; i++) fprintf(stderr, " %s %+.2f;", en[ev[i][1]], ms(ev[i][0] - t_frame0));
        fprintf(stderr, "\n");
        for (int i = 0; i < 6; i++) acc[i] = acc_last[i] = 0;
        frames = 0; t_log = t;
    }
    nev = 0;
    t_frame0 = t;
}

wn_ret_rax_rdx __real_f_eba4c0(uint64_t rdi, uint64_t rsi, uint64_t rsp);
wn_ret_rax_rdx __wrap_f_eba4c0(uint64_t rdi, uint64_t rsi, uint64_t rsp) {
    if (!wnx_diag) { t_frame0 = 0; t_log = 0; frames = 0; for (int i = 0; i < 6; i++) acc[i] = acc_last[i] = 0; return __real_f_eba4c0(rdi, rsi, rsp); }
    int logic = wnx_prof_is_logic && wnx_prof_is_logic();
    if (!logic && !is_render) return __real_f_eba4c0(rdi, rsi, rsp);     /* other threads */
    uint64_t t0 = tnow();
    mark(logic ? E_WAIT0 : E_RWAIT0);
    wn_ret_rax_rdx r = __real_f_eba4c0(rdi, rsi, rsp);
    uint64_t t1 = tnow();
    if (logic) { acc[0] += t1 - t0; mark(E_WAIT1); frame_done(t1); wnx_render_phase = 0; }
    else { acc[4] += t1 - t0; mark(E_RWAIT1); }
    return r;
}
wn_ret_rax_rdx __real_f_eba5b0(uint64_t rdi, uint64_t rsp);
wn_ret_rax_rdx __wrap_f_eba5b0(uint64_t rdi, uint64_t rsp) { if (wnx_diag && wnx_prof_is_logic && wnx_prof_is_logic()) mark(E_SET); return __real_f_eba5b0(rdi, rsp); }
wn_ret_rdx __real_f_ec4da0(uint64_t rdi, uint64_t rsp);
wn_ret_rdx __wrap_f_ec4da0(uint64_t rdi, uint64_t rsp) {
    is_render = 1;
    if (!wnx_diag) return __real_f_ec4da0(rdi, rsp);
    wnx_render_phase = 1;
    uint64_t t0 = tnow(); mark(E_STEP0);
    wn_ret_rdx r = __real_f_ec4da0(rdi, rsp);
    acc[3] += tnow() - t0; mark(E_STEP1);
    wnx_render_phase = 0;
    return r;
}
wn_ret_rax_rdx_xmm0 __real_f_ec8ab0(uint64_t rdi, uint64_t rsi, uint64_t rsp);
wn_ret_rax_rdx_xmm0 __wrap_f_ec8ab0(uint64_t rdi, uint64_t rsi, uint64_t rsp) {
    if (!wnx_diag) return __real_f_ec8ab0(rdi, rsi, rsp);
    uint64_t t0 = tnow(); mark(E_FM0);
    wn_ret_rax_rdx_xmm0 r = __real_f_ec8ab0(rdi, rsi, rsp);
    acc[1] += tnow() - t0; mark(E_FM1);
    return r;
}
wn_ret_rdx __real_f_dcfed0(uint64_t rdi, uint64_t rsp);
wn_ret_rdx __wrap_f_dcfed0(uint64_t rdi, uint64_t rsp) {
    if (!wnx_diag) return __real_f_dcfed0(rdi, rsp);
    uint64_t t0 = tnow(); mark(E_DISP0);
    wn_ret_rdx r = __real_f_dcfed0(rdi, rsp);
    acc[2] += tnow() - t0; mark(E_DISP1);
    return r;
}

/* wait_directx_operations() (f_10e1070): the logic thread waits until the render thread has run every queued
 * graphics call, checking every 10 ms (nanosleep 10 ms in its loop). The render thread takes the calls once per
 * frame, so each wait cost up to 10 ms more than the work: the hitches when a window opens or closes (40-78 ms
 * on the console, tour 12-12), 11% of a battle's loading. Inside it the 10 ms sleeps are 0.5 ms: the same loop,
 * the same condition, the waiting only ends sooner. */
#include <time.h>
static __thread int short_sleeps;
int wnx_nanosleep(const struct timespec *req, struct timespec *rem) {
    if (short_sleeps && req && req->tv_sec == 0 && req->tv_nsec == 10000000L) {
        struct timespec s = {0, 500000L};
        return nanosleep(&s, NULL);
    }
    return nanosleep(req, rem);
}
wn_ret_rdx_xmm0_xmm1 __real_f_10e1070(uint64_t rsp);
wn_ret_rdx_xmm0_xmm1 __wrap_f_10e1070(uint64_t rsp) {
    short_sleeps++;
    wn_ret_rdx_xmm0_xmm1 r = __real_f_10e1070(rsp);
    short_sleeps--;
    return r;
}

/* directx_thread_step_inner (f_ec46b0): process_all_directx_calls(&draw) with draw = (arg == 0), then the frame if
 * draw is still set (a call can clear it), then the swap. With dkgl's acquire_ahead the display's image may still
 * be on its way when a step starts: until it is there, the queued calls are run as they come (the same function,
 * the same order), so the logic thread's waits for them end without waiting for the display; a call that cleared
 * draw makes the step skip its frame, as it would have. */
int dkgl_image_pending(int us) __attribute__((weak));
uint64_t __real_f_ec46b0(uint64_t rdi, uint64_t rsp);
uint64_t __wrap_f_ec46b0(uint64_t rdi, uint64_t rsp) {
    if (dkgl_image_pending && dkgl_image_pending(0)) {
        volatile uint8_t draw = rdi == 0;
        do f_ec44d0((uint64_t)(uintptr_t)&draw, rsp);
        while (dkgl_image_pending(500));
        if (!draw) rdi = 1;
    }
    return __real_f_ec46b0(rdi, rsp);
}
