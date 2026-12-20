#!/bin/bash
# tools/a64/run.sh [build|run|all] [seconds] : AArch64 Linux build of the lifted game (Switch ABI shims,
# WN_DYNIMG) in the wn-a64 container (tools/a64/Dockerfile), then a run under qemu-user on Xvfb :78
# (GL: Mesa llvmpipe for arm64). Output: ~/warband-nx-out/a64/run/{stderr.log,rgl_log.txt,shot.png}.
set -e
WHAT=${1:-all}; T=${2:-600}
R=$(cd "$(dirname "$0")/../.." && pwd)
O=~/warband-nx-out/a64
DK="docker run --rm -u $(id -u):$(id -g) -e HOME=$HOME -v $HOME:$HOME -v /tmp/.X11-unix:/tmp/.X11-unix -e DISPLAY=${DISPLAY_TEST:-:78}"
if [ $WHAT = build ] || [ $WHAT = all ]; then
    $DK -w $R wn-a64 make -C build MODE=a64 OUT=$O -j${JOBS:-8} > $O.build.log 2>&1 || { tail -30 $O.build.log; echo BUILD FAILED; exit 1; }
fi
if [ $WHAT = run ] || [ $WHAT = all ]; then
    mkdir -p $O/run; rm -f ~/warband_linux/rgl_log.txt
    $DK --name wn-a64-run -w $HOME/warband_linux -e WN_ELF=./mb_warband_linux -e WN_VERBOSE=1 -e QEMU_STACK_SIZE=268435456 \
        -e LIBGL_ALWAYS_SOFTWARE=1 wn-a64 timeout $T qemu-aarch64 $O/wb_lifted > $O/run/stderr.log 2>&1 &
    P=$!
    for i in $(seq $T); do
        sleep 1
        kill -0 $P 2>/dev/null || break
        grep -q 'Finished All' ~/warband_linux/rgl_log.txt 2>/dev/null && { sleep 60; break; }
    done
    DISPLAY=${DISPLAY_TEST:-:78} import -window root $O/run/shot.png 2>/dev/null || true
    docker kill wn-a64-run >/dev/null 2>&1 || true; wait $P 2>/dev/null || true
    cp ~/warband_linux/rgl_log.txt $O/run/ 2>/dev/null || true
    echo "== stderr"; grep -v "^\[wn\] indirect" $O/run/stderr.log | tail -25
    echo "== rgl_log"; tail -8 $O/run/rgl_log.txt 2>/dev/null
fi
