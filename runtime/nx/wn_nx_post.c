/* Picture options of the launcher's Graphics screen, for the GL (Mesa) build:
 *   FXAA: the finished frame (the window's back buffer, where the game draws its scene) is copied into a texture
 *         and drawn back through FXAA (Timothy Lottes' fast approximate anti-aliasing, the compact form) just
 *         before the cursor and the swap: the game draws without anti-aliasing, and the edges of towns showed
 *         stair-steps on the console's 720p picture;
 *   MSAA: what the original does with antialiasing = 4 in rgl_config.txt, without a multisampled window (the
 *         Switch, like a GLX server without such visuals, gives none: the original then fails in glewInit, the port
 *         crashed): the game's window framebuffer is replaced by a 4x multisampled framebuffer object (its
 *         glBindFramebuffer(..., 0) binds that one), resolved into the window with glBlitFramebuffer before the
 *         cursor and the swap;
 *   texture smoothing: +0.5 on the game's texture LOD bias (glTexEnvf TEXTURE_LOD_BIAS, which the game sets
 *         for every texture unit), against the shimmer of fine textures (stone walls) in motion.
 * The settings come from wn_nx_setup.c (controls.txt: aa=, texsmooth=). */
#include <SDL2/SDL.h>
#include <stdio.h>
#include <stdlib.h>

int wnx_aa_mode(void) __attribute__((weak));          /* 0 off, 1 FXAA, 2 MSAA */
int wnx_tex_smooth(void) __attribute__((weak));       /* 0/1 */

/* ---------------------------------------------------------------- texture LOD bias */
void wnx_glTexEnvf(unsigned target, unsigned pname, float v) {
    static void (*real)(unsigned, unsigned, float);
    if (!real) real = (void (*)(unsigned, unsigned, float))SDL_GL_GetProcAddress("glTexEnvf");
    if (target == 0x8500 && pname == 0x8501) {      /* FILTER_CONTROL, LOD_BIAS */
        if (wnx_tex_smooth && wnx_tex_smooth()) v += 0.5f;
        extern int wnx_tf_env_bias(float) __attribute__((weak));      /* already set on this unit: dropped (wn_nx_glfilter.c) */
        if (wnx_tf_env_bias && wnx_tf_env_bias(v)) return;
    }
    if (real) real(target, pname, v);
}

/* ---------------------------------------------------------------- FXAA */
static const char *const fxaa_vs =
    "#version 120\n"
    "void main() { gl_TexCoord[0] = gl_MultiTexCoord0; gl_Position = gl_Vertex; }\n";
static const char *const fxaa_fs =
    "#version 120\n"
    "uniform sampler2D tex;\n"
    "uniform vec2 rcp;\n"
    "void main() {\n"
    "  vec2 uv = gl_TexCoord[0].xy;\n"
    "  vec3 L = vec3(0.299, 0.587, 0.114);\n"
    "  vec3 nw = texture2D(tex, uv + vec2(-1.0, -1.0) * rcp).rgb, ne = texture2D(tex, uv + vec2(1.0, -1.0) * rcp).rgb;\n"
    "  vec3 sw = texture2D(tex, uv + vec2(-1.0, 1.0) * rcp).rgb, se = texture2D(tex, uv + vec2(1.0, 1.0) * rcp).rgb;\n"
    "  vec3 m = texture2D(tex, uv).rgb;\n"
    "  float lnw = dot(nw, L), lne = dot(ne, L), lsw = dot(sw, L), lse = dot(se, L), lm = dot(m, L);\n"
    "  float lmin = min(lm, min(min(lnw, lne), min(lsw, lse))), lmax = max(lm, max(max(lnw, lne), max(lsw, lse)));\n"
    "  if (lmax - lmin < max(0.0312, lmax * 0.125)) { gl_FragColor = vec4(m, 1.0); return; }\n"
    "  vec2 dir = vec2(-((lnw + lne) - (lsw + lse)), (lnw + lsw) - (lne + lse));\n"
    "  float red = max((lnw + lne + lsw + lse) * (0.25 / 8.0), 1.0 / 128.0);\n"
    "  float rmin = 1.0 / (min(abs(dir.x), abs(dir.y)) + red);\n"
    "  dir = clamp(dir * rmin, vec2(-8.0), vec2(8.0)) * rcp;\n"
    "  vec3 a = 0.5 * (texture2D(tex, uv + dir * (1.0 / 3.0 - 0.5)).rgb + texture2D(tex, uv + dir * (2.0 / 3.0 - 0.5)).rgb);\n"
    "  vec3 b = a * 0.5 + 0.25 * (texture2D(tex, uv - dir * 0.5).rgb + texture2D(tex, uv + dir * 0.5).rgb);\n"
    "  float lb = dot(b, L);\n"
    "  gl_FragColor = vec4((lb < lmin || lb > lmax) ? a : b, 1.0);\n"
    "}\n";

