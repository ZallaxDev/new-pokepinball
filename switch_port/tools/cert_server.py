#!/usr/bin/env python3
"""A server for check_certs.sh: one port that answers HTTPS, with the
certificate given, and plain HTTP, with a clock of its own.

    cert_server.py CERT KEY PORT SECONDS LOG FILE [tls-only]

HTTPS gives FILE whatever is asked. Plain HTTP only says the time, this
computer's plus SECONDS (the computer's clock is never touched: a device that
is wrong by that much is one whose server says so). tls-only: plain HTTP is
hung up on.
"""
import email.utils
import http.server
import socket
import ssl
import sys
import time

CERT, KEY, PORT, AHEAD = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4])
LOG, DATA = open(sys.argv[5], "a", buffering=1), open(sys.argv[6], "rb").read()
PLAIN = sys.argv[7:] != ["tls-only"]

context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
context.load_cert_chain(CERT, KEY)


class Handler(http.server.BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def date_time_string(self, timestamp=None):
        return email.utils.formatdate(time.time() + AHEAD, usegmt=True)

    def do_HEAD(self):
        LOG.write("plain %s\n" % self.path)
        self.send_response(200)
        self.send_header("Content-Length", "0")
        self.end_headers()

    def do_GET(self):
        LOG.write("secure %s\n" % self.path)
        self.send_response(200)
        self.send_header("Content-Length", str(len(DATA)))
        self.end_headers()
        self.wfile.write(DATA)


class Server(http.server.ThreadingHTTPServer):
    def finish_request(self, request, address):
        try:
            request.settimeout(20)
            if request.recv(1, socket.MSG_PEEK) == b"\x16":  # a TLS handshake
                request = context.wrap_socket(request, server_side=True)
            elif not PLAIN:
                return
            Handler(request, address, self)
        except (OSError, ssl.SSLError):
            pass  # (refused by the game: what the test is for)


Server(("127.0.0.1", PORT), Handler).serve_forever()
