#!/usr/bin/env bash
# The iPhone's Xcode project, made on Linux and opened on a Mac.
#   ROM_DATA=import ios_port/scripts/build_xcode.sh [OUT]
# Run it in build/upstream, with the GBA build and the Linux build made
# (docs/BUILDING.md, 1 and 2). OUT is ios_port/build/NewPokePinball if not
# given, and is deleted first.
#
# Needs aarch64-linux-gnu-gcc (the game's data is made with GNU's tools and
# then written for Apple's assembler), unifdef, Pillow and pyelftools.
# IOS_BUNDLE_ID=com.example.name gives the app's identifier.
set -euo pipefail
S="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="$(realpath -m "${1:-$S/ios_port/build/NewPokePinball}")"
A=aarch64-linux-gnu-gcc
[ "${ROM_DATA:-}" = import ] || { echo "build_xcode: only ROM_DATA=import (a project without the game's data)"; exit 1; }
[ -f "$S/pokepinballrs.gba" ] && [ -f "$S/pokepinballrs.map" ] || { echo "build_xcode: the GBA build first, in build/upstream"; exit 1; }
for tool in "$A" unifdef; do
    command -v "$tool" >/dev/null || { echo "build_xcode: $tool is missing"; exit 1; }
done
python3 -c 'import elftools, PIL' || { echo "build_xcode: pip install pyelftools pillow"; exit 1; }

# The generated sources and the shaders for ES 3.0 (and a test of them: Makefile, PHONE).
make -C "$S/switch_port" PLATFORM=host ROM_DATA=import PHONE=1 "-j$(nproc)"

T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
mkdir "$T/obj" "$T/data"
cd "$S"
for n in rom_1 rom_2 sound_data sound_data_2; do
    tools/preproc/preproc "data/$n.s" charmap.txt | $A -E -x assembler-with-cpp -DPORTABLE -I include - \
        | DATA64_ARRAY_ALIGN= python3 switch_port/scripts/data64.py . >"$T/obj/$n.s"
    $A -c -x assembler -I . -o "$T/obj/$n.o" "$T/obj/$n.s"
done
FLAGS="-std=gnu11 -DPORTABLE -DPLATFORM_SWITCH -DNX_GLES -DNX_ES30 -DNX_PHONE -DNX_IOS -DROM_IMPORT -DNX_MUSIC_STB
       -iquote ../include -iquote ../include/platform -iquote include"
cd switch_port
for p in data platform/m4a_tables; do
    n="$(basename "$p")"
    # shellcheck disable=SC2086
    $A $FLAGS -E "../src/$p.c" -o "$T/obj/$n.pre.i"
    (cd "$S" && tools/preproc/preproc "$T/obj/$n.pre.i" charmap.txt >"$T/obj/$n.i")
    $A -std=gnu11 -O2 -w -fsigned-char -fwrapv -fno-strict-aliasing -fdata-sections -fno-pic -fno-common \
        -x cpp-output -c "$T/obj/$n.i" -o "$T/obj/$n.o"
done
# The ROM's bytes out, and the recipes that take them from the player's.
for q in data/rom_1 data/rom_2 data/sound_data data/sound_data_2 src/data src/m4a_tables; do
    n="$(basename "$q")"
    python3 scripts/rom_split.py "$q" ../pokepinballrs.map ../pokepinballrs.gba \
        "$T/obj/$n.o" "$T/obj/${n}_split.o" "$T/obj/${n}_recipe.s"
    $A -c -x assembler -o "$T/obj/${n}_recipe.o" "$T/obj/${n}_recipe.s"
    python3 "$S/ios_port/scripts/elf2macho.py" "$T/obj/${n}_split.o" "$T/data/rom_$n.s"
    python3 "$S/ios_port/scripts/elf2macho.py" "$T/obj/${n}_recipe.o" "$T/data/recipe_$n.s"
done
python3 "$S/ios_port/scripts/make_xcode.py" "$S" "$T/data" "$OUT"
echo "$OUT/NewPokePinball.xcodeproj"