#define GLF(ret, name, args) static ret (*name) args;
GLF(unsigned, CreateShader, (unsigned)) GLF(void, ShaderSource, (unsigned, int, const char *const *, const int *))
GLF(void, CompileShader, (unsigned)) GLF(unsigned, CreateProgram, (void)) GLF(void, AttachShader, (unsigned, unsigned))
GLF(void, LinkProgram, (unsigned)) GLF(void, GetProgramiv, (unsigned, unsigned, int *)) GLF(void, GetShaderiv, (unsigned, unsigned, int *))
GLF(void, GetShaderInfoLog, (unsigned, int, int *, char *)) GLF(void, UseProgram, (unsigned))
GLF(int, GetUniformLocation, (unsigned, const char *)) GLF(void, Uniform1i, (int, int)) GLF(void, Uniform2f, (int, float, float))
GLF(void, GenTextures, (int, unsigned *)) GLF(void, BindTexture, (unsigned, unsigned)) GLF(void, ActiveTexture, (unsigned))
GLF(void, TexImage2D, (unsigned, int, int, int, int, int, unsigned, unsigned, const void *))
GLF(void, TexParameteri, (unsigned, unsigned, int)) GLF(void, CopyTexSubImage2D, (unsigned, int, int, int, int, int, int, int))
GLF(void, GetIntegerv, (unsigned, int *)) GLF(void, BindFramebuffer, (unsigned, unsigned)) GLF(void, ReadBuffer, (unsigned))
GLF(void, Viewport, (int, int, int, int)) GLF(void, PushAttrib, (unsigned)) GLF(void, PopAttrib, (void))
GLF(void, Disable, (unsigned)) GLF(void, Enable, (unsigned)) GLF(void, Begin, (unsigned)) GLF(void, End, (void))
GLF(void, TexCoord2f, (float, float)) GLF(void, Vertex2f, (float, float)) GLF(void, MatrixMode, (unsigned))
GLF(void, PushMatrix, (void)) GLF(void, PopMatrix, (void)) GLF(void, LoadIdentity, (void)) GLF(void, Color4f, (float, float, float, float))
GLF(void, DepthMask, (unsigned char)) GLF(void, ColorMask, (unsigned char, unsigned char, unsigned char, unsigned char))
GLF(void, GenFramebuffers, (int, unsigned *)) GLF(void, GenRenderbuffers, (int, unsigned *)) GLF(void, BindRenderbuffer, (unsigned, unsigned))
GLF(void, RenderbufferStorageMultisample, (unsigned, int, unsigned, int, int))
GLF(void, FramebufferRenderbuffer, (unsigned, unsigned, unsigned, unsigned)) GLF(unsigned, CheckFramebufferStatus, (unsigned))
GLF(void, BlitFramebuffer, (int, int, int, int, int, int, int, int, unsigned, unsigned)) GLF(unsigned char, IsEnabled, (unsigned))
#undef GLF
static int state;       /* 0 not tried, 1 ready, -1 off (no GL functions or the shader failed) */
static unsigned prog, tex;
static int tw, th, loc_rcp;

