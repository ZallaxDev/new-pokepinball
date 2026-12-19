#!/usr/bin/env bash
# Installs what the Android build needs, without root, into ~/Android
# (override with ANDROID_ROOT): a JDK, the Android SDK command-line tools,
# platform, build tools and NDK, Gradle, and SDL2's source (into
# android_port/deps, not in git). With EMULATOR=1 also the emulator and an
# x86_64 system image for testing.
#
#   android_port/scripts/setup_sdk.sh
#   EMULATOR=1 android_port/scripts/setup_sdk.sh
set -euo pipefail

HERE="$(cd "$(dirname "$0")/.." && pwd)"
. "$HERE/scripts/env.sh"

CMDLINE_URL=https://dl.google.com/android/repository/commandlinetools-linux-13114758_latest.zip
JDK_URL=https://api.adoptium.net/v3/binary/latest/17/ga/linux/x64/jdk/hotspot/normal/eclipse
GRADLE_URL=https://services.gradle.org/distributions/gradle-$GRADLE_VERSION-bin.zip
SDL_URL=https://github.com/libsdl-org/SDL/releases/download/release-$SDL_VERSION/SDL2-$SDL_VERSION.tar.gz

mkdir -p "$ANDROID_ROOT"
DL="$ANDROID_ROOT/downloads"
mkdir -p "$DL"

fetch() { # url file
    if [ ! -s "$2" ]; then
        curl -fL --retry 3 -o "$2.part" "$1" || { echo "download failed: $1" >&2; exit 1; }
        mv -f "$2.part" "$2"
    fi
}

if [ ! -x "$JAVA_HOME/bin/java" ]; then
    fetch "$JDK_URL" "$DL/jdk17.tar.gz"
    rm -rf "$JAVA_HOME" && mkdir -p "$JAVA_HOME"
    tar -xzf "$DL/jdk17.tar.gz" -C "$JAVA_HOME" --strip-components=1
fi

if [ ! -x "$ANDROID_HOME/cmdline-tools/latest/bin/sdkmanager" ]; then
    fetch "$CMDLINE_URL" "$DL/cmdline-tools.zip"
    rm -rf "$ANDROID_HOME/cmdline-tools" && mkdir -p "$ANDROID_HOME/cmdline-tools"
    (cd "$ANDROID_HOME/cmdline-tools" && unzip -q "$DL/cmdline-tools.zip" && mv cmdline-tools latest)
fi

if [ ! -x "$GRADLE_HOME/bin/gradle" ]; then
    fetch "$GRADLE_URL" "$DL/gradle-$GRADLE_VERSION.zip"
    (cd "$ANDROID_ROOT" && unzip -q -o "$DL/gradle-$GRADLE_VERSION.zip")
fi

SDKMANAGER="$ANDROID_HOME/cmdline-tools/latest/bin/sdkmanager"
yes | "$SDKMANAGER" --licenses > /dev/null || true
PACKAGES=("platform-tools" "platforms;android-$COMPILE_SDK" "build-tools;$BUILD_TOOLS" "ndk;$NDK_VERSION")
if [ "${EMULATOR:-0}" = 1 ]; then
    PACKAGES+=("emulator" "$EMULATOR_IMAGE")
fi
"$SDKMANAGER" --install "${PACKAGES[@]}"

if [ ! -f "$SDL_DIR/include/SDL.h" ]; then
    fetch "$SDL_URL" "$DL/SDL2-$SDL_VERSION.tar.gz"
    rm -rf "$SDL_DIR" && mkdir -p "$SDL_DIR"
    tar -xzf "$DL/SDL2-$SDL_VERSION.tar.gz" -C "$SDL_DIR" --strip-components=1
fi

if [ "${EMULATOR:-0}" = 1 ] && ! "$ANDROID_HOME/cmdline-tools/latest/bin/avdmanager" list avd -c | grep -qx "$AVD_NAME"; then
    echo no | "$ANDROID_HOME/cmdline-tools/latest/bin/avdmanager" create avd -n "$AVD_NAME" \
        -k "$EMULATOR_IMAGE" -d pixel_7 --force
fi

echo "Android toolchain ready in $ANDROID_ROOT"
