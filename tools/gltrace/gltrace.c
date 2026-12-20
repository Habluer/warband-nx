/* LD_PRELOAD GL texture-upload tracer: logs glTexImage2D / glCompressedTexImage2D (also when fetched through
 * glXGetProcAddress, as GLEW does) with a hash of the pixel data, to compare original vs lifted runs.
 * GLTRACE=<file> */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
typedef unsigned GLenum; typedef int GLint; typedef int GLsizei; typedef void (*fp)(void);
static FILE *lg;
static void L(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
#include <stdarg.h>
static void L(const char *fmt, ...) {
    if (!lg) { const char *p = getenv("GLTRACE"); lg = fopen(p ? p : "/tmp/gltrace.txt", "w"); setvbuf(lg, NULL, _IOLBF, 0); }
    va_list ap; va_start(ap, fmt); vfprintf(lg, fmt, ap); va_end(ap);
}
static uint64_t h64(const void *p, size_t n) {
    const unsigned char *c = p; uint64_t h = 1469598103934665603ull;
    if (!p) return 0;
    for (size_t i = 0; i < n; i++) { h ^= c[i]; h *= 1099511628211ull; }
    return h;
}
static size_t bpp(GLenum f, GLenum t) {
    size_t c = (f == 0x1908 || f == 0x80E1) ? 4 : (f == 0x1907 || f == 0x80E0) ? 3 : (f == 0x190A) ? 2 : 1;   /* RGBA BGRA RGB BGR LA */
    return t == 0x1406 ? 4 * c : c;
}
typedef void (*cti_t)(GLenum, GLint, GLenum, GLsizei, GLsizei, GLint, GLsizei, const void *);
static cti_t real_cti;
static void my_cti(GLenum t, GLint l, GLenum f, GLsizei w, GLsizei h, GLint b, GLsizei sz, const void *d) {
    L("CTI t=%x l=%d f=%x %dx%d sz=%d h=%016llx\n", t, l, f, w, h, sz, (unsigned long long)h64(d, (size_t)sz));
    real_cti(t, l, f, w, h, b, sz, d);
}
void glTexImage2D(GLenum t, GLint l, GLint ifmt, GLsizei w, GLsizei h, GLint b, GLenum f, GLenum ty, const void *d) {
    static void (*r)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *);
    if (!r) r = dlsym(RTLD_NEXT, "glTexImage2D");
    L("TI t=%x l=%d if=%x %dx%d f=%x ty=%x h=%016llx\n", t, l, ifmt, w, h, f, ty, (unsigned long long)h64(d, (size_t)w * h * bpp(f, ty)));
    r(t, l, ifmt, w, h, b, f, ty, d);
}
void glBindTexture(GLenum t, unsigned id) {
    static void (*r)(GLenum, unsigned);
    if (!r) r = dlsym(RTLD_NEXT, "glBindTexture");
    static unsigned long n;
    if (n++ < 2000) L("BT %x %u\n", t, id);
    r(t, id);
}
static fp wrap(const char *name, fp f) {
    if (f && !strcmp(name, "glCompressedTexImage2D")) { real_cti = (cti_t)f; return (fp)my_cti; }
    if (f && !strcmp(name, "glCompressedTexImage2DARB")) { real_cti = (cti_t)f; return (fp)my_cti; }
    return f;
}
fp glXGetProcAddressARB(const unsigned char *n) {
    static fp (*r)(const unsigned char *);
    if (!r) r = dlsym(RTLD_NEXT, "glXGetProcAddressARB");
    return wrap((const char *)n, r(n));
}
fp glXGetProcAddress(const unsigned char *n) {
    static fp (*r)(const unsigned char *);
    if (!r) r = dlsym(RTLD_NEXT, "glXGetProcAddress");
    return wrap((const char *)n, r(n));
}
