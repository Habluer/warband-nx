/* Shader cache for the Switch: Mesa here is built without its disk cache, so linked programs are kept on the
 * SD card as GL program binaries (sdmc:/switch/warband/shadercache/<hash>.bin), keyed by the sources of the
 * attached shaders, the attribute bindings and the GL renderer/version.
 * glCompileShader is deferred: a program found in the cache is loaded with glProgramBinary and its shaders
 * are never compiled. Until a deferred shader is really compiled, its compile status reads GL_TRUE and its
 * info log is empty. Compile/link/load times go to the log (wnx_shcache_report).
 * If the driver offers no binary format, everything is passed through (only the timing remains). */
#include <glad/glad.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "wn_nx_prof.h"

#define MAXN 8192
static struct { char *src; uint8_t pending; } sh[MAXN];
static struct { GLuint s[8]; int n; uint64_t attr; uint8_t link_pending; } pr[MAXN];
static int enabled;
static uint64_t env_hash;
static struct { unsigned compiled, linked, loaded, saved; double compile_ms, link_ms, load_ms; } st, st_last;

static uint64_t fnv(uint64_t h, const void *p, size_t n) {
    const uint8_t *b = p;
    for (size_t i = 0; i < n; i++) { h ^= b[i]; h *= 0x100000001b3ull; }
    return h;
}

static void real_compile(GLuint s) {
    uint64_t t = wnx_prof_ticks();
    glad_glCompileShader(s);
    st.compile_ms += wnx_prof_ms(wnx_prof_ticks() - t);
    st.compiled++;
    if (s < MAXN) sh[s].pending = 0;
}

static void ensure(GLuint s) { if (s < MAXN && sh[s].pending) real_compile(s); }

static void APIENTRY c_ShaderSource(GLuint s, GLsizei n, const GLchar *const *str, const GLint *len) {
    glad_glShaderSource(s, n, str, len);
    if (s >= MAXN) return;
    size_t tot = 0;
    for (GLsizei i = 0; i < n; i++) tot += len && len[i] >= 0 ? (size_t)len[i] : strlen(str[i]);
    free(sh[s].src);
    sh[s].src = malloc(tot + 1);
    size_t o = 0;
    for (GLsizei i = 0; i < n; i++) {
        size_t l = len && len[i] >= 0 ? (size_t)len[i] : strlen(str[i]);
        memcpy(sh[s].src + o, str[i], l);
        o += l;
    }
    sh[s].src[o] = 0;
}
static int link_defer = 1;
static void APIENTRY c_CompileShader(GLuint s) {
    /* compiled when a program that uses it is linked (links wait for the first use, see below): the start
     * compiled 524 shaders (2.8 s of Mesa on the console) for the ~60 programs a session uses */
    if ((enabled || link_defer) && s < MAXN && sh[s].src) { sh[s].pending = 1; return; }
    real_compile(s);
}
static void APIENTRY c_GetShaderiv(GLuint s, GLenum pname, GLint *out) {
    if (s < MAXN && sh[s].pending) {
        if (pname == GL_COMPILE_STATUS) { *out = GL_TRUE; return; }
        if (pname == GL_INFO_LOG_LENGTH) { *out = 0; return; }
    }
    glad_glGetShaderiv(s, pname, out);
}
static void APIENTRY c_GetShaderInfoLog(GLuint s, GLsizei max, GLsizei *len, GLchar *log) {
    if (s < MAXN && sh[s].pending) { if (len) *len = 0; if (max > 0) log[0] = 0; return; }
    glad_glGetShaderInfoLog(s, max, len, log);
}
static void APIENTRY c_AttachShader(GLuint p, GLuint s) {
    glad_glAttachShader(p, s);
    if (p < MAXN && pr[p].n < 8) pr[p].s[pr[p].n++] = s;
}
static void APIENTRY c_BindAttribLocation(GLuint p, GLuint i, const GLchar *name) {
    glad_glBindAttribLocation(p, i, name);
    if (p < MAXN) { pr[p].attr = fnv(pr[p].attr ^ i, name, strlen(name)); }
}
static int needed_by_waiting_link(GLuint s);
static void APIENTRY c_DeleteShader(GLuint s) {
    if (s < MAXN && sh[s].pending && needed_by_waiting_link(s)) ensure(s);     /* a program whose link waits needs it */
    glad_glDeleteShader(s);
    if (s < MAXN) { free(sh[s].src); sh[s].src = NULL; sh[s].pending = 0; }
}

