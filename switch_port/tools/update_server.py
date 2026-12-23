#!/usr/bin/env python3
"""A server for check_update.sh: the folders of a release's files, given well
or badly.

    update_server.py DIR PORT LOG

An address is /HOW/SET/FILE, for DIR/SET/FILE. HOW says what goes wrong:
nothing (ok); with update.txt: missing (404), broken (503), limit (429),
drop (hangs up), html (a page instead), endless (it never ends), stalled
(nothing comes); with the package: gone (404), cut (the connection lost every
third of it), wrong (a byte changed), short (a smaller file), slow, stall
(nothing more after a third).
"""
import http.server
import re
import sys
import time
from pathlib import Path

ROOT, LOG = Path(sys.argv[1]), open(sys.argv[3], 'a', buffering=1)
BLOCK = 1 << 16
OF_THE_TEXT = {'missing': 404, 'broken': 503, 'limit': 429}


class Handler(http.server.BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'

    def log_message(self, *args):
        pass

    def do_GET(self):
        how, which, name = self.path.strip('/').split('/')
        text = name == 'update.txt'
        asked = re.fullmatch(r'bytes=(\d+)-', self.headers.get('Range', ''))
        start = int(asked[1]) if asked else 0
        headers = ' '.join(f'{k}={v}' for k, v in self.headers.items() if k.lower() not in ('host', 'accept', 'range'))
        LOG.write(f'{how} {name} {start} [{headers}]\n')
        self.close_connection = True
        try:
            if text and how == 'drop':
                return
            if text and how == 'stalled':
                time.sleep(60)
                return
            if (text and how in OF_THE_TEXT) or (not text and how == 'gone'):
                self.send_error(OF_THE_TEXT.get(how, 404))
                return
            data = (ROOT / which / name).read_bytes()
            if text and how == 'html':
                data = b'<!DOCTYPE html><html><body>Sign in to the network</body></html>\n'
            if text and how == 'endless':
                self.send_response(200)
                self.end_headers()
                while True:
                    self.wfile.write(b'new-pokepinball update 1\n' * 1000)
            if not text and how == 'wrong':
                middle = len(data) // 2
                data = data[:middle] + bytes([data[middle] ^ 1]) + data[middle + 1:]
            if not text and how == 'short':
                data = data[:-1000]
            self.send_response(206 if asked else 200)
            if asked:
                self.send_header('Content-Range', f'bytes {start}-{len(data) - 1}/{len(data)}')
            self.send_header('Content-Length', str(len(data) - start))
            self.end_headers()
            end = len(data)
            if not text and how in ('cut', 'stall'):
                end = min(end, start + len(data) // 3 + 1)
            for at in range(start, end, BLOCK):
                self.wfile.write(data[at:min(end, at + BLOCK)])
                if not text and how == 'slow':
                    time.sleep(.02)
            if not text and how == 'stall':
                time.sleep(60)
        except (BrokenPipeError, ConnectionResetError):
            LOG.write('left\n')


http.server.ThreadingHTTPServer(('127.0.0.1', int(sys.argv[2])), Handler).serve_forever()
