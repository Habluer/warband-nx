/* GL trace replayer (traces from glrec.c). The core is portable: the GL entry points come from a loader
 * function, so the same code replays on the x86 host (real GL through SDL) and on the Switch (Mesa or the
 * deko3d layer). Frames marked OP_Shot are saved as <outdir>/<frame>.ppm for comparison with the reference.
 * Host build: gcc -O2 -o glplay glplay.c -I<SDL2 include> -lSDL2 -lGL   (GLPLAY_MAIN)
 *   with GLPLAY_FILTER / GLPLAY_SHCACHE: add -DWN_GLFILTER_NO_GLEW -Ishim -I../../runtime/nx -DWN_NX_GAMEDIR=\"<dir>/\" shcache_host.c
 *   ../../runtime/nx/wn_nx_shcache.c ../../runtime/nx/wn_nx_glfilter.c
 * usage: glplay <trace> <outdir> [max frames] */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "glrec.h"
#ifdef __SWITCH__
#include <unistd.h>
#endif

typedef unsigned GLenum, GLuint, GLbitfield;
typedef int GLint, GLsizei;
typedef float GLfloat;
typedef unsigned char GLboolean;
typedef long GLsizeiptr;

/* the GL entry points the replay needs */
#define GLFUNCS(X) \
    X(void, BindTexture, (GLenum, GLuint)) X(void, BlendFunc, (GLenum, GLenum)) X(void, Clear, (GLbitfield)) \
    X(void, ClearColor, (GLfloat, GLfloat, GLfloat, GLfloat)) X(void, CullFace, (GLenum)) \
    X(void, DeleteTextures, (GLsizei, const GLuint *)) X(void, DepthFunc, (GLenum)) X(void, DepthMask, (GLboolean)) \
    X(void, Disable, (GLenum)) X(void, DrawArrays, (GLenum, GLint, GLsizei)) \
    X(void, DrawElements, (GLenum, GLsizei, GLenum, const void *)) X(void, Enable, (GLenum)) \
    X(void, GenTextures, (GLsizei, GLuint *)) X(void, PixelStorei, (GLenum, GLint)) \
    X(void, Scissor, (GLint, GLint, GLsizei, GLsizei)) X(void, TexEnvf, (GLenum, GLenum, GLfloat)) \
    X(void, TexImage1D, (GLenum, GLint, GLint, GLsizei, GLint, GLenum, GLenum, const void *)) \
    X(void, TexImage2D, (GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *)) \
    X(void, TexParameterf, (GLenum, GLenum, GLfloat)) X(void, TexParameteri, (GLenum, GLenum, GLint)) \
    X(void, Viewport, (GLint, GLint, GLsizei, GLsizei)) X(void, ActiveTexture, (GLenum)) \
    X(void, AttachShader, (GLuint, GLuint)) X(void, BindAttribLocation, (GLuint, GLuint, const char *)) \
    X(void, BindBuffer, (GLenum, GLuint)) X(void, BindFramebuffer, (GLenum, GLuint)) \
    X(void, BindRenderbuffer, (GLenum, GLuint)) X(void, BlendEquation, (GLenum)) \
    X(void, BufferData, (GLenum, GLsizeiptr, const void *, GLenum)) X(void, CompileShader, (GLuint)) \
    X(void, CompressedTexImage2D, (GLenum, GLint, GLenum, GLsizei, GLsizei, GLint, GLsizei, const void *)) \
    X(GLuint, CreateProgram, (void)) X(GLuint, CreateShader, (GLenum)) X(void, DeleteBuffers, (GLsizei, const GLuint *)) \
    X(void, DeleteFramebuffers, (GLsizei, const GLuint *)) X(void, DeleteProgram, (GLuint)) \
    X(void, DeleteRenderbuffers, (GLsizei, const GLuint *)) X(void, DeleteShader, (GLuint)) \
    X(void, DisableVertexAttribArray, (GLuint)) X(void, EnableVertexAttribArray, (GLuint)) \
    X(void, FramebufferRenderbuffer, (GLenum, GLenum, GLenum, GLuint)) \
    X(void, FramebufferTexture2D, (GLenum, GLenum, GLenum, GLuint, GLint)) X(void, GenBuffers, (GLsizei, GLuint *)) \
    X(void, GenFramebuffers, (GLsizei, GLuint *)) X(void, GenRenderbuffers, (GLsizei, GLuint *)) \
    X(void, GenerateMipmap, (GLenum)) X(GLint, GetAttribLocation, (GLuint, const char *)) \
    X(GLint, GetUniformLocation, (GLuint, const char *)) X(void, LinkProgram, (GLuint)) \
    X(void, RenderbufferStorage, (GLenum, GLenum, GLsizei, GLsizei)) \
    X(void, ShaderSource, (GLuint, GLsizei, const char *const *, const GLint *)) X(void, Uniform1f, (GLint, GLfloat)) \
    X(void, Uniform1i, (GLint, GLint)) X(void, Uniform1iv, (GLint, GLsizei, const GLint *)) \
    X(void, Uniform4fv, (GLint, GLsizei, const GLfloat *)) X(void, UniformMatrix4fv, (GLint, GLsizei, GLboolean, const GLfloat *)) \
    X(void, UseProgram, (GLuint)) X(void, VertexAttribPointer, (GLuint, GLint, GLenum, GLboolean, GLsizei, const void *)) \
    X(void, ReadPixels, (GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *))

#define DECL(ret, name, params) static ret(*gl##name) params;
GLFUNCS(DECL)

/* ---------------------------------------------------------------- trace reading */
/* the whole trace is read into memory first, so that replay times are GL times, not SD-card reads */
static uint8_t *tr, *tr_end, *rp;
static int rd(void *dst, size_t n) { if ((size_t)(tr_end - rp) < n) { rp = tr_end; return 0; } memcpy(dst, rp, n); rp += n; return 1; }
static uint8_t *blobbuf;
static size_t blobcap;
static uint32_t ru32(void) { uint32_t v = 0; if (!rd(&v, 4)) v = 0; return v; }
static int32_t ri32(void) { return (int32_t)ru32(); }
static float rf32(void) { float v = 0; if (!rd(&v, 4)) v = 0; return v; }
static int64_t ri64(void) { int64_t v = 0; if (!rd(&v, 8)) v = 0; return v; }
/* a blob into a growing buffer (valid until the next blob()), or a fresh allocation */
static uint8_t *blob_into(uint8_t **buf, size_t *cap, uint32_t *n) {
    *n = ru32();
    if (*n + 1 > *cap) { *cap = *n + 1 + (*n >> 2); *buf = realloc(*buf, *cap); }
    if (*n && !rd(*buf, *n)) *n = 0;
    (*buf)[*n] = 0;
    return *n ? *buf : NULL;
}
static uint8_t *blob(uint32_t *n) { return blob_into(&blobbuf, &blobcap, n); }
static void rblob_skip(void) { uint32_t n = ru32(); rp = (size_t)(tr_end - rp) < n ? tr_end : rp + n; }


/* argument layout of each record (u/i/f 4 bytes, q 8 bytes, b blob, S shader sources), for skipping */
static const char *const op_sig[] = {"", "uu", "uu", "u", "ffff", "u", "b", "u", "u", "u", "uii", "uiuq", "u", "b", "ui", "iiii", "uuf", "uiiiiuub", "uiiiiiuub", "uuf", "uui", "iiii", "u", "uu", "uub", "uu", "uu", "uu", "u", "uqbu", "u", "uiuiiib", "u", "uu", "b", "b", "u", "b", "u", "u", "u", "uuuu", "uuuui", "b", "b", "b", "u", "ubi", "ubi", "u", "uuii", "S", "if", "ii", "ib", "ib", "iub", "u", "uiuuiq", "ub", "b", "u", "u"};
static void skip_record(unsigned o) {
    uint32_t n;
    const char *p = o < sizeof op_sig / sizeof op_sig[0] ? op_sig[o] : "";
    for (; *p; p++) {
        if (*p == 'q') ri64();
        else if (*p == 'b') rblob_skip();
        else if (*p == 'S') { ru32(); uint32_t k = ru32(); for (uint32_t i = 0; i < k; i++) rblob_skip(); }
        else ru32();
    }
    (void)n;
}

