// deko3d path: the same scene and per-draw state as gl_bench.c, recorded into a command buffer every
// frame (as a thin GL->deko3d backend for Warband would do).
#include <stdio.h>
#include <string.h>
#include <switch.h>
#include <deko3d.h>
#include "scene.h"
#include "bench.h"

#define FB_NUM 2
#define CODE_SIZE (256 * 1024)
#define CMD_SLICE (4 * 1024 * 1024)
#define ALIGN(x, a) (((x) + (a) - 1) & ~((a) - 1))

typedef struct { float wvp[16]; float color[4]; } draw_ubo;

static DkDevice dev;
static DkMemBlock fb_mem, depth_mem, code_mem, data_mem, tex_mem, desc_mem, cmd_mem;
static DkImage fbs[FB_NUM], depth_img, tex_img[NUM_TEX];
static DkSwapchain swapchain;
static DkShader vsh, fsh[4];
static DkCmdBuf cmd;
static DkQueue queue;
static DkFence fences[2];
static uint32_t code_off;
static int dk_failed;

static void dk_debug(void *ud, const char *context, DkResult result, const char *message) {
    bench_log("dk DEBUG ctx=%s result=%d msg=%s", context ? context : "-", (int)result, message ? message : "-");
    if (result != DkResult_Success) dk_failed = 1;
}

static void dk_add_mem(void *ud, DkCmdBuf cb, size_t min_req) {
    bench_log("dk: command buffer out of memory (need %zu more)", min_req);
    dk_failed = 1;
}

static int load_shader(DkShader *sh, const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END);
    uint32_t size = ftell(f);
    rewind(f);
    uint32_t off = code_off;
    code_off += ALIGN(size, DK_SHADER_CODE_ALIGNMENT);
    fread((uint8_t *)dkMemBlockGetCpuAddr(code_mem) + off, size, 1, f);
    fclose(f);
    DkShaderMaker m;
    dkShaderMakerDefaults(&m, code_mem, off);
    dkShaderInitialize(sh, &m);
    return 1;
}

static DkMemBlock memblock(uint32_t size, uint32_t flags) {
    DkMemBlockMaker m;
    dkMemBlockMakerDefaults(&m, dev, ALIGN(size, DK_MEMBLOCK_ALIGNMENT));
    m.flags = flags;
    return dkMemBlockCreate(&m);
}

static void image_layout(DkImageLayout *l, DkImageFormat fmt, uint32_t flags, int w, int h, int mips) {
    DkImageLayoutMaker m;
    dkImageLayoutMakerDefaults(&m, dev);
    m.flags = flags; m.format = fmt; m.dimensions[0] = w; m.dimensions[1] = h; m.mipLevels = mips;
    dkImageLayoutInitialize(l, &m);
}

