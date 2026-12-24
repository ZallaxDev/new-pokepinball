#!/usr/bin/env bash
# The Linux AppImage (linux.mk): the AppImage runtime followed by a SquashFS of
# the folder it mounts and runs.
#   scripts/appimage.sh OUT.AppImage RUNTIME LINUX_DIR LICENSES_DIR FILE...
# FILE: the program first, then the files it carries, which go beside it
# (SDL_GetBasePath, nx_platform.c). LINUX_DIR has the .desktop file, the icon
# and the README; LICENSES_DIR the licences of what is linked in. Every file has
# the same date and owner, so that the same files make the same AppImage, byte
# for byte (a release names its packages' sums).
#
#   AppRun -> usr/bin/pinballnx     the runtime runs it (a link: /proc/self/exe
#                                   is then the program, and its folder the packs')
#   new-pokepinball.desktop, new-pokepinball.png, .DirIcon
#   usr/bin/pinballnx, usr/bin/*.pack
#   usr/share/applications/, usr/share/icons/hicolor/256x256/apps/
#   usr/share/doc/new-pokepinball/README.txt, usr/share/licenses/new-pokepinball/
set -euo pipefail
OUT=$1 RUNTIME=$2 LINUX=$3 LICENSES=$4
shift 4
DIR="$OUT.dir"
rm -rf "$DIR" && mkdir -p "$DIR/usr/bin" "$DIR/usr/share/applications" "$DIR/usr/share/icons/hicolor/256x256/apps" \
    "$DIR/usr/share/doc/new-pokepinball" "$DIR/usr/share/licenses/new-pokepinball"
install -m 755 "$1" "$DIR/usr/bin/pinballnx"
shift
for f in "$@"; do install -m 644 "$f" "$DIR/usr/bin/"; done
install -m 644 "$LINUX/new-pokepinball.desktop" "$LINUX/new-pokepinball.png" "$DIR/"
install -m 644 "$LINUX/new-pokepinball.desktop" "$DIR/usr/share/applications/"
install -m 644 "$LINUX/new-pokepinball.png" "$DIR/usr/share/icons/hicolor/256x256/apps/"
install -m 644 "$LINUX/README.txt" "$DIR/usr/share/doc/new-pokepinball/"
install -m 644 "$LICENSES"/* "$DIR/usr/share/licenses/new-pokepinball/"
ln -s usr/bin/pinballnx "$DIR/AppRun"
ln -s new-pokepinball.png "$DIR/.DirIcon"
command -v desktop-file-validate >/dev/null && desktop-file-validate "$DIR/new-pokepinball.desktop"

rm -f "$OUT.squashfs"
mksquashfs "$DIR" "$OUT.squashfs" -quiet -no-progress -noappend -comp zstd -Xcompression-level 19 -b 1M \
    -all-root -no-xattrs -mkfs-time 0 -all-time 0 >/dev/null
cat "$RUNTIME" "$OUT.squashfs" >"$OUT.tmp"
chmod 755 "$OUT.tmp"
mv "$OUT.tmp" "$OUT"
rm -rf "$DIR" "$OUT.squashfs"
