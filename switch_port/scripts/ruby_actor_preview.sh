#!/bin/sh
# Capture Ruby attacks, Gulpin and Sharpedo with and without the 3D models. The raw game
# frames must stay identical throughout both playbacks.
set -eu
bin=$(dirname "$0")/../build/host/pinballnx
dir=$(mktemp -d)
echo "Ruby actor captures in $dir"
actions=1810:leaf,1840:punch,1850:gulpin,1860:jab,1930:gulpin,2010:catch,2180:gulpin
species=
case "${1:-}" in
    catchzigzagoon) species=11 ;;
    catchnuzleaf) species=22 ;;
    catchpikachu) species=155 ;;
    catchtorchic) species=3 ;;
    catchtreecko) species=0 ;;
    catchwailmer) species=98 ;;
    catchpoochyena) species=9 ;;
    catchsilcoon) species=14 ;;
    catchcascoon) species=16 ;;
    catchid*) species=${1#catchid} ;;
esac
# BOARD=sapphire plays the catch scenes and saver sign on Sapphire.
board=${BOARD:-ruby}
end=2241
frames="1800 1817 1822 1827 1832 1837 1841 1844 1847 1852 1857 1861 1864 1867 1868 1875 1881 1900 1960 2009 2011 2016 2030 2067 2104 2110 2130 2160 2240"
if [ "${1:-}" = nuzleaf ]; then
    # Keep the GBA camera near the ramp so the game advances both hit sequences.
    actions=1800:balltop,1850:nuzleaf,1880:balltop,1920:nuzleafedge,1960:balltop,2010:balltop
    frames="1840 1852 1856 1860 1865 1869 1872 1880 1915 1925 1930 1938 1946 1998 2006 2014 2041 2046"
elif [ "${1:-}" = zigzagoon ]; then
    actions=1800:leaf,2010:bumperhit
    frames="1799 1860 1880 1900 1920 1940 1960 1980 2000 2009 2011 2020 2040"
elif [ -n "$species" ]; then
    actions=1700:catchmode,1900:$1,2000:reveal,2310:catchhit,2370:catchhit,2430:catchhit
    # IDLE_VARIANT=1: the 1 in 25 games where the two idle frames alternate.
    [ -z "${IDLE_VARIANT:-}" ] || actions=1690:idlevariant,$actions
    end=3210
    frames="${CATCH_FRAMES:-1999 2200 2220 2240 2260 2280 2309 2312 2320 2332 2369 2376 2429 2434 2465 2500 2570 2615 2620 2625 2630 2635 2640 2645 2650 2655 2665 2690 2800 3150}"
elif [ "${1:-}" = capture ]; then
    actions=1700:catchmode,2000:reveal,2299:masterball,2300:caught
    end=3010
    frames="2200 2305 2323 2340 2370 2410 2450 2475 2485 2492 2500 2510 2520 2530 2540 2550 2560 2580 2610 2680 2740 2800 2870 3000"
elif [ "${1:-}" = pelipper ]; then
    board=sapphire
    actions=2235:ballhold,2260:balltop,2310:pelwatch,2360:pelopen,2380:pelcatch,3350:bonuswin
    frames="2240 2260 2285 2309 2319 2329 2339 2349 2359 2362 2379 2380 2381 2382 2383 2384 2399 2404 2410 2416 2422 2498 2509 2517 2525 2530 2535 2545 2555 2580 2610 2630 2650 2750 2900 3000 3010 3020 3025 3030 3040 3050 3300 4000 4100 4138 4144 4146 4147 4148 4149 4150 4155 4160 4165 4170 4175 4180 4183 4184 4190 4200 4215 4250 4280 4300 4305 4310 4350 4400"
    end=4401
elif [ "${1:-}" = whiscash ] || [ "${1:-}" = whiscashhit ]; then
    # Leave the GBA camera below the pond for the hit.
    actions=2235:ballhold,2240:whiscash,2241:pondswitch
    frames="2305 2322 2326 2331 2336 2354 2377 2409"
    if [ "$1" = whiscashhit ]; then
        actions=$actions,2410:fishhit
        frames="$frames 2416 2434 2445 2453 2458 2488 2494 2499 2503 2505 2516 2870 2940"
        end=2950
    else
        actions=2235:ballhold,2236:balltop,2240:whiscash,2241:pondswitch,2410:fishcatch,3200:bonuswin
        frames="$frames 2412 2415 2419 2420 2427 2434 2443 2451 2455 2470 2870 4003 4010 4022 4044 4062 4068 4069 4076 4088 4110 4124 4129 4133 4135 4195"
        end=4200
    fi
elif [ "${1:-}" = pond ]; then
    # Submerge both species, including the instant only the water is visible.
    actions=1800:balltop,1810:pondswitch,1970:lotad,1980:balltop,1990:pondswitch
    frames="1805 1818 1822 1830 1842 1866 1870 1874 1878 1890 1985 1998 2002 2010 2022 2046 2050 2054 2058 2070"
elif [ "${1:-}" = buttons ]; then
    actions=1800:balltop,1810:leafhit,1816:bonushit,1865:pondswitch,1920:bonushit
    frames="1805 1812 1819 1835 1858 1867 1890 1912 1922 1945 1968"
elif [ "${1:-}" = spinner ]; then
    actions=1800:balltop,1810:spinner
    frames="1805 1810 1812 1814 1816 1818 1820 1822 1824 1826 1828 1830 1840 1870 1900 1920 1950"
elif [ "${1:-}" = balls ]; then
    actions=1800:balltop,1824:pokeball,1840:greatball,1856:ultraball,1872:masterball
    frames="1824 1832 1840 1848 1856 1864 1872 1880"
elif [ "${1:-}" = prize ]; then
    actions=1800:balltop,1860:prizelife,1900:prizeoff
    frames="1824 1832 1840 1848 1864 1872 1880 1888 1912"
elif [ "${1:-}" = volbeat ]; then
    end=3201
    actions=2235:ballhold,2250:travelmode,2350:travelleft,2450:center
    frames="2649 2675 2695 2710 2712 2725 2727 2729 2731 2733 2735 2744 2759 2770 2776 2781 2788 2794 2802 2814 2821 2830 2840 2858 2861 2864 2867 2870 2873 2876 2882 2890 2900 3000 3090 3100 3110 3140 3200"
elif [ "${1:-}" = aerodactyl ]; then
    actions=2235:balltop,2240:aerodactyl
    end=2551
    frames="2338 2340 2358 2364 2372 2380 2388 2396 2404 2412 2416 2417 2418 2420 2421 2428 2444 2468 2470 2550"
elif [ "${1:-}" = totodile ]; then
    actions=2235:balltop,2240:totodile
    end=2596
    frames="2338 2341 2345 2349 2354 2359 2368 2388 2420 2421 2428 2433 2440 2450 2463 2464 2467 2471 2489 2506 2537 2540 2556 2564 2566 2567 2569 2577 2595"
elif [ "${1:-}" = hatch ]; then
    # The GBA only advances the egg while the camera covers the cave.
    actions=1800:balltop,1810:cave,1930:hatch,1930:balltop,1980:balltop,2030:balltop,2080:balltop,2130:balltop,2180:balltop,2230:balltop,2280:balltop
    end=2320
    frames="1805 1815 1824 1840 1875 1897 1910 1932 1942 1951 1970 2090 2100 2140 2180 2200 2210 2217 2225 2232 2240 2245 2250 2257 2264 2271 2280 2300"
elif [ "${1:-}" = cyndaquil ]; then
    actions=1800:balltop,1875:midguard,1895:highguard,1915:cave
    frames="1840 1846 1852 1858 1864 1870 1876 1882 1890 1905 1925 1942 1960 1985 2010 2050"
elif [ "${1:-}" = launcher ]; then
    actions=1710:pikaright,1740:pikapair,1775:pikacharge
    frames="2040 2051 2053 2056 2059 2062 2065 2068 2071 2080 2119 2120 2122 2124 2127 2131 2134 2137 2140 2145 2150 2160"
elif [ "${1:-}" = pichu ]; then
    actions=1700:pichuwalk,1900:pikacharge,2020:pichuexit
    frames="1710 1730 1750 1770 1790 1800 1803 1806 1809 1812 1815 1818 1821 1830 1850 1870 1890 1910 1940 1960 1980 2010 2040 2090 2140 2190"
elif [ "${1:-}" = kickback ]; then
    actions=2550:pikacharge,2600:kickleft,2730:checkkick,2840:pikacharge,2850:kickright,2980:checkkick
    end=3090
    frames="2599 2605 2619 2620 2621 2632 2645 2660 2695 2710 2715 2720 2725 2730 2740 2750 2760 2775 2790 2820 2849 2860 2880 2910 2960 2970 2980 3000 3025 3070"
elif [ "${1:-}" = saversign ]; then
    # Off, on, two warning flashes eight ticks apart, expiry and relight.
    actions=2235:ballhold,2250:nosaver,2300:saver,2370:saverend,2710:saver
    frames="2260 2320 2375 2383 2391 2399 2660 2680 2720"
    end=2730
elif [ "${1:-}" = savers ]; then
    actions=1710:pikaright,1740:pikapair,1775:pikacharge
    frames="1700 1730 1750 1770 1790 1818 1828 1838 1848 1858"
fi
for mode in 0 1; do
    d="$dir/$mode"
    mkdir "$d"
    if [ "${1:-}" = saversign ]; then
        printf 'pokemon_3d 1\nremastered %s\n' "$mode" > "$d/settings.txt"
    else
        printf 'pokemon_3d %s\n' "$mode" > "$d/settings.txt"
    fi
    printf 'pitch %s\n' "${PITCH:-42}" >> "$d/settings.txt"
    # Sapphire: right on the field select, then A once the cursor has moved.
    move= pick=
    if [ "$board" = sapphire ]; then move='1390 RIGHT\n1393 -\n' pick='1470 A\n1474 -\n'; fi
    printf "720 START\n724 -\n820 A\n824 -\n1250 A\n1254 -\n${move}1400 A\n1404 -\n${pick}1550 A\n1554 -\n" > "$d/input_script.txt"
    if [ "${1:-}" = nuzleaf ]; then
        printf '1800 ZR\n1870 -\n' >> "$d/input_script.txt"
    elif [ "${1:-}" = volbeat ]; then
        printf '2050 ZR\n2120 -\n2650 A\n2654 -\n' >> "$d/input_script.txt"
    elif [ "${1:-}" = launcher ] || [ "${1:-}" = kickback ] || [ "${1:-}" = saversign ]; then
        printf '2050 ZR\n2120 -\n' >> "$d/input_script.txt"
    fi
    printf '%s\n' $frames > "$d/dump_frames.txt"
    PINBALL_DEBUG="$actions" \
        PINBALL_SIZE=1920x1080 PINBALL_DATA_DIR="$d" PINBALL_HEADLESS=1 PINBALL_EXIT_FRAME=$end "$bin"
    if [ -n "$species" ]; then
        grep -q "catch hit 3, species ${species}$" "$d/log.txt"
    elif [ "${1:-}" = kickback ]; then
        for side in 1 2; do
            grep -q "kickback side $side, firing 1, frame 18$" "$d/log.txt"
        done
    fi
done
for frame in $frames; do
    file=$(printf '%05d.bmp' "$frame")
    cmp "$dir/0/frame_$file" "$dir/1/frame_$file"
    test -s "$dir/0/screen_$file" && test -s "$dir/1/screen_$file"
done
