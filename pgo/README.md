# PGO profile

`profile.tar.gz` is the profile-guided-optimisation profile of the release build: 101 GCC `.gcda` files (GCC 15.2,
devkitA64 r29.2, the Docker image pinned in `build.sh`), recorded on a Switch while the built-in benchmark played
60 vs 60 and 100 vs 100 battles. They hold only execution counters and checksums of the recompiled functions, no
code and no game data. `build.sh` unpacks them next to the objects of the deko3d build, where GCC looks for them.

The profile fits the code `build.sh` generates from the Linux 1.174 binary together with the sources of this
repository. After you change the code, GCC keeps using the profile where it still matches; record a new one with
`./build.sh WARBAND_DIR --pgo-gen` (see [docs/BUILDING.md](../docs/BUILDING.md)).