static void path_of(char *buf, size_t n, uint64_t key) {
    snprintf(buf, n, WN_NX_GAMEDIR "shadercache/%016llx.bin", (unsigned long long)key);
}

static void do_link(GLuint p) {
    uint64_t key = 0;
    int cacheable = enabled && p < MAXN && pr[p].n > 0;
    if (cacheable) {
        key = fnv(env_hash, &pr[p].attr, sizeof pr[p].attr);
        for (int i = 0; i < pr[p].n; i++) {
            GLuint s = pr[p].s[i];
            if (s >= MAXN || !sh[s].src) { cacheable = 0; break; }
            key = fnv(key, sh[s].src, strlen(sh[s].src) + 1);
        }
    }
    char path[160];
    if (cacheable) {
        path_of(path, sizeof path, key);
        FILE *f = fopen(path, "rb");
        if (f) {
            uint64_t t = wnx_prof_ticks();
            GLenum fmt = 0;
            long len = 0;
            void *data = NULL;
            if (fread(&fmt, sizeof fmt, 1, f) == 1 && !fseek(f, 0, SEEK_END) && (len = ftell(f) - (long)sizeof fmt) > 0 &&
                !fseek(f, sizeof fmt, SEEK_SET) && (data = malloc((size_t)len)) && fread(data, 1, (size_t)len, f) == (size_t)len) {
                glad_glProgramBinary(p, fmt, data, (GLsizei)len);
                GLint ok = 0;
                glad_glGetProgramiv(p, GL_LINK_STATUS, &ok);
                if (ok) {
                    free(data);
                    fclose(f);
                    st.loaded++;
                    st.load_ms += wnx_prof_ms(wnx_prof_ticks() - t);
                    return;
                }
            }
            free(data);
            fclose(f);
        }
    }
    if (p < MAXN) for (int i = 0; i < pr[p].n; i++) ensure(pr[p].s[i]);
    uint64_t t = wnx_prof_ticks();
    glad_glLinkProgram(p);
    st.link_ms += wnx_prof_ms(wnx_prof_ticks() - t);
    st.linked++;
    if (!cacheable) return;
    GLint ok = 0, len = 0;
    glad_glGetProgramiv(p, GL_LINK_STATUS, &ok);
    glad_glGetProgramiv(p, GL_PROGRAM_BINARY_LENGTH, &len);
    if (!ok || len <= 0) return;
    void *data = malloc((size_t)len);
    GLenum fmt = 0;
    GLsizei got = 0;
    glad_glGetProgramBinary(p, len, &got, &fmt, data);
    FILE *f = got > 0 ? fopen(path, "wb") : NULL;
    if (f) {
        fwrite(&fmt, sizeof fmt, 1, f);
        fwrite(data, 1, (size_t)got, f);
        fclose(f);
        st.saved++;
    }
    free(data);
}

/* Links wait until the program is first needed: the game links all its programs at the start (262, 9.6 s of
 * Mesa on the console) and creates ~31 again for every scene, but a menu and a battle use 60 of 293 (trace).
 * Until then LINK_STATUS reads GL_TRUE and the info log is empty; UseProgram, GetUniformLocation,
 * GetAttribLocation and any other GetProgramiv link it first. */
