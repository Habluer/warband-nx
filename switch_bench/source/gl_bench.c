// Mesa (switch-mesa/nouveau) path: EGL legacy/compat context, GLSL 1.10 shaders in Warband style,
// one draw per mesh with Warband-like per-draw state (VBO/IBO bind, attrib pointers, texture, uniforms).
#include <stdio.h>
#include <string.h>
#include <switch.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <glad/glad.h>
#include "scene.h"
#include "bench.h"

#define GL_COMPRESSED_RGB_S3TC_DXT1_EXT 0x83F0

static EGLDisplay dpy;
static EGLContext ctx;
static EGLSurface surf;

static const char *vs_src =
    "uniform mat4 matWorldViewProj;\n"
    "uniform vec4 vMaterialColor;\n"
    "attribute vec3 inPosition;\n"
    "attribute vec3 inNormal;\n"
    "attribute vec2 inTexCoord;\n"
    "varying vec2 Tex;\n"
    "varying vec4 Color;\n"
    "void main()\n"
    "{\n"
    "    gl_Position = matWorldViewProj * vec4(inPosition, 1.0);\n"
    "    float l = max(dot(inNormal, vec3(0.3, 0.8, 0.5)), 0.2);\n"
    "    Color = vMaterialColor * l;\n"
    "    Tex = inTexCoord;\n"
    "}\n";

static const char *fs_fmt =
    "uniform sampler2D diffuse_texture;\n"
    "varying vec2 Tex;\n"
    "varying vec4 Color;\n"
    "void main()\n"
    "{\n"
    "    vec4 tex_col = texture2D(diffuse_texture, Tex);\n"
    "    gl_FragColor = tex_col * Color * %d.0 / 4.0;\n"
    "}\n";

static int egl_init(char *err, size_t errlen) {
    dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (!dpy || !eglInitialize(dpy, NULL, NULL)) { snprintf(err, errlen, "eglInitialize failed %#x", eglGetError()); return 0; }
    if (!eglBindAPI(EGL_OPENGL_API)) { snprintf(err, errlen, "eglBindAPI failed %#x", eglGetError()); return 0; }
    static const EGLint cfg_attr[] = {
        EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8,
        EGL_ALPHA_SIZE, 8, EGL_DEPTH_SIZE, 24, EGL_STENCIL_SIZE, 8, EGL_NONE };
    EGLConfig cfg; EGLint n = 0;
    eglChooseConfig(dpy, cfg_attr, &cfg, 1, &n);
    if (!n) { snprintf(err, errlen, "no EGL config %#x", eglGetError()); return 0; }
    surf = eglCreateWindowSurface(dpy, cfg, nwindowGetDefault(), NULL);
    if (!surf) { snprintf(err, errlen, "eglCreateWindowSurface failed %#x", eglGetError()); return 0; }
    // Warband asks SDL for a plain legacy context: no profile mask, version 2.1 -> Mesa compat path
    static const EGLint ctx_attr[] = { EGL_CONTEXT_MAJOR_VERSION_KHR, 2, EGL_CONTEXT_MINOR_VERSION_KHR, 1, EGL_NONE };
    ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, ctx_attr);
    if (!ctx) { snprintf(err, errlen, "eglCreateContext(2.1 compat) failed %#x", eglGetError()); return 0; }
    eglMakeCurrent(dpy, surf, surf, ctx);
    eglSwapInterval(dpy, 0);
    return 1;
}

static void egl_exit(void) {
    if (!dpy) return;
    eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    if (ctx) eglDestroyContext(dpy, ctx);
    if (surf) eglDestroySurface(dpy, surf);
    eglTerminate(dpy);
    eglReleaseThread();
    dpy = NULL; ctx = NULL; surf = NULL;
}

static GLuint compile(GLenum type, const char *src, char *log, size_t loglen) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    GLint ok = 0; glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) { glGetShaderInfoLog(s, (GLsizei)loglen, NULL, log); return 0; }
    return s;
}

typedef struct { GLuint prog; GLint wvp, color, tex; } program;

