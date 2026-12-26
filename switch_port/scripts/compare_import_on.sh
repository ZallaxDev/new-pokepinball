#!/usr/bin/env bash
# compare_import.sh on the other platforms: the build that reads the player's
# ROM (ROM_DATA=import) against the one that carries the game's data, each
# playing the same scripts on the same machine. The GBA's picture
# (frame_*.bmp) and all the sound the game mixes (audio.wav) have to be the
# same, bit for bit; the screen (screen_*.bmp) too, or no more than a GPU's
# few levels apart (on a console or a phone the field select's boards are
# drawn by the import build itself: those screens are kept, to be looked at).
# The log has to show the sound reaching the device:
# the game's sound plays from the first game on, right after the import, with
# no restart.
#   switch_port/scripts/compare_import_on.sh windows|switch|android [NAME...]
#     windows  the two ZIPs under Wine (Proton's by default: WINE=...), drawn
#              by Mesa in software as on Linux.
#     switch   the two NROs in Ryujinx, on a copy of its folder (RYUJINX_DIR,
#              default ~/.config/Ryujinx), which is left as it was. STRESS=1:
#              once the sound plays, the console's threads are kept from
#              running for 15 s while every core is busy, as on a busy
#              computer (SDL's sound on the Switch stopped for good then).
#              IMPORT_NRO: another import NRO than the one built (an older one).
#     android  the two debug APKs on a phone over adb (SERIAL, or the only
#              one). The installed app and its files are kept first (in
#              build/compare_import, until they are put back) and put back
#              after, and checked to be the same; so is the screen's rotation,
#              held upright meanwhile where the phone lets adb change it.
#              Quality is not adapted (adaptive=0).
# NAME: first (the game that follows the import, in the same run), ruby,
# sapphire, kyogre; all without names. Builds what it needs (in Docker; the
# host build first). KEEP: a folder to leave the frames in.
# ROM: the ROM to import (default: the one the repository builds).
# MODELS_PACK: the models.pack models.lock names (default: build/models's).
set -uo pipefail
REPO="$(cd "$(dirname "$0")/../.." && pwd)"
PORT="$REPO/switch_port"
PLATFORM="${1:-}"
case "$PLATFORM" in windows | switch | android) shift ;; *) sed -n 2,31p "$0"; exit 1 ;; esac
ONLY=" $* "
ROM="$(realpath "${ROM:-$REPO/pokepinballrs.gba}")"
# The names the builds give their files, folders and app.
SLUG="$(sed -n 's/^GAME_SLUG := //p' "$PORT/product.mk")"
APP_ID="$(sed -n 's/^ANDROID_ID := //p' "$PORT/product.mk")"
MODELS="$(realpath "${MODELS_PACK:-$PORT/build/models/models.pack}")"
[ -s "$MODELS" ] || { echo "no $MODELS: make the host build first"; exit 1; }
WORK="${KEEP:-$(mktemp -d)}"
mkdir -p "$WORK"
CLEANUP=() HOGS=()
cleanup() {
    trap '' INT TERM HUP # (what is put back is not cut halfway)
    [ ${#HOGS[@]} = 0 ] || kill "${HOGS[@]}" 2>/dev/null
    for c in "${CLEANUP[@]}"; do eval "$c"; done
    [ -n "${KEEP:-}" ] || rm -rf "$WORK"
}
trap cleanup EXIT
every() { seq -s, "$1" "$3" "$2"; } # FIRST LAST STEP
# The game takes only the models.pack models.lock names. When the models have
# changed since they were published, the import build is made for this one
# (MODELS_LOCK), and says so: that build is not one to give.
LOCK=
if ! { grep -qx "size $(stat -c %s "$MODELS")" "$PORT/models.lock" &&
    grep -qx "sha256 $(sha256sum "$MODELS" | cut -d' ' -f1)" "$PORT/models.lock"; }; then
    mkdir -p "$PORT/build/compare_import"
    { grep '^url ' "$PORT/models.lock"; echo "size $(stat -c %s "$MODELS")"; echo "sha256 $(sha256sum "$MODELS" | cut -d' ' -f1)"; } \
        >"$PORT/build/compare_import/models.lock.new"
    cmp -s "$PORT/build/compare_import/models.lock.new" "$PORT/build/compare_import/models.lock" &&
        rm "$PORT/build/compare_import/models.lock.new" ||
        mv "$PORT/build/compare_import/models.lock.new" "$PORT/build/compare_import/models.lock"
    LOCK="MODELS_LOCK=build/compare_import/models.lock"
    echo "models.lock is not of $MODELS: the import build made for this one (make it again without $LOCK)"
fi

# NAME LAST FRAMES ARGUMENTS...: the cases, as compare_import.sh's (smaller).
CASES=(
    "first 2800 $(every 600 2800 100) script=@play_sapphire"
    "ruby 3600 $(every 600 3600 150) script=@soak_ruby"
    "sapphire 3600 $(every 600 3600 150) script=@play_sapphire"
    "kyogre 2800 $(every 1700 2800 100) script=@soak_ruby debug=1700:kyogre"
)

# ── Windows ─────────────────────────────────────────────────────────────────
windows_setup() {
    if [ -z "${WINE:-}" ]; then
        for w in "$HOME"/.steam/steam/steamapps/common/Proton*/files/bin/wine \
            "$HOME"/.local/share/Steam/steamapps/common/Proton*/files/bin/wine "$(command -v wine)"; do
            [ -x "$w" ] && WINE="$w" && break
        done
    fi
    [ -x "${WINE:-}" ] || { echo "no Wine: install Proton from Steam, or give WINE=/path/to/wine"; exit 1; }
    export WINEPREFIX="$WORK/prefix" WINEDEBUG=-all LANG=C WINEDLLOVERRIDES=winemenubuilder.exe=d
    export LIBGL_ALWAYS_SOFTWARE=1 __GLX_VENDOR_LIBRARY_NAME=mesa
    [ ! -f /usr/share/glvnd/egl_vendor.d/50_mesa.json ] || export __EGL_VENDOR_LIBRARY_FILENAMES=/usr/share/glvnd/egl_vendor.d/50_mesa.json
    CLEANUP+=('"${WINE%/*}/wineserver" -k 2>/dev/null')
    mkdir -p "$WINEPREFIX"
    for flavour in embed import; do
        local zip="$PORT/build/win$([ $flavour = import ] && echo -import)/$SLUG-windows$([ $flavour = embed ] && echo -private).zip"
        "$PORT/docker/dk.sh" "make -C switch_port PLATFORM=win ROM_DATA=$flavour $([ $flavour = import ] && echo "$LOCK") -j$(nproc) zip" >"$WORK/build-$flavour.log" 2>&1 ||
            { tail -n 20 "$WORK/build-$flavour.log"; echo "the Windows $flavour build fails"; exit 1; }
        rm -rf "$WORK/win-$flavour" && python3 -I -m zipfile -e "$zip" "$WORK/win-$flavour"
    done
    cp "$MODELS" "$(dirname "$(echo "$WORK"/win-import/*/$SLUG.exe)")/" # (as if downloaded)
    # The import build draws the field select's boards itself, here with Mesa
    # in software: the other's, drawn by this PC's GPU, drawn again so.
    make -s -C "$PORT" PLATFORM=host -j"$(nproc)" >/dev/null || { echo "the host build fails"; exit 1; }
    sh "$PORT/scripts/menu_boards.sh" "$PORT/build/host/pinballnx" "$WORK/boards.pack" &&
        mv "$WORK/boards.pack" "$(dirname "$(echo "$WORK"/win-embed/*/$SLUG.exe)")/boards.pack" ||
        { echo "no pictures of the boards"; exit 1; }
    "$WINE" wineboot -i >/dev/null 2>&1
    echo "Wine: $("$WINE" --version), Mesa in software"
}
# FLAVOUR DIR LAST FRAMES ARGUMENTS...
windows_run() {
    local flavour=$1 dir=$2 last=$3 frames=$4
    shift 4
    (cd "$dir" && PINBALL_HEADLESS=1 PINBALL_DATA_DIR="Z:$dir" PINBALL_SIZE=640x360 PINBALL_EXIT_FRAME=$((last + 1)) \
        timeout 900 "$WINE" "$(echo "$WORK/win-$flavour"/*/$SLUG.exe)" save=0 language=0 gameboy_asked=1 wav=1 antialias=0 \
        "dump=$frames" "$@" >/dev/null 2>"$dir/err")
    echo $? >"$dir/status"
}
windows_rom() { echo "Z:$ROM"; }

# ── Switch (Ryujinx) ────────────────────────────────────────────────────────
switch_setup() {
    RYU="$(command -v ryujinx || command -v Ryujinx)" || { echo "no Ryujinx"; exit 1; }
    ! pgrep -f -i '(^|/)ryujinx( |$)' >/dev/null || { echo "Ryujinx is running: close it first"; exit 1; }
    local conf="${RYUJINX_DIR:-$HOME/.config/Ryujinx}"
    # (Ryujinx writes its own logs in its usual folder even with -r, and
    # removes the oldest there: the folder is kept and put back.)
    LOGS="$conf/Logs"
    if [ -d "$LOGS" ]; then
        rm -rf "$WORK/logs" && mkdir -p "$WORK/logs" && cp -a "$LOGS/." "$WORK/logs/" ||
            { echo "Ryujinx's logs cannot be kept"; exit 1; }
        CLEANUP+=('pkill -9 -f -i "(^|/)ryujinx( |$)"; sleep 1; rm -rf "${LOGS:?}"/* && cp -a "$WORK/logs/." "$LOGS/"')
    else
        CLEANUP+=('pkill -9 -f -i "(^|/)ryujinx( |$)"; sleep 1; rm -rf "${LOGS:?}"')
    fi
    ROOT="$WORK/ryujinx"
    rm -rf "$ROOT" && cp -a "$conf" "$ROOT" && rm -rf "$ROOT/Logs" "$ROOT/sdcard/switch/$SLUG"
    mkdir -p "$ROOT/sdcard/roms/gba" && cp "$ROM" "$ROOT/sdcard/roms/gba/rom.gba"
    "$PORT/docker/dk.sh" "make -C switch_port -j$(nproc) && make -C switch_port ROM_DATA=import $LOCK -j$(nproc)" \
        >"$WORK/build.log" 2>&1 || { tail -n 20 "$WORK/build.log"; echo "the NROs do not build"; exit 1; }
    cp "$PORT/$SLUG.nro" "$WORK/embed.nro" && cp "${IMPORT_NRO:-$PORT/$SLUG-import.nro}" "$WORK/import.nro"
    echo "Ryujinx: $(pacman -Q ryujinx 2>/dev/null || echo "$RYU"), on a copy of its folder"
}
switch_run() {
    local flavour=$1 dir=$2 last=$3 frames=$4 data="$ROOT/sdcard/switch/$SLUG"
    shift 4
    rm -rf "$data" && mkdir -p "$data"
    [ ! -f "$dir/game.pack" ] || mv "$dir/game.pack" "$data/"
    [ $flavour = embed ] || cp "$MODELS" "$data/"
    printf '%s\n' save=0 language=0 gameboy_asked=1 wav=1 "exit=$((last + 1))" "dump=$frames" "$@" >"$data/args.txt"
    "$RYU" -r "$ROOT" "$WORK/$flavour.nro" >"$dir/emu.log" 2>&1 &
    local pid=$! status=1
    # Done when audio.wav has its header (written as the game ends), or 15 minutes.
    local stressed=
    for _ in $(seq 900); do
        sleep 1
        if [ "$(head -c 4 "$data/audio.wav" 2>/dev/null | tr -d "\0")" = RIFF ]; then status=0; break; fi
        kill -0 $pid 2>/dev/null || break
        if [ -n "${STRESS:-}" ] && [ -z "$stressed" ] && grep -q "audio queue:" "$data/log.txt" 2>/dev/null; then
            stress $pid
            stressed=1
        fi
    done
    sleep 2
    kill $pid 2>/dev/null; sleep 2; kill -9 $pid 2>/dev/null; wait $pid 2>/dev/null
    find "$data" -maxdepth 1 -type f -not -name models.pack -not -name args.txt -exec mv {} "$dir/" \;
    echo $status >"$dir/status"
}
# PID: the sound is playing; the console's threads (Ryujinx's HLE.*, not its
# own audio workers) kept from running for 15 s, every core busy meanwhile.
stress() {
    local t
    echo "    (stress: the console's threads held off for 15 s)" >&2
    for _ in $(seq "$(nproc)"); do (while :; do :; done) & HOGS+=($!); done
    for _ in $(seq 15); do
        for t in /proc/$1/task/*; do
            case "$(cat "$t/comm" 2>/dev/null)" in HLE.*) chrt -i -p 0 "${t##*/}" 2>/dev/null ;; esac
        done
        sleep 1
    done
    kill "${HOGS[@]}" 2>/dev/null
    HOGS=()
    for t in /proc/$1/task/*; do chrt -o -p 0 "${t##*/}" 2>/dev/null; done
}
switch_rom() { echo "sdmc:/roms/gba/rom.gba"; }

