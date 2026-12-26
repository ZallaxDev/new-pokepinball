#!/usr/bin/env bash
# The PC's ways of choosing the ROM (src/nx_pick.c, a ROM_DATA=import build),
# without showing anything on the desktop: a portal of our own on a session bus
# of its own (tools/fake_portal.py), and zenity and kdialog stand-ins that print
# a path. Chosen, closed, ended in another way, a wrong file, closed by B;
# without a portal zenity, then kdialog, then the game's own list.
#   switch_port/scripts/check_pick.sh [BUILD]    (BUILD: host-import, the
#                                                 default, or linux-import)
# Needs dbus-daemon and PyGObject. The real dialogs are not opened: try those
# by hand, on each desktop.
set -uo pipefail
PORT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD="${1:-host-import}"
if [ -z "${PICK_BUS:-}" ]; then
    [ "$BUILD" != host-import ] || make -s -C "$PORT" PLATFORM=host ROM_DATA=import -j"$(nproc)" all models >/dev/null \
        || { echo "the build fails"; exit 1; }
    CONF="$(mktemp)"
    # (A bus that starts no service: the desktop's own portal must not answer.)
    cat >"$CONF" <<'XML'
<!DOCTYPE busconfig PUBLIC "-//freedesktop//DTD D-Bus Bus Configuration 1.0//EN" "http://www.freedesktop.org/standards/dbus/1.0/busconfig.dtd">
<busconfig><type>session</type><listen>unix:tmpdir=/tmp</listen>
<policy context="default"><allow send_destination="*" eavesdrop="true"/><allow eavesdrop="true"/><allow own="*"/></policy></busconfig>
XML
    PICK_BUS=1 dbus-run-session --config-file="$CONF" -- "$0" "$@"
    status=$?
    rm -f "$CONF"
    exit $status
