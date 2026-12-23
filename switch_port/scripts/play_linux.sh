#!/usr/bin/env bash
# Play the Linux build (switch_port/build/host/pinballnx), for a desktop
# launcher: its save and settings in ~/.local/share/new-pokepinball (the
# AppImage's folder too), apart from switch_port/build/host_sd (test runs:
# input scripts, frame dumps). The first time, the game copies the folder the
# launcher used before, ~/.local/share/pokepinball, which it leaves as it was.
# Brings the build up to date first (quick when nothing changed), so the
# launcher plays what the checkout has; if that fails, the last build runs.
#
#   play_linux.sh          this checkout as it is
#   play_linux.sh --main   main as it is now: for a worktree kept for playing
#                          (git worktree add --detach DIR main), so that no other
#                          checkout's branch matters. One on a branch is left alone.
set -euo pipefail
REPO="$(cd "$(dirname "$0")/../.." && pwd)"
if [ "${1:-}" = --main ]; then
    shift
    if git -C "$REPO" symbolic-ref -q HEAD > /dev/null; then
        echo "$REPO is on a branch: not moved to main" >&2
    else
        git -C "$REPO" checkout -q --detach main || echo "$REPO: could not move to main" >&2
    fi
    exec "$0" "$@" # main's own version of this script
fi
BIN="$REPO/switch_port/build/host/pinballnx"
SHARE="${XDG_DATA_HOME:-$HOME/.local/share}"
if [ -z "${PINBALL_DATA_DIR:-}" ]; then
    export PINBALL_DATA_DIR="$SHARE/new-pokepinball" PINBALL_OLD_DATA_DIR="$SHARE/pokepinball"
fi
# The build's log outside the data folder: the game makes that folder, copying
# the old one into it when it is missing (nx_platform.c).
LOGS="${XDG_CACHE_HOME:-$HOME/.cache}/new-pokepinball"
mkdir -p "$LOGS"
make -C "$REPO/switch_port" PLATFORM=host -j"$(nproc)" > "$LOGS/build.log" 2>&1 || [ -x "$BIN" ]
cd "$REPO"
# The window's app id, matching the launcher entry's StartupWMClass (the id
# launcher entries made before the public name have).
export SDL_APP_ID=pokepinball SDL_VIDEO_X11_WMCLASS=pokepinball SDL_VIDEO_WAYLAND_WMCLASS=pokepinball
exec "$BIN" "$@"
