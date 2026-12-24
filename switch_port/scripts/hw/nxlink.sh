#!/usr/bin/env bash
# Send the NRO to a Switch in hbmenu's netloader (press Y there) and keep
# nxlink's server open: the port's log comes back on stdout and into
# switch_port/build/nxlink.log, until the port exits.
#   switch_port/scripts/hw/nxlink.sh [-a IP] [ARG...]
# ARGs go to the port (nx_platform.h): exit=N, script=FILE, KEY=VALUE
# settings for that run only, e.g. antialias=0 bloom=0. NRO=PATH, from the
# repository's folder: another build.
# nxlink runs in the build container, on the host's network. The Switch
# connects back to TCP 28771 on this machine: a firewall must let it in
# (ufw: sudo ufw allow from YOUR_LAN/24 to any port 28771 proto tcp).
set -euo pipefail
REPO="$(cd "$(dirname "$0")/../../.." && pwd)"
IMAGE="${PINBALLNX_IMAGE:-pinballnx-build}"
ADDRESS=()
if [[ "${1:-}" == "-a" ]]; then
    ADDRESS=(-a "$2")
    shift 2
fi
# -t: a terminal, so nxlink writes the log line by line (not buffered).
docker run --rm -t -u "$(id -u):$(id -g)" -e HOME=/tmp --network=host \
    -v "$REPO":/work -w /work "$IMAGE" \
    /opt/devkitpro/tools/bin/nxlink "${ADDRESS[@]}" -s "${NRO:-switch_port/new-pokepinball.nro}" "$@" \
    | tee "$REPO/switch_port/build/nxlink.log"
