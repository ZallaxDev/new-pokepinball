# Sourced by the macOS scripts: where things are, versions, pins and the
# downloads. macOS's bash is 3.2: nothing newer in these scripts.
MACOS_PORT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
ROOT="$(cd "$MACOS_PORT/.." && pwd)"

MAC_MIN=11.0

DEPS="$MACOS_PORT/deps"
SDL_VERSION=2.32.10
SDL_SHA256=5f5993c530f084535c65a6879e9b26ad441169b3e25d789d83287040a9ca5165
SDL_SRC="$DEPS/SDL2"
# Khronos' registries, at one commit each.
GL_REGISTRY=6af574a14089ccfee87efe230ebcdd8742859813
EGL_REGISTRY=aa39a34729e6d20b0b982e279c351976a5c91075
KHRONOS_DIR="$DEPS/khronos"

JOBS="${JOBS:-$(sysctl -n hw.ncpu 2>/dev/null || echo 4)}"

sum_of() { # file
    if command -v shasum >/dev/null; then shasum -a 256 "$1"; else sha256sum "$1"; fi | cut -d' ' -f1
}

fetch() { # file sha256 url
    if [ -f "$1" ] && [ "$(sum_of "$1")" = "$2" ]; then
        return 0
    fi
    mkdir -p "$(dirname "$1")"
    curl -fL --retry 3 -o "$1.part" "$3" || { echo "download failed: $3" >&2; exit 1; }
    if [ "$(sum_of "$1.part")" != "$2" ]; then
        rm -f "$1.part"
        echo "wrong checksum: $3" >&2
        exit 1
    fi
    mv -f "$1.part" "$1"
}

fetch_sdl() { # SDL2's source in $SDL_SRC
    local tar="$DEPS/dl/SDL2-$SDL_VERSION.tar.gz"

    fetch "$tar" "$SDL_SHA256" \
        "https://github.com/libsdl-org/SDL/releases/download/release-$SDL_VERSION/SDL2-$SDL_VERSION.tar.gz"
    if [ ! -f "$SDL_SRC/include/SDL.h" ]; then
        rm -rf "$SDL_SRC"
        mkdir -p "$SDL_SRC"
        tar -xzf "$tar" -C "$SDL_SRC" --strip-components=1
    fi
}
