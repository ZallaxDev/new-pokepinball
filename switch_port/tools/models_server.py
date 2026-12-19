#!/usr/bin/env python3
"""A server for check_models.sh: gives models.pack well, or fails as asked.

    models_server.py models.pack PORT LOG

The first part of the path says how: /ok, /norange (always from the start),
/cut (the connection lost every 9 MB), /cutforever (lost after the first 9,
and never back), /norangecut (the same, but always from the start),
/stall (nothing more after the first 9, without hanging up), /slow (some 8 MB a second), /wrong (a byte changed), /size (a
longer file), /missing (404), /broken (503), /redirect (to /ok), /drop (hangs up).
"""
import http.server
import re
import sys
import time

DATA, LOG = open(sys.argv[1], "rb").read(), open(sys.argv[3], "a", buffering=1)
BLOCK, CUT = 1 << 16, 9_000_000


class Handler(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *args):
        pass

    def do_GET(self):
        how = self.path.split("/")[1]
        asked = re.fullmatch(r"bytes=(\d+)-", self.headers.get("Range", ""))
        start = int(asked[1]) if asked and not how.startswith("norange") else 0
        LOG.write("%s %d\n" % (how, start))
        self.close_connection = True
        if how == "drop" or (how == "cutforever" and start):
            return
        if how in ("missing", "broken"):
            self.send_error(404 if how == "missing" else 503)
            return
        if how == "redirect":
            self.send_response(302)
            self.send_header("Location", "/ok/models.pack")
            self.send_header("Content-Length", "0")
            self.end_headers()
            return
        data = DATA
        if how == "size":
            data = DATA + b"more"
        if how == "wrong":
            data = DATA[:30_000_000] + bytes([DATA[30_000_000] ^ 1]) + DATA[30_000_001:]
        if start >= len(data):
            self.send_response(416)
            self.send_header("Content-Range", "bytes */%d" % len(data))
            self.send_header("Content-Length", "0")
            self.end_headers()
            return
        self.send_response(206 if asked and not how.startswith("norange") else 200)
        if asked and not how.startswith("norange"):
            self.send_header("Content-Range", "bytes %d-%d/%d" % (start, len(data) - 1, len(data)))
        self.send_header("Content-Length", str(len(data) - start))
        self.end_headers()
        end = min(len(data), start + CUT) if how.startswith("cut") or how in ("norangecut", "stall") else len(data)
        try:
            for at in range(start, end, BLOCK):
                self.wfile.write(data[at:min(end, at + BLOCK)])
                if how == "slow":
                    time.sleep(.008)
            if how == "stall":
                time.sleep(60)
        except (BrokenPipeError, ConnectionResetError):
            LOG.write("left\n")


http.server.ThreadingHTTPServer(("127.0.0.1" if len(sys.argv) < 5 else sys.argv[4], int(sys.argv[2])), Handler).serve_forever()
