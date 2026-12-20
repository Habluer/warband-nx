/* timing of Mission::tick parts (WN_PAR_TIMING=1), generated */
void __real_f_f36070(uint64_t rdi, uint64_t rsi, uint64_t rsp);
void __wrap_f_f36070(uint64_t rdi, uint64_t rsi, uint64_t rsp) { double t_ = now_ms(); __real_f_f36070(rdi, rsi, rsp); tm_add(0, now_ms() - t_); }
void __real_f_10cbaa0(uint64_t rdi, uint64_t rsp, v4f xmm0);
void __wrap_f_10cbaa0(uint64_t rdi, uint64_t rsp, v4f xmm0) { double t_ = now_ms(); __real_f_10cbaa0(rdi, rsp, xmm0); tm_add(1, now_ms() - t_); }
void __real_f_e5d4d0(uint64_t rdi, uint64_t rsi, uint64_t rdx, uint64_t rsp);
void __wrap_f_e5d4d0(uint64_t rdi, uint64_t rsi, uint64_t rdx, uint64_t rsp) { double t_ = now_ms(); __real_f_e5d4d0(rdi, rsi, rdx, rsp); tm_add(2, now_ms() - t_); }