# ── Android ─────────────────────────────────────────────────────────────────
# (What adb writes in the app's folders the app may not read: files reach them
# through /data/local/tmp, copied by the app's own user, run-as.)
as_app() { "${ADB[@]}" shell "run-as $PKG sh -c '$1'"; }
android_setup() {
    . "$REPO/android_port/scripts/env.sh" # (adb, and what build.sh needs)
    ADB=(adb ${SERIAL:+-s "$SERIAL"})
    # (Only the app these builds install over is kept and put back: one with
    # another id, an older build's, is not touched.)
    PKG=$APP_ID
    FILES=/sdcard/Android/data/$PKG/files
    "${ADB[@]}" get-state >/dev/null || { echo "no phone (SERIAL=...)"; exit 1; }
    local apk
    apk="$("${ADB[@]}" shell pm path $PKG | sed -n 's/^package://p' | head -1 | tr -d '\r')"
    # (Its own folder can only be kept and put back if it is a debug build.)
    [ -z "$apk" ] || "${ADB[@]}" shell run-as $PKG true >/dev/null 2>&1 ||
        { echo "the installed $PKG is not a debug build: its save could not be kept; uninstall it or keep it yourself"; exit 1; }
    for flavour in embed import; do
        env ${LOCK:+$([ $flavour = import ] && echo "$LOCK")} ABIS=arm64-v8a VARIANT=debug ROM_DATA=$flavour \
            "$REPO/android_port/scripts/build.sh" >"$WORK/build-$flavour.log" 2>&1 &&
            cp "$REPO/android_port/build/$SLUG$([ $flavour = import ] && echo -import)-debug.apk" "$WORK/$flavour.apk" ||
            { tail -n 20 "$WORK/build-$flavour.log"; echo "the $flavour APK does not build"; exit 1; }
    done
    # What is installed, kept where a crash or a restart does not take it: the
    # APK, the app's own folder and its files.
    KEPT="$PORT/build/compare_import/android-kept-$(date +%s)"
    mkdir -p "$KEPT"
    if [ -n "$apk" ]; then
        "${ADB[@]}" shell am force-stop $PKG
        "${ADB[@]}" pull "$apk" "$KEPT/app.apk" >/dev/null || { echo "the installed APK cannot be kept"; exit 1; }
        "${ADB[@]}" exec-out "run-as $PKG tar -cf - . 2>/dev/null" >"$KEPT/private.tar" &&
            "${ADB[@]}" exec-out "tar -cf - -C $FILES . 2>/dev/null" >"$KEPT/files.tar" &&
            tar -tf "$KEPT/private.tar" >/dev/null && tar -tf "$KEPT/files.tar" >/dev/null &&
            android_sums >"$KEPT/sums" && grep -qx "files:" "$KEPT/sums" ||
            { echo "the app's files cannot be kept"; exit 1; }
        CLEANUP+=('android_restore')
    else
        CLEANUP+=('"${ADB[@]}" uninstall $PKG >/dev/null 2>&1; "${ADB[@]}" shell rm -rf /sdcard/Android/data/$PKG; rm -rf "$KEPT"')
    fi
    # The screen held upright (the app follows the user's rotation), put back
    # after. Some phones do not let adb change it: then a screen turned in one
    # run shows as another size, and fails.
    local auto user
    auto="$("${ADB[@]}" shell settings get system accelerometer_rotation | tr -d '\r')"
    user="$("${ADB[@]}" shell settings get system user_rotation | tr -d '\r')"
    CLEANUP+=("android_setting accelerometer_rotation '$auto'; android_setting user_rotation '$user'")
    "${ADB[@]}" shell settings put system user_rotation 0 >/dev/null 2>&1 &&
        "${ADB[@]}" shell settings put system accelerometer_rotation 0 >/dev/null 2>&1 ||
        echo "(the screen's rotation cannot be held on this phone: leave it upright)"
    "${ADB[@]}" push "$ROM" /data/local/tmp/compare-rom.gba >/dev/null
    "${ADB[@]}" push "$MODELS" /data/local/tmp/compare-models.pack >/dev/null
    CLEANUP+=('"${ADB[@]}" shell rm -f /data/local/tmp/compare-rom.gba /data/local/tmp/compare-models.pack /data/local/tmp/compare-game.pack')
    INSTALLED=
    echo "Android: $("${ADB[@]}" shell getprop ro.product.model | tr -d '\r'), $("${ADB[@]}" shell getprop ro.build.version.release | tr -d '\r')"
}
# (Each part under its own line: a part that cannot be read leaves its line out.)
android_sums() {
    "${ADB[@]}" shell "run-as $PKG sh -c 'echo private: && find . -type f -exec md5sum {} + | sort -k2' &&
        cd $FILES && echo files: && find . -type f -exec md5sum {} + | sort -k2" | tr -d '\r'
}
android_setting() { # NAME VALUE (null: there was none)
    if [ "$2" = null ]; then "${ADB[@]}" shell settings delete system "$1" >/dev/null 2>&1
    else "${ADB[@]}" shell settings put system "$1" "$2" >/dev/null 2>&1; fi
}
android_restore() {
    "${ADB[@]}" shell am force-stop $PKG
    "${ADB[@]}" install -r -d "$KEPT/app.apk" >/dev/null 2>&1 ||
        { "${ADB[@]}" uninstall $PKG >/dev/null; "${ADB[@]}" install "$KEPT/app.apk" >/dev/null; }
    as_app 'rm -rf ./* ./.[!.]*' 2>/dev/null
    "${ADB[@]}" exec-in run-as $PKG tar -xf - <"$KEPT/private.tar"
    as_app "rm -rf $FILES/* $FILES/.[!.]*" 2>/dev/null
    "${ADB[@]}" shell "rm -rf $FILES/* $FILES/.[!.]*" 2>/dev/null
    "${ADB[@]}" shell "mkdir -p $FILES"
    "${ADB[@]}" exec-in tar -xf - -C "$FILES" <"$KEPT/files.tar"
    if android_sums | cmp -s - "$KEPT/sums"; then
        echo "The installed app and its files are as they were."
        rm -rf "$KEPT"
    else
        echo "WARNING: the app's files differ from before: what was there is kept in $KEPT"
        android_sums | diff "$KEPT/sums" - | head
    fi
}
android_run() {
    local flavour=$1 dir=$2 last=$3 frames=$4
    shift 4
    if [ "$INSTALLED" != $flavour ]; then
        "${ADB[@]}" install -r -d "$WORK/$flavour.apk" >/dev/null 2>&1 ||
            { "${ADB[@]}" uninstall $PKG >/dev/null; "${ADB[@]}" install "$WORK/$flavour.apk" >/dev/null; } ||
            { echo "the $flavour APK cannot be installed"; echo 1 >"$dir/status"; return; }
        INSTALLED=$flavour
    fi
    "${ADB[@]}" shell am force-stop $PKG
    as_app 'rm -rf ./files/* ./cache/*' 2>/dev/null
    as_app "rm -rf $FILES/*" 2>/dev/null
    "${ADB[@]}" shell "rm -rf $FILES/*; mkdir -p $FILES" 2>/dev/null
    if [ $flavour = import ]; then
        as_app "mkdir -p ./files && cp /data/local/tmp/compare-rom.gba ./files/rom.gba"
        # The external folder is not the app's to write through run-as, but the shell's.
        "${ADB[@]}" shell cp /data/local/tmp/compare-models.pack $FILES/models.pack ||
            { echo "models.pack cannot be copied to the phone"; echo 1 >"$dir/status"; return; }
        if [ -f "$dir/game.pack" ]; then
            "${ADB[@]}" push "$dir/game.pack" $FILES/game.pack >/dev/null && rm "$dir/game.pack" ||
                { echo "game.pack cannot be copied to the phone"; echo 1 >"$dir/status"; return; }
        fi
    fi
    "${ADB[@]}" shell input keyevent KEYCODE_WAKEUP
    "${ADB[@]}" shell am start -W -n $PKG/dev.zallax.pinball.PinballActivity --es args \
        "'save=0 language=0 gameboy_asked=1 wav=1 adaptive=0 exit=$((last + 1)) dump=$frames $*'" >/dev/null
    local status=1
    for _ in $(seq 450); do  # 15 minutes at most
        sleep 2
        if [ "$("${ADB[@]}" exec-out head -c 4 $FILES/audio.wav 2>/dev/null | tr -d "\0")" = RIFF ]; then status=0; break; fi
        "${ADB[@]}" shell pidof $PKG >/dev/null || break
    done
    sleep 2
    "${ADB[@]}" shell am force-stop $PKG
    "${ADB[@]}" exec-out tar -cf - -C $FILES --exclude=./models.pack . | tar -xf - -C "$dir"
    echo $status >"$dir/status"
}
android_rom() { echo "/data/user/0/$PKG/files/rom.gba"; } # (android_run puts it there)