/* ---------------------------------------------------------------- name maps */
#define MAXN 65536
static GLuint m_tex[MAXN], m_buf[MAXN], m_fb[MAXN], m_rb[MAXN], m_prog[MAXN], m_sh[MAXN];
static GLuint M(GLuint *m, GLuint v) { return v < MAXN ? m[v] : 0; }
/* "FRAME:name,name,...": the textures (names as recorded in the trace) to dump after that frame's shot */
static unsigned dump_frame, dump_names[64], dump_got[64];
static int ndump;
void glplay_parse_dump(const char *spec) {
    dump_frame = (unsigned)strtoul(spec, (char **)&spec, 10);
    ndump = 0;
    while (*spec == ':' || *spec == ',') { spec++; if (ndump < 64) dump_names[ndump++] = (unsigned)strtoul(spec, (char **)&spec, 10); }
}
/* the replay's names of the textures to dump at this frame; rec[] gets the recorded names */
int glplay_dump_list(unsigned frame, const unsigned **names, const unsigned **rec) {
    for (int k = 0; k < ndump; k++) dump_got[k] = M(m_tex, dump_names[k]);
    *names = dump_got; *rec = dump_names;
    return frame == dump_frame ? ndump : 0;
}
/* the recorded name of a replay texture name (0 if none) */
unsigned glplay_rec_of_tex(unsigned got) { for (unsigned i = 1; i < MAXN; i++) if (m_tex[i] == got) return i; return 0; }
static void gen_map(GLuint *m, void (*gen)(GLsizei, GLuint *)) {
    uint32_t n;
    GLuint *rec = (GLuint *)blob(&n);
    n /= 4;
    GLuint *got = malloc((n + 1) * sizeof *got);
    gen((GLsizei)n, got);
    for (uint32_t i = 0; i < n; i++) if (rec[i] < MAXN) m[rec[i]] = got[i];
    free(got);
}
static void del_map(GLuint *m, void (*del)(GLsizei, const GLuint *)) {
    uint32_t n;
    GLuint *rec = (GLuint *)blob(&n);
    n /= 4;
    for (uint32_t i = 0; i < n; i++) rec[i] = M(m, rec[i]);
    del((GLsizei)n, rec);
}
/* uniform locations: per recorded program, recorded location -> replay location */
typedef struct { GLint rec, got; } locpair;
static struct { locpair *p; int n, cap; } locs[MAXN];
static GLuint cur_prog;
static GLint L(GLint rec) {
    if (rec < 0 || cur_prog >= MAXN) return -1;
    for (int i = 0; i < locs[cur_prog].n; i++) if (locs[cur_prog].p[i].rec == rec) return locs[cur_prog].p[i].got;
    return -1;
}

/* client arrays */
static struct { GLint size; GLenum type; GLboolean norm; GLsizei stride; int client; uint8_t *data; size_t cap; } va[16];
static uint8_t *cidx;
static size_t cidx_cap;
static GLuint bound_array;

static void bind_client_arrays(void) {
    int any = 0;
    for (int i = 0; i < 16; i++) any |= va[i].client && va[i].data;
    if (!any) return;
    glBindBuffer(0x8892, 0);
    for (int i = 0; i < 16; i++)
        if (va[i].client && va[i].data) glVertexAttribPointer((GLuint)i, va[i].size, va[i].type, va[i].norm, va[i].stride, va[i].data);
    glBindBuffer(0x8892, bound_array);
}

/* ---------------------------------------------------------------- replay */
/* frame timing: GLPLAY_TIME(frame) is called at every swap with the frame number (optional) */
void (*glplay_frame_hook)(unsigned frame);
int glplay_shot_taken;      /* this frame read the back buffer (slow): not a timing sample */
volatile int glplay_stop;   /* set by the hooks: end the replay (exit request) */
int glplay_shots = 1;       /* save the marked frames */
/* called after a marked frame was saved (texture dumps for debugging, see glplay_parse_dump) */
void (*glplay_shot_hook)(unsigned frame, const char *outdir);
/* debug variants of shaders (tools/dk/variants.py): "FRAME:N" draws frames FRAME+1..FRAME+N with variant 1..N
 * (glplay_variant_hook switches the layer or host GL) and saves frames FRAME..FRAME+N */
void (*glplay_variant_hook)(int v);
/* draw by draw: "drawgrid=FRAME" calls glplay_grid_hook after every draw of that frame (a grid of pixels of the
 * current render target, logged on the console and on host GL: the first draw where they part names the
 * program at fault) */
void (*glplay_grid_hook)(unsigned frame, unsigned draw, unsigned prog);
unsigned glplay_grid_frame = ~0u;
static unsigned draw_in_frame, cur_prog_rec;
static unsigned var_frame, var_n;
void glplay_parse_variants(const char *spec) { var_frame = (unsigned)strtoul(spec, (char **)&spec, 10); if (*spec == ':') var_n = (unsigned)strtoul(spec + 1, NULL, 10); }
/* textures only: every record is parsed, only texture creation and uploads reach GL (layer checks);
 * glplay_upload_hook is called after each upload with the record index */
int glplay_only_textures;
void (*glplay_upload_hook)(unsigned long idx, int w, int h, unsigned fmt, int level);
static int tex_op(unsigned o) {
    return o == OP_GenTextures || o == OP_BindTexture || o == OP_DeleteTextures || o == OP_PixelStorei || o == OP_TexParameteri ||
           o == OP_TexParameterf || o == OP_TexImage1D || o == OP_TexImage2D || o == OP_CompressedTexImage2D || o == OP_ActiveTexture;
}
/* time per opcode (the time from one record to the next, so it includes the GL call): reset by the caller */
uint64_t (*glplay_ticks)(void);
/* called before every record (debugging a layer that takes the GPU down: sync + log often) */
void (*glplay_op_hook)(unsigned long idx, unsigned op, unsigned frame);
static unsigned long op_index;
uint64_t op_ticks[OP_Count], op_count[OP_Count];
static uint16_t prev_op;
static uint64_t prev_t0;
/* MSAA 4x as the Mesa build of the game does it (runtime/nx/wn_nx_post.c): the trace's framebuffer 0 is a 4x
 * multisampled FBO, resolved into the window by a blit before every shot and swap. GL replays only (host
 * GLPLAY_MSAA=1, the console's Mesa replayer: msaa=4 in shots.cfg); the deko3d layer has its own (dkgl.cfg msaa=4). */
