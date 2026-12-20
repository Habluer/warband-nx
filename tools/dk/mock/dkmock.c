/* dkmock.c: deko3d for the host, as a hazard checker for the GL layer (runtime/nx/dkgl/wn_dkgl.c).
 *
 * Nothing is drawn. Memory blocks are host memory with made-up GPU addresses; every command list remembers
 * what it reads (buffer ranges, descriptor slots and the images behind them, command memory) and stays "in
 * flight" from recording until a fence after it is waited for (or the queue is idle). Reported:
 *   - a descriptor rewritten while a list in flight uses that slot (the GPU would see the new contents);
 *   - layer memory freed (span_free, reported through dkmock_free) while a list in flight reads it;
 *   - a read outside any live allocation of the layer (use after free, past the end of a buffer);
 *   - indexed draws reading indices past their buffer, vertex indices past the vertex buffer extents;
 *   - command memory handed to the command buffer while a list in flight still holds commands in it;
 *   - API limits (push constant sizes, uniform buffer sizes, descriptor ids, fences never submitted).
 * Each kind of report is printed the first few times, all are counted (dkmock_report at the end). */
#include <deko3d.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "dkmock.h"

typedef struct { uint64_t a, n; } range;
typedef struct { range *r; int n, cap; } rangev;
static void rv_add(rangev *v, uint64_t a, uint64_t n) {
    if (!n) return;
    if (v->n && v->r[v->n - 1].a == a && v->r[v->n - 1].n == n) return;
    if (v->n == v->cap) { v->cap = v->cap ? 2 * v->cap : 256; v->r = realloc(v->r, sizeof(range) * (size_t)v->cap); }
    v->r[v->n++] = (range){a, n};
}
static int overlaps(uint64_t a, uint64_t n, uint64_t b, uint64_t m) { return a < b + m && b < a + n; }

/* ---------------------------------------------------------------- reports */
enum { R_DESC_IMG, R_DESC_SMP, R_FREE_INFLIGHT, R_NOT_LIVE, R_IDX_OOB, R_VTX_OOB, R_CMDMEM, R_PUSH, R_UBO, R_DESC_ID,
       R_DESC_UNINIT, R_FENCE, R_ACQUIRE, R_COPY_RECT, R_GPFIFO, R_N };
static const char *rname[R_N] = {"image descriptor rewritten while in use", "sampler descriptor rewritten while in use",
    "memory freed while in use", "read outside live memory", "index read past the buffer", "vertex index past the buffer",
    "command memory reused while in use", "push constants out of range", "uniform buffer size", "descriptor id out of range",
    "descriptor used before it was written", "fence waited before its list was submitted", "swapchain image acquired twice", "copy outside the mip level", "too many GPU list entries in flight"};
