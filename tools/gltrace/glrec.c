/* LD_PRELOAD GL recorder for Warband (original or lifted, x86 host): writes every GL call the game makes (the
 * 68 functions it uses, direct or fetched through glXGetProcAddress by GLEW) with its data to a trace that
 * glplay replays, and saves reference frames.
 *   GLREC=<trace file>      GLREC_SHOTS=<frame>,<frame>,...  (back buffer saved as <trace>.<frame>.ppm)
 *   GLREC_FRAMES=<n>        stop recording after n frames (the game keeps running)
 * Build: gcc -O2 -shared -fPIC -o glrec.so glrec.c -ldl */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "glrec.h"

typedef unsigned GLenum, GLuint, GLbitfield;
typedef int GLint, GLsizei;
typedef float GLfloat;
typedef unsigned char GLboolean;
typedef char GLchar;
typedef long GLsizeiptr;
typedef void (*fp)(void);

static FILE *out;
static int on = -1;
static unsigned frame, stop_after = ~0u;
static unsigned shots[64], nshots;
static char trace_path[512];

static int rec(void) {
    if (on < 0) {
        const char *p = getenv("GLREC");
        on = 0;
        if (p && (out = fopen(p, "wb"))) {
            snprintf(trace_path, sizeof trace_path, "%s", p);
            setvbuf(out, NULL, _IOFBF, 1 << 22);
            uint32_t m = GLREC_MAGIC;
            fwrite(&m, 4, 1, out);
            on = 1;
            if (getenv("GLREC_FRAMES")) stop_after = (unsigned)atoi(getenv("GLREC_FRAMES"));
            for (const char *s = getenv("GLREC_SHOTS"); s && *s && nshots < 64;) {
                shots[nshots++] = (unsigned)atoi(s);
                s = strchr(s, ',');
                if (s) s++;
            }
        }
    }
    return on > 0;
}
static void op(int o) { uint16_t v = (uint16_t)o; fwrite(&v, 2, 1, out); }
static void u32(uint32_t v) { fwrite(&v, 4, 1, out); }
static void i32(int32_t v) { fwrite(&v, 4, 1, out); }
static void f32(float v) { fwrite(&v, 4, 1, out); }
static void i64(int64_t v) { fwrite(&v, 8, 1, out); }
static void blob(const void *p, size_t n) { u32((uint32_t)(p ? n : 0)); if (p && n) fwrite(p, 1, n, out); }

static void *real(const char *name) {
    static void *(*gpa)(const unsigned char *);
    void *f = dlsym(RTLD_NEXT, name);
    if (!f) {
        if (!gpa) gpa = dlsym(RTLD_NEXT, "glXGetProcAddressARB");
        if (gpa) f = gpa((const unsigned char *)name);
    }
    return f;
}
#define REAL(ret, name, params) static ret(*r)params; if (!r) r = real(#name)

/* ---------------------------------------------------------------- state needed to size client data */
static GLint unpack_align = 4;
static GLuint array_buf, elem_buf;
static struct { int on, size, stride; GLenum type; const void *ptr; int client; } va[16];

static size_t type_size(GLenum t) {
    switch (t) {
    case 0x1400: case 0x1401: return 1;     /* BYTE, UNSIGNED_BYTE */
    case 0x1402: case 0x1403: case 0x140B: return 2;   /* SHORT, UNSIGNED_SHORT, HALF_FLOAT */
    default: return 4;
    }
}
static size_t pixel_size(GLenum fmt, GLenum type) {
    size_t c;
    switch (fmt) {
    case 0x1908: case 0x80E1: c = 4; break;    /* RGBA, BGRA */
    case 0x1907: case 0x80E0: c = 3; break;    /* RGB, BGR */
    case 0x190A: case 0x8227: c = 2; break;    /* LUMINANCE_ALPHA, RG */
    default: c = 1;
    }
    if (type == 0x8033 || type == 0x8034 || type == 0x8363 || type == 0x8364) return 2;   /* packed 16-bit */
    if (type == 0x8035 || type == 0x8367 || type == 0x8368) return 4;                     /* packed 32-bit */
    return c * type_size(type);
}
static size_t image_size(GLsizei w, GLsizei h, GLenum fmt, GLenum type) {
    size_t row = (size_t)w * pixel_size(fmt, type), a = (size_t)unpack_align;
    row = (row + a - 1) / a * a;
    return row * (size_t)h;
}

