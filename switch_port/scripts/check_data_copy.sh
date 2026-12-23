#!/usr/bin/env bash
# The old data folder's copy (nx_platform.c, CopyOldData), tried on folders made
# here, never on a player's: the copy itself, the old folder left byte for byte
# and date for date, once only, a copy cut short, and a copy that fails.
#
#   switch_port/scripts/check_data_copy.sh [PROGRAM]
#
# PROGRAM: build/host/pinballnx by default (PINBALL_DATA_DIR and
# PINBALL_OLD_DATA_DIR name the folders). An AppImage is run with a HOME of its
# own and neither variable, so that it finds both folders by itself.
set -uo pipefail
PORT="$(cd "$(dirname "$0")/.." && pwd)"
GAME="$(realpath "${1:-$PORT/build/host/pinballnx}")"
WORK="$(mktemp -d "${TMPDIR:-/tmp}/data-copy.XXXXXX")"
trap 'chmod -R u+rwX "$WORK" 2>/dev/null; rm -rf "$WORK"' EXIT
FAILED=0
fail() { echo "FAILED: $1"; FAILED=1; }
ok() { echo "ok: $1"; }
APPIMAGE=0
[[ "$GAME" == *.AppImage ]] && APPIMAGE=1

# An old folder with what a player's has, plus what is left behind.
make_old() {
    mkdir -p "$1/sub"
    head -c 32768 /dev/urandom > "$1/pokepinball.sav"
    head -c 116 /dev/urandom > "$1/profile.dat"
    printf 'language=1\nrumble=2\n' > "$1/settings.txt"
    head -c 200000 /dev/urandom > "$1/game.pack"
    echo nested > "$1/sub/file.txt"
    echo "old log" > "$1/log.txt"
    echo "old build log" > "$1/build.log"
    echo "not data" > "$1/program.nro"
    touch -d '2026-12-01 10:00' "$1"/* "$1/sub/file.txt"
}
# Every file's path, size, date and hash, to compare before and after.
state() { (cd "$1" && find . -printf '%p %s %T@ %m\n' | sort && find . -type f -exec sha256sum {} + | sort); }

# run CASE: the game once, to its first frame, on CASE's folders.
run() {
    local case="$WORK/$1"
    if [ $APPIMAGE = 1 ]; then
        (cd "$case" && env -u PINBALL_DATA_DIR -u PINBALL_OLD_DATA_DIR -u XDG_DATA_HOME HOME="$case/home" \
            PINBALL_HEADLESS=1 PINBALL_EXIT_FRAME=1 timeout 120 "$GAME" save=0 language=0 > out 2>&1)
    else
        (cd "$case" && PINBALL_DATA_DIR="$NEW" PINBALL_OLD_DATA_DIR="$OLD" PINBALL_HEADLESS=1 \
            PINBALL_EXIT_FRAME=1 timeout 120 "$GAME" save=0 language=0 > out 2>&1)
    fi
}
folders() {
    if [ $APPIMAGE = 1 ]; then
        OLD="$WORK/$1/home/.local/share/pokepinball" NEW="$WORK/$1/home/.local/share/new-pokepinball"
    else
        OLD="$WORK/$1/old" NEW="$WORK/$1/new"
    fi
    mkdir -p "$WORK/$1"
}

echo "== $GAME"
echo "== 1. the copy"
folders copy
make_old "$OLD"
before="$(state "$OLD")"
run copy
[ "$(state "$OLD")" = "$before" ] && ok "the old folder is as it was" || fail "the old folder changed"
for f in pokepinball.sav profile.dat settings.txt game.pack sub/file.txt; do
    cmp -s "$OLD/$f" "$NEW/$f" || fail "$f not copied whole"
done
[ ! -e "$NEW/build.log" ] && [ ! -e "$NEW/program.nro" ] && ! grep -q "old log" "$NEW/log.txt" \
    && ok "the old logs and the .nro stay behind" || fail "a log or the .nro was copied"
grep -q "started as a copy of $OLD" "$NEW/copied-from.txt" && ok "copied-from.txt" || fail "no marker"
grep -q "is a copy of the old $OLD" "$NEW/log.txt" && ok "the log says so" || fail "not in the log"
[ ! -e "$NEW.copying" ] && ok "no .copying left" || fail ".copying left"
grep -h '^\[error\]' "$NEW/log.txt"

echo "== 2. once only"
echo "new in the old folder" > "$OLD/later.txt"
printf 'changed\n' > "$NEW/settings.txt"
run copy
[ ! -e "$NEW/later.txt" ] && grep -q changed "$NEW/settings.txt" && ! grep -q "copy of the old" "$NEW/log.txt" \
    && ok "an existing folder is not copied into again" || fail "copied again"

echo "== 3. a copy cut short"
folders cut
make_old "$OLD"
mkdir -p "$NEW.copying" && head -c 1000 "$OLD/game.pack" > "$NEW.copying/game.pack"
run cut
cmp -s "$OLD/game.pack" "$NEW/game.pack" && cmp -s "$OLD/pokepinball.sav" "$NEW/pokepinball.sav" \
    && [ ! -e "$NEW.copying" ] && ok "copied again, whole, over what was left" || fail "the cut copy"

echo "== 4. a copy that fails"
folders fails
make_old "$OLD"
chmod 000 "$OLD/game.pack"
if [ -r "$OLD/game.pack" ]; then
    echo "skipped: running as root, everything is readable"
else
    run fails
    [ ! -e "$NEW" ] && grep -q "could not copy the old data folder" "$OLD/log.txt" \
        && ok "no new folder; this run used the old one and said so" || fail "the failed copy"
    chmod 644 "$OLD/game.pack"
    run fails
    cmp -s "$OLD/game.pack" "$NEW/game.pack" && ok "the next start copies it" || fail "not copied afterwards"
fi

echo "== 5. no old folder"
folders none
run none
[ -d "$NEW" ] && [ ! -e "$NEW/copied-from.txt" ] && [ ! -e "$OLD" ] && ok "a new folder, nothing copied" \
    || fail "without an old folder"

echo "== 6. a new folder holding only the program (a Switch player's .nro)"
folders program
make_old "$OLD"
mkdir -p "$NEW" && echo "the program" > "$NEW/new-pokepinball.nro"
run program
cmp -s "$OLD/pokepinball.sav" "$NEW/pokepinball.sav" && [ -f "$NEW/copied-from.txt" ] \
    && grep -q "the program" "$NEW/new-pokepinball.nro" && ok "copied into it, the program left" || fail "the program's folder"

echo "== 7. a new folder played in before (its log), no marker"
folders played
make_old "$OLD"
mkdir -p "$NEW" && echo "a log" > "$NEW/log.txt"
run played
[ ! -e "$NEW/pokepinball.sav" ] && [ ! -e "$NEW/copied-from.txt" ] && ok "not copied into" || fail "copied into a played folder"

echo "== 8. a link in the old folder, one that leads nowhere"
folders links
make_old "$OLD"
ln -s /nonexistent/file "$OLD/dangling"
ln -s "$OLD/sub" "$OLD/loop"
run links
cmp -s "$OLD/pokepinball.sav" "$NEW/pokepinball.sav" && [ ! -e "$NEW/dangling" ] && [ ! -e "$NEW/loop" ] \
    && ok "copied; links left out" || fail "links"

[ $FAILED = 0 ] && echo "check_data_copy: passed" || { echo "check_data_copy: FAILED"; exit 1; }
