#!/usr/bin/env python3
"""Exercise real HTTP, update, install and profile code with disposable fixtures."""
import argparse
import hashlib
import http.server
import os
from pathlib import Path
import shlex
import shutil
import socket
import ssl
import struct
import subprocess
import sys
import tempfile
import threading

PORT = Path(__file__).resolve().parents[1]
PAYLOAD = bytes(range(256)) * 17
DIGEST = hashlib.sha256(PAYLOAD).hexdigest()
CUT = 513


def run(*args, env=None):
    subprocess.run([str(a) for a in args], check=True, timeout=30, env=env)


def capture(*args):
    return subprocess.check_output([str(a) for a in args], text=True).strip()


def build(work, name, modules, flags=(), libraries=()):
    exe = work / name
    run("cc", "-std=gnu11", "-O2", "-Wall", "-Wextra", "-Werror", *flags,
        "-I", PORT / "tests/shim", "-I", PORT / "include", "-I", work,
        PORT / "tests" / (name + ".c"), *(PORT / "src" / (m + ".c") for m in modules),
        *libraries, "-lm", "-o", exe)
    return exe


class Handler(http.server.BaseHTTPRequestHandler):
    def log_message(self, *_):
        pass

    def do_GET(self):
        path = self.path
        seen = self.server.requests.setdefault(path, [])
        requested = self.headers.get("Range")
        seen.append(requested)
        start = int(requested.removeprefix("bytes=").removesuffix("-")) if requested else 0
        if path in self.server.manifests:
            data = self.server.manifests[path]
            self.send_response(200)
            self.send_header("Content-Length", str(len(data)))
            self.end_headers()
            self.wfile.write(data)
            return
        if path == "/missing":
            self.send_response(404)
            self.send_header("Content-Length", "0")
            self.end_headers()
            return
        if path == "/reject-range" and start:
            self.send_response(416)
            self.send_header("Content-Length", "0")
            self.end_headers()
            return
        if path == "/ignore-range":
            start = 0
        if path == "/wrong-range" and start:
            start += 1
        data = PAYLOAD[start:]
        if path == "/corrupt":
            data = bytes([data[0] ^ 1]) + data[1:]
        self.send_response(206 if start else 200)
        if start:
            self.send_header("Content-Range", f"bytes {start}-{len(PAYLOAD)-1}/{len(PAYLOAD)}")
        self.send_header("Content-Length", str(len(data) + (1 if path == "/wrong-size" else 0)))
        self.end_headers()
        try:
            if path in ("/disconnect", "/cancel") and len(seen) == 1:
                self.wfile.write(data[:CUT])
                self.wfile.flush()
                self.connection.shutdown(socket.SHUT_WR)
                self.close_connection = True
            else:
                self.wfile.write(data)
        except (BrokenPipeError, ConnectionResetError):
            pass  # The importer intentionally refuses bad responses.


def server(manifests, context=None):
    httpd = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
    httpd.requests, httpd.manifests = {}, manifests
    if context:
        httpd.socket = context.wrap_socket(httpd.socket, server_side=True)
    t = threading.Thread(target=httpd.serve_forever, daemon=True)
    t.start()
    return httpd


