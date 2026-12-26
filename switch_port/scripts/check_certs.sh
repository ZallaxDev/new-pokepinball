#!/usr/bin/env bash
# What the models' download and the updates' look say when a certificate is
# refused (src/nx_http.c): "the date or time is wrong" only when it is the
# device's. With certificates made here and a server of our own
# (tools/cert_server.py), which says the time that a device that is right would
# have: this computer's clock is never touched. Linux's build; the game is told
# to trust the test's authority by test_ca.crt in its data folder.
#   switch_port/scripts/check_certs.sh
# MODELS_PACK: as in check_models.sh.
# ROM: the ROM to import (default: the one the repository builds).
# KEEP: a folder to leave the screens in. SIZE: the screen (640x360).
# LANGUAGE: the number of texts/languages.txt (0).
set -uo pipefail
PORT="$(cd "$(dirname "$0")/.." && pwd)"
ROM="$(realpath "${ROM:-$PORT/../pokepinballrs.gba}")"
MODELS="${MODELS_PACK:-$PORT/build/models/models.pack}"
make -s -C "$PORT" PLATFORM=host ROM_DATA=import -j"$(nproc)" all $([ -n "${MODELS_PACK:-}" ] || echo models) >/dev/null || { echo "the build fails"; exit 1; }
WORK="$(mktemp -d)"
SERVER=8766
trap 'kill $(jobs -p) 2>/dev/null; rm -rf "$WORK"' EXIT
FAILED=0
say() { printf '%-6s %s\n' "$1" "$2"; [ "$1" = ok ] || FAILED=1; }

# Two authorities (the second one is not trusted) and their certificates.
YEAR=$((365 * 24 * 3600)) NOW=$(date +%s)
at() { date -u -d "@$((NOW + $1))" +%Y%m%d%H%M%SZ; }
authority() {
    openssl req -x509 -newkey rsa:2048 -nodes -days 3650 -subj "/CN=$1" -keyout "$WORK/$1.key" -out "$WORK/$1.crt" 2>/dev/null
}
# NAME AUTHORITY FROM TO SAN
certificate() {
    openssl req -newkey rsa:2048 -nodes -subj "/CN=$1" -keyout "$WORK/$1.key" -out "$WORK/$1.csr" 2>/dev/null
    echo "subjectAltName=$5" >"$WORK/$1.ext"
    openssl x509 -req -in "$WORK/$1.csr" -CA "$WORK/$2.crt" -CAkey "$WORK/$2.key" -CAcreateserial \
        -not_before "$(at $3)" -not_after "$(at $4)" -extfile "$WORK/$1.ext" -out "$WORK/$1.crt" 2>/dev/null \
        || { echo "openssl cannot make the certificates (3.4 or newer is needed)"; exit 1; }
}
authority test
authority stranger
HERE=IP:127.0.0.1
certificate good test -86400 $YEAR $HERE
certificate later test $YEAR $((2 * YEAR)) $HERE       # not valid yet
certificate over test $((-2 * YEAR)) -$YEAR $HERE      # expired
certificate other test -86400 $YEAR DNS:other.example
certificate unknown stranger -86400 $YEAR $HERE

head -c 4096 /dev/urandom >"$WORK/file"
export PINBALL_HEADLESS=1 PINBALL_DATA_DIR="$WORK/data" LANG=C PINBALL_SIZE="${SIZE:-640x360}"
GAME="$PORT/build/host-import/pinballnx"

# CERTIFICATE SECONDS [tls-only]: the server, with a clock SECONDS ahead.
serve() {
    [ -z "${PID:-}" ] || { kill $PID; wait $PID; } 2>/dev/null
    : >"$WORK/server"
    PID=
    [ -z "$1" ] && return
    python3 "$PORT/tools/cert_server.py" "$WORK/$1.crt" "$WORK/$1.key" $SERVER $2 "$WORK/server" "$WORK/file" ${3:-} &
    PID=$!
    for _ in $(seq 50); do (exec 3<>/dev/tcp/127.0.0.1/$SERVER) 2>/dev/null && break; sleep .1; done
}
fresh() {
    rm -rf "$WORK/data" && mkdir "$WORK/data"
    cp "$WORK/test.crt" "$WORK/data/test_ca.crt"
}
# NAME: the models' screen, the download asked for.
models() {
    fresh
    printf '30 A\n33 -\n' >"$WORK/data/input_script.txt"
    (cd "$WORK" && PINBALL_EXIT_FRAME=900 timeout 120 "$GAME" save=0 language=${LANGUAGE:-0} gameboy_asked=1 "rom=$ROM" \
        "models_url=https://127.0.0.1:$SERVER/models.pack" dump=899 >/dev/null 2>"$WORK/err")
    shot "$1"
}
shot() { [ -z "${KEEP:-}" ] || { mkdir -p "$KEEP"; for f in "$WORK"/data/*_[0-9]*.bmp; do [ ! -f "$f" ] || cp "$f" "$KEEP/$1-$(basename "$f")"; done; }; }
log() { grep -q "$1" "$WORK/err"; }
date_said() { log "this device's date or time is wrong" && log "ended by error 6 "; }
other_said() { ! log "date or time is wrong" && log "ended by error 1 "; }
check() {
    local what=$1
    shift
    if "$@"; then say ok "$what"; else
        say WRONG "$what: $(grep -E 'download|update|fatal|error' "$WORK/err" | tail -4 | tr '\n' ';') server: $(tr '\n' ' ' <"$WORK/server")"
    fi
}

serve later $((YEAR + 86400)); models past
check "the date in the past (the certificate is not valid yet): said" date_said
serve over $((-YEAR - 86400)); models future
check "the date in the future (the certificate has expired): said" date_said
serve other 0; models name
check "a certificate of another name: not the date" other_said
serve unknown 0; models untrusted
check "a certificate not trusted: not the date" other_said
serve over 0; models expired
check "the server's certificate expired, the device right: not the date" other_said
serve later 0 tls-only; models notyet-noplain
check "no time from the server, not valid yet: the certificate says the date" date_said
serve over 0 tls-only; models expired-noplain
check "no time from the server, expired: the certificate says the date" date_said
serve other 0 tls-only; models name-noplain
check "no time from the server, another name: not the date" other_said
serve ""; models nonet
check "no network: not the date" other_said
serve good 0; models good
check "a good certificate: the file comes (and is not the models)" eval \
    'grep -q "^secure" "$WORK/server" && ! log "curl 60" && log "the server says 200"'

# The updates' look: the first time by itself, the log only.
for how in "later $((YEAR + 86400)) date" "other 0 other"; do
    set -- $how
    serve $1 $2
    fresh
    printf '720 START\n724 -\n820 A\n824 -\n' >"$WORK/data/input_script.txt"
    cp "$MODELS" "$WORK/data/"
    (cd "$WORK" && PINBALL_EXIT_FRAME=1100 timeout 120 "$GAME" save=0 language=${LANGUAGE:-0} gameboy_asked=1 "rom=$ROM" \
        "update_url=https://127.0.0.1:$SERVER/update.txt" >/dev/null 2>"$WORK/err")
    if [ $3 = date ]; then
        check "the updates' look, the date wrong: the log says it" log "this device's date or time is wrong"
    else
        check "the updates' look, another name: not the date" eval 'log "download: .*(curl 60)" && ! log "date or time is wrong"'
    fi
done
serve ""
[ $FAILED = 0 ] && echo "A refused certificate is told as it should." || { echo "A refused certificate is NOT told as it should."; exit 1; }
