/* xlate.c: host check of the deko3d shader translation (tools/dk/glsl2dk.py) without the console.
 * GLPLAY_XLATE=<dkshaders dir> glplay <trace> <outdir>: the replay runs on host GL, but every program is built
 * from the translated GLSL 4.50 sources (<dir>/glsl/<key>.vert/.frag) instead of the game's GLSL 1.10, and its
 * uniforms live in one std140 block laid out as programs.bin says, filled exactly as the deko3d layer
 * (runtime/nx/dkgl/wn_dkgl.c) fills it: same locations, same type conversions, same clipping. Frames that
 * differ from the reference with this but not without it point at the translation or the uniform layout. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef unsigned GLenum, GLuint;
typedef int GLint, GLsizei;
typedef float GLfloat;
typedef unsigned char GLboolean;
typedef long GLsizeiptr;

static void *(*base)(const char *);
#define R(ret, name, params) static ret(*r_##name) params;
R(void, ShaderSource, (GLuint, GLsizei, const char *const *, const GLint *))
R(void, AttachShader, (GLuint, GLuint))
R(GLuint, CreateShader, (GLenum))
R(void, CompileShader, (GLuint))
R(GLuint, CreateProgram, (void))
R(void, LinkProgram, (GLuint))
R(void, UseProgram, (GLuint))
R(GLint, GetUniformLocation, (GLuint, const char *))
R(void, Uniform1i, (GLint, GLint))
R(void, DrawElements, (GLenum, GLsizei, GLenum, const void *))
R(void, DrawArrays, (GLenum, GLint, GLsizei))
R(void, GenBuffers, (GLsizei, GLuint *))
R(void, BindBuffer, (GLenum, GLuint))
R(void, BufferData, (GLenum, GLsizeiptr, const void *, GLenum))
R(void, BindBufferBase, (GLenum, GLuint, GLuint))
R(void, GetShaderiv, (GLuint, GLenum, GLint *))
R(void, GetShaderInfoLog, (GLuint, GLsizei, GLsizei *, char *))
R(void, GetProgramiv, (GLuint, GLenum, GLint *))
R(void, GetProgramInfoLog, (GLuint, GLsizei, GLsizei *, char *))
R(void, GetIntegerv, (GLenum, GLint *))

static const char *dir;
#define MAXO 65536
static char *src[MAXO];                 /* shader sources as the layer sees them (concatenated) */
static GLuint att[MAXO][4];             /* attached shaders per program */
static int natt[MAXO];

typedef struct { char name[48]; uint32_t off, type, count; } uni_t;
typedef struct { uint64_t key; uint32_t ubo_size, nuni, nsmp; uni_t *uni; char (*smp)[48]; } pentry;
static pentry *pt;
static int npt;
typedef struct { int linked; GLuint real; pentry *e; uint8_t *shadow; uint32_t size; int unit[16]; GLint real_smp_loc[16];
                 GLuint var[48]; int nvar; } prog;      /* var: debug variants (XLATE_VARIANTS) */
static prog P[MAXO];
static GLuint cur, ubo;

static uint64_t fnv(const char *s) { uint64_t h = 0xcbf29ce484222325ull; for (; *s; s++) { h ^= (uint8_t)*s; h *= 0x100000001b3ull; } return h; }

static void load_table(void) {
    char p[600];
    snprintf(p, sizeof p, "%s/programs.bin", dir);
    FILE *f = fopen(p, "rb");
    if (!f) { fprintf(stderr, "xlate: no %s\n", p); exit(1); }
    uint32_t n;
    if (fread(&n, 4, 1, f) != 1) exit(1);
    pt = calloc(n, sizeof *pt);
    for (uint32_t i = 0; i < n; i++) {
        pentry *e = &pt[i];
        if (fread(&e->key, 8, 1, f) != 1 || fread(&e->ubo_size, 4, 1, f) != 1 || fread(&e->nuni, 4, 1, f) != 1 || fread(&e->nsmp, 4, 1, f) != 1) exit(1);
        e->uni = calloc(e->nuni + 1, sizeof *e->uni);
        e->smp = calloc(e->nsmp + 1, 48);
        for (uint32_t k = 0; k < e->nuni; k++) {
            uint8_t rec[60];
            if (fread(rec, 60, 1, f) != 1) exit(1);
            memcpy(e->uni[k].name, rec, 48); memcpy(&e->uni[k].off, rec + 48, 4); memcpy(&e->uni[k].type, rec + 52, 4); memcpy(&e->uni[k].count, rec + 56, 4);
        }
        for (uint32_t k = 0; k < e->nsmp; k++) {
            uint8_t rec[52];
            if (fread(rec, 52, 1, f) != 1) exit(1);
            memcpy(e->smp[k], rec, 48);
        }
    }
    npt = (int)n;
    fclose(f);
}

