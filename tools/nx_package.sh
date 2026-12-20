#!/bin/bash
# nx_package.sh [--with-game <Warband 1.174 Linux folder>] : a zip to unpack at the root of the Switch's SD card.
#   without --with-game: the program only (update): switch/warband_dk.nro, switch/warband/dkshaders/, examples
#   --with-game DIR:     plus the game files from your own installation (a first install, ~1.3 GB)
# Built from the outputs in ~/warband-nx-out (nxdk/warband.nro and dkshaders/); the zip goes to
# ~/warband-nx-out/dist/. Nothing of the game is in git: the zip stays on this machine.
set -euo pipefail
O=$HOME/warband-nx-out
R=$(cd "$(dirname "$0")/.." && pwd)
GAME=
[ "${1:-}" = --with-game ] && GAME=${2:?--with-game needs the game folder}
[ -f $O/nxdk/warband.nro ] || { echo "no $O/nxdk/warband.nro: build first (make -f build/Makefile.nx DKGL=1 PAR_SKEL=1)"; exit 1; }
n=$(ls $O/dkshaders/*.dksh | wc -l)
[ "$n" -gt 300 ] || { echo "only $n shaders in $O/dkshaders"; exit 1; }
if [ -n "$GAME" ]; then
    for f in mb_warband_linux Data Modules Textures CommonRes Sounds languages; do
        [ -e "$GAME/$f" ] || { echo "$GAME/$f missing: not a Warband 1.174 Linux folder"; exit 1; }
    done
fi
ver=$(git -C $R log -1 --format=%cd-%h --date=format:%Y%m%d)
name=warband-nx-$ver${GAME:+-full}
T=$(mktemp -d); trap 'rm -rf $T' EXIT
W=$T/switch/warband
mkdir -p $W/dkshaders
cp $O/nxdk/warband.nro $T/switch/warband_dk.nro
cp $O/dkshaders/*.dksh $O/dkshaders/*.bin $W/dkshaders/ 2>/dev/null || cp $O/dkshaders/*.dksh $W/dkshaders/
cp $R/docs/INSTALL.md $W/INSTALL.md
echo "$name" > $W/VERSION.txt
if [ -n "$GAME" ]; then
    # everything the game reads; not the Linux libraries, launch scripts, Steam files or the old GL shaders
    (cd "$GAME" && tar cf - --exclude='*.so*' --exclude='*.sh' --exclude=installscript.vdf --exclude=steam_appid.txt \
        --exclude=rgl_log.txt --exclude=mbw_config_linux --exclude=GLShaders .) | (cd $W && tar xf -)
fi
mkdir -p $O/dist
rm -f $O/dist/$name.zip
# python's zipfile: no zip tool needed; textures and shaders barely compress, so stored except text
python3 - "$T" "$O/dist/$name.zip" <<'PY'
import os, sys, zipfile
root, out = sys.argv[1:3]
with zipfile.ZipFile(out, 'w') as z:
    for d, _, fs in os.walk(os.path.join(root, 'switch')):
        for f in sorted(fs):
            p = os.path.join(d, f)
            text = f.endswith(('.txt', '.cfg', '.md', '.ini', '.xml', '.csv'))
            z.write(p, os.path.relpath(p, root), zipfile.ZIP_DEFLATED if text else zipfile.ZIP_STORED)
PY
echo "$O/dist/$name.zip: $(du -h $O/dist/$name.zip | cut -f1), $n shaders${GAME:+, game files from $GAME}"
echo "unpack at the root of the SD card (it makes /switch/warband_dk.nro and /switch/warband/)"
