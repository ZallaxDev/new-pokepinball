# Sourced by the Android scripts: where the toolchain lives and its versions.
# ANDROID_ROOT defaults to ~/Android (setup_sdk.sh installs there).
ANDROID_PORT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
ANDROID_ROOT="${ANDROID_ROOT:-$HOME/Android}"

COMPILE_SDK=35
BUILD_TOOLS=35.0.0
NDK_VERSION=27.2.12479018
GRADLE_VERSION=8.11.1
SDL_VERSION=2.32.10
EMULATOR_IMAGE="system-images;android-35;google_apis;x86_64"
AVD_NAME=pinball_test

export ANDROID_HOME="${ANDROID_HOME:-$ANDROID_ROOT/Sdk}"
export ANDROID_SDK_ROOT="$ANDROID_HOME"
export ANDROID_NDK_HOME="$ANDROID_HOME/ndk/$NDK_VERSION"
export JAVA_HOME="${JAVA_HOME_ANDROID:-$ANDROID_ROOT/jdk-17}"
GRADLE_HOME="$ANDROID_ROOT/gradle-$GRADLE_VERSION"
SDL_DIR="$ANDROID_PORT/deps/SDL2"
export PATH="$JAVA_HOME/bin:$GRADLE_HOME/bin:$ANDROID_HOME/platform-tools:$ANDROID_HOME/emulator:$PATH"
# avdmanager may keep the virtual devices under XDG's config folder.
if [ -z "${ANDROID_AVD_HOME:-}" ] && [ -d "${XDG_CONFIG_HOME:-$HOME/.config}/.android/avd" ]; then
    export ANDROID_AVD_HOME="${XDG_CONFIG_HOME:-$HOME/.config}/.android/avd"
fi

# Whether all that build.sh needs is there (SDL2's source is in each checkout).
toolchain_ready() {
    [ -x "$JAVA_HOME/bin/java" ] && [ -d "$ANDROID_NDK_HOME" ] && [ -f "$SDL_DIR/include/SDL.h" ]
}
