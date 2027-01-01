#!/usr/bin/env bash
# Builds every package of a release, audits them and writes their SHA-256 sums.
#
#   switch_port/scripts/release.sh [OUT]     (default: build/release/<version>)
#
# Run it from the repository's root (in the public tree, from build/upstream,
# after the bootstrap; see BUILDING.md). It takes a long time: every platform is
# built in turn.
#
# What it makes, all with ROM_DATA=import (the builds that carry none of the
# game, the only ones that can be shared), into OUT:
#   new-pokepinball-windows.zip            Windows (Docker, MinGW-w64)
#   new-pokepinball-linux-x86_64.AppImage  Linux (Docker, its own image)
#   new-pokepinball-import.nro             Nintendo Switch (Docker, devkitPro)
#   new-pokepinball-android.apk            Android, the release variant
# Before them: the GBA build (it converts the art the others use) and the Linux
# build, which makes the tables' models and is the one the audits run.
#
# Then, on what it made:
#   release_audit.py   every package, file by file: the game, keys, local paths
#   audit_rom.sh       every program and pack: no run of the ROM, raw or converted
#   check_import.sh    the import, with a good ROM and with every bad one
#   public_export.py --strict   the public tree, where this script finds it
#                      (the maintainer's repository; the public tree has none).
#                      It needs ONLINE_SECRETS=FILE:FILE (NAME=VALUE) or ONLINE_KEYS,
#                      the real secrets, to see that none is in it
#   models_release.py --check   the models.pack the game downloads is there
# and writes update.txt, SHA256SUMS and RELEASE.txt (commit, version, each
# step's result).
#
# update.txt is how the games already out find out about this release
# (update_manifest.py): publish it beside the packages, under those names, with
# the tag v<version>. UPDATE_KEY=FILE, the private half of product.mk's
# GAME_UPDATE_KEY, signs it. Without it no game installs this release by
# itself, RELEASE.txt says so and the script ends with status 3. Never put
# that key in a repository.
#
# The Android key: ANDROID_KEYSTORE=FILE, with ANDROID_KEYSTORE_PASSWORD,
# ANDROID_KEY_ALIAS and ANDROID_KEY_PASSWORD (the store's password if unset),
# signs the APKs (android_port/app/build.gradle reads them). Never put the key
# or its passwords in a repository. Without ANDROID_KEYSTORE the APKs are signed
# with the SDK's debug key: they are named *-debugkey.apk, RELEASE.txt says so,
# and the script ends with status 3. Such an APK cannot be updated later by one
# signed with the release key: do not publish it.
#
# ONLINE=release makes the official packages: the same ones, every one of them
# with the module that only they have (switch_port/online/, not in every tree), and
# audited as such. It needs ONLINE_URL and ONLINE_KEYS=DIR, a folder outside every
# repository with a key for each platform built, <platform>-<version>.key
# (windows, linux, switch, android), which only its owner can read. Any other
# ONLINE is a build for development, and stops here. Without ONLINE none of the
# packages has it, and the audit refuses one that does.
# ONLINE_TRIAL=1 with it tries all this with keys and an address that are nobody's:
# the packages say that they are a trial, the audit always refuses them (status 1),
# update.txt is not signed, and OUT is build/release/<version>-trial.
#
# Variables:
#   MODELS_PACK=FILE  the models.pack models.lock names (default: build/models's,
#                     from `make models`); the audits need it
#   ROM=FILE          the ROM, for the audits (default: pokepinballrs.gba, the
#                     GBA build's)
#   SKIP="win appimage switch android"  leave platforms out (RELEASE.txt says so)
#   EMBED=1           also the APK with the game's data, for the owner's own
#                     devices, into OUT/own/: hashed there, never audited as public
#                     and never to be published
#   APPLE=DIR         also the packages that a Mac made: DIR has the disk image, the
#                     IPA and MADE.txt (version, kind, commit and their SHA-256).
#                     They have to be this version's, of this commit; they are
#                     audited as the others, and are not in update.txt
#   JOBS=N            parallel jobs (default: all cores)
#
# Exit status: 0 everything built (but what SKIP names), clean and signed; 1 a build or an audit
# failed; 3 everything passed but the sources moved during the builds, the APKs carry the debug key, update.txt is not
# signed, or an official release has changes that are in no commit.
set -uo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd -P)"
PORT="$ROOT/switch_port"
cd "$ROOT"
JOBS="${JOBS:-$(nproc)}"
SKIP=" ${SKIP:-} "
VERSION="$(sed -n 's/^GAME_VERSION := //p' "$PORT/product.mk")"
SLUG="$(sed -n 's/^GAME_SLUG := //p' "$PORT/product.mk")"
OUT="$(realpath -m "${1:-$ROOT/build/release/$VERSION${ONLINE_TRIAL:+-trial}}")"
ROM="$(realpath -m "${ROM:-$ROOT/pokepinballrs.gba}")"
[ -z "${MODELS_PACK:-}" ] || [ -f "$MODELS_PACK" ] || { echo "MODELS_PACK: no file at $MODELS_PACK"; exit 1; }
export MODELS_PACK="$(realpath -m "${MODELS_PACK:-$PORT/build/models/models.pack}")"
export MODELS_GB_PACK="$(realpath -m "${MODELS_GB_PACK:-$PORT/build/models/models-gb.pack}")"
# The key's path as Gradle will read it (from android_port/app, not from here).
[ -z "${ANDROID_KEYSTORE:-}" ] || export ANDROID_KEYSTORE="$(realpath -m "$ANDROID_KEYSTORE")"
[ -z "${UPDATE_KEY:-}" ] || UPDATE_KEY="$(realpath -m "$UPDATE_KEY")"
[ -z "${APPLE:-}" ] || APPLE="$(realpath -m "$APPLE")"
APPLE_PACKAGES=("$SLUG-macos-arm64.dmg" "$SLUG-ios-unsigned.ipa")
DK="$PORT/docker/dk.sh"
LOG="$OUT/logs"

