#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "scene.h"

static uint32_t rng = 777;
static float frand(void) { rng = rng * 1664525u + 1013904223u; return (rng >> 8) * (1.0f / 16777216.0f); }

#define GRID_X 70
#define GRID_Y 50

void scene_build(scene_data *s) {
    s->verts = malloc(sizeof(vertex) * NUM_MESHES * MESH_VERTS);
    s->verts_world = malloc(sizeof(vertex) * NUM_MESHES * MESH_VERTS);
    s->idx = malloc(sizeof(uint16_t) * NUM_MESHES * MESH_IDX);
    s->idx_batched = malloc(sizeof(uint16_t) * NUM_MESHES * MESH_IDX);
    const float cw = 2.0f / GRID_X, ch = 2.0f / GRID_Y;
    for (int m = 0; m < NUM_MESHES; m++) {
        s->offset[m][0] = -1 + cw * (m % GRID_X + 0.5f);
        s->offset[m][1] = -1 + ch * (m / GRID_X + 0.5f);
        for (int v = 0; v < MESH_VERTS; v++) {
            vertex *o = &s->verts[m * MESH_VERTS + v];
            float a = frand() * 6.2832f, r = 0.2f + frand() * 0.8f;
            o->pos[0] = cosf(a) * r * 0.5f; o->pos[1] = sinf(a) * r * 0.5f; o->pos[2] = frand() - 0.5f;
            float n0 = frand() - .5f, n1 = frand() - .5f, n2 = 0.5f, l = 1.0f / sqrtf(n0 * n0 + n1 * n1 + n2 * n2);
            o->nrm[0] = n0 * l; o->nrm[1] = n1 * l; o->nrm[2] = n2 * l;
            o->uv[0] = frand(); o->uv[1] = frand();
            vertex *w = &s->verts_world[m * MESH_VERTS + v];
            *w = *o;
            w->pos[0] = o->pos[0] * cw * 1.6f + s->offset[m][0];
            w->pos[1] = o->pos[1] * ch * 1.6f + s->offset[m][1];
            w->pos[2] = o->pos[2] * 0.5f;
        }
        for (int i = 0; i < MESH_IDX; i++) {
            uint16_t l = (uint16_t)(frand() * MESH_VERTS);
            if (l >= MESH_VERTS) l = MESH_VERTS - 1;
            s->idx[m * MESH_IDX + i] = l;
            s->idx_batched[m * MESH_IDX + i] = (uint16_t)((m % BATCH) * MESH_VERTS + l);
        }
    }
    // DXT1: per 4x4 block: color0, color1 (RGB565), 32 bits of 2-bit indices
    s->dxt_tex_size = 0;
    for (int mip = 0, sz = TEX_SIZE; mip < TEX_MIPS; mip++, sz /= 2) {
        int b = sz < 4 ? 1 : sz / 4;
        s->dxt_mip_off[mip] = s->dxt_tex_size;
        s->dxt_tex_size += b * b * 8;
    }
    s->dxt = malloc((size_t)s->dxt_tex_size * NUM_TEX);
    for (int t = 0; t < NUM_TEX; t++)
        for (int mip = 0, sz = TEX_SIZE; mip < TEX_MIPS; mip++, sz /= 2) {
            int b = sz < 4 ? 1 : sz / 4;
            uint8_t *p = s->dxt + (size_t)t * s->dxt_tex_size + s->dxt_mip_off[mip];
            for (int by = 0; by < b; by++)
                for (int bx = 0; bx < b; bx++, p += 8) {
                    uint16_t c0 = (uint16_t)(((t * 5 + bx) & 31) << 11 | ((by * 3) & 63) << 5 | ((t * 7) & 31));
                    uint16_t c1 = (uint16_t)(c0 ^ 0x7bef);
                    if (c0 <= c1) { uint16_t x = c0; c0 = c1; c1 = x; if (c0 == c1) c0++; }
                    p[0] = c0 & 0xff; p[1] = c0 >> 8; p[2] = c1 & 0xff; p[3] = c1 >> 8;
                    uint32_t bits = ((bx ^ by) & 1) ? 0x1B1B1B1Bu : 0xE4E4E4E4u;
                    memcpy(p + 4, &bits, 4);
                }
        }
}

void scene_free(scene_data *s) {
    free(s->verts); free(s->verts_world); free(s->idx); free(s->idx_batched); free(s->dxt);
}

void scene_matrix(const scene_data *s, int i, float t, float o[16]) {
    const float sx = 2.0f / GRID_X * 1.6f, sy = 2.0f / GRID_Y * 1.6f;
    float a = t * 0.5f + i * 0.01f, c = cosf(a), sn = sinf(a);
    memset(o, 0, 16 * sizeof(float));
    o[0] = c * sx;  o[1] = sn * sy;
    o[4] = -sn * sx; o[5] = c * sy;
    o[10] = 0.5f;
    o[12] = s->offset[i][0]; o[13] = s->offset[i][1]; o[14] = 0.5f; o[15] = 1;
}

void scene_color(int i, float o[4]) {
    o[0] = 0.6f + 0.4f * ((i * 37) % 11) / 10.0f;
    o[1] = 0.6f + 0.4f * ((i * 17) % 7) / 6.0f;
    o[2] = 0.6f + 0.4f * ((i * 13) % 5) / 4.0f;
    o[3] = 1;
}
