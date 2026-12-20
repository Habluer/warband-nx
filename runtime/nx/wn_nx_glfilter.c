/* GL calls that change nothing are not passed to the driver. A battle frame of the trace makes ~15000 GL calls,
 * 71% of them set what is already set (tools/gltrace/glredund.py): the same uniform values (Uniform4fv 99%,
 * Uniform1i/1f 99%), EnableVertexAttribArray of enabled arrays (99%), UseProgram of the current program (90%). Mesa
 * does work for each (validation, dirty flags that make the next draw re-emit state), and the render thread is
 * bound by Mesa (19-28 ms of a frame). Here those are dropped:
 *   uniforms: per program and location, the last value (bytes up to 64, else a hash) - forgotten when the program
 *             is linked again or deleted;
 *   UseProgram: the current program; Enable/DisableVertexAttribArray: per array.
 * The game reaches these through the GLEW function pointers: wnx_glfilter_install() puts the filters in front of
 * whatever they point to. Anything else that changes this state must go through the same pointers or restore it
 * (the FXAA / MSAA / cursor drawing in wn_nx_post.c / wn_nx_input.c restore the program they found). */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef void (*u1f_t)(int, float);
typedef void (*u1i_t)(int, int);
typedef void (*uv_t)(int, int, const void *);
typedef void (*um_t)(int, int, unsigned char, const void *);
typedef void (*u_t)(unsigned);
static u1f_t r_Uniform1f;
static u1i_t r_Uniform1i;
static uv_t r_Uniform1iv, r_Uniform4fv;
static um_t r_UniformMatrix4fv;
static u_t r_UseProgram, r_LinkProgram, r_DeleteProgram, r_EnableVAA, r_DisableVAA;

static unsigned cur_prog;
static int prog_known;
static uint8_t vaa[32];     /* 0 unknown, 1 disabled, 2 enabled */
static unsigned long passed, dropped;

/* the uniform values: open addressing on (program, location) */
#define UN 16384     /* a power of two */
typedef struct { unsigned prog; int loc, len; uint8_t v[64]; } uent;
static uent ut[UN];
/* same_uniform: 1 = the same as last time (drop the call); records the value.
 * (program, location) -> the last value passed, in a direct-mapped cache with a mixed hash: one slot per key, a
 * key that maps to a taken slot replaces it (that key's next call then passes once more). O(1) per call: the console
 * profile of 12-10 had the old probing table at 19% of the render thread (its hash program * k ^ location * k
 * clustered; every miss walked long runs of taken and dead slots). A call is dropped only when its value equals the
 * last one passed for that program and location, as before. */
/* values longer than 64 bytes (arrays: bone matrices, ~280 bytes on average; 87% of them repeat in a battle) in a
 * table of their own with a copy each, compared exactly: hashing them byte by byte (FNV) was most of the 18% */
#define BN 1024
typedef struct { unsigned prog; int loc, len, cap; uint8_t *v; } bent;
static bent bt[BN];
static int same_uniform(int loc, const void *v, int len) {
    if (loc < 0 || !prog_known) return 0;
    uint64_t x = ((uint64_t)cur_prog << 32 | (uint32_t)loc) * 0x9E3779B97F4A7C15ull;
    if (len > 64) {
        bent *b = &bt[(unsigned)(x >> 40) & (BN - 1)];
        if (b->len == len && b->prog == cur_prog && b->loc == loc && !memcmp(b->v, v, (size_t)len)) return 1;
        if (b->cap < len) {
            uint8_t *n = realloc(b->v, (size_t)len);
            if (!n) { b->len = 0; return 0; }
            b->v = n; b->cap = len;
        }
        b->prog = cur_prog; b->loc = loc; b->len = len;
        memcpy(b->v, v, (size_t)len);
        return 0;
    }
    uent *e = &ut[(unsigned)(x >> 40) & (UN - 1)];
    if (e->len == len && e->prog == cur_prog && e->loc == loc && !memcmp(e->v, v, (size_t)len)) return 1;
    e->prog = cur_prog; e->loc = loc; e->len = len;
    memcpy(e->v, v, (size_t)len);
    return 0;
}
static void forget_program(unsigned p) {
    for (unsigned i = 0; i < UN; i++) if (ut[i].len && ut[i].prog == p) ut[i].len = -1;     /* -1: a dead slot, never matches */
    for (unsigned i = 0; i < BN; i++) if (bt[i].len && bt[i].prog == p) bt[i].len = -1;
}

