#!/usr/bin/env bash
# Builds SDL2 (macos_port/deps/SDL2, from setup.sh) as a static library for
# Apple Silicon: macos_port/build/sdl/{include/SDL2,lib/libSDL2.a}, which
# macos.mk links. HIDAPI is in, for the controllers SDL drives itself (without
# libusb: macOS's own IOKit).
#
#   macos_port/scripts/build_sdl.sh
set -euo pipefail
. "$(cd "$(dirname "$0")" && pwd)/env.sh"

[ -f "$SDL_SRC/include/SDL.h" ] || { echo "no SDL2 source: run macos_port/scripts/setup.sh" >&2; exit 1; }
OUT="$MACOS_PORT/build/sdl"
OBJ="$MACOS_PORT/build/sdl-obj"
rm -rf "$OUT" "$OBJ"
cmake -S "$SDL_SRC" -B "$OBJ" \
    -DCMAKE_OSX_ARCHITECTURES=arm64 \
    -DCMAKE_OSX_DEPLOYMENT_TARGET="$MAC_MIN" \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX="$OUT" \
    -DCMAKE_INSTALL_LIBDIR=lib \
    -DCMAKE_C_FLAGS="-ffile-prefix-map=$SDL_SRC=SDL2" \
    -DSDL_SHARED=OFF \
    -DSDL_STATIC=ON \
    -DSDL_TEST=OFF \
    -DSDL_HIDAPI=ON \
    -DSDL_HIDAPI_LIBUSB=OFF
cmake --build "$OBJ" --config Release -j "$JOBS"
cmake --install "$OBJ" --config Release
ls -l "$OUT/lib/libSDL2.a"
