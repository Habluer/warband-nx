/* void wn_call_orig(uint64_t target, const wn_diffregs *in, wn_diffregs *out)
 * Runs ORIGINAL guest code natively (differential tester child): argument registers from *in,
 * rsp = in->rsp with our return address in the return-address slot; results into *out.
 * wn_diffregs: g[16] at 0, x[16] at 128 (16 bytes each), rsp at 384. */
    .text
    .globl wn_call_orig
    .type wn_call_orig, @function
wn_call_orig:
    push %rbx; push %rbp; push %r12; push %r13; push %r14; push %r15
    mov %rsp, saved_rsp(%rip)
    mov %rdx, saved_out(%rip)
    mov %rdi, %r11
    mov %rsi, %r10
    movups 128(%r10), %xmm0
    movups 144(%r10), %xmm1
    movups 160(%r10), %xmm2
    movups 176(%r10), %xmm3
    movups 192(%r10), %xmm4
    movups 208(%r10), %xmm5
    movups 224(%r10), %xmm6
    movups 240(%r10), %xmm7
    mov 384(%r10), %rsp
    lea back(%rip), %rax
    mov %rax, (%rsp)
    mov 56(%r10), %rdi
    mov 48(%r10), %rsi
    mov 16(%r10), %rdx
    mov 8(%r10), %rcx
    mov 64(%r10), %r8
    mov 72(%r10), %r9
    mov 0(%r10), %rax
    jmp *%r11
back:
    mov saved_out(%rip), %r11
    mov %rax, 0(%r11)
    mov %rdx, 16(%r11)
    movups %xmm0, 128(%r11)
    movups %xmm1, 144(%r11)
    mov saved_rsp(%rip), %rsp
    pop %r15; pop %r14; pop %r13; pop %r12; pop %rbp; pop %rbx
    ret
    .size wn_call_orig, .-wn_call_orig
    .bss
    .align 8
saved_rsp: .quad 0
saved_out: .quad 0
    .section .note.GNU-stack,"",@progbits
