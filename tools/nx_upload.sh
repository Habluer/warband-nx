#!/bin/bash
# nx_upload.sh : copy the lifted game + the user's game files to sdmc:/switch/warband/ over DBI FTP.
# env: SWITCH_FTP=host:port, SWITCH_FTP_USER, SWITCH_FTP_PASS (never stored)
set -e
G=~/warband_linux
T=/switch/warband
D=$(dirname "$0")
python3 $D/nx_sync.py /switch ~/warband-nx-out/nx/warband.nro
python3 $D/nx_sync.py $T $G/mb_warband_linux $G/CommonRes $G/Data $G/GLShaders $G/GLShadersOptimized \
    $G/Modules $G/Sounds $G/Textures $G/languages $G/music
# options: the PC copy's rgl_config.txt (antialiasing=0)
python3 $D/nx_sync.py $T/home/.mbwarband ~/.mbwarband/rgl_config.txt
