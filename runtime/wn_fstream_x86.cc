/* std::basic_filebuf / basic_ifstream / basic_ofstream / basic_fstream<char> with the x86-64 glibc layout.
 *
 * The game inlines stream constructors and member accesses with the layout of its own libstdc++, while
 * the out-of-line members come from the host libstdc++. Every stream type has the same layout on all
 * three targets except basic_filebuf: its unused `__c_lock _M_lock` member is a pthread mutex, 40 bytes on
 * x86-64 glibc, 48 on AArch64 glibc and 16 on the Switch (newlib), so every field after it moved.
 * Here the lock is a 40-byte blob and the templates are instantiated again; these definitions take
 * precedence over the library's (static link on the Switch, executable symbols on Linux).
 * Only needed off x86-64 (the AArch64 builds). */
#if !defined(__x86_64__)
#define __c_lock wn_host_c_lock     /* rename the host typedef, then declare the x86 one */
#include <bits/c++io.h>
#undef __c_lock
namespace std { typedef struct { alignas(8) char __b[40]; } __c_lock; }
#include <fstream>

/* the only library function that takes the lock type (and mangles it): __basic_file's constructor, which
 * ignores it */
namespace std {
__basic_file<char>::__basic_file(__c_lock *) throw() : _M_cfile(0), _M_cfile_created(false) {}
}

template class std::basic_filebuf<char>;
template class std::basic_ifstream<char>;
template class std::basic_ofstream<char>;
template class std::basic_fstream<char>;

static_assert(sizeof(std::filebuf) == 240, "x86-64 basic_filebuf layout");
static_assert(sizeof(std::ifstream) == 520, "x86-64 basic_ifstream layout");
static_assert(sizeof(std::ofstream) == 512, "x86-64 basic_ofstream layout");
static_assert(sizeof(std::fstream) == 528, "x86-64 basic_fstream layout");
#endif