static void f_Uniform1f(int l, float v) { if (same_uniform(l, &v, 4)) { dropped++; return; } passed++; r_Uniform1f(l, v); }
static void f_Uniform1i(int l, int v) { if (same_uniform(l, &v, 4) ) { dropped++; return; } passed++; r_Uniform1i(l, v); }
static void f_Uniform1iv(int l, int n, const void *v) { if (n > 0 && same_uniform(l, v, n * 4)) { dropped++; return; } passed++; r_Uniform1iv(l, n, v); }
static void f_Uniform4fv(int l, int n, const void *v) { if (n > 0 && same_uniform(l, v, n * 16)) { dropped++; return; } passed++; r_Uniform4fv(l, n, v); }
static void f_UniformMatrix4fv(int l, int n, unsigned char t, const void *v) {
    if (n > 0 && !t && same_uniform(l, v, n * 64)) { dropped++; return; }
    passed++; r_UniformMatrix4fv(l, n, t, v);
}
static void f_UseProgram(unsigned p) {
    if (prog_known && p == cur_prog) { dropped++; return; }
    passed++; cur_prog = p; prog_known = 1; r_UseProgram(p);
}
static void f_LinkProgram(unsigned p) { forget_program(p); r_LinkProgram(p); }
static void f_DeleteProgram(unsigned p) { forget_program(p); if (p == cur_prog) prog_known = 0; r_DeleteProgram(p); }
static void f_EnableVAA(unsigned i) { if (i < 32 && vaa[i] == 2) { dropped++; return; } if (i < 32) vaa[i] = 2; passed++; r_EnableVAA(i); }
static void f_DisableVAA(unsigned i) { if (i < 32 && vaa[i] == 1) { dropped++; return; } if (i < 32) vaa[i] = 1; passed++; r_DisableVAA(i); }

/* ---------------------------------------------------------------- texture parameters
 * TexParameteri/f of the bound texture with the value it already has (99% of 640 a frame) and TexEnvf of the LOD
 * bias already set (100% of 141): the game sets every parameter of every texture it binds. wn_nx_gl.c (the game's
 * glBindTexture, glDeleteTextures, glTexParameteri/f) and wn_nx_post.c (glTexEnvf) ask here; the texture unit comes
 * from glActiveTexture (a GLEW pointer). */
static unsigned unit;               /* 0..31 */
static unsigned bound[32];          /* the texture bound to each unit's TEXTURE_2D */
#define TN 8192
typedef struct { unsigned name, pname; uint32_t v; uint8_t used; } tent;
static tent tt[TN];
static float env_bias[32];
static uint8_t env_known[32];
static unsigned long tex_passed, tex_dropped;
static void (*r_ActiveTexture)(unsigned);
static void f_ActiveTexture(unsigned u) { unit = (u - 0x84C0u) & 31u; r_ActiveTexture(u); }
void wnx_glfilter_track_unit(unsigned u) { unit = (u - 0x84C0u) & 31u; }     /* the replayer's own wrapper */
void wnx_tf_bind(unsigned target, unsigned name) { if (target == 0x0DE1) bound[unit] = name; }
void wnx_tf_delete(int n, const unsigned *names) {
    for (int k = 0; k < n; k++)
        for (unsigned i = 0; i < TN; i++) if (tt[i].used && tt[i].name == names[k]) tt[i].used = 2;     /* 2: dead, never matches */
}
/* 1: the bound texture already has this value (drop the call); records it */
int wnx_tf_param(unsigned target, unsigned pname, uint32_t v) {
    unsigned name = bound[unit];
    if (target != 0x0DE1 || !name) return 0;
    unsigned h0 = name * 2654435761u ^ pname * 40503u;
    for (unsigned k = 0; k < TN; k++) {
        tent *e = &tt[(h0 + k) % TN];
        if (e->used && (e->used == 2 || e->name != name || e->pname != pname)) continue;
        if (e->used && e->v == v) { tex_dropped++; return 1; }
        e->name = name; e->pname = pname; e->v = v; e->used = 1;
        tex_passed++;
        return 0;
    }
    return 0;
}
/* the LOD bias of the active unit (TexEnvf FILTER_CONTROL / TEXTURE_LOD_BIAS) */
int wnx_tf_env_bias(float v) {
    if (env_known[unit] && env_bias[unit] == v) { tex_dropped++; return 1; }
    env_known[unit] = 1; env_bias[unit] = v;
    tex_passed++;
    return 0;
}

