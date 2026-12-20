#!/bin/bash
# Regenerate the lifted C for rglSkeleton::setup_frames_dynamic (+ get_global_quat) from YOUR copy of
# Warband 1.174 Linux, build the x86 replay harness and (optionally) verify it against a memory snapshot.
# usage: tools/lifter/gen.sh <mb_warband_linux> <workdir> [snapshot_dir]
# The disassembly and the generated C are derived from the game binary and are NOT committed.
set -e
B=$1; W=$2; SNAP=$3
HERE=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$W/out"
objdump -d -M intel --no-show-raw-insn --start-address=0xe1a930 --stop-address=0xe1e41a "$B" | grep -E '^\s+[0-9a-f]+:' > "$W/sfd.intel"
objdump -d -M intel --no-show-raw-insn --start-address=0xe21bb0 --stop-address=0xe22191 "$B" | grep -E '^\s+[0-9a-f]+:' > "$W/ggq.intel"
python3 -I "$HERE/lift.py" "$W/lifted.c" "$W/sfd.intel" "$W/ggq.intel"
cp "$HERE/lift_rt.h" "$HERE/lift_cpu.h" "$W/"
cd "$W"
for v in "F id" "P pt -DLIFT_MEM_PAGETABLE" "T tr -DLIFT_MEM_TRACE" "O of -DLIFT_MEM_OFFSET"; do
    set -- $v
    gcc -O2 -ffp-contract=off -fno-strict-aliasing -w -DLIFT_PFX=$1 $3 -c lifted.c -o l_$2.o
done
gcc -O2 -g -static-pie -fPIE -I. -o replay "$HERE/replay.c" l_id.o l_pt.o l_tr.o l_of.o -lm
[ -n "$SNAP" ] && ./replay "$SNAP" out
echo "done: $W/lifted.c, $W/replay${SNAP:+, $W/out/sfd_image.bin + sfd_expected.bin}"