static unsigned long rcount[R_N];
static unsigned long draw_no;
static void report(int k, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
#include <stdarg.h>
static void report(int k, const char *fmt, ...) {
    if (rcount[k]++ >= 8) return;
    va_list ap;
    va_start(ap, fmt);
    fprintf(stderr, "[dkmock] %s (draw %lu): ", rname[k], draw_no);
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
    va_end(ap);
}
int dkmock_report(void) {
    int bad = 0;
    for (int k = 0; k < R_N; k++) {
        if (!rcount[k]) continue;
        fprintf(stderr, "[dkmock] %-48s %lu\n", rname[k], rcount[k]);
        bad = 1;
    }
    if (!bad) fprintf(stderr, "[dkmock] no hazards (%lu draws)\n", draw_no);
    return bad;
}

/* ---------------------------------------------------------------- memory blocks and the layer's allocations */
struct tag_DkMemBlock { uint8_t *cpu; uint64_t gpu, size; int managed; };
static struct tag_DkMemBlock **blocks;
static int nblocks;
static uint64_t next_gpu = 0x100000000ull;
static rangev live;                  /* allocations of the layer (dkmock_alloc), unordered */
static struct tag_DkMemBlock *block_of(uint64_t a) {
    for (int i = 0; i < nblocks; i++) if (blocks[i] && a >= blocks[i]->gpu && a < blocks[i]->gpu + blocks[i]->size) return blocks[i];
    return NULL;
}
static struct tag_DkMemBlock *block_of_cpu(const void *p) {
    for (int i = 0; i < nblocks; i++)
        if (blocks[i] && (const uint8_t *)p >= blocks[i]->cpu && (const uint8_t *)p < blocks[i]->cpu + blocks[i]->size) return blocks[i];
    return NULL;
}
void dkmock_alloc(uint64_t gpu, uint64_t size) {
    struct tag_DkMemBlock *b = block_of(gpu);
    if (b) b->managed = 1;
    rv_add(&live, gpu, size);
}

/* ---------------------------------------------------------------- command lists in flight */
#define MAXD 8192
typedef struct {
    rangev reads;
    rangev cmdmem;
    uint8_t img[MAXD], smp[MAXD];
    int used, submitted;
    uint64_t id;
    unsigned entries;       /* gpfifo entries: one per command run between splits (full barriers, chunk changes) */
} list_t;
#define MAXL 64
static list_t L[MAXL];
static list_t *rec;                     /* the list being recorded */
static uint64_t next_list = 1;          /* id of the list being recorded */
static uint64_t done_upto;              /* lists with id <= done_upto are complete */
static list_t *new_list(void) {
    for (int i = 0; i < MAXL; i++) if (!L[i].used) {
        list_t *l = &L[i];
        l->used = 1; l->submitted = 0; l->id = next_list; l->entries = 1;
        l->reads.n = 0; l->cmdmem.n = 0;
        memset(l->img, 0, sizeof l->img); memset(l->smp, 0, sizeof l->smp);
        return l;
    }
    fprintf(stderr, "[dkmock] more than %d command lists in flight\n", MAXL);
    exit(2);
}
static void complete_upto(uint64_t id) {
    if (id > done_upto) done_upto = id;
    for (int i = 0; i < MAXL; i++) if (L[i].used && L[i].submitted && L[i].id <= done_upto) L[i].used = 0;
}
static int range_in_live(uint64_t a, uint64_t n) {
    struct tag_DkMemBlock *b = block_of(a);
    if (!b || a + n > b->gpu + b->size) return 0;
    if (!b->managed) return 1;
    for (int i = 0; i < live.n; i++) if (a >= live.r[i].a && a + n <= live.r[i].a + live.r[i].n) return 1;
    return 0;
}
static void read_range(uint64_t a, uint64_t n, const char *what) {
    if (!n) return;
    if (!range_in_live(a, n)) report(R_NOT_LIVE, "%s %#llx+%llu", what, (unsigned long long)a, (unsigned long long)n);
    rv_add(&rec->reads, a, n);
}
void dkmock_free(uint64_t gpu, uint64_t size) {
    for (int i = 0; i < MAXL; i++) {
        if (!L[i].used) continue;
        for (int k = 0; k < L[i].reads.n; k++)
            if (overlaps(gpu, size, L[i].reads.r[k].a, L[i].reads.r[k].n)) {
                report(R_FREE_INFLIGHT, "%#llx+%llu, read by list %llu (%s)", (unsigned long long)gpu, (unsigned long long)size,
                       (unsigned long long)L[i].id, L[i].submitted ? "submitted" : "recording");
                goto next;
            }
    next:;
    }
    for (int i = 0; i < live.n; i++)
        if (live.r[i].a == gpu && live.r[i].n == size) { live.r[i] = live.r[--live.n]; return; }
    fprintf(stderr, "[dkmock] free of %#llx+%llu: not an allocation\n", (unsigned long long)gpu, (unsigned long long)size);
}

/* ---------------------------------------------------------------- device, memory */
struct tag_DkDevice { int x; };
DkDevice dkDeviceCreate(DkDeviceMaker const *m) { (void)m; return calloc(1, sizeof(struct tag_DkDevice)); }
void dkDeviceDestroy(DkDevice d) { free(d); }
DkMemBlock dkMemBlockCreate(DkMemBlockMaker const *m) {
    static uint64_t total;
    total += m->size;
    if (total > (1ull << 30) && !(total - m->size > (1ull << 30)))     /* the console's GPU memory is ~3 GB shared */
        fprintf(stderr, "[dkmock] more than 1 GB of memory blocks (draw %lu): the layer keeps growing\n", draw_no);
    struct tag_DkMemBlock *b = calloc(1, sizeof *b);
    b->size = m->size;
    b->cpu = aligned_alloc(0x1000, (m->size + 0xfff) & ~0xfffull);
    memset(b->cpu, 0xcd, b->size);
    b->gpu = next_gpu;
    next_gpu += (m->size + 0xffffff) & ~0xffffffull;
    blocks = realloc(blocks, sizeof *blocks * (size_t)(nblocks + 1));
    blocks[nblocks++] = b;
    return b;
}
void dkMemBlockDestroy(DkMemBlock b) {
    for (int i = 0; i < nblocks; i++) if (blocks[i] == b) blocks[i] = NULL;
    free(b->cpu); free(b);
}
void *dkMemBlockGetCpuAddr(DkMemBlock b) { return b->cpu; }
DkGpuAddr dkMemBlockGetGpuAddr(DkMemBlock b) { return b->gpu; }

/* ---------------------------------------------------------------- images */
typedef struct { DkImageFormat fmt; uint32_t w, h, levels; uint64_t size; } layout_t;
typedef struct { layout_t l; DkMemBlock mb; uint32_t off; } image_t;
_Static_assert(sizeof(layout_t) <= sizeof(DkImageLayout), "layout");
_Static_assert(sizeof(image_t) <= sizeof(DkImage), "image");
static uint64_t fmt_bytes(DkImageFormat f, uint32_t w, uint32_t h) {
    uint32_t bw = (w + 3) / 4, bh = (h + 3) / 4;
    switch (f) {
    case DkImageFormat_RGB_BC1: case DkImageFormat_RGBA_BC1: return (uint64_t)bw * bh * 8;
    case DkImageFormat_RGBA_BC2: case DkImageFormat_RGBA_BC3: return (uint64_t)bw * bh * 16;
    case DkImageFormat_R8_Unorm: return (uint64_t)w * h;
    case DkImageFormat_R16_Unorm: return (uint64_t)w * h * 2;
    default: return (uint64_t)w * h * 4;
    }
}
void dkImageLayoutInitialize(DkImageLayout *o, DkImageLayoutMaker const *m) {
    layout_t *l = (layout_t *)o;
    l->fmt = m->format; l->w = m->dimensions[0]; l->h = m->dimensions[1] ? m->dimensions[1] : 1;
    l->levels = m->mipLevels ? m->mipLevels : 1;
    l->size = 0;
    /* deko3d takes msMode only for the multisampled types (dk_image.cpp): with type 2D the image is 1x, silently */
    if (m->msMode != DkMsMode_1x && m->type != DkImageType_2DMS && m->type != DkImageType_2DMSArray)
        fprintf(stderr, "[dkmock] image layout: msMode %d with a type that is not multisampled (deko3d makes it 1x)\n", (int)m->msMode);
    for (uint32_t k = 0; k < l->levels; k++) {
        uint32_t w = l->w >> k, h = l->h >> k;
        l->size += (fmt_bytes(l->fmt, w ? w : 1, h ? h : 1) + 0x1ff) & ~0x1ffull;
    }
}
uint64_t dkImageLayoutGetSize(DkImageLayout const *o) { return ((const layout_t *)o)->size; }
uint32_t dkImageLayoutGetAlignment(DkImageLayout const *o) { (void)o; return 0x200; }
void dkImageInitialize(DkImage *o, DkImageLayout const *l, DkMemBlock mb, uint32_t off) {
    image_t *i = (image_t *)o;
    i->l = *(const layout_t *)l; i->mb = mb; i->off = off;
    if ((uint64_t)off + i->l.size > mb->size) fprintf(stderr, "[dkmock] image past its memory block\n");
}
DkGpuAddr dkImageGetGpuAddr(DkImage const *o) { const image_t *i = (const image_t *)o; return i->mb->gpu + i->off; }
/* the mock keeps image data linear: level after level, each padded to 0x200 (as dkImageLayoutInitialize sizes them) */
static uint8_t *level_ptr(const image_t *i, uint32_t level) {
    uint64_t off = 0;
    for (uint32_t k = 0; k < level && k < i->l.levels; k++) {
        uint32_t w = i->l.w >> k, h = i->l.h >> k;
        off += (fmt_bytes(i->l.fmt, w ? w : 1, h ? h : 1) + 0x1ff) & ~0x1ffull;
    }
    return i->mb->cpu + i->off + off;
}
static void image_range(const DkImageView *v, uint64_t *a, uint64_t *n) {
    const image_t *i = (const image_t *)v->pImage;
    *a = i->mb->gpu + i->off; *n = i->l.size;
}

/* descriptors: the layer writes them into its descriptor memory; the sets bound tell which slot is which */
typedef struct { int written; uint64_t a, n; } slot_t;
static slot_t img_slot[MAXD];
static int smp_written[MAXD];
static uint64_t img_set, smp_set;
static uint32_t img_set_n, smp_set_n;
static int slot_of(const void *p, uint64_t set, uint32_t n) {
    struct tag_DkMemBlock *b = block_of_cpu(p);
    if (!b) return -1;
    uint64_t g = b->gpu + (uint64_t)((const uint8_t *)p - b->cpu);
    if (g < set || g >= set + (uint64_t)n * 32) return -1;
    return (int)((g - set) / 32);
}
void dkImageDescriptorInitialize(DkImageDescriptor *o, DkImageView const *v, bool ls, bool dms) {
    (void)ls; (void)dms;
    int s = slot_of(o, img_set, img_set_n);
    if (s < 0) return;
    for (int i = 0; i < MAXL; i++)
        if (L[i].used && L[i].img[s]) { report(R_DESC_IMG, "slot %d, list %llu %s", s, (unsigned long long)L[i].id, L[i].submitted ? "submitted" : "recording"); break; }
    img_slot[s].written = 1;
    image_range(v, &img_slot[s].a, &img_slot[s].n);
}
void dkSamplerDescriptorInitialize(DkSamplerDescriptor *o, DkSampler const *smp) {
    (void)smp;
    int s = slot_of(o, smp_set, smp_set_n);
    if (s < 0) return;
    for (int i = 0; i < MAXL; i++)
        if (L[i].used && L[i].smp[s]) { report(R_DESC_SMP, "slot %d, list %llu %s", s, (unsigned long long)L[i].id, L[i].submitted ? "submitted" : "recording"); break; }
    smp_written[s] = 1;
}

/* ---------------------------------------------------------------- queue, fences, swapchain */
struct tag_DkQueue { int x; };
DkQueue dkQueueCreate(DkQueueMaker const *m) { (void)m; return calloc(1, sizeof(struct tag_DkQueue)); }
void dkQueueDestroy(DkQueue q) { free(q); }
static uint64_t last_submitted;
void dkQueueSubmitCommands(DkQueue q, DkCmdList cl) {
    (void)q;
    list_t *l = (list_t *)cl;
    l->submitted = 1;
    last_submitted = l->id;
    /* the channel's gpfifo ring (libnx: 0x800 entries) must hold every entry the GPU has not run yet; the layer
     * waits for frames, so count the entries of the lists in flight */
    unsigned inflight = 0;
    for (int i = 0; i < MAXL; i++) if (L[i].used && L[i].submitted) inflight += L[i].entries;
    if (inflight > 1024) report(R_GPFIFO, "%u entries in flight", inflight);
}
void dkQueueFlush(DkQueue q) { (void)q; }
void dkQueueWaitIdle(DkQueue q) { (void)q; complete_upto(last_submitted); }
bool dkQueueIsInErrorState(DkQueue q) { (void)q; return false; }
typedef struct { uint64_t list; } fence_t;
void dkCmdBufSignalFence(DkCmdBuf c, DkFence *f, bool flush) { (void)c; (void)flush; ((fence_t *)f)->list = rec->id; }
DkResult dkFenceWait(DkFence *f, int64_t t) {
    (void)t;
    uint64_t id = ((fence_t *)f)->list;
    if (id > last_submitted) { report(R_FENCE, "fence of list %llu", (unsigned long long)id); return DkResult_Timeout; }
    complete_upto(id);
    return DkResult_Success;
}
struct tag_DkSwapchain { int n, next, held; DkImage const *img[8]; };
DkSwapchain dkSwapchainCreate(DkSwapchainMaker const *m) {
    struct tag_DkSwapchain *s = calloc(1, sizeof *s);
    s->n = (int)m->numImages; s->held = -1;
    for (int i = 0; i < s->n; i++) s->img[i] = m->pImages[i];
    return s;
}
void dkSwapchainDestroy(DkSwapchain s) { free(s); }
void dkSwapchainSetSwapInterval(DkSwapchain s, uint32_t n) { (void)s; (void)n; }
int dkQueueAcquireImage(DkQueue q, DkSwapchain s) {
    (void)q;
    if (s->held >= 0) report(R_ACQUIRE, "slot %d still held", s->held);
    s->held = s->next;
    s->next = (s->next + 1) % s->n;
    return s->held;
}
/* acquire_ahead (wn_dkgl.c): asked for on another thread; the image is free at once here */
void dkSwapchainAcquireImage(DkSwapchain s, int *slot, DkFence *f) {
    *slot = dkQueueAcquireImage(NULL, s);
    ((fence_t *)f)->list = 0;
}
void dkQueueWaitFence(DkQueue q, DkFence *f) { (void)q; (void)f; }
void dkQueuePresentImage(DkQueue q, DkSwapchain s, int slot) { (void)q; (void)slot; s->held = -1; }
void dkShaderInitialize(DkShader *o, DkShaderMaker const *m) { (void)o; (void)m; }

/* ---------------------------------------------------------------- command buffer */
struct tag_DkCmdBuf { DkCmdBufMaker m; DkMemBlock mb; uint32_t off, end, start; };
static struct {
    uint64_t idx_addr; uint32_t idx_size;
    DkBufExtents vb[16]; DkVtxBufferState vs[16]; DkVtxAttribState at[32]; int nat, nvs, nvb;
} cur;
DkCmdBuf dkCmdBufCreate(DkCmdBufMaker const *m) {
    struct tag_DkCmdBuf *c = calloc(1, sizeof *c);
    c->m = *m;
    rec = new_list();
    return c;
}
void dkCmdBufDestroy(DkCmdBuf c) { free(c); }
void dkCmdBufAddMemory(DkCmdBuf c, DkMemBlock mb, uint32_t off, uint32_t size) {
    uint64_t a = mb->gpu + off;
    for (int i = 0; i < MAXL; i++) {
        if (!L[i].used) continue;
        for (int k = 0; k < L[i].cmdmem.n; k++)
            if (overlaps(a, size, L[i].cmdmem.r[k].a, L[i].cmdmem.r[k].n)) {
                report(R_CMDMEM, "%#llx+%u holds commands of list %llu (%s)", (unsigned long long)a, size, (unsigned long long)L[i].id,
                       L[i].submitted ? "submitted" : "recording");
                goto next;
            }
    next:;
    }
    c->mb = mb; c->off = off; c->end = off + size; c->start = off;
    if (rec) rec->entries++;
}
/* command memory use: about what deko3d writes (method headers + data) */
#include <pthread.h>
/* commands recorded from more than one thread: the layer is not thread-safe */
static void thread_check(void) {
    static pthread_t first;
    static int have;
    static unsigned long others;
    pthread_t me = pthread_self();
    if (!have) { first = me; have = 1; return; }
    if (!pthread_equal(me, first) && others++ < 20) fprintf(stderr, "[dkmock] commands from a second thread (draw %lu)\n", draw_no);
}
static void cmdmem(DkCmdBuf c, uint32_t bytes) {
    thread_check();
    bytes = (bytes + 3) & ~3u;
    if (!c->mb || c->off + bytes > c->end) {
        c->m.cbAddMem(c->m.userData, c, bytes);
        if (!c->mb || c->off + bytes > c->end) { fprintf(stderr, "[dkmock] add-memory callback gave no room\n"); exit(2); }
    }
    rv_add(&rec->cmdmem, c->mb->gpu + c->off, bytes);
    c->off += bytes;
}
/* rewinds to the start of the last chunk added: the next commands overwrite it unless memory is added first */
void dkCmdBufClear(DkCmdBuf c) { c->off = c->start; }
DkCmdList dkCmdBufFinishList(DkCmdBuf c) {
    cmdmem(c, 16);
    list_t *l = rec;
    next_list++;
    rec = new_list();
    return (DkCmdList)l;
}
void dkCmdBufBarrier(DkCmdBuf c, DkBarrier m, uint32_t f) { (void)f; if (m == DkBarrier_Full) rec->entries += 2; cmdmem(c, 16); }
void dkCmdBufBindBlendStates(DkCmdBuf c, uint32_t first, DkBlendState const s[], uint32_t n) { (void)first; (void)s; cmdmem(c, 16 * n); }
void dkCmdBufBindColorState(DkCmdBuf c, DkColorState const *s) { (void)s; cmdmem(c, 32); }
void dkCmdBufBindDepthStencilState(DkCmdBuf c, DkDepthStencilState const *s) { (void)s; cmdmem(c, 32); }
void dkCmdBufBindRasterizerState(DkCmdBuf c, DkRasterizerState const *s) { (void)s; cmdmem(c, 32); }
void dkCmdBufBindIdxBuffer(DkCmdBuf c, DkIdxFormat f, DkGpuAddr a) {
    cur.idx_addr = a; cur.idx_size = f == DkIdxFormat_Uint32 ? 4 : f == DkIdxFormat_Uint8 ? 1 : 2;
    cmdmem(c, 16);
}
void dkCmdBufBindImageDescriptorSet(DkCmdBuf c, DkGpuAddr a, uint32_t n) { img_set = a; img_set_n = n; cmdmem(c, 16); }
void dkCmdBufBindSamplerDescriptorSet(DkCmdBuf c, DkGpuAddr a, uint32_t n) { smp_set = a; smp_set_n = n; cmdmem(c, 16); }
void dkCmdBufBindRenderTargets(DkCmdBuf c, DkImageView const *const ct[], uint32_t n, DkImageView const *dt) {
    uint64_t a, s;
    for (uint32_t i = 0; i < n; i++) { image_range(ct[i], &a, &s); read_range(a, s, "render target"); }
    if (dt) { image_range(dt, &a, &s); read_range(a, s, "depth target"); }
    cmdmem(c, 64);
}
void dkCmdBufBindMultisampleState(DkCmdBuf c, DkMultisampleState const *s) { (void)s; cmdmem(c, 32); }
void dkMultisampleStateSetLocations(DkMultisampleState *m, DkSampleLocation const *l, uint32_t n) { (void)m; (void)l; (void)n; }
void dkCmdBufResolveImage(DkCmdBuf c, DkImageView const *s, DkImageView const *d) {
    uint64_t a, n;
    image_range(s, &a, &n); read_range(a, n, "resolve source");
    image_range(d, &a, &n); read_range(a, n, "resolve target");
    cmdmem(c, 64);
}
void dkCmdBufBindShaders(DkCmdBuf c, uint32_t mask, DkShader const *const sh[], uint32_t n) { (void)mask; (void)sh; cmdmem(c, 32 * n); }
void dkCmdBufBindTextures(DkCmdBuf c, DkStage stage, uint32_t first, DkResHandle const h[], uint32_t n) {
    (void)stage; (void)first;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t im = h[i] & 0xfffff, sm = h[i] >> 20;
        if (im >= img_set_n || sm >= smp_set_n) { report(R_DESC_ID, "handle %#x", h[i]); continue; }
        if (!img_slot[im].written || !smp_written[sm]) report(R_DESC_UNINIT, "image %u sampler %u", im, sm);
        rec->img[im] = 1; rec->smp[sm] = 1;
        if (img_slot[im].written) read_range(img_slot[im].a, img_slot[im].n, "texture");
    }
    cmdmem(c, 8 + 4 * n);
}
void dkCmdBufBindUniformBuffers(DkCmdBuf c, DkStage stage, uint32_t first, DkBufExtents const b[], uint32_t n) {
    (void)stage; (void)first;
    for (uint32_t i = 0; i < n; i++) {
        if (b[i].size % DK_UNIFORM_BUF_ALIGNMENT || b[i].size > DK_UNIFORM_BUF_MAX_SIZE) report(R_UBO, "size %u", b[i].size);
        read_range(b[i].addr, b[i].size, "uniform buffer");
    }
    cmdmem(c, 16 * n);
}
void dkCmdBufPushConstants(DkCmdBuf c, DkGpuAddr ubo, uint32_t ubo_size, uint32_t off, uint32_t size, const void *data) {
    (void)data;
    if (size > 0x7f00 || off + size > ubo_size || (off | size) & 3) report(R_PUSH, "offset %u size %u of %u", off, size, ubo_size);
    if (!range_in_live(ubo, ubo_size)) report(R_NOT_LIVE, "push constants into %#llx+%u", (unsigned long long)ubo, ubo_size);
    cmdmem(c, 16 + size);
}
void dkCmdBufBindVtxAttribState(DkCmdBuf c, DkVtxAttribState const a[], uint32_t n) {
    memcpy(cur.at, a, sizeof *a * n); cur.nat = (int)n;
    cmdmem(c, 4 * n + 8);
}
void dkCmdBufBindVtxBufferState(DkCmdBuf c, DkVtxBufferState const b[], uint32_t n) {
    memcpy(cur.vs, b, sizeof *b * n); cur.nvs = (int)n;
    cmdmem(c, 8 * n + 8);
}
void dkCmdBufBindVtxBuffers(DkCmdBuf c, uint32_t first, DkBufExtents const b[], uint32_t n) {
    for (uint32_t i = 0; i < n; i++)     /* the GPU takes addr .. addr+size-1 as the array and its limit */
        if (!block_of(b[i].addr) || (b[i].size && !range_in_live(b[i].addr, b[i].size)))
            report(R_NOT_LIVE, "vertex buffer %u bound at %#llx+%u", first + i, (unsigned long long)b[i].addr, b[i].size);
    for (uint32_t i = 0; i < n && first + i < 16; i++) cur.vb[first + i] = b[i];
    if (first + n > (uint32_t)cur.nvb) cur.nvb = (int)(first + n);
    /* as deko3d does it: checks for 5 words per buffer, writes 6 (maxwell/gpu_3d_vbo.cpp) */
    cmdmem(c, 20 * n);
    c->off -= 20 * n;
    rec->cmdmem.n--;
    rv_add(&rec->cmdmem, c->mb->gpu + c->off, 24 * n);
    c->off += 24 * n;
    if (c->off > c->end) {
        static uint32_t worst;
        if (c->off - c->end > worst) { worst = c->off - c->end; fprintf(stderr, "[dkmock] vertex buffer commands run %u bytes past the command memory given\n", worst); }
    }
}
static uint32_t attr_bytes(DkVtxAttribSize s) {
    switch (s) {
    case DkVtxAttribSize_1x32: return 4; case DkVtxAttribSize_2x32: return 8; case DkVtxAttribSize_3x32: return 12;
    case DkVtxAttribSize_4x32: return 16; case DkVtxAttribSize_1x8: return 1; case DkVtxAttribSize_2x8: return 2;
    case DkVtxAttribSize_3x8: return 3; case DkVtxAttribSize_4x8: return 4; case DkVtxAttribSize_1x16: return 2;
    case DkVtxAttribSize_2x16: return 4; case DkVtxAttribSize_3x16: return 6; case DkVtxAttribSize_4x16: return 8;
    default: return 4;
    }
}
/* the vertex buffers the bound attributes read, for vertices [lo, hi] */
static void vertex_reads(uint32_t lo, uint32_t hi) {
    for (int i = 0; i < cur.nat; i++) {
        const DkVtxAttribState *a = &cur.at[i];
        if (a->isFixed) continue;
        uint32_t b = a->bufferId;
        if (b >= 16 || (int)b >= cur.nvb) continue;
        uint64_t stride = (int)b < cur.nvs ? cur.vs[b].stride : 0;
        uint64_t need = stride * hi + a->offset + attr_bytes(a->size);
        if (need > cur.vb[b].size)
            report(R_VTX_OOB, "attribute %d: vertex %u needs %llu bytes, buffer %u has %u", i, hi, (unsigned long long)need, b, cur.vb[b].size);
        else read_range(cur.vb[b].addr + stride * lo, need - stride * lo, "vertex buffer");
    }
}
void dkCmdBufDraw(DkCmdBuf c, DkPrimitive p, uint32_t n, uint32_t inst, uint32_t first, uint32_t fi) {
    (void)p; (void)inst; (void)fi;
    draw_no++;
    if (n) vertex_reads(first, first + n - 1);
    cmdmem(c, 24);
}
void dkCmdBufDrawIndexed(DkCmdBuf c, DkPrimitive p, uint32_t n, uint32_t inst, uint32_t first, int32_t voff, uint32_t fi) {
    (void)p; (void)inst; (void)fi;
    draw_no++;
    uint64_t a = cur.idx_addr + (uint64_t)first * cur.idx_size, bytes = (uint64_t)n * cur.idx_size;
    if (!range_in_live(a, bytes)) { report(R_IDX_OOB, "%u indices at %#llx", n, (unsigned long long)a); cmdmem(c, 24); return; }
    read_range(a, bytes, "index buffer");
    struct tag_DkMemBlock *b = block_of(a);
    const uint8_t *ip = b->cpu + (a - b->gpu);
    uint32_t lo = ~0u, hi = 0;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t v = cur.idx_size == 4 ? ((const uint32_t *)ip)[i] : cur.idx_size == 2 ? ((const uint16_t *)ip)[i] : ip[i];
        v += (uint32_t)voff;
        if (v < lo) lo = v;
        if (v > hi) hi = v;
    }
    if (n) vertex_reads(lo, hi);
    cmdmem(c, 24);
}
void dkCmdBufReportCounter(DkCmdBuf c, DkCounter type, DkGpuAddr a) {
    (void)type;
    static uint64_t fake_ts;
    struct tag_DkMemBlock *b = block_of(a);
    if (!b || a % 16 || a + 16 > b->gpu + b->size) report(R_NOT_LIVE, "counter report at %#llx", (unsigned long long)a);
    else { uint64_t *p = (uint64_t *)(b->cpu + (a - b->gpu)); p[0] = 0; p[1] = fake_ts += 19200; }   /* 10 ms per report */
    cmdmem(c, 16);
}
void dkCmdBufClearColor(DkCmdBuf c, uint32_t t, uint32_t m, const void *d) { (void)t; (void)m; (void)d; cmdmem(c, 32); }
void dkCmdBufClearDepthStencil(DkCmdBuf c, bool cd, float v, uint8_t sm, uint8_t sv) { (void)cd; (void)v; (void)sm; (void)sv; cmdmem(c, 32); }
void dkCmdBufSetScissors(DkCmdBuf c, uint32_t f, DkScissor const s[], uint32_t n) { (void)f; (void)s; cmdmem(c, 12 * n); }
void dkCmdBufSetViewports(DkCmdBuf c, uint32_t f, DkViewport const v[], uint32_t n) { (void)f; (void)v; cmdmem(c, 32 * n); }
void dkCmdBufSetViewportSwizzles(DkCmdBuf c, uint32_t f, DkViewportSwizzle const s[], uint32_t n) { (void)f; (void)s; cmdmem(c, 8 * n); }
void dkCmdBufCopyBufferToImage(DkCmdBuf c, DkCopyBuf const *src, DkImageView const *dst, DkImageRect const *r, uint32_t f) {
    (void)f;
    const image_t *i = (const image_t *)dst->pImage;
    /* deko3d checks the rectangle against the image's level 0 only: a larger one writes past the level */
    {
        uint32_t l = dst->mipLevelOffset, lw = i->l.w >> l, lh = i->l.h >> l;
        if (!lw) lw = 1;
        if (!lh) lh = 1;
        if (l >= i->l.levels || r->x + r->width > lw || r->y + r->height > lh)
            report(R_COPY_RECT, "level %u (%ux%u of %ux%u, %u levels): rect %ux%u at %u,%u", l, lw, lh, i->l.w, i->l.h, i->l.levels,
                   r->width, r->height, r->x, r->y);
    }
    uint64_t n = src->rowLength ? (uint64_t)src->rowLength * r->height : fmt_bytes(i->l.fmt, r->width, r->height);
    read_range(src->addr, n, "upload source");
    {   /* whole-level uploads only (what the layer does): keep the data for readbacks */
        struct tag_DkMemBlock *b = block_of(src->addr);
        if (b && !r->x && !r->y) memcpy(level_ptr(i, dst->mipLevelOffset), b->cpu + (src->addr - b->gpu), n);
    }
    uint64_t a, s;
    image_range(dst, &a, &s);
    read_range(a, s, "upload target");
    cmdmem(c, 64);
}
void dkCmdBufCopyImage(DkCmdBuf c, DkImageView const *s, DkImageRect const *sr, DkImageView const *d, DkImageRect const *dr, uint32_t f) {
    (void)sr; (void)dr; (void)f;
    uint64_t a, n;
    image_range(s, &a, &n); read_range(a, n, "copy source");
    image_range(d, &a, &n); read_range(a, n, "copy target");
    cmdmem(c, 64);
}
void dkCmdBufCopyImageToBuffer(DkCmdBuf c, DkImageView const *src, DkImageRect const *r, DkCopyBuf const *dst, uint32_t f) {
    (void)f;
    const image_t *i = (const image_t *)src->pImage;
    read_range(dst->addr, fmt_bytes(i->l.fmt, r->width, r->height), "readback target");
    struct tag_DkMemBlock *b = block_of(dst->addr);
    if (b) memcpy(b->cpu + (dst->addr - b->gpu), level_ptr(i, src->mipLevelOffset), fmt_bytes(i->l.fmt, r->width, r->height));
    cmdmem(c, 64);
}
void dkCmdBufBlitImage(DkCmdBuf c, DkImageView const *s, DkImageRect const *sr, DkImageView const *d, DkImageRect const *dr, uint32_t f, uint32_t k) {
    (void)sr; (void)dr; (void)f; (void)k;
    uint64_t a, n;
    image_range(s, &a, &n); read_range(a, n, "blit source");
    image_range(d, &a, &n); read_range(a, n, "blit target");
    cmdmem(c, 64);
}
