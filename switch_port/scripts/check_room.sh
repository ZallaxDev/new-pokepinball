#!/usr/bin/env bash
# An updated game on a full disk (src/nx_rom.c, NxRom_Import): it makes its art
# again from the game.pack there is, and that pack's pictures go first when there
# is no room beside it. Never the ROM's data, whatever is cut short.
#   make -C switch_port PLATFORM=host ROM_DATA=import -j16
#   switch_port/scripts/check_room.sh [room|steps]   (ROM, MODELS_PACK: as check_import.sh)
# room: how much is free, a minute; steps: the power cut at each step, two.
# OLD_PACK: a game.pack that another version made, 1.0.0's (default: one made
# here, with another version's number on it). KEEP: a folder for the screens.
# Its disk is one in memory, of 160 MB (unshare).
set -uo pipefail
PORT="$(cd "$(dirname "$0")/.." && pwd)"
if [ -z "${INSIDE:-}" ]; then
    unshare -rm true 2>/dev/null || { echo "no disk of its own here: unshare is not allowed"; exit 1; }
    INSIDE=1 exec unshare -rm "$0" "$@"
fi
ROM="$(realpath "${ROM:-$PORT/../pokepinballrs.gba}")"
MODELS="$(realpath "${MODELS_PACK:-$PORT/build/models/models.pack}")"
WORK="$(mktemp -d "${TMPDIR:-/tmp}/check-room.XXXXXX")"
D="$WORK/disk"
trap 'umount "$D" 2>/dev/null; rm -rf "$WORK"' EXIT
mkdir -p "$D" "$WORK/home" "$WORK/game" "$WORK/first"
cp "$PORT/build/host-import/pinballnx" "$WORK/game/" || exit 1
ln -s "$PORT"/build/host-import/*.pack "$WORK/game/"; ln -s "$MODELS" "$WORK/game/models.pack"
export HOME="$WORK/home" PINBALL_HEADLESS=1 LANG=C PINBALL_SIZE=640x360
FAILED=0
PART="${1:-}"
say() { printf '%-6s %s\n' "$1" "$2"; [ "$1" = ok ] || FAILED=1; }
is() { local name=$1; shift; if "$@"; then say ok "$name"; else say WRONG "$name: $(grep '\[error\]' "$WORK/err" | tail -2) $(ls -l "$D" | awk '{print $5, $9}' | tr '\n' ' ')"; fi; }
play() { # FOLDER [ARGUMENT...]
    local data=$1; shift
    (cd "$WORK" && PINBALL_DATA_DIR="$data" PINBALL_EXIT_FRAME="${LAST:-60}" timeout 100 "$WORK/game/pinballnx" language=0 gameboy_asked=1 "$@" >/dev/null 2>"$WORK/err")
}
# FILE again|bare|half TO: a pack of another version; `bare`, without its
# pictures; `half`, cut between the header that forgets them and their going.
pack() { python3 - "$@" <<'PY'
import struct, sys, zlib
d = open(sys.argv[1], "rb").read()
h = bytearray(d[:32 + 32 * 48])
count = struct.unpack_from("<I", h, 16)[0]
size = len(d)
struct.pack_into("<I", h, 12, struct.unpack_from("<I", h, 12)[0] ^ 1 if sys.argv[4:] else struct.unpack_from("<I", h, 12)[0])
if sys.argv[2] != "again":
    for i in range(count):
        name, at = struct.unpack_from("<24sQ", h, 32 + 48 * i)
        if name.startswith(b"intro.pack"):
            break
    h[32 + 48 * i:] = bytes(len(h) - 32 - 48 * i)
    struct.pack_into("<IIQ", h, 16, i, 0, at)
    if sys.argv[2] == "bare":
        size = at
struct.pack_into("<I", h, 20, 0)
struct.pack_into("<I", h, 20, zlib.crc32(h))
open(sys.argv[3], "wb").write(bytes(h) + d[len(h):size])
PY
}
free() { df -k --output=avail "$D" | tail -1 | tr -d ' '; }
size() { stat -c %s "$1" 2>/dev/null || echo 0; }
# PACK KB: a disk with that pack, a save, and that much free (when the pack is
# `half`, its lost pictures take their room).
disk() {
    umount "$D" 2>/dev/null
    mount -t tmpfs -o size=160m tmpfs "$D" || exit 1
    cp "$1" "$D/game.pack"; cp "$SAVE" "$D/pokepinball.sav"
    dd if=/dev/zero of="$D/filler" bs=1K count=$(($(free) - $2)) status=none
}
room() { truncate -s "-$1K" "$D/filler"; }
# The game is reached, with a whole pack of this version and the save as it was.
starts() { play "$D" "$@" && [ ! -e "$D/game.pack.tmp" ] && [ "$(size "$D/game.pack")" = "$WHOLE" ] && cmp -s "$SAVE" "$D/pokepinball.sav" && ! grep -q 'problem' "$WORK/err"; }
stops() { play "$D" "$@"; grep -q 'could not be saved' "$WORK/err" && [ ! -e "$D/game.pack.tmp" ] && cmp -s "$SAVE" "$D/pokepinball.sav"; }
made() { grep -q 'the old pictures make room' "$WORK/err"; }

# What the screen asks for has to be enough: the host build's pictures have the
# Game Boy tables' too, which this one makes only for who has their ROM.
FIGURE=$(sed -n 's/^#define PICTURES_MB \([0-9]*\) .*/\1/p' "$PORT/src/nx_rom.c")
FIRST=$(sed -n 's/^ *ROOM_MB = \([0-9]*\),.*/\1/p' "$PORT/src/fe_rom.c")
pictures=0
for name in intro boards room; do pictures=$((pictures + $(stat -c %s "$PORT/build/host/$name.pack" || echo 999999999))); done

