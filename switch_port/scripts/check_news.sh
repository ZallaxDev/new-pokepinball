#!/usr/bin/env bash
# The window that says what a new version changed (src/fe_news.c): who sees it,
# that it closes with one press which the menu does not get, that it is not
# shown again, and that the options open it.
#   switch_port/scripts/check_news.sh [BUILD]    (host-import, the default, or host)
# And a list that does not fit, which scrolls: twelve changes as long as they can
# be, and eighteen in six versions, in the languages that need most room and in
# every shape of screen (news_sample.py makes them, news_frames.py looks at them);
# one of two changes, which fits and must not move; and this version's own, which
# scrolls to its end on a wide screen.
# KEEP=FOLDER: the window in every language, and the lists that scroll, at the top,
# half way and at the end (NAME.bmp).
# JOBS: games at once (4). RUN: a command to start each one with.
# NOBUILD=1: the build that there is.
# MODELS_PACK: the published pack pinned in models.lock, as in check_language.sh.
set -uo pipefail
PORT="$(cd "$(dirname "$0")/.." && pwd)"
ROM="$(realpath "${ROM:-$PORT/../pokepinballrs.gba}")"
BUILD="${1:-host-import}"
JOBS="${JOBS:-4}"
IMPORT= NOWHERE=
[ "$BUILD" != host-import ] || IMPORT=1
[ -n "${NOBUILD:-}" ] || make -s -C "$PORT" PLATFORM=host ${IMPORT:+ROM_DATA=import} -j"$(nproc)" all news-sample-short news-sample-long news-sample-several \
    $([ -z "$IMPORT" ] || [ -n "${MODELS_PACK:-}" ] || echo models) >/dev/null \
    || { echo "the build fails"; exit 1; }
