/* OpenGL for the Switch port: Mesa (nouveau) desktop GL through EGL/SDL, entry points loaded by glad.
 * The game was linked against libGL (direct calls) and GLEW (__glewX function-pointer variables). */
#include <glad/glad.h>
#include <SDL2/SDL.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>

/* driver time for the frame statistics (wn_nx_prof.c); GLEW pointers are timed by the native thunk */
extern __thread uint64_t wn_native_ticks;
#ifdef __aarch64__
static inline uint64_t cnt(void) { uint64_t v; __asm__ volatile("mrs %0, cntpct_el0" : "=r"(v)); return v; }
#else       /* host test builds */
static inline uint64_t cnt(void) { return __builtin_ia32_rdtsc(); }
#endif
#define GLT(call) do { uint64_t t_ = cnt(); call; wn_native_ticks += cnt() - t_; } while (0)

#ifdef WN_DKGL
/* deko3d build: the direct entry points go to the GL layer (runtime/nx/dkgl) */
#include "dkgl/wn_dkgl.h"
void dkgl_BindTexture(GLenum a, GLuint b);
#define glad_glBindTexture dkgl_BindTexture
void dkgl_BlendFunc(GLenum a, GLenum b);
#define glad_glBlendFunc dkgl_BlendFunc
void dkgl_Clear(GLbitfield a);
#define glad_glClear dkgl_Clear
void dkgl_ClearColor(GLfloat a, GLfloat b, GLfloat c, GLfloat d);
#define glad_glClearColor dkgl_ClearColor
void dkgl_CullFace(GLenum a);
#define glad_glCullFace dkgl_CullFace
void dkgl_DeleteTextures(GLsizei a, const GLuint *b);
#define glad_glDeleteTextures dkgl_DeleteTextures
void dkgl_DepthFunc(GLenum a);
#define glad_glDepthFunc dkgl_DepthFunc
void dkgl_DepthMask(GLboolean a);
#define glad_glDepthMask dkgl_DepthMask
void dkgl_Disable(GLenum a);
#define glad_glDisable dkgl_Disable
void dkgl_DrawArrays(GLenum a, GLint b, GLsizei c);
#define glad_glDrawArrays dkgl_DrawArrays
void dkgl_DrawElements(GLenum a, GLsizei b, GLenum c, const void *d);
#define glad_glDrawElements dkgl_DrawElements
void dkgl_Enable(GLenum a);
#define glad_glEnable dkgl_Enable
void dkgl_GenTextures(GLsizei a, GLuint *b);
#define glad_glGenTextures dkgl_GenTextures
void dkgl_GetFloatv(GLenum a, GLfloat *b);
#define glad_glGetFloatv dkgl_GetFloatv
void dkgl_GetIntegerv(GLenum a, GLint *b);
#define glad_glGetIntegerv dkgl_GetIntegerv
void dkgl_PixelStorei(GLenum a, GLint b);
#define glad_glPixelStorei dkgl_PixelStorei
void dkgl_Scissor(GLint a, GLint b, GLsizei c, GLsizei d);
#define glad_glScissor dkgl_Scissor
void dkgl_TexImage1D(GLenum a, GLint b, GLint c, GLsizei d, GLint e, GLenum f, GLenum g, const void *h);
#define glad_glTexImage1D dkgl_TexImage1D
void dkgl_TexImage2D(GLenum a, GLint b, GLint c, GLsizei d, GLsizei e, GLint f, GLenum g, GLenum h, const void *i);
#define glad_glTexImage2D dkgl_TexImage2D
void dkgl_TexParameterf(GLenum a, GLenum b, GLfloat c);
#define glad_glTexParameterf dkgl_TexParameterf
void dkgl_TexParameteri(GLenum a, GLenum b, GLint c);
#define glad_glTexParameteri dkgl_TexParameteri
void dkgl_Viewport(GLint a, GLint b, GLsizei c, GLsizei d);
#define glad_glViewport dkgl_Viewport
void dkgl_TexEnvf(GLenum, GLenum, GLfloat);
#endif

