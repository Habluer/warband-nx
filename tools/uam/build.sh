#!/bin/bash
# build.sh <work dir>: uam (deko3d's shader compiler) on Mesa 20.1's nouveau code generator, dual issue off.
# uam 1.1.0 (Mesa 19.0.8 + its own experimental Maxwell dual issue scheduling) miscompiles some of the game's
# big shaders on the console (shadows as a dotted grid, characters without blue); Mesa 20.1 - which renders
# them right on the console - has no dual issue. The patch: Mesa 20.1's codegen merged 3-way with uam's own
# changes (git merge-file, base 19.0.8), dual issue off, four TGSI opcodes and ASSERTED from Mesa 20.1.
# Output: <work dir>/build/uam. Check: tools/uam/compare.sh.
set -e
W=$1; H=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$W"; cd "$W"
[ -d uam ] || git clone -q https://github.com/devkitPro/uam.git && git -C uam checkout -q v1.1.0
rm -rf uam-m201 && cp -r uam uam-m201 && (cd uam-m201 && patch -s -p1 < "$H/uam-mesa20.1.patch")
docker build -q -t uam-build "$H" >/dev/null
docker run --rm -u $(id -u):$(id -g) -v "$W":/w uam-build sh -c "meson setup /w/build /w/uam-m201 --buildtype=release >/dev/null && ninja -C /w/build >/dev/null"
ls -la "$W/build/uam"
