/* runtime-internal declarations shared by the host-side C files */
#pragma once
#include "wn_rt.h"
extern int wn_verbose;
char *wn_image_base(void);
const wn_fentry *wn_func_of(uint64_t guest);
__attribute__((noreturn)) void wn_fatal(const char *fmt, ...);
void wn_tls_init_thread(void);
uint64_t wn_new_stack(size_t size);
extern __thread uint64_t wn_native_tgt;
static inline wn_uret wn_ucall_args(uint64_t fn, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t rsp) {
    v4f z = {0};
    return wn_ucall(fn)(a0, a1, a2, a3, 0, 0, rsp, 0, z, z, z, z, z, z, z, z);
}
int wn_runtime_start(int argc, char **argv, const char *elf, size_t stack);
