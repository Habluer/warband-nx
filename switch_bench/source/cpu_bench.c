// Synthetic analogues of Warband's hottest logic-thread code, portable C.
// Built for x86-64 (host, plain -O2 like the original GCC 5 build) and for A57.
//   skel:  rglSkeleton::setup_frames_dynamic + deform_mesh (anim blend, bone hierarchy, 4-weight skinning)
//   scene: rglStrategic_entity::render / Mesh_lod (indirect calls, frustum test, LOD, render-list sort)
//   ai:    Agent::* (nearest-enemy search, branchy per-agent decisions)
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "cpu_bench.h"

#define AGENTS 150
#define BONES 64
#define VERTS 1500
#define ENTITIES 20000

typedef struct { float x, y, z, w; } quat;
typedef struct { float m[3][4]; } mat34;
typedef struct { float px, py, pz, nx, ny, nz; uint8_t bi[4]; float bw[4]; } skin_vert;

static uint32_t rng = 12345;
static float frand(void) { rng = rng * 1664525u + 1013904223u; return (rng >> 8) * (1.0f / 16777216.0f); }

static quat q_nlerp(quat a, quat b, float t) {
    float d = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
    float s = d < 0 ? -1.0f : 1.0f;
    quat r = { a.x + (s * b.x - a.x) * t, a.y + (s * b.y - a.y) * t, a.z + (s * b.z - a.z) * t, a.w + (s * b.w - a.w) * t };
    float n = 1.0f / sqrtf(r.x * r.x + r.y * r.y + r.z * r.z + r.w * r.w);
    r.x *= n; r.y *= n; r.z *= n; r.w *= n;
    return r;
}

static void q_to_m(quat q, float tx, float ty, float tz, mat34 *o) {
    float xx = q.x * q.x, yy = q.y * q.y, zz = q.z * q.z, xy = q.x * q.y, xz = q.x * q.z, yz = q.y * q.z;
    float wx = q.w * q.x, wy = q.w * q.y, wz = q.w * q.z;
    o->m[0][0] = 1 - 2 * (yy + zz); o->m[0][1] = 2 * (xy - wz); o->m[0][2] = 2 * (xz + wy); o->m[0][3] = tx;
    o->m[1][0] = 2 * (xy + wz); o->m[1][1] = 1 - 2 * (xx + zz); o->m[1][2] = 2 * (yz - wx); o->m[1][3] = ty;
    o->m[2][0] = 2 * (xz - wy); o->m[2][1] = 2 * (yz + wx); o->m[2][2] = 1 - 2 * (xx + yy); o->m[2][3] = tz;
}

static void m_mul(const mat34 *a, const mat34 *b, mat34 *o) {
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 4; c++)
            o->m[r][c] = a->m[r][0] * b->m[0][c] + a->m[r][1] * b->m[1][c] + a->m[r][2] * b->m[2][c] + (c == 3 ? a->m[r][3] : 0);
}

// ---------- skel ----------
static quat key_q[2][BONES];
static float key_tr[2][BONES][3];
static int parent[BONES];
static mat34 inv_bind[BONES];
static skin_vert verts[VERTS];
static float out_verts[AGENTS][VERTS][6];
static mat34 world[AGENTS][BONES], skin[AGENTS][BONES];

static void skel_init(void) {
    for (int k = 0; k < 2; k++)
        for (int b = 0; b < BONES; b++) {
            quat q = { frand() - .5f, frand() - .5f, frand() - .5f, 1 };
            key_q[k][b] = q_nlerp(q, q, 0);
            for (int i = 0; i < 3; i++) key_tr[k][b][i] = frand() * 0.3f;
        }
    for (int b = 0; b < BONES; b++) {
        parent[b] = b == 0 ? -1 : (int)(frand() * b);
        quat q = { 0, 0, 0, 1 };
        q_to_m(q, -frand(), -frand(), -frand(), &inv_bind[b]);
    }
    for (int v = 0; v < VERTS; v++) {
        skin_vert *s = &verts[v];
        s->px = frand(); s->py = frand(); s->pz = frand(); s->nx = 0; s->ny = 1; s->nz = 0;
        float sum = 0;
        for (int i = 0; i < 4; i++) { s->bi[i] = (uint8_t)(frand() * BONES); s->bw[i] = frand(); sum += s->bw[i]; }
        for (int i = 0; i < 4; i++) s->bw[i] /= sum;
    }
}

