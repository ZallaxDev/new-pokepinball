#!/usr/bin/env bash
# The Linux AppImage (linux.mk) tried as a player gets it: built in its Docker
# image, and run as it is, with a HOME of its own (its data has to land in
# ~/.local/share/new-pokepinball, never PINBALL_DATA_DIR):
#  1. With import (the default), the first start shows the ROM screen; the ROM
#     is imported as on a first run.
#  2. The recorded games of check.sh, both tables in both orientations and the
#     six bonus boards: the game's own picture (frame_*.bmp) has to be the one
#     check_frames.sha256 has, the screens not blank, the log without errors.
#  3. With import, the models' download (its own curl, the system's
#     certificates) from a server of our own (tools/models_server.py): whole,
#     through a redirection, lost and gone on with, the wrong file refused.
#   switch_port/scripts/check_appimage.sh [import|embed] [NAME...]   (NAME: first, ruby, download...)
# DISTRO=fedora:43 runs it in a clean container of that distribution instead
# (dnf, apt, pacman or zypper), on X11 by Xvfb with Mesa's software renderer: a
# recorded game takes 7 to 18 minutes there, so give it few NAMEs. Needs the
# host build first (its models and boards.pack). Works in build/check_appimage,
# and keeps there the last run's frames and logs.
# MODELS_PACK: the models.pack models.lock names, downloaded (default: build/models's,
# which `make models` builds from the models' sources, not in the public repository).
set -uo pipefail
REPO="$(cd "$(dirname "$0")/../.." && pwd)"
PORT="$REPO/switch_port"
FLAVOUR=import
case "${1:-}" in import | embed) FLAVOUR=$1; shift ;; esac
ONLY=" $* "
EXPECTED="$PORT/scripts/check_frames.sha256"
ROM="$(realpath "${ROM:-$REPO/pokepinballrs.gba}")"
MODELS="${MODELS_PACK:-$PORT/build/models/models.pack}"
FRAMES=1000,1700,2400,2900,4200,5000,6000,7000
LAST=7000
WORK="$PORT/build/check_appimage"
mkdir -p "$WORK"
SERVER=8767
FAILED=()
fail() { FAILED+=("$1"); echo "FAILED: $1"; }
wanted() { [ "$ONLY" = "  " ] || [[ "$ONLY" == *" $1 "* ]]; }

echo "== AppImage ($FLAVOUR), in Docker"
# The game takes only the models.pack that models.lock names. When the models
# have changed since they were last published, it is built for this one instead
# (MODELS_LOCK), and says so: that AppImage is not the one to give.
LOCK=
if [ $FLAVOUR = import ] && ! { grep -qx "size $(stat -c %s "$MODELS")" "$PORT/models.lock" \
    && grep -qx "sha256 $(sha256sum "$MODELS" | cut -d' ' -f1)" "$PORT/models.lock"; }; then
    LOCK="MODELS_LOCK=build/check_appimage/models.lock"
    { grep '^url ' "$PORT/models.lock"; echo "size $(stat -c %s "$MODELS")"; echo "sha256 $(sha256sum "$MODELS" | cut -d' ' -f1)"; } \
        >"$WORK/models.lock.new"
    # (Rewritten only when it changes: the program would be linked again.)
    cmp -s "$WORK/models.lock.new" "$WORK/models.lock" && rm "$WORK/models.lock.new" || mv "$WORK/models.lock.new" "$WORK/models.lock"
    echo "models.lock is not of build/models/models.pack: built for this one (make it again without $LOCK)"
fi
APPIMAGE="$PORT/build/linux$([ $FLAVOUR = import ] && echo -import)/new-pokepinball-linux-x86_64$([ $FLAVOUR = embed ] && echo -private).AppImage"
PINBALLNX_IMAGE=pinballnx-linux "$PORT/docker/dk.sh" "make -C switch_port PLATFORM=linux ROM_DATA=$FLAVOUR $LOCK -j$(nproc) appimage" \
    >"$WORK/build.log" 2>&1 \
    || { grep -nE 'error|Error' "$WORK/build.log" | cut -c1-300 | tail -n 20; echo "FAILED: the AppImage's build"; exit 1; }
echo "$(basename "$APPIMAGE"): $(du -h "$APPIMAGE" | cut -f1)"

