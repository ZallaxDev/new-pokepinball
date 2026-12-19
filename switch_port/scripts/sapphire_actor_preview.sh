#!/bin/sh
# Capture both camera pitches and compare raw GBA output across sprite/model runs.
set -eu
bin=$(dirname "$0")/../build/host/pinballnx
case "${1:-}" in
    spinner)
        actions=1700:lookup,1800:balltop,1880:spinner
        frames="1870 1880 1882 1884 1886 1888 1890 1892 1894 1900 1910 1940 1970 2000 2020 2060"
        ;;
    lift)
        actions=2200:lookup,2235:ballhold,2240:balltop,2300:lift,2470:balltop,2500:hatchid79,2520:balltop,2570:balltop,2620:balltop,2670:balltop,2720:balltop,2770:balltop,2820:balltop
        frames="2290 2301 2312 2324 2336 2348 2352 2361 2380 2500 2517 2525 2533 2541 2549 2570 2586 2593 2600 2607 2614 2630 2660 2710 2825 2870 2900 2950 3000 3050 3100 3200 3300"
        ;;
    capture)
        actions=1700:catchmode,2000:reveal,2299:masterball,2300:caught
        frames="2200 2305 2323 2340 2370 2410 2450 2475 2485 2492 2500 2510 2520 2530 2532 2534 2536 2538 2540 2550 2560 2580 2610 2680 2740 2800 2870"
        ;;
    pichu)
        actions=1700:pichuwalk,1900:pikacharge,2020:pichuexit
        frames="1710 1730 1750 1770 1790 1800 1803 1806 1809 1812 1815 1818 1821 1830 1850 1870 1890 1910 1940 1960 1980 2010 2040 2090 2140 2190 2220 2250 2280 2310"
        ;;
    gate)
        actions=2235:ballhold,2240:balltop,2360:minun,2390:plusle,2430:wallready,2480:evoready
        frames="2270 2285 2300 2315 2330 2345 2362 2370 2377 2392 2400 2407 2434 2460 2475 2490 2515 2535 2541 2544 2548 2553 2557 2563"
        ;;
    pond)
        actions=2235:ballhold,2240:balltop,2320:shroomish,2350:wailmer
        frames="2288 2304 2321 2324 2328 2350 2351 2353 2356 2362 2380 2418 2427 2435 2442 2447 2453"
        ;;
    zigzagoon)
        actions=2235:ballhold,2300:zigready,2350:zigstop
        frames="2240 2265 2301 2306 2311 2316 2321 2326 2331 2352 2354 2357 2361 2365 2371 2385 2395 2403 2412 2419 2425 2433 2440 2445 2451 2460 2480"
        ;;
    seedot)
        actions=2235:ballhold,2240:seedot,2300:seedot,2360:seedotleave,2430:seedot,2490:seedot
        frames="2239 2244 2250 2257 2261 2267 2278 2294 2315 2321 2328 2342 2365 2381 2395 2402 2411 2418 2455 2478 2496 2505 2511 2517 2526 2543"
        ;;
    illumise)
        actions=2235:ballhold,2250:travelmode,2350:travelleft,2450:center
        frames="2649 2675 2695 2710 2712 2725 2727 2729 2731 2733 2735 2744 2759 2770 2776 2781 2788 2794 2802 2814 2821 2830 2840 2858 2861 2864 2867 2870 2873 2876 2882 2890 2900 3000 3090 3100 3110 3140 3200"
        ;;
    savers)
        actions=1710:pikaright,1780:pikacharge,2235:ballhold,2550:pikacharge,2600:kickleft,2730:checkkick,2810:pikapair,2840:pikacharge,2850:kickright,2980:checkkick
        frames="1700 1730 1750 1770 1790 1795 1800 1805 1810 1815 1820 1825 1830 1835 1840 1845 1850 1855 1860 1865 1870 1875 2040 2051 2053 2056 2059 2062 2065 2068 2071 2080 2119 2120 2122 2124 2127 2131 2134 2137 2140 2145 2150 2160 2599 2605 2619 2620 2621 2632 2645 2660 2695 2710 2715 2720 2725 2730 2740 2750 2760 2775 2790 2820 2836 2849 2860 2880 2910 2960 2970 2980 3000 3025 3030 3035 3040 3045 3050 3055 3060 3065 3070 3075 3080 3085 3090 3095 3100 3105 3110"
        ;;
    *) echo "Usage: $0 spinner|lift|capture|pichu|gate|pond|zigzagoon|seedot|illumise|savers" >&2; exit 2 ;;
esac
dir=$(mktemp -d)
echo "Sapphire actor captures in $dir"
for pitch in 42 25; do
    for mode in 0 1; do
        d="$dir/$pitch-$mode"
        mkdir "$d"
        printf 'pokemon_3d %s\npitch %s\n' "$mode" "$pitch" > "$d/settings.txt"
        printf '720 START\n724 -\n820 A\n824 -\n1250 A\n1254 -\n1390 RIGHT\n1393 -\n1400 A\n1404 -\n1470 A\n1474 -\n1550 A\n1554 -\n' > "$d/input_script.txt"
        case "$1" in
            spinner|pichu|capture) ;;
            *) printf '2050 ZR\n2120 -\n' >> "$d/input_script.txt" ;;
        esac
        if [ "$1" = illumise ]; then
            printf '2650 A\n2654 -\n' >> "$d/input_script.txt"
        fi
        printf '%s\n' $frames > "$d/dump_frames.txt"
        PINBALL_DEBUG="$actions" PINBALL_SIZE="${PINBALL_SIZE:-1280x720}" PINBALL_DATA_DIR="$d" \
            PINBALL_HEADLESS=1 PINBALL_EXIT_FRAME=$((${frames##* } + 1)) "$bin"
        for frame in $frames; do
            file=$(printf '%05d.bmp' "$frame")
            cmp "$dir/42-0/frame_$file" "$d/frame_$file"
            test -s "$d/screen_$file"
        done
        if [ "$1" = savers ]; then
            for side in 1 2; do
                grep -q "kickback side $side, firing 1, frame 18$" "$d/log.txt"
            done
        fi
    done
done
