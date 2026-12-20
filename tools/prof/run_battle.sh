#!/bin/bash
# run_battle.sh <battle_size 0..1> <out_dir> : launch Warband with wbprof, custom battle 200v200, charge, profile 40 s
BS=$1; OUT=$2; mkdir -p $OUT/live
export DISPLAY=:78
for p in $(pgrep -x mb_warband_linu); do kill -9 $p; done; sleep 1
sed -i "s/^battle_size = .*/battle_size = $BS/" ~/.mbwarband/rgl_config.txt
cd ~/warband_linux; rm -f rgl_log.txt
LD_LIBRARY_PATH=. WBPROF_DIR=$OUT/live LD_PRELOAD=$HOME/warband_tools/prof/wbprof.so setsid nohup ./mb_warband_linux > $OUT/stderr.log 2>&1 < /dev/null &
sleep 2; until grep -q 'Finished All' rgl_log.txt 2>/dev/null; do sleep 2; done; sleep 6
P=$(pgrep -n -x mb_warband_linu)
clk(){ xdotool mousemove $1 $2; sleep 0.3; xdotool mousedown 1; sleep 0.15; xdotool mouseup 1; }
drag(){ xdotool mousemove $1 $2; sleep 0.3; xdotool mousedown 1; sleep 0.2; for x in $(seq $1 20 $3); do xdotool mousemove $x $2; sleep 0.03; done; xdotool mousemove $3 $2; sleep 0.2; xdotool mouseup 1; sleep 0.5; }
clk 186 405; sleep 5; [ "$NODRAG" = 1 ] || { drag 125 637 330; drag 951 637 1160; }; clk 532 690; sleep 20
touch $OUT/live/dump; sleep 1
xdotool key F1; sleep 0.5; xdotool key F3; sleep 0.5; xdotool key F4; sleep 30
touch $OUT/live/dump; sleep 1
for t in /proc/$P/task/*; do echo "$(basename $t) $(awk '{print $14+$15}' $t/stat)"; done > $OUT/t0.txt
sleep 40
for t in /proc/$P/task/*; do echo "$(basename $t) $(cat $t/comm) $(awk '{print $14+$15}' $t/stat)"; done > $OUT/t1.txt
touch $OUT/live/dump; sleep 1; cp $OUT/live/{frames.txt,samples.bin,tids.bin,threads.txt,maps.txt} $OUT/
grep -E 'VmHWM|VmRSS' /proc/$P/status > $OUT/mem.txt
import -window root $OUT/shot.png
kill -9 $P
