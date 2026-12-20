/* Timed wrappers for the GL functions the game reaches through GLEW pointers (generated from glad.h). The
 * lifted code calls those pointers with typed calls, not through the native thunk, so the driver time is
 * taken here into TLS wn_native_ticks (frame statistics, wn_nx_prof.c). Each wrapper calls what the
 * pointer held before (glad, or the shader cache hooks). */
#include <glad/glad.h>
#include <stdint.h>

extern __thread uint64_t wn_native_ticks;
#ifdef __aarch64__
static inline uint64_t cnt(void) { uint64_t v; __asm__ volatile("mrs %0, cntpct_el0" : "=r"(v)); return v; }
#else       /* host test builds */
static inline uint64_t cnt(void) { return __builtin_ia32_rdtsc(); }
#endif

static PFNGLACTIVETEXTUREPROC r_ActiveTexture;
static void APIENTRY t_ActiveTexture(GLenum texture) { uint64_t t_ = cnt(); r_ActiveTexture(texture); wn_native_ticks += cnt() - t_; }
static PFNGLATTACHSHADERPROC r_AttachShader;
static void APIENTRY t_AttachShader(GLuint program, GLuint shader) { uint64_t t_ = cnt(); r_AttachShader(program, shader); wn_native_ticks += cnt() - t_; }
static PFNGLBINDATTRIBLOCATIONPROC r_BindAttribLocation;
static void APIENTRY t_BindAttribLocation(GLuint program, GLuint index, const GLchar *name) { uint64_t t_ = cnt(); r_BindAttribLocation(program, index, name); wn_native_ticks += cnt() - t_; }
static PFNGLBINDBUFFERPROC r_BindBuffer;
static void APIENTRY t_BindBuffer(GLenum target, GLuint buffer) { uint64_t t_ = cnt(); r_BindBuffer(target, buffer); wn_native_ticks += cnt() - t_; }
static PFNGLBINDFRAMEBUFFERPROC r_BindFramebuffer;
static void APIENTRY t_BindFramebuffer(GLenum target, GLuint framebuffer) { uint64_t t_ = cnt(); r_BindFramebuffer(target, framebuffer); wn_native_ticks += cnt() - t_; }
static PFNGLBINDRENDERBUFFERPROC r_BindRenderbuffer;
static void APIENTRY t_BindRenderbuffer(GLenum target, GLuint renderbuffer) { uint64_t t_ = cnt(); r_BindRenderbuffer(target, renderbuffer); wn_native_ticks += cnt() - t_; }
static PFNGLBLENDEQUATIONPROC r_BlendEquation;
static void APIENTRY t_BlendEquation(GLenum mode) { uint64_t t_ = cnt(); r_BlendEquation(mode); wn_native_ticks += cnt() - t_; }
static PFNGLBUFFERDATAPROC r_BufferData;
static void APIENTRY t_BufferData(GLenum target, GLsizeiptr size, const void *data, GLenum usage) { uint64_t t_ = cnt(); r_BufferData(target, size, data, usage); wn_native_ticks += cnt() - t_; }
static PFNGLCOMPILESHADERPROC r_CompileShader;
static void APIENTRY t_CompileShader(GLuint shader) { uint64_t t_ = cnt(); r_CompileShader(shader); wn_native_ticks += cnt() - t_; }
static PFNGLCOMPRESSEDTEXIMAGE2DPROC r_CompressedTexImage2D;
static void APIENTRY t_CompressedTexImage2D(GLenum target, GLint level, GLenum internalformat, GLsizei width, GLsizei height, GLint border, GLsizei imageSize, const void *data) { uint64_t t_ = cnt(); r_CompressedTexImage2D(target, level, internalformat, width, height, border, imageSize, data); wn_native_ticks += cnt() - t_; }
static PFNGLCREATEPROGRAMPROC r_CreateProgram;
static GLuint APIENTRY t_CreateProgram(void) { uint64_t t_ = cnt(); GLuint r_ = r_CreateProgram(); wn_native_ticks += cnt() - t_; return r_; }
static PFNGLCREATESHADERPROC r_CreateShader;
static GLuint APIENTRY t_CreateShader(GLenum type) { uint64_t t_ = cnt(); GLuint r_ = r_CreateShader(type); wn_native_ticks += cnt() - t_; return r_; }
static PFNGLDELETEBUFFERSPROC r_DeleteBuffers;
static void APIENTRY t_DeleteBuffers(GLsizei n, const GLuint *buffers) { uint64_t t_ = cnt(); r_DeleteBuffers(n, buffers); wn_native_ticks += cnt() - t_; }
static PFNGLDELETEFRAMEBUFFERSPROC r_DeleteFramebuffers;
static void APIENTRY t_DeleteFramebuffers(GLsizei n, const GLuint *framebuffers) { uint64_t t_ = cnt(); r_DeleteFramebuffers(n, framebuffers); wn_native_ticks += cnt() - t_; }
static PFNGLDELETEPROGRAMPROC r_DeleteProgram;
static void APIENTRY t_DeleteProgram(GLuint program) { uint64_t t_ = cnt(); r_DeleteProgram(program); wn_native_ticks += cnt() - t_; }
static PFNGLDELETERENDERBUFFERSPROC r_DeleteRenderbuffers;
static void APIENTRY t_DeleteRenderbuffers(GLsizei n, const GLuint *renderbuffers) { uint64_t t_ = cnt(); r_DeleteRenderbuffers(n, renderbuffers); wn_native_ticks += cnt() - t_; }
static PFNGLDELETESHADERPROC r_DeleteShader;
static void APIENTRY t_DeleteShader(GLuint shader) { uint64_t t_ = cnt(); r_DeleteShader(shader); wn_native_ticks += cnt() - t_; }
static PFNGLDISABLEVERTEXATTRIBARRAYPROC r_DisableVertexAttribArray;
static void APIENTRY t_DisableVertexAttribArray(GLuint index) { uint64_t t_ = cnt(); r_DisableVertexAttribArray(index); wn_native_ticks += cnt() - t_; }
static PFNGLENABLEVERTEXATTRIBARRAYPROC r_EnableVertexAttribArray;
static void APIENTRY t_EnableVertexAttribArray(GLuint index) { uint64_t t_ = cnt(); r_EnableVertexAttribArray(index); wn_native_ticks += cnt() - t_; }
static PFNGLFRAMEBUFFERRENDERBUFFERPROC r_FramebufferRenderbuffer;
static void APIENTRY t_FramebufferRenderbuffer(GLenum target, GLenum attachment, GLenum renderbuffertarget, GLuint renderbuffer) { uint64_t t_ = cnt(); r_FramebufferRenderbuffer(target, attachment, renderbuffertarget, renderbuffer); wn_native_ticks += cnt() - t_; }
static PFNGLFRAMEBUFFERTEXTURE2DPROC r_FramebufferTexture2D;
static void APIENTRY t_FramebufferTexture2D(GLenum target, GLenum attachment, GLenum textarget, GLuint texture, GLint level) { uint64_t t_ = cnt(); r_FramebufferTexture2D(target, attachment, textarget, texture, level); wn_native_ticks += cnt() - t_; }
static PFNGLGENBUFFERSPROC r_GenBuffers;
static void APIENTRY t_GenBuffers(GLsizei n, GLuint *buffers) { uint64_t t_ = cnt(); r_GenBuffers(n, buffers); wn_native_ticks += cnt() - t_; }
static PFNGLGENERATEMIPMAPPROC r_GenerateMipmap;
static void APIENTRY t_GenerateMipmap(GLenum target) { uint64_t t_ = cnt(); r_GenerateMipmap(target); wn_native_ticks += cnt() - t_; }
static PFNGLGENFRAMEBUFFERSPROC r_GenFramebuffers;
static void APIENTRY t_GenFramebuffers(GLsizei n, GLuint *framebuffers) { uint64_t t_ = cnt(); r_GenFramebuffers(n, framebuffers); wn_native_ticks += cnt() - t_; }
static PFNGLGENRENDERBUFFERSPROC r_GenRenderbuffers;
static void APIENTRY t_GenRenderbuffers(GLsizei n, GLuint *renderbuffers) { uint64_t t_ = cnt(); r_GenRenderbuffers(n, renderbuffers); wn_native_ticks += cnt() - t_; }
static PFNGLGETATTRIBLOCATIONPROC r_GetAttribLocation;
static GLint APIENTRY t_GetAttribLocation(GLuint program, const GLchar *name) { uint64_t t_ = cnt(); GLint r_ = r_GetAttribLocation(program, name); wn_native_ticks += cnt() - t_; return r_; }
static PFNGLGETPROGRAMINFOLOGPROC r_GetProgramInfoLog;
static void APIENTRY t_GetProgramInfoLog(GLuint program, GLsizei bufSize, GLsizei *length, GLchar *infoLog) { uint64_t t_ = cnt(); r_GetProgramInfoLog(program, bufSize, length, infoLog); wn_native_ticks += cnt() - t_; }
static PFNGLGETPROGRAMIVPROC r_GetProgramiv;
static void APIENTRY t_GetProgramiv(GLuint program, GLenum pname, GLint *params) { uint64_t t_ = cnt(); r_GetProgramiv(program, pname, params); wn_native_ticks += cnt() - t_; }
static PFNGLGETSHADERINFOLOGPROC r_GetShaderInfoLog;
static void APIENTRY t_GetShaderInfoLog(GLuint shader, GLsizei bufSize, GLsizei *length, GLchar *infoLog) { uint64_t t_ = cnt(); r_GetShaderInfoLog(shader, bufSize, length, infoLog); wn_native_ticks += cnt() - t_; }
static PFNGLGETSHADERIVPROC r_GetShaderiv;
static void APIENTRY t_GetShaderiv(GLuint shader, GLenum pname, GLint *params) { uint64_t t_ = cnt(); r_GetShaderiv(shader, pname, params); wn_native_ticks += cnt() - t_; }
static PFNGLGETUNIFORMLOCATIONPROC r_GetUniformLocation;
static GLint APIENTRY t_GetUniformLocation(GLuint program, const GLchar *name) { uint64_t t_ = cnt(); GLint r_ = r_GetUniformLocation(program, name); wn_native_ticks += cnt() - t_; return r_; }
static PFNGLLINKPROGRAMPROC r_LinkProgram;
static void APIENTRY t_LinkProgram(GLuint program) { uint64_t t_ = cnt(); r_LinkProgram(program); wn_native_ticks += cnt() - t_; }
static PFNGLRENDERBUFFERSTORAGEPROC r_RenderbufferStorage;
static void APIENTRY t_RenderbufferStorage(GLenum target, GLenum internalformat, GLsizei width, GLsizei height) { uint64_t t_ = cnt(); r_RenderbufferStorage(target, internalformat, width, height); wn_native_ticks += cnt() - t_; }
static PFNGLSHADERSOURCEPROC r_ShaderSource;
static void APIENTRY t_ShaderSource(GLuint shader, GLsizei count, const GLchar *const*string, const GLint *length) { uint64_t t_ = cnt(); r_ShaderSource(shader, count, string, length); wn_native_ticks += cnt() - t_; }
static PFNGLUNIFORM1FPROC r_Uniform1f;
static void APIENTRY t_Uniform1f(GLint location, GLfloat v0) { uint64_t t_ = cnt(); r_Uniform1f(location, v0); wn_native_ticks += cnt() - t_; }
static PFNGLUNIFORM1IPROC r_Uniform1i;
static void APIENTRY t_Uniform1i(GLint location, GLint v0) { uint64_t t_ = cnt(); r_Uniform1i(location, v0); wn_native_ticks += cnt() - t_; }
static PFNGLUNIFORM1IVPROC r_Uniform1iv;
static void APIENTRY t_Uniform1iv(GLint location, GLsizei count, const GLint *value) { uint64_t t_ = cnt(); r_Uniform1iv(location, count, value); wn_native_ticks += cnt() - t_; }
static PFNGLUNIFORM4FVPROC r_Uniform4fv;
static void APIENTRY t_Uniform4fv(GLint location, GLsizei count, const GLfloat *value) { uint64_t t_ = cnt(); r_Uniform4fv(location, count, value); wn_native_ticks += cnt() - t_; }
static PFNGLUNIFORMMATRIX4FVPROC r_UniformMatrix4fv;
static void APIENTRY t_UniformMatrix4fv(GLint location, GLsizei count, GLboolean transpose, const GLfloat *value) { uint64_t t_ = cnt(); r_UniformMatrix4fv(location, count, transpose, value); wn_native_ticks += cnt() - t_; }
static PFNGLUSEPROGRAMPROC r_UseProgram;
static void APIENTRY t_UseProgram(GLuint program) { uint64_t t_ = cnt(); r_UseProgram(program); wn_native_ticks += cnt() - t_; }
static PFNGLVERTEXATTRIBPOINTERPROC r_VertexAttribPointer;
static void APIENTRY t_VertexAttribPointer(GLuint index, GLint size, GLenum type, GLboolean normalized, GLsizei stride, const void *pointer) { uint64_t t_ = cnt(); r_VertexAttribPointer(index, size, type, normalized, stride, pointer); wn_native_ticks += cnt() - t_; }