int glplay_msaa;
#ifndef GLPLAY_DK
static GLuint ms_fb, ms_rb[2], cur_fb;
static void (*glRenderbufferStorageMultisample)(GLenum, GLsizei, GLenum, GLsizei, GLsizei);
static void (*glBlitFramebuffer)(GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum);
static void ms_make(int w, int h, void *(*load)(const char *)) {
    glRenderbufferStorageMultisample = load("glRenderbufferStorageMultisample");
    glBlitFramebuffer = load("glBlitFramebuffer");
    if (!glRenderbufferStorageMultisample || !glBlitFramebuffer) { fprintf(stderr, "glplay: no MSAA functions\n"); return; }
    glGenFramebuffers(1, &ms_fb);
    glGenRenderbuffers(2, ms_rb);
    glBindFramebuffer(0x8D40, ms_fb);
    glBindRenderbuffer(0x8D41, ms_rb[0]);
    glRenderbufferStorageMultisample(0x8D41, 4, 0x8058, w, h);         /* RGBA8 */
    glFramebufferRenderbuffer(0x8D40, 0x8CE0, 0x8D41, ms_rb[0]);
    glBindRenderbuffer(0x8D41, ms_rb[1]);
    glRenderbufferStorageMultisample(0x8D41, 4, 0x88F0, w, h);         /* DEPTH24_STENCIL8 */
    glFramebufferRenderbuffer(0x8D40, 0x821A, 0x8D41, ms_rb[1]);       /* DEPTH_STENCIL_ATTACHMENT */
    glBindRenderbuffer(0x8D41, 0);
    fprintf(stderr, "glplay: MSAA 4x (%dx%d)\n", w, h);
}
static void ms_resolve(int w, int h) {
    if (!ms_fb) return;
    glBindFramebuffer(0x8CA8, ms_fb);
    glBindFramebuffer(0x8CA9, 0);
    glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, 0x4000, 0x2600);        /* COLOR, NEAREST */
    glBindFramebuffer(0x8D40, cur_fb ? cur_fb : ms_fb);
}
#else
static void ms_resolve(int w, int h) { (void)w; (void)h; }
#endif
static void save_shot(unsigned frame, const char *outdir, int w, int h) {
    ms_resolve(w, h);
    uint8_t *px = malloc((size_t)w * h * 3);
    glBindFramebuffer(0x8CA8, 0);
    glPixelStorei(0x0D05, 1);
    glReadPixels(0, 0, w, h, 0x1907, 0x1401, px);
    char p[600];
    snprintf(p, sizeof p, "%s/%u.ppm", outdir, frame);
    FILE *f = fopen(p, "wb");
    if (f) {
        fprintf(f, "P6\n%d %d\n255\n", w, h);
        for (int y = h - 1; y >= 0; y--) fwrite(px + (size_t)y * w * 3, 1, (size_t)w * 3, f);
#ifdef __SWITCH__     /* on the card now: a crash later would leave the file empty (the FAT entry not updated) */
        fflush(f);
        fsync(fileno(f));
#endif
        fclose(f);
    }
    free(px);
}

#ifdef GLPLAY_MAIN
/* GLPLAY_FILTER=1: the texture side of runtime/nx/wn_nx_glfilter.c, as wn_nx_gl.c and wn_nx_post.c use it */
void wnx_tf_bind(unsigned, unsigned), wnx_tf_delete(int, const unsigned *);
int wnx_tf_param(unsigned, unsigned, uint32_t), wnx_tf_env_bias(float);
extern void wnx_glfilter_track_unit(unsigned);
static void (*t_BindTexture)(GLenum, GLuint), (*t_DeleteTextures)(GLsizei, const GLuint *), (*t_TexParameteri)(GLenum, GLenum, GLint),
    (*t_TexParameterf)(GLenum, GLenum, GLfloat), (*t_ActiveTexture)(GLenum), (*t_TexEnvf)(GLenum, GLenum, GLfloat);
static void x_BindTexture(GLenum a, GLuint b) { wnx_tf_bind(a, b); t_BindTexture(a, b); }
static void x_DeleteTextures(GLsizei n, const GLuint *b) { wnx_tf_delete(n, b); t_DeleteTextures(n, b); }
static void x_TexParameteri(GLenum a, GLenum b, GLint c) { if (!wnx_tf_param(a, b, (uint32_t)c)) t_TexParameteri(a, b, c); }
static void x_TexParameterf(GLenum a, GLenum b, GLfloat c) { uint32_t v; memcpy(&v, &c, 4); if (!wnx_tf_param(a, b | 0x80000000u, v)) t_TexParameterf(a, b, c); }
static void x_ActiveTexture(GLenum u) { wnx_glfilter_track_unit(u); t_ActiveTexture(u); }
static void x_TexEnvf(GLenum a, GLenum b, GLfloat c) { if (a == 0x8500 && b == 0x8501 && wnx_tf_env_bias(c)) return; t_TexEnvf(a, b, c); }
static void filter_textures(void) {
    t_BindTexture = glBindTexture; glBindTexture = x_BindTexture; t_DeleteTextures = glDeleteTextures; glDeleteTextures = x_DeleteTextures;
    t_TexParameteri = glTexParameteri; glTexParameteri = x_TexParameteri; t_TexParameterf = glTexParameterf; glTexParameterf = x_TexParameterf;
    t_ActiveTexture = glActiveTexture; glActiveTexture = x_ActiveTexture; t_TexEnvf = glTexEnvf; glTexEnvf = x_TexEnvf;
}
#endif