fi
ROM="$(realpath "${ROM:-$PORT/../pokepinballrs.gba}")"
WORK="$(mktemp -d)"
PORTAL=
trap '[ -z "$PORTAL" ] || kill $PORTAL 2>/dev/null; rm -rf "$WORK"' EXIT
mkdir "$WORK/build" "$WORK/zenity" "$WORK/kdialog" "$WORK/closed"
cp "$PORT/build/$BUILD/pinballnx" "$PORT/build/$BUILD"/*.pack "$PORT/build/models/models.pack" "$WORK/build/"
GAME="$WORK/build/pinballnx"
DATA="$WORK/data"
export PINBALL_HEADLESS=1 PINBALL_DATA_DIR="$DATA" PINBALL_EXIT_FRAME=30 PINBALL_SIZE=640x360 LANG=C HOME="$WORK/home" \
    PORTAL_LOG="$WORK/portal.log"
unset XDG_CONFIG_HOME
mkdir -p "$HOME/Downloads/My Games"
cp "$ROM" "$HOME/Downloads/My Games/Pinball (USA) ü.gba"
head -c 8388608 /dev/urandom >"$HOME/Downloads/other.gba"
URI="file://$HOME/Downloads/My%20Games/Pinball%20%28USA%29%20%C3%BC.gba"
FAILED=0
say() { printf '%-6s %s\n' "$1" "$2"; [ "$1" = ok ] || FAILED=1; }
new() { rm -rf "$DATA"; mkdir -p "$DATA"; printf "$1" >"$DATA/input_script.txt"; : >"$PORTAL_LOG"; }
play() { (cd "$WORK" && env "$@" "$GAME" save=0 language=0 gameboy_asked=1 dump=29 >/dev/null 2>"$WORK/err"); }
portal() { PORTAL_RESPONSE=$1 PORTAL_URI=${2:-} python3 "$PORT/tools/fake_portal.py" & PORTAL=$!; sleep 1; }
unportal() { kill $PORTAL; wait $PORTAL 2>/dev/null; PORTAL=; sleep .3; }
last() { tail -n 2 "$WORK/err" | tr '\n' ' '; }
asking() { [ ! -e "$DATA/game.pack" ] && [ -s "$DATA/rom_00029.bmp" ]; } # the ROM's screen still

portal 0 "$URI"
new '4 A\n6 -\n'; play PINBALL_PICKER=portal
grep -q "portal's dialog is open" "$WORK/err" && [ -f "$DATA/game.pack" ] && grep -q "'modal': True" "$PORTAL_LOG" \
    && grep -q "\*.gba" "$PORTAL_LOG" && say ok "portal: a file chosen (its name in letters of a URI)" || say WRONG "portal: $(last)"
new '4 A\n6 -\n'; play PINBALL_PICKER=auto
[ -f "$DATA/game.pack" ] && grep -q "portal's dialog" "$WORK/err" && say ok "auto: the portal first" || say WRONG "auto: $(last)"
new '4 A\n6 -\n'; play
[ ! -s "$PORTAL_LOG" ] && asking && say ok "no window, no PINBALL_PICKER: the game's list" || say WRONG "a dialog without a window"
unportal
portal 1; new '4 A\n6 -\n'; play PINBALL_PICKER=portal
asking && ! grep -q '\[error\]' "$WORK/err" && say ok "portal: closed, asked again" || say WRONG "closed: $(last)"
unportal
portal 2; new '4 A\n6 -\n'; play PINBALL_PICKER=portal
grep -q "the game's list" "$WORK/err" && asking && say ok "portal: ended in another way, the game's list" || say WRONG "ended: $(last)"
unportal
portal 0 "file://$HOME/Downloads/other.gba"; new '4 A\n6 -\n'; play PINBALL_PICKER=portal
grep -q "problem 2 is shown" "$WORK/err" && [ ! -e "$DATA/game.pack" ] && say ok "portal: another file, the usual error" \
    || say WRONG "another file: $(last)"
unportal
portal 9; new '4 A\n6 -\n12 B\n14 -\n'; play PINBALL_PICKER=portal; sleep .5
grep -q "closed /org/freedesktop/portal/desktop/request/" "$PORTAL_LOG" && say ok "B closes the portal's dialog" \
    || say WRONG "B did not close it"
new '4 A\n5 -\n8 B\n9 -\n10 A\n11 -\n'; play PINBALL_PICKER=portal; sleep .5
[ "$(grep -c '^OpenFile' "$PORTAL_LOG")" = 2 ] && [ "$(grep -c '^closed' "$PORTAL_LOG")" = 1 ] \
    && say ok "B and at once A: closed, and opened again" || say WRONG "B and A: $(cut -c1-60 "$PORTAL_LOG" | tr '\n' ' ')"
unportal

# No portal on this bus.
printf '#!/bin/sh\necho "$@" >"%s/zenity.args"\necho "%s"\n' "$WORK" "$ROM" >"$WORK/zenity/zenity"
printf '#!/bin/sh\necho "$@" >"%s/kdialog.args"\necho "%s"\n' "$WORK" "$ROM" >"$WORK/kdialog/kdialog"
printf '#!/bin/sh\nexit 1\n' >"$WORK/closed/zenity"
chmod +x "$WORK/zenity/zenity" "$WORK/kdialog/kdialog" "$WORK/closed/zenity"
new '4 A\n6 -\n'; play PINBALL_PICKER=auto PATH="$WORK/zenity:$WORK/kdialog"
grep -q "zenity is open" "$WORK/err" && [ -f "$DATA/game.pack" ] && grep -q -- "--filename=$HOME/Downloads/" "$WORK/zenity.args" \
    && say ok "no portal: zenity, in the downloads" || say WRONG "zenity: $(last)"
new '4 A\n6 -\n'; play PINBALL_PICKER=auto PATH="$WORK/kdialog"
grep -q "kdialog is open" "$WORK/err" && [ -f "$DATA/game.pack" ] && say ok "no zenity: kdialog" || say WRONG "kdialog: $(last)"
new '4 A\n6 -\n'; play PINBALL_PICKER=auto PATH="$WORK/closed:$WORK/kdialog"
asking && grep -q "zenity is open" "$WORK/err" && ! grep -q "kdialog is open" "$WORK/err" \
    && say ok "zenity closed: asked again, no other dialog" || say WRONG "zenity closed: $(last)"
new '4 A\n6 -\n12 A\n14 -\n16 DOWN\n18 -\n20 A\n22 -\n'; play PINBALL_PICKER=auto PATH="$WORK/home"
grep -q "no dialog of the system" "$WORK/err" && [ -f "$DATA/game.pack" ] && say ok "none: the game's list, chosen in it" \
    || say WRONG "none: $(last)"
new '4 A\n6 -\n'; play PINBALL_PICKER=list PATH="$WORK/zenity"
asking && ! grep -q "zenity is open" "$WORK/err" && say ok "PINBALL_PICKER=list: the game's list" || say WRONG "list: $(last)"
[ $FAILED = 0 ] && echo "The PC's ways of choosing the ROM work." || { echo "Some of the PC's ways of choosing the ROM do NOT work."; exit 1; }