# How the game is run: here, or in the container (the same paths mounted).
CONTAINER=
if [ -n "${DISTRO:-}" ]; then
    CONTAINER="pinballnx-appimage-check-$$"
    trap 'docker rm -f "$CONTAINER" >/dev/null 2>&1' EXIT
    docker run -d --rm --name "$CONTAINER" --network=host -v "$WORK:$WORK" -v "$APPIMAGE:$APPIMAGE:ro" -v "$ROM:$ROM:ro" \
        "$DISTRO" sleep infinity >/dev/null || exit 1
    echo "== $DISTRO: Xvfb and Mesa"
    docker exec "$CONTAINER" sh -c '
        if command -v dnf >/dev/null; then dnf install -y ca-certificates xorg-x11-server-Xvfb mesa-dri-drivers mesa-libGL mesa-libEGL
        elif command -v apt-get >/dev/null; then apt-get update && apt-get install -y ca-certificates xvfb libgl1-mesa-dri libgl1 libegl1
        elif command -v pacman >/dev/null; then pacman -Sy --noconfirm ca-certificates xorg-server-xvfb mesa
        elif command -v zypper >/dev/null; then zypper -n install ca-certificates xvfb-run Mesa-dri Mesa-libGL1 Mesa-libEGL1; fi' \
        >"$WORK/distro.log" 2>&1 || { tail "$WORK/distro.log"; exit 1; }
    docker exec -d "$CONTAINER" Xvfb :99 -screen 0 1280x1024x24
    docker exec "$CONTAINER" sh -c 'grep -h ^PRETTY_NAME /etc/os-release; ldd --version | head -n 1'
fi
# HOME FOLDER [VAR=VALUE...] -- ARGUMENTS: the AppImage, from FOLDER.
game() {
    local home=$1 dir=$2
    shift 2
    local vars=(HOME="$home" PINBALL_HEADLESS=1 LANG=C)
    while [ "$1" != -- ]; do vars+=("$1"); shift; done
    shift
    if [ -n "$CONTAINER" ]; then
        local e=()
        for v in "${vars[@]}" DISPLAY=:99 APPIMAGE_EXTRACT_AND_RUN=1 TMPDIR="$home"; do e+=(-e "$v"); done
        docker exec -u "$(id -u):$(id -g)" -w "$dir" "${e[@]}" "$CONTAINER" timeout 3600 "$APPIMAGE" "$@"
    else
        (cd "$dir" && env -i PATH=/usr/bin:/bin DISPLAY="${DISPLAY:-}" WAYLAND_DISPLAY="${WAYLAND_DISPLAY:-}" \
            XDG_RUNTIME_DIR="${XDG_RUNTIME_DIR:-}" "${vars[@]}" timeout 300 "$APPIMAGE" "$@")
    fi
}
# A HOME of its own: its data folder is $1/.local/share/new-pokepinball.
data() { echo "$1/.local/share/new-pokepinball"; }

if [ $FLAVOUR = import ]; then
    if wanted first; then
        echo "== First start: the ROM screen, the data in ~/.local/share"
        H="$WORK/first"
        rm -rf "$H" && mkdir -p "$H"
        game "$H" "$H" PINBALL_EXIT_FRAME=121 -- save=0 language=0 gameboy_asked=1 dump=120 >"$H/out" 2>"$H/err"
        if [ -f "$(data "$H")/rom_00120.bmp" ] && grep -q "data in $(data "$H")" "$(data "$H")/log.txt"; then
            echo "ok     first start"
        else
            fail "first start: no ROM screen in $(data "$H")"
        fi
    fi
    echo "== First run: the ROM"
    PACK="$WORK/import"
    rm -rf "$PACK" && mkdir -p "$PACK"
    game "$PACK" "$PACK" PINBALL_EXIT_FRAME=1 -- save=0 language=0 gameboy_asked=1 "rom=$ROM" >"$PACK/out" 2>"$PACK/err"
    grep -h '^\[error\]' "$(data "$PACK")/log.txt"
    PACK="$(data "$PACK")/game.pack"
    [ -f "$PACK" ] && grep -q "game.pack is ready" "$(dirname "$PACK")/log.txt" || { fail "the import"; tail -n 15 "$(dirname "$PACK")/log.txt"; }
fi

# NAME SCRIPT SIZE [PINBALL_DEBUG], as in check.sh.
play() {
    wanted "$1" || return
    local recorded="${4:+${4#*:}}"
    recorded="${recorded:-$2}"
    local home="$WORK/$1" status
    local dir
    dir="$(data "$home")"
    rm -rf "$home" && mkdir -p "$dir"
    if [ $FLAVOUR = import ]; then
        cp "$PACK" "$MODELS" "$dir/"
    fi
    game "$home" "$home" PINBALL_DEBUG="${4:-}" PINBALL_SIZE="$3" PINBALL_EXIT_FRAME=$((LAST + 1)) \
        -- save=0 language=0 gameboy_asked=1 "script=@$2" "dump=$FRAMES" >"$home/out" 2>"$home/err"
    status=$?
    if [ $status -ne 0 ]; then
        fail "$1: the game ended with status $status"
        tail -n 15 "$dir/log.txt"
        return
    fi
    if grep -h '^\[error\]' "$dir/log.txt"; then fail "$1: errors in the log"; fi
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
    if (cd "$dir" && grep " $recorded/" "$EXPECTED" | sed "s# $recorded/# #" | sha256sum --check --strict --quiet 2>&1); then
        echo "ok     $1"
    else
        fail "$1: the game's own picture is not the recorded one"
    fi
}

