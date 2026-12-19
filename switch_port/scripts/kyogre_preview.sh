#!/bin/sh
# Exercise Kyogre's low string notes with the real mixer through bonus return.
set -eu
bin=$(dirname "$0")/../build/host/pinballnx
dir=$(mktemp -d)
echo "Kyogre captures and log in $dir"
printf '1420 START\n1421 -\n1600 START\n1601 -\n1800 A\n1801 -\n1900 A\n1901 -\n' > "$dir/input_script.txt"
printf '3600\n15000\n' > "$dir/dump_frames.txt"
PINBALL_DEBUG=2310:kyogre PINBALL_SIZE=1280x720 PINBALL_INTRO=original PINBALL_MENU=original \
    PINBALL_DATA_DIR="$dir" PINBALL_HEADLESS=1 PINBALL_EXIT_FRAME=15001 "$bin"
grep -q 'frame 3600 .* field 4' "$dir/log.txt"
grep -q 'frame 15000 .* field 0' "$dir/log.txt"