void wnx_gltime_install(void) {
    extern void *__glewActiveTexture; r_ActiveTexture = (PFNGLACTIVETEXTUREPROC)__glewActiveTexture; __glewActiveTexture = (void *)t_ActiveTexture;
    extern void *__glewAttachShader; r_AttachShader = (PFNGLATTACHSHADERPROC)__glewAttachShader; __glewAttachShader = (void *)t_AttachShader;
    extern void *__glewBindAttribLocation; r_BindAttribLocation = (PFNGLBINDATTRIBLOCATIONPROC)__glewBindAttribLocation; __glewBindAttribLocation = (void *)t_BindAttribLocation;
    extern void *__glewBindBuffer; r_BindBuffer = (PFNGLBINDBUFFERPROC)__glewBindBuffer; __glewBindBuffer = (void *)t_BindBuffer;
    extern void *__glewBindFramebuffer; r_BindFramebuffer = (PFNGLBINDFRAMEBUFFERPROC)__glewBindFramebuffer; __glewBindFramebuffer = (void *)t_BindFramebuffer;
    extern void *__glewBindRenderbuffer; r_BindRenderbuffer = (PFNGLBINDRENDERBUFFERPROC)__glewBindRenderbuffer; __glewBindRenderbuffer = (void *)t_BindRenderbuffer;
    extern void *__glewBlendEquation; r_BlendEquation = (PFNGLBLENDEQUATIONPROC)__glewBlendEquation; __glewBlendEquation = (void *)t_BlendEquation;
    extern void *__glewBufferData; r_BufferData = (PFNGLBUFFERDATAPROC)__glewBufferData; __glewBufferData = (void *)t_BufferData;
    extern void *__glewCompileShader; r_CompileShader = (PFNGLCOMPILESHADERPROC)__glewCompileShader; __glewCompileShader = (void *)t_CompileShader;
    extern void *__glewCompressedTexImage2D; r_CompressedTexImage2D = (PFNGLCOMPRESSEDTEXIMAGE2DPROC)__glewCompressedTexImage2D; __glewCompressedTexImage2D = (void *)t_CompressedTexImage2D;
    extern void *__glewCreateProgram; r_CreateProgram = (PFNGLCREATEPROGRAMPROC)__glewCreateProgram; __glewCreateProgram = (void *)t_CreateProgram;
    extern void *__glewCreateShader; r_CreateShader = (PFNGLCREATESHADERPROC)__glewCreateShader; __glewCreateShader = (void *)t_CreateShader;
    extern void *__glewDeleteBuffers; r_DeleteBuffers = (PFNGLDELETEBUFFERSPROC)__glewDeleteBuffers; __glewDeleteBuffers = (void *)t_DeleteBuffers;
    extern void *__glewDeleteFramebuffers; r_DeleteFramebuffers = (PFNGLDELETEFRAMEBUFFERSPROC)__glewDeleteFramebuffers; __glewDeleteFramebuffers = (void *)t_DeleteFramebuffers;
    extern void *__glewDeleteProgram; r_DeleteProgram = (PFNGLDELETEPROGRAMPROC)__glewDeleteProgram; __glewDeleteProgram = (void *)t_DeleteProgram;
    extern void *__glewDeleteRenderbuffers; r_DeleteRenderbuffers = (PFNGLDELETERENDERBUFFERSPROC)__glewDeleteRenderbuffers; __glewDeleteRenderbuffers = (void *)t_DeleteRenderbuffers;
    extern void *__glewDeleteShader; r_DeleteShader = (PFNGLDELETESHADERPROC)__glewDeleteShader; __glewDeleteShader = (void *)t_DeleteShader;
    extern void *__glewDisableVertexAttribArray; r_DisableVertexAttribArray = (PFNGLDISABLEVERTEXATTRIBARRAYPROC)__glewDisableVertexAttribArray; __glewDisableVertexAttribArray = (void *)t_DisableVertexAttribArray;
    extern void *__glewEnableVertexAttribArray; r_EnableVertexAttribArray = (PFNGLENABLEVERTEXATTRIBARRAYPROC)__glewEnableVertexAttribArray; __glewEnableVertexAttribArray = (void *)t_EnableVertexAttribArray;
    extern void *__glewFramebufferRenderbuffer; r_FramebufferRenderbuffer = (PFNGLFRAMEBUFFERRENDERBUFFERPROC)__glewFramebufferRenderbuffer; __glewFramebufferRenderbuffer = (void *)t_FramebufferRenderbuffer;
    extern void *__glewFramebufferTexture2D; r_FramebufferTexture2D = (PFNGLFRAMEBUFFERTEXTURE2DPROC)__glewFramebufferTexture2D; __glewFramebufferTexture2D = (void *)t_FramebufferTexture2D;
    extern void *__glewGenBuffers; r_GenBuffers = (PFNGLGENBUFFERSPROC)__glewGenBuffers; __glewGenBuffers = (void *)t_GenBuffers;
    extern void *__glewGenerateMipmap; r_GenerateMipmap = (PFNGLGENERATEMIPMAPPROC)__glewGenerateMipmap; __glewGenerateMipmap = (void *)t_GenerateMipmap;
    extern void *__glewGenFramebuffers; r_GenFramebuffers = (PFNGLGENFRAMEBUFFERSPROC)__glewGenFramebuffers; __glewGenFramebuffers = (void *)t_GenFramebuffers;
    extern void *__glewGenRenderbuffers; r_GenRenderbuffers = (PFNGLGENRENDERBUFFERSPROC)__glewGenRenderbuffers; __glewGenRenderbuffers = (void *)t_GenRenderbuffers;
    extern void *__glewGetAttribLocation; r_GetAttribLocation = (PFNGLGETATTRIBLOCATIONPROC)__glewGetAttribLocation; __glewGetAttribLocation = (void *)t_GetAttribLocation;
    extern void *__glewGetProgramInfoLog; r_GetProgramInfoLog = (PFNGLGETPROGRAMINFOLOGPROC)__glewGetProgramInfoLog; __glewGetProgramInfoLog = (void *)t_GetProgramInfoLog;
    extern void *__glewGetProgramiv; r_GetProgramiv = (PFNGLGETPROGRAMIVPROC)__glewGetProgramiv; __glewGetProgramiv = (void *)t_GetProgramiv;
    extern void *__glewGetShaderInfoLog; r_GetShaderInfoLog = (PFNGLGETSHADERINFOLOGPROC)__glewGetShaderInfoLog; __glewGetShaderInfoLog = (void *)t_GetShaderInfoLog;
    extern void *__glewGetShaderiv; r_GetShaderiv = (PFNGLGETSHADERIVPROC)__glewGetShaderiv; __glewGetShaderiv = (void *)t_GetShaderiv;
    extern void *__glewGetUniformLocation; r_GetUniformLocation = (PFNGLGETUNIFORMLOCATIONPROC)__glewGetUniformLocation; __glewGetUniformLocation = (void *)t_GetUniformLocation;
    extern void *__glewLinkProgram; r_LinkProgram = (PFNGLLINKPROGRAMPROC)__glewLinkProgram; __glewLinkProgram = (void *)t_LinkProgram;
    extern void *__glewRenderbufferStorage; r_RenderbufferStorage = (PFNGLRENDERBUFFERSTORAGEPROC)__glewRenderbufferStorage; __glewRenderbufferStorage = (void *)t_RenderbufferStorage;
    extern void *__glewShaderSource; r_ShaderSource = (PFNGLSHADERSOURCEPROC)__glewShaderSource; __glewShaderSource = (void *)t_ShaderSource;
    extern void *__glewUniform1f; r_Uniform1f = (PFNGLUNIFORM1FPROC)__glewUniform1f; __glewUniform1f = (void *)t_Uniform1f;
    extern void *__glewUniform1i; r_Uniform1i = (PFNGLUNIFORM1IPROC)__glewUniform1i; __glewUniform1i = (void *)t_Uniform1i;
    extern void *__glewUniform1iv; r_Uniform1iv = (PFNGLUNIFORM1IVPROC)__glewUniform1iv; __glewUniform1iv = (void *)t_Uniform1iv;
    extern void *__glewUniform4fv; r_Uniform4fv = (PFNGLUNIFORM4FVPROC)__glewUniform4fv; __glewUniform4fv = (void *)t_Uniform4fv;
    extern void *__glewUniformMatrix4fv; r_UniformMatrix4fv = (PFNGLUNIFORMMATRIX4FVPROC)__glewUniformMatrix4fv; __glewUniformMatrix4fv = (void *)t_UniformMatrix4fv;
    extern void *__glewUseProgram; r_UseProgram = (PFNGLUSEPROGRAMPROC)__glewUseProgram; __glewUseProgram = (void *)t_UseProgram;
    extern void *__glewVertexAttribPointer; r_VertexAttribPointer = (PFNGLVERTEXATTRIBPOINTERPROC)__glewVertexAttribPointer; __glewVertexAttribPointer = (void *)t_VertexAttribPointer;
}
