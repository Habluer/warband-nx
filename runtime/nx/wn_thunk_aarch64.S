/* wn_uret wn_native_thunk(WN_UPARAMS) for AArch64 (libnx, -mtp=soft TLS):
 * x0-x5 = rdi..r9, x6 = guest rsp of the uniform call (= rsp at the call insn - 8), x7 = guest rax,
 * v0-v7 = xmm0-7, x8 = address of the 48-byte wn_uret {rax, rdx, xmm0, xmm1}.
 * Calls the host function in TLS wn_native_tgt with the first 8 guest stack arguments copied to the
 * native stack and stores x0, x1, q0, q1 into the result. */
/* thread pointer into x0 and the counter: Linux AArch64 test build (tools/a64) or libnx (the .S is
 * assembled without the C flags: no __SWITCH__; Horizon traps cntvct_el0, Linux cntpct_el0) */
#ifdef __linux__
#define READ_TP mrs x0, tpidr_el0
#define CNT(r) mrs r, cntvct_el0
#else
#define READ_TP bl __aarch64_read_tp
#define CNT(r) mrs r, cntpct_el0
#endif
    .text
    .globl wn_native_thunk
    .type wn_native_thunk, %function
    .balign 16
wn_native_thunk:
    stp x29, x30, [sp, #-96]!
    mov x29, sp
    str x0, [sp, #16]
    str x8, [sp, #32]
    READ_TP
    add x9, x0, #:tprel_hi12:wn_native_tgt, lsl #12
    add x9, x9, #:tprel_lo12_nc:wn_native_tgt
    ldr x16, [x9]
    ldr x0, [sp, #16]
    sub sp, sp, #64
    ldp x9, x10, [x6, #8]
    stp x9, x10, [sp, #0]
    ldp x9, x10, [x6, #24]
    stp x9, x10, [sp, #16]
    ldp x9, x10, [x6, #40]
    stp x9, x10, [sp, #32]
    ldp x9, x10, [x6, #56]
    stp x9, x10, [sp, #48]
    CNT(x9)
    str x9, [x29, #40]
    blr x16
    add sp, sp, #64
    ldr x8, [sp, #32]
    stp x0, x1, [x8]
    stp q0, q1, [x8, #16]
    /* time spent in the native call (GL driver): TLS wn_native_ticks += now - start */
    READ_TP
    add x9, x0, #:tprel_hi12:wn_native_ticks, lsl #12
    add x9, x9, #:tprel_lo12_nc:wn_native_ticks
    CNT(x10)
    ldr x11, [x29, #40]
    sub x10, x10, x11
    ldr x12, [x9]
    add x12, x12, x10
    str x12, [x9]
    ldp x29, x30, [sp], #96
    ret
    .size wn_native_thunk, .-wn_native_thunk