/* drawing of our own that changed the program behind the filter: the next UseProgram goes through */
void wnx_glfilter_forget_program(void) { prog_known = 0; }

void wnx_glfilter_stats(unsigned long *pass, unsigned long *drop) { *pass = passed + tex_passed; *drop = dropped + tex_dropped; }

#ifndef WN_GLFILTER_NO_GLEW     /* the replayer (tools/gltrace/glplay.c) has no GLEW */
/* the GLEW pointers (wn_nx_gl.c on the Switch, libGLEW on Linux test builds) */
extern void *__glewActiveTexture, *__glewUniform1f, *__glewUniform1i, *__glewUniform1iv, *__glewUniform4fv, *__glewUniformMatrix4fv,
    *__glewUseProgram, *__glewLinkProgram, *__glewDeleteProgram, *__glewEnableVertexAttribArray, *__glewDisableVertexAttribArray;
void wnx_glfilter_install(void) {
    static int done;
    if (done || getenv("WN_NO_GLFILTER")) return;
    done = 1;
#define W(name, var, type) r_##name = (type)var; var = (void *)f_##name;
#ifndef WN_DKGL      /* the deko3d layer compares every uniform write with its own copy (uni_write): no second filter */
    W(Uniform1f, __glewUniform1f, u1f_t) W(Uniform1i, __glewUniform1i, u1i_t) W(Uniform1iv, __glewUniform1iv, uv_t)
    W(Uniform4fv, __glewUniform4fv, uv_t) W(UniformMatrix4fv, __glewUniformMatrix4fv, um_t)
#endif
    W(UseProgram, __glewUseProgram, u_t)
    W(LinkProgram, __glewLinkProgram, u_t) W(DeleteProgram, __glewDeleteProgram, u_t)
    W(EnableVAA, __glewEnableVertexAttribArray, u_t) W(DisableVAA, __glewDisableVertexAttribArray, u_t)
    W(ActiveTexture, __glewActiveTexture, u_t)
#undef W
    fprintf(stderr, "[wn] GL filter: calls that change nothing are dropped\n");
}
#endif

/* tools/gltrace/glplay.c (GLPLAY_FILTER=1): the same filters in front of the replayer's function pointers */
void wnx_glfilter_wrap(void **Uniform1f, void **Uniform1i, void **Uniform1iv, void **Uniform4fv, void **UniformMatrix4fv,
                       void **UseProgram, void **LinkProgram, void **DeleteProgram, void **EnableVAA, void **DisableVAA) {
#define W(name, var, type) r_##name = (type)*var; *var = (void *)f_##name;
    W(Uniform1f, Uniform1f, u1f_t) W(Uniform1i, Uniform1i, u1i_t) W(Uniform1iv, Uniform1iv, uv_t) W(Uniform4fv, Uniform4fv, uv_t)
    W(UniformMatrix4fv, UniformMatrix4fv, um_t) W(UseProgram, UseProgram, u_t) W(LinkProgram, LinkProgram, u_t)
    W(DeleteProgram, DeleteProgram, u_t) W(EnableVAA, EnableVAA, u_t) W(DisableVAA, DisableVAA, u_t)
#undef W
}