static unsigned compile(unsigned type, const char *src) {
    unsigned s = CreateShader(type);
    ShaderSource(s, 1, &src, NULL);
    CompileShader(s);
    int ok = 0;
    GetShaderiv(s, 0x8B81, &ok);      /* COMPILE_STATUS */
    if (!ok) { char log[512] = ""; GetShaderInfoLog(s, sizeof log, NULL, log); fprintf(stderr, "[wn] FXAA shader: %s\n", log); }
    return ok ? s : 0;
}
static void init(void) {
    state = -1;
#define L(name) if (!(*(void **)&name = SDL_GL_GetProcAddress("gl" #name))) { fprintf(stderr, "[wn] FXAA: no gl" #name "\n"); return; }
    L(CreateShader) L(ShaderSource) L(CompileShader) L(CreateProgram) L(AttachShader) L(LinkProgram) L(GetProgramiv) L(GetShaderiv)
    L(GetShaderInfoLog) L(UseProgram) L(GetUniformLocation) L(Uniform1i) L(Uniform2f) L(GenTextures) L(BindTexture) L(ActiveTexture)
    L(TexImage2D) L(TexParameteri) L(CopyTexSubImage2D) L(GetIntegerv) L(BindFramebuffer) L(ReadBuffer) L(Viewport) L(PushAttrib)
    L(PopAttrib) L(Disable) L(Enable) L(Begin) L(End) L(TexCoord2f) L(Vertex2f) L(MatrixMode) L(PushMatrix) L(PopMatrix)
    L(LoadIdentity) L(Color4f) L(DepthMask) L(ColorMask) L(GenFramebuffers) L(GenRenderbuffers) L(BindRenderbuffer)
    L(RenderbufferStorageMultisample) L(FramebufferRenderbuffer) L(CheckFramebufferStatus) L(BlitFramebuffer) L(IsEnabled)
#undef L
    if (wnx_aa_mode() != 1) { state = 1; return; }      /* the shader only for FXAA */
    unsigned vs = compile(0x8B31, fxaa_vs), fs = compile(0x8B30, fxaa_fs);
    if (!vs || !fs) return;
    prog = CreateProgram();
    AttachShader(prog, vs);
    AttachShader(prog, fs);
    LinkProgram(prog);
    int ok = 0;
    GetProgramiv(prog, 0x8B82, &ok);      /* LINK_STATUS */
    if (!ok) { fprintf(stderr, "[wn] FXAA: link failed\n"); return; }
    loc_rcp = GetUniformLocation(prog, "rcp");
    UseProgram(prog);
    Uniform1i(GetUniformLocation(prog, "tex"), 0);
    UseProgram(0);
    GenTextures(1, &tex);
    state = 1;
    fprintf(stderr, "[wn] FXAA on\n");
}

/* ---------------------------------------------------------------- MSAA */
static unsigned msaa_fbo;
static int msaa_w, msaa_h;
static unsigned game_draw, game_read;       /* what the game has bound (0 = its window) */
extern void *__glewBindFramebuffer;
static void (*prev_bind)(unsigned, unsigned);
static void bind_hook(unsigned target, unsigned fb) {
    if (target == 0x8D40 || target == 0x8CA9) game_draw = fb;      /* FRAMEBUFFER, DRAW_FRAMEBUFFER */
    if (target == 0x8D40 || target == 0x8CA8) game_read = fb;      /* FRAMEBUFFER, READ_FRAMEBUFFER */
    prev_bind(target, fb ? fb : msaa_fbo);
}
static int msaa_make(int w, int h) {
    unsigned rb[2];
    GenFramebuffers(1, &msaa_fbo);
    GenRenderbuffers(2, rb);
    BindRenderbuffer(0x8D41, rb[0]);
    RenderbufferStorageMultisample(0x8D41, 4, 0x8058, w, h);         /* RGBA8 */
    BindRenderbuffer(0x8D41, rb[1]);
    RenderbufferStorageMultisample(0x8D41, 4, 0x88F0, w, h);         /* DEPTH24_STENCIL8 */
    BindRenderbuffer(0x8D41, 0);
    void (*bind)(unsigned, unsigned) = (void (*)(unsigned, unsigned))__glewBindFramebuffer;
    bind(0x8D40, msaa_fbo);
    FramebufferRenderbuffer(0x8D40, 0x8CE0, 0x8D41, rb[0]);              /* COLOR_ATTACHMENT0 */
    FramebufferRenderbuffer(0x8D40, 0x821A, 0x8D41, rb[1]);              /* DEPTH_STENCIL_ATTACHMENT */
    unsigned st = CheckFramebufferStatus(0x8D40);
    if (st != 0x8CD5) {      /* FRAMEBUFFER_COMPLETE */
        fprintf(stderr, "[wn] MSAA: framebuffer incomplete (%#x), off\n", st);
        bind(0x8D40, 0);
        msaa_fbo = 0;
        return 0;
    }
    msaa_w = w; msaa_h = h;
    /* from now on the game's window framebuffer is this one */
    prev_bind = bind;
    __glewBindFramebuffer = (void *)bind_hook;
    fprintf(stderr, "[wn] MSAA 4x on (%dx%d)\n", w, h);
    return 1;
}