/* client arrays of the enabled attributes, vertices 0..n-1 */
static void client_arrays(GLint n) {
    for (int i = 0; i < 16; i++) {
        if (!va[i].on || !va[i].client || !va[i].ptr) continue;
        size_t es = (size_t)va[i].size * type_size(va[i].type), st = va[i].stride ? (size_t)va[i].stride : es;
        op(OP_ClientArray); u32((uint32_t)i); blob(va[i].ptr, n > 0 ? st * (size_t)(n - 1) + es : 0);
    }
}

/* ---------------------------------------------------------------- the functions */
#define W(ret, name, params) ret name params; ret name params
W(void, glBindTexture, (GLenum t, GLuint n)) { REAL(void, glBindTexture, (GLenum, GLuint)); if (rec()) { op(OP_BindTexture); u32(t); u32(n); } r(t, n); }
W(void, glBlendFunc, (GLenum a, GLenum b)) { REAL(void, glBlendFunc, (GLenum, GLenum)); if (rec()) { op(OP_BlendFunc); u32(a); u32(b); } r(a, b); }
W(void, glClear, (GLbitfield m)) { REAL(void, glClear, (GLbitfield)); if (rec()) { op(OP_Clear); u32(m); } r(m); }
W(void, glClearColor, (GLfloat a, GLfloat b, GLfloat c, GLfloat d)) { REAL(void, glClearColor, (GLfloat, GLfloat, GLfloat, GLfloat)); if (rec()) { op(OP_ClearColor); f32(a); f32(b); f32(c); f32(d); } r(a, b, c, d); }
W(void, glCullFace, (GLenum m)) { REAL(void, glCullFace, (GLenum)); if (rec()) { op(OP_CullFace); u32(m); } r(m); }
W(void, glDeleteTextures, (GLsizei n, const GLuint *t)) { REAL(void, glDeleteTextures, (GLsizei, const GLuint *)); if (rec()) { op(OP_DeleteTextures); blob(t, (size_t)n * 4); } r(n, t); }
W(void, glDepthFunc, (GLenum f)) { REAL(void, glDepthFunc, (GLenum)); if (rec()) { op(OP_DepthFunc); u32(f); } r(f); }
W(void, glDepthMask, (GLboolean f)) { REAL(void, glDepthMask, (GLboolean)); if (rec()) { op(OP_DepthMask); u32(f); } r(f); }
W(void, glDisable, (GLenum c)) { REAL(void, glDisable, (GLenum)); if (rec()) { op(OP_Disable); u32(c); } r(c); }
W(void, glEnable, (GLenum c)) { REAL(void, glEnable, (GLenum)); if (rec()) { op(OP_Enable); u32(c); } r(c); }
W(void, glDrawArrays, (GLenum m, GLint f, GLsizei n)) {
    REAL(void, glDrawArrays, (GLenum, GLint, GLsizei));
    if (rec()) { client_arrays(f + n); op(OP_DrawArrays); u32(m); i32(f); i32(n); }
    r(m, f, n);
}
W(void, glDrawElements, (GLenum m, GLsizei n, GLenum t, const void *idx)) {
    REAL(void, glDrawElements, (GLenum, GLsizei, GLenum, const void *));
    if (rec()) {
        int need_client = 0;
        for (int i = 0; i < 16; i++) need_client |= va[i].on && va[i].client;
        if (!elem_buf || need_client) {
            /* client indices (or client arrays: their extent needs the highest index) */
            GLint maxi = -1;
            if (!elem_buf) {
                for (GLsizei k = 0; k < n; k++) {
                    GLint v = t == 0x1401 ? ((const uint8_t *)idx)[k] : t == 0x1403 ? ((const uint16_t *)idx)[k] : (GLint)((const uint32_t *)idx)[k];
                    if (v > maxi) maxi = v;
                }
            } else maxi = 65535;    /* indices in a buffer: send a generous client range */
            if (need_client) client_arrays(maxi + 1);
            if (!elem_buf) { op(OP_ClientIndices); blob(idx, (size_t)n * type_size(t)); }
        }
        op(OP_DrawElements); u32(m); i32(n); u32(t); i64(elem_buf ? (int64_t)(intptr_t)idx : 0);
    }
    r(m, n, t, idx);
}
W(void, glGenTextures, (GLsizei n, GLuint *t)) { REAL(void, glGenTextures, (GLsizei, GLuint *)); r(n, t); if (rec()) { op(OP_GenTextures); blob(t, (size_t)n * 4); } }
W(void, glPixelStorei, (GLenum p, GLint v)) { REAL(void, glPixelStorei, (GLenum, GLint)); if (p == 0x0CF5) unpack_align = v; if (rec()) { op(OP_PixelStorei); u32(p); i32(v); } r(p, v); }
W(void, glScissor, (GLint x, GLint y, GLsizei w, GLsizei h)) { REAL(void, glScissor, (GLint, GLint, GLsizei, GLsizei)); if (rec()) { op(OP_Scissor); i32(x); i32(y); i32(w); i32(h); } r(x, y, w, h); }
W(void, glViewport, (GLint x, GLint y, GLsizei w, GLsizei h)) { REAL(void, glViewport, (GLint, GLint, GLsizei, GLsizei)); if (rec()) { op(OP_Viewport); i32(x); i32(y); i32(w); i32(h); } r(x, y, w, h); }
W(void, glTexEnvf, (GLenum a, GLenum b, GLfloat c)) { REAL(void, glTexEnvf, (GLenum, GLenum, GLfloat)); if (rec()) { op(OP_TexEnvf); u32(a); u32(b); f32(c); } r(a, b, c); }
W(void, glTexImage1D, (GLenum t, GLint l, GLint ifmt, GLsizei w, GLint b, GLenum f, GLenum ty, const void *d)) {
    REAL(void, glTexImage1D, (GLenum, GLint, GLint, GLsizei, GLint, GLenum, GLenum, const void *));
    if (rec()) { op(OP_TexImage1D); u32(t); i32(l); i32(ifmt); i32(w); i32(b); u32(f); u32(ty); blob(d, image_size(w, 1, f, ty)); }
    r(t, l, ifmt, w, b, f, ty, d);
}
W(void, glTexImage2D, (GLenum t, GLint l, GLint ifmt, GLsizei w, GLsizei h, GLint b, GLenum f, GLenum ty, const void *d)) {
    REAL(void, glTexImage2D, (GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *));
    if (rec()) { op(OP_TexImage2D); u32(t); i32(l); i32(ifmt); i32(w); i32(h); i32(b); u32(f); u32(ty); blob(d, image_size(w, h, f, ty)); }
    r(t, l, ifmt, w, h, b, f, ty, d);
}
W(void, glTexParameterf, (GLenum t, GLenum p, GLfloat v)) { REAL(void, glTexParameterf, (GLenum, GLenum, GLfloat)); if (rec()) { op(OP_TexParameterf); u32(t); u32(p); f32(v); } r(t, p, v); }
W(void, glTexParameteri, (GLenum t, GLenum p, GLint v)) { REAL(void, glTexParameteri, (GLenum, GLenum, GLint)); if (rec()) { op(OP_TexParameteri); u32(t); u32(p); i32(v); } r(t, p, v); }

