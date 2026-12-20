// C++ exceptions through lifted code.
//
// Lifted functions with landing pads are compiled as C++: every call inside an LSDA call-site range is
// wrapped in try { } catch (...) { rax = wn_eh_enter(); rdx = selector; goto landing_pad; }.  Warband
// only uses catch(...) and cleanups, so any exception matches.  The exception is kept alive in a per-thread
// stack of std::exception_ptr; the guest pad then calls one of the hooks below.
#include <exception>
#include <vector>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace {
thread_local std::vector<std::exception_ptr> eh_stack;
thread_local int caught_depth;
}

extern "C" {
uint64_t wn_eh_enter(void) {
    eh_stack.push_back(std::current_exception());
    return (uint64_t)(uintptr_t)&eh_stack.back() | 1;     // token handed to the guest pad in rax
}

// catch (...) { ... }: the guest pad calls __cxa_begin_catch(token) ... __cxa_end_catch()
uint64_t wns___cxa_begin_catch(uint64_t tok) { caught_depth++; return tok; }
void wns___cxa_end_catch(void) {
    if (caught_depth > 0) caught_depth--;
    if (!eh_stack.empty()) eh_stack.pop_back();
}
void wns___cxa_rethrow(void) {
    if (eh_stack.empty()) { fprintf(stderr, "[wn] __cxa_rethrow without an exception\n"); abort(); }
    std::exception_ptr e = eh_stack.back();
    eh_stack.pop_back();
    if (caught_depth > 0) caught_depth--;
    std::rethrow_exception(e);
}
// cleanup pad finished: continue unwinding
void wns__Unwind_Resume(uint64_t tok) {
    (void)tok;
    if (eh_stack.empty()) { fprintf(stderr, "[wn] _Unwind_Resume without an exception\n"); abort(); }
    std::exception_ptr e = eh_stack.back();
    eh_stack.pop_back();
    std::rethrow_exception(e);
}
uint64_t wns___gxx_personality_v0(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t) {
    fprintf(stderr, "[wn] guest personality routine called\n");
    abort();
}
}