/* called before the cursor is drawn and the frame is shown (wn_nx_prof.c); w x h: the window */
void wnx_post_frame(int w, int h) {
#ifdef WN_DKGL      /* the deko3d layer makes MSAA itself (dkgl_request_msaa); FXAA would need its shaders translated */
    (void)w; (void)h;
    return;
#endif
    if (!wnx_aa_mode || !wnx_aa_mode()) return;
    if (!state) init();
    if (state < 0) return;
    if (wnx_aa_mode() == 2) {
        if (!msaa_fbo) {
            static int tried;
            if (!tried++) msaa_make(w, h);      /* the first frame was drawn into the window as it is */
            return;
        }
        /* resolve into the window; the cursor is drawn there and it is shown; wnx_post_swapped binds ours again */
        unsigned char sc = IsEnabled(0x0C11);
        if (sc) Disable(0x0C11);
        prev_bind(0x8CA8, msaa_fbo);
        prev_bind(0x8CA9, 0);
        BlitFramebuffer(0, 0, msaa_w, msaa_h, 0, 0, msaa_w, msaa_h, 0x4000, 0x2600);     /* COLOR, NEAREST */
        if (sc) Enable(0x0C11);
        return;
    }
    int prev_prog = 0, prev_tex = 0, prev_active = 0, prev_draw = 0, prev_read = 0, vp[4];
    GetIntegerv(0x8B8D, &prev_prog);          /* CURRENT_PROGRAM */
    GetIntegerv(0x84E0, &prev_active);        /* ACTIVE_TEXTURE */
    GetIntegerv(0x8CA6, &prev_draw);          /* DRAW_FRAMEBUFFER_BINDING */
    GetIntegerv(0x8CAA, &prev_read);          /* READ_FRAMEBUFFER_BINDING */
    GetIntegerv(0x0BA2, vp);
    ActiveTexture(0x84C0);
    GetIntegerv(0x8069, &prev_tex);           /* TEXTURE_BINDING_2D */
    PushAttrib(0x000FFFFF);                   /* ALL_ATTRIB_BITS */
    BindFramebuffer(0x8CA9, 0);
    BindFramebuffer(0x8CA8, 0);
    ReadBuffer(0x0405);                       /* BACK */
    BindTexture(0x0DE1, tex);
    if (tw != w || th != h) {
        TexImage2D(0x0DE1, 0, 0x8058, w, h, 0, 0x1908, 0x1401, NULL);     /* RGBA8 */
        TexParameteri(0x0DE1, 0x2801, 0x2601); TexParameteri(0x0DE1, 0x2800, 0x2601);     /* LINEAR */
        TexParameteri(0x0DE1, 0x2802, 0x812F); TexParameteri(0x0DE1, 0x2803, 0x812F);     /* CLAMP_TO_EDGE */
        TexParameteri(0x0DE1, 0x813D, 0);                                                 /* MAX_LEVEL 0 */
        tw = w; th = h;
    }
    CopyTexSubImage2D(0x0DE1, 0, 0, 0, 0, 0, w, h);
    static const unsigned off[] = {0x0B71, 0x0B44, 0x0BE2, 0x0C11, 0x0B90, 0x0BC0, 0x0B50, 0x0B60};    /* depth, cull, blend, scissor, stencil, alpha, lighting, fog */
    for (unsigned i = 0; i < sizeof off / sizeof off[0]; i++) Disable(off[i]);
    Enable(0x0DE1);
    DepthMask(0);
    ColorMask(1, 1, 1, 1);
    Viewport(0, 0, w, h);
    MatrixMode(0x1702); PushMatrix(); LoadIdentity();      /* TEXTURE */
    MatrixMode(0x1701); PushMatrix(); LoadIdentity();      /* PROJECTION */
    MatrixMode(0x1700); PushMatrix(); LoadIdentity();      /* MODELVIEW */
    UseProgram(prog);
    Uniform2f(loc_rcp, 1.0f / w, 1.0f / h);
    Color4f(1, 1, 1, 1);
    Begin(0x0007);      /* QUADS */
    TexCoord2f(0, 0); Vertex2f(-1, -1);
    TexCoord2f(1, 0); Vertex2f(1, -1);
    TexCoord2f(1, 1); Vertex2f(1, 1);
    TexCoord2f(0, 1); Vertex2f(-1, 1);
    End();
    MatrixMode(0x1700); PopMatrix();
    MatrixMode(0x1701); PopMatrix();
    MatrixMode(0x1702); PopMatrix();
    PopAttrib();
    UseProgram((unsigned)prev_prog);
    BindTexture(0x0DE1, (unsigned)prev_tex);
    ActiveTexture((unsigned)prev_active);
    BindFramebuffer(0x8CA9, (unsigned)prev_draw);
    BindFramebuffer(0x8CA8, (unsigned)prev_read);
    Viewport(vp[0], vp[1], vp[2], vp[3]);
}

/* after the swap: the game's own bindings again (its window = the multisampled framebuffer) */
void wnx_post_swapped(void) {
#ifdef WN_DKGL
    return;
#endif
    if (!msaa_fbo) return;
    prev_bind(0x8CA9, game_draw ? game_draw : msaa_fbo);
    prev_bind(0x8CA8, game_read ? game_read : msaa_fbo);
}
