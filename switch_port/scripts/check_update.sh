#!/usr/bin/env bash
# The game's own updates (src/nx_update.c, src/nx_update_install.c, a
# ROM_DATA=import build) from end to end, with a server of our own
# (tools/update_server.py): the package a player has finds a newer one, brings
# it, puts it in its own place and starts again as it; and all that can go
# wrong leaves the old one working and the player's files as they were.
#   switch_port/scripts/check_update.sh [linux|windows]...   (both by default)
# linux is the AppImage, windows the ZIP under Wine (as check_windows.sh; WINE).
# Two versions of each are built, with a key made here for the test and thrown
# away: these packages are never the ones to give, and are removed at the end.
# Needs the host build first (its models). Works in build/check_update.
# KEEP=FOLDER keeps the screens (update_*.bmp). NOBUILD=1 takes the packages of
# the last run (KEEP_PACKAGES=1 leaves them).
# ROM, MODELS_PACK: as in check_windows.sh.
# OLD, NEW: the two versions (1.0.0 and 1.1.0; their numbers are 1 and 2).
# PLAYER=FOLDER: more files that the player has in the data folder, kept too.
# BUILD_ENV=FILE: read before each system's builds ($SYSTEM), for other builds than
# the plain ones: what they take from the environment, and BUILD_SUFFIX, what that
# adds to their folder's name.
set -uo pipefail
REPO="$(cd "$(dirname "$0")/../.." && pwd)"
PORT="$REPO/switch_port"
ROM="$(realpath "${ROM:-$REPO/pokepinballrs.gba}")"
MODELS="${MODELS_PACK:-$PORT/build/models/models.pack}"
SYSTEMS="${*:-linux windows}"
WORK="${PORT:?}/build/check_update"
OLD="${OLD:-1.0.0}" NEW="${NEW:-1.1.0}"
SERVER="${SERVER:-8768}" # (its port: another one, for two of these at once)
URL="http://127.0.0.1:$SERVER"
mkdir -p "$WORK"
export LANG=C
FAILED=()
say() { printf '%-6s %s\n' "$1" "$2"; [ "$1" = ok ] || FAILED+=("$SYSTEM: $2"); }
cleanup() {
    kill $(jobs -p) 2>/dev/null
    [ -z "${WINE:-}" ] || "${WINE%/*}/wineserver" -k 2>/dev/null
    chmod -R u+w "${WORK:?}/game" 2>/dev/null
    rm -rf "${WORK:?}/data" "${WORK:?}/game" "${WORK:?}/import"
    [ -n "${KEEP_PACKAGES:-}" ] || rm -rf "${WORK:?}/packages" "${WORK:?}/release" "${WORK:?}/test.pem" "${WORK:?}/other.pem"
}
trap cleanup EXIT

SYSTEM=keys
# The signature: against OpenSSL's, good and spoilt.
SIGNED="$(mktemp -d)"
${CC:-cc} -O2 -std=gnu11 -Wall -Wextra -Werror -I"$PORT/include" -o "$SIGNED/signed" -x c - "$PORT/src/nx_ed25519.c" <<'C' || exit 1
#include <stdio.h>
#include <string.h>
#include "nx_ed25519.h"
static size_t Read(const char *path, uint8_t *out, size_t size)
{
    FILE *f = fopen(path, "rb");
    size_t n = f != NULL ? fread(out, 1, size, f) : 0;
    if (f != NULL)
        fclose(f);
    return n;
}
/* signed SIGNATURE MESSAGE KEY (its DER form): 0 good */
int main(int argc, char **argv)
{
    static uint8_t message[70000], signature[65], key[64];
    size_t n = argc == 4 ? Read(argv[2], message, sizeof(message)) : 0;
    if (argc != 4 || Read(argv[1], signature, 65) != 64 || Read(argv[3], key, 64) != 44)
        return 2;
    return NxEd25519_Good(signature, message, n, key + 12) ? 0 : 1;
}
C
bad=0
for i in $(seq 40); do
    openssl genpkey -algorithm ed25519 -out "$SIGNED/k.pem" 2>/dev/null
    openssl pkey -in "$SIGNED/k.pem" -pubout -outform DER -out "$SIGNED/k.der"
    head -c $((i * i * 7)) /dev/urandom >"$SIGNED/m"
    openssl pkeyutl -sign -rawin -inkey "$SIGNED/k.pem" -in "$SIGNED/m" -out "$SIGNED/s"
    "$SIGNED/signed" "$SIGNED/s" "$SIGNED/m" "$SIGNED/k.der" || bad=1
    printf y >>"$SIGNED/m"
    "$SIGNED/signed" "$SIGNED/s" "$SIGNED/m" "$SIGNED/k.der"
    [ $? = 1 ] || bad=1
