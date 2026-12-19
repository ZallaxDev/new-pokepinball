#!/usr/bin/env bash
# Runs on hardware, one per argument set, each sent with nxlink.sh as soon
# as hbmenu's netloader takes it (press Y there before each run; failed
# connections are retried, they don't disturb it). Each run's log is kept in
# switch_port/build/bench/NAME.log.
#   switch_port/scripts/hw/bench.sh IP 'NAME ARGS...' ['NAME ARGS...' ...]
#   switch_port/scripts/hw/bench.sh SWITCH_IP 'noshadows antialias=0 shadows=0 exit=2700'
# For runs that need nobody playing: script=@soak_ruby save=0 (the built-in
# input script from a fresh start; the save file on the SD is left alone).
set -uo pipefail
REPO="$(cd "$(dirname "$0")/../../.." && pwd)"
IP="$1"
shift
mkdir -p "$REPO/switch_port/build/bench"
for run in "$@"; do
    read -r name args <<<"$run"
    echo "== $name: $args (waiting for the netloader)"
    while true; do
        # shellcheck disable=SC2086
        "$REPO/switch_port/scripts/hw/nxlink.sh" -a "$IP" $args >/dev/null 2>&1
        if ! grep -q "Connection to $IP failed" "$REPO/switch_port/build/nxlink.log"; then
            break
        fi
        sleep 3
    done
    cp "$REPO/switch_port/build/nxlink.log" "$REPO/switch_port/build/bench/$name.log"
    echo "== $name done"
done
