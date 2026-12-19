#!/usr/bin/env bash
# Run a command inside the pinballnx-build container with the repository
# mounted at /work, as the calling user (outputs stay owned by you).
#   switch_port/docker/dk.sh 'make -j8 compare'
#   switch_port/docker/dk.sh 'make -C switch_port -j8'
# Build the image once with:
#   docker build --network=host -t pinballnx-build switch_port/docker
# (--network=host: on this machine the default bridge network has no DNS.)
set -euo pipefail
REPO="$(cd "$(dirname "$0")/../.." && pwd)"
IMAGE="${PINBALLNX_IMAGE:-pinballnx-build}"
exec docker run --rm -u "$(id -u):$(id -g)" -e HOME=/tmp \
  -v "$REPO":/work -w /work "$IMAGE" bash -o pipefail -c "$*"