done
[ $bad = 0 ] && say ok "the signature's check agrees with OpenSSL" || say WRONG "the signature's check does not agree with OpenSSL"
rm -rf "${SIGNED:?}"

# This test's key, and another's.
if [ -z "${NOBUILD:-}" ]; then
    openssl genpkey -algorithm ed25519 -out "$WORK/test.pem" 2>/dev/null || exit 1
fi
openssl genpkey -algorithm ed25519 -out "$WORK/other.pem" 2>/dev/null || exit 1
manifest() { python3 "$PORT/scripts/update_manifest.py" "$@" >/dev/null || exit 1; }
KEY="$(python3 "$PORT/scripts/update_manifest.py" --public "$WORK/test.pem")"
OTHER="$(python3 "$PORT/scripts/update_manifest.py" --public "$WORK/other.pem")"

# The models.pack here may be newer than the published one (check_appimage.sh).
{ grep '^url ' "$PORT/models.lock"; echo "size $(stat -c %s "$MODELS")"; echo "sha256 $(sha256sum "$MODELS" | cut -d' ' -f1)"; } >"$WORK/models.lock.new"
cmp -s "$WORK/models.lock.new" "$WORK/models.lock" || cp "$WORK/models.lock.new" "$WORK/models.lock"

# What each version changed (texts/news/), for versions that are only of this test.
rm -rf "${WORK:?}/news" && mkdir "$WORK/news"
for v in "$OLD" "$NEW"; do cp "$PORT/texts/news/$(sed -n 's/^GAME_VERSION := //p' "$PORT/product.mk").txt" "$WORK/news/$v.txt"; done
number() { echo "$1" | awk -F. '{ print $1 * 1000000 + $2 * 1000 + $3 }'; } # as the settings keep a version

# build: packages/SYSTEM/{1,2,none}/PACKAGE, versions OLD (1) and NEW (2),
# and the first without a key.
build() {
    local out="${WORK:?}/packages/${SYSTEM:?}" made folder what image=pinballnx-build BUILD_SUFFIX=""
    case $SYSTEM in
    linux) folder=linux-import what="PLATFORM=linux ROM_DATA=import appimage" image=pinballnx-linux ;;
    windows) folder=win-import what="PLATFORM=win ROM_DATA=import zip" ;;
    esac
    [ -z "${BUILD_ENV:-}" ] || . "$BUILD_ENV"
    made="$PORT/build/$folder$BUILD_SUFFIX/$NAME"
    rm -rf "${out:?}"
    for v in none 1 2; do
        mkdir -p "$out/$v"
        PINBALLNX_IMAGE=$image "$PORT/docker/dk.sh" "make -C switch_port $what -j$(nproc) \
            MODELS_LOCK=build/check_update/models.lock NEWS_DIR=build/check_update/news GAME_VERSION=$([ $v = 2 ] && echo "$NEW" || echo "$OLD") \
            GAME_VERSION_CODE=$([ $v = 2 ] && echo 2 || echo 1) GAME_UPDATE_KEY=$([ $v = none ] && echo none || echo "$KEY")" \
            >"$WORK/build-$SYSTEM-$v.log" 2>&1 \
            || { grep -nE 'error|Error' "$WORK/build-$SYSTEM-$v.log" | cut -c1-300 | tail; echo "FAILED: the $SYSTEM build"; exit 1; }
        mv "$made" "$out/$v/" # (so that nobody takes it for the one to give)
    done
}