/* GLEW-fetched entry points (also exported under their names) */
W(void, glActiveTexture, (GLenum t)) { REAL(void, glActiveTexture, (GLenum)); if (rec()) { op(OP_ActiveTexture); u32(t); } r(t); }
W(void, glAttachShader, (GLuint p, GLuint s)) { REAL(void, glAttachShader, (GLuint, GLuint)); if (rec()) { op(OP_AttachShader); u32(p); u32(s); } r(p, s); }
W(void, glBindAttribLocation, (GLuint p, GLuint i, const GLchar *n)) { REAL(void, glBindAttribLocation, (GLuint, GLuint, const GLchar *)); if (rec()) { op(OP_BindAttribLocation); u32(p); u32(i); blob(n, strlen(n) + 1); } r(p, i, n); }
W(void, glBindBuffer, (GLenum t, GLuint b)) {
    REAL(void, glBindBuffer, (GLenum, GLuint));
    if (t == 0x8892) array_buf = b;
    if (t == 0x8893) elem_buf = b;
    if (rec()) { op(OP_BindBuffer); u32(t); u32(b); }
    r(t, b);
}
W(void, glBindFramebuffer, (GLenum t, GLuint b)) { REAL(void, glBindFramebuffer, (GLenum, GLuint)); if (rec()) { op(OP_BindFramebuffer); u32(t); u32(b); } r(t, b); }
W(void, glBindRenderbuffer, (GLenum t, GLuint b)) { REAL(void, glBindRenderbuffer, (GLenum, GLuint)); if (rec()) { op(OP_BindRenderbuffer); u32(t); u32(b); } r(t, b); }
W(void, glBlendEquation, (GLenum m)) { REAL(void, glBlendEquation, (GLenum)); if (rec()) { op(OP_BlendEquation); u32(m); } r(m); }
W(void, glBufferData, (GLenum t, GLsizeiptr n, const void *d, GLenum u)) { REAL(void, glBufferData, (GLenum, GLsizeiptr, const void *, GLenum)); if (rec()) { op(OP_BufferData); u32(t); i64(n); blob(d, (size_t)n); u32(u); } r(t, n, d, u); }
W(void, glCompileShader, (GLuint s)) { REAL(void, glCompileShader, (GLuint)); if (rec()) { op(OP_CompileShader); u32(s); } r(s); }
W(void, glCompressedTexImage2D, (GLenum t, GLint l, GLenum f, GLsizei w, GLsizei h, GLint b, GLsizei n, const void *d)) {
    REAL(void, glCompressedTexImage2D, (GLenum, GLint, GLenum, GLsizei, GLsizei, GLint, GLsizei, const void *));
    if (rec()) { op(OP_CompressedTexImage2D); u32(t); i32(l); u32(f); i32(w); i32(h); i32(b); blob(d, (size_t)n); }
    r(t, l, f, w, h, b, n, d);
}
W(GLuint, glCreateProgram, (void)) { REAL(GLuint, glCreateProgram, (void)); GLuint v = r(); if (rec()) { op(OP_CreateProgram); u32(v); } return v; }
W(GLuint, glCreateShader, (GLenum t)) { REAL(GLuint, glCreateShader, (GLenum)); GLuint v = r(t); if (rec()) { op(OP_CreateShader); u32(t); u32(v); } return v; }
W(void, glDeleteBuffers, (GLsizei n, const GLuint *b)) { REAL(void, glDeleteBuffers, (GLsizei, const GLuint *)); if (rec()) { op(OP_DeleteBuffers); blob(b, (size_t)n * 4); } r(n, b); }
W(void, glDeleteFramebuffers, (GLsizei n, const GLuint *b)) { REAL(void, glDeleteFramebuffers, (GLsizei, const GLuint *)); if (rec()) { op(OP_DeleteFramebuffers); blob(b, (size_t)n * 4); } r(n, b); }
W(void, glDeleteRenderbuffers, (GLsizei n, const GLuint *b)) { REAL(void, glDeleteRenderbuffers, (GLsizei, const GLuint *)); if (rec()) { op(OP_DeleteRenderbuffers); blob(b, (size_t)n * 4); } r(n, b); }
W(void, glDeleteProgram, (GLuint p)) { REAL(void, glDeleteProgram, (GLuint)); if (rec()) { op(OP_DeleteProgram); u32(p); } r(p); }
W(void, glDeleteShader, (GLuint s)) { REAL(void, glDeleteShader, (GLuint)); if (rec()) { op(OP_DeleteShader); u32(s); } r(s); }
W(void, glDisableVertexAttribArray, (GLuint i)) { REAL(void, glDisableVertexAttribArray, (GLuint)); if (i < 16) va[i].on = 0; if (rec()) { op(OP_DisableVertexAttribArray); u32(i); } r(i); }
W(void, glEnableVertexAttribArray, (GLuint i)) { REAL(void, glEnableVertexAttribArray, (GLuint)); if (i < 16) va[i].on = 1; if (rec()) { op(OP_EnableVertexAttribArray); u32(i); } r(i); }
W(void, glFramebufferRenderbuffer, (GLenum t, GLenum a, GLenum rt, GLuint b)) { REAL(void, glFramebufferRenderbuffer, (GLenum, GLenum, GLenum, GLuint)); if (rec()) { op(OP_FramebufferRenderbuffer); u32(t); u32(a); u32(rt); u32(b); } r(t, a, rt, b); }
W(void, glFramebufferTexture2D, (GLenum t, GLenum a, GLenum tt, GLuint tex, GLint l)) { REAL(void, glFramebufferTexture2D, (GLenum, GLenum, GLenum, GLuint, GLint)); if (rec()) { op(OP_FramebufferTexture2D); u32(t); u32(a); u32(tt); u32(tex); i32(l); } r(t, a, tt, tex, l); }
W(void, glGenBuffers, (GLsizei n, GLuint *b)) { REAL(void, glGenBuffers, (GLsizei, GLuint *)); r(n, b); if (rec()) { op(OP_GenBuffers); blob(b, (size_t)n * 4); } }
W(void, glGenFramebuffers, (GLsizei n, GLuint *b)) { REAL(void, glGenFramebuffers, (GLsizei, GLuint *)); r(n, b); if (rec()) { op(OP_GenFramebuffers); blob(b, (size_t)n * 4); } }
W(void, glGenRenderbuffers, (GLsizei n, GLuint *b)) { REAL(void, glGenRenderbuffers, (GLsizei, GLuint *)); r(n, b); if (rec()) { op(OP_GenRenderbuffers); blob(b, (size_t)n * 4); } }
W(void, glGenerateMipmap, (GLenum t)) { REAL(void, glGenerateMipmap, (GLenum)); if (rec()) { op(OP_GenerateMipmap); u32(t); } r(t); }
W(GLint, glGetAttribLocation, (GLuint p, const GLchar *n)) { REAL(GLint, glGetAttribLocation, (GLuint, const GLchar *)); GLint v = r(p, n); if (rec()) { op(OP_GetAttribLocation); u32(p); blob(n, strlen(n) + 1); i32(v); } return v; }
W(GLint, glGetUniformLocation, (GLuint p, const GLchar *n)) { REAL(GLint, glGetUniformLocation, (GLuint, const GLchar *)); GLint v = r(p, n); if (rec()) { op(OP_GetUniformLocation); u32(p); blob(n, strlen(n) + 1); i32(v); } return v; }
W(void, glLinkProgram, (GLuint p)) { REAL(void, glLinkProgram, (GLuint)); if (rec()) { op(OP_LinkProgram); u32(p); } r(p); }
W(void, glRenderbufferStorage, (GLenum t, GLenum f, GLsizei w, GLsizei h)) { REAL(void, glRenderbufferStorage, (GLenum, GLenum, GLsizei, GLsizei)); if (rec()) { op(OP_RenderbufferStorage); u32(t); u32(f); i32(w); i32(h); } r(t, f, w, h); }
W(void, glShaderSource, (GLuint s, GLsizei n, const GLchar *const *str, const GLint *len)) {
    REAL(void, glShaderSource, (GLuint, GLsizei, const GLchar *const *, const GLint *));
    if (rec()) {
        op(OP_ShaderSource); u32(s); u32((uint32_t)n);
        for (GLsizei i = 0; i < n; i++) blob(str[i], len && len[i] >= 0 ? (size_t)len[i] : strlen(str[i]));
    }
    r(s, n, str, len);
}
W(void, glUniform1f, (GLint l, GLfloat v)) { REAL(void, glUniform1f, (GLint, GLfloat)); if (rec()) { op(OP_Uniform1f); i32(l); f32(v); } r(l, v); }
W(void, glUniform1i, (GLint l, GLint v)) { REAL(void, glUniform1i, (GLint, GLint)); if (rec()) { op(OP_Uniform1i); i32(l); i32(v); } r(l, v); }
W(void, glUniform1iv, (GLint l, GLsizei n, const GLint *v)) { REAL(void, glUniform1iv, (GLint, GLsizei, const GLint *)); if (rec()) { op(OP_Uniform1iv); i32(l); blob(v, (size_t)n * 4); } r(l, n, v); }
W(void, glUniform4fv, (GLint l, GLsizei n, const GLfloat *v)) { REAL(void, glUniform4fv, (GLint, GLsizei, const GLfloat *)); if (rec()) { op(OP_Uniform4fv); i32(l); blob(v, (size_t)n * 16); } r(l, n, v); }
W(void, glUniformMatrix4fv, (GLint l, GLsizei n, GLboolean t, const GLfloat *v)) { REAL(void, glUniformMatrix4fv, (GLint, GLsizei, GLboolean, const GLfloat *)); if (rec()) { op(OP_UniformMatrix4fv); i32(l); u32(t); blob(v, (size_t)n * 64); } r(l, n, t, v); }
W(void, glUseProgram, (GLuint p)) { REAL(void, glUseProgram, (GLuint)); if (rec()) { op(OP_UseProgram); u32(p); } r(p); }
W(void, glVertexAttribPointer, (GLuint i, GLint s, GLenum t, GLboolean n, GLsizei st, const void *p)) {
    REAL(void, glVertexAttribPointer, (GLuint, GLint, GLenum, GLboolean, GLsizei, const void *));
    if (i < 16) { va[i].size = s; va[i].type = t; va[i].stride = st; va[i].ptr = p; va[i].client = !array_buf; }
    if (rec()) { op(OP_VertexAttribPointer); u32(i); i32(s); u32(t); u32(n); i32(st); i64(array_buf ? (int64_t)(intptr_t)p : 0); }
    r(i, s, t, n, st, p);
}