GAME="$PORT/build/$BUILD/pinballnx"
VERSION="$(sed -n 's/^#define NX_GAME_VERSION "\(.*\)"/\1/p' "$PORT/build/$BUILD/nx_version.h")"
THIS="$(echo "$VERSION" | awk -F. '{ print $1 * 1000000 + $2 * 1000 + $3 }')"
# (Beside the build, for the program and its packs to be linked, not copied: a
# symbolic link would have it look for them where it really is.)
WORK="$(mktemp -d "$PORT/build/check_news.XXXXXX")"
trap 'rm -rf "$WORK"' EXIT
export PINBALL_HEADLESS=1 LANG=en_US.UTF-8
if [ -n "$IMPORT" ]; then
    mkdir "$WORK/game"
    ln "$GAME"* "$PORT/build/$BUILD"/*.pack "$WORK/game/"
    cp --remove-destination "${MODELS_PACK:-$PORT/build/models/models.pack}" "$WORK/game/models.pack"
    # (No download from here, whatever goes wrong; and the question of the Game Boy tables answered.)
    NOWHERE="models_url=http://127.0.0.1:1/models.pack gameboy_asked=1"
    GAME="$WORK/game/pinballnx"
fi
FAILED=0
say() { printf '%-6s %s\n' "$1" "$2"; [ "$1" = ok ] || FAILED=1; }
check() { # WHAT CASE CONDITION: in the case's folder
    if (cd "$WORK/$2" && eval "$3"); then say ok "$1"; else
        say WRONG "$1 ($2, status $(cat "$WORK/$2/status")): $(cd "$WORK/$2" && ls *.bmp settings.txt 2>/dev/null | tr '\n' ' '); $(grep -E '\[error\]' "$WORK/$2/err" | tail -2)"
    fi
}

# play CASE KEYS [VARIABLE=VALUE or ARGUMENT...]: from the title's opening skipped
# to its menu, open from about frame 840 on; the window opens over it.
MENU='720 START\n724 -\n820 A\n824 -\n'
play() {
    local dir="$WORK/$1" vars=() args=()
    printf '%b\n' "$MENU$2" >"$dir/input_script.txt"
    shift 2
    for a in "$@"; do case $a in [A-Z]*) vars+=("$a") ;; *) args+=("$a") ;; esac; done
    rm -f "$dir"/*.bmp
    (cd "$dir" && env PINBALL_SIZE=640x360 PINBALL_EXIT_FRAME=1060 PINBALL_DATA_DIR="$dir" "${vars[@]}" timeout 100 ${RUN:-} "$GAME${PROGRAM:-}" \
        dump=930,1050 $NOWHERE "${args[@]}" >/dev/null 2>"$dir/err"; echo $? >"$dir/status")
}
# start CASE SETTINGS KEYS [...]: play, beside others, with those settings.
start() {
    mkdir "$WORK/$1"
    [ -z "$IMPORT" ] || ln "$WORK/import/game.pack" "$WORK/$1/"
    [ -z "$2" ] || printf '%b' "$2" >"$WORK/$1/settings.txt"
    while [ "$(jobs -rp | wc -l)" -ge "$JOBS" ]; do wait -n; done
    play "$1" "${@:3}" &
}
# (But for the graphics card's own noise.)
same() { python3 "$PORT/scripts/news_frames.py" same "$@"; }
SEEN='[ -f news_00930.bmp ]'
CLOSED='[ -f screen_01050.bmp ] && [ ! -e news_01050.bmp ]'
NONE="[ -f screen_00930.bmp ] && $CLOSED && [ ! -e news_00930.bmp ]"
KEPT="[ \"\$(grep '^version_played ' settings.txt | tail -1)\" = 'version_played $THIS' ]"
CLOSE='960 A\n964 -\n'
OLD='language 0\nremastered 1\nguide_seen 3\nvolume 70\n' # (as the 0.9.0 beta's: nothing of the version)

# A first installation: the language chosen, the ROM read, and on to the menu.
mkdir "$WORK/import"
if [ -n "$IMPORT" ]; then
    printf '20 A\n23 -\n' >"$WORK/import/input_script.txt"
    (cd "$WORK/import" && PINBALL_DATA_DIR="$WORK/import" PINBALL_SIZE=640x360 PINBALL_EXIT_FRAME=60 timeout 100 ${RUN:-} "$GAME" \
        "rom=$ROM" $NOWHERE >/dev/null 2>"$WORK/import/err")
    [ -f "$WORK/import/game.pack" ] || { tail "$WORK/import/err"; echo "FAILED: the import"; exit 1; }
    start first "$(cat "$WORK/import/settings.txt")\n" ''
fi
start new '' ''
start beta "$OLD" "$CLOSE"
start older "${OLD}version_played 900000\n" '960 B\n964 -\n'
start partial 'volume 70\n' ''
start newer "${OLD}version_played 99000000\n" ''
start start "$OLD" '960 START\n964 -\n'
start early "$OLD" '848 A\n852 -\n'
start held "$OLD" '830 A\n1100 -\n'
start arguments "$OLD" "$CLOSE" volume=30
# (On the button, which is lower the longer this version's own list is.)
start tap "${OLD}touch 1\n" '960 TOUCH 0 down .5 .88\n963 TOUCH 0 up .5 .88\n'
start tap-portrait "${OLD}touch 1\n" '960 TOUCH 0 down .5 .86\n963 TOUCH 0 up .5 .86\n' PINBALL_SIZE=360x640
start outside "${OLD}touch 1\n" '960 TOUCH 0 down .5 .03\n963 TOUCH 0 up .5 .03\n'
# (OPTIONS is the fourth of the menu, the row the last but one of the first tab.)
READ='900 DOWN\n904 -\n920 DOWN\n924 -\n940 DOWN\n944 -\n960 A\n964 -\n1100 UP\n1104 -\n1120 UP\n1124 -\n1200 A\n1204 -\n1260 B\n1264 -\n'
start options "${OLD}version_played $THIS\n" "$READ" PINBALL_EXIT_FRAME=1310 dump=1240,1300
# Lists that scroll: half way, to the end (and on, against it), and back.
THROUGH='940 DOWN\n980 -\n1020 DOWN\n1210 -\n1260 UP\n1470 -\n'
# (This version's own, with all those before it, which are more each time: one press, and long ones.)
SHORTER='940 DOWN\n944 -\n1020 DOWN\n1510 -\n1560 UP\n2070 -\n'
LONG="PINBALL_SIZE=640x360 dump=930,960,1000,1050"
several() { PROGRAM=-news-several start "$@" $LONG; }
several press "$OLD" '940 DOWN\n944 -\n1010 UP\n1014 -\n'
several wheel "$OLD" '940 WHEEL -3\n1010 WHEEL 9\n'
several drag "${OLD}touch 1\n" '940 TOUCH 0 down .5 .88\n944 TOUCH 0 move .5 .6\n948 TOUCH 0 move .5 .4\n970 TOUCH 0 up .5 .4\n'
several fling "${OLD}touch 1\n" '940 TOUCH 0 down .5 .88\n942 TOUCH 0 move .5 .75\n944 TOUCH 0 move .5 .65\n946 TOUCH 0 up .5 .55\n'
several drag-back "${OLD}touch 1\n" '940 TOUCH 0 down .5 .88\n944 TOUCH 0 move .5 .5\n960 TOUCH 0 move .5 .88\n963 TOUCH 0 up .5 .88\n'
several half-way "$OLD" '940 DOWN\n990 A\n994 -\n'
several half-way-tap "${OLD}touch 1\n" '940 WHEEL -4\n1010 TOUCH 0 down .5 .88\n1013 TOUCH 0 up .5 .88\n'
PROGRAM=-news-short start fits "$OLD" '940 DOWN\n1000 -\n' dump=930,1050
n=0
for code in $(sed -n 's/^\([a-z][a-zA-Z-]*\) .*/\1/p' "$PORT/texts/languages.txt"); do
    start "$code-land" "language $n\nremastered 1\n" '' PINBALL_SIZE=1280x720 PINBALL_EXIT_FRAME=940
    start "$code-port" "language $n\nremastered 1\n" '' PINBALL_SIZE=720x1280 PINBALL_EXIT_FRAME=940
    start "$code-end" "language $n\nremastered 1\n" "$SHORTER" PINBALL_SIZE=1280x720 PINBALL_EXIT_FRAME=2110 dump=930,1010,1550,2100
    case $code in de | fr | pt-BR | ja | zh-CN)
        for size in 1280x720 1024x768 720x1280 720x1600; do
            for kind in long several; do
                PROGRAM=-news-$kind start "scroll-$kind-$code-$size" "language $n\nremastered 1\n" "$THROUGH" PINBALL_SIZE=$size \
                    PINBALL_EXIT_FRAME=1510 dump=930,1010,1250,1500
            done
        done ;;
    esac
    n=$((n + 1))