static float skel_frame(float t) {
    for (int a = 0; a < AGENTS; a++) {
        float ta = fmodf(t + a * 0.013f, 1.0f);
        for (int b = 0; b < BONES; b++) {
            mat34 local;
            quat q = q_nlerp(key_q[0][b], key_q[1][b], ta);
            q_to_m(q, key_tr[0][b][0] + (key_tr[1][b][0] - key_tr[0][b][0]) * ta,
                   key_tr[0][b][1] + (key_tr[1][b][1] - key_tr[0][b][1]) * ta,
                   key_tr[0][b][2] + (key_tr[1][b][2] - key_tr[0][b][2]) * ta, &local);
            if (parent[b] < 0) world[a][b] = local;
            else m_mul(&world[a][parent[b]], &local, &world[a][b]);
            m_mul(&world[a][b], &inv_bind[b], &skin[a][b]);
        }
        for (int v = 0; v < VERTS; v++) {
            const skin_vert *s = &verts[v];
            float p[3] = {0}, n[3] = {0};
            for (int i = 0; i < 4; i++) {
                const mat34 *m = &skin[a][s->bi[i]];
                float w = s->bw[i];
                for (int r = 0; r < 3; r++) {
                    p[r] += w * (m->m[r][0] * s->px + m->m[r][1] * s->py + m->m[r][2] * s->pz + m->m[r][3]);
                    n[r] += w * (m->m[r][0] * s->nx + m->m[r][1] * s->ny + m->m[r][2] * s->nz);
                }
            }
            float *o = out_verts[a][v];
            o[0] = p[0]; o[1] = p[1]; o[2] = p[2]; o[3] = n[0]; o[4] = n[1]; o[5] = n[2];
        }
    }
    return out_verts[AGENTS - 1][VERTS - 1][0] + out_verts[0][0][1];
}

// ---------- scene ----------
typedef struct entity entity;
typedef int (*render_fn)(entity *, const float *cam, uint64_t *list, int n);
struct entity { float c[3], r; int lod_count; uint32_t mesh_id; render_fn fn; entity *next; };
static entity *ents;
static entity *bucket[64];
static uint64_t render_list[ENTITIES * 4];

static int lod_render(entity *e, const float *cam, uint64_t *list, int n) {
    float dx = e->c[0] - cam[0], dy = e->c[1] - cam[1], dz = e->c[2] - cam[2];
    float d2 = dx * dx + dy * dy + dz * dz;
    int lod = d2 < 400 ? 0 : d2 < 2500 ? 1 : d2 < 10000 ? 2 : 3;
    if (lod >= e->lod_count) return n;
    list[n++] = ((uint64_t)(e->mesh_id + lod) << 32) | (uint32_t)(d2 * 16);
    return n;
}

static int multi_render(entity *e, const float *cam, uint64_t *list, int n) {
    for (int i = 0; i < 3; i++) {
        n = lod_render(e, cam, list, n);
        e->mesh_id ^= 0x100;
    }
    return n;
}

static void scene_init(void) {
    ents = calloc(ENTITIES, sizeof(entity));
    // shuffled allocation order so traversal is not sequential in memory
    for (int i = 0; i < ENTITIES; i++) {
        entity *e = &ents[(i * 7919) % ENTITIES];
        for (int k = 0; k < 3; k++) e->c[k] = frand() * 200 - 100;
        e->r = 0.5f + frand() * 3;
        e->lod_count = 1 + (int)(frand() * 4);
        e->mesh_id = (uint32_t)(frand() * 4000);
        e->fn = frand() < 0.2f ? multi_render : lod_render;
        int b = (int)(frand() * 64);
        e->next = bucket[b]; bucket[b] = e;
    }
}

static int cmp_u64(const void *a, const void *b) {
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return x < y ? -1 : x > y;
}

