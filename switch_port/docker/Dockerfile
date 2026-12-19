# Build environment for the Switch port: devkitA64 + libnx, deko3d, switch-mesa,
# switch-sdl2 (from the devkitPro image) plus the host tools the decomp's asset
# pipeline needs (same set as 3ds_port/docker/Dockerfile). devkitARM is added
# for the GBA build (`make compare`), which also needs pret's agbcc in tools/agbcc.
# MinGW-w64, its zlib and SDL2's own MinGW build are for the Windows one
# (PLATFORM=win, windows.mk), and zip packs it.
FROM devkitpro/devkita64:latest
RUN dkp-pacman -Sy --noconfirm devkitARM && dkp-pacman -Scc --noconfirm
RUN apt-get update \
 && apt-get install -y --no-install-recommends build-essential libpng-dev xdelta3 jq rsync libmgba-dev pkg-config python3 python3-pil libdraco-dev git \
    gcc-mingw-w64-x86-64 binutils-mingw-w64-x86-64 libz-mingw-w64-dev zip curl ca-certificates \
 && rm -rf /var/lib/apt/lists/*
# SDL2 for MinGW, as libsdl.org publishes it (zlib licence): headers, import
# library and SDL2.dll, which the Windows ZIP carries.
ARG SDL2_VERSION=2.32.10
ARG SDL2_SHA256=83a5d74012311edc3c0d40ea6faecbe57ad692aa033fa5dc273cc937e3938ff2
RUN curl -fsSL -o /tmp/sdl2.tar.gz \
      https://github.com/libsdl-org/SDL/releases/download/release-$SDL2_VERSION/SDL2-devel-$SDL2_VERSION-mingw.tar.gz \
 && echo "$SDL2_SHA256  /tmp/sdl2.tar.gz" | sha256sum -c - \
 && mkdir -p /opt/sdl2-mingw \
 && tar xzf /tmp/sdl2.tar.gz -C /opt/sdl2-mingw --strip-components=2 SDL2-$SDL2_VERSION/x86_64-w64-mingw32 \
 && tar xzf /tmp/sdl2.tar.gz -C /opt/sdl2-mingw --strip-components=1 SDL2-$SDL2_VERSION/LICENSE.txt \
 && rm /tmp/sdl2.tar.gz
ENV DEVKITPRO=/opt/devkitpro DEVKITA64=/opt/devkitpro/devkitA64 DEVKITARM=/opt/devkitpro/devkitARM
ENV PATH=/opt/devkitpro/tools/bin:/opt/devkitpro/devkitA64/bin:$PATH
WORKDIR /work