play "$WORK/first" "rom=$ROM"; WHOLE=$(size "$WORK/first/game.pack"); SAVE="$WORK/first/pokepinball.sav"
[ "$WHOLE" -gt 60000000 ] || { echo "no first import: $(tail -3 "$WORK/err")"; exit 1; }
if [ -n "${OLD_PACK:-}" ]; then cp "$OLD_PACK" "$WORK/old"; else pack "$WORK/first/game.pack" again "$WORK/old" other; fi
pack "$WORK/old" bare "$WORK/bare"; pack "$WORK/old" half "$WORK/half"
BARE=$(size "$WORK/bare")

if [ "$PART" != steps ]; then
is "the pictures there can be, $((pictures / 1000000)) MB, are in what the screen asks for, $FIGURE" test $pictures -lt $((FIGURE * 1000000))
is "   and with the art, in a first import's $FIRST" test $((pictures + BARE)) -lt $((FIRST * 1000000))
disk "$WORK/old" 30000; is "30 MB free: made beside the old one" starts
made && say WRONG "   and its pictures went without need"
disk "$WORK/old" 100; is "0.1 MB free: the old pictures make room" eval 'starts && made'
disk "$WORK/half" 100; is "cut before the pictures had gone: they go now" eval 'starts && made'

# Not enough even so: said, with what is missing, and nothing taken but the pictures.
disk "$WORK/bare" 10000
is "10 MB and no pictures to take: said, and the pack is as it was" eval 'LAST=30 stops dump=29 && cmp -s "$WORK/bare" "$D/game.pack"'
[ -z "${KEEP:-}" ] || cp "$D/rom_00029.bmp" "$KEEP/room_import.bmp"
rm -f "$D"/*.bmp; room 25000
is "   35 MB, the art but not the pictures: said" eval 'stops && [ "$(size "$D/game.pack")" -lt 30000000 ]'
is "   and the pictures half written are not left there" test "$(free)" -gt 30000
room $((FIGURE * 1000000 / 1024 - 35000)); is "   $FIGURE MB, what the screen asks for: it starts" starts

fi
if [ "$PART" != room ]; then
# ── The power cut at each step ───────────────────────────────────────────────
# (cut_preload.c) Of the game's whole way on the full disk: every opening, sync,
# cut, rename and removal, and the writes beside them; of the writes in a row,
# the first and the middle one. What each leaves is looked at here (the ROM's
# data whole, a header that says so), and each kind of it is started again.
${CC:-gcc} -shared -fPIC -O1 -Wall -Wextra "$PORT/scripts/cut_preload.c" -o "$WORK/cut.so" -ldl || exit 1
cuts() { # STEP: the game with the power cut there; 77 when it was
    (cd "$WORK" && CUT_AT=$1 CUT_LOG="${2:-}" LD_PRELOAD="$WORK/cut.so" PINBALL_DATA_DIR="$D" PINBALL_EXIT_FRAME=60 \
        timeout 100 "$WORK/game/pinballnx" language=0 gameboy_asked=1 >/dev/null 2>"$WORK/err")
}
[ -n "${CUT_LOG:-}" ] && unset CUT_LOG
disk "$WORK/old" 100; : >"$WORK/steps"
cuts 0 "$WORK/steps"
is "the whole way, $(wc -l <"$WORK/steps") steps" eval '[ -s "$WORK/steps" ] && made && [ "$(size "$D/game.pack")" = "$WHOLE" ]'
steps="$(python3 - "$WORK/steps" <<'PY'
import sys
names = [line.split()[1] for line in open(sys.argv[1])]
chosen, i = set(), 0
while i < len(names):
    j = i
    while j < len(names) and names[j] == names[i]:
        j += 1
    # (Before the first, the middle one and the last; what follows it is the next's.)
    chosen |= {i + 1, (i + j) // 2 + 1, j} if names[i] == "fwrite" else set(range(i + 1, j + 1))
    i = j
print(*sorted(chosen))
PY
)"
kind() { python3 - "$D/game.pack" "$D/game.pack.tmp" <<'PY'
import os, struct, sys, zlib
d = open(sys.argv[1], "rb").read()
h = bytearray(d[:32 + 32 * 48])
magic, _, art, count, crc, size = struct.unpack_from("<8sIIIIQ", h)
struct.pack_into("<I", h, 20, 0)
name, at, n, sum_ = struct.unpack_from("<24sQQI", h, 32)
good = magic == b"PINBALLR" and zlib.crc32(h) == crc and size <= len(d) and name.rstrip(b"\0") == b"rom" and zlib.crc32(d[at:at + n]) == sum_
tmp = os.path.getsize(sys.argv[2]) if os.path.exists(sys.argv[2]) else -1
tail = "exact" if len(d) == size else "longer"
print("good" if good else "BAD", "art%x" % (art & 0xFFF), "%d entries" % count, tail, "no tmp" if tmp < 0 else "a tmp")
PY
}
steps="${STEPS:-$steps}" # (some of them alone)
done=0 bad=0 seen=" "
for step in $steps; do
    disk "$WORK/old" 100; cuts "$step"
    [ $? = 77 ] || { echo "       step $step: not cut"; bad=$((bad + 1)); continue; }
    done=$((done + 1)); kind="$(kind)"
    case "$kind" in good*) ;; *) echo "       step $step ($(sed -n "${step}p" "$WORK/steps")): $kind"; bad=$((bad + 1)) ;; esac
    case "$seen" in *"|$kind|"*) continue ;; esac
    seen="$seen|$kind|"
    if starts; then echo "       from step $step, $(sed -n "${step}s/^[0-9]* //p" "$WORK/steps"): $kind: goes on"
    else echo "       from step $step: $kind: DOES NOT START: $(tail -2 "$WORK/err")"; bad=$((bad + 1)); fi
done
is "cut at $done steps: the ROM's data always whole, and it goes on by itself" test $bad = 0 -a \( $done -gt 20 -o -n "${STEPS:-}" \)

# The header half on the disk: the pictures' is written over the one before.
python3 - "$WORK/first/game.pack" "$WORK/torn1" <<'PY'
import sys
# (Its entries of before were none: the second half has zeros where the pictures' are.)
new = bytearray(open(sys.argv[1], "rb").read())
new[512:1568] = bytes(1056)
open(sys.argv[2], "wb").write(new)
PY
disk "$WORK/torn1" 100
is "a header half written: made again from the ROM's data in it" eval 'starts && grep -q "header was cut half way" "$WORK/err" && made'
fi
exit $FAILED
