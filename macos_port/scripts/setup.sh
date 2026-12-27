#!/usr/bin/env bash
# Downloads what the macOS build needs and Xcode does not bring, into
# macos_port/deps (not in git): SDL2's source and Khronos' OpenGL headers
# (Apple's SDK has no GL/glcorearb.h). Each file is checked against its
# SHA-256. build.sh runs it.
#
#   macos_port/scripts/setup.sh
set -euo pipefail
. "$(cd "$(dirname "$0")" && pwd)/env.sh"

fetch_sdl

GL=https://raw.githubusercontent.com/KhronosGroup/OpenGL-Registry/$GL_REGISTRY/api
EGL=https://raw.githubusercontent.com/KhronosGroup/EGL-Registry/$EGL_REGISTRY/api
fetch "$KHRONOS_DIR/GL/glcorearb.h" 65fae555a8b3b5709099837001e0c14228b3e45651e2d0fa2ad22649833921e1 "$GL/GL/glcorearb.h"
fetch "$KHRONOS_DIR/KHR/khrplatform.h" 7b1e01aaa7ad8f6fc34b5c7bdf79ebf5189bb09e2c4d2e79fc5d350623d11e83 \
    "$EGL/KHR/khrplatform.h"