void wnx_glBindTexture(GLenum a, GLuint b) __asm__("glBindTexture");
void wnx_tf_bind(unsigned, unsigned), wnx_tf_delete(int, const unsigned *);       /* wn_nx_glfilter.c */
int wnx_tf_param(unsigned, unsigned, uint32_t);
void wnx_glBindTexture(GLenum a, GLuint b) { wnx_tf_bind(a, b); GLT(glad_glBindTexture(a, b)); }
void wnx_glBlendFunc(GLenum a, GLenum b) __asm__("glBlendFunc");
void wnx_glBlendFunc(GLenum a, GLenum b) { GLT(glad_glBlendFunc(a, b)); }
void wnx_glClear(GLbitfield a) __asm__("glClear");
void wnx_glClear(GLbitfield a) { GLT(glad_glClear(a)); }
void wnx_glClearColor(GLfloat a, GLfloat b, GLfloat c, GLfloat d) __asm__("glClearColor");
void wnx_glClearColor(GLfloat a, GLfloat b, GLfloat c, GLfloat d) { GLT(glad_glClearColor(a, b, c, d)); }
void wnx_glCullFace(GLenum a) __asm__("glCullFace");
void wnx_glCullFace(GLenum a) { GLT(glad_glCullFace(a)); }
void wnx_glDeleteTextures(GLsizei a, const GLuint *b) __asm__("glDeleteTextures");
void wnx_glDeleteTextures(GLsizei a, const GLuint *b) { wnx_tf_delete(a, b); GLT(glad_glDeleteTextures(a, b)); }
void wnx_glDepthFunc(GLenum a) __asm__("glDepthFunc");
void wnx_glDepthFunc(GLenum a) { GLT(glad_glDepthFunc(a)); }
void wnx_glDepthMask(GLboolean a) __asm__("glDepthMask");
void wnx_glDepthMask(GLboolean a) { GLT(glad_glDepthMask(a)); }
void wnx_glDisable(GLenum a) __asm__("glDisable");
void wnx_glDisable(GLenum a) { GLT(glad_glDisable(a)); }
void wnx_glDrawArrays(GLenum a, GLint b, GLsizei c) __asm__("glDrawArrays");
void wnx_glDrawArrays(GLenum a, GLint b, GLsizei c) { GLT(glad_glDrawArrays(a, b, c)); }
void wnx_glDrawElements(GLenum a, GLsizei b, GLenum c, const void *d) __asm__("glDrawElements");
void wnx_glDrawElements(GLenum a, GLsizei b, GLenum c, const void *d) { GLT(glad_glDrawElements(a, b, c, d)); }
void wnx_glEnable(GLenum a) __asm__("glEnable");
void wnx_glEnable(GLenum a) { GLT(glad_glEnable(a)); }
void wnx_glGenTextures(GLsizei a, GLuint *b) __asm__("glGenTextures");
void wnx_glGenTextures(GLsizei a, GLuint *b) { GLT(glad_glGenTextures(a, b)); }
void wnx_glGetFloatv(GLenum a, GLfloat *b) __asm__("glGetFloatv");
void wnx_glGetFloatv(GLenum a, GLfloat *b) { GLT(glad_glGetFloatv(a, b)); }
void wnx_glGetIntegerv(GLenum a, GLint *b) __asm__("glGetIntegerv");
void wnx_glGetIntegerv(GLenum a, GLint *b) { GLT(glad_glGetIntegerv(a, b)); }
void wnx_glPixelStorei(GLenum a, GLint b) __asm__("glPixelStorei");
void wnx_glPixelStorei(GLenum a, GLint b) { GLT(glad_glPixelStorei(a, b)); }
void wnx_glScissor(GLint a, GLint b, GLsizei c, GLsizei d) __asm__("glScissor");
void wnx_glScissor(GLint a, GLint b, GLsizei c, GLsizei d) { GLT(glad_glScissor(a, b, c, d)); }
void wnx_glTexEnvf(GLenum a, GLenum b, GLfloat c) __asm__("glTexEnvf");
static void (*p_glTexEnvf)(GLenum, GLenum, GLfloat);       /* compatibility profile: not in glad's core loader */
void wnx_glTexEnvf(GLenum a, GLenum b, GLfloat c) { if (p_glTexEnvf) GLT(p_glTexEnvf(a, b, c)); }
void wnx_glTexImage1D(GLenum a, GLint b, GLint c, GLsizei d, GLint e, GLenum f, GLenum g, const void *h) __asm__("glTexImage1D");
void wnx_glTexImage1D(GLenum a, GLint b, GLint c, GLsizei d, GLint e, GLenum f, GLenum g, const void *h) { GLT(glad_glTexImage1D(a, b, c, d, e, f, g, h)); }
void wnx_glTexImage2D(GLenum a, GLint b, GLint c, GLsizei d, GLsizei e, GLint f, GLenum g, GLenum h, const void *i) __asm__("glTexImage2D");
void wnx_glTexImage2D(GLenum a, GLint b, GLint c, GLsizei d, GLsizei e, GLint f, GLenum g, GLenum h, const void *i) { GLT(glad_glTexImage2D(a, b, c, d, e, f, g, h, i)); }
void wnx_glTexParameterf(GLenum a, GLenum b, GLfloat c) __asm__("glTexParameterf");
void wnx_glTexParameterf(GLenum a, GLenum b, GLfloat c) {
    uint32_t bits;
    memcpy(&bits, &c, 4);
    if (wnx_tf_param(a, b | 0x80000000u, bits)) return;     /* the float form is its own key */
    GLT(glad_glTexParameterf(a, b, c));
}
void wnx_glTexParameteri(GLenum a, GLenum b, GLint c) __asm__("glTexParameteri");
void wnx_glTexParameteri(GLenum a, GLenum b, GLint c) { if (wnx_tf_param(a, b, (uint32_t)c)) return; GLT(glad_glTexParameteri(a, b, c)); }
void wnx_glViewport(GLint a, GLint b, GLsizei c, GLsizei d) __asm__("glViewport");
void wnx_glViewport(GLint a, GLint b, GLsizei c, GLsizei d) { GLT(glad_glViewport(a, b, c, d)); }

