#!/bin/bash
# snap_battle.sh <hexaddr> <outdir>: 200v200 custom battle, arm a one-shot memory snapshot at <hexaddr> during melee
ADDR=$1; OUT=$2; mkdir -p $OUT/live
export DISPLAY=:78
pgrep -x Xvfb -a | grep -q ':78' || { Xvfb :78 -screen 0 1280x720x24 -nolisten tcp >/dev/null 2>&1 & sleep 1; }
for p in $(pgrep -x mb_warband_linu); do kill -9 $p; done
cd ~/warband_linux; rm -f rgl_log.txt
LD_LIBRARY_PATH=. WBPROF_DIR=$OUT/live LD_PRELOAD=$HOME/warband_tools/prof/wbprof.so setsid nohup ./mb_warband_linux > $OUT/stderr.log 2>&1 < /dev/null &
sleep 2; until grep -q 'Finished All' rgl_log.txt 2>/dev/null; do sleep 2; done; sleep 6
clk(){ xdotool mousemove $1 $2; sleep 0.3; xdotool mousedown 1; sleep 0.15; xdotool mouseup 1; }
drag(){ xdotool mousemove $1 $2; sleep 0.3; xdotool mousedown 1; sleep 0.2; for x in $(seq $1 20 $3); do xdotool mousemove $x $2; sleep 0.03; done; xdotool mousemove $3 $2; sleep 0.2; xdotool mouseup 1; sleep 0.5; }
clk 186 405; sleep 5; drag 125 637 330; drag 951 637 1160; clk 532 690; sleep 20
xdotool key F1; sleep 0.5; xdotool key F3; sleep 0.5; xdotool key F4; sleep 25
echo $ADDR > $OUT/live/arm_snap
for i in $(seq 1 120); do grep -q '\[stack\]' $OUT/live/snap/regions.txt 2>/dev/null && break; sleep 1; done
sleep 2
for p in $(pgrep -x mb_warband_linu); do kill -9 $p; done
grep wbprof $OUT/stderr.log
