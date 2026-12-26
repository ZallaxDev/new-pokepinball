#!/usr/bin/env bash
# Builds the Android APK: SDL2 and the game (switch_port/Makefile,
# PLATFORM=android) for each ABI, the bundled packs and the icon, then
# Gradle. The game's assets must be built first, as for the other ports
# (the ROM with `make`, the host build for boards.pack).
#
#   android_port/scripts/build.sh                 debug APK, arm64-v8a + x86_64
#   ABIS=arm64-v8a android_port/scripts/build.sh  phones only (faster)
#   VARIANT=release android_port/scripts/build.sh
#   ROM_DATA=import android_port/scripts/build.sh   without the game's data: it
#                                                 asks for the player's ROM
#   APP_ID=dev.zallax.trial android_port/scripts/build.sh   beside the installed
#                                                 game, which it does not touch
#
# Output: android_port/build/new-pokepinball-<variant>.apk (-import-<variant>)
set -euo pipefail
. "$(cd "$(dirname "$0")" && pwd)/env.sh"

ABIS="${ABIS:-arm64-v8a x86_64}"
VARIANT="${VARIANT:-debug}"
ROOT="$(cd "$ANDROID_PORT/.." && pwd)"
JOBS="${JOBS:-$(nproc)}"
export ROM_DATA="${ROM_DATA:-embed}" # (app/build.gradle reads it too)
SUFFIX=""
[ "$ROM_DATA" = embed ] || SUFFIX="-$ROM_DATA"
# (ONLINE: as in switch_port/Makefile, which has it from here too.)
export ONLINE="${ONLINE:-}"
[ -z "$ONLINE" ] || SUFFIX="$SUFFIX-online"
case "$ONLINE" in "" | 1) ;; *) SUFFIX="$SUFFIX-$ONLINE" ;; esac

toolchain_ready || { echo "toolchain missing: run android_port/scripts/setup_sdk.sh" >&2; exit 1; }

# SDL2, once per set of ABIs, and again when build_sdl.sh changes.
for abi in $ABIS; do
    lib="$ANDROID_PORT/build/sdl/libs/$abi/libSDL2.so"
    [ "$lib" -nt "$ANDROID_PORT/scripts/build_sdl.sh" ] || { "$ANDROID_PORT/scripts/build_sdl.sh" $ABIS; break; }
done

# The boards' 3D models: switch_port/Makefile makes them (Blender) or stops.

# The field select's board pictures come from the host build (as for the NRO).
if [ "$ROM_DATA" = embed ] && [ ! -f "$ROOT/switch_port/build/host/boards.pack" ]; then
    echo "note: no switch_port/build/host/boards.pack (make -C switch_port PLATFORM=host): plain cards" >&2
fi

APK_OUT="$ANDROID_PORT/build/new-pokepinball$SUFFIX-$VARIANT.apk"
rm -f "$APK_OUT" # (never an earlier build's, if this one fails)
rm -rf "$ANDROID_PORT/build/jniLibs"
for abi in $ABIS; do
    make -C "$ROOT/switch_port" PLATFORM=android ANDROID_ABI="$abi" ROM_DATA="$ROM_DATA" -j"$JOBS"
    mkdir -p "$ANDROID_PORT/build/jniLibs/$abi"
    cp "$ROOT/switch_port/build/android-$abi$SUFFIX/libmain.so" "$ANDROID_PORT/build/sdl/libs/$abi/libSDL2.so" \
        "$ANDROID_PORT/build/sdl/libs/$abi/libc++_shared.so" "$ANDROID_PORT/build/jniLibs/$abi/"
    # DWARF stays in switch_port/build (ndk-stack, addr2line); the APK keeps
    # the symbol table only, so crash backtraces still name functions.
    "$ANDROID_NDK_HOME/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-strip" --strip-debug \
        "$ANDROID_PORT/build/jniLibs/$abi/libmain.so"
done

rm -rf "$ANDROID_PORT/build/res"
python3 "$ROOT/switch_port/scripts/make_icons.py" android "$ANDROID_PORT/build/res"

cd "$ANDROID_PORT"
TASK="assemble${VARIANT^}"
# Gradle repacks in place and leaves the old libraries' room as dead bytes
# (167 MB once): always pack from nothing.
rm -rf "$ANDROID_PORT/app/build/outputs/apk/$VARIANT"
gradle --no-daemon -q "$TASK"
APK="$(ls "$ANDROID_PORT/app/build/outputs/apk/$VARIANT/"*.apk | head -1)"
cp "$APK" "$APK_OUT"
ls -l "$APK_OUT"