# OUT is emptied: only a folder below build/ here, or one that holds an earlier
# release (its RELEASE.txt), or an empty or new one.
case "$OUT/" in
"$ROOT/build/"?*/) ;;
"$ROOT/"*) echo "OUT inside the repository: only below build/"; exit 1 ;;
esac
if [ -e "$OUT" ] && [ ! -f "$OUT/RELEASE.txt" ] && [ -n "$(ls -A "$OUT" 2>/dev/null)" ]; then
    case "$OUT/" in "$ROOT/build/release/"?*/) ;; *) echo "OUT: $OUT is not empty and holds no release: not emptied"; exit 1 ;; esac
fi
# The official packages' module: taken from the environment here, and given only
# to the packages' builds (official). What builds and checks the rest never sees it.
OFFICIAL="${ONLINE:-}"
unset ONLINE ONLINE_KEY
case "$OFFICIAL" in
"")
    ONLINE_SUFFIX=""
    [ -z "${ONLINE_TRIAL:-}" ] || { echo "release: ONLINE_TRIAL goes with ONLINE=release"; exit 1; } ;;
release) ONLINE_SUFFIX="-online-release" ;;
*) echo "release: ONLINE=$OFFICIAL is a build for development, never for a release: ONLINE=release, or none"; exit 1 ;;
esac
STATUS=0
RESULTS=()
PACKAGES=()