def download_tests(exe, work, httpd):
    base = f"http://127.0.0.1:{httpd.server_port}"

    def fetch(name, url, *, partial=None, ok=True, error=0, mode=0):
        folder = work / name
        folder.mkdir()
        if partial is not None:
            (folder / "partial.dat").write_bytes(partial)
        run(exe, "fetch", base + url, folder, DIGEST, len(PAYLOAD), int(ok), error, mode)
        if ok:
            assert (folder / "final.dat").read_bytes() == PAYLOAD
            assert not (folder / "partial.dat").exists()
        else:
            assert not (folder / "final.dat").exists()
        return folder

    fetch("normal", "/normal")
    fetch("disconnect", "/disconnect")
    assert httpd.requests["/disconnect"] == [None, f"bytes={CUT}-"]
    fetch("resume", "/resume", partial=PAYLOAD[:64])
    assert httpd.requests["/resume"] == ["bytes=64-"]
    fetch("ignored", "/ignore-range", partial=PAYLOAD[:64])
    fetch("rejected", "/reject-range", partial=PAYLOAD[:64])
    assert httpd.requests["/reject-range"] == ["bytes=64-", None]
    fetch("oversize", "/resume", partial=PAYLOAD + b"x")
    for path, partial in [("/corrupt", None), ("/wrong-range", PAYLOAD[:64]), ("/wrong-size", None)]:
        folder = fetch(path[1:], path, partial=partial, ok=False, error=4)
        assert not (folder / "partial.dat").exists()
    fetch("server-error", "/missing", ok=False, error=2)
    interrupted = fetch("cancel", "/cancel", ok=False, error=0, mode=1)
    assert (interrupted / "partial.dat").read_bytes() == PAYLOAD[:CUT]
    fetch("restart", "/resume", partial=(interrupted / "partial.dat").read_bytes())
    fetch("http-forbidden", "/forbidden", ok=False, error=1, mode=2)
    assert "/forbidden" not in httpd.requests
    run(exe, "clock")
    print("Real libcurl: restart/resume, disconnect, cancellation, wrong range/size/hash, server errors and HTTPS-only policy passed")


def tls_tests(exe, work):
    tls = work / "tls"
    tls.mkdir()
    cert, key = tls / "certificate.crt", tls / "test.pem"
    subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "2",
                    "-subj", "/CN=localhost", "-addext", "subjectAltName=IP:127.0.0.1", "-keyout", str(key),
                    "-out", str(cert)], check=True, capture_output=True, timeout=30)
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    context.load_cert_chain(cert, key)
    httpd = server({}, context)
    try:
        base = f"https://127.0.0.1:{httpd.server_port}/secure"
        bad, good = tls / "bad", tls / "good"
        bad.mkdir()
        good.mkdir()
        run(exe, "fetch", base, bad, DIGEST, len(PAYLOAD), 0, 1, 0)
        assert not (bad / "final.dat").exists()
        shutil.copyfile(cert, good / "test_ca.crt")
        run(exe, "fetch", base, good, DIGEST, len(PAYLOAD), 1, 0, 0)
        assert (good / "final.dat").read_bytes() == PAYLOAD
    finally:
        httpd.shutdown()
        httpd.server_close()
    print("TLS: unknown certificate rejected; fixture authority accepted")


def signed_manifests(work):
    key = work / "update-test.pem"
    run("openssl", "genpkey", "-algorithm", "ED25519", "-out", key)
    public = capture(sys.executable, PORT / "scripts/update_manifest.py", "--public", key)
    (work / "nx_version.h").write_text(
        f'#define NX_GAME_VERSION_CODE 5\n#define NX_GAME_REPOSITORY "https://invalid.example"\n#define NX_GAME_UPDATE_KEY "{public}"\n',
        encoding="utf-8")

    def sign(text):
        file = work / "message.txt"
        file.write_bytes(text)
        signature = subprocess.check_output(["openssl", "pkeyutl", "-sign", "-rawin", "-inkey", str(key), "-in", str(file)])
        return text + b"signature " + signature.hex().encode() + b"\n"

    msg = (f"new-pokepinball update 1\nversion 2.1.0\ncode 6\ntag v2.1.0\n"
           f"linux {len(PAYLOAD)} {DIGEST} new-pokepinball-linux-x86_64.AppImage\n").encode()
    good = sign(msg)
    cases = {"new": (good, 4, 6), "old": (sign(msg.replace(b"code 6", b"code 4")), 2, 0),
             "same": (sign(msg.replace(b"code 6", b"code 5")), 2, 0),
             "unsigned": (msg, 3, 0), "tampered": (good.replace(b"code 6", b"code 7"), 3, 0),
             "malformed-version": (sign(msg.replace(b"version 2.1.0", b"version 2.1")), 3, 0),
             "bad-code": (sign(msg.replace(b"code 6", b"code -1")), 3, 0),
             "unsafe-tag": (sign(msg.replace(b"tag v2.1.0", b"tag ../escape")), 3, 0),
             "missing-tag": (sign(msg.replace(b"tag v2.1.0\n", b"")), 3, 0),
             "bad-hash": (sign(msg.replace(DIGEST.encode(), b"z" * 64)), 3, 0),
             "bad-size": (sign(msg.replace(str(len(PAYLOAD)).encode(), b"0", 1)), 3, 0),
             "no-platform": (sign(msg.split(b"linux ")[0]), 4, 6),
             "oversized": (b"x" * 8200, 3, 0)}
    return cases


