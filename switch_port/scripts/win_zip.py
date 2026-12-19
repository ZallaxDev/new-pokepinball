#!/usr/bin/env python3
"""The Windows ZIP (windows.mk): the files given, in one folder of the ZIP.

  win_zip.py OUT.zip FOLDER FILE[=NAME]...

Every entry has the same date and permissions, so that the same files make the
same ZIP, byte for byte (the release's hashes depend on it).
"""
import os
import sys
import zipfile

DATE = (2026, 1, 1, 0, 0, 0)


def main():
    out, folder = sys.argv[1:3]
    with zipfile.ZipFile(out + '.tmp', 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for spec in sys.argv[3:]:
            path, _, name = spec.partition('=')
            entry = zipfile.ZipInfo(f'{folder}/{name or os.path.basename(path)}', DATE)
            entry.compress_type = zipfile.ZIP_DEFLATED
            entry.external_attr = 0o644 << 16
            with open(path, 'rb') as f:
                z.writestr(entry, f.read(), compresslevel=9)
    os.replace(out + '.tmp', out)


main()