void dk_bench_run(const scene_data *sc, gfx_result *per_mesh, gfx_result *batched) {
    memset(per_mesh, 0, sizeof *per_mesh); memset(batched, 0, sizeof *batched);
    bench_log("dk: device create");
    DkDeviceMaker dm;
    dkDeviceMakerDefaults(&dm);
    dm.cbDebug = dk_debug;
    dk_failed = 0;
    dev = dkDeviceCreate(&dm);

    // framebuffers + depth
    DkImageLayout fbl, dl;
    image_layout(&fbl, DkImageFormat_RGBA8_Unorm, DkImageFlags_UsageRender | DkImageFlags_UsagePresent | DkImageFlags_HwCompression, FB_W, FB_H, 1);
    uint32_t fbsz = ALIGN(dkImageLayoutGetSize(&fbl), dkImageLayoutGetAlignment(&fbl));
    fb_mem = memblock(FB_NUM * fbsz, DkMemBlockFlags_GpuCached | DkMemBlockFlags_Image);
    const DkImage *sw_imgs[FB_NUM];
    for (int i = 0; i < FB_NUM; i++) { dkImageInitialize(&fbs[i], &fbl, fb_mem, i * fbsz); sw_imgs[i] = &fbs[i]; }
    DkSwapchainMaker sm;
    dkSwapchainMakerDefaults(&sm, dev, nwindowGetDefault(), sw_imgs, FB_NUM);
    swapchain = dkSwapchainCreate(&sm);
    dkSwapchainSetSwapInterval(swapchain, 0);
    image_layout(&dl, DkImageFormat_Z24S8, DkImageFlags_UsageRender | DkImageFlags_HwCompression, FB_W, FB_H, 1);
    depth_mem = memblock(dkImageLayoutGetSize(&dl), DkMemBlockFlags_GpuCached | DkMemBlockFlags_Image);
    dkImageInitialize(&depth_img, &dl, depth_mem, 0);

    bench_log("dk: swapchain ok");
    // shaders
    code_mem = memblock(CODE_SIZE, DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached | DkMemBlockFlags_Code);
    code_off = 0;
    int ok = load_shader(&vsh, "romfs:/shaders/bench_vsh.dksh");
    char path[64];
    for (int i = 0; i < 4; i++) { snprintf(path, sizeof path, "romfs:/shaders/bench%d_fsh.dksh", i + 1); ok &= load_shader(&fsh[i], path); }
    if (!ok) { strcpy(per_mesh->info, "deko3d: shader load failed (romfs)"); goto out_early; }

    // geometry, ubo, texture staging in one CPU-visible block
    uint32_t vsz = sizeof(vertex) * MESH_VERTS * NUM_MESHES, isz = sizeof(uint16_t) * MESH_IDX * NUM_MESHES;
    uint32_t off_v = 0, off_vw = ALIGN(off_v + vsz, 256), off_i = ALIGN(off_vw + vsz, 256), off_ib = ALIGN(off_i + isz, 256);
    uint32_t off_ubo = ALIGN(off_ib + isz, DK_UNIFORM_BUF_ALIGNMENT), ubo_sz = ALIGN(sizeof(draw_ubo), DK_UNIFORM_BUF_ALIGNMENT);
    uint32_t off_stage = ALIGN(off_ubo + ubo_sz, 256), data_sz = off_stage + sc->dxt_tex_size * NUM_TEX;
    data_mem = memblock(data_sz, DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached);
    uint8_t *cpu = dkMemBlockGetCpuAddr(data_mem);
    DkGpuAddr gpu = dkMemBlockGetGpuAddr(data_mem);
    memcpy(cpu + off_v, sc->verts, vsz);
    memcpy(cpu + off_vw, sc->verts_world, vsz);
    memcpy(cpu + off_i, sc->idx, isz);
    memcpy(cpu + off_ib, sc->idx_batched, isz);
    memcpy(cpu + off_stage, sc->dxt, sc->dxt_tex_size * NUM_TEX);

    // command buffer + queue
    cmd_mem = memblock(2 * CMD_SLICE, DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached);
    DkCmdBufMaker cm;
    dkCmdBufMakerDefaults(&cm, dev);
    cm.cbAddMem = dk_add_mem;
    cmd = dkCmdBufCreate(&cm);
    DkQueueMaker qm;
    dkQueueMakerDefaults(&qm, dev);
    qm.flags = DkQueueFlags_Graphics;
    queue = dkQueueCreate(&qm);

    bench_log("dk: shaders+data ok");
    // textures: BC1 256x256, 9 mips, uploaded from staging
    DkImageLayout tl;
    image_layout(&tl, DkImageFormat_RGB_BC1, 0, TEX_SIZE, TEX_SIZE, TEX_MIPS);
    uint32_t tsz = ALIGN(dkImageLayoutGetSize(&tl), dkImageLayoutGetAlignment(&tl));
    tex_mem = memblock(tsz * NUM_TEX, DkMemBlockFlags_GpuCached | DkMemBlockFlags_Image);
    dkCmdBufAddMemory(cmd, cmd_mem, 0, CMD_SLICE);
    for (int t = 0; t < NUM_TEX; t++) {
        dkImageInitialize(&tex_img[t], &tl, tex_mem, t * tsz);
        for (int mip = 0, s = TEX_SIZE; mip < TEX_MIPS; mip++, s /= 2) {
            DkImageView v;
            dkImageViewDefaults(&v, &tex_img[t]);
            v.mipLevelOffset = mip; v.mipLevelCount = 1;
            DkImageRect r = { 0, 0, 0, s, s, 1 };
            DkCopyBuf src = { gpu + off_stage + t * sc->dxt_tex_size + sc->dxt_mip_off[mip], 0, 0 };
            dkCmdBufCopyBufferToImage(cmd, &src, &v, &r, 0);
        }
    }
    // descriptors
    desc_mem = memblock(0x1000, DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached);
    DkImageDescriptor *idesc = dkMemBlockGetCpuAddr(desc_mem);
    DkSamplerDescriptor *sdesc = (DkSamplerDescriptor *)((uint8_t *)idesc + 0x800);
    for (int t = 0; t < NUM_TEX; t++) {
        DkImageView v;
        dkImageViewDefaults(&v, &tex_img[t]);
        dkImageDescriptorInitialize(&idesc[t], &v, false, false);
    }
    DkSampler smp;
    dkSamplerDefaults(&smp);
    smp.minFilter = DkFilter_Linear; smp.magFilter = DkFilter_Linear; smp.mipFilter = DkMipFilter_Linear;
    dkSamplerDescriptorInitialize(&sdesc[0], &smp);
    dkCmdBufBarrier(cmd, DkBarrier_Full, DkInvalidateFlags_Image | DkInvalidateFlags_Descriptors);
    dkQueueSubmitCommands(queue, dkCmdBufFinishList(cmd));
    dkQueueWaitIdle(queue);
    dkCmdBufClear(cmd);
    memset(fences, 0, sizeof fences);

    bench_log("dk: textures uploaded");
    // static state
    DkViewport vp = { 0, 0, FB_W, FB_H, 0, 1 };
    DkScissor sci = { 0, 0, FB_W, FB_H };
    DkRasterizerState rs; dkRasterizerStateDefaults(&rs); rs.cullMode = DkFace_None;
    DkColorState cs; dkColorStateDefaults(&cs);
    DkColorWriteState cws; dkColorWriteStateDefaults(&cws);
    DkDepthStencilState dss; dkDepthStencilStateDefaults(&dss);
    dss.depthTestEnable = 1; dss.depthWriteEnable = 1; dss.depthCompareOp = DkCompareOp_Lequal;
    DkVtxAttribState attribs[3] = {
        { 0, 0, 0, DkVtxAttribSize_3x32, DkVtxAttribType_Float, 0 },
        { 0, 0, 12, DkVtxAttribSize_3x32, DkVtxAttribType_Float, 0 },
        { 0, 0, 24, DkVtxAttribSize_2x32, DkVtxAttribType_Float, 0 },
    };
    DkVtxBufferState vbs = { sizeof(vertex), 0 };
    DkImageView depth_view; dkImageViewDefaults(&depth_view, &depth_img);

    snprintf(per_mesh->info, sizeof per_mesh->info, "deko3d OK, BC1 textures, 1 UBO push per draw");
    strcpy(batched->info, per_mesh->info);

    for (int mode = 0; mode < 2; mode++) {
        bench_log("dk: mode %d start", mode);
        gfx_result *r = mode ? batched : per_mesh;
        unsigned draws = mode ? NUM_MESHES / BATCH : NUM_MESHES;
        double cpu_ms[MEASURE_FRAMES];
        uint64_t tf0 = 0;
        for (int f = 0; f < WARMUP_FRAMES + MEASURE_FRAMES; f++) {
            if (f == WARMUP_FRAMES) tf0 = armGetSystemTick();
            int slot = f & 1;
            dkFenceWait(&fences[slot], -1);
            if (dk_failed || dkQueueIsInErrorState(queue)) {
                bench_log("dk: mode %d frame %d: queue error state=%d failed=%d, aborting mode", mode, f, dkQueueIsInErrorState(queue), dk_failed);
                break;
            }
            int img = dkQueueAcquireImage(queue, swapchain);
            if (img < 0 || img >= FB_NUM) { bench_log("dk: acquire returned %d at frame %d", img, f); dk_failed = 1; break; }
            if (f < 2 || f == WARMUP_FRAMES) bench_log("dk: mode %d frame %d img %d", mode, f, img);
            uint64_t t0 = armGetSystemTick();
            float t = f / 60.0f;
            dkCmdBufClear(cmd);
            dkCmdBufAddMemory(cmd, cmd_mem, slot * CMD_SLICE, CMD_SLICE);
            DkImageView cv; dkImageViewDefaults(&cv, &fbs[img]);
            dkCmdBufBindRenderTarget(cmd, &cv, &depth_view);
            dkCmdBufSetViewports(cmd, 0, &vp, 1);
            dkCmdBufSetScissors(cmd, 0, &sci, 1);
            dkCmdBufClearColorFloat(cmd, 0, DkColorMask_RGBA, 0.1f, 0.15f, 0.2f, 1.0f);
            dkCmdBufClearDepthStencil(cmd, true, 1.0f, 0xFF, 0);
            dkCmdBufBindRasterizerState(cmd, &rs);
            dkCmdBufBindColorState(cmd, &cs);
            dkCmdBufBindColorWriteState(cmd, &cws);
            dkCmdBufBindDepthStencilState(cmd, &dss);
            dkCmdBufBindVtxAttribState(cmd, attribs, 3);
            dkCmdBufBindVtxBufferState(cmd, &vbs, 1);
            dkCmdBufBindImageDescriptorSet(cmd, dkMemBlockGetGpuAddr(desc_mem), NUM_TEX);
            dkCmdBufBindSamplerDescriptorSet(cmd, dkMemBlockGetGpuAddr(desc_mem) + 0x800, 1);
            dkCmdBufBindUniformBuffer(cmd, DkStage_Vertex, 0, gpu + off_ubo, ubo_sz);
            for (unsigned d = 0; d < draws; d++) {
                if (d % DRAWS_PER_SHADER == 0) {
                    const DkShader *sh[] = { &vsh, &fsh[(d / DRAWS_PER_SHADER) & 3] };
                    dkCmdBufBindShaders(cmd, DkStageFlag_GraphicsMask, sh, 2);
                }
                draw_ubo u;
                if (mode) {
                    static const float ident[16] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
                    memcpy(u.wvp, ident, sizeof u.wvp);
                    dkCmdBufBindVtxBuffer(cmd, 0, gpu + off_vw + d * BATCH * MESH_VERTS * sizeof(vertex), BATCH * MESH_VERTS * sizeof(vertex));
                    dkCmdBufBindIdxBuffer(cmd, DkIdxFormat_Uint16, gpu + off_ib + d * BATCH * MESH_IDX * sizeof(uint16_t));
                } else {
                    scene_matrix(sc, d, t, u.wvp);
                    dkCmdBufBindVtxBuffer(cmd, 0, gpu + off_v + d * MESH_VERTS * sizeof(vertex), MESH_VERTS * sizeof(vertex));
                    dkCmdBufBindIdxBuffer(cmd, DkIdxFormat_Uint16, gpu + off_i + d * MESH_IDX * sizeof(uint16_t));
                }
                scene_color(d, u.color);
                dkCmdBufBindTexture(cmd, DkStage_Fragment, 0, dkMakeTextureHandle(d % NUM_TEX, 0));
                dkCmdBufPushConstants(cmd, gpu + off_ubo, ubo_sz, 0, sizeof u, &u);
                dkCmdBufDrawIndexed(cmd, DkPrimitive_Triangles, mode ? BATCH * MESH_IDX : MESH_IDX, 1, 0, 0, 0);
            }
            dkCmdBufSignalFence(cmd, &fences[slot], false);
            dkQueueSubmitCommands(queue, dkCmdBufFinishList(cmd));
            dkQueuePresentImage(queue, swapchain, img);
            uint64_t t1 = armGetSystemTick();
            if (f >= WARMUP_FRAMES) cpu_ms[f - WARMUP_FRAMES] = armTicksToNs(t1 - t0) / 1e6;
        }
        dkQueueWaitIdle(queue);
        uint64_t tend = armGetSystemTick();
        if (dk_failed) { snprintf(r->info, sizeof r->info, "deko3d mode %d failed, see trace", mode); break; }
        bench_stats(cpu_ms, MEASURE_FRAMES, &r->cpu_ms, &r->cpu_p95_ms);
        r->frame_ms = armTicksToNs(tend - tf0) / 1e6 / MEASURE_FRAMES;
        r->fps = 1000.0 / r->frame_ms;
        r->draws = draws;
        r->ok = 1;
        bench_log("dk: mode %d done: %u draws, cpu %.2f ms (p95 %.2f), frame %.2f ms, error state %d", mode, draws,
                  r->cpu_ms, r->cpu_p95_ms, r->frame_ms, dkQueueIsInErrorState(queue));
    }

    dkQueueWaitIdle(queue);
    dkQueueDestroy(queue);
    dkCmdBufDestroy(cmd);
    dkMemBlockDestroy(cmd_mem);
    dkMemBlockDestroy(desc_mem);
    dkMemBlockDestroy(tex_mem);
    dkMemBlockDestroy(data_mem);
out_early:
    dkMemBlockDestroy(code_mem);
    dkMemBlockDestroy(depth_mem);
    dkSwapchainDestroy(swapchain);
    dkMemBlockDestroy(fb_mem);
    dkDeviceDestroy(dev);
    bench_log("dk: device destroyed");
}