void *__glewActiveTexture;
void *__glewAttachShader;
void *__glewBindAttribLocation;
void *__glewBindBuffer;
void *__glewBindFramebuffer;
void *__glewBindRenderbuffer;
void *__glewBlendEquation;
void *__glewBufferData;
void *__glewCompileShader;
void *__glewCompressedTexImage2D;
void *__glewCreateProgram;
void *__glewCreateShader;
void *__glewDeleteBuffers;
void *__glewDeleteFramebuffers;
void *__glewDeleteProgram;
void *__glewDeleteRenderbuffers;
void *__glewDeleteShader;
void *__glewDisableVertexAttribArray;
void *__glewEnableVertexAttribArray;
void *__glewFramebufferRenderbuffer;
void *__glewFramebufferTexture2D;
void *__glewGenBuffers;
void *__glewGenerateMipmap;
void *__glewGenFramebuffers;
void *__glewGenRenderbuffers;
void *__glewGetAttribLocation;
void *__glewGetProgramInfoLog;
void *__glewGetProgramiv;
void *__glewGetShaderInfoLog;
void *__glewGetShaderiv;
void *__glewGetUniformLocation;
void *__glewLinkProgram;
void *__glewRenderbufferStorage;
void *__glewShaderSource;
void *__glewUniform1f;
void *__glewUniform1i;
void *__glewUniform1iv;
void *__glewUniform4fv;
void *__glewUniformMatrix4fv;
void *__glewUseProgram;
void *__glewVertexAttribPointer;
unsigned char glewExperimental;

