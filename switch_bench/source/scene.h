#pragma once
// Shared benchmark scene: 3500 small meshes x 100 triangles (~350k tris), Warband-like vertex
// format (pos3 normal3 uv2 = 32 bytes), 8 DXT1 textures 256x256 with mips.
#include <stdint.h>

#define FB_W 1280
#define FB_H 720
#define NUM_MESHES 3500
#define MESH_VERTS 52
#define MESH_TRIS 100
#define MESH_IDX (MESH_TRIS * 3)
#define NUM_TEX 8
#define TEX_SIZE 256
#define TEX_MIPS 7 // 256..4: stop at one 4x4 block per mip
#define DRAWS_PER_SHADER 50
#define BATCH 100 // meshes per draw in the batched variant

#define WARMUP_FRAMES 60
#define MEASURE_FRAMES 300

typedef struct { float pos[3], nrm[3], uv[2]; } vertex;

typedef struct {
    vertex *verts;           // NUM_MESHES * MESH_VERTS, local space
    vertex *verts_world;     // same, pre-translated (for the batched variant)
    uint16_t *idx;           // NUM_MESHES * MESH_IDX, per-mesh local indices (0..51)
    uint16_t *idx_batched;   // NUM_MESHES * MESH_IDX, indices relative to each batch of BATCH meshes
    float offset[NUM_MESHES][2];
    uint8_t *dxt;            // NUM_TEX textures, all mips, DXT1
    uint32_t dxt_mip_off[TEX_MIPS], dxt_tex_size;
} scene_data;

typedef struct {
    double cpu_ms, cpu_p95_ms, frame_ms, fps;
    unsigned draws;
    int ok;
    char info[256];
} gfx_result;

void scene_build(scene_data *s);
void scene_free(scene_data *s);
// column-major 4x4 for mesh i at time t (simulates world*view*proj per draw)
void scene_matrix(const scene_data *s, int i, float t, float out[16]);
void scene_color(int i, float out[4]);