/* returns frames replayed; swap() is called at every frame end */
int glplay_run(const char *trace, const char *outdir, unsigned max_frames, int w, int h, void (*swap)(void),
               void *(*load)(const char *)) {
#define LOAD(ret, name, params) gl##name = (ret(*) params)load("gl" #name); if (!gl##name) fprintf(stderr, "glplay: no gl" #name "\n");
    GLFUNCS(LOAD)
#ifndef GLPLAY_DK
    if (glplay_msaa) ms_make(w, h, load);
#endif
#ifdef GLPLAY_MAIN
    /* GLPLAY_SHCACHE=1: the Switch build's shader handling (runtime/nx/wn_nx_shcache.c: compiles and links wait for
     * the first use; with WN_NO_SHADER_CACHE=1 no binaries, as on the console) under everything else, as in wn_nx_gl.c */
    if (getenv("GLPLAY_SHCACHE")) {
        extern void shcache_host_load(void *(*)(const char *));
        extern void wnx_shcache_init(void **, void **, void **, void **, void **, void **, void **, void **);
        extern void wnx_shcache_init_programs(void **, void **, void **, void **, void **, void **);
        shcache_host_load(load);
        void *get_shiv = load("glGetShaderiv"), *get_shlog = load("glGetShaderInfoLog"), *get_priv = load("glGetProgramiv"),
             *get_prlog = load("glGetProgramInfoLog");
        wnx_shcache_init((void **)&glShaderSource, (void **)&glCompileShader, &get_shiv, &get_shlog, (void **)&glAttachShader,
                         (void **)&glBindAttribLocation, (void **)&glDeleteShader, (void **)&glLinkProgram);
        wnx_shcache_init_programs((void **)&glUseProgram, (void **)&glGetUniformLocation, (void **)&glGetAttribLocation, &get_priv,
                                  &get_prlog, (void **)&glDeleteProgram);
    }
    if (getenv("GLPLAY_FILTER")) filter_textures();
    /* GLPLAY_FILTER=1: the Switch build's filter of GL calls that change nothing (runtime/nx/wn_nx_glfilter.c) in
     * front of these: the frames must come out the same */
    if (getenv("GLPLAY_FILTER")) {
        extern void wnx_glfilter_wrap(void **, void **, void **, void **, void **, void **, void **, void **, void **, void **);
        wnx_glfilter_wrap((void **)&glUniform1f, (void **)&glUniform1i, (void **)&glUniform1iv, (void **)&glUniform4fv,
                          (void **)&glUniformMatrix4fv, (void **)&glUseProgram, (void **)&glLinkProgram, (void **)&glDeleteProgram,
                          (void **)&glEnableVertexAttribArray, (void **)&glDisableVertexAttribArray);
    }
#endif
    FILE *in = fopen(trace, "rb");
    if (!in) { fprintf(stderr, "glplay: cannot open %s\n", trace); return -1; }
    fseek(in, 0, SEEK_END);
    long size = ftell(in);
    fseek(in, 0, SEEK_SET);
    tr = malloc((size_t)size);
    if (!tr || fread(tr, 1, (size_t)size, in) != (size_t)size) { fprintf(stderr, "glplay: cannot read %s\n", trace); return -1; }
    fclose(in);
    rp = tr; tr_end = tr + size;
    if (ru32() != GLREC_MAGIC) { fprintf(stderr, "glplay: not a trace\n"); return -1; }
    unsigned frames = 0;
    int shot_pending = 0;
    unsigned shot_frame = 0;
    uint16_t o;
    uint32_t n;
    while (rd(&o, 2)) {
        if (glplay_op_hook) glplay_op_hook(op_index, o, frames);
        op_index++;
        if (glplay_stop) break;
        uint64_t op_t0 = glplay_ticks ? glplay_ticks() : 0;
        if (prev_op && glplay_ticks) { op_ticks[prev_op < OP_Count ? prev_op : 0] += op_t0 - prev_t0; op_count[prev_op < OP_Count ? prev_op : 0]++; }
        prev_op = o; prev_t0 = op_t0;
        if (glplay_only_textures && !tex_op(o)) { skip_record(o); continue; }
        switch (o) {
        case OP_BindTexture: { GLenum t = ru32(); glBindTexture(t, M(m_tex, ru32())); break; }
        case OP_BlendFunc: { GLenum a = ru32(); glBlendFunc(a, ru32()); break; }
        case OP_Clear: glClear(ru32()); break;
        case OP_ClearColor: { float a = rf32(), b = rf32(), c = rf32(); glClearColor(a, b, c, rf32()); break; }
        case OP_CullFace: glCullFace(ru32()); break;
        case OP_DeleteTextures: del_map(m_tex, glDeleteTextures); break;
        case OP_DepthFunc: glDepthFunc(ru32()); break;
        case OP_DepthMask: glDepthMask((GLboolean)ru32()); break;
        case OP_Disable: glDisable(ru32()); break;
        case OP_Enable: glEnable(ru32()); break;
        case OP_DrawArrays: {
            GLenum m = ru32(); GLint f = ri32(); GLsizei c = ri32(); bind_client_arrays(); glDrawArrays(m, f, c);
            if (glplay_grid_hook && frames == glplay_grid_frame) glplay_grid_hook(frames, draw_in_frame, cur_prog_rec);
            draw_in_frame++;
            break;
        }
        case OP_DrawElements: {
            GLenum m = ru32(); GLsizei c = ri32(); GLenum t = ru32(); int64_t off = ri64();
            bind_client_arrays();
            glDrawElements(m, c, t, cidx && !off ? (const void *)cidx : (const void *)(intptr_t)off);
            if (glplay_grid_hook && frames == glplay_grid_frame) glplay_grid_hook(frames, draw_in_frame, cur_prog_rec);
            draw_in_frame++;
            break;
        }
        case OP_GenTextures: gen_map(m_tex, glGenTextures); break;
        case OP_PixelStorei: { GLenum p = ru32(); glPixelStorei(p, ri32()); break; }
        case OP_Scissor: { GLint x = ri32(), y = ri32(), a = ri32(); glScissor(x, y, a, ri32()); break; }
        case OP_Viewport: { GLint x = ri32(), y = ri32(), a = ri32(); glViewport(x, y, a, ri32()); break; }
        case OP_TexEnvf: { GLenum a = ru32(), b = ru32(); glTexEnvf(a, b, rf32()); break; }
        case OP_TexImage1D: {
            GLenum t = ru32(); GLint l = ri32(), ifm = ri32(), w1 = ri32(), b = ri32(); GLenum f = ru32(), ty = ru32();
            glTexImage1D(t, l, ifm, w1, b, f, ty, blob(&n));
            break;
        }
        case OP_TexImage2D: {
            GLenum t = ru32(); GLint l = ri32(), ifm = ri32(), w1 = ri32(), h1 = ri32(), b = ri32(); GLenum f = ru32(), ty = ru32();
            glTexImage2D(t, l, ifm, w1, h1, b, f, ty, blob(&n));
            if (glplay_upload_hook) glplay_upload_hook(op_index, w1, h1, f, l);
            break;
        }
        case OP_TexParameterf: { GLenum t = ru32(), p = ru32(); glTexParameterf(t, p, rf32()); break; }
        case OP_TexParameteri: { GLenum t = ru32(), p = ru32(); glTexParameteri(t, p, ri32()); break; }
        case OP_ActiveTexture: glActiveTexture(ru32()); break;
        case OP_AttachShader: { GLuint p = ru32(); glAttachShader(M(m_prog, p), M(m_sh, ru32())); break; }
        case OP_BindAttribLocation: { GLuint p = ru32(), i = ru32(); glBindAttribLocation(M(m_prog, p), i, (const char *)blob(&n)); break; }
        case OP_BindBuffer: {
            GLenum t = ru32(); GLuint b = M(m_buf, ru32());
            if (t == 0x8892) bound_array = b;
            glBindBuffer(t, b);
            break;
        }
        case OP_BindFramebuffer: {
            GLenum t = ru32();
            GLuint f = M(m_fb, ru32());
#ifndef GLPLAY_DK
            if (ms_fb) { cur_fb = f; if (!f) f = ms_fb; }      /* the window is the multisampled FBO */
#endif
            glBindFramebuffer(t, f);
            break;
        }
        case OP_BindRenderbuffer: { GLenum t = ru32(); glBindRenderbuffer(t, M(m_rb, ru32())); break; }
        case OP_BlendEquation: glBlendEquation(ru32()); break;
        case OP_BufferData: { GLenum t = ru32(); int64_t sz = ri64(); uint8_t *d = blob(&n); glBufferData(t, (GLsizeiptr)sz, d, ru32()); break; }
        case OP_CompileShader: glCompileShader(M(m_sh, ru32())); break;
        case OP_CompressedTexImage2D: {
            GLenum t = ru32(); GLint l = ri32(); GLenum f = ru32(); GLint w1 = ri32(), h1 = ri32(), b = ri32();
            uint8_t *d = blob(&n);
            glCompressedTexImage2D(t, l, f, w1, h1, b, (GLsizei)n, d);
            if (glplay_upload_hook) glplay_upload_hook(op_index, w1, h1, f, l);
            break;
        }
        case OP_CreateProgram: { GLuint r = ru32(); if (r < MAXN) m_prog[r] = glCreateProgram(); break; }
        case OP_CreateShader: { GLenum t = ru32(); GLuint r = ru32(); if (r < MAXN) m_sh[r] = glCreateShader(t); break; }
        case OP_DeleteBuffers: del_map(m_buf, glDeleteBuffers); break;
        case OP_DeleteFramebuffers: del_map(m_fb, glDeleteFramebuffers); break;
        case OP_DeleteRenderbuffers: del_map(m_rb, glDeleteRenderbuffers); break;
        case OP_DeleteProgram: glDeleteProgram(M(m_prog, ru32())); break;
        case OP_DeleteShader: glDeleteShader(M(m_sh, ru32())); break;
        case OP_DisableVertexAttribArray: glDisableVertexAttribArray(ru32()); break;
        case OP_EnableVertexAttribArray: glEnableVertexAttribArray(ru32()); break;
        case OP_FramebufferRenderbuffer: { GLenum t = ru32(), a = ru32(), rt = ru32(); glFramebufferRenderbuffer(t, a, rt, M(m_rb, ru32())); break; }
        case OP_FramebufferTexture2D: { GLenum t = ru32(), a = ru32(), tt = ru32(); GLuint tex = M(m_tex, ru32()); glFramebufferTexture2D(t, a, tt, tex, ri32()); break; }
        case OP_GenBuffers: gen_map(m_buf, glGenBuffers); break;
        case OP_GenFramebuffers: gen_map(m_fb, glGenFramebuffers); break;
        case OP_GenRenderbuffers: gen_map(m_rb, glGenRenderbuffers); break;
        case OP_GenerateMipmap: glGenerateMipmap(ru32()); break;
        case OP_GetAttribLocation: { GLuint p = ru32(); const char *nm = (const char *)blob(&n); GLint rec = ri32(); GLint got = glGetAttribLocation(M(m_prog, p), nm);
            if (rec != got) fprintf(stderr, "glplay: attribute %s at %d, recorded %d\n", nm, got, rec);
            break; }
        case OP_GetUniformLocation: {
            GLuint p = ru32(); const char *nm = (const char *)blob(&n); GLint rec = ri32();
            GLint got = glGetUniformLocation(M(m_prog, p), nm);
            if (p < MAXN) {
                if (locs[p].n == locs[p].cap) { locs[p].cap = locs[p].cap ? 2 * locs[p].cap : 8; locs[p].p = realloc(locs[p].p, (size_t)locs[p].cap * sizeof(locpair)); }
                locs[p].p[locs[p].n++] = (locpair){rec, got};
            }
            break;
        }
        case OP_LinkProgram: glLinkProgram(M(m_prog, ru32())); break;
        case OP_RenderbufferStorage: { GLenum t = ru32(), f = ru32(); GLint a = ri32(); glRenderbufferStorage(t, f, a, ri32()); break; }
        case OP_ShaderSource: {
            GLuint s = M(m_sh, ru32()); uint32_t k = ru32();
            char **src = calloc(k + 1, sizeof *src);
            for (uint32_t i = 0; i < k; i++) { uint8_t *b = NULL; size_t cap = 0; uint32_t bn; blob_into(&b, &cap, &bn); src[i] = (char *)b; }
            /* GLPLAY_SHADOW_BIAS=b: the shadow comparison moved as the Switch builds do (runtime/nx/wn_nx_shcache.c) */
            const char *sb = getenv("GLPLAY_SHADOW_BIAS");
            if (sb && k == 1 && strstr(src[0], "< ShadowTexCoord.z)")) {
                const char *key = "< ShadowTexCoord.z)";
                char add[48];
                snprintf(add, sizeof add, "< (ShadowTexCoord.z - %s))", sb);
                char *out = malloc(strlen(src[0]) * 2 + 4096), *o = out;
                for (const char *q = src[0];;) {
                    const char *f = strstr(q, key);
                    if (!f) { strcpy(o, q); break; }
                    memcpy(o, q, (size_t)(f - q)); o += f - q; strcpy(o, add); o += strlen(add); q = f + strlen(key);
                }
                free(src[0]); src[0] = out;
            }
            glShaderSource(s, (GLsizei)k, (const char *const *)src, NULL);
            for (uint32_t i = 0; i < k; i++) free(src[i]);
            free(src);
            break;
        }
        case OP_Uniform1f: { GLint l = L(ri32()); glUniform1f(l, rf32()); break; }
        case OP_Uniform1i: { GLint l = L(ri32()); glUniform1i(l, ri32()); break; }
        case OP_Uniform1iv: { GLint l = L(ri32()); uint8_t *d = blob(&n); glUniform1iv(l, (GLsizei)(n / 4), (const GLint *)d); break; }
        case OP_Uniform4fv: { GLint l = L(ri32()); uint8_t *d = blob(&n); glUniform4fv(l, (GLsizei)(n / 16), (const GLfloat *)d); break; }
        case OP_UniformMatrix4fv: { GLint l = L(ri32()); GLboolean t = (GLboolean)ru32(); uint8_t *d = blob(&n); glUniformMatrix4fv(l, (GLsizei)(n / 64), t, (const GLfloat *)d); break; }
        case OP_UseProgram: { cur_prog = ru32(); cur_prog_rec = cur_prog; glUseProgram(M(m_prog, cur_prog)); break; }
        case OP_VertexAttribPointer: {
            GLuint i = ru32(); GLint s = ri32(); GLenum t = ru32(); GLboolean nm = (GLboolean)ru32(); GLsizei st = ri32(); int64_t off = ri64();
            if (i < 16) { va[i].size = s; va[i].type = t; va[i].norm = nm; va[i].stride = st; va[i].client = !bound_array; }
            if (bound_array) glVertexAttribPointer(i, s, t, nm, st, (const void *)(intptr_t)off);
            break;
        }
        case OP_ClientArray: { uint32_t i = ru32(); if (i < 16) blob_into(&va[i].data, &va[i].cap, &n); else blob(&n); break; }
        case OP_ClientIndices: blob_into(&cidx, &cidx_cap, &n); break;
        case OP_Shot: shot_pending = glplay_shots; shot_frame = ru32(); break;
        case OP_Swap:
            ru32();
            draw_in_frame = 0;
            if (var_n && frames >= var_frame && frames <= var_frame + var_n && !(shot_pending && shot_frame == frames)) {
                save_shot(frames, outdir, w, h); glplay_shot_taken = 1;
            }
            if (shot_pending) {
                save_shot(shot_frame, outdir, w, h); shot_pending = 0; glplay_shot_taken = 1;
                if (glplay_shot_hook) glplay_shot_hook(shot_frame, outdir);
            }
            ms_resolve(w, h);
            if (swap) swap();
            if (var_n && glplay_variant_hook) {
                unsigned nx = frames + 1;
                glplay_variant_hook(nx > var_frame && nx <= var_frame + var_n ? (int)(nx - var_frame) : 0);
            }
            if (glplay_frame_hook) glplay_frame_hook(frames);
            if (glplay_stop) goto done;
            if (++frames >= max_frames) goto done;
            break;
        default:
            fprintf(stderr, "glplay: bad opcode %u at %ld\n", o, (long)(rp - tr));
            goto done;
        }
    }
done:
    free(tr);
    return (int)frames;
}

