/* wn_uret wn_native_thunk(WN_UPARAMS): call the host function in TLS wn_native_tgt with the guest
 * argument registers (rdi..r9, xmm0-7, al from the guest rax) plus the first 8 guest stack arguments,
 * and hand back rax/rdx + xmm0/xmm1. */
    .text
    .globl wn_native_thunk
    .type wn_native_thunk, @function
wn_native_thunk:
    push %rbp
    mov %rsp, %rbp
    sub $64, %rsp
    mov 16(%rbp), %r10            /* guest rsp of the uniform call (= rsp at the call insn - 8) */
    mov 8(%r10), %r11;  mov %r11, 0(%rsp)
    mov 16(%r10), %r11; mov %r11, 8(%rsp)
    mov 24(%r10), %r11; mov %r11, 16(%rsp)
    mov 32(%r10), %r11; mov %r11, 24(%rsp)
    mov 40(%r10), %r11; mov %r11, 32(%rsp)
    mov 48(%r10), %r11; mov %r11, 40(%rsp)
    mov 56(%r10), %r11; mov %r11, 48(%rsp)
    mov 64(%r10), %r11; mov %r11, 56(%rsp)
    mov 24(%rbp), %rax
    movq wn_native_tgt@gottpoff(%rip), %r10
    mov %fs:(%r10), %r11
    call *%r11
    movq wn_xr@gottpoff(%rip), %r10
    movaps %xmm0, %fs:(%r10)
    movaps %xmm1, %fs:16(%r10)
    leave
    ret
    .size wn_native_thunk, .-wn_native_thunk
    .section .note.GNU-stack,"",@progbits