done
wait
if [ -n "${KEEP:-}" ]; then
    mkdir -p "$KEEP"
    for f in "$WORK"/*-land/news_*.bmp "$WORK"/*-port/news_*.bmp; do cp "$f" "$KEEP/$(basename "$(dirname "$f")").bmp"; done
    for f in "$WORK"/scroll-*/news_*.bmp; do cp "$f" "$KEEP/$(basename "$(dirname "$f")")-$(basename "${f#*news_}")"; done
fi
[ -z "${KEEP:-}" ] || for c in tap options; do for f in "$WORK/$c"/*.bmp; do cp "$f" "$KEEP/$c-$(basename "$f")"; done; done

[ -z "$IMPORT" ] || check "a first installation, at its next start: nothing" first "$NONE && $KEPT"
check "no settings: nothing" new "$NONE"
check "settings without a language, nobody's yet: nothing" partial "$NONE"
check "from the 0.9.0 beta: shown over the menu, and one press closes it" beta "$SEEN && $CLOSED && $KEPT && grep -qx 'volume 70' settings.txt"
check "   the menu did not get the press: its picture is the one without the window" beta 'same screen_01050.bmp ../new/screen_01050.bmp'
check "from an older version; closed by B" older "$SEEN && $CLOSED && $KEPT && same screen_01050.bmp ../new/screen_01050.bmp"
check "closed by START" start "$SEEN && $CLOSED && same screen_01050.bmp ../new/screen_01050.bmp"
check "after a newer version: nothing" newer "$NONE"
check "a press as it opens, meant for the menu, does not close it" early "$SEEN && [ -f news_01050.bmp ]"
check "nor a button held from before" held "$SEEN && [ -f news_01050.bmp ]"
check "with settings in the arguments: that it was shown is kept, and only that" arguments "$SEEN && $CLOSED && $KEPT && grep -qx 'volume 70' settings.txt && ! grep -q 'volume 30' settings.txt"
check "a tap on its button closes it" tap "$SEEN && $CLOSED"
check "   and in 9:16" tap-portrait "$SEEN && $CLOSED"
check "a tap outside does not" outside "$SEEN && [ -f news_01050.bmp ]"
check "read again from the options, and back to them" options '[ -f news_01240.bmp ] && [ -f screen_01300.bmp ]'
for f in "$WORK"/*-land "$WORK"/*-port; do check "$(basename "$f")" "$(basename "$f")" "$SEEN"; done
list() { python3 "$PORT/scripts/news_frames.py" list "$@"; }
MOVED='[ -f news_00930.bmp ] && [ -f news_01000.bmp ] && ! list news_00930.bmp'
check "a list that fits does not move" fits "$SEEN && list news_00930.bmp news_01050.bmp"
check "a longer one: a press down, and one up" press "$MOVED news_01000.bmp && list news_00930.bmp news_01050.bmp"
check "   the mouse's wheel, down and up" wheel "$MOVED news_01000.bmp && list news_00930.bmp news_01050.bmp"
check "   a finger from the button drags it and does not press it" drag "$MOVED news_01000.bmp && list news_01000.bmp news_01050.bmp"
check "   a fling goes on, and does not press it" fling "$MOVED news_01050.bmp && ! list news_00960.bmp news_01050.bmp"
check "   nor does a finger that comes back to the button" drag-back "[ -f news_01050.bmp ] && list news_00930.bmp news_01050.bmp"
check "   A closes it half way, still moving" half-way "$SEEN && $CLOSED"
check "   and so does a tap on its button" half-way-tap "$MOVED news_01000.bmp && $CLOSED"
for f in "$WORK"/*-end; do
    f="$(basename "$f")"
    check "this version's own list to its end: $f" "$f" 'python3 "$PORT/scripts/news_frames.py" . 930 1010 1550 2100'
done
for f in "$WORK"/scroll-*; do
    f="$(basename "$f")"
    check "$f" "$f" 'python3 "$PORT/scripts/news_frames.py" . 930 1010 1250 1500'
done
play beta '' && check "the second start: nothing" beta "$NONE && $KEPT"
[ $FAILED = 0 ] && echo "All right." || exit 1
