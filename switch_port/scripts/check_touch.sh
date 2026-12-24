#!/usr/bin/env bash
# The finger on a table (src/nx_touch.c): a quick tap nudges to the side it is
# on, left, upwards from the middle or right, above and between the flippers'
# zones; a drag nudges nothing; with any button setup; and any of the three
# passes the guide's nudge step. Each tap is scripted (TOUCH lines) and what
# the game got of it is read from its log ("board keys").
#   switch_port/scripts/check_touch.sh
# Needs the Linux build (make -C switch_port PLATFORM=host).
# KEEP=FOLDER: the guide's nudge step as the finger sees it (NAME.bmp), in
# every language, both ways up.
# JOBS: games at once (4). RUN: a command to start each one with.
set -uo pipefail
PORT="$(cd "$(dirname "$0")/.." && pwd)"
GAME="${GAME:-$PORT/build/host/pinballnx}"
JOBS="${JOBS:-4}"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
export PINBALL_HEADLESS=1 LANG=en_US.UTF-8
FAILED=0

# NAME SCRIPT LAST SIZE [VARIABLE=VALUE or ARGUMENT...]
game() {
    local dir="$TMP/$1" last="$3" size="$4" vars=() args=()
    mkdir "$dir"
    printf '%s\n' "$2" >"$dir/keys.txt"
    shift 4
    for a in "$@"; do case $a in [A-Z]*) vars+=("$a") ;; *) args+=("$a") ;; esac; done
    (cd "$dir" && env PINBALL_SIZE="$size" PINBALL_EXIT_FRAME="$last" PINBALL_DATA_DIR="$dir" "${vars[@]}" \
        timeout 200 ${RUN:-} "$GAME" script=keys.txt "${args[@]}" >"$dir/out" 2>"$dir/err"; echo $? >"$dir/status")
}

# From the title to a board, the ball left at the plunger.
RUBY="$(sed -n '1,/^1554 /p' "$PORT/scripts/input/soak_ruby.txt")"
SAPPHIRE="$(sed -n '1,/^1554 /p' "$PORT/scripts/input/play_sapphire.txt")"

# The keys the game gets (GBA's bits), with the type A of a new save.
declare -A KEY=([left]=0x200 [right]=0x100 [up]=0x300 [flip-left]=0x020 [flip-right]=0x001 [none]=-)

