#!/usr/bin/env python3
"""Makes update.txt, the file of a release by which the game finds out that
there is a newer version (include/nx_update.h says what is in it).

    update_manifest.py OUT/update.txt PACKAGE... [--key FILE]
    update_manifest.py --public FILE

The packages are known by their names (release.sh's). The version, its code
and the repository are product.mk's; the tests give others (--version, --code).

--key FILE is the private Ed25519 key that signs it, a PEM file; it has to be
the other half of product.mk's GAME_UPDATE_KEY (or --public-key, in the
tests), or no game would believe it. Without it the file is not signed: the
games that carry a key ignore it, and those without one only open the
release's page.

--public prints the public half of a private key, as GAME_UPDATE_KEY wants it.
The private one never goes in a repository.

Exit status: 0 made, 1 something is wrong.
"""
import argparse
import hashlib
import re
import subprocess
import sys
import tempfile
from pathlib import Path

PRODUCT = Path(__file__).resolve().parents[1] / 'product.mk'
MOST = 8192  # nx_update.c
SYSTEMS = (('windows', '-windows.zip'), ('linux', '-linux-x86_64.AppImage'),
           ('android', '-android.apk'), ('switch', '-import.nro'))


def product():
    text = PRODUCT.read_text(encoding='utf-8')
    return dict(re.findall(r'^([A-Z_]+) := (.*)$', text, re.M))


def openssl(*args, data=None):
    try:
        done = subprocess.run(['openssl', *args], input=data, capture_output=True)
    except FileNotFoundError:
        sys.exit('update_manifest: openssl is not installed')
    if done.returncode != 0:
        sys.exit(f'update_manifest: openssl {args[0]}: {done.stderr.decode(errors="replace").strip()}')
    return done.stdout


def public_half(key):
    """The key's 32 bytes, in hexadecimal: the end of its DER form."""
    der = openssl('pkey', '-in', key, '-pubout', '-outform', 'DER')
    if len(der) != 44 or der[:12].hex() != '302a300506032b6570032100':
        sys.exit(f'update_manifest: {key} is not an Ed25519 key')
    return der[12:].hex()


def sign(key, text):
    with tempfile.NamedTemporaryFile() as message:  # (it does not take a one-shot key's from a pipe)
        message.write(text)
        message.flush()
        signature = openssl('pkeyutl', '-sign', '-rawin', '-inkey', key, '-in', message.name)
    if len(signature) != 64:
        sys.exit('update_manifest: that is not an Ed25519 signature')
    return signature.hex()


def main():
    values = product()
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('out', nargs='?')
    parser.add_argument('packages', nargs='*')
    parser.add_argument('--key')
    parser.add_argument('--public', metavar='FILE')
    parser.add_argument('--public-key', default=values['GAME_UPDATE_KEY'])
    parser.add_argument('--version', default=values['GAME_VERSION'])
    parser.add_argument('--code', type=int, default=int(values['GAME_VERSION_CODE']))
    args = parser.parse_args()
    if args.public:
        print(public_half(args.public))
        return
    if not args.out or not args.packages:
        parser.error('OUT and the packages are needed')
    if not re.fullmatch(r'\d+\.\d+\.\d+', args.version) or args.code <= 0:
        sys.exit('update_manifest: the version is three numbers, its code one')

    lines = [f'{values["GAME_SLUG"]} update 1', f'version {args.version}', f'code {args.code}', f'tag v{args.version}']
    known = {}
    for package in map(Path, args.packages):
        system = next((s for s, end in SYSTEMS if package.name == values['GAME_SLUG'] + end), None)
        if system is None or system in known:
            sys.exit(f'update_manifest: {package.name}: not a package of a release, or twice')
        data = package.read_bytes()
        known[system] = f'{system} {len(data)} {hashlib.sha256(data).hexdigest()} {package.name}'
    lines += [known[s] for s, _ in SYSTEMS if s in known]
    text = ('\n'.join(lines) + '\n').encode()
    if args.key:
        if public_half(args.key) != args.public_key:
            sys.exit("update_manifest: the key is not the one the game carries (product.mk's GAME_UPDATE_KEY)")
        text += f'signature {sign(args.key, text)}\n'.encode()
    if len(text) >= MOST:
        sys.exit('update_manifest: too long for the game')
    Path(args.out).write_bytes(text)
    print(f'{args.out}: version {args.version} ({args.code}), {", ".join(known)}, '
          + ('signed' if args.key else 'NOT SIGNED'))


if __name__ == '__main__':
    main()
