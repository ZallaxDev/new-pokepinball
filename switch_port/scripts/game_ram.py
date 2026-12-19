#!/usr/bin/env python3
"""The game's own memory, for an import to put back after playing (ROM_DATA=
import, bridge/nx_rom_record.c): a table of every writable section of its
objects.

  game_ram.py OBJCOPY BUILD OUT_DIR TABLE.s OBJECT.o...

Each object of BUILD is copied to OUT_DIR, under the same name, with a symbol at the start of each of its
writable sections (the linker keeps no other trace of where a file's went);
TABLE.s lists them with their sizes.
"""
import os
import re
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from rom_split import Coff, read_object  # noqa: E402


def main():
    objcopy, build, folder, table = sys.argv[1:5]
    entries, coff = [], False
    for path in sys.argv[5:]:
        name = os.path.relpath(path, build)
        out, add = os.path.join(folder, name), []
        found = read_object(path)
        coff = coff or isinstance(found, Coff)
        for s in found.sections:
            if s['flags'] & 3 != 3 or s['flags'] & 0x400 or not s['size'] or s['name'].startswith('.data.rel.ro'):
                continue  # only SHF_WRITE | SHF_ALLOC, not thread-local
            symbol = '__game_ram_' + re.sub(r'\W', '_', name[:-2] + s['name'])
            add += ['--add-symbol', f'{symbol}={s["name"]}:0,global']
            entries.append((symbol, s['size']))
        # Always written anew: the Makefile goes by their dates.
        os.makedirs(os.path.dirname(out), exist_ok=True)
        subprocess.run([objcopy, *add, path, out], check=True)
    if len({e[0] for e in entries}) != len(entries):
        sys.exit('game_ram.py: two sections of an object share a name (is it built with -fdata-sections?)')
    with open(table, 'w') as f:
        f.write('\t.section .data.rel.ro, "aw"\n\t.balign 8\n\t.global gRomGameRam\ngRomGameRam:\n')
        for symbol, size in entries:
            f.write(f'\t.8byte {symbol}, {size:#x}\n')
        f.write(f'\t.global gRomGameRamCount\ngRomGameRamCount:\n\t.8byte {len(entries)}\n')
        if not coff:
            f.write('\t.section .note.GNU-stack, "", %progbits\n')


main()
