#!/usr/bin/env bash
# Builds SDL2 (android_port/deps/SDL2, from setup_sdk.sh) for each ABI with
# the NDK's ndk-build: build/sdl/libs/<abi>/libSDL2.so (+ libhidapi.so),
# which libmain.so links against and the APK carries.
#
#   android_port/scripts/build_sdl.sh [abi ...]   (default: arm64-v8a x86_64)
set -euo pipefail
. "$(cd "$(dirname "$0")" && pwd)/env.sh"

ABIS="${*:-arm64-v8a x86_64}"
OUT="$ANDROID_PORT/build/sdl"
# From scratch: ndk-build does not see a change of flags.
rm -rf "$OUT/obj" "$OUT/libs"
mkdir -p "$OUT/jni"
# A one-module project: SDL's own Android.mk does the work.
cat > "$OUT/jni/Application.mk" <<MK
APP_ABI := $ABIS
APP_PLATFORM := android-26
APP_STL := c++_shared
APP_OPTIM := release
APP_SUPPORT_FLEXIBLE_PAGE_SIZES := true
# SDL's asserts and logs name their source files: by SDL's own paths, not this computer's.
APP_CFLAGS := -ffile-prefix-map=$SDL_DIR=SDL2
MK
cat > "$OUT/jni/Android.mk" <<MK
include $SDL_DIR/Android.mk
MK
"$ANDROID_NDK_HOME/ndk-build" -C "$OUT" NDK_PROJECT_PATH="$OUT" APP_BUILD_SCRIPT="$OUT/jni/Android.mk" \
    NDK_APPLICATION_MK="$OUT/jni/Application.mk" -j"$(nproc)"
ls -l "$OUT"/libs/*/