unsigned glewInit(void) {
#ifdef WN_DKGL
    void **ptrs[] = {&__glewActiveTexture, &__glewAttachShader, &__glewBindAttribLocation, &__glewBindBuffer, &__glewBindFramebuffer,
        &__glewBindRenderbuffer, &__glewBlendEquation, &__glewBufferData, &__glewCompileShader, &__glewCompressedTexImage2D,
        &__glewCreateProgram, &__glewCreateShader, &__glewDeleteBuffers, &__glewDeleteFramebuffers, &__glewDeleteProgram,
        &__glewDeleteRenderbuffers, &__glewDeleteShader, &__glewDisableVertexAttribArray, &__glewEnableVertexAttribArray,
        &__glewFramebufferRenderbuffer, &__glewFramebufferTexture2D, &__glewGenBuffers, &__glewGenerateMipmap,
        &__glewGenFramebuffers, &__glewGenRenderbuffers, &__glewGetAttribLocation, &__glewGetProgramInfoLog, &__glewGetProgramiv,
        &__glewGetShaderInfoLog, &__glewGetShaderiv, &__glewGetUniformLocation, &__glewLinkProgram, &__glewRenderbufferStorage,
        &__glewShaderSource, &__glewUniform1f, &__glewUniform1i, &__glewUniform1iv, &__glewUniform4fv, &__glewUniformMatrix4fv,
        &__glewUseProgram, &__glewVertexAttribPointer};
    static const char *const nm[] = {"glActiveTexture", "glAttachShader", "glBindAttribLocation", "glBindBuffer", "glBindFramebuffer",
        "glBindRenderbuffer", "glBlendEquation", "glBufferData", "glCompileShader", "glCompressedTexImage2D", "glCreateProgram",
        "glCreateShader", "glDeleteBuffers", "glDeleteFramebuffers", "glDeleteProgram", "glDeleteRenderbuffers", "glDeleteShader",
        "glDisableVertexAttribArray", "glEnableVertexAttribArray", "glFramebufferRenderbuffer", "glFramebufferTexture2D",
        "glGenBuffers", "glGenerateMipmap", "glGenFramebuffers", "glGenRenderbuffers", "glGetAttribLocation", "glGetProgramInfoLog",
        "glGetProgramiv", "glGetShaderInfoLog", "glGetShaderiv", "glGetUniformLocation", "glLinkProgram", "glRenderbufferStorage",
        "glShaderSource", "glUniform1f", "glUniform1i", "glUniform1iv", "glUniform4fv", "glUniformMatrix4fv", "glUseProgram",
        "glVertexAttribPointer"};
    for (unsigned i = 0; i < sizeof nm / sizeof nm[0]; i++)
        if (!(*ptrs[i] = dkgl_get_proc(nm[i]))) fprintf(stderr, "[wn] deko3d layer: no %s\n", nm[i]);
    p_glTexEnvf = dkgl_TexEnvf;
    fprintf(stderr, "[wn] GL: deko3d layer\n");
    extern void wnx_gltime_install(void);
    wnx_gltime_install();
    return 0;
#else
    if (!gladLoadGLLoader((GLADloadproc)SDL_GL_GetProcAddress)) { fprintf(stderr, "[wn] gladLoadGL failed\n"); return 1; }
    fprintf(stderr, "[wn] GL %s / %s / %s\n", glGetString(GL_VENDOR), glGetString(GL_RENDERER), glGetString(GL_VERSION));
    __glewActiveTexture = (void *)glad_glActiveTexture;
    __glewAttachShader = (void *)glad_glAttachShader;
    __glewBindAttribLocation = (void *)glad_glBindAttribLocation;
    __glewBindBuffer = (void *)glad_glBindBuffer;
    __glewBindFramebuffer = (void *)glad_glBindFramebuffer;
    __glewBindRenderbuffer = (void *)glad_glBindRenderbuffer;
    __glewBlendEquation = (void *)glad_glBlendEquation;
    __glewBufferData = (void *)glad_glBufferData;
    __glewCompileShader = (void *)glad_glCompileShader;
    __glewCompressedTexImage2D = (void *)glad_glCompressedTexImage2D;
    __glewCreateProgram = (void *)glad_glCreateProgram;
    __glewCreateShader = (void *)glad_glCreateShader;
    __glewDeleteBuffers = (void *)glad_glDeleteBuffers;
    __glewDeleteFramebuffers = (void *)glad_glDeleteFramebuffers;
    __glewDeleteProgram = (void *)glad_glDeleteProgram;
    __glewDeleteRenderbuffers = (void *)glad_glDeleteRenderbuffers;
    __glewDeleteShader = (void *)glad_glDeleteShader;
    __glewDisableVertexAttribArray = (void *)glad_glDisableVertexAttribArray;
    __glewEnableVertexAttribArray = (void *)glad_glEnableVertexAttribArray;
    __glewFramebufferRenderbuffer = (void *)glad_glFramebufferRenderbuffer;
    __glewFramebufferTexture2D = (void *)glad_glFramebufferTexture2D;
    __glewGenBuffers = (void *)glad_glGenBuffers;
    __glewGenerateMipmap = (void *)glad_glGenerateMipmap;
    __glewGenFramebuffers = (void *)glad_glGenFramebuffers;
    __glewGenRenderbuffers = (void *)glad_glGenRenderbuffers;
    __glewGetAttribLocation = (void *)glad_glGetAttribLocation;
    __glewGetProgramInfoLog = (void *)glad_glGetProgramInfoLog;
    __glewGetProgramiv = (void *)glad_glGetProgramiv;
    __glewGetShaderInfoLog = (void *)glad_glGetShaderInfoLog;
    __glewGetShaderiv = (void *)glad_glGetShaderiv;
    __glewGetUniformLocation = (void *)glad_glGetUniformLocation;
    __glewLinkProgram = (void *)glad_glLinkProgram;
    __glewRenderbufferStorage = (void *)glad_glRenderbufferStorage;
    __glewShaderSource = (void *)glad_glShaderSource;
    __glewUniform1f = (void *)glad_glUniform1f;
    __glewUniform1i = (void *)glad_glUniform1i;
    __glewUniform1iv = (void *)glad_glUniform1iv;
    __glewUniform4fv = (void *)glad_glUniform4fv;
    __glewUniformMatrix4fv = (void *)glad_glUniformMatrix4fv;
    __glewUseProgram = (void *)glad_glUseProgram;
    __glewVertexAttribPointer = (void *)glad_glVertexAttribPointer;
    /* program binaries on the SD card (wn_nx_shcache.c) */
    extern void wnx_shcache_init(void **, void **, void **, void **, void **, void **, void **, void **);
    wnx_shcache_init(&__glewShaderSource, &__glewCompileShader, &__glewGetShaderiv, &__glewGetShaderInfoLog,
                     &__glewAttachShader, &__glewBindAttribLocation, &__glewDeleteShader, &__glewLinkProgram);
    extern void wnx_shcache_init_programs(void **, void **, void **, void **, void **, void **);     /* links on first use */
    wnx_shcache_init_programs(&__glewUseProgram, &__glewGetUniformLocation, &__glewGetAttribLocation, &__glewGetProgramiv,
                              &__glewGetProgramInfoLog, &__glewDeleteProgram);
    p_glTexEnvf = (void (*)(GLenum, GLenum, GLfloat))SDL_GL_GetProcAddress("glTexEnvf");
    extern void wnx_gltime_install(void);       /* driver time of the GLEW-pointer calls (wn_nx_gltime.c) */
    wnx_gltime_install();
    return 0;   /* GLEW_OK */
#endif
}
const unsigned char *glewGetErrorString(unsigned e) { (void)e; return (const unsigned char *)"glad"; }
