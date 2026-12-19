#!/usr/bin/env bash
# Play the Linux build (switch_port/build/host/pinballnx), for a desktop
# launcher: its save and settings in ~/.local/share/pokepinball, apart from
# switch_port/build/host_sd (test runs: input scripts, frame dumps).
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
DATA="${PINBALL_DATA_DIR:-${XDG_DATA_HOME:-$HOME/.local/share}/pokepinball}"
mkdir -p "$DATA"
make -C "$REPO/switch_port" PLATFORM=host -j"$(nproc)" > "$DATA/build.log" 2>&1 || [ -x "$BIN" ]
cd "$REPO"
# The window's app id, matching the launcher entry's StartupWMClass.
export SDL_APP_ID=pokepinball SDL_VIDEO_X11_WMCLASS=pokepinball SDL_VIDEO_WAYLAND_WMCLASS=pokepinball
PINBALL_DATA_DIR="$DATA" exec "$BIN" "$@"
