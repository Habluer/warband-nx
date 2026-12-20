#!/bin/bash
# lifted_battle.sh <exe> <outdir> [seconds]: start the (lifted or original) game on Xvfb :78, open Custom Battle,
# start it, take screenshots.  exe = path to wb_lifted, or "orig" for the original binary.
EXE=$1; OUT=$2; T=${3:-30}; mkdir -p $OUT
export DISPLAY=${DISPLAY_TEST:-:78}
cd ~/warband_linux; rm -f rgl_log.txt
if [ "$EXE" = orig ]; then LD_LIBRARY_PATH=. setsid ./mb_warband_linux > $OUT/stderr.log 2>&1 < /dev/null &
else WN_ELF=./mb_warband_linux LD_LIBRARY_PATH=. setsid $EXE > $OUT/stderr.log 2>&1 < /dev/null & fi
P=$!
for i in $(seq 120); do grep -q 'Finished All' rgl_log.txt 2>/dev/null && break; sleep 1; done; sleep 6
clk(){ xdotool mousemove $1 $2; sleep 0.3; xdotool mousedown 1; sleep 0.15; xdotool mouseup 1; }
import -window root $OUT/1_menu.png
clk 186 405; sleep 5; import -window root $OUT/2_custom.png
clk 532 690; sleep $T; import -window root $OUT/3_battle.png
xdotool key F1; sleep 0.5; xdotool key F3; sleep 0.5; xdotool key F4; sleep 15
import -window root $OUT/4_charge.png
grep -E 'VmHWM|VmRSS' /proc/$P/status > $OUT/mem.txt 2>/dev/null
kill $P; sleep 3; kill -9 $P 2>/dev/null
tail -5 rgl_log.txt > $OUT/rgl_tail.txt