static int run_mode(const scene_data *sc, int batched, program *progs, GLuint *vbo, GLuint *ibo, GLuint big_vbo,
                    GLuint big_ibo, GLuint *tex, gfx_result *r) {
    double cpu[MEASURE_FRAMES];
    uint64_t t_frames0 = 0;
    unsigned draws = batched ? NUM_MESHES / BATCH : NUM_MESHES;
    for (int f = 0; f < WARMUP_FRAMES + MEASURE_FRAMES; f++) {
        if (f == WARMUP_FRAMES) t_frames0 = armGetSystemTick();
        uint64_t t0 = armGetSystemTick();
        float t = f / 60.0f;
        glViewport(0, 0, FB_W, FB_H);
        glClearColor(0.1f, 0.15f, 0.2f, 1);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LEQUAL);
        glEnableVertexAttribArray(0); glEnableVertexAttribArray(1); glEnableVertexAttribArray(2);
        if (batched) {
            glBindBuffer(GL_ARRAY_BUFFER, big_vbo);
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, big_ibo);
        }
        for (unsigned d = 0; d < draws; d++) {
            if (d % DRAWS_PER_SHADER == 0 || (batched && d == 0)) {
                program *p = &progs[(d / DRAWS_PER_SHADER) & 3];
                glUseProgram(p->prog);
                glUniform1i(p->tex, 0);
            }
            program *p = &progs[(d / DRAWS_PER_SHADER) & 3];
            float m[16], c[4];
            if (batched) {
                static const float ident[16] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
                memcpy(m, ident, sizeof m);
                // batch d covers meshes d*BATCH..: vertices are pre-translated, offset into the big VBO
                glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(vertex), (void *)(uintptr_t)(d * BATCH * MESH_VERTS * sizeof(vertex)));
                glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(vertex), (void *)(uintptr_t)(d * BATCH * MESH_VERTS * sizeof(vertex) + 12));
                glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(vertex), (void *)(uintptr_t)(d * BATCH * MESH_VERTS * sizeof(vertex) + 24));
            } else {
                scene_matrix(sc, d, t, m);
                glBindBuffer(GL_ARRAY_BUFFER, vbo[d]);
                glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo[d]);
                glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(vertex), (void *)0);
                glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(vertex), (void *)12);
                glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(vertex), (void *)24);
            }
            scene_color(d, c);
            glBindTexture(GL_TEXTURE_2D, tex[d % NUM_TEX]);
            glUniformMatrix4fv(p->wvp, 1, GL_FALSE, m);
            glUniform4fv(p->color, 1, c);
            if (batched)
                glDrawElements(GL_TRIANGLES, BATCH * MESH_IDX, GL_UNSIGNED_SHORT, (void *)(uintptr_t)(d * BATCH * MESH_IDX * sizeof(uint16_t)));
            else
                glDrawElements(GL_TRIANGLES, MESH_IDX, GL_UNSIGNED_SHORT, 0);
        }
        uint64_t t1 = armGetSystemTick();
        eglSwapBuffers(dpy, surf);
        if (f >= WARMUP_FRAMES) cpu[f - WARMUP_FRAMES] = armTicksToNs(t1 - t0) / 1e6;
    }
    glFinish();
    uint64_t t_end = armGetSystemTick();
    bench_stats(cpu, MEASURE_FRAMES, &r->cpu_ms, &r->cpu_p95_ms);
    r->frame_ms = armTicksToNs(t_end - t_frames0) / 1e6 / MEASURE_FRAMES;
    r->fps = 1000.0 / r->frame_ms;
    r->draws = draws;
    r->ok = 1;
    bench_log("gl: mode %d done: %u draws, cpu %.2f ms (p95 %.2f), frame %.2f ms", batched, draws, r->cpu_ms, r->cpu_p95_ms, r->frame_ms);
    return 1;
}