/* frames: reference images, end of recording */
static void shot(void) {
    REAL(void, glReadPixels, (GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *));
    void (*bind)(GLenum, GLuint) = real("glBindFramebuffer");
    void (*get)(GLenum, GLint *) = real("glGetIntegerv");
    GLint fb = 0;
    get(0x8CAA, &fb);                      /* READ_FRAMEBUFFER_BINDING */
    bind(0x8CA8, 0);                       /* READ_FRAMEBUFFER */
    int w = getenv("GLREC_W") ? atoi(getenv("GLREC_W")) : 1280, h = getenv("GLREC_H") ? atoi(getenv("GLREC_H")) : 720;
    unsigned char *px = malloc((size_t)w * h * 3);
    void (*pst)(GLenum, GLint) = real("glPixelStorei");
    pst(0x0D05, 1);                        /* PACK_ALIGNMENT */
    r(0, 0, w, h, 0x1907, 0x1401, px);
    bind(0x8CA8, (GLuint)fb);
    char p[600];
    snprintf(p, sizeof p, "%s.%u.ppm", trace_path, frame);
    FILE *f = fopen(p, "wb");
    if (f) {
        fprintf(f, "P6\n%d %d\n255\n", w, h);
        for (int y = h - 1; y >= 0; y--) fwrite(px + (size_t)y * w * 3, 1, (size_t)w * 3, f);
        fclose(f);
    }
    free(px);
}
/* the game swaps through SDL (which reaches glXSwapBuffers through its own libGL handle) */
W(void, SDL_GL_SwapWindow, (void *w)) {
    REAL(void, SDL_GL_SwapWindow, (void *));
    if (rec()) {
        for (unsigned i = 0; i < nshots; i++) if (shots[i] == frame) { op(OP_Shot); u32(frame); shot(); }
        op(OP_Swap); u32(frame);
        if (++frame >= stop_after) { fflush(out); fclose(out); on = 0; fprintf(stderr, "[glrec] stopped after %u frames\n", frame); }
        else if (frame % 100 == 0) fflush(out);
    }
    r(w);
}

/* GLEW fetches through glXGetProcAddress: hand out the recording functions */
static void *mine(const char *n) {
    if (strncmp(n, "gl", 2) || !strcmp(n, "glXGetProcAddress") || !strcmp(n, "glXGetProcAddressARB")) return NULL;
    void *self = dlsym(RTLD_DEFAULT, n);
    Dl_info a, b;
    if (self && dladdr(self, &a) && dladdr((void *)mine, &b) && a.dli_fbase == b.dli_fbase) return self;
    return NULL;
}
W(fp, glXGetProcAddressARB, (const unsigned char *n)) {
    REAL(fp, glXGetProcAddressARB, (const unsigned char *));
    void *m = mine((const char *)n);
    return m ? (fp)m : r(n);
}
W(fp, glXGetProcAddress, (const unsigned char *n)) {
    REAL(fp, glXGetProcAddress, (const unsigned char *));
    void *m = mine((const char *)n);
    return m ? (fp)m : r(n);
}
