/* differential tester: run the original x86 function in a forked child on the same memory, compare */
#pragma once
#include "wn_rt.h"
enum { WN_G_rax, WN_G_rcx, WN_G_rdx, WN_G_rbx, WN_G_rsp, WN_G_rbp, WN_G_rsi, WN_G_rdi,
       WN_G_r8, WN_G_r9, WN_G_r10, WN_G_r11, WN_G_r12, WN_G_r13, WN_G_r14, WN_G_r15 };
typedef struct { uint64_t g[16]; v4f x[16]; uint64_t rsp; } wn_diffregs;
extern int wn_diff_on;
int wn_diff_want(uint64_t a);
int wn_diff_begin(uint64_t a, wn_diffregs *in);
void wn_diff_end(int tok, uint64_t a, wn_diffregs *out, uint64_t outmask);
void wn_diff_init(const char *elf);
/* variant testing: when set, the child runs this host function (the reference variant) instead of the
 * original x86 code; the parent runs the candidate between wn_diff_begin and wn_diff_end */
extern void (*wn_diff_child_fn)(void *);
extern void *wn_diff_child_ctx;