static char *slurp(const char *p) {
    FILE *f = fopen(p, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    char *b = malloc((size_t)n + 1);
    if (fread(b, 1, (size_t)n, f) != (size_t)n) n = 0;
    b[n] = 0;
    fclose(f);
    return b;
}
static GLuint compile(GLenum type, const char *s, const char *what) {
    GLuint sh = r_CreateShader(type);
    r_ShaderSource(sh, 1, &s, NULL);
    r_CompileShader(sh);
    GLint ok = 0;
    r_GetShaderiv(sh, 0x8B81, &ok);
    if (!ok) { char log[2000]; r_GetShaderInfoLog(sh, sizeof log, NULL, log); fprintf(stderr, "xlate: %s: %s\n", what, log); }
    return sh;
}

static void x_ShaderSource(GLuint s, GLsizei n, const char *const *str, const GLint *len) {
    r_ShaderSource(s, n, str, len);
    if (s >= MAXO) return;
    size_t tot = 0;
    for (GLsizei i = 0; i < n; i++) tot += len && len[i] >= 0 ? (size_t)len[i] : strlen(str[i]);
    free(src[s]);
    src[s] = malloc(tot + 1);
    size_t o = 0;
    for (GLsizei i = 0; i < n; i++) { size_t l = len && len[i] >= 0 ? (size_t)len[i] : strlen(str[i]); memcpy(src[s] + o, str[i], l); o += l; }
    src[s][o] = 0;
}
static void x_AttachShader(GLuint p, GLuint s) { r_AttachShader(p, s); if (p < MAXO && natt[p] < 4) att[p][natt[p]++] = s; }
static void x_LinkProgram(GLuint p) {
    r_LinkProgram(p);
    if (p >= MAXO || natt[p] < 2) return;
    /* the layer's key: vertex source first (the game attaches vertex, then fragment) */
    const char *vs = NULL, *fs = NULL;
    for (int i = 0; i < natt[p]; i++) {
        GLuint s = att[p][i];
        if (!src[s]) continue;
        if (strstr(src[s], "gl_Position")) vs = src[s]; else fs = src[s];
    }
    if (!vs || !fs) return;
    uint64_t key = fnv(vs) ^ (fnv(fs) * 31);
    prog *g = &P[p];
    g->linked = 0;
    for (int i = 0; i < npt; i++) {
        if (pt[i].key != key) continue;
        char a[600], b[600];
        snprintf(a, sizeof a, "%s/glsl/%016llx.vert", dir, (unsigned long long)key);
        snprintf(b, sizeof b, "%s/glsl/%016llx.frag", dir, (unsigned long long)key);
        char *v = slurp(a), *f = slurp(b);
        if (!v || !f) { fprintf(stderr, "xlate: no translated sources for %016llx\n", (unsigned long long)key); return; }
        GLuint x = r_CreateProgram();
        r_AttachShader(x, compile(0x8B31, v, a));
        r_AttachShader(x, compile(0x8B30, f, b));
        r_LinkProgram(x);
        GLint ok = 0;
        r_GetProgramiv(x, 0x8B82, &ok);
        if (!ok) { char log[2000]; r_GetProgramInfoLog(x, sizeof log, NULL, log); fprintf(stderr, "xlate: link %016llx: %s\n", (unsigned long long)key, log); return; }
        free(v); free(f);
        g->real = x; g->e = &pt[i];
        g->size = (pt[i].ubo_size + 255) & ~255u;
        free(g->shadow);
        g->shadow = calloc(1, g->size + 16);
        memset(g->unit, 0, sizeof g->unit);
        for (uint32_t k = 0; k < pt[i].nsmp && k < 16; k++) g->real_smp_loc[k] = r_GetUniformLocation(x, pt[i].smp[k]);
        g->nvar = 0;
        const char *vd = getenv("XLATE_VARIANTS");     /* tools/dk/variants.py output: <dir>/glsl/<key>.vN.frag */
        for (int vn = 1; vd && vn <= 48; vn++) {
            char c[600];
            snprintf(c, sizeof c, "%s/glsl/%016llx.v%d.frag", vd, (unsigned long long)key, vn);
            char *vf = slurp(c), *vv = slurp(a);
            if (!vf || !vv) { free(vf); free(vv); break; }
            GLuint y = r_CreateProgram();
            r_AttachShader(y, compile(0x8B31, vv, a));
            r_AttachShader(y, compile(0x8B30, vf, c));
            r_LinkProgram(y);
            GLint vok = 0;
            r_GetProgramiv(y, 0x8B82, &vok);
            if (!vok) { char log[2000]; r_GetProgramInfoLog(y, sizeof log, NULL, log); fprintf(stderr, "xlate: variant %s: %s\n", c, log); }
            else if (vn == 1) fprintf(stderr, "xlate: variants for %016llx\n", (unsigned long long)key);
            g->var[vn - 1] = y; g->nvar = vn;
            free(vf); free(vv);
        }
        g->linked = 1;
        static int nlinked;
        if (++nlinked % 20 == 1) fprintf(stderr, "xlate: %d programs from the translation so far\n", nlinked);
        return;
    }
    fprintf(stderr, "xlate: program %u: no translated program (key %016llx)\n", p, (unsigned long long)key);
}
static void x_UseProgram(GLuint p) { cur = p; r_UseProgram(p < MAXO && P[p].linked ? P[p].real : p); }
static GLint x_GetUniformLocation(GLuint p, const char *name) {
    if (p >= MAXO || !P[p].linked) return -1;
    pentry *e = P[p].e;
    for (uint32_t i = 0; i < e->nuni; i++) if (!strcmp(e->uni[i].name, name)) return (GLint)i;
    for (uint32_t i = 0; i < e->nsmp; i++) if (!strcmp(e->smp[i], name)) return 1000 + (GLint)i;
    return -1;
}
/* the layer's uniform writes (wn_dkgl.c uni_write and the Uniform* functions) */
static prog *cp(void) { return cur < MAXO && P[cur].linked ? &P[cur] : NULL; }
static void uni_write(prog *g, GLint loc, const void *data, uint32_t bytes) {
    uni_t *u = &g->e->uni[loc];
    if (u->off + bytes > g->size) bytes = g->size - u->off;
    memcpy(g->shadow + u->off, data, bytes);
}
static void x_Uniform1f(GLint loc, GLfloat v) {
    prog *g = cp();
    if (!g || loc < 0 || loc >= (GLint)g->e->nuni) return;
    if (g->e->uni[loc].type == 6) { int32_t i = (int32_t)v; uni_write(g, loc, &i, 4); } else uni_write(g, loc, &v, 4);
}
static void x_Uniform1i(GLint loc, GLint v) {
    prog *g = cp();
    if (!g || loc < 0) return;
    if (loc >= 1000) { if (loc - 1000 < (GLint)g->e->nsmp && loc - 1000 < 16) g->unit[loc - 1000] = v; return; }
    if (loc >= (GLint)g->e->nuni) return;
    if (g->e->uni[loc].type == 6) uni_write(g, loc, &v, 4); else { float f = (float)v; uni_write(g, loc, &f, 4); }
}
static void x_Uniform1iv(GLint loc, GLsizei n, const GLint *v) { for (GLsizei i = 0; i < n; i++) x_Uniform1i(loc + i, v[i]); }
static void x_Uniform4fv(GLint loc, GLsizei n, const GLfloat *v) {
    prog *g = cp();
    if (!g || loc < 0 || loc >= (GLint)g->e->nuni) return;
    uni_t *u = &g->e->uni[loc];
    uint32_t cnt = (uint32_t)n < u->count ? (uint32_t)n : u->count;
    if (u->type == 4 || u->count > 1) uni_write(g, loc, v, cnt * 16);
    else uni_write(g, loc, v, u->type == 3 ? 12 : u->type == 2 ? 8 : 4);
}
static void x_UniformMatrix4fv(GLint loc, GLsizei n, GLboolean tr, const GLfloat *v) {
    prog *g = cp();
    if (!g || loc < 0 || loc >= (GLint)g->e->nuni) return;
    uint32_t cnt = (uint32_t)n < g->e->uni[loc].count ? (uint32_t)n : g->e->uni[loc].count;
    if (!tr) { uni_write(g, loc, v, cnt * 64); return; }
    float *t = malloc(cnt * 64);
    for (uint32_t k = 0; k < cnt; k++)
        for (int r = 0; r < 4; r++) for (int c = 0; c < 4; c++) t[k * 16 + c * 4 + r] = v[k * 16 + r * 4 + c];
    uni_write(g, loc, t, cnt * 64);
    free(t);
}
static unsigned long xdraws, odraws;
static int xvar;
void xlate_variant(int v) { xvar = v; }
static void before_draw(void) {
    prog *g = cp();
    if (!g) { if (++odraws % 100000 == 1) fprintf(stderr, "xlate: %lu draws with an untranslated program\n", odraws); return; }
    if (++xdraws % 100000 == 1) fprintf(stderr, "xlate: %lu draws with translated programs\n", xdraws);
    GLint prev = 0;
    r_GetIntegerv(0x8A28, &prev);       /* UNIFORM_BUFFER_BINDING */
    if (!ubo) r_GenBuffers(1, &ubo);
    r_BindBuffer(0x8A11, ubo);
    r_BufferData(0x8A11, g->size ? g->size : 256, g->shadow, 0x88E8);
    r_BindBufferBase(0x8A11, 0, ubo);
    r_BindBuffer(0x8A11, (GLuint)prev);
    GLuint use = xvar > 0 && xvar <= g->nvar ? g->var[xvar - 1] : g->real;
    r_UseProgram(use);
    for (uint32_t k = 0; k < g->e->nsmp && k < 16; k++) {
        GLint loc = use == g->real ? g->real_smp_loc[k] : r_GetUniformLocation(use, g->e->smp[k]);
        if (loc >= 0) r_Uniform1i(loc, g->unit[k] & 15);
    }
}
/* XLATE_PROBE=first,count,x,y[,x,y...]: for draws first..first+count-1 (counted from the start of the trace),
 * which of them changed the given pixels of the bound framebuffer (GL coordinates, origin bottom left) */
static void (*r_ReadPixels)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *);
static unsigned long ndraw, pfirst, pcount;
static int npx, px[16][2];
static uint8_t last[16][4];
static void probe_after(void) {
    if (!npx || ndraw < pfirst || ndraw >= pfirst + pcount) return;
    for (int k = 0; k < npx; k++) {
        uint8_t c[4];
        r_ReadPixels(px[k][0], px[k][1], 1, 1, 0x1908, 0x1401, c);
        if (memcmp(c, last[k], 3)) {
            fprintf(stderr, "xlate: draw %lu (frame draw %lu, program %u key %016llx) wrote pixel %d,%d: %d %d %d\n", ndraw, ndraw - pfirst, cur,
                    cur < MAXO && P[cur].linked ? (unsigned long long)P[cur].e->key : 0ull, px[k][0], px[k][1], c[0], c[1], c[2]);
            memcpy(last[k], c, 4);
        }
    }
}
static void x_DrawElements(GLenum m, GLsizei c, GLenum t, const void *i) { before_draw(); r_DrawElements(m, c, t, i); probe_after(); ndraw++; }
static void x_DrawArrays(GLenum m, GLint f, GLsizei c) { before_draw(); r_DrawArrays(m, f, c); probe_after(); ndraw++; }