echo "== Recorded games"
play ruby soak_ruby 640x360
play sapphire play_sapphire 640x360
play ruby-portrait soak_ruby 360x640
play sapphire-portrait play_sapphire 360x640
for board in kecleon dusclops kyogre groudon rayquaza spheal; do
    play $board soak_ruby 640x360 1700:$board
done

if [ $FLAVOUR = import ] && wanted download; then
    echo "== The models' download (curl)"
    python3 "$PORT/tools/models_server.py" "$MODELS" $SERVER "$WORK/server" &
    SERVER_PID=$!
    for _ in $(seq 50); do (exec 3<>/dev/tcp/127.0.0.1/$SERVER) 2>/dev/null && break; sleep .1; done
    H="$WORK/download"
    DATA="$(data "$H")"
    A='30 A\n33 -'
    # HOW SECONDS KEYS: a first run with the ROM already imported, for that long.
    get() {
        printf '%b\n' "$3" >"$DATA/input_script.txt"
        : >"$WORK/server"
        game "$H" "$H" PINBALL_SIZE=640x360 PINBALL_EXIT_FRAME=$(($2 * 60)) \
            -- save=0 language=0 gameboy_asked=1 "models_url=http://127.0.0.1:$SERVER/$1/models.pack" dump=200 >/dev/null 2>"$H/err"
    }
    new() { rm -rf "$H" && mkdir -p "$DATA" && cp "$PACK" "$DATA/"; }
    played() { [ -f "$DATA/screen_00200.bmp" ]; }
    whole() { cmp -s "$DATA/models.pack" "$MODELS" && [ ! -e "$DATA/models.pack.part" ]; }
    check() { # WHAT CONDITION...
        local what=$1
        shift
        if "$@"; then echo "ok     $what"; else fail "$what: $(grep -E 'download|models' "$DATA/log.txt" | tail -3 | tr '\n' ';') asked $(tr '\n' ',' <"$WORK/server")"; fi
    }
    new; get ok 12 "$A"; check "downloaded whole, and the game goes on" eval 'played && whole'
    new; get redirect 12 "$A"; check "through a redirection" eval 'played && whole'
    new; get cut 25 "$A"; check "lost again and again, gone on with from where it was" eval 'played && whole && grep -q "cut [1-9]" "$WORK/server"'
    new; get wrong 12 "$A"; check "a changed byte: refused" eval '! played && [ ! -e "$DATA/models.pack" ]'
    kill $SERVER_PID 2>/dev/null
fi

if [ $FLAVOUR = import ] && wanted https; then
    echo "== HTTPS with the system's certificates (models.lock's server)"
    # Any answer of the server will do: it comes after the certificate is
    # checked. With SSL_CERT_FILE naming a certificate of our own that signed
    # nothing, and SSL_CERT_DIR an empty folder (else OpenSSL's own folder,
    # Debian's certificates, counts too), the server cannot be trusted: refused
    # before any answer (curl says 35 or 60, by what OpenSSL left last).
    https() { # NAME [VAR=VALUE...]
        local name=$1
        shift
        H="$WORK/$name"
        rm -rf "$H" && mkdir -p "$(data "$H")" && cp "$PACK" "$(data "$H")/"
        printf '30 A\n33 -\n' >"$(data "$H")/input_script.txt"
        game "$H" "$H" PINBALL_SIZE=640x360 PINBALL_EXIT_FRAME=480 "$@" -- save=0 language=0 gameboy_asked=1 >/dev/null 2>"$H/err"
        grep -h '^\[info\] download:' "$(data "$H")/log.txt" | head -n 2
    }
    mkdir -p "$WORK/no-certificates"
    openssl req -x509 -newkey rsa:2048 -nodes -keyout /dev/null -subj /CN=nobody -days 2 \
        -out "$WORK/other-ca.pem" 2>/dev/null
    if https https | grep -q 'the server says [0-9]'; then echo "ok     https"; else fail "https: no answer"; fi
    if https https-untrusted SSL_CERT_FILE="$WORK/other-ca.pem" SSL_CERT_DIR="$WORK/no-certificates" | grep -qE '\(curl (35|60)\)' \
        && ! grep -q 'the server says' "$(data "$WORK/https-untrusted")/log.txt"; then
        echo "ok     https: refused with a certificate that signed nothing"
    else
        fail "https: not refused with a certificate that signed nothing"
    fi
fi

# The one built for another lock keeps a name that says so, and the next
# "make appimage" makes the real one again.
if [ -n "$LOCK" ]; then
    mv "$APPIMAGE" "${APPIMAGE%.AppImage}-test-lock.AppImage"
    echo "(kept as $(basename "${APPIMAGE%.AppImage}")-test-lock.AppImage: not the one to give)"
fi

echo
if [ ${#FAILED[@]} -gt 0 ]; then
    printf 'Failed: %s\n' "${FAILED[@]}"
    exit 1
fi
echo "The AppImage passes${DISTRO:+ in $DISTRO}."
