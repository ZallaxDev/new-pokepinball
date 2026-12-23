#!/usr/bin/env bash
# Drive Ryujinx on Linux (Hyprland) for testing the port. Same interface as
# 3ds_port/scripts/emu/azahar.sh.
#   ryujinx.sh run [FILE.nro]   close any running Ryujinx and launch the build
#   ryujinx.sh wait [SECONDS]   wait until the game window is up (default 30 s; the
#                               game may still be loading: use waitfile for readiness)
#   ryujinx.sh waitfile NAME [SECONDS]  wait until the port writes NAME in its SD folder
#   ryujinx.sh shot OUT.png     capture Ryujinx's window (must be visible on screen)
#   ryujinx.sh dump N...        next run saves those frames (game picture, from the port)
#   ryujinx.sh input FILE       next runs follow that input script ("-" removes it)
#   ryujinx.sh log              the port's log from the emulated SD card
#   ryujinx.sh emulog           Ryujinx's own latest log
#   ryujinx.sh stop
#
# Needs: ryujinx (CachyOS repo), hyprctl, grim, python3. Ryujinx needs the
# user's prod.keys and firmware installed once before it runs anything.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
REPO="$(cd "$HERE/../../.." && pwd)"
APP="$(command -v ryujinx || command -v Ryujinx || true)"
CONF="${RYUJINX_DIR:-$HOME/.config/Ryujinx}"
SD="$CONF/sdcard"
DATA="$SD/switch/new-pokepinball"
NRO_DEFAULT="$REPO/switch_port/new-pokepinball.nro"

running() { pgrep -f -i '(^|/)ryujinx( |$)' >/dev/null; }

stop_all() {
  running || return 0
  pkill -f -i '(^|/)ryujinx( |$)' || true
  for _ in $(seq 1 25); do running || return 0; sleep 0.2; done
  pkill -9 -f -i '(^|/)ryujinx( |$)' || true
}

# "x,y WxH" of the Ryujinx window showing a game (title has more than the version).
geometry() {
  hyprctl clients -j | python3 -c '
import json, sys
best = None
for c in json.load(sys.stdin):
    if "ryujinx" not in (c["class"] + c["title"]).lower():
        continue
    if best is None or len(c["title"]) > len(best["title"]):
        best = c
if best:
    (x, y), (w, h) = best["at"], best["size"]
    print(f"{x},{y} {w}x{h}\t" + best["title"])
'
}

case "${1:-}" in
run)
  [ -n "$APP" ] || { echo "ryujinx not installed (sudo pacman -S ryujinx)" >&2; exit 1; }
  stop_all
  rm -f "$DATA/log.txt"   # so waitfile log.txt means this run
  nohup "$APP" "${2:-$NRO_DEFAULT}" >/dev/null 2>&1 &
  ;;
wait)
  for _ in $(seq 1 $(( ${2:-30} * 5 ))); do
    g="$(geometry)"
    # The game list window is titled "Ryujinx <version>"; a running game adds " - <name> ...".
    if [[ "$g" == *"Ryujinx "*" - "* ]]; then echo "$g"; exit 0; fi
    sleep 0.2
  done
  echo "no game window: ${g:-none}" >&2; exit 1
  ;;
waitfile)
  for _ in $(seq 1 $(( ${3:-30} * 5 ))); do
    [ -e "$DATA/$2" ] && exit 0
    sleep 0.2
  done
  echo "$DATA/$2 not written" >&2; exit 1
  ;;
shot)
  g="$(geometry | cut -f1)"
  [ -n "$g" ] || { echo "no Ryujinx window" >&2; exit 1; }
  grim -g "$g" "$2"
  ;;
dump)
  shift
  mkdir -p "$DATA"
  rm -f "$DATA"/frame_*.bmp "$DATA"/frame_*.png
  printf '%s\n' "$@" > "$DATA/dump_frames.txt"
  ;;
input)
  mkdir -p "$DATA"
  if [ "$2" = - ]; then rm -f "$DATA/input_script.txt"; else cp "$2" "$DATA/input_script.txt"; fi
  ;;
log)
  cat "$DATA/log.txt"
  ;;
emulog)
  cat "$(ls -t "$CONF"/Logs/*.log | head -1)"
  ;;
stop)
  stop_all
  ;;
*)
  sed -n '2,15p' "$0"; exit 1
  ;;
esac
