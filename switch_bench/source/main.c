// Warband-on-Switch feasibility benchmark.
//   A: everything (CPU, Mesa GL, deko3d)   X: Mesa GL only   Y: deko3d only   L: CPU only   +: exit
// Results go to the screen and to sdmc:/warband_bench.txt (appended after every phase).
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <switch.h>
#include "bench.h"
#include "cpu_bench.h"
#include "lift_bench.h"

#define OUT_PATH "sdmc:/warband_bench.txt"

static char report[8192];

static void out(const char *fmt, ...) {
    char line[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    strncat(report, line, sizeof report - strlen(report) - 1);
    FILE *f = fopen(OUT_PATH, "a");
    if (f) { fputs(line, f); fclose(f); }
}

void bench_log(const char *fmt, ...) {
    char line[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    FILE *f = fopen(OUT_PATH, "a");
    if (f) { fprintf(f, "  [trace %.3f s] %s\n", armTicksToNs(armGetSystemTick()) / 1e9, line); fclose(f); }
}

void bench_stats(const double *v, int n, double *avg, double *p95) {
    double s = 0, tmp[1024];
    for (int i = 0; i < n; i++) { s += v[i]; tmp[i] = v[i]; }
    for (int i = 1; i < n; i++) { double x = tmp[i]; int j = i - 1; while (j >= 0 && tmp[j] > x) { tmp[j + 1] = tmp[j]; j--; } tmp[j + 1] = x; }
    *avg = s / n;
    *p95 = tmp[(int)(n * 0.95)];
}

static uint64_t now_ns(void) { return armTicksToNs(armGetSystemTick()); }

static void clocks(const char *when) {
    u32 cpu = 0, gpu = 0, emc = 0;
    if (hosversionAtLeast(8, 0, 0)) {
        if (R_SUCCEEDED(clkrstInitialize())) {
            ClkrstSession s;
            if (R_SUCCEEDED(clkrstOpenSession(&s, PcvModuleId_CpuBus, 3))) { clkrstGetClockRate(&s, &cpu); clkrstCloseSession(&s); }
            if (R_SUCCEEDED(clkrstOpenSession(&s, PcvModuleId_GPU, 3))) { clkrstGetClockRate(&s, &gpu); clkrstCloseSession(&s); }
            if (R_SUCCEEDED(clkrstOpenSession(&s, PcvModuleId_EMC, 3))) { clkrstGetClockRate(&s, &emc); clkrstCloseSession(&s); }
            clkrstExit();
        }
    } else if (R_SUCCEEDED(pcvInitialize())) {
        pcvGetClockRate(PcvModule_CpuBus, &cpu);
        pcvGetClockRate(PcvModule_GPU, &gpu);
        pcvGetClockRate(PcvModule_EMC, &emc);
        pcvExit();
    }
    const char *mode = appletGetOperationMode() == AppletOperationMode_Console ? "docked" : "handheld";
    out("[clocks %s] CPU %.1f MHz  GPU %.1f MHz  EMC %.1f MHz  (%s; stock CPU = 1020 MHz)\n", when,
        cpu / 1e6, gpu / 1e6, emc / 1e6, mode);
}

static void run_cpu(void) {
    clocks("cpu test");
    cpu_result r[3];
    for (int i = 0; i < 3; i++) cpu_bench_run(&r[i], now_ns);
    for (int i = 0; i < 3; i++)
        out("[cpu] run %d: skel %.3f ms  scene %.3f ms  ai %.3f ms  total %.3f ms  checksum %.3f\n", i,
            r[i].skel_ms, r[i].scene_ms, r[i].ai_ms, r[i].skel_ms + r[i].scene_ms + r[i].ai_ms, r[i].checksum);
}

static void run_lift(void) {
    clocks("lifted warband fn");
    bench_log("lift: start");
    lift_result r;
    lift_bench_run(&r);
    if (!r.ok) { out("[lift] FAILED: %s\n", r.info); return; }
    out("[lift] rglSkeleton::setup_frames_dynamic (real Warband code, x86-64 -> C -> A57): %s\n", r.info);
    out("[lift] correctness vs x86 original: %s (%d mismatching words)\n", r.mismatch_words ? "MISMATCH" : "bit-identical", r.mismatch_words);
    out("[lift] %.3f us/call on Switch | x86 Ryzen@3.87GHz: original 1.126 us, lifted 1.762 us (identity) / 1.911 us (offset)\n", r.us_per_call);
    out("[lift] Switch lifted / x86 original = %.2fx ; Switch lifted / x86 lifted(offset) = %.2fx\n", r.us_per_call / 1.126, r.us_per_call / 1.911);
}

static void gfx_line(const char *name, const gfx_result *r) {
    if (!r->ok) { out("[%s] FAILED: %s\n", name, r->info); return; }
    out("[%s] %u draws: CPU submit %.2f ms (p95 %.2f) | frame %.2f ms = %.1f fps\n", name, r->draws,
        r->cpu_ms, r->cpu_p95_ms, r->frame_ms, r->fps);
}

static void run_gfx(int which, scene_data *sc) {
    gfx_result a, b;
    // deko3d first: the Mesa EGL teardown is the less trusted part when both run in one process
    if (which & 2) {
        clocks("deko3d");
        dk_bench_run(sc, &a, &b);
        out("[dk] %s\n", a.info);
        gfx_line("dk per-mesh", &a);
        gfx_line("dk batched ", &b);
    }
    if (which & 1) {
        clocks("mesa gl");
        gl_bench_run(sc, &a, &b);
        out("[gl] %s\n", a.info);
        gfx_line("gl per-mesh", &a);
        gfx_line("gl batched ", &b);
    }
}

static void show_menu(void) {
    consoleClear();
    printf("Warband Switch benchmark\n\n");
    printf("  A  - run everything (CPU, deko3d, Mesa GL), ~1 min\n");
    printf("  X  - Mesa GL only\n");
    printf("  Y  - deko3d only\n");
    printf("  L  - CPU test only\n");
    printf("  R  - lifted Warband function only\n");
    printf("  +  - exit\n\n");
    printf("Screen goes to a grid of coloured meshes during the GPU tests.\n");
    printf("Results: on screen afterwards and in %s\n", OUT_PATH);
    consoleUpdate(NULL);
}

int main(int argc, char **argv) {
    romfsInit();
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    PadState pad;
    padInitializeDefault(&pad);
    consoleInit(NULL);
    int console_on = 1;
    show_menu();

    while (appletMainLoop()) {
        padUpdate(&pad);
        u64 k = padGetButtonsDown(&pad);
        if (k & HidNpadButton_Plus) break;
        int which = 0;
        if (k & HidNpadButton_A) which = 1 | 2 | 4 | 8;
        else if (k & HidNpadButton_R) which = 8;
        else if (k & HidNpadButton_X) which = 1;
        else if (k & HidNpadButton_Y) which = 2;
        else if (k & HidNpadButton_L) which = 4;
        if (!which) { consoleUpdate(NULL); continue; }

        report[0] = 0;
        time_t tt = time(NULL);
        out("\n===== Warband bench run %s", ctime(&tt));
        printf("\nRunning...\n");
        consoleUpdate(NULL);
        if (which & 4) { bench_log("cpu: start"); run_cpu(); }
    if (which & 8) run_lift();
        if (which & 3) {
            scene_data sc;
            scene_build(&sc);
            consoleExit(NULL);            // the GPU tests need the window
            console_on = 0;
            run_gfx(which & 3, &sc);
            scene_free(&sc);
            // after Mesa EGL the default NWindow can't be reused by the text console (framebufferBegin aborts),
            // so results live in the file only and we return to hbmenu
            out("===== done, returning to hbmenu\n");
            break;
        }
        consoleClear();
        printf("%s\n", report);
        printf("\nSaved to %s.  A/X/Y/L = run again, + = exit\n", OUT_PATH);
        consoleUpdate(NULL);
    }
    if (console_on) consoleExit(NULL);
    romfsExit();
    return 0;
}