#ifdef GLPLAY_MAIN
#include <SDL2/SDL.h>
static SDL_Window *win;
static void sw(void) { SDL_GL_SwapWindow(win); SDL_Event e; while (SDL_PollEvent(&e)) {} }
/* GLPLAY_DUMP=FRAME:name,...: level 0 of those textures after that frame's shot, as GL returns it
 * (compressed blocks as uploaded, other formats as RGBA bytes or, for R32F, floats) */
static void *(*host_getproc)(const char *);
static void host_dump(unsigned frame, const char *outdir) {
    const unsigned *names, *rec;
    int n = glplay_dump_list(frame, &names, &rec);
    void (*bind)(unsigned, unsigned) = host_getproc("glBindTexture");
    void (*act)(unsigned) = host_getproc("glActiveTexture");
    void (*lp)(unsigned, int, unsigned, int *) = host_getproc("glGetTexLevelParameteriv");
    void (*gc)(unsigned, int, void *) = host_getproc("glGetCompressedTexImage");
    void (*gt)(unsigned, int, unsigned, unsigned, void *) = host_getproc("glGetTexImage");
    void (*ps)(unsigned, int) = host_getproc("glPixelStorei");
    act(0x84C0);
    for (int k = 0; k < n; k++) {
        bind(0x0DE1, names[k]);
        int w = 0, h = 0, ifmt = 0, comp = 0, csz = 0;
        lp(0x0DE1, 0, 0x1000, &w); lp(0x0DE1, 0, 0x1001, &h); lp(0x0DE1, 0, 0x1003, &ifmt); lp(0x0DE1, 0, 0x86A1, &comp);
        if (comp) lp(0x0DE1, 0, 0x86A0, &csz);
        size_t sz = comp ? (size_t)csz : (size_t)w * h * 4;
        uint8_t *buf = malloc(sz ? sz : 1);
        ps(0x0D05, 1);
        if (comp) gc(0x0DE1, 0, buf);
        else if (ifmt == 0x822E) gt(0x0DE1, 0, 0x1903, 0x1406, buf);      /* R32F: floats */
        else gt(0x0DE1, 0, 0x1908, 0x1401, buf);
        char p[600];
        snprintf(p, sizeof p, "%s/tex_%u.bin", outdir, rec[k]);
        FILE *f = fopen(p, "wb");
        if (f) { fwrite(buf, 1, sz, f); fclose(f); }
        fprintf(stderr, "glplay: texture %u (%dx%d format %#x%s) dumped: %zu bytes\n", names[k], w, h, ifmt, comp ? ", compressed" : "", sz);
        free(buf);
    }
}
/* GLPLAY_GRID=FRAME: after every draw of that frame, a 16x9 grid of the current target's pixels in its viewport
 * (RGBA8; an R32F target as GL converts it), one line per draw to stderr: "grid DRAW PROG FB W H: hex..." */