# The releases the server has: folders of update.txt and a package.
releases() {
    local r="${WORK:?}/release" p="$WORK/packages/$SYSTEM" t
    rm -rf "${r:?}"
    mkdir -p "$r"/{new,same,unsigned,others,tampered,none,torn,extra,broken}
    ln "$p/2/$NAME" "$r/new/"; ln "$p/1/$NAME" "$r/same/"
    for t in unsigned others tampered torn extra; do ln "$p/2/$NAME" "$r/$t/"; done
    t=(--key "$WORK/test.pem" --public-key "$KEY")
    manifest "$r/new/update.txt" "$r/new/$NAME" "${t[@]}" --version "$NEW" --code 2
    manifest "$r/same/update.txt" "$r/same/$NAME" "${t[@]}" --version "$OLD" --code 1
    manifest "$r/unsigned/update.txt" "$r/new/$NAME" --version "$NEW" --code 2
    manifest "$r/others/update.txt" "$r/new/$NAME" --key "$WORK/other.pem" --public-key "$OTHER" --version "$NEW" --code 2
    sed 's/^code 2/code 3/' "$r/new/update.txt" >"$r/tampered/update.txt"
    head -c 200 "$r/new/update.txt" >"$r/torn/update.txt"
    # (A later version of the file may say more.)
    { sed '$d' "$r/new/update.txt"; echo "haiku 12 34 x"; } >"$WORK/extra"
    { cat "$WORK/extra"; printf 'signature '; openssl pkeyutl -sign -rawin -inkey "$WORK/test.pem" -in "$WORK/extra" | od -An -v -tx1 | tr -d ' \n'; echo; } \
        >"$r/extra/update.txt"
    # One for other systems alone.
    echo x >"$r/none/new-pokepinball-android.apk"
    manifest "$r/none/update.txt" "$r/none/new-pokepinball-android.apk" "${t[@]}" --version "$NEW" --code 2
    # One that is well signed and does not start.
    if [ $SYSTEM = linux ]; then
        printf '#!/bin/sh\necho started >>"$HOME/started"\nexit 7\n' >"$r/broken/$NAME"
    else
        python3 -I - "$p/2/$NAME" "$r/broken/$NAME" <<'PY'
import sys, zipfile
with zipfile.ZipFile(sys.argv[1]) as a, zipfile.ZipFile(sys.argv[2], 'w', zipfile.ZIP_DEFLATED) as b:
    for e in a.infolist():
        b.writestr(e, b'MZ this is no library' * 100 if e.filename.endswith('/SDL2.dll') else a.read(e))
PY
    fi
    manifest "$r/broken/update.txt" "$r/broken/$NAME" "${t[@]}" --version "$NEW" --code 2
}

# How a player has it: PROGRAM alone in a folder (with a file of theirs), DATA.
fresh() { # [1|2|none]
    chmod -R u+w "${WORK:?}/game" 2>/dev/null
    rm -rf "${WORK:?}/game" "${WORK:?}/data"
    mkdir -p "$WORK/game" "$DATA"
    if [ $SYSTEM = linux ]; then
        PROGRAM="$WORK/game/My game.AppImage"
        cp "$WORK/packages/$SYSTEM/${1:-1}/$NAME" "$PROGRAM"
    else
        python3 -I -m zipfile -e "$WORK/packages/$SYSTEM/${1:-1}/$NAME" "$WORK/game"
        PROGRAM="$(echo "$WORK"/game/*/new-pokepinball.exe)"
    fi
    FOLDER="$(dirname "$PROGRAM")"
    echo mine >"$FOLDER/notes.txt"
    ln "$MODELS" "$DATA/" 2>/dev/null || cp "$MODELS" "$DATA/"
    [ ! -d "$WORK/import" ] || cp -r "$WORK/import/." "$DATA/"
    before="$(installed)"
}
# The program's folder, by its files' sums.
installed() { (cd "$FOLDER" && find . -type f -print0 | sort -z | xargs -0 sha256sum) 2>/dev/null; }