def profile_tests(work):
    (work / "village_option.h").write_text("#define NX_HAS_VILLAGE 1\n", encoding="utf-8")
    exe = build(work, "ci_profile", ["nx_profile"])
    folder = work / "profile"
    folder.mkdir()
    run(exe, "create", folder)
    path = folder / "profile.dat"
    original = path.read_bytes()
    assert original[:4] == b"PPRF" and len(original) == 116
    run(exe, "read", folder)
    run(exe, "readonly", folder)
    run(exe, "disabled", folder)
    assert path.read_bytes() == original
    path.rename(folder / "profile.dat.tmp")
    run(exe, "read", folder)
    assert path.read_bytes() == original and not (folder / "profile.dat.tmp").exists()
    newer = original[:4] + struct.pack("<I", 2) + original[8:]
    path.write_bytes(newer)
    run(exe, "newer", folder)
    assert path.read_bytes() == newer
    damaged = original[:-1] + bytes([original[-1] ^ 1])
    path.write_bytes(damaged)
    run(exe, "create", folder)
    assert (folder / "profile.dat.bad").read_bytes() == damaged
    run(exe, "read", folder)
    run(exe, "all-unlocks", folder)
    print("Profile: score/collection persistence, duplicate catches, unlocks, temporary recovery, corrupted CRC and read-only newer files passed")


def install_tests(work):
    exe = build(work, "ci_install", ["nx_sha256"])
    for name in ("confirm", "rollback", "failed"):
        folder = work / name
        folder.mkdir()
        image = folder / "synthetic.AppImage"
        original = b"fixture!AI\x02old"
        image.write_bytes(original)
        payload = folder / "new.dat"
        payload.write_bytes(b"new fixture")
        env = dict(os.environ, APPIMAGE=str(image), APPDIR=str(work), CI_PAYLOAD_SHA=hashlib.sha256(payload.read_bytes()).hexdigest())
        run(exe, name, payload, env=env)
        assert image.read_bytes() == (b"new fixture" if name == "confirm" else original)
        assert not any((folder / (image.name + suffix)).exists() for suffix in (".new", ".previous", ".update"))
    print("Install: stage, replace, confirm, failed swap and real rollback path passed")


def main():
    p = argparse.ArgumentParser(description=__doc__)
    group = p.add_mutually_exclusive_group()
    group.add_argument("--profile-only", action="store_true")
    group.add_argument("--io-only", action="store_true")
    args = p.parse_args()
    with tempfile.TemporaryDirectory(prefix="pinball-io-") as tmp:
        work = Path(tmp)
        if not args.io_only:
            profile_tests(work)
        if args.profile_only:
            return
        cases = signed_manifests(work)
        curl = shlex.split(capture("pkg-config", "--cflags", "--libs", "libcurl"))
        exe = build(work, "ci_io", ["nx_fetch", "nx_http", "nx_sha256", "nx_ed25519", "nx_update", "nx_update_install"],
                    flags=["-DROM_IMPORT"], libraries=curl)
        httpd = server({"/manifest-" + name: case[0] for name, case in cases.items()})
        try:
            download_tests(exe, work, httpd)
            for name, (_, status, code) in cases.items():
                folder = work / ("manifest-" + name)
                folder.mkdir()
                run(exe, "update", f"http://127.0.0.1:{httpd.server_port}/manifest-{name}", folder, status, code)
            print("Production update state: signed/unsigned/tampered, old/current/new, malformed fields, missing platform and oversized responses passed")
        finally:
            httpd.shutdown()
            httpd.server_close()
        tls_tests(exe, work)
        install_tests(work)


if __name__ == "__main__":
    main()
