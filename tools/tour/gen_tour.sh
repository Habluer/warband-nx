#!/bin/bash
# gen_tour.sh <battle ms> <map idle ms>: the whole tour script
D=$1; M=$2
cat <<T
# Tour Warband: start, menus, the save "wwss" (Sargoth), windows, town, custom battles
resolve 1
sample 1
menu
sample 0 1
seg main menu
wait 5000
tap 186 443
wait 3000
shot options
tap 1122 662
wait 2000
tap 186 481
wait 5000
shot credits
key Escape 100
wait 2000
endseg
T
$(dirname $0)/gen_battles.sh $D | sed '1,/^endseg$/d'
cat <<T
say load save
tap 186 328
wait 3000
tap 230 130
wait 500
sample 1
tap 993 668
load save 180
sample 0 2
cap map
wait 6000
seg map idle
wait $M
endseg
sample 1
seg window inventory
tap 662 698
wait 4000
key Escape 100
wait 2000
endseg
seg window party
tap 986 698
wait 4000
shot party
key Escape 100
wait 2000
endseg
seg window reports
tap 346 698
wait 4000
shot reports
tap 426 670
wait 2000
endseg
seg window notes
tap 502 698
wait 3000
tap 1032 692
wait 3000
shot factions
key Escape 100
wait 2000
endseg
seg window camp
tap 186 698
wait 3000
shot camp
tap 340 554
wait 2000
endseg
sample 0 5
seg map travel to Sargoth
tap 768 300
wait 15000
shot town_menu
endseg
say town walk
sample 1
tap 426 480
rel 1 120
sample 0 3
wait 2000
seg town walk
down W
wait 8000
move 300 0
wait 6000
move -600 0
wait 6000
up W
endseg
cap street
wait 6000
key Tab 150
rel 0 60
wait 3000
tap 426 672
wait 5000
shot map_back
say character window last: it corrupted the heap on the host (rglRenderer::process_render_record_main)
sample 1
seg window character
tap 820 698
wait 4000
shot character
key Escape 100
wait 2000
endseg
sample 0 6
end
T
