# Warband NX: technical deep dive

This page explains how the port works and how we got from "will it even boot" to 60 FPS. The [README](../README.md) has the short version.

Contents:
[Architecture](#architecture) ·
[The recompiler](#the-recompiler) ·
[The runtime](#the-runtime) ·
[Sound](#sound) ·
[The renderer](#the-renderer) ·
[Shaders](#shaders) ·
[Image quality](#image-quality) ·
[Multi-core](#multi-core) ·
[Compiler tuning](#compiler-tuning) ·
[Loading](#loading) ·
[Frame pacing](#frame-pacing) ·
[Input](#input) ·
[How we test](#how-we-test) ·
[Timeline](#timeline)

---

## Architecture

```
 mb_warband_linux (x86-64, your Steam copy)
        │
        ▼
 lifter (Python: ELF + .eh_frame + Capstone)  ──►  ~15,300 C functions
        │
        ▼
 devkitA64 GCC (-O3, LTO, PGO)  +  runtime  +  renderer  +  launcher
        │
        ▼
 warband_dk.nro  ── reads at runtime ──►  game data (dataz.pack), shaders (dksh.pack)
```

The repository has five main parts:

| Part | Path | What it does |
|---|---|---|
| Recompiler | `lifter/` | Turns the x86-64 binary into C |
| Runtime | `runtime/` | Everything the recompiled code expects from Linux: libc, libstdc++, threads, files, memory |
| Switch layer | `runtime/nx/` | Input, launcher, settings, sound, data packs, allocator, profiler |
| Renderer | `runtime/nx/dkgl/` | OpenGL → deko3d translation |
| Tools | `tools/` | Shader pipeline, packers, GL tracer and replayer, deko3d mock, profilers |

## Why static recompilation

Before writing any code we measured the options on real hardware:

- The Switch's Cortex-A57 at 1020 MHz is **4.3–4.7× slower** than a Ryzen 3 5300U on the same native C code, and 7.5× slower on branch-heavy AI code. There is no CPU to spare for translation.
- Warband's Linux binary is unusually friendly to recompilation: built with GCC 5.4 and `-rdynamic`, so 67,640 symbols are exported, ~95% of functions have C++ names, RTTI is present, and `.eh_frame` describes 98.9% of the code. It uses only SSE/SSE2 (no x87, no AVX).
- The Linux build uses OpenGL through SDL2, which maps much more directly to the Switch than the Windows build's Direct3D 9 and Win32.

So the plan was: recompile the Linux binary ahead of time, link it against our own Linux-like runtime, and replace OpenGL with deko3d.

## The recompiler

The lifter (`lifter/lift.py` and its modules, ~180 KB of Python) works per function:

1. **Discovery.** Function boundaries come from `.eh_frame` FDEs and the symbol table. 15,281 functions in total, ~7,300 of them Havok 2014.2.
2. **Decoding and CFG.** Capstone decodes x86-64; the lifter builds a control-flow graph and recovers ~235 jump tables from `.rodata`.
3. **Register and flag analysis.** Only flags that are actually read are computed; registers that are dead across block boundaries are not saved.
4. **Address analysis.** Data-flow analysis tells apart integers from pointers into `.data`/`.bss`, so those sections can be relocated.
5. **Emission.** Each function becomes a C function operating on a register context. Scalar SSE becomes plain float/double C; packed SSE maps to vector types.
6. **Indirect calls.** ~13,400 indirect calls (mostly C++ virtual calls) go through a table from x86 address to C function. 736 vtables are rewritten.
7. **Exceptions and TLS.** C++ exceptions use our own unwinder driven by the original `.eh_frame`; thread-local storage is mapped onto Switch TLS.

### Memory model

We tried three ways to translate guest addresses to host addresses on the console:

| Model | Cost |
|---|---|
| Page table lookup on every access | ×4 |
| Base offset added to every access | ×1.7 |
| **Native pointers** (guest address = host address) | **×1.57** in the prototype, ×1.07–1.10 in the final lifter |

The port uses native pointers: `.data` and `.bss` are relocated at load time and the heap is our own, so recompiled code dereferences real Switch addresses directly.

### Overhead

The first prototype of a single recompiled function (`rglSkeleton::setup_frames_dynamic`) was 1.6–1.7× slower than the original and matched it bit for bit. After optimizing the lifter (flags only where needed, fewer register spills, scalar SSE as plain C), the game logic of the whole recompiled game runs **7–10% slower** than the original binary on the same x86 machine.

## The runtime

- **C library and C++ runtime.** About 185 libc/libm/libstdc++ imports are mapped to newlib and devkitA64's libstdc++, with shims where the Linux ABI differs.
- **Threads.** 22 pthread functions implemented on libnx threads, mutexes and condition variables.
- **Files.** Paths are case-insensitive like on Windows, rooted at `sdmc:/switch/warband/`. Most reads go to the data pack instead of individual files.
- **Steam and curl.** Stubbed; the game runs as if offline.
- **Memory.** ~3.2 GB is available to homebrew in title mode; the game peaks at ~2.3 GB.

## Sound

FMOD Ex 4.44 is a closed-source x86 library. We implemented the 41 methods of its C++ API that Warband calls:

- A software mixer on SDL2 audio, with 3D positioning and distance attenuation
- Ogg Vorbis decoding with stb_vorbis, streamed for music

Later work removed every lock between the game and the mixer: music is decoded and opened outside the frame, and channel selection is lock-free. Waiting for sound went to ~0 ms per frame, and the worst frame in a battle went from 37 ms to 25 ms.

## The renderer

### Why not Mesa

The first console builds used Mesa (the Switch's OpenGL driver). It worked, but our benchmark showed the cost of draw calls:

| 3,500 draw calls per frame | CPU time |
|---|---|
| Mesa OpenGL | 38.5 ms |
| deko3d | 1.18 ms |

A big Warband battle issues around 3,500 draw calls. Under Mesa, the driver alone took the whole frame budget.

### The translation layer

`runtime/nx/dkgl/wn_dkgl.c` implements the ~64 OpenGL entry points Warband uses (GL 2.0 + FBO + S3TC, GLSL 1.10, one `glTexEnvf`) on deko3d:

- State is tracked on the CPU and only real changes reach the command buffer; redundant uniform updates are filtered.
- DXT/S3TC textures are uploaded as they are; the Switch GPU reads them natively.
- Command memory is recycled per frame without waiting for the GPU.

### A bug in deko3d

Battles stopped with a GPU error. The cause was in deko3d 0.5.0: `dkCmdBufBindVtxBuffers` reserves 5 words of command memory per buffer but writes 6, so near the end of a command chunk the extra words spilled into the next one. We work around it with a 4 KB safety margin in every command memory chunk and audited the ~25 other deko3d command functions the renderer uses for similar reservation mistakes.

### Result

At the same point in development, the deko3d build was 21–24% faster than the Mesa build (100 vs 100: 30.7 vs 25.3 FPS). With later renderer work the gap grew to 34–38%. GPU time in a GL trace replay dropped from 17.4 to 10.9 ms per frame.

## Shaders

Warband's Linux build links its shader programs from `GLShadersOptimized/`: 266 vertex/fragment pairs (GLSL 1.10), 196 distinct programs. deko3d needs precompiled DKSH binaries, so `tools/dk/game_programs.py` collects the pairs and `tools/dk/glsl2dk.py` converts each program to GLSL 4.50 and compiles it with **uam**, deko3d's shader compiler.

### Yellow horses and dotted shadows

On deko3d some horses and items turned yellow, hair got random colors, a weapon icon cycled through blue, purple and pink, and shadows had dots. We proved on the PC that textures in GPU memory, shaders, shadow maps (99.2% identical, the rest is rounding) and every intermediate value of the icon shader matched the PC version.

The bug was in the compiler. uam 1.1.0 is built on Mesa's NVIDIA (nouveau) code generator from 2019, which miscompiles some of these shaders. We ported uam onto the code generator of **Mesa 20.1** (`tools/uam/uam-mesa20.1.patch`) with dual-issue scheduling turned off. Both bugs disappeared, without touching a single game shader.

## Image quality

- **MSAA 4x.** On PC the graphics driver anti-aliases the game. On the Switch the renderer now draws into its own 4× multisampled buffer and resolves it once per frame (0.86 ms including the cursor pass). On Mesa this costs 10–12% FPS. FXAA and texture smoothing are available too but look blurrier.
- **Particles.** The top mip level of some compressed particle textures contained garbage that PC drivers never sample. On the Switch it showed as colored noise in dust; the renderer now handles those levels correctly.
- **Water ripples.** When the game loads a texture it also tries a path from a stack buffer that it never writes; on the PC this finds nothing. The recompiled code kept an earlier texture's path in that buffer, so the 20 animated water ripple frames were loaded as another texture and the water looked grainy. The port now skips that call, as the game effectively does.
- **DXT5 flip.** The game flips DXT5 textures vertically when it loads them (nv_dds code inside the binary). The routine that flips the 3-bit alpha indices of each block ORed the moved rows into bytes it had not cleared, so some pixels got alpha indices 6 or 7 (fully transparent or fully opaque) instead of their real value. On water this showed as dense dots. The fix is a native replacement of that routine in `runtime/wn_native.c`; it also cleaned up other DXT5 textures.
- **HD textures.** The `TexturesHD` set is on by default: no measurable FPS cost on the console, +260 MB of memory and ~2 s longer startup.

## Multi-core

The Switch gives games three CPU cores. Originally everything ran on one.

| Work | Where |
|---|---|
| Game logic (AI, physics, scripts) | core 0 |
| Render thread (translating to deko3d) | core 1 |
| Helpers: sound, loading, parallel work | core 2 |
| Skeletons and skinning | split across all 3 cores |
| Building render buffers (`fill_buffers`) | split across all 3 cores |

Before parallelizing anything we checked on the PC that the result does not depend on the order of work ("permutation testing"), so the parallel version produces exactly the same frames and the same AI behavior. Skeletons on three cores gave +14% in battles; render buffers on three cores gave 75 vs 75 49.8 → 51.8 FPS.

We also evaluated splitting the AI itself across cores. It would give ~12% at the risk of changing how battles play out, so we did not do it.

## Compiler tuning

| Change | 60 vs 60 | 100 vs 100 |
|---|---|---|
| -O2 → -O3 | 54.5 → 56.4 FPS | 35.9 → 36.7 FPS |
| + PGO | → 58.3 FPS (+7%) | → 39.0 FPS (+8.6%) |

PGO (profile-guided optimization): a special build records branch and call counts while the built-in benchmark plays battles on the console; the release build uses that profile to lay out and inline the hot paths. Link-time optimization is on as well. The profile is in `pgo/profile.tar.gz` and `build.sh` uses it by default, with the Docker image pinned to the compiler that recorded it.

## Loading

Every file open on the SD card costs ~2 ms, and loading a scene opened 500–600 textures and ~110 model files. Fixes, in order:

| Change | Effect |
|---|---|
| All data in one pack, zstd level 19, 128 KB frames | 515 MB → 275 MB (678 MB with HD textures) |
| Pack laid out in the order the game reads it (recorded on the console) | startup reads: 545 reads / 1,075 MB → 140 / 280 MB |
| Rendering runs while the screen is not yet ready | the splash screen no longer blocks loading |
| Index of world-map faces | save load 3.3 → 2.5 s |
| Havok MOPP collision cache (built once, reused on every load) | battle 1.1 → 0.5 s, town 2.9 → 1.7 s, save 2.5 → 1.5 s |
| Fast allocator (with correct 32–64 byte alignment) | save 1.5 → 1.05 s, repeat battles 0.37 s |

Totals: startup 35.4 → 28.7 s (menu usable at 18.7 s), save 3.5 → 1.05 s, battle 1.1–1.5 → 0.37–0.79 s, town street 2.9 → 1.2 s.

## Frame pacing

High average FPS is not enough if the game hitches. We built an automatic "tour" build that plays through loading, menus, a save, the world map, towns, windows and battles from 60 vs 60 to 150 vs 150 for ~20 minutes, logging every frame. Then we fixed hitches one by one:

- Opening windows (inventory, character) froze for 52–117 ms; with the ordered pack and rendering during loads, 31–41 ms (inventory 89 ms).
- Coats of arms used to stop the GPU while being drawn; now they don't.
- Music files open outside the frame.
- Result: the worst frame in a battle went from 47–54 ms to ~25 ms; 1% low in 75 vs 75 is 49.6 FPS.

## Input

- **Layouts.** The defaults are the official Steam controller layouts for Warband. Any Steam `.vdf` layout placed in `controls/` can be selected, and every button and stick can be remapped in the launcher.
- **Combos.** "Hold one button, press another", active always, only in battle, or only in menus. Defaults: L + click = Ctrl + click (menus), L + d-pad = troop groups 1–4 (battle).
- **Face buttons** can follow their position (Xbox/Steam style, default) or their labels.
- **Touch** moves the cursor and clicks. The **system keyboard** opens automatically for text fields.
- The cursor is the spearhead from the game's own files, drawn on top after MSAA resolve.

## How we test

- **Differential tester.** Recompiled functions run side by side with the original binary on x86 and their results are compared.
- **x86 and AArch64 Linux builds.** The whole recompiled game runs on a PC (natively and under QEMU) before anything goes to the console.
- **GL trace recorder and replayer.** Frames from the original game are recorded on the PC and replayed on the console through Mesa and through deko3d, then compared with screenshots.
- **deko3d mock.** A PC implementation of deko3d that checks GPU hazards and command-memory overruns.
- **Tour builds** on the console with a profiler, for FPS, frame times, GPU time, memory and load times.

## Timeline

| Date (2026) | Milestone |
|---|---|
| Nov 27 | Feasibility study on hardware: recompilation chosen over emulation |
| Nov 28 | Whole binary recompiled; first boot on Switch (Mesa, no sound): menu at 60 FPS |
| Nov 29 | deko3d renderer runs battles; threads on separate cores |
| Dec 3 | MSAA 4x; Switch-style launcher and remappable controls |
| Dec 7 | uam ported to Mesa 20.1: yellow horses and dotted shadows fixed |
| Dec 9 | Particle noise fixed; no known visual differences from PC |
| Dec 10 | Render thread and sound stalls removed: +16% in one day; -O3 |
| Dec 11 | PGO: +7–9% |
| Dec 12 | Render buffers on 3 cores; ordered data pack; faster windows and towns |
| Dec 13–17 | Water fixed (ripples, DXT5 flip); HD textures on by default |
| Dec 17–19 | Collision and scene caches, allocator, music and coat-of-arms hitches |
| Dec 20 | Final build |
