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
# ONLINE (switch_port/Makefile), with what its build needs from outside the
# repository: an address, and a file that is only read; and the commit, which git
# cannot say in there (a worktree's .git is a path of this computer).
EXTRA=()
[ -z "${ONLINE:-}" ] || EXTRA+=(-e ONLINE)
[ -z "${ONLINE_COMMIT:-}" ] || EXTRA+=(-e ONLINE_COMMIT)
[ -z "${ONLINE_TRIAL:-}" ] || EXTRA+=(-e ONLINE_TRIAL)
[ -z "${ONLINE_URL:-}" ] || EXTRA+=(-e ONLINE_URL)
if [ -n "${ONLINE_KEY:-}" ]; then
  [ -f "$ONLINE_KEY" ] || { echo "dk.sh: ONLINE_KEY is not a file" >&2; exit 1; }
  KEY="$(realpath "$ONLINE_KEY")"
  # (Status 1: inside a repository, and not ignored there. 128: in none.)
  IGNORED=0; git -C "$(dirname "$KEY")" check-ignore -q "$KEY" 2>/dev/null || IGNORED=$?
  case "$KEY" in "$REPO"/*) IGNORED=1 ;; esac
  [ $IGNORED != 1 ] || { echo "dk.sh: ONLINE_KEY is inside a git repository: keep it out of it" >&2; exit 1; }
  # (And whether it is in one at all, which a release does not take, ignored or not.)
  WHERE=outside; DIR="$KEY"
  while [ "$DIR" != / ]; do
    DIR="$(dirname "$DIR")"
    if [ -e "$DIR/.git" ] || { [ -e "$DIR/HEAD" ] && [ -e "$DIR/objects" ] && [ -e "$DIR/refs" ]; }; then WHERE=inside; fi
  done
  EXTRA+=(-e ONLINE_KEY=/online_key -e ONLINE_KEY_MOUNTED=$WHERE -v "$KEY":/online_key:ro)
fi
exec docker run --rm -u "$(id -u):$(id -g)" -e HOME=/tmp "${EXTRA[@]}" \
  -v "$REPO":/work -w /work "$IMAGE" bash -o pipefail -c "$*"