static unsigned long links_skipped;
static int needed_by_waiting_link(GLuint s) {
    for (unsigned p = 1; p < MAXN; p++)
        if (pr[p].link_pending) for (int i = 0; i < pr[p].n; i++) if (pr[p].s[i] == s) return 1;
    return 0;
}
static void ensure_linked(GLuint p) {
    if (p && p < MAXN && pr[p].link_pending) { pr[p].link_pending = 0; links_skipped--; do_link(p); }
}
static void APIENTRY c_LinkProgram(GLuint p) {
    if (link_defer && p && p < MAXN) { if (!pr[p].link_pending) links_skipped++; pr[p].link_pending = 1; return; }
    do_link(p);
}
static void (APIENTRY *r_UseProgram)(GLuint);
static GLint (APIENTRY *r_GetUniformLocation)(GLuint, const GLchar *);
static GLint (APIENTRY *r_GetAttribLocation)(GLuint, const GLchar *);
static void (APIENTRY *r_GetProgramiv)(GLuint, GLenum, GLint *);
static void (APIENTRY *r_GetProgramInfoLog)(GLuint, GLsizei, GLsizei *, GLchar *);
static void (APIENTRY *r_DeleteProgram)(GLuint);
static void APIENTRY c_UseProgram(GLuint p) { ensure_linked(p); r_UseProgram(p); }
static GLint APIENTRY c_GetUniformLocation(GLuint p, const GLchar *n) { ensure_linked(p); return r_GetUniformLocation(p, n); }
static GLint APIENTRY c_GetAttribLocation(GLuint p, const GLchar *n) { ensure_linked(p); return r_GetAttribLocation(p, n); }
static void APIENTRY c_GetProgramiv(GLuint p, GLenum pname, GLint *out) {
    if (p && p < MAXN && pr[p].link_pending) {
        if (pname == GL_LINK_STATUS) { *out = GL_TRUE; return; }
        if (pname == GL_INFO_LOG_LENGTH) { *out = 0; return; }
        ensure_linked(p);
    }
    r_GetProgramiv(p, pname, out);
}
static void APIENTRY c_GetProgramInfoLog(GLuint p, GLsizei max, GLsizei *len, GLchar *log) {
    if (p && p < MAXN && pr[p].link_pending) { if (len) *len = 0; if (max > 0) log[0] = 0; return; }
    r_GetProgramInfoLog(p, max, len, log);
}
static void APIENTRY c_DeleteProgram(GLuint p) {
    if (p && p < MAXN) { if (pr[p].link_pending) links_skipped--; pr[p].link_pending = 0; pr[p].n = 0; pr[p].attr = 0; }
    r_DeleteProgram(p);
}
/* the program calls the deferred link needs (the GLEW pointers of wn_nx_gl.c) */
void wnx_shcache_init_programs(void **UseProgram, void **GetUniformLocation, void **GetAttribLocation, void **GetProgramiv,
                               void **GetProgramInfoLog, void **DeleteProgram) {
    if (getenv("WN_NO_LINK_DEFER")) { link_defer = 0; return; }
    r_UseProgram = *UseProgram; *UseProgram = (void *)c_UseProgram;
    r_GetUniformLocation = *GetUniformLocation; *GetUniformLocation = (void *)c_GetUniformLocation;
    r_GetAttribLocation = *GetAttribLocation; *GetAttribLocation = (void *)c_GetAttribLocation;
    r_GetProgramiv = *GetProgramiv; *GetProgramiv = (void *)c_GetProgramiv;
    r_GetProgramInfoLog = *GetProgramInfoLog; *GetProgramInfoLog = (void *)c_GetProgramInfoLog;
    r_DeleteProgram = *DeleteProgram; *DeleteProgram = (void *)c_DeleteProgram;
}

/* called by glewInit after glad: the game's GLEW pointers for these go through the cache */
void wnx_shcache_init(void **ShaderSource, void **CompileShader, void **GetShaderiv, void **GetShaderInfoLog,
                      void **AttachShader, void **BindAttribLocation, void **DeleteShader, void **LinkProgram) {
    GLint nf = 0;
    glad_glGetIntegerv(GL_NUM_PROGRAM_BINARY_FORMATS, &nf);
    enabled = nf > 0 && glad_glProgramBinary && glad_glGetProgramBinary && !getenv("WN_NO_SHADER_CACHE");
    const char *r = (const char *)glad_glGetString(GL_RENDERER), *v = (const char *)glad_glGetString(GL_VERSION);
    env_hash = fnv(0xcbf29ce484222325ull, r ? r : "", r ? strlen(r) : 0);
    env_hash = fnv(env_hash, v ? v : "", v ? strlen(v) : 0);
    if (enabled) mkdir(WN_NX_GAMEDIR "shadercache", 0777);
    fprintf(stderr, "[wn] shader cache: %d binary formats, %s\n", nf, enabled ? "on" : "off");
    *ShaderSource = (void *)c_ShaderSource;
    *CompileShader = (void *)c_CompileShader;
    *GetShaderiv = (void *)c_GetShaderiv;
    *GetShaderInfoLog = (void *)c_GetShaderInfoLog;
    *AttachShader = (void *)c_AttachShader;
    *BindAttribLocation = (void *)c_BindAttribLocation;
    *DeleteShader = (void *)c_DeleteShader;
    *LinkProgram = (void *)c_LinkProgram;
}

/* one log line when something happened since the last one (wn_nx_prof.c, every 5 s) */
void wnx_shcache_report(void) {
    if (!memcmp(&st, &st_last, sizeof st)) return;
    fprintf(stderr, "[wn] shaders: %u compiled (%.0f ms), %u linked (%.0f ms), %lu links waiting for first use, %u from cache (%.0f ms), %u saved\n",
            st.compiled, st.compile_ms, st.linked, st.link_ms, links_skipped, st.loaded, st.load_ms, st.saved);
    st_last = st;
}