say() { printf '%s\n' "$*"; }
# step NAME COMMAND...: runs it with its output in logs/NAME.log, notes the result.
step() {
    local name="$1"; shift
    say "== $name"
    if "$@" >"$LOG/$name.log" 2>&1; then
        RESULTS+=("ok       $name")
        return 0
    fi
    RESULTS+=("FAILED   $name (logs/$name.log)")
    say "   failed: $LOG/$name.log"
    tail -5 "$LOG/$name.log" | sed 's/^/   | /'
    STATUS=1
    return 1
}
# at_once NAME COMMAND...: a step beside others, each in a shell of its own; all_done waits for them and notes
# their results as step does. One that ends without a word is a failure.
AT_ONCE=()
at_once() {
    rm -f "$LOG/.$1.result"
    (RESULTS=(); STATUS=0; step "$@"; printf '%s\n' "${RESULTS[@]}" >"$LOG/.$1.result"; exit "$STATUS") &
    AT_ONCE+=("$!:$1")
}
all_done() {
    local one
    for one in "${AT_ONCE[@]}"; do
        wait "${one%%:*}" || STATUS=1
        if [ -s "$LOG/.${one#*:}.result" ]; then RESULTS+=("$(cat "$LOG/.${one#*:}.result")")
        else RESULTS+=("FAILED   ${one#*:} (it gave no result)"); STATUS=1; fi
        rm -f "$LOG/.${one#*:}.result"
    done
    AT_ONCE=()
}
in_skip() { case "$SKIP" in *" $1 "*) return 0;; esac; return 1; }
skipped() { in_skip "$1" && RESULTS+=("skipped  $1 (SKIP)"); }
# official PLATFORM COMMAND...: the build of a package, with the module and that
# platform's key in an official release, and as it is in any other.
official() {
    local key="${ONLINE_KEYS:-}/$1-$VERSION.key"; shift
    if [ -z "$OFFICIAL" ]; then "$@"; return; fi
    ONLINE="$OFFICIAL" ONLINE_KEY="$key" "$@"
}
# take FILE [NAME]: copies a package into OUT.
take() {
    if [ -f "$1" ]; then
        cp "$1" "$OUT/${2:-$(basename "$1")}"
        PACKAGES+=("$OUT/${2:-$(basename "$1")}")
    else
        RESULTS+=("FAILED   $(basename "$1") is missing"); STATUS=1
    fi
}

# What is needed before anything is built: said now, not an hour in.
missing=()
NEWS="$(python3 "$PORT/scripts/texts.py" news "$VERSION" 2>&1)" || missing+=("what this version changes, for the window after an update:" "$NEWS")
command -v docker >/dev/null || missing+=("docker")
docker image inspect pinballnx-build >/dev/null 2>&1 || missing+=("the pinballnx-build image: docker build -t pinballnx-build switch_port/docker")
in_skip appimage || docker image inspect pinballnx-linux >/dev/null 2>&1 \
    || missing+=("the pinballnx-linux image: docker build -t pinballnx-linux switch_port/docker/linux")
{ in_skip android && [ "${EMBED:-0}" != 1 ]; } || (. "$ROOT/android_port/scripts/env.sh" && toolchain_ready) \
    || missing+=("Android's toolchain, or SDL2's source in this checkout: android_port/scripts/setup_sdk.sh")
if [ -n "${ANDROID_KEYSTORE:-}" ]; then
    [ -f "$ANDROID_KEYSTORE" ] || missing+=("ANDROID_KEYSTORE: no file at $ANDROID_KEYSTORE")
    [ -n "${ANDROID_KEYSTORE_PASSWORD:-}" ] && [ -n "${ANDROID_KEY_ALIAS:-}" ] \
        || missing+=("ANDROID_KEYSTORE_PASSWORD and ANDROID_KEY_ALIAS, with ANDROID_KEYSTORE")
fi
if [ -n "${UPDATE_KEY:-}" ]; then
    public="$(python3 "$PORT/scripts/update_manifest.py" --public "$UPDATE_KEY" 2>/dev/null)"
    [ "$public" = "$(sed -n 's/^GAME_UPDATE_KEY := //p' "$PORT/product.mk")" ] \
        || missing+=("UPDATE_KEY: not the private half of product.mk's GAME_UPDATE_KEY")
fi
if [ -n "${APPLE:-}" ]; then
    command -v 7z >/dev/null || missing+=("7z, to look into the disk image")
    made() { sed -n "s/^$1 //p" "$APPLE/MADE.txt" 2>/dev/null; }
    [ "$(made version)" = "$VERSION" ] || missing+=("APPLE: its packages are of version $(made version), not $VERSION")
    [ "$(made kind)" = "${OFFICIAL:-none}" ] || missing+=("APPLE: its packages are of kind $(made kind), not ${OFFICIAL:-none}")
    [ "$(made commit)" = "$(git -C "${ROOT%/build/upstream}" rev-parse HEAD 2>/dev/null)" ] || missing+=("APPLE: its packages are of commit $(made commit), not of this one")
    for p in "${APPLE_PACKAGES[@]}"; do
        (cd "$APPLE" 2>/dev/null && grep -E "^[0-9a-f]{64}  $p\$" MADE.txt | sha256sum -c --status) || missing+=("APPLE: $p is not there, or is not the one MADE.txt names")
    done
fi
if [ -n "$OFFICIAL" ]; then
    [ -z "${ONLINE_KEYS:-}" ] || export ONLINE_KEYS="$(realpath -m "$ONLINE_KEYS")"
    platforms=()
    for p in win:win appimage:linux switch:nx android:android; do in_skip "${p%:*}" || platforms+=("${p#*:}"); done
    [ -z "${APPLE:-}" ] || platforms+=(mac ios)
    if [ ! -f "$PORT/online/scripts/build_key.py" ]; then
        missing+=("ONLINE=release: this tree does not have switch_port/online/")
    elif [ -z "${ONLINE_URL:-}" ] || [ -z "${ONLINE_KEYS:-}" ]; then
        missing+=("ONLINE=release: ONLINE_URL and ONLINE_KEYS")
    elif ! KEYS="$(python3 "$PORT/online/scripts/build_key.py" --keys "$ONLINE_KEYS" "${platforms[@]}" 2>&1)"; then
        missing+=("ONLINE=release: $(printf '%s' "$KEYS" | grep . | tail -1)")
    fi
fi
if [ -f "$PORT/scripts/public_export.py" ] && [ -f "$ROOT/public-manifest.toml" ]; then
    SECRETS="$(python3 "$PORT/scripts/public_export.py" --check-secrets 2>&1)" || missing+=("$(printf '%s' "$SECRETS" | tail -1)")
fi
if [ ${#missing[@]} -gt 0 ]; then
    printf 'release: missing:\n'; printf '  %s\n' "${missing[@]}"; exit 1
fi
rm -rf "$OUT"
mkdir -p "$LOG"
# Where each package will be. None is there before its build: what is found then is
# what was just made, not what another build left.
WIN_BUILD="$PORT/build/win-import$ONLINE_SUFFIX"
ZIP="$WIN_BUILD/$SLUG-windows.zip"
APPIMAGE="$PORT/build/linux-import$ONLINE_SUFFIX/$SLUG-linux-x86_64.AppImage"
NRO="$PORT/$SLUG-import$ONLINE_SUFFIX.nro"
APK="$ROOT/android_port/build/$SLUG-import$ONLINE_SUFFIX-release.apk"
APK_OWN="$ROOT/android_port/build/$SLUG$ONLINE_SUFFIX-release.apk"
rm -f "$ZIP" "$WIN_BUILD/stripped/pinballnx.exe" "$APPIMAGE" "$NRO" "$APK" "$APK_OWN"
# The commit: in the public tree's build/upstream (pret's checkout), the clone's.
REPO="$ROOT"
case "$ROOT" in */build/upstream) REPO="${ROOT%/build/upstream}" ;; esac
: >"$LOG/.begun"
COMMIT="$(git -C "$REPO" rev-parse HEAD 2>/dev/null || echo unknown)"
CHANGED="$(git -C "$REPO" diff --quiet HEAD 2>/dev/null || echo ' (with changes not committed)')"
if [ -n "$OFFICIAL" ]; then
    # (Files git does not know count too: the module's build takes every source there is.)
    [ -z "$(git -C "$REPO" status --porcelain 2>/dev/null)" ] || CHANGED=" (with changes not committed)"
    [ "$COMMIT" = unknown ] || export ONLINE_COMMIT="$COMMIT${CHANGED:+-changed}"
fi
# The builds take an hour, and read the files as they find them: if one moves
# meanwhile, the packages are not all of the commit they say. sources: the
# changes there are now, as a number. look_again: whether anything has moved since
# the beginning (a file written and left as it was too: a build may have read it).
sources() {
    {
        git -C "$REPO" diff --no-ext-diff --binary HEAD
        [ -z "$OFFICIAL" ] || (cd "$REPO" && git ls-files -z --others --exclude-standard | xargs -0 -r sha256sum --)
    } 2>/dev/null | sha256sum
}
SOURCES="$(sources)"
MOVED=""
look_again() {
    local now files
    [ "$COMMIT" != unknown ] && [ -z "$MOVED" ] || return 0
    now="$(git -C "$REPO" rev-parse HEAD 2>/dev/null || echo unknown)"
    files="$(cd "$REPO" && git ls-files -z | xargs -0 -r sh -c 'begun="$1"; shift; find "$@" -maxdepth 0 -type f -newer "$begun"' sh "$LOG/.begun" 2>/dev/null)"
    if [ "$now" != "$COMMIT" ]; then
        MOVED="the commit is now $now"
    elif [ -n "$files" ]; then
        MOVED="written since: $(printf '%s\n' "$files" | head -5 | tr '\n' ' ')"
    elif [ "$(sources)" != "$SOURCES" ]; then
        MOVED="there are other changes, not committed"
    fi
    [ -z "$MOVED" ] || say "the sources moved during the builds: $MOVED"
}

# 1. The GBA build (the art the ports use; the ROM the audits look for).
step gba "$DK" "make -j$JOBS compare" || { say "the GBA build fails: nothing else can be built"; exit 1; }
# 2. Linux: the tables' models (Blender) for every platform, and the import
# build the audits run.
step linux-import make -C "$PORT" PLATFORM=host ROM_DATA=import -j"$JOBS" \
    || { say "the Linux build fails: nothing else can be built"; exit 1; }
{ [ -f "$MODELS_PACK" ] && { [ -f "$MODELS_GB_PACK" ] || ! grep -q "^gameboy_url" "$PORT/models.lock"; }; } || step models make -C "$PORT" PLATFORM=host models -j"$JOBS"

# 3. The packages.
if ! skipped win; then
    step win official windows "$DK" "make -C switch_port PLATFORM=win ROM_DATA=import -j$JOBS zip" \
        && take "$ZIP"
fi
if ! skipped appimage; then
    step appimage official linux env PINBALLNX_IMAGE=pinballnx-linux "$DK" \
        "make -C switch_port PLATFORM=linux ROM_DATA=import -j$JOBS appimage" \
        && take "$APPIMAGE"
fi
if ! skipped switch; then
    step switch official switch "$DK" "make -C switch_port ROM_DATA=import -j$JOBS" && take "$NRO" "$SLUG-import.nro"
fi

# The APKs' key: the certificate apksigner reads, not what was asked for.
SIGNING="not built"
apk_key() {
    local certs
    # (The SDK's apksigner, with the JDK android_port/scripts/env.sh names.)
    certs="$(. "$ROOT/android_port/scripts/env.sh" \
        && tools="$(ls -d "$ANDROID_HOME"/build-tools/* 2>/dev/null | sort -V | tail -1)" \
        && [ -x "$tools/apksigner" ] && "$tools/apksigner" verify --print-certs "$1" 2>&1)" \
        || { echo "unknown (apksigner: ${certs:-not found})" | head -1; return; }
    case "$certs" in *"CN=Android Debug"*) echo debug;; *"Signer #1 certificate DN"*) echo release;; *) echo unknown;; esac
}
if ! skipped android; then
    if step android official android env VARIANT=release ROM_DATA=import android_port/scripts/build.sh; then
        apk="$APK"
        SIGNING="$(apk_key "$apk")"
        case "$SIGNING" in
        release) take "$apk" "$SLUG-android.apk" ;;
        debug) take "$apk" "$SLUG-android-debugkey.apk" ;;
        *) RESULTS+=("FAILED   the APK's signature: $SIGNING"); STATUS=1 ;;
        esac
    fi
fi

# The Mac's: made there, taken as they are.
[ -z "${APPLE:-}" ] || for p in "${APPLE_PACKAGES[@]}"; do take "$APPLE/$p"; done

# 4. The audits, on what was made, at the same time: none writes where another reads.
if [ ${#PACKAGES[@]} -gt 0 ]; then
    at_once release_audit python3 "$PORT/scripts/release_audit.py" "${PACKAGES[@]}" ${OFFICIAL:+--official} \
        --strict --rom "$ROM" --json "$OUT/audit.json"
    # (audit_rom.sh opens APKs and AppImages, not ZIPs: the Windows ZIP's own files.)
    rom_files=()
    for p in "${PACKAGES[@]}"; do
        case "$p" in
        *.zip) rom_files+=("$WIN_BUILD/stripped/pinballnx.exe" "$WIN_BUILD/SDL2.dll") ;;
        *) rom_files+=("$p") ;;
        esac
    done
    at_once audit_rom env ROM="$ROM" "$PORT/scripts/audit_rom.sh" "${rom_files[@]}"
fi
at_once check_import env ROM="$ROM" "$PORT/scripts/check_import.sh"
if [ -f "$PORT/scripts/public_export.py" ] && [ -f "$ROOT/public-manifest.toml" ]; then
    EXPORT="$(mktemp -d "${TMPDIR:-/tmp}/release-export.XXXXXX")"
    at_once public_export python3 "$PORT/scripts/public_export.py" --out "$EXPORT/tree" --strict --rom "$ROM"
fi
at_once models_check python3 "$PORT/scripts/models_release.py" --check
all_done
[ -z "${EXPORT:-}" ] || rm -rf "$EXPORT"

# 5. For the owner's devices only: the APK with the game's data.
if [ "${EMBED:-0}" = 1 ]; then
    mkdir -p "$OUT/own"
    if step linux-embed make -C "$PORT" PLATFORM=host -j"$JOBS" \
        && step android-embed official android env VARIANT=release ROM_DATA=embed android_port/scripts/build.sh; then
        key="$(apk_key "$APK_OWN")"
        case "$key" in release) key="" ;; debug) key="-debugkey" ;; *) key="-unknownkey" ;; esac
        cp "$APK_OWN" "$OUT/own/$SLUG-android-private$key.apk"
        (cd "$OUT/own" && sha256sum -- *.apk >SHA256SUMS)
        # (It has the official packages' module: audited for that, and for all but the game.)
        [ -z "$OFFICIAL" ] || step own_audit python3 "$PORT/scripts/release_audit.py" --official --own "$OUT/own/$SLUG-android-private$key.apk"
    fi
fi

# 6. What the games look for, the sums and the record. (An APK with the debug
# key is not one to update to.)
look_again
[ -z "${ONLINE_TRIAL:-}$MOVED" ] || UPDATE_KEY=""
UPDATES=()
for p in "${PACKAGES[@]}"; do case "$p" in *-debugkey.apk | *.ipa) ;; *) UPDATES+=("$p") ;; esac; done
SIGNED="not made"
if [ ${#UPDATES[@]} -gt 0 ] \
    && step update_txt python3 "$PORT/scripts/update_manifest.py" "$OUT/update.txt" "${UPDATES[@]}" ${UPDATE_KEY:+--key "$UPDATE_KEY"}; then
    [ -n "${UPDATE_KEY:-}" ] && SIGNED=yes || SIGNED=no
fi
if [ ${#PACKAGES[@]} -gt 0 ]; then
    (cd "$OUT" && sha256sum -- "${PACKAGES[@]##*/}" $([ ! -f update.txt ] || echo update.txt) >SHA256SUMS) || { RESULTS+=("FAILED   SHA256SUMS"); STATUS=1; }
fi
look_again
{
    say "$(sed -n 's/^GAME_NAME := //p' "$PORT/product.mk") $VERSION"
    say "commit: $COMMIT$CHANGED"
    [ -z "$MOVED" ] || say "THE SOURCES MOVED DURING THE BUILDS ($MOVED): the packages may not be of that commit, nor all of the same: NOT FOR PUBLISHING"
    [ -z "${ONLINE_TRIAL:-}" ] || say "A TRIAL (ONLINE_TRIAL): the audit refuses its packages, as it has to: NEVER PUBLISH THEM"
    if [ -n "$OFFICIAL" ]; then
        say "Official packages (ONLINE=release). In them, as the audit read it:"
        sed -n 's/^release_audit: official: /  /p' "$LOG/release_audit.log" 2>/dev/null
    fi
    say "date: $(date -u +%Y-%m-%dT%H:%M:%SZ)"
    case "$SIGNING" in
    release) say "Android: signed with the release key" ;;
    debug) say "Android: SIGNED WITH THE DEBUG KEY (no ANDROID_KEYSTORE): not for publishing" ;;
    *) say "Android: $SIGNING" ;;
    esac
    [ -z "${APPLE:-}" ] || say "macOS and iPhone: made on a Mac, of the same commit; not signed by Apple's"
    case "$SIGNED" in
    yes) say "Updates: update.txt is signed" ;;
    no) say "Updates: update.txt IS NOT SIGNED (no UPDATE_KEY): no game installs this release by itself" ;;
    *) say "Updates: update.txt $SIGNED" ;;
    esac
    [ ! -d "$OUT/own" ] || say "own/: the APK with the game's data, for the owner's devices: NEVER PUBLISH IT"
    say ""
    printf '%s\n' "${RESULTS[@]}"
    say ""
    cat "$OUT/SHA256SUMS" 2>/dev/null
} >"$OUT/RELEASE.txt"
say ""
cat "$OUT/RELEASE.txt"
[ $STATUS -ne 0 ] && { say "release: FAILED"; exit 1; }
[ -n "$MOVED" ] && { say "release: the sources moved during the builds: not for publishing. Make it again, with nobody working in this folder"; exit 3; }
[ "$SIGNING" = debug ] && { say "release: built and clean, but the APK carries the debug key: not for publishing"; exit 3; }
[ -n "$OFFICIAL" ] && [ -n "$CHANGED" ] && { say "release: built and clean, but from changes that no commit has: not for publishing"; exit 3; }
[ "$SIGNED" = no ] && { say "release: built and clean, but update.txt is not signed: the games out will not install it"; exit 3; }
say "release: $OUT"
exit 0