static void host_grid(unsigned frame, unsigned draw, unsigned prog) {
    (void)frame;
    void (*gi)(unsigned, int *) = host_getproc("glGetIntegerv");
    void (*bf)(unsigned, unsigned) = host_getproc("glBindFramebuffer");
    void (*rp)(int, int, int, int, unsigned, unsigned, void *) = host_getproc("glReadPixels");
    void (*ps)(unsigned, int) = host_getproc("glPixelStorei");
    int fb = 0, vp[4];
    gi(0x8CA6, &fb);
    gi(0x0BA2, vp);
    bf(0x8CA8, (unsigned)fb);
    ps(0x0D05, 1);
    fprintf(stderr, "grid %u %u %d %d %d:", draw, prog, fb, vp[2], vp[3]);
    for (int j = 0; j < 9; j++)
        for (int i = 0; i < 16; i++) {
            uint8_t px[4] = {0};
            rp(vp[0] + (int)((i + 0.5) * vp[2] / 16), vp[1] + (int)((j + 0.5) * vp[3] / 9), 1, 1, 0x1908, 0x1401, px);
            fprintf(stderr, " %02x%02x%02x%02x", px[0], px[1], px[2], px[3]);
        }
    fprintf(stderr, "\n");
}
int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: glplay <trace> <outdir> [max frames]\n"); return 1; }
    SDL_Init(SDL_INIT_VIDEO);
    win = SDL_CreateWindow("glplay", 0, 0, 1280, 720, SDL_WINDOW_OPENGL);
    SDL_GLContext c = SDL_GL_CreateContext(win);
    (void)c;
    SDL_GL_SetSwapInterval(0);
    unsigned max = argc > 3 ? (unsigned)atoi(argv[3]) : ~0u;
    glplay_only_textures = getenv("GLPLAY_TEXONLY") != NULL;
    void *(*getproc)(const char *) = SDL_GL_GetProcAddress;
#ifdef GLPLAY_XLATE
    /* GLPLAY_XLATE=<dkshaders dir>: programs from the deko3d translation (xlate.c) */
    extern void xlate_init(const char *, void *(*)(const char *));
    extern void *xlate_getproc(const char *);
    if (getenv("GLPLAY_XLATE")) { xlate_init(getenv("GLPLAY_XLATE"), SDL_GL_GetProcAddress); getproc = xlate_getproc; }
#endif
    glplay_msaa = getenv("GLPLAY_MSAA") != NULL;
    if (getenv("GLPLAY_DUMP")) { glplay_parse_dump(getenv("GLPLAY_DUMP")); host_getproc = getproc; glplay_shot_hook = host_dump; }
    if (getenv("GLPLAY_GRID")) { glplay_grid_frame = (unsigned)atoi(getenv("GLPLAY_GRID")); host_getproc = getproc; glplay_grid_hook = host_grid; }
#ifdef GLPLAY_XLATE
    if (getenv("GLPLAY_VARIANTS")) { extern void xlate_variant(int); glplay_parse_variants(getenv("GLPLAY_VARIANTS")); glplay_variant_hook = xlate_variant; }
#endif
    uint32_t t0 = SDL_GetTicks();
    int f = glplay_run(argv[1], argv[2], max, 1280, 720, sw, getproc);
    fprintf(stderr, "glplay: %d frames in %.1f s\n", f, (SDL_GetTicks() - t0) / 1000.0);
    return f < 0;
}
#endif

#ifdef GLPLAY_DK
/* drawgrid=FRAME: the same grid as host_grid, through the layer, into <outdir>/grid.txt */
static FILE *grid_out;
static unsigned stop_after;     /* shots.cfg stop=N: the replay ends after N frames */
static void dk_grid(unsigned frame, unsigned draw, unsigned prog) {
    (void)frame;
    extern int dkgl_debug_grid(int gw, int gh, uint32_t *out, int *fb, int *w, int *h);
    uint32_t g[16 * 9];
    int fb = 0, w = 0, h = 0;
    if (!grid_out || !dkgl_debug_grid(16, 9, g, &fb, &w, &h)) return;
    fprintf(grid_out, "grid %u %u %d %d %d:", draw, prog, fb, w, h);
    for (int i = 0; i < 16 * 9; i++) fprintf(grid_out, " %08x", (unsigned)__builtin_bswap32(g[i]));
    fprintf(grid_out, "\n");
}
/* texture dumps through the layer (dkgl_debug_dump_texture) */
static void dk_dump(unsigned frame, const char *outdir) {
    extern long dkgl_debug_dump_texture(unsigned, const char *);
    const unsigned *names, *rec;
    int n = glplay_dump_list(frame, &names, &rec);
    for (int k = 0; k < n; k++) {
        char p[600];
        snprintf(p, sizeof p, "%s/tex_%u.bin", outdir, rec[k]);
        dkgl_debug_dump_texture(names[k], p);
    }
}
#endif
#if defined(GLPLAY_DK) && !defined(__SWITCH__)
/* host: the deko3d layer on tools/dk/mock (no picture, hazard checks): glplay_dkmock <trace> <dkshaders dir> [max frames [outdir]] */
#include "dkmock.h"
int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: glplay_dkmock <trace> <dkshaders dir> [max frames]\n"); return 1; }
    extern int dkgl_init(void *, int, int, const char *);
    extern void dkgl_swap(void), dkgl_set_swap_interval(int), dkgl_shutdown(void);
    extern void *dkgl_get_proc(const char *);
    extern int dkgl_selftest_clear(int), dkgl_selftest_triangle(const char *, int);
    extern int glplay_only_textures;
    if (!dkgl_init((void *)1, 1280, 720, argv[2])) { fprintf(stderr, "dkgl_init failed\n"); return 1; }
    dkgl_set_swap_interval(0);
    unsigned max = argc > 3 ? (unsigned)atoi(argv[3]) : ~0u;
    if (getenv("GLPLAY_DUMP")) { glplay_parse_dump(getenv("GLPLAY_DUMP")); glplay_shot_hook = dk_dump; glplay_shots = 1; }
    if (getenv("GLPLAY_VARIANTS")) { extern void dkgl_debug_variant(int); glplay_parse_variants(getenv("GLPLAY_VARIANTS")); glplay_variant_hook = dkgl_debug_variant; }
    /* the console run, stage by stage */
    if (!dkgl_selftest_clear(10) || !dkgl_selftest_triangle(argv[2], 10)) { fprintf(stderr, "self tests failed\n"); return 1; }
    glplay_only_textures = 1;
    glplay_run(argv[1], "/tmp", ~0u, 1280, 720, dkgl_swap, dkgl_get_proc);
    glplay_only_textures = 0;
    fprintf(stderr, "glplay: texture uploads done\n");
    int f = glplay_run(argv[1], argc > 4 ? argv[4] : "/tmp", max, 1280, 720, dkgl_swap, dkgl_get_proc);
    fprintf(stderr, "glplay: %d frames\n", f);
    if (getenv("GLPLAY_REC_OF")) {      /* layer texture names -> names in the trace */
        extern unsigned glplay_rec_of_tex(unsigned);
        for (const char *q = getenv("GLPLAY_REC_OF"); *q;) {
            unsigned g = (unsigned)strtoul(q, (char **)&q, 10);
            fprintf(stderr, "glplay: texture %u is %u in the trace\n", g, glplay_rec_of_tex(g));
            if (*q == ',') q++; else break;
        }
    }
    dkgl_shutdown();
    return dkmock_report() ? 3 : 0;
}
#endif

