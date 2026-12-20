#!/bin/sh
# nx_icon.sh [game dir]: the homebrew menu icon (256x256 jpg) from the player's own game files -> ~/warband-nx-out/pkg/icon.jpg
G=${1:-$HOME/warband_linux}
mkdir -p "$HOME/warband-nx-out/pkg"
convert "$G/Textures/main_menu_nord.dds" -resize 1280x -crop 560x560+700+0 +repage -resize 256x256 -quality 92 "$HOME/warband-nx-out/pkg/icon.jpg"
