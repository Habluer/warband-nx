#!/bin/bash
# measure.sh <exe|orig> <label> : custom battle (25v25, or 200v200 with BIG=1) + charge; per-thread CPU ms per frame over a 30 s window
EXE=$1; L=$2; export DISPLAY=:78
cd ~/warband_linux; rm -f rgl_log.txt
PRE=/tmp/claude-1000/swapcount.so
if [ "$EXE" = orig ]; then LD_PRELOAD=$PRE LD_LIBRARY_PATH=. setsid ./mb_warband_linux > /tmp/claude-1000/m_$L.log 2>&1 < /dev/null &
else LD_PRELOAD=$PRE WN_ELF=./mb_warband_linux LD_LIBRARY_PATH=. setsid $EXE > /tmp/claude-1000/m_$L.log 2>&1 < /dev/null & fi
P=$!
for i in $(seq 150); do grep -q 'Finished All' rgl_log.txt 2>/dev/null && break; sleep 1; done; sleep 6
clk(){ xdotool mousemove $1 $2; sleep 0.3; xdotool mousedown 1; sleep 0.15; xdotool mouseup 1; }
drag(){ xdotool mousemove $1 $2; sleep 0.3; xdotool mousedown 1; sleep 0.2; for x in $(seq $1 20 $3); do xdotool mousemove $x $2; sleep 0.03; done; xdotool mousemove $3 $2; sleep 0.2; xdotool mouseup 1; sleep 0.5; }
clk 186 405; sleep 5
[ "$BIG" = 1 ] && { drag 125 637 330; drag 951 637 1160; }
clk 532 690; sleep 15
xdotool key F1; sleep 0.5; xdotool key F3; sleep 0.5; xdotool key F4; sleep 10
snap(){ for t in /proc/$P/task/*; do echo "$(basename $t) $(cat $t/comm | tr ' ' _) $(awk '{print $14+$15}' $t/stat)"; done; }
F0=$(cat /tmp/swapcount.$P); snap > /tmp/claude-1000/t0_$L.txt; T0=$(date +%s.%N)
sleep 30
F1=$(cat /tmp/swapcount.$P); snap > /tmp/claude-1000/t1_$L.txt; T1=$(date +%s.%N)
kill $P; sleep 3; kill -9 $P 2>/dev/null
python3 - "$L" "$F0" "$F1" "$T0" "$T1" <<'PY'
import sys
L,F0,F1,T0,T1=sys.argv[1],int(sys.argv[2]),int(sys.argv[3]),float(sys.argv[4]),float(sys.argv[5])
a={l.split()[0]:(l.split()[1],int(l.split()[2])) for l in open(f'/tmp/claude-1000/t0_{L}.txt')}
b={l.split()[0]:(l.split()[1],int(l.split()[2])) for l in open(f'/tmp/claude-1000/t1_{L}.txt')}
fr=F1-F0; hz=100.0
rows=sorted(((b[t][1]-a[t][1], t, b[t][0]) for t in b if t in a and not b[t][0].startswith('llvmpipe')), reverse=True)[:4]
print(f'{L}: {fr} frames in {T1-T0:.1f}s = {fr/(T1-T0):.1f} fps')
for d,t,c in rows: print(f'  tid {t} {c:16s} {d/hz*1000/fr:7.2f} ms CPU/frame  ({d/hz/(T1-T0)*100:5.1f}% of a core)')
PY
