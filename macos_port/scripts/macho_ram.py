#!/usr/bin/env python3
"""gRomGameRam (bridge/nx_rom_record.c) for Apple's linker (PLATFORM=mac):
the game's memory, which an import puts back after playing.

  macho_ram.py OUT.c

Elsewhere scripts/game_ram.py marks each writable section of the game's objects.
Here the compile puts the game's variables in sections of their own
(macho_wrap.py --ram; ram_bss.o by gen_ram_symbols64.py), and the linker gives
each one's bounds (section$start$..., section$end$...; an empty one where the
section does not exist). Their size is a difference of two addresses that only
the linker knows, so a constructor fills the table, before main.
"""
import sys

SEGMENT = '__DATA'
SECTIONS = ['__game_data', '__game_bss', '__game_ram']


def table():
    out = ['/* Made by macos_port/scripts/macho_ram.py. */\n', '#include <stdint.h>\n\n']
    for i, name in enumerate(SECTIONS):
        for bound, var in (('start', f'start{i}'), ('end', f'end{i}')):
            out.append(f'extern unsigned char {var}[] __asm("section${bound}${SEGMENT}${name}");\n')
    out.append(f'\nstruct\n{{\n    unsigned char *start;\n    uint64_t size;\n}} gRomGameRam[{len(SECTIONS)}];\n')
    out.append(f'uint64_t gRomGameRamCount = {len(SECTIONS)};\n\n')
    out.append('__attribute__((constructor)) static void NxRamTable(void)\n{\n')
    for i, _ in enumerate(SECTIONS):
        out.append(f'    gRomGameRam[{i}].start = start{i};\n')
        out.append(f'    gRomGameRam[{i}].size = (uint64_t)((uintptr_t)end{i} - (uintptr_t)start{i});\n')
    out.append('}\n')
    return ''.join(out)


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    with open(sys.argv[1], 'w', newline='\n') as f:
        f.write(table())


if __name__ == '__main__':
    main()