# ── The comparison ──────────────────────────────────────────────────────────
${PLATFORM}_setup
FAILED=0 COMPARED=0 PACK=
for c in "${CASES[@]}"; do
    read -r name last frames args <<<"$c"
    [ "$ONLY" = "  " ] || [[ "$ONLY" == *" $name "* ]] || continue
    COMPARED=$((COMPARED + 1))
    for flavour in import embed; do
        dir="$WORK/$name/$flavour" own=()
        rm -rf "$dir" && mkdir -p "$dir"
        if [ $flavour = import ]; then
            # The first import case imports the ROM in its own run; the rest reuse that game.pack.
            if [ -z "$PACK" ]; then own=("rom=$(${PLATFORM}_rom)"); else cp "$PACK" "$dir/game.pack"; fi
        fi
        # shellcheck disable=SC2086 # (args: several words)
        ${PLATFORM}_run $flavour "$dir" "$last" "$frames" $args "${own[@]}"
        if [ $flavour = import ] && [ -z "$PACK" ] && [ -f "$dir/game.pack" ]; then
            PACK="$WORK/game.pack" && cp "$dir/game.pack" "$PACK"
        fi
    done
    python3 -I - "$WORK/$name" "$frames" "$name" "$PLATFORM" <<'PY' || FAILED=1