void gl_bench_run(const scene_data *sc, gfx_result *per_mesh, gfx_result *batched) {
    memset(per_mesh, 0, sizeof *per_mesh); memset(batched, 0, sizeof *batched);
    char err[256] = "";
    bench_log("gl: egl init");
    if (!egl_init(err, sizeof err) || !gladLoadGLLoader((GLADloadproc)eglGetProcAddress)) {
        snprintf(per_mesh->info, sizeof per_mesh->info, "init failed: %s", err[0] ? err : "gladLoadGL");
        egl_exit();
        return;
    }
    bench_log("gl: context ok, probing");
    // legacy fixed-function entry point Warband calls once
    void (*pTexEnvf)(GLenum, GLenum, GLfloat) = (void *)eglGetProcAddress("glTexEnvf");
    if (pTexEnvf) pTexEnvf(0x2300 /*GL_TEXTURE_ENV*/, 0x2200 /*GL_TEXTURE_ENV_MODE*/, (GLfloat)0x2100 /*GL_MODULATE*/);
    GLenum texenv_err = glGetError();
    const char *ext = (const char *)glGetString(GL_EXTENSIONS);
    int s3tc = 0;
    if (ext) s3tc = strstr(ext, "GL_EXT_texture_compression_s3tc") != NULL;
    else if (glad_glGetStringi) {
        GLint n = 0; glGetIntegerv(GL_NUM_EXTENSIONS, &n);
        for (GLint i = 0; i < n; i++)
            if (!strcmp((const char *)glGetStringi(GL_EXTENSIONS, i), "GL_EXT_texture_compression_s3tc")) s3tc = 1;
    }
    snprintf(per_mesh->info, sizeof per_mesh->info, "GL %s | GLSL %s | glTexEnvf %s err=%#x | S3TC %s",
             glGetString(GL_VERSION), glGetString(GL_SHADING_LANGUAGE_VERSION), pTexEnvf ? "found" : "MISSING",
             texenv_err, s3tc ? "yes" : "NO");
    strcpy(batched->info, per_mesh->info);

    bench_log("gl: %s", per_mesh->info);
    char log[512] = "";
    program progs[4];
    GLuint vs = compile(GL_VERTEX_SHADER, vs_src, log, sizeof log);
    for (int i = 0; i < 4 && vs; i++) {
        char fs_src[512]; snprintf(fs_src, sizeof fs_src, fs_fmt, i + 1);
        GLuint fs = compile(GL_FRAGMENT_SHADER, fs_src, log, sizeof log);
        if (!fs) { vs = 0; break; }
        GLuint p = glCreateProgram();
        glAttachShader(p, vs); glAttachShader(p, fs);
        glBindAttribLocation(p, 0, "inPosition");
        glBindAttribLocation(p, 1, "inNormal");
        glBindAttribLocation(p, 2, "inTexCoord");
        glLinkProgram(p);
        GLint ok = 0; glGetProgramiv(p, GL_LINK_STATUS, &ok);
        if (!ok) { glGetProgramInfoLog(p, sizeof log, NULL, log); vs = 0; break; }
        progs[i].prog = p;
        progs[i].wvp = glGetUniformLocation(p, "matWorldViewProj");
        progs[i].color = glGetUniformLocation(p, "vMaterialColor");
        progs[i].tex = glGetUniformLocation(p, "diffuse_texture");
    }
    if (!vs) {
        snprintf(per_mesh->info + strlen(per_mesh->info), sizeof per_mesh->info - strlen(per_mesh->info), " | SHADER ERROR: %.120s", log);
        egl_exit();
        return;
    }

    bench_log("gl: shaders %s", vs ? "ok" : "FAILED");
    static GLuint vbo[NUM_MESHES], ibo[NUM_MESHES];
    GLuint big_vbo, big_ibo, tex[NUM_TEX];
    glGenBuffers(NUM_MESHES, vbo); glGenBuffers(NUM_MESHES, ibo);
    for (int i = 0; i < NUM_MESHES; i++) {
        glBindBuffer(GL_ARRAY_BUFFER, vbo[i]);
        glBufferData(GL_ARRAY_BUFFER, sizeof(vertex) * MESH_VERTS, &sc->verts[i * MESH_VERTS], GL_STATIC_DRAW);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo[i]);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(uint16_t) * MESH_IDX, &sc->idx[i * MESH_IDX], GL_STATIC_DRAW);
    }
    glGenBuffers(1, &big_vbo); glGenBuffers(1, &big_ibo);
    glBindBuffer(GL_ARRAY_BUFFER, big_vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(vertex) * MESH_VERTS * NUM_MESHES, sc->verts_world, GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, big_ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(uint16_t) * MESH_IDX * NUM_MESHES, sc->idx_batched, GL_STATIC_DRAW);

    glGenTextures(NUM_TEX, tex);
    glActiveTexture(GL_TEXTURE0);
    for (int t = 0; t < NUM_TEX; t++) {
        glBindTexture(GL_TEXTURE_2D, tex[t]);
        for (int mip = 0, sz = TEX_SIZE; mip < TEX_MIPS; mip++, sz /= 2) {
            int b = sz < 4 ? 1 : sz / 4;
            glCompressedTexImage2D(GL_TEXTURE_2D, mip, GL_COMPRESSED_RGB_S3TC_DXT1_EXT, sz, sz, 0, b * b * 8,
                                   sc->dxt + (size_t)t * sc->dxt_tex_size + sc->dxt_mip_off[mip]);
        }
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, TEX_MIPS - 1);
    }
    GLenum e = glGetError();
    if (e) snprintf(per_mesh->info + strlen(per_mesh->info), sizeof per_mesh->info - strlen(per_mesh->info), " | setup glError %#x", e);

    bench_log("gl: buffers+textures uploaded, glError %#x", e);
    run_mode(sc, 0, progs, vbo, ibo, big_vbo, big_ibo, tex, per_mesh);
    bench_log("gl: per-mesh done %.2f ms cpu", per_mesh->cpu_ms);
    run_mode(sc, 1, progs, vbo, ibo, big_vbo, big_ibo, tex, batched);

    bench_log("gl: batched done, teardown");
    glDeleteTextures(NUM_TEX, tex);
    glDeleteBuffers(NUM_MESHES, vbo); glDeleteBuffers(NUM_MESHES, ibo);
    glDeleteBuffers(1, &big_vbo); glDeleteBuffers(1, &big_ibo);
    for (int i = 0; i < 4; i++) glDeleteProgram(progs[i].prog);
    egl_exit();
    bench_log("gl: egl terminated");
}
