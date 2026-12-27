#!/usr/bin/env bash
# Builds the macOS app and its disk image, on a Mac with Xcode: SDL2, the game
# (switch_port/Makefile, PLATFORM=mac, ROM_DATA=import) and its bundle, with
# the packs, the icon, Info.plist and licence notices, signed ad hoc (not
# notarized: no Apple developer account). The tree must have the GBA build and
# the host build already (docs/BUILDING.md, steps 1 and 2).
#
#   macos_port/scripts/build.sh
#
# Output: macos_port/build/New Pokepinball.app
#         macos_port/build/new-pokepinball-macos-arm64.dmg
set -euo pipefail
. "$(cd "$(dirname "$0")" && pwd)/env.sh"
# (ONLINE: as in switch_port/Makefile, which has it from here too.)
export ONLINE="${ONLINE:-}"
SUFFIX="-import"
[ -z "$ONLINE" ] || SUFFIX="$SUFFIX-online"
case "$ONLINE" in "" | 1) ;; *) SUFFIX="$SUFFIX-$ONLINE" ;; esac

[ "$(uname -s)" = Darwin ] || { echo "the macOS app is built on macOS, with Xcode" >&2; exit 1; }
# macos.mk needs GNU sed and sha1sum: Homebrew keeps their usual names out of PATH.
if command -v brew >/dev/null; then
    BREW="$(brew --prefix)"
    PATH="$BREW/opt/coreutils/libexec/gnubin:$BREW/opt/gnu-sed/libexec/gnubin:$PATH"
fi
for tool in xcrun cmake gmake python3 sha1sum pkg-config iconutil codesign hdiutil; do
    command -v "$tool" >/dev/null || { echo "missing $tool (see macos_port/README.md)" >&2; exit 1; }
done
case "$(sed --version 2>/dev/null)" in
    *"GNU sed"*) ;;
    *) echo "missing GNU sed (see macos_port/README.md)" >&2; exit 1 ;;
esac
# (For the terrain's packer, a program of this Mac.)
pkg-config --exists libpng || { echo "missing libpng (see macos_port/README.md)" >&2; exit 1; }
python3 -c 'import numpy, PIL' || { echo "missing Python's Pillow or NumPy" >&2; exit 1; }

bash "$MACOS_PORT/scripts/setup.sh"
# SDL2, once, and again when build_sdl.sh changes.
SDL_LIB="$MACOS_PORT/build/sdl/lib/libSDL2.a"
[ "$SDL_LIB" -nt "$MACOS_PORT/scripts/build_sdl.sh" ] || bash "$MACOS_PORT/scripts/build_sdl.sh"

# The game's compilation runs preproc, and the tree's may be Linux's (from steps 1 and 2), up to date
# to make: built again, for this Mac.
gmake -C "$ROOT/tools/preproc" -B
gmake -C "$ROOT/switch_port" PLATFORM=mac ROM_DATA=import MAC_MIN="$MAC_MIN" -j"$JOBS" all

APP="$MACOS_PORT/build/New Pokepinball.app"
rm -rf "$APP"
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources/licenses"
cp "$ROOT/switch_port/build/mac$SUFFIX/pinballnx" "$APP/Contents/MacOS/pinballnx"
# Without the debugger's map, which has this Mac's paths (the functions' names stay, for crash reports).
xcrun strip -S "$APP/Contents/MacOS/pinballnx"
# What the game carries (SDL_GetBasePath is Resources in a bundle: NxPlatform_OpenCarried reads it there).
cp "$MACOS_PORT/build/assets-import/"*.pack "$APP/Contents/Resources/"

ICONSET="$MACOS_PORT/build/AppIcon.iconset"
rm -rf "$ICONSET"
python3 "$ROOT/switch_port/scripts/make_icons.py" macos "$ICONSET"
iconutil -c icns "$ICONSET" -o "$APP/Contents/Resources/AppIcon.icns"

python3 - "$ROOT/switch_port/product.mk" "$MACOS_PORT/Info.plist.in" "$APP/Contents/Info.plist" "$MAC_MIN" <<'PY'
import plistlib
import re
import sys
from xml.sax.saxutils import escape

product, template, out, minimum = sys.argv[1:]
with open(product, encoding='utf-8') as f:
    values = dict(re.findall(r'^([A-Z_]+) := (.*)$', f.read(), re.M))
values.update(MAC_MIN=minimum, EXECUTABLE='pinballnx')
with open(template, encoding='utf-8') as f:
    text = re.sub(r'@([A-Z_]+)@', lambda m: escape(values[m[1]]), f.read())
plistlib.loads(text.encode('utf-8'))  # (a broken one stops here)
with open(out, 'w', encoding='utf-8', newline='\n') as f:
    f.write(text)
PY
plutil -lint "$APP/Contents/Info.plist"

cp "$ROOT/NOTICE.md" "$ROOT/LICENSE-PORT.md" "$ROOT/MODELS.md" "$ROOT/licenses/"* "$APP/Contents/Resources/licenses/"

# Ad hoc: Apple Silicon runs nothing unsigned.
codesign --force --sign - --timestamp=none "$APP"
codesign --verify --strict "$APP"

# The disk image: the app, a way to Applications and how to open it.
DMG="$MACOS_PORT/build/new-pokepinball-macos-arm64.dmg"
STAGE="$MACOS_PORT/build/dmg"
rm -rf "$STAGE" "$DMG"
mkdir -p "$STAGE"
cp -R "$APP" "$STAGE/"
ln -s /Applications "$STAGE/Applications"
# (With a byte order mark, so that TextEdit reads the accents.)
{ printf '\357\273\277'; cat "$MACOS_PORT/LEEME.txt"; } > "$STAGE/LEEME - README.txt"
# (hdiutil fails now and then with "Resource busy" on a busy Mac: again.)
for try in 1 2 3 4 5; do
    hdiutil create -volname "New Pokepinball" -srcfolder "$STAGE" -ov -format UDZO "$DMG" && break
    [ "$try" -lt 5 ] || { echo "hdiutil could not make the disk image" >&2; exit 1; }
    sleep $((try * 3))
done
rm -rf "$STAGE"
ls -l "$DMG"
