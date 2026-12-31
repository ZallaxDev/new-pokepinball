#!/usr/bin/env bash
# The first run's language list (src/fe_language.c): who is asked and who is
# not, what is chosen and kept, with keys and with the finger. Then the
# options' language stepper, carrying the saved setting over to each run.
# Check the Chinese data, both text atlases and CJK line breaking first.
#   switch_port/scripts/check_language.sh
# KEEP: a folder to leave the screens in (NAME_language_*.bmp).
# MODELS_PACK: the models.pack models.lock names, downloaded (default: build/models's,
# which `make models` builds from the models' sources, not in the public repository).
set -uo pipefail
PORT="$(cd "$(dirname "$0")/.." && pwd)"
ROM="$(realpath "${ROM:-$PORT/../pokepinballrs.gba}")"
python3 "$PORT/scripts/check_zh_cn.py" || exit 1
make -s -C "$PORT" PLATFORM=host ROM_DATA=import -j"$(nproc)" all check-wrap $([ -n "${MODELS_PACK:-}" ] || echo models) >/dev/null || { echo "the build or line-break check fails"; exit 1; }
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
mkdir "$WORK/game"
cp "$PORT/build/host-import/pinballnx" "$PORT"/build/host-import/*.pack "$WORK/game/"
cp "${MODELS_PACK:-$PORT/build/models/models.pack}" "$WORK/game/models.pack"
DATA="$WORK/data"
export PINBALL_HEADLESS=1 PINBALL_DATA_DIR="$DATA" PINBALL_SIZE=640x360
FAILED=0
say() { printf '%-6s %s\n' "$1" "$2"; [ "$1" = ok ] || FAILED=1; }

# NAME: an empty data folder (settings.txt from stdin, if there is something).
new() { NAME=$1; rm -rf "$DATA"; mkdir "$DATA"; }
# SYSTEM KEYS [VARIABLE=VALUE or ARGUMENT...]: KEYS an input script in one
# line; the game is left at frame 60 of the last screen.
run() {
    local system=$1 vars=() args=()
    printf '%b\n' "$2" >"$DATA/input_script.txt"
    shift 2
    for a in "$@"; do case $a in [A-Z]*) vars+=("$a") ;; *) args+=("$a") ;; esac; done
    rm -f "$DATA"/*.bmp
    (cd "$WORK" && env LANG="$system" PINBALL_EXIT_FRAME=60 "${vars[@]}" timeout 60 "$WORK/game/pinballnx" save=0 \
        "rom=$ROM" dump=8,50 "${args[@]}" >/dev/null 2>"$WORK/err")
    STATUS=$?
    [ -z "${KEEP:-}" ] || { mkdir -p "$KEEP"; for f in "$DATA"/language_*.bmp; do [ ! -e "$f" ] || cp "$f" "$KEEP/${NAME// /-}_${f##*/}"; done; }
}
asked() { [ -f "$DATA/language_00008.bmp" ]; }
waits() { [ -f "$DATA/language_00050.bmp" ] && [ ! -e "$DATA/game.pack" ]; }
kept() { grep -sqx "language $1" "$DATA/settings.txt"; }  # 0 English, 1 Spanish
unsaved() { ! grep -sq language "$DATA/settings.txt"; }
played() { [ $STATUS = 0 ] && [ -f "$DATA/game.pack" ] && ! grep -q '\[error\]' "$WORK/err"; }
check() {
    local what=$1
    shift
    if eval "$@"; then say ok "$what"; else say WRONG "$what (status $STATUS): $(ls "$DATA" | tr '\n' ' '); $(grep -E 'language|error' "$WORK/err" | tail -3)"; fi
}
A='20 A\n23 -'

new spanish; run es_ES.UTF-8 ''
check "asked before anything else, and it waits" 'asked && waits && unsaved'
run es_ES.UTF-8 "$A"
check "A: the system's is kept, and the game goes on" 'asked && kept 1 && played'
run en_US.UTF-8 ''
check "   not asked again, whatever the system says now" '! asked && kept 1 && played'
rm "$DATA/game.pack"; run en_US.UTF-8 ''
check "   nor if it was left before the import" '! asked && kept 1 && played'
rm "$DATA/settings.txt"; run en_US.UTF-8 ''
check "the game's data and no settings: not asked" '! asked && played'
new override; run en_US.UTF-8 "10 DOWN\n13 -\n$A" volume=30
check "with another setting in the arguments: kept, and only it" 'asked && kept 1 && played && ! grep -q volume "$DATA/settings.txt" && grep -qx "remastered 1" "$DATA/settings.txt"'
new start; run es_MX.UTF-8 '20 START\n23 -'
check "another country's Spanish; START as A" 'asked && kept 1 && played'
new english; run en_GB.UTF-8 "$A"; check "English" 'asked && kept 0 && played'
new down; run en_US.UTF-8 "10 DOWN\n13 -\n$A"; check "down: Spanish" 'kept 1 && played'
new wrap; run en_US.UTF-8 "10 UP\n13 -\n$A"; check "up from the first: Simplified Chinese" 'kept 7 && played'
run ja_JP.UTF-8 ''; check "the chosen Chinese survives a change of system language" '! asked && kept 7 && played'
new wrap-down; run zh_CN.UTF-8 "10 DOWN\n13 -\n$A"; check "down from Chinese: English" 'kept 0 && played'
new japanese; run zh_CN.UTF-8 "10 UP\n13 -\n$A"; check "up from Chinese: Japanese as before" 'kept 6 && played'
new around; run en_US.UTF-8 "6 DOWN\n9 -\n12 DOWN\n15 -\n$A"; check "down twice: French" 'kept 2 && played'
# (settings number: the line in texts/languages.txt)
for case in fr_FR.UTF-8:2 de_AT.UTF-8:3 it_IT.UTF-8:4 pt_BR.UTF-8:5 pt_PT.UTF-8:5 ja_JP.UTF-8:6 \
            zh_CN.UTF-8:7 zh-CN:7 zh-Hans:7 zh-Hans-CN:7 zh_SG:7 zh:7 C:0 :0; do
    system=${case%:*}
    new "system-${system:-none}"; run "$system" "$A"; check "a system in \"$system\": language ${case##*:}" "asked && kept ${case##*:} && played"