# start ARGUMENTS: the program, in the system it is for.
start() {
    if [ $SYSTEM = linux ]; then
        (cd "$WORK/data" && env -i PATH=/usr/bin:/bin DISPLAY="${DISPLAY:-}" WAYLAND_DISPLAY="${WAYLAND_DISPLAY:-}" \
            XDG_RUNTIME_DIR="${XDG_RUNTIME_DIR:-}" LANG=C HOME="$WORK/data" PINBALL_HEADLESS=1 PINBALL_SIZE="${SIZE:-640x360}" \
            PINBALL_EXIT_FRAME="$EXIT" timeout 200 "$PROGRAM" "$@")
    else
        (cd "$WORK/data" && PINBALL_HEADLESS=1 PINBALL_SIZE="${SIZE:-640x360}" PINBALL_EXIT_FRAME="$EXIT" \
            PINBALL_DATA_DIR="Z:$DATA" timeout 200 "$WINE" "$PROGRAM" "$@")
    fi
}
# run HOW/SET KEYS [ARGUMENT...]: the title's opening skipped, then its menu, which
# takes keys from about frame 900 on; the updates' screen opens over it.
MENU='720 START\n724 -\n820 A\n824 -\n'
run() {
    local where=$1
    printf '%b\n' "$MENU$2" >"$DATA/input_script.txt"
    rm -f "${DATA:?}"/*.bmp
    : >"$WORK/server"
    shift 2
    start "update_url=$URL/$where/update.txt" "$@" >"$WORK/out" 2>"$WORK/err"
    STATUS=$?
    # The old version ends once the new one runs: that one is waited for too.
    for _ in $(seq 600); do
        if [ $SYSTEM = linux ]; then
            case "$(readlink /proc/[0-9]*/cwd 2>/dev/null)" in *"$WORK/data"*) ;; *) break ;; esac
        else
            pgrep -f 'check_update.game.*new-pokepinball\.exe' >/dev/null || break
        fi
        sleep .1
    done
}
shot() { # NAME: the screens of the last run, kept
    [ -z "${KEEP:-}" ] || { mkdir -p "$KEEP"; for f in "$DATA"/{update,news,screen}_*.bmp; do [ ! -f "$f" ] || cp "$f" "$KEEP/$SYSTEM-$1-$(basename "$f")"; done; }
}
version() { sed -n '1s/.* \([0-9.]* ([0-9]*)\), data in.*/\1/p' "$DATA/log.txt"; }
is() { [ "$(version)" = "$1" ]; }
opened() { ls "$DATA"/update_*.bmp >/dev/null 2>&1; }
log() { grep -ahq "$1" "$DATA/log.txt" "$WORK/err"; }
asked() { grep -c "$1" "$WORK/server"; }
untouched() { [ "$(installed)" = "$before" ]; }
kept() { # the player's files: the ROM's data, the models, the save, the settings
    local f
    cmp -s "$MODELS" "$DATA/models.pack" || return 1
    for f in $(cd "$WORK/import" && find . -type f); do # (none has a space)
        case "$f" in */settings.txt) ;; *) cmp -s "$WORK/import/$f" "$DATA/$f" || { echo "       changed: $f"; return 1; } ;; esac
    done
    [ -z "$(grep -vE '^(update_asked|updates|version_played) ' "$WORK/import/settings.txt" | tr -d '\r' | grep -vxFf <(tr -d '\r' <"$DATA/settings.txt"))" ] \
        && [ "$(cat "$FOLDER/notes.txt")" = mine ]
}
leftovers() { find "$WORK/game" "$DATA" \( -name '*.new' -o -name '*.previous' -o -name '*.update' -o -name 'update-*' \) | grep -v bmp; }
check() { # WHAT CONDITION
    if eval "$2"; then say ok "$1"; else
        say WRONG "$1"
        echo "       status $STATUS, version $(version), left: $(leftovers | tr '\n' ' ')"
        grep -ahE 'update|download|error' "$DATA/log.txt" "$WORK/err" | grep -v 'data in\|rom:' | sort -u | tail -8 | sed 's/^/       | /'
    fi
}
GET='980 A\n984 -\n'
DOIT="$GET"'1420 A\n1424 -\n'

