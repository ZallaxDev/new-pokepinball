#!/usr/bin/env bash
# The checks every change has to pass before it is merged.
#   switch_port/scripts/check.sh
#  1. The Linux build compiles.
#  2. The recorded games of both tables (in landscape and portrait) and of the
#     six bonus boards run to the end without an error, the screen not blank.
#  3. The game's own picture (frame_*.bmp: the GBA's, before any remastering)
#     is the recorded one, check_frames.sha256: logic and physics did not move.
#  4. The GBA build still matches the ROM, when its sources differ from main's
#     or it is not built yet (a new worktree: the first run takes longer).
# It does not see whether the remastered picture is right: look at that yourself.
#
# Needs: the Linux build's dependencies (SDL2, zlib, libcurl, Python 3 with
# Pillow and NumPy, Blender on PATH), Docker with the build image
# (switch_port/docker/Dockerfile) for the GBA build, and agbcc in tools/agbcc.
#
# In a repository without the decompilation beside switch_port/ (the public
# one), it makes it first in build/upstream (upstream_bootstrap.py) and runs
# there, with the build that reads the player's ROM (ROM_DATA=import): the ROM
# is the one the GBA build makes, imported once. That build downloads the 3D
# Pokémon; MODELS_PACK=FILE gives it the published models.pack instead (the one
# switch_port/models.lock pins: the game takes no other). Without it, the
# recorded games are not run and the script ends with status 2: not passed.
set -uo pipefail
REPO="$(cd "$(dirname "$0")/../.." && pwd)"
if [ ! -d "$REPO/src" ] && [ -f "$REPO/upstream.lock" ]; then
    python3 "$REPO/switch_port/scripts/upstream_bootstrap.py" || exit 1
    agbcc="$REPO/build/upstream/tools/agbcc"
    if [ ! -e "$agbcc/bin/agbcc" ] && [ -e "$REPO/tools/agbcc/bin/agbcc" ]; then
        mkdir -p "$agbcc" && cp -r "$REPO/tools/agbcc/." "$agbcc/"
    fi
    [ -z "${MODELS_PACK:-}" ] || MODELS_PACK="$(realpath "$MODELS_PACK")"
    export MODELS_PACK
    CHECK_ROM_DATA=import exec bash "$REPO/build/upstream/switch_port/scripts/check.sh" "$@"
fi
IMPORT="${CHECK_ROM_DATA:-}"
GAME="$REPO/switch_port/build/host${IMPORT:+-import}/pinballnx"
EXPECTED="$REPO/switch_port/scripts/check_frames.sha256"
FRAMES=1000,1700,2400,2900,4200,5000,6000,7000
LAST=7000
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
cd "$REPO" || exit 1
FAILED=()
fail() { FAILED+=("$1"); echo "FAILED: $1"; }

# NAME SCRIPT SIZE [PINBALL_DEBUG]: its frames are recorded as SCRIPT, or as
# the bonus board that PINBALL_DEBUG enters.
play() {
    local recorded="${4:+${4#*:}}"
    recorded="${recorded:-$2}"
    local dir="$TMP/$1" status
    mkdir "$dir"
    [ -z "$IMPORT" ] || cp "$TMP/import/game.pack" "$dir/"
    (cd "$dir" && LANG=C PINBALL_DEBUG="${4:-}" PINBALL_HEADLESS=1 PINBALL_DATA_DIR="$dir" PINBALL_SIZE="$3" \
        PINBALL_EXIT_FRAME=$((LAST + 1)) timeout 120 "$GAME" save=0 gameboy_asked=1 "script=@$2" "dump=$FRAMES" \
        >"$dir/out" 2>"$dir/err")
    status=$?
    if [ $status -ne 0 ]; then
        fail "$1: the game ended with status $status"
        tail -n 15 "$dir/err"
        return
    fi
    if grep -h '^\[error\]' "$dir/err"; then fail "$1: errors in the log"; fi
    python3 -I - "$dir" "$FRAMES" <<'PY' || fail "$1: a screen is missing or blank"
import os, sys
folder, bad = sys.argv[1], 0
for n in sys.argv[2].split(','):
    path = f'{folder}/screen_{int(n):05d}.bmp'
    if not os.path.exists(path):
        print(f'{path}: missing'); bad = 1
    elif len(set(open(path, 'rb').read()[54:])) < 16:
        print(f'{path}: blank'); bad = 1
sys.exit(bad)
PY
    if ! (cd "$dir" && grep " $recorded/" "$EXPECTED" | sed "s# $recorded/# #" | sha256sum --check --strict --quiet 2>&1); then
        fail "$1: the game's own picture is not the recorded one"
        echo "  Logic, physics or the menus' timing changed. If the task is meant to change it, do not"
        echo "  edit check_frames.sha256 to pass: show the maintainer why, and record it again if they agree."
    fi
}