#ifdef __SWITCH__
#include <unistd.h>
#include <switch.h>
#ifdef GLPLAY_DK
extern void dkgl_debug_sync(void);
extern void dkgl_shutdown(void);
static FILE *lg;
static unsigned long step_from = ~0ul;     /* step.cfg "from=N": every record from N on */
static unsigned long log_from = ~0ul;      /* step.cfg "log=N": a synced log line per record from N, no GPU wait */
static void step_hook(unsigned long idx, unsigned op, unsigned frame) {
    static unsigned long next = 1, step = 1;
    if (idx >= log_from && idx < step_from) {
        fprintf(lg, "record %lu (op %u, frame %u)\n", idx, op, frame);
        fflush(lg);
        fsync(fileno(lg));
        return;
    }
    if (idx >= step_from) step = 1, next = idx;
    if (idx < next) return;
    dkgl_debug_sync();      /* everything so far has run on the GPU */
    fprintf(lg, "ok before record %lu (op %u, frame %u)\n", idx, op, frame);
    fflush(lg);
    fsync(fileno(lg));
    if (idx < step_from && step < 65536) step *= 2;
    next = idx + step;
}
extern volatile int glplay_stop;
static unsigned long n_uploads;
static void upload_hook(unsigned long idx, int w, int h, unsigned fmt, int level) {
    n_uploads++;
    fprintf(lg, "upload %lu: record %lu, %dx%d format %#x level %d\n", n_uploads, idx, w, h, fmt, level);
    fflush(lg);
    fsync(fileno(lg));
    if ((n_uploads & 31) == 0 && !appletMainLoop()) glplay_stop = 1;
}
static void progress_hook(unsigned long idx, unsigned op, unsigned frame) {
    if (idx % 100) return;
    /* exit requests are served here too: loading can run for minutes without a frame */
    if (!appletMainLoop()) glplay_stop = 1;
    fprintf(lg, "at record %lu (op %u, frame %u)\n", idx, op, frame);
    fflush(lg);
    fsync(fileno(lg));
}
#define LG_DECLARED
#endif
/* Switch: glplay.nro, replays sdmc:/switch/warband/trace/trace.glr into .../trace/play/, logs frame times */
#include <switch.h>
#include <SDL2/SDL.h>
#include <sys/stat.h>
#include <unistd.h>
static SDL_Window *win;
static uint64_t t_last, t_sum, t_max;
static unsigned n_win;
#ifndef LG_DECLARED
static FILE *lg;
#endif
static void sw(void) { SDL_GL_SwapWindow(win); SDL_Event e; while (SDL_PollEvent(&e)) {} }
extern int glplay_shot_taken;
extern volatile int glplay_stop;
static void hook(unsigned f) {
    if (!appletMainLoop()) glplay_stop = 1;     /* HOME / close: leave cleanly */
    uint64_t t = armGetSystemTick();
    if (t_last && !glplay_shot_taken) { uint64_t d = t - t_last; t_sum += d; if (d > t_max) t_max = d; n_win++; }
    glplay_shot_taken = 0;
    t_last = t;
    if ((f + 1) % 100 == 0) {
        fprintf(lg, "frames %u-%u: avg %.2f ms, worst %.2f ms\n", f - 99, f, armTicksToNs(t_sum) / 1e6 / (n_win ? n_win : 1),
                armTicksToNs(t_max) / 1e6);
#ifdef GLPLAY_DK
        {
            extern void dkgl_gpu_stats(double *, double *, unsigned *);
            double ga, gm; unsigned gn;
            dkgl_gpu_stats(&ga, &gm, &gn);
            fprintf(lg, "    GPU: avg %.2f ms, worst %.2f ms (%u frames timed)\n", ga, gm, gn);
        }
#endif
        /* the five most expensive opcodes of these 100 frames, ms per frame */
        extern uint64_t op_ticks[], op_count[];
        for (int k = 0; k < 5; k++) {
            int best = 0;
            for (int i = 1; i < OP_Count; i++) if (op_ticks[i] > op_ticks[best]) best = i;
            if (!op_ticks[best]) break;
            fprintf(lg, "    op %2d: %.2f ms/frame, %.0f calls/frame\n", best, armTicksToNs(op_ticks[best]) / 1e6 / 100,
                    op_count[best] / 100.0);
            op_ticks[best] = 0;
        }
        memset(op_ticks, 0, OP_Count * sizeof op_ticks[0]);
        memset(op_count, 0, OP_Count * sizeof op_count[0]);
        fflush(lg);
        fsync(fileno(lg));
        t_sum = t_max = 0; n_win = 0;
    }
}
static int g_argc; static char **g_argv;     /* the .nro path: which shader set (main below) */
int main(int argc, char **argv) {
    g_argc = argc; g_argv = argv;
    (void)argc; (void)argv;
    const char *dir = "sdmc:/switch/warband/trace";
    char p[256];
#ifdef GLPLAY_DK
    snprintf(p, sizeof p, "%s/glplay_dk_log.txt", dir);
#else
    snprintf(p, sizeof p, "%s/glplay_log.txt", dir);
#endif
    /* the layer's messages (stderr) go to the same log */
    lg = freopen(p, "w", stderr);
    setvbuf(lg, NULL, _IOLBF, 0);
    /* first line: which build this is (the SD card keeps a crashed run's file at its old size unless synced) */
    fprintf(lg, "glplay build %s %s\n", __DATE__, __TIME__);
    fflush(lg);
    fsync(fileno(lg));
    mkdir("sdmc:/switch/warband/trace/play", 0777);
    mkdir("sdmc:/switch/warband/trace/play_dk", 0777);
#ifdef GLPLAY_DK
    /* the frame of switch_bench (which starts and exits cleanly on the console): text console with a start
     * prompt, the console closed before the GPU work, return from main afterwards */
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    PadState pad;
    padInitializeDefault(&pad);
    consoleInit(NULL);
    printf("GL trace replay (deko3d), build %s %s\n\n", __DATE__, __TIME__);
    printf("  A - run: 1) clear+present  2) triangle  3) every texture upload  4) the trace\n");
    printf("  + - exit\n\nLog: sdmc:/switch/warband/trace/glplay_dk_log.txt\n");
    consoleUpdate(NULL);
    int go = 0;
    while (appletMainLoop()) {
        padUpdate(&pad);
        u64 k = padGetButtonsDown(&pad);
        if (k & HidNpadButton_Plus) break;
        if (k & HidNpadButton_A) { go = 1; break; }
        consoleUpdate(NULL);
    }
    consoleExit(NULL);
    if (!go) { fprintf(lg, "exit without running\n"); fclose(lg); return 0; }
    /* deko3d: no SDL GL context, the layer owns the window */
    extern int dkgl_init(void *, int, int, const char *);
    extern void dkgl_swap(void);
    extern void dkgl_set_swap_interval(int);
    extern void *dkgl_get_proc(const char *);
    /* shots.cfg "shaders=<dir>" (another shader set, e.g. a changed one to compare frame by frame) and "out=<dir>"
     * (where the shots go: trace/play_dk by default) */
    static char shdir[256] = "sdmc:/switch/warband/dkshaders", outdir[256] = "sdmc:/switch/warband/trace/play_dk";
    {
        FILE *cf = fopen("sdmc:/switch/warband/trace/shots.cfg", "r");
        if (cf) {
            char l[300];
            while (fgets(l, sizeof l, cf)) {
                l[strcspn(l, "\r\n")] = 0;
                if (!strncmp(l, "shaders=", 8)) snprintf(shdir, sizeof shdir, "sdmc:/switch/warband/%s", l + 8);
                if (!strncmp(l, "out=", 4)) { snprintf(outdir, sizeof outdir, "sdmc:/switch/warband/trace/%s", l + 4); mkdir(outdir, 0777); }
            }
            fclose(cf);
        }
        /* launched as an .nro whose name has "flora": the changed flora shaders, shots apart (one upload, two runs) */
        if (g_argc > 0 && g_argv[0] && strstr(g_argv[0], "flora")) {
            snprintf(shdir, sizeof shdir, "sdmc:/switch/warband/dkshaders_flora");
            snprintf(outdir, sizeof outdir, "sdmc:/switch/warband/trace/play_dk_flora");
            mkdir(outdir, 0777);
        } else if (g_argc > 0 && g_argv[0] && strstr(g_argv[0], "base")) {
            snprintf(outdir, sizeof outdir, "sdmc:/switch/warband/trace/play_dk_base");
            mkdir(outdir, 0777);
        }
        fprintf(lg, "shaders from %s, shots to %s (%s)\n", shdir, outdir, g_argc > 0 && g_argv[0] ? g_argv[0] : "?");
    }
    if (!dkgl_init(nwindowGetDefault(), 1280, 720, shdir)) { fprintf(lg, "dkgl_init failed\n"); fclose(lg); return 1; }
    /* step mode (sdmc:/switch/warband/trace/step.cfg present): GPU idle + a synced log line every N records,
     * N doubling up to 65536, so a run that takes the console down still says where */
    FILE *sc = fopen("sdmc:/switch/warband/trace/step.cfg", "r");
    if (sc) {
        char l[64];
        while (fgets(l, sizeof l, sc)) {
            if (!strncmp(l, "from=", 5)) step_from = strtoul(l + 5, NULL, 10);
            if (!strncmp(l, "log=", 4)) log_from = strtoul(l + 4, NULL, 10);
        }
        fclose(sc);
        glplay_op_hook = step_hook;
        extern int dkgl_trace_flushes;
        dkgl_trace_flushes = 1;
        fprintf(lg, "step mode, GPU wait from record %lu, log from %lu\n", step_from, log_from);
        fflush(lg);
        fsync(fileno(lg));
    }
    dkgl_set_swap_interval(0);
    glplay_frame_hook = hook;
    glplay_ticks = armGetSystemTick;
    /* the layer step by step: clears + present, one triangle, then the trace */
    extern int dkgl_selftest_clear(int), dkgl_selftest_triangle(const char *, int);
    /* frame readback (copy from the swapchain image) only on request: sdmc:/switch/warband/trace/shots.cfg */
    FILE *shf = fopen("sdmc:/switch/warband/trace/shots.cfg", "r");
    glplay_shots = shf != NULL;
    if (shf) {
        /* a line "dump=FRAME:name,name,...": level 0 of those textures after that frame's shot */
        char l[512];
        extern void dkgl_debug_variant(int);
        while (fgets(l, sizeof l, shf)) {
            if (!strncmp(l, "dump=", 5)) { glplay_parse_dump(l + 5); glplay_shot_hook = dk_dump; }
            if (!strncmp(l, "stop=", 5)) stop_after = (unsigned)atoi(l + 5);     /* replay only that many frames */
            if (!strncmp(l, "variants=", 9)) { glplay_parse_variants(l + 9); glplay_variant_hook = dkgl_debug_variant; }
            if (!strncmp(l, "drawgrid=", 9)) {
                glplay_grid_frame = (unsigned)atoi(l + 9); glplay_grid_hook = dk_grid;
                grid_out = fopen("sdmc:/switch/warband/trace/play_dk/grid.txt", "w");
            }
        }
        fclose(shf);
    }
    fprintf(lg, "== stage 1: clear + present\n"); fflush(lg); fsync(fileno(lg));
    if (!dkgl_selftest_clear(60)) { fprintf(lg, "stage 1 failed\n"); fclose(lg); return 1; }
    fprintf(lg, "== stage 2: one triangle\n"); fflush(lg); fsync(fileno(lg));
    if (!dkgl_selftest_triangle(shdir, 60)) { fprintf(lg, "stage 2 failed\n"); fclose(lg); return 1; }
    /* stage 3: every texture of the trace, one upload at a time, each logged (the trace hung in uploads) */
    extern int glplay_only_textures;
    extern void (*glplay_upload_hook)(unsigned long, int, int, unsigned, int);
    fprintf(lg, "== stage 3: texture uploads only\n"); fflush(lg); fsync(fileno(lg));
    snprintf(p, sizeof p, "%s/trace.glr", dir);
    glplay_only_textures = 1;
    glplay_upload_hook = upload_hook;
    glplay_run(p, "sdmc:/switch/warband/trace/play_dk", ~0u, 1280, 720, dkgl_swap, dkgl_get_proc);
    glplay_only_textures = 0;
    glplay_upload_hook = NULL;
    fprintf(lg, "== stage 3 done: %lu uploads\n", n_uploads); fflush(lg); fsync(fileno(lg));
    if (glplay_stop) { dkgl_shutdown(); fclose(lg); return 0; }
    fprintf(lg, "== stage 4: trace\n"); fflush(lg); fsync(fileno(lg));
    /* progress marks (a synced line every 100 records: slow, for hunting hangs) only with progress.cfg;
     * exit requests are still served every frame */
    FILE *pc = fopen("sdmc:/switch/warband/trace/progress.cfg", "r");
    if (pc) { fclose(pc); if (!glplay_op_hook) glplay_op_hook = progress_hook; }
    snprintf(p, sizeof p, "%s/trace.glr", dir);
    uint64_t t0 = armGetSystemTick();
    int f = glplay_run(p, outdir, stop_after ? stop_after : ~0u, 1280, 720, dkgl_swap, dkgl_get_proc);
    fprintf(lg, "glplay: %d frames in %.1f s (deko3d)%s\n", f, armTicksToNs(armGetSystemTick() - t0) / 1e9, glplay_stop ? ", stopped by exit request" : "");
    extern void dkgl_shutdown(void);
    dkgl_shutdown();
    fflush(lg); fsync(fileno(lg));
    fclose(lg);
    return 0;
#else
    SDL_Init(SDL_INIT_VIDEO);
    /* what the game gets: desktop GL compatibility profile (SDL's Switch default is GLES), depth 24 (the game sets exactly these) */
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_COMPATIBILITY);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    win = SDL_CreateWindow("glplay", 0, 0, 1280, 720, SDL_WINDOW_OPENGL);
    SDL_GLContext c = SDL_GL_CreateContext(win);
    if (!c) fprintf(lg, "no GL context: %s\n", SDL_GetError());
    const char *(*gs)(unsigned) = SDL_GL_GetProcAddress("glGetString");
    if (gs) fprintf(lg, "GL %s / %s\n", gs(0x1F01), gs(0x1F02));
    SDL_GL_SetSwapInterval(0);
    glplay_frame_hook = hook;
    glplay_ticks = armGetSystemTick;
    FILE *mf = fopen("sdmc:/switch/warband/trace/shots.cfg", "r");      /* a line "msaa=4": MSAA 4x as the Mesa game build */
    if (mf) { char l[128]; while (fgets(l, sizeof l, mf)) if (!strncmp(l, "msaa=4", 6)) glplay_msaa = 1; fclose(mf); }
    if (glplay_msaa) fprintf(lg, "MSAA 4x\n");
    snprintf(p, sizeof p, "%s/trace.glr", dir);
    uint64_t t0 = armGetSystemTick();
    int f = glplay_run(p, "sdmc:/switch/warband/trace/play", ~0u, 1280, 720, sw, SDL_GL_GetProcAddress);
    fprintf(lg, "glplay: %d frames in %.1f s\n", f, armTicksToNs(armGetSystemTick() - t0) / 1e9);
    fclose(lg);
    SDL_Quit();
    return 0;
#endif
}
#endif