try() {
    local d how which
    echo "== $SYSTEM"
    EXIT=1420 STATUS=0
    fresh; run ok/new '' dump=700,970
    shot found
    check "a newer version: its screen opens by itself, once asked" 'opened && [ $(asked update.txt) = 1 ] && log "the latest is $NEW (2)"'
    check "   nothing is downloaded until the player says so" 'untouched && [ $(asked "$NAME") = 0 ] && [ -z "$(leftovers)" ]'
    check "   the request says nothing of the player: $(sed 's/.*\[/[/' "$WORK/server" | head -1)" '! grep -qiE "$(id -un)|$(uname -n)|cookie|referer" "$WORK/server"'
    run ok/new '' dump=970,1120
    shot asked
    check "   and it does not open by itself again" '! opened'
    fresh; run ok/new '980 B\n984 -' dump=970,1120
    check "not now: the title menu again" '[ -f "$DATA/update_00970.bmp" ] && [ -f "$DATA/screen_01120.bmp" ] && untouched'
    fresh; echo "updates 0" >>"$DATA/settings.txt"; run ok/new '' dump=970
    check "turned off in the options: nothing is asked" '! opened && [ ! -s "$WORK/server" ]'

    EXIT=2050
    fresh; run ok/new "$DOIT" dump=970,990,1320
    check "updated: the new version runs, from the same place" 'is "$NEW (2)" && [ $STATUS = 0 ] && log "this version runs"'
    shot news
    check "   and says once what it changes, until a press" '[ -f "$DATA/news_00970.bmp" ] && [ ! -e "$DATA/news_00990.bmp" ] && grep -q "^version_played $(number "$NEW")" "$DATA/settings.txt"'
    if [ $SYSTEM = linux ]; then
        check "   the program is the package, whole, and can be run" 'cmp -s "$PROGRAM" "$WORK/release/new/$NAME" && [ -x "$PROGRAM" ]'
    else
        rm -rf "${WORK:?}/unzipped" && python3 -I -m zipfile -e "$WORK/release/new/$NAME" "$WORK/unzipped"
        check "   the folder is the package's" '[ "$(diff -rq "$WORK"/unzipped/* "$FOLDER")" = "Only in $FOLDER: notes.txt" ]'
        rm -rf "${WORK:?}/unzipped"
    fi
    check "   the save, the settings, the ROM's data and the models are the same" kept
    check "   nothing is left of the update" '[ -z "$(leftovers)" ]'
    before="$(installed)"
    run ok/new '' dump=970; check "   the same version: nothing to say" '! opened && [ ! -e "$DATA/news_00970.bmp" ] && log "the latest is $NEW (2)" && untouched'
    run ok/same '' dump=970; check "an older version: nothing to say" '! opened && log "the latest is $OLD (1)" && untouched && is "$NEW (2)"'

    fresh; run ok/new "$GET"'1420 B\n1424 -' dump=1320,1620
    shot ready
    check "downloaded and left for later: this version goes on" 'is "$OLD (1)" && untouched && [ -f "$DATA/update-2.package" ]'
    echo "update_asked 0" >>"$DATA/settings.txt"
    run ok/new "$DOIT" dump=970
    check "   and installed at the next run, not downloaded again" 'is "$NEW (2)" && [ $(asked "$NAME") = 0 ] && kept && [ -z "$(leftovers)" ]'

    fresh; run ok/extra "$DOIT" dump=970
    check "an update.txt that says more than this version knows" 'is "$NEW (2)" && kept'
    EXIT=2720
    fresh; run cut/new "$GET"'2220 A\n2224 -' dump=970
    check "the connection lost again and again: gone on with" 'is "$NEW (2)" && [ $(asked "$NAME") -ge 3 ] && kept'
    EXIT=1420
    fresh; run slow/new "$GET"'1060 B\n1064 -' dump=1050,1320
    shot coming
    check "stopped half way: kept, and this version goes on" 'is "$OLD (1)" && untouched && [ -s "$DATA/update-2.package.part" ]'
    echo "update_asked 0" >>"$DATA/settings.txt"
    EXIT=2050
    run ok/new "$DOIT" dump=970
    check "   and finished the next time, from there" 'is "$NEW (2)" && grep -qE "$NAME [1-9]" "$WORK/server" && kept && [ -z "$(leftovers)" ]'
    EXIT=1120
    fresh; run stall/new "$GET" dump=970
    check "closed while it comes: it ends at once, and this version is whole" '[ $STATUS = 0 ] && untouched && [ -s "$DATA/update-2.package.part" ]'

    EXIT=1620
    fresh; run wrong/new "$DOIT" dump=1320
    shot wrong
    check "a changed byte: refused and thrown away" 'is "$OLD (1)" && untouched && kept && [ -z "$(leftovers)" ]'
    fresh; run short/new "$DOIT" dump=1320
    check "a package of another size: refused" 'is "$OLD (1)" && untouched && [ ! -e "$DATA/update-2.package" ]'
    fresh; run gone/new "$DOIT" dump=1320
    check "the package is not there: said" 'is "$OLD (1)" && untouched && opened'

    EXIT=1120
    for how in missing broken limit drop html endless; do
        fresh; run $how/new '' dump=970
        check "update.txt, $how: nothing is said, the game goes on" '! opened && [ $STATUS = 0 ] && untouched && [ -s "$WORK/server" ]'
    done
    fresh; SECONDS=0; run stalled/new '' dump=970
    check "update.txt, stalled: neither the start nor the end waits ($SECONDS s)" '! opened && [ $STATUS = 0 ] && [ $SECONDS -lt 25 ]'
    fresh; printf '%b\n' "$MENU" >"$DATA/input_script.txt"
    start "update_url=http://127.0.0.1:1/update.txt" dump=970 >"$WORK/out" 2>"$WORK/err"; STATUS=$?
    check "no network: nothing is said, the game goes on" '! opened && [ $STATUS = 0 ] && untouched'
    for which in unsigned others tampered torn; do
        fresh; run ok/$which '' dump=970
        check "update.txt, $which: not believed" '! opened && log "the answer is no good" && untouched'
    done

    EXIT=1620
    fresh; run ok/none "$DOIT" dump=970
    shot page
    check "no package for this system: only the page" 'opened && untouched && [ $(asked "$NAME") = 0 ]'
    fresh none; run ok/unsigned "$DOIT" dump=970
    check "a build without a key: only the page" 'opened && untouched && [ $(asked "$NAME") = 0 ]'
    fresh; chmod a-w "$FOLDER"; run ok/new "$DOIT" dump=970
    chmod u+w "$FOLDER"
    check "a folder that cannot be written: only the page" 'opened && untouched && [ $(asked "$NAME") = 0 ]'
    if [ $SYSTEM = linux ]; then
        fresh
        (ulimit -f 8000; trap '' XFSZ; run ok/new "$DOIT" dump=1320)
        STATUS=0
        shot room
        check "no room: said, and this version goes on" 'is "$OLD (1)" && untouched && log "ended by error 3"'
    fi

    EXIT=2050
    fresh; run ok/broken "$DOIT" dump=970,1120
    shot back
    check "a new version that does not start: this one is put back and says so" 'is "$OLD (1)" && untouched && kept && opened && log "is back"'
    check "   nothing is left of it" '[ -z "$(leftovers)" ]'
    [ $SYSTEM != linux ] || check "   it was tried once" '[ "$(wc -l <"$WORK/data/started")" = 1 ]'
    run ok/broken '' dump=970
    check "   and it is not offered by itself again" '! opened && is "$OLD (1)"'

    # The power cut between the renames.
    fresh
    if [ $SYSTEM = linux ]; then
        cp "$PROGRAM" "$PROGRAM.previous"; cp "$WORK/release/new/$NAME" "$PROGRAM.new"; echo "installing 1 2" >"$PROGRAM.update"
    else
        # (The library changed too, and one in use cannot be replaced, only moved.)
        d="$FOLDER"
        mkdir "$d/update-new" "$d/update-old"
        cp "$d/README.txt" "$d/SDL2.dll" "$d/update-old/"; cp "$PROGRAM" "$d/update-new/"
        echo new >"$d/README.txt"; echo new >"$d/added.txt"; printf 'more' >>"$d/SDL2.dll"
        printf 'installing 1 2\n=README.txt\n+added.txt\n=menu.pack\n=SDL2.dll\n=new-pokepinball.exe\n' >"$d/update-state.txt"
        cp "$d/update-state.txt" "$WORK/state"
    fi
    EXIT=1120; run ok/same '' dump=970
    check "cut off half way through the renames: the old one is whole again" 'is "$OLD (1)" && log "is back" && { [ $SYSTEM = windows ] || untouched; }'
    if [ $SYSTEM = windows ]; then
        cp "$WORK/state" "$FOLDER/update-state.txt" # (as if cut off while it was put back)
        run ok/same '' dump=970
    fi
    run ok/same '' dump=970
    check "   and stays so at the next starts, with nothing left" 'is "$OLD (1)" && untouched && [ -z "$(leftovers)" ]'
}