# The import build's data: the ROM the GBA build made, read once into a
# game.pack that every recorded game then uses, and the models.pack beside the
# game, where a download leaves it.
import_rom() {
    local pack="$TMP/import"
    mkdir -p "$pack"
    echo "== Import of $ROM"
    (cd "$pack" && PINBALL_HEADLESS=1 PINBALL_DATA_DIR="$pack" PINBALL_EXIT_FRAME=1 timeout 300 "$GAME" save=0 \
        language=0 "rom=$REPO/$ROM" >"$pack/out" 2>"$pack/err")
    if [ ! -f "$pack/game.pack" ]; then
        fail "the import of $ROM"
        grep -F '[error]' "$pack/err" | tail -n 15
        return 1
    fi
    if [ -z "${MODELS_PACK:-}" ] || [ ! -f "$MODELS_PACK" ]; then
        NOT_RUN="the recorded games (no MODELS_PACK)"
        echo "$NOT_RUN"
        return 1
    fi
    cp "$MODELS_PACK" "$(dirname "$GAME")/models.pack"
}

# First: the Linux build takes the art converted by the GBA one, and the intro
# from its ROM. A new worktree has neither, nor agbcc, which is not in git.
ROM=pokepinballrs.gba
MAIN="$(dirname "$(git rev-parse --path-format=absolute --git-common-dir)")"
if [ ! -e tools/agbcc/bin/agbcc ] && [ -e "$MAIN/tools/agbcc/bin/agbcc" ]; then
    cp -r "$MAIN/tools/agbcc" tools/
fi
GBA_PATHS=(src include data asm sound graphics constants Makefile)
if [ ! -f $ROM ] || ! git diff --quiet "$(git merge-base HEAD main)" -- "${GBA_PATHS[@]}" 2>/dev/null \
    || [ -n "$(git ls-files --others --exclude-standard -- src include data asm)" ]; then
    echo "== GBA build"
    # A wrong ROM must not stay for the Linux build.
    [ -f $ROM ] && cp -p $ROM "$TMP/good.gba"
    if ! switch_port/docker/dk.sh "make -j$(nproc) compare" >"$TMP/gba.log" 2>&1; then
        fail "the GBA build does not match the ROM"
        grep -E 'error: |Error [0-9]|FAILED|No such file' "$TMP/gba.log" | cut -c1-300 | tail -n 15
        if [ -f "$TMP/good.gba" ]; then mv "$TMP/good.gba" $ROM; else rm -f $ROM; fi
    fi
fi

echo "== Screen rotation geometry"
if ! "${CC:-cc}" -std=c99 -Wall -Wextra -Werror -I switch_port/include \
    switch_port/scripts/screen_rotation_test.c -lm -o "$TMP/screen_rotation_test" || ! "$TMP/screen_rotation_test"; then
    fail "screen rotation geometry"
fi
# Exercise the handheld controller branch without requiring the Switch SDK.
if ! "${CC:-cc}" -std=c99 -Wall -Wextra -Werror -D__SWITCH__ -I switch_port/include \
    switch_port/scripts/screen_rotation_test.c -lm -o "$TMP/screen_rotation_switch_test" || ! "$TMP/screen_rotation_switch_test"; then
    fail "Switch handheld controller rotation"
fi

echo "== Linux build${IMPORT:+ (ROM_DATA=import)}"
if make -C switch_port PLATFORM=host ${IMPORT:+ROM_DATA=import} "-j$(nproc)" >"$TMP/build.log" 2>&1; then
    if [ -n "$IMPORT" ] && ! import_rom; then
        :
    else
    echo "== Recorded games"
    play ruby soak_ruby 640x360
    play sapphire play_sapphire 640x360
    play ruby-portrait soak_ruby 360x640
    play sapphire-portrait play_sapphire 360x640
    for board in kecleon dusclops kyogre groudon rayquaza spheal; do
        play $board soak_ruby 640x360 1700:$board
    done
    fi
else
    fail "the Linux build"
    grep -nE 'error: |Error:|Error [0-9]|undefined reference|No such file' "$TMP/build.log" | cut -c1-300 | head -n 30
fi

echo
if [ ${#FAILED[@]} -gt 0 ]; then
    printf 'Failed: %s\n' "${FAILED[@]}"
    exit 1
fi
if [ -n "${NOT_RUN:-}" ]; then
    echo "Not passed: $NOT_RUN"
    exit 2
fi
echo "All checks passed."
