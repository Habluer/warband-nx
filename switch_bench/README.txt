warband_bench.nro: Warband-on-Switch feasibility benchmark (built 2026-11-27, devkitpro/devkita64 docker,
libnx 4.12, deko3d 0.5, switch-mesa 20.1). Rebuild: docker run --rm -u $(id -u):$(id -g) -v $PWD:/src -w /src devkitpro/devkita64 make

RUN
1. Copy warband_bench.nro to SD:/switch/ (DBI MTP/FTP, or `nxlink -a <switch-ip> warband_bench.nro`
   with hbmenu in nxlink mode (Y)).
2. Start hbmenu (album is fine, the bench needs < 100 MB; game override with R also works).
3. Menu: A = everything (~1 min), X = Mesa GL only, Y = deko3d only, L = CPU only, + = exit.
   During the GPU tests the screen shows a grid of small coloured meshes (4 passes x 360 frames).
4. Results appear on screen and are appended to SD:/warband_bench.txt.
   If A hangs/crashes when it switches from Mesa to deko3d, restart and run Y alone.

TESTS
[clocks]  CPU/GPU/EMC MHz via clkrst (pcv on fw < 8). Stock CPU = 1020 MHz, OC (sys-clk) up to 1785 (Erista).
[cpu]     Synthetic analogues of Warband's hot logic code, 150 agents per "frame":
          skel = anim blend + 64-bone hierarchy + 4-weight CPU skinning of 1500 verts/agent
          scene = 20k entities, frustum/LOD via function pointers, render-list qsort
          ai = nearest-enemy O(n^2) + branchy decisions, 10 sub-steps
          Host baseline (Ryzen 3 5300U @3.87 GHz, gcc -O2): host/host_baseline.txt
          skel 7.8 ms, scene 0.51 ms, ai 0.24 ms, total ~8.5 ms. Ratio = Switch / host.
[gl]      Mesa EGL legacy context (2.1, no profile = what Warband asks), GLSL 1.10 shaders with
          attribute/varying/texture2D/gl_FragColor, DXT1 textures, glTexEnvf probe.
          per-mesh: 3500 draws x 100 tris (350k tris) with per-draw VBO+IBO bind, 3 attrib pointers,
          texture bind, mat4+vec4 uniforms, program switch every 50 draws (Warband-like).
          batched: same geometry in 35 draws.
[dk]      Same scene via deko3d, command buffer recorded every frame, per-draw UBO push constants.
          CPU submit = time to build+submit one frame (excludes waiting for the GPU);
          frame = wall time per frame incl. GPU (vsync off).