for SYSTEM in $SYSTEMS; do
    if [ $SYSTEM = linux ]; then
        NAME=new-pokepinball-linux-x86_64.AppImage
        DATA="$WORK/data/.local/share/new-pokepinball"
    else
        NAME=new-pokepinball-windows.zip
        DATA="$WORK/data/data"
        if [ -z "${WINE:-}" ]; then
            for w in "$HOME"/.steam/steam/steamapps/common/Proton*/files/bin/wine \
                "$HOME"/.local/share/Steam/steamapps/common/Proton*/files/bin/wine "$(command -v wine)"; do
                [ -x "$w" ] && WINE="$w" && break
            done
        fi
        [ -x "${WINE:-}" ] || { echo "no Wine: install Proton from Steam, or give WINE=/path/to/wine"; exit 1; }
        export WINEPREFIX="$PORT/build/check_windows/prefix" WINEDEBUG=-all
        mkdir -p "$WINEPREFIX"
        "$WINE" wineboot -i >/dev/null 2>&1
    fi
    if [ -z "${NOBUILD:-}" ]; then
        echo "== $SYSTEM: the builds, in Docker"
        build
    fi
    releases
    python3 "$PORT/tools/update_server.py" "$WORK/release" $SERVER "$WORK/server" &
    SERVER_PID=$!
    for _ in $(seq 50); do (exec 3<>/dev/tcp/127.0.0.1/$SERVER) 2>/dev/null && break; sleep .1; done
    # A player's files: the ROM imported, the settings changed.
    rm -rf "${WORK:?}/import" && mkdir -p "$WORK/import"
    fresh
    EXIT=1 start save=0 language=0 gameboy_asked=1 "rom=$([ $SYSTEM = windows ] && echo Z:)$ROM" >"$WORK/out" 2>"$WORK/err"
    [ -f "$DATA/game.pack" ] || { tail "$DATA/log.txt" "$WORK/err"; echo "FAILED: the import"; exit 1; }
    [ ! -f "$DATA/settings.txt" ] || sed -i -e '/^language /d' -e '/^volume /d' -e '/^gameboy_asked /d' "$DATA/settings.txt"
    printf 'language 0\nvolume 70\ngameboy_asked 1\nversion_played %d\n' "$(number "$OLD")" >>"$DATA/settings.txt"
    EXIT=900 start >"$WORK/out" 2>"$WORK/err"
    echo "a player has: $(ls "$DATA" | tr '\n' ' ')"
    for f in "$DATA"/*; do case "$f" in */models.pack | */log.txt | *.bmp | */input_script.txt) ;; *) [ ! -f "$f" ] || cp "$f" "$WORK/import/" ;; esac; done
    [ -z "${PLAYER:-}" ] || cp -r "$PLAYER/." "$WORK/import/"
    try
    kill $SERVER_PID 2>/dev/null
    wait $SERVER_PID 2>/dev/null
done

echo
if [ ${#FAILED[@]} -gt 0 ]; then
    printf 'Failed: %s\n' "${FAILED[@]}"
    exit 1
fi
echo "The updates stand what can go wrong."
