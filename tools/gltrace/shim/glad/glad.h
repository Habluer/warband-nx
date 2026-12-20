/* host stand-in for glad (tools/gltrace/shcache_host.c): what runtime/nx/wn_nx_shcache.c uses, as pointers */
#pragma once
#include <stddef.h>
typedef unsigned GLenum, GLuint, GLbitfield;
typedef int GLint, GLsizei;
typedef char GLchar;
typedef unsigned char GLubyte;
#define APIENTRY
#define GL_TRUE 1
#define GL_COMPILE_STATUS 0x8B81
#define GL_LINK_STATUS 0x8B82
#define GL_INFO_LOG_LENGTH 0x8B84
#define GL_PROGRAM_BINARY_LENGTH 0x8741
#define GL_NUM_PROGRAM_BINARY_FORMATS 0x87FE
#define GL_RENDERER 0x1F01
#define GL_VERSION 0x1F02
#define GLAD_FUNCS(X) \
    X(void, AttachShader, (GLuint, GLuint)) X(void, BindAttribLocation, (GLuint, GLuint, const GLchar *)) \
    X(void, CompileShader, (GLuint)) X(void, DeleteShader, (GLuint)) X(void, GetIntegerv, (GLenum, GLint *)) \
    X(void, GetProgramBinary, (GLuint, GLsizei, GLsizei *, GLenum *, void *)) X(void, GetProgramiv, (GLuint, GLenum, GLint *)) \
    X(void, GetShaderInfoLog, (GLuint, GLsizei, GLsizei *, GLchar *)) X(void, GetShaderiv, (GLuint, GLenum, GLint *)) \
    X(const GLubyte *, GetString, (GLenum)) X(void, LinkProgram, (GLuint)) \
    X(void, ProgramBinary, (GLuint, GLenum, const void *, GLsizei)) \
    X(void, ShaderSource, (GLuint, GLsizei, const GLchar *const *, const GLint *))
#define GLAD_DECL(ret, name, params) extern ret(*glad_gl##name) params;
GLAD_FUNCS(GLAD_DECL)
