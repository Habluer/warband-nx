# aarch64 Linux cross toolchain + arm64 SDL2/GL/GLEW + qemu-user: run the AArch64 build of the lifted game
# on the x86 server (tools/a64/run.sh)
FROM debian:trixie
RUN dpkg --add-architecture arm64 && apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
    gcc-aarch64-linux-gnu g++-aarch64-linux-gnu make qemu-user gdb-multiarch \
    libsdl2-dev:arm64 libgl-dev:arm64 libglew-dev:arm64 libgl1-mesa-dri:arm64 libglx-mesa0:arm64 \
    && rm -rf /var/lib/apt/lists/*