import os, re, sys
folder, frames, name, platform = sys.argv[1:]
def read(build, file):
    path = f'{folder}/{build}/{file}'
    return open(path, 'rb').read() if os.path.exists(path) else None
bad, notes, looks = [], [], []
for build in 'embed', 'import':
    status = (read(build, 'status') or b'?').decode().strip()
    if status != '0':
        bad.append(f'{build} did not end (status {status})')
    log = ((read(build, 'log.txt') or b'') + (read(build, 'err') or b'')).decode(errors='replace')
    bad += [f'{build}: {l}' for l in log.splitlines() if '[error]' in l][:3]
    # The sound reaching the device: "audio queue: D dropped, ..." every 300 frames.
    # Silence is the queue never drained, every frame dropped.
    queue = [int(d) for d in re.findall(r'audio queue: (\d+) dropped', log)]
    if platform != 'windows':
        if not queue:
            bad.append(f'{build}: no audio device in the log')
        elif len(queue) >= 2 and min(queue[-2:]) > 150:
            # (Dropped while the console was held off is fine; still at the end is not.)
            bad.append(f'{build}: SILENT, the device no longer takes the sound ({queue})')
        notes.append(f'{build} dropped {sum(queue)} frames of sound')
wanted = frames.split(',')
for kind in 'frame', 'screen':
    same = differ = worst = 0
    for n in wanted:
        file = f'{kind}_{int(n):05d}.bmp'
        a, b = read('embed', file), read('import', file)
        if a is None or b is None:
            bad.append(f'{file} missing in {"embed" if a is None else "import"}')
            continue
        if a == b:
            same += 1
            continue
        differ += 1
        if len(a) != len(b) or a[:54] != b[:54]:
            levels, share = 255, 1.0 # (another size: another picture, or turned)
        else:
            levels = max(abs(x - y) for x, y in zip(a[54:], b[54:]))
            moved = sum(1 for i in range(54, len(a) - 2, 3)
                        if max(abs(a[i] - b[i]), abs(a[i + 1] - b[i + 1]), abs(a[i + 2] - b[i + 2])) > 3)
            share = moved / ((len(a) - 54) // 3)
        worst = max(worst, levels)
        # The GBA's picture is the game's own: no level may move. Under Wine
        # the screen is drawn by Mesa in software; only the field select's
        # boards, drawn by the import build itself, may move up to 3 levels,
        # as between two runs of the same build. On a console or a phone the
        # other build's boards come from the PC: they take some 4% of the
        # screen (6% allowed), and those screens are kept, to be looked at.
        if kind == 'frame' or (platform == 'windows' and levels > 3) or (platform != 'windows' and share > 0.06):
            bad.append(f'{file} differs ({levels} levels, {100 * share:.1f}% of it)')
        else:
            looks.append(file)
    notes.append(f'{kind}s {same} same' + (f', {differ} up to {worst} levels apart' if differ else ''))
a, b = read('embed', 'audio.wav'), read('import', 'audio.wav')
if a is None or b is None or len(a) <= 44:
    bad.append('no audio.wav')
elif a != b:
    bad.append('audio.wav differs')
elif not any(a[44:]):
    bad.append('audio.wav is silent')
seconds = (len(a or b'') - 44) / 4 / 42060
print(f'{"DIFFERENT" if bad else "same":9} {name}: {", ".join(notes)}; {seconds:.0f} s of sound')
for line in bad[:10]:
    print('    ' + line)
if looks:
    print(f'    to look at, in {folder}/{{embed,import}}: ' + ', '.join(looks))
    open(f'{folder}/looks', 'w').write('\n'.join(looks))
sys.exit(bool(bad))
PY
    if [ -z "${KEEP:-}" ]; then
        # (The screens to look at stay, in build/compare_import.)
        if [ -f "$WORK/$name/looks" ]; then
            keep="$PORT/build/compare_import/look-$PLATFORM/$name"
            rm -rf "$keep" && mkdir -p "$keep/embed" "$keep/import"
            while read -r f; do cp "$WORK/$name/embed/$f" "$keep/embed/" && cp "$WORK/$name/import/$f" "$keep/import/"; done <"$WORK/$name/looks"
            echo "    (kept in $keep)"
        fi
        rm -rf "${WORK:?}/$name"
    fi
done
[ $COMPARED -gt 0 ] || { echo "none has that name: $*"; exit 1; }
[ $FAILED = 0 ] && echo "The two builds are the same on $PLATFORM." || echo "The two builds are NOT the same on $PLATFORM."
exit $FAILED
