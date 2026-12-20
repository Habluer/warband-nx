# Building Warband NX

This guide turns your own copy of Mount & Blade: Warband into a Switch homebrew app. Nothing from the game is downloaded from this repository: the recompiled code, shaders and data packs are all generated on your computer from your files.

Time needed: about 30–45 minutes, most of it downloads. The build itself takes ~12 minutes on an 8-core PC.

---

## 1. What you need

| | |
|---|---|
| Switch | Any model running [Atmosphère](https://github.com/Atmosphere-NX/Atmosphere) custom firmware, ~2 GB free on the SD card (~1.2 GB without HD textures) |
| Game | Mount & Blade: Warband **on Steam**, **Linux** build, version **1.174** |
| PC | Linux (tested); Windows 10/11 with WSL2 should work (untested); ~6 GB free disk space |
| Software | [Docker](https://docs.docker.com/get-docker/), `git`, `bash`; internet access during the first build (Docker images and the uam sources) |

The Windows (`mb_warband.exe`) and GOG versions will **not** work: the recompiler is built around the exact Linux 1.174 binary and checks its hash before doing anything.

## 2. Get the Linux version of the game

**On Linux with Steam:** the game folder is usually `~/.steam/steam/steamapps/common/MountBlade Warband`. Make sure the folder contains `mb_warband_linux`.

**On Windows or macOS:** use [SteamCMD](https://developer.valvesoftware.com/wiki/SteamCMD) to download the Linux build with your own account:

```sh
steamcmd +@sSteamCmdForcePlatformType linux +force_install_dir ./warband_linux \
         +login YOUR_STEAM_LOGIN +app_update 48700 validate +quit
```

Either way, you end up with a folder (called `WARBAND_DIR` below) that contains `mb_warband_linux`, `Data/`, `Modules/`, `Textures/`, `TexturesHD/`, `Sounds/`, `music/`, `languages/` and so on.

## 3. Get the source

```sh
git clone https://github.com/SazukinPavel/warband-nx.git
cd warband-nx
```

## 4. Build

```sh
./build.sh /path/to/WARBAND_DIR
```

The script needs only Docker: it builds a small tools image (Python, Capstone, pyelftools, zstd, meson) and uses the official `devkitpro/devkita64` image for the Switch code, so you do not need to install the Switch toolchain yourself. It goes through these steps:

| Step | What happens | Takes |
|---|---|---|
| Check | Verifies that `mb_warband_linux` is the supported 1.174 build (SHA-256) | seconds |
| 1 Lift | The recompiler turns the 15,281 functions of `mb_warband_linux` into C code (`out/work/gen/`) | ~2.5 min |
| 2 uam | Builds our patched uam (deko3d shader compiler on the Mesa 20.1 code generator) | ~1 min, once |
| 3 Shaders | Converts the game's `GLShadersOptimized` (196 programs) to deko3d binaries | seconds |
| 4 Packs | `dataz.pack` (textures, models and sounds, zstd, in the order the game reads them), `dksh.pack` (shaders), `glsl.pack` (Mesa shaders) | ~1 min |
| 5 Compile | `warband_dk.nro` (deko3d, ~3.5 min, -O3 and LTO) and `warband.nro` (Mesa/OpenGL fallback, ~3 min) | ~7 min |
| 6 SD | Lays out `out/sd/` exactly like the SD card, including the game files the port needs | seconds |

Each step is skipped when its output already exists; delete `out/work/<step>.done` to redo one.

Options:

| Option | Effect |
|---|---|
| `--no-mesa` | Build only the deko3d version (recommended for most people) |
| `--no-hd` | Leave out HD textures (saves ~0.6 GB on the card) |
| `--jobs N` | Parallel compile jobs (default: number of CPU cores) |
| `--out DIR` | Work and output folder (default: `./out`) |
| `--pgo-gen` | Build a profile-recording version instead (see below) |
| `--pgo-use DIR` | Use a PGO profile you recorded yourself (see below) |

## 5. Copy to the SD card

Copy the contents of `out/sd/` to the root of the SD card. That is everything: the build already put a copy of the game files the port needs into `out/sd/switch/warband/` (everything from `WARBAND_DIR` except the Linux libraries, launch scripts and Steam files). `out/` stays on your PC; never share it.

The card should look like this:

```
sdmc:/switch/warband_dk.nro      the game (deko3d)
sdmc:/switch/warband.nro         optional Mesa/OpenGL fallback
sdmc:/switch/warband/            the game folder
    mb_warband_linux, Data/, Modules/, languages/, music/, CommonRes/, Textures/, Sounds/, ...
    dataz.pack                   packed textures, models and sounds
    dksh.pack                    deko3d shaders
    dkshaders/programs.bin       the shader table
    glsl.pack                    shaders for the Mesa build
    TexturesHD/                  HD textures (the launcher can turn them off)
    controls/                    your own Steam .vdf layouts (optional)
```

`Textures/`, `CommonRes/` and `Sounds/` are also inside `dataz.pack`; the game reads them from the pack, but the release was tested with the folders present, so the build keeps them.

The first time, the game creates `mopp/` (a collision cache that makes later loads faster), `home/.mbwarband/` (saves and settings) and a log file.

You can copy files with an SD card reader, or over FTP/MTP with a homebrew tool such as DBI or ftpd.

## 6. Run

1. Hold **R** and launch any game, to open the homebrew menu in **title mode**. The album (applet mode) does not have enough memory for Warband.
2. Pick **Mount & Blade: Warband**.
3. The launcher opens. Choose your graphics and controls, then press **+** to play.

## Troubleshooting

| Symptom | Fix |
|---|---|
| "mb_warband_linux is not the 1.174 Linux build" during build | Only the Steam Linux 1.174 build works. Run Steam's "Verify integrity of game files". |
| Build stops at step 2 with a network error | uam's sources are cloned from GitHub; run `./build.sh` again (finished steps are skipped). |
| Black screen or instant exit on start | You launched from the album. Hold R on a game instead. |
| The game does not find its files | The game folder must be exactly `sdmc:/switch/warband/` and contain `mb_warband_linux`. |
| Missing textures or sounds | Re-copy `dataz.pack`; the transfer may have been cut short. |
| Crash or something odd | Send `sdmc:/switch/warband/wn_log_dk.txt` with your issue. |

---

## For developers

### Building step by step

`build.sh` is a thin wrapper. These are the commands it runs (the Python steps inside the `warband-nx-tools` image built from `tools/docker/Dockerfile`; on your own machine you need Python 3 with `capstone` 5.x and `pyelftools`):

```sh
# 1. Lift
python3 lifter/lift.py WARBAND_DIR/mb_warband_linux out/work      # -> out/work/gen/
python3 tools/par/fbpar.py out/work/gen      # hooks + out/work/gen/wn_fb_body.inc (generated, never in git)

# 2. Shader compiler (uam 1.1.0 + tools/uam/uam-mesa20.1.patch; build.sh does the same steps inline)
tools/uam/build.sh out/work/uam              # -> out/work/uam/build/uam

# 3. Shaders
python3 tools/dk/game_programs.py WARBAND_DIR out/work/progs
WN_UAM_BIN=out/work/uam/build/uam python3 tools/dk/glsl2dk.py --water-smooth out/work/progs out/work/dkshaders

# 4. Packs
python3 tools/nxpack.py WARBAND_DIR out/work dksh.pack glsl.pack
WN_PACK_HD=1 python3 tools/nxpackz.py WARBAND_DIR out/work/dataz.pack 128 tools/pack/packorder.txt

# 5. Compile (inside devkitpro/devkita64)
docker run --rm -u $(id -u):$(id -g) -e HOME=/tmp -v $PWD:$PWD -w $PWD devkitpro/devkita64 \
  make -f build/Makefile.nx -j$(nproc) GEN=$PWD/out/work/gen DKGL=1 PAR_SKEL=1 PAR_RENDER=1 PAR_FB=1 \
       MOPP_CACHE=1 FASTALLOC=1 LTO=1 FINAL=1 OUT=$PWD/out/work/nxdk GENOUT=$PWD/out/work/nxdk/gen
# the Mesa build: the same without DKGL, PAR_*, LTO, with OUT=$PWD/out/work/nx GENOUT=$PWD/out/work/nx/gen
```

### Profile-guided optimization (optional, +7–9% FPS)

1. Build with `./build.sh WARBAND_DIR --pgo-gen`. This `warband_dk.nro` records a profile and runs slowly.
2. Put a file `sdmc:/switch/warband/bench_dk.cfg` containing `armies=60,100;warmup=10;seconds=40` on the card and start the game once. The built-in benchmark plays the battles and writes the `.gcda` profile files to `sdmc:/switch/warband/pgo/` at its end.
3. Copy that `pgo/` folder to your PC and rebuild with `./build.sh WARBAND_DIR --pgo-use PROFILE_DIR`, where `PROFILE_DIR` is the folder with the `.gcda` files.

Without a profile the build is ~7–9% slower in big battles than the measured release build, and otherwise identical.

### Testing on the PC

The port also builds for x86-64 Linux (`build/Makefile`) and AArch64 Linux under QEMU (`tools/a64/`), with a deko3d mock that checks GPU hazards (`tools/dk/mock/`), a GL trace recorder and replayer (`tools/gltrace/`), and a differential tester that compares recompiled functions against the original binary (`runtime/wn_diff.c`). See [TECHNICAL.md](TECHNICAL.md).
