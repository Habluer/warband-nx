#!/bin/bash
# gen_battles.sh <battle ms>: the menu + custom battles part of the tour
D=$1
echo "menu"; echo "seg menu"; echo "wait 3000"; echo "tap 186 443"; echo "wait 3000"; echo "shot options"; echo "tap 1122 662"; echo "wait 2000"
echo "tap 186 481"; echo "wait 5000"; echo "shot credits"; echo "key Escape 100"; echo "wait 2000"; echo "endseg"
for b in "60 190" "75 214" "100 237" "150 272"; do
  set -- $b
  echo "say battle ${1}v${1}"; echo "tap 186 405"; echo "wait 6000"; echo "tap $2 638"; echo "wait 800"; echo "tap $((826+$2)) 638"; echo "wait 800"
  if [ $1 = 60 ]; then echo "sample 1"; fi      # the battle's loading, profiled once
  echo "shot setup$1"; echo "tap 532 690"; echo "rel 1 180"
  if [ $1 = 60 ]; then echo "sample 0 4"; fi
  echo "wait 10000"
  if [ $1 = 75 ]; then      # fill_buffers' loop on one core, then on three, in the same battle
    echo "parfb 0"; echo "seg battle ${1}v${1} fill_buffers 1 core"; echo "wait $((D / 2))"; echo "endseg"
    echo "parfb 1"; echo "seg battle ${1}v${1} fill_buffers 3 cores"; echo "wait $((D / 2))"; echo "endseg"; echo "cap battle${1}"; echo "wait 6000"
  else
    echo "seg battle ${1}v${1}"; echo "wait $D"; echo "endseg"; echo "cap battle$1"; echo "wait 6000"
  fi
  if [ $1 = 100 ]; then     # GPU time by shader (the timestamps cost GPU time: a segment of its own)
    echo "gpuprog 1"; echo "seg battle ${1}v${1} GPU by shader"; echo "wait $((D / 3))"; echo "endseg"; echo "gpuprog 0"
  fi
  echo "key Tab 150"; echo "wait 3000"; echo "tap 532 464"; echo "wait 4000"; echo "tap 430 484"; echo "load exit${1} 90"; echo "wait 2000"; echo "tap 430 484"; echo "wait 2000"
done
echo "shot end"
