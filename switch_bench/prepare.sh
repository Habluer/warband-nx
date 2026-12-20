#!/bin/bash
# Copy the game-derived inputs of the lift test into the bench tree (they are gitignored):
# lifted C from tools/lifter/gen.sh and the memory image/expected result from the replay harness.
# usage: switch_bench/prepare.sh <lifter workdir>
set -e
W=$1; HERE=$(cd "$(dirname "$0")" && pwd)
cp "$W/lifted.c" "$HERE/source/lifted_gen.inc"
mkdir -p "$HERE/romfs/lift"
cp "$W/out/sfd_image.bin" "$W/out/sfd_expected.bin" "$HERE/romfs/lift/"
echo "now build: docker run --rm -u \$(id -u):\$(id -g) -v \$PWD:/src -w /src devkitpro/devkita64 make"