# taps FROM TOP: the script of the taps and drags from frame FROM on a screen
# whose flippers' zones start at TOP of its height; fills LINES and WANT.
taps() {
    local t=$1 top=$2 above below
    above="$(awk "BEGIN { print $top - .015 }")"
    below="$(awk "BEGIN { print $top + .015 }")"
    LINES= WANT=
    one() { # WHAT X Y [X2 Y2]: down at X Y, moved and lifted at X2 Y2
        LINES+="$t TOUCH 0 down $2 $3"$'\n'
        [ $# -le 3 ] || LINES+="$((t + 2)) TOUCH 0 move $4 $5"$'\n'
        LINES+="$((t + 4)) TOUCH 0 up ${4:-$2} ${5:-$3}"$'\n'
        WANT+="$t ${KEY[$1]} $2,$3${4:+-$4,$5}"$'\n'
        t=$((t + 40))
    }
    for y in .2 $above; do
        one left .02 $y; one left .34 $y; one up .36 $y; one up .5 $y; one up .64 $y; one right .66 $y; one right .98 $y
    done
    one flip-left .34 $below; one up .36 $below; one up .5 $below; one up .64 $below; one flip-right .66 $below
    one flip-left .1 .85; one flip-right .9 .85
    # (By where it went down: a finger that rolls a little over the limit.)
    one left .347 .3 .353 .3
    one up .353 .3 .347 .3
    for x in .15 .5 .85; do
        one none $x .3 $x .5; one none $x .5 $x .3; one none $x .3 .5 .35
    done
    END=$((t + 40))
}

# NAME FROM SCRIPT SIZE TOP [VARIABLE=VALUE or ARGUMENT...]
table() {
    local name="$1" from="$2" script="$3" size="$4" top="$5"
    shift 5
    taps "$from" "$top"
    game "$name" "$script"$'\n'"$LINES" "$END" "$size" save=0 touch=1 guide_seen=3 "$@"
    printf '%s' "$WANT" >"$TMP/$name/want"
}

judge() {
    python3 -I - "$TMP/$1" "$1" "${FIELD[$1]:-0}" <<'PY' || FAILED=1
import re, sys
folder, name, field = sys.argv[1], sys.argv[2], sys.argv[3]
status = open(folder + '/status').read().strip()
log = open(folder + '/err').read()
if status != '0' or re.search(r'^\[error\]', log, re.M):
    sys.exit(f'WRONG  {name}: status {status}\n' + log[-1500:])
want = [l.split() for l in open(folder + '/want').read().split('\n') if l]
got = [(int(f), '0x' + k) for k, f in re.findall(r'board keys 0x([0-9A-F]{3}) at frame (\d+)', log)]
# (The board and the mode the case is named for, and not another.)
fields = re.findall(r'frame \d+ main 2 sub \d+ field (\d+)', log)
classic = re.findall(r'board keys 0x[0-9A-F]{3} at frame \d+( classic)?', log)
if not fields or fields[-1] != field:
    sys.exit(f'WRONG  {name}: field {fields[-1] if fields else "none"}, not {field}')
if set(classic) != {' classic' if name == 'classic' else ''}:
    sys.exit(f'WRONG  {name}: not in the mode asked for')
bad = []
for i, (frame, key, where) in enumerate(want):
    end = int(want[i + 1][0]) if i + 1 < len(want) else int(frame) + 40
    seen = [k for f, k in got if int(frame) <= f < end]
    if seen != ([] if key == '-' else [key]):
        bad.append(f'  at {where} (frame {frame}): {seen or "nothing"}, not {key}')
if bad:
    sys.exit(f'WRONG  {name}: {len(bad)} of {len(want)}\n' + '\n'.join(bad))
print(f'ok     {name}: {len(want)} taps and drags')
PY
}

# The board each case is to be on (the game's FIELD_*; Ruby, 0).
declare -A FIELD=([sapphire]=1 [sapphire-portrait]=1 [bonus]=3 [bonus-portrait]=7)

wait_room() { while [ "$(jobs -rp | wc -l)" -ge "$JOBS" ]; do wait -n; done; }
NAMES=()
start() { NAMES+=("$1"); wait_room; table "$@" & }

start ruby 2000 "$RUBY" 640x360 .60
start ruby-portrait 2000 "$RUBY" 360x640 .70
start sapphire 2000 "$SAPPHIRE" 640x360 .60
start sapphire-portrait 2000 "$SAPPHIRE" 360x640 .70
start bonus 2400 "$RUBY" 640x360 .60 PINBALL_DEBUG=1700:kecleon
start bonus-portrait 2400 "$RUBY" 360x640 .70 PINBALL_DEBUG=1700:spheal
start classic 2000 "$RUBY" 640x360 .60 classic=1
start shoulders-off 2000 "$RUBY" 640x360 .60 shoulders=0
# A setup of the player's own, made in the pause's options: the right flipper
# given to Y; its two Bs lead back to the game. The player's setup plays
# through its own key for each input, Up for the upward nudge.
OWN=$'1930 START\n1934 -\n1950 DOWN\n1954 -\n1965 A\n1969 -\n2000 R\n2004 -\n2030 DOWN\n2034 -\n2045 DOWN\n2049 -\n2060 A\n2064 -\n2090 Y\n2110 -\n2130 B\n2134 -\n2150 B\n2154 -'
KEY[up]=0x040
start own-setup 2400 "$RUBY"$'\n'"$OWN" 640x360 .60
KEY[up]=0x300

# The guide: to the nudge's step with the flippers, then one tap. Its step
# done at that frame.
PLAY=$'2000 A\n2070 -'
for f in $(seq 2300 60 2900); do PLAY+=$'\n'"$f LEFT+A"$'\n'"$((f + 8)) -"; done
# (The last on a flipper by finger: the cards then speak of fingers.)
PLAY+=$'\n2960 TOUCH 0 down .1 .85\n2968 TOUCH 0 up .1 .85'
# NAME X SIZE [ARG...]
guide() {
    local name="$1" x="$2" size="$3"
    shift 3
    game "$name" "$RUBY"$'\n'"$PLAY"$'\n'"3100 TOUCH 0 down $x .3"$'\n'"3104 TOUCH 0 up $x .3" 3200 "$size" save=0 touch=1 guide=1 "$@"
}
for side in left:.15 middle:.5 right:.85; do
    NAMES+=("guide-${side%:*}")
    wait_room
    guide "guide-${side%:*}" "${side#*:}" 640x360 &
done
wait

for n in "${NAMES[@]}"; do
    case $n in
    guide-*)
        found="$(sed -n 's/.*guide (frame \([0-9]*\),.*: nudge done.*/\1/p' "$TMP/$n/err")"
        if [ "${found:-0}" -ge 3100 ] && [ "$found" -le 3120 ]; then echo "ok     $n: the step done by the tap"; else
            echo "WRONG  $n: the step done at ${found:-no frame}, not at the tap"; FAILED=1; fi ;;
    *) judge "$n" ;;
    esac
done

if [ -n "${KEEP:-}" ]; then
    mkdir -p "$KEEP"
    n=0
    for code in $(sed -n 's/^\([a-z][a-zA-Z-]*\) .*/\1/p' "$PORT/texts/languages.txt"); do
        for size in 1280x720 720x1280; do
            wait_room
            guide "shot-$code-$size" .5 "$size" "language=$n" remastered=1 dump=3095 &
        done
        n=$((n + 1))
    done
    wait
    for d in "$TMP"/shot-*; do cp "$d"/screen_03095.bmp "$KEEP/$(basename "$d" | sed s/shot-//).bmp"; done
fi
[ $FAILED = 0 ] && echo "All right." || exit 1
