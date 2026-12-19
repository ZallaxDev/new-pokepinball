#!/bin/sh
# Capture both Ruby pond layouts with the default remastered frontend.
# Run after make -C switch_port PLATFORM=host.
set -eu
bin=$(dirname "$0")/../build/host/pinballnx
dir=$(mktemp -d)
echo "Ruby pond captures in $dir"
printf '720 START\n724 -\n820 A\n824 -\n1250 A\n1254 -\n1400 A\n1404 -\n1550 A\n1554 -\n' > "$dir/input_script.txt"
frames="460 1000 1540 1900 1925 1948 1951 1956 1980 2005 2011 2019"
printf '%s\n' $frames > "$dir/dump_frames.txt"
# Keep the in-game camera on the pond so the hit countdown advances.
PINBALL_DEBUG=1800:lookup,1901:balltop,1948:pondhit,1965:lotad,2000:balltop,2010:pondhit \
    PINBALL_SIZE=1920x1080 PINBALL_DATA_DIR="$dir" PINBALL_HEADLESS=1 PINBALL_EXIT_FRAME=2020 "$bin"
for frame in $frames; do
    test -s "$dir/screen_$(printf '%05d' "$frame").bmp"
done