done
new held; run es_ES.UTF-8 '0 A\n40 -'
check "a button held from before chooses nothing" 'asked && waits && unsaved'
new quit; run en_US.UTF-8 '10 DOWN\n13 -\n20 B\n23 -'
check "B leaves: nothing imported nor kept" '[ $STATUS = 0 ] && asked && ! waits && unsaved && [ ! -e "$DATA/game.pack" ]'
run en_US.UTF-8 ''; check "   and asked the next time" 'asked && waits'

# Those who have played already.
new save; head -c 32768 /dev/zero >"$DATA/pokepinball.sav"; run es_ES.UTF-8 ''
check "a saved game and no settings: not asked" '! asked && played'
new settings; echo 'language 0' >"$DATA/settings.txt"; run es_ES.UTF-8 ''
check "a language in the settings: not asked, and kept" '! asked && kept 0 && played'
new partial; echo 'volume 40' >"$DATA/settings.txt"; run es_ES.UTF-8 "$A"
check "settings without a language: asked, and the rest of them kept" 'asked && kept 1 && grep -qx "volume 40" "$DATA/settings.txt"'
new argument; run es_ES.UTF-8 '' language=0; check "language= in the arguments: not asked" '! asked && played'

# One step right in the options at each start, from an old settings file.
# No language= argument here: all the numbers, including 7, must survive a
# restart. Keep the system's different from the language being loaded.
new options
printf 'language 0\nvolume 40\nversion_played 999999999\ngameboy_asked 1\n' >"$DATA/settings.txt"
menu='720 START\n724 -\n820 A\n824 -\n900 DOWN\n904 -\n920 DOWN\n924 -\n940 DOWN\n944 -\n960 A\n964 -\n'
for next in 1 2 3 4 5 6 7 0; do
    system=zh_CN.UTF-8
    [ "$next" != 0 ] || system=en_US.UTF-8
    run "$system" "$menu"'1100 RIGHT\n1104 -\n1170 B\n1174 -' PINBALL_EXIT_FRAME=1240 dump=1150
    check "options: step to $next and save" '! asked && played && kept "$next" && grep -qx "volume 40" "$DATA/settings.txt"'
done

# The finger: the rows, then the button (of 16:9 and 9:16). And with the touch
# controls off, as they are at first but on Android.
tap() { printf '%d TOUCH 0 down %s\\n%d TOUCH 0 up %s\\n' "$1" "$2" $(($1 + 3)) "$2"; }
finger() { new "$1"; echo 'touch 1' >"$DATA/settings.txt"; }
finger tap; run en_US.UTF-8 "$(tap 10 '.5 .372')"
check "a tap on Spanish chooses it, and waits" 'asked && waits'
run en_US.UTF-8 "$(tap 10 '.5 .372')$(tap 25 '.91 .928')"
check "   and the button goes on" 'asked && kept 1 && played'
finger tap-french; run en_US.UTF-8 "$(tap 10 '.5 .439')$(tap 25 '.91 .928')"
check "a tap on French chooses it" 'kept 2 && played'
finger tap-quit; run en_US.UTF-8 "$(tap 10 '.79 .928')"
check "the other button leaves" '[ $STATUS = 0 ] && asked && ! waits && unsaved'
finger tap-portrait; run en_US.UTF-8 "$(tap 10 '.5 .378')$(tap 25 '.6 .959')" PINBALL_SIZE=360x640
check "the same in 9:16" 'asked && kept 1 && played'
finger tap-chinese; run ja_JP.UTF-8 "$(tap 10 '.5 .777')$(tap 25 '.91 .928')"
check "a tap on Chinese from Japanese in 16:9" 'asked && kept 7 && played'
finger tap-chinese-portrait; run en_US.UTF-8 "$(tap 10 '.5 .695')$(tap 25 '.6 .959')" PINBALL_SIZE=360x640
check "a tap on Chinese from English in 9:16" 'asked && kept 7 && played'
finger tap-chinese-tablet; run en_US.UTF-8 "$(tap 10 '.5 .777')$(tap 25 '.90 .928')" PINBALL_SIZE=640x480
check "a tap on Chinese in 4:3" 'asked && kept 7 && played'
finger tap-chinese-upright; run en_US.UTF-8 "$(tap 10 '.5 .803')$(tap 25 '.6 .945')" PINBALL_SIZE=480x640
check "a tap on Chinese in 3:4" 'asked && kept 7 && played'
new untouched; run en_US.UTF-8 "$(tap 10 '.5 .372')$(tap 25 '.92 .941')"
check "the same with the touch controls off, on the buttons' names" 'asked && kept 1 && played'
new tap-choose; run en_US.UTF-8 "$(tap 10 '.74 .941')"
check "a tap on the arrows' name does nothing" 'asked && waits'
[ $FAILED = 0 ] && echo "All right." || exit 1