void *xlate_getproc(const char *name) {
#define W(n) if (!strcmp(name, "gl" #n)) return (void *)x_##n;
    W(ShaderSource) W(AttachShader) W(LinkProgram) W(UseProgram) W(GetUniformLocation) W(Uniform1f) W(Uniform1i)
    W(Uniform1iv) W(Uniform4fv) W(UniformMatrix4fv) W(DrawElements) W(DrawArrays)
    return base(name);
}
void xlate_init(const char *d, void *(*getproc)(const char *)) {
    dir = d; base = getproc;
#define L(n) r_##n = base("gl" #n); if (!r_##n) fprintf(stderr, "xlate: no gl" #n "\n");
    L(ShaderSource) L(AttachShader) L(CreateShader) L(CompileShader) L(CreateProgram) L(LinkProgram) L(UseProgram)
    L(GetUniformLocation) L(Uniform1i) L(DrawElements) L(DrawArrays) L(GenBuffers) L(BindBuffer) L(BufferData)
    L(BindBufferBase) L(GetShaderiv) L(GetShaderInfoLog) L(GetProgramiv) L(GetProgramInfoLog) L(GetIntegerv)
    load_table();
    r_ReadPixels = base("glReadPixels");
    const char *pr = getenv("XLATE_PROBE");
    if (pr) {
        long v[34]; int n = 0;
        for (const char *q = pr; *q && n < 34;) { v[n++] = strtol(q, (char **)&q, 10); if (*q == ',') q++; else break; }
        pfirst = (unsigned long)v[0]; pcount = (unsigned long)v[1];
        for (int k = 2; k + 1 < n && npx < 16; k += 2) { px[npx][0] = (int)v[k]; px[npx][1] = (int)v[k + 1]; npx++; }
    }
}