static float scene_frame(float t) {
    float cam[3] = { sinf(t) * 50, 2, cosf(t) * 50 };
    float dir[3] = { -sinf(t), 0, -cosf(t) };
    int n = 0;
    for (int b = 0; b < 64; b++)
        for (entity *e = bucket[b]; e; e = e->next) {
            float dx = e->c[0] - cam[0], dy = e->c[1] - cam[1], dz = e->c[2] - cam[2];
            float along = dx * dir[0] + dy * dir[1] + dz * dir[2];
            if (along < -e->r) continue;                       // behind camera
            float side2 = dx * dx + dy * dy + dz * dz - along * along;
            if (side2 > (along * 0.9f + e->r) * (along * 0.9f + e->r)) continue; // outside cone
            n = e->fn(e, cam, render_list, n);
        }
    qsort(render_list, n, sizeof(uint64_t), cmp_u64);
    return (float)n + (float)(render_list[n / 2] & 0xff);
}

// ---------- ai ----------
typedef struct { float p[3], v[3], hp; int team, target, state; } agent;
static agent agents[AGENTS];

static void ai_init(void) {
    for (int i = 0; i < AGENTS; i++) {
        agent *a = &agents[i];
        for (int k = 0; k < 3; k++) { a->p[k] = frand() * 100; a->v[k] = 0; }
        a->p[1] = 0; a->hp = 100; a->team = i & 1; a->target = -1; a->state = 0;
    }
}

static float ai_frame(float dt) {
    for (int i = 0; i < AGENTS; i++) {
        agent *a = &agents[i];
        if (a->hp <= 0) continue;
        float best = 1e30f; int bi = -1;
        for (int j = 0; j < AGENTS; j++) {
            agent *o = &agents[j];
            if (o->team == a->team || o->hp <= 0) continue;
            float dx = o->p[0] - a->p[0], dz = o->p[2] - a->p[2];
            float d = dx * dx + dz * dz;
            if (o->target == i) d *= 0.7f;          // prefer whoever attacks us
            if (d < best) { best = d; bi = j; }
        }
        a->target = bi;
        if (bi < 0) { a->state = 0; continue; }
        agent *o = &agents[bi];
        float dx = o->p[0] - a->p[0], dz = o->p[2] - a->p[2];
        float d = sqrtf(dx * dx + dz * dz) + 1e-3f;
        if (d < 1.5f) {
            a->state = 2;
            if (((i * 31 + (int)(dt * 1000)) & 7) == 0) o->hp -= 1.0f;
            a->v[0] = a->v[2] = 0;
        } else {
            a->state = 1;
            a->v[0] = dx / d * 4; a->v[2] = dz / d * 4;
        }
        a->p[0] += a->v[0] * dt; a->p[2] += a->v[2] * dt;
    }
    float s = 0;
    for (int i = 0; i < AGENTS; i++) s += agents[i].p[0] + agents[i].hp;
    for (int i = 0; i < AGENTS; i++) if (agents[i].hp <= 0) agents[i].hp = 100; // respawn: keep load constant
    return s;
}

void cpu_bench_run(cpu_result *r, uint64_t (*now_ns)(void)) {
    rng = 12345;
    skel_init(); scene_init(); ai_init();
    const int frames = 60;
    float chk = 0;
    for (int w = 0; w < 5; w++) { chk += skel_frame(w * 0.1f); chk += scene_frame(w * 0.1f); chk += ai_frame(0.016f); }
    uint64_t t0 = now_ns();
    for (int f = 0; f < frames; f++) chk += skel_frame(f * 0.016f);
    uint64_t t1 = now_ns();
    for (int f = 0; f < frames; f++) chk += scene_frame(f * 0.016f);
    uint64_t t2 = now_ns();
    for (int f = 0; f < frames; f++) for (int k = 0; k < 10; k++) chk += ai_frame(0.0016f); // 10 AI sub-steps
    uint64_t t3 = now_ns();
    r->skel_ms = (t1 - t0) / 1e6 / frames;
    r->scene_ms = (t2 - t1) / 1e6 / frames;
    r->ai_ms = (t3 - t2) / 1e6 / frames;
    r->checksum = chk;
    free(ents);
    memset(bucket, 0, sizeof bucket);
}
