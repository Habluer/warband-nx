#!/bin/bash
# tourrun.sh <exe> <tour script> <outdir> [timeout_s]: one tour on Xvfb :78 with a screenshot at each "tour shot"
EXE=$1; SCR=$2; R=$3; T=${4:-1500}
mkdir -p "$R/shots"; rm -f "$R"/shots/*.png "$R"/tour_result.txt
cp "$SCR" "$R/tour.txt"
export DISPLAY=:78 HOME=$HOME/warband-nx-out/tourhome
cd "${WARBAND_DIR:?set WARBAND_DIR to your Warband 1.174 Linux folder}"
WN_ELF=./mb_warband_linux LD_LIBRARY_PATH=. SDL_AUDIODRIVER=dummy WN_TOUR=$R/tour.txt timeout $T $EXE > "$R/stderr.log" 2>&1 < /dev/null &
P=$!
n=0
tail -n +1 -F "$R/stderr.log" 2>/dev/null | while read -r l; do
  case "$l" in
    *"tour shot "*) n=$((n+1)); lab=$(echo "${l#*tour shot }" | tr ' /' '__'); import -window root "$R/shots/$(printf %02d $n)_$lab.png";;
  esac
  kill -0 $P 2>/dev/null || break
done &
W=$!
wait $P; echo "rc=$?"; sleep 1; kill $W 2>/dev/null; pkill -P $W 2>/dev/null
grep "tour:" "$R/stderr.log" | tail -40
