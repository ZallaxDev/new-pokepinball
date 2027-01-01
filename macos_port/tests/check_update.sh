#!/usr/bin/env bash
# No game assets, SDL SDK or private keys. Requires macOS (local APFS), Xcode
# command-line tools and Python 3, just like the ordinary app's build.
set -euo pipefail
cd "$(dirname "$0")/../.."
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
mkdir -p "$TMP/include"
cat > "$TMP/include/SDL.h" <<'EOF'
#ifndef SDL_H
#define SDL_H
typedef struct { int value; } SDL_atomic_t;
static inline int SDL_AtomicGet(SDL_atomic_t *p) { return p->value; }
static inline void SDL_AtomicSet(SDL_atomic_t *p, int v) { p->value = v; }
#endif
EOF
xcrun clang -Wall -Wextra -Werror -I switch_port/include \
  -c switch_port/src/nx_sha256.c -o "$TMP/sha.o"
xcrun clang -fobjc-arc -Wall -Wextra -Werror -framework Foundation \
  -I "$TMP/include" -I switch_port/include \
  macos_port/src/nx_update_install_macos.m macos_port/tests/update_fixture.m \
  "$TMP/sha.o" -o "$TMP/pinballnx"

app() {
  local target="$1" code="$2" identifier="$3"
  mkdir -p "$target/Contents/MacOS"
  cp "$TMP/pinballnx" "$target/Contents/MacOS/pinballnx"
  python3 - "$target/Contents/Info.plist" "$code" "$identifier" <<'PY'
import plistlib, sys
with open(sys.argv[1], "wb") as file:
    plistlib.dump({"CFBundleIdentifier": sys.argv[3], "CFBundleExecutable": "pinballnx",
                   "CFBundleVersion": sys.argv[2], "CFBundleShortVersionString": "1.0.0",
                   "CFBundleName": "Pinball update test", "CFBundlePackageType": "APPL"}, file)
PY
  codesign --force --sign - --timestamp=none "$target" >/dev/null 2>&1
}

package() {
  local type="$1" code="$2" identifier="$3"
  mkdir -p "$TMP/source-$type"
  app "$TMP/source-$type/New Pokepinball.app" "$code" "$identifier"
  hdiutil create -quiet -format UDZO -volname "Pinball $type" -srcfolder "$TMP/source-$type" "$TMP/$type.dmg"
}
package good 7 test.pinball.update
package wrong-id 7 test.some.other
package old-version 6 test.pinball.update
hash() { shasum -a 256 "$1" | awk '{print $1}'; }
version() { /usr/libexec/PlistBuddy -c 'Print CFBundleVersion' "$1/Contents/Info.plist"; }

for mode in success rollback bad-hash cancel wrong-id old-version interrupt foreign; do
  folder="$TMP/$mode"
  mkdir -p "$folder"
  dest="$folder/Renamed Pinball.app"
  app "$dest" 6 test.pinball.update
  package="$TMP/good.dmg"
  case "$mode" in wrong-id|old-version) package="$TMP/$mode.dmg";; esac
  sha="$(hash "$package")"
  case "$mode" in bad-hash) sha="$(printf '0%.0s' {1..64})";; esac
  work="$folder/.Renamed Pinball.app.update"
  if [[ "$mode" == foreign ]]; then
    mkdir "$work"
    echo sentinel > "$work/preserve"
  fi
  "$dest/Contents/MacOS/pinballnx" "$mode" "$package" "$sha"
  if [[ "$mode" == interrupt ]]; then
    test -d "$work/staged.app"
    test "$(version "$dest")" = 6
    "$dest/Contents/MacOS/pinballnx" "$mode" "$package" "$sha"
  fi
  if [[ "$mode" == success ]]; then
    test "$(version "$dest")" = 7
  else
    test "$(version "$dest")" = 6
  fi
  if [[ "$mode" == foreign ]]; then
    test "$(cat "$work/preserve")" = sentinel
  else
    # The confirmed child may still be finishing its final directory cleanup.
    for _ in {1..20}; do [[ ! -e "$work" ]] && break; sleep .1; done
    test ! -e "$work"
  fi
  codesign --verify --strict "$dest"
  echo "PASS: $mode"
done
