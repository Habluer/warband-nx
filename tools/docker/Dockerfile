# Host-side tools of build.sh: the lifter (Python + capstone + pyelftools), the packs (zstd), and the patched uam
# shader compiler (meson/ninja, see tools/uam). The Switch code itself is built in devkitpro/devkita64.
FROM debian:bookworm-slim
RUN apt-get update && apt-get install -y --no-install-recommends \
        python3 python3-pip libzstd1 meson ninja-build bison flex python3-mako g++ pkg-config git ca-certificates patch \
    && rm -rf /var/lib/apt/lists/* \
    && pip3 install --no-cache-dir --break-system-packages capstone==5.0.9 pyelftools==0.33
