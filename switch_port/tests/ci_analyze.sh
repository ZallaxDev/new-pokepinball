#!/usr/bin/env bash
# GCC's path-sensitive static analyzer, using only public source code.
set -euo pipefail
PORT="$(cd "$(dirname "$0")/.." && pwd)"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
printf '#define NX_GAME_VERSION_CODE 5\n#define NX_GAME_REPOSITORY "https://invalid.example"\n#define NX_GAME_UPDATE_KEY "none"\n' > "$TMP/nx_version.h"
printf '#define NX_HAS_VILLAGE 1\n' > "$TMP/village_option.h"
for module in nx_sha1 nx_sha256 nx_ed25519 nx_orient nx_fold fe_smooth nx_zip nx_file nx_profile nx_fetch nx_http nx_update nx_update_install; do
    echo "Analyzer: $module"
    # shellcheck disable=SC2046
    "${CC:-gcc}" -std=gnu11 -O0 -g -Wall -Wextra -Werror -fanalyzer -DROM_IMPORT -DNX_XDG_DATA \
        -I"$PORT/include" -I"$PORT/tests/shim" -I"$TMP" $(pkg-config --cflags libcurl) \
        -c "$PORT/src/$module.c" -o "$TMP/$module.o"
done
