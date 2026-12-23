#!/bin/sh
# The shockwave catches the ball in soak_ruby. Sample every freeze pose,
# including the flipper shakes, the last chips after release and the clear board.
set -eu
bin=$(realpath "$(dirname "$0")/../build/host/pinballnx")
dir=$(mktemp -d)
echo "Kyogre ice captures in $dir"
frames=3105,3107,3108,3109,3113,3116,3119,3122,3150,3164,3167,3170,3173,3180,3240,3289,3292,3295,3298,3330,3400,3414,3417,3420,3426,3432,3438,3442,3444,3445,3450
for pitch in 42 25; do
    for mode in 0 1; do
        d="$dir/$pitch-$mode"
        mkdir "$d"
        printf 'pokemon_3d %s\npitch %s\n' "$mode" "$pitch" > "$d/settings.txt"
        (cd "$d" && LANG=C PINBALL_HEADLESS=1 PINBALL_DATA_DIR="$d" PINBALL_SIZE="${PINBALL_SIZE:-1920x1080}" \
            PINBALL_EXIT_FRAME=3451 PINBALL_DEBUG=2000:kyogre "$bin" save=0 script=@soak_ruby "dump=$frames")
        grep -q 'frame 3300 .* field 4' "$d/log.txt"
        for frame in $(echo "$frames" | tr , ' '); do
            cmp "$dir/42-0/frame_0$frame.bmp" "$d/frame_0$frame.bmp"
            test -s "$d/screen_0$frame.bmp"
        done
    done
done
