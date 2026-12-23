#!/usr/bin/env python3
"""For audit_rom.sh: what the import makes from the ROM must not be in the
build already.

  audit_ours.py EXECUTABLE SHEET game.pack OUT_DIR     (SHEET: models.pack's table/sheet, unpacked)

The models' sheets are linked with only what is ours in them; the import
paints the game's drawing on them (game.pack's cabinet_N) and puts four of its
sprites in the room left for them (ruby_sprites). Checks that the sheets in
the Linux executable are not painted yet and that room is blank, and leaves
in OUT_DIR what is made from the ROM, for audit to look for it too.
"""
import os
import struct
import subprocess
import sys

import numpy as np

TABLES = ['Ruby', 'Sapphire', 'Dusclops', 'Kecleon', 'Kyogre', 'Groudon', 'Rayquaza', 'Spheal']
PAINTED = 2000  # pixels: what is counted has more than these of the game's
# A bonus board's second sheet has its Pokémon in the backglass's dots (led.py),
# counted apart: a floor beside it would hide that it is already there.
PANEL = (slice(900, 964), slice(0, 106))
# Kecleon's is a small sprite, a dot a pixel: 508 of them.
PANEL_PAINTED = {'Kecleon': 400}
# The second sheets with nothing else of the game's.
ONLY_PANEL = ('Dusclops', 'Kecleon')


def symbols(path):
    sections = {}
    for line in subprocess.run(['readelf', '-SW', path], capture_output=True, text=True, check=True).stdout.splitlines():
        f = line.replace('[ ', '[').split()
        if len(f) > 5 and f[0].startswith('[') and f[0][1:-1].isdigit() and f[1].startswith('.'):
            sections[int(f[0][1:-1])] = (int(f[3], 16), int(f[4], 16))
    found = {}
    for line in subprocess.run(['readelf', '-sW', path], capture_output=True, text=True, check=True).stdout.splitlines():
        f = line.split()
        if len(f) == 8 and f[3] == 'OBJECT' and f[6].isdigit() and int(f[6]) in sections:
            address, at = sections[int(f[6])]
            found[f[7]] = (int(f[1], 16) - address + at, int(f[2], 0))
    return found


def pictures(pack):
    """A menu_pack.py file without its headers: the pictures' names are the port's."""
    if bytes(pack[:4]) != b'FMP1':
        sys.exit('audit_ours.py: boards.pack is not a pack of pictures')
    parts, at = [], 8
    for _ in range(int(pack[4:8].view('<u4')[0])):
        w, h, _, _, levels = struct.unpack_from('<5i', pack, at + 32)
        size = sum(max(w >> i, 1) * max(h >> i, 1) * 4 for i in range(levels))
        parts.append(pack[at + 52:at + 52 + size])
        at += 52 + size
    if at != pack.size:
        sys.exit('audit_ours.py: boards.pack is not read whole')
    return np.concatenate(parts)


def main():
    path, models_sheet, pack_path, out = sys.argv[1:]
    exe, pack = open(path, 'rb').read(), open(pack_path, 'rb').read()
    if pack[:8] != b'PINBALLR':
        sys.exit('audit_ours.py: not a game.pack')
    entries = {}
    for i in range(struct.unpack_from('<I', pack, 16)[0]):
        name, at, size = struct.unpack_from('<24sQQ', pack, 32 + i * 48)
        entries[name.rstrip(b'\0').decode()] = np.frombuffer(pack, np.uint8, size, at)
    found = symbols(path)
    bad = []

    def linked(name, kind):
        at, size = found[name]
        return np.frombuffer(exe, kind, size // np.dtype(kind).itemsize, at)

    os.makedirs(out, exist_ok=True)
    # (After the pictures' names, which are the port's.) The game records them only
    # with the models.pack that models.lock pins: without it they are not made.
    made = ['tables', 'flippers', 'dex', 'ruby_sprites']
    if 'intro.pack' in entries and 'boards.pack' in entries:
        intro = entries['intro.pack']
        entries['intro.pack'] = intro[16 + 28 * int(intro[12:16].view('<u4')[0]):]
        entries['boards.pack'] = pictures(entries['boards.pack'])
        made += ['intro.pack', 'boards.pack']
        if 'room.pack' in entries: # (a moment of the Ruby board: VRAM and the board's rows)
            made += ['room.pack']
    else:
        print('NOT CHECKED the intro\'s and the boards\' pictures: the import did not make them '
              '(it does only with the models.pack models.lock pins)')
    for name in made:
        entries[name].tofile(os.path.join(out, name))
    for i, table in enumerate(TABLES):
        made = entries[f'cabinet_{i}'].view('<u2')
        ours = np.concatenate([linked(f'k{table}ModelTopTexture', '<u2'), linked(f'k{table}ModelRampTopTexture', '<u2')])
        first = linked(f'k{table}ModelTopTexture', '<u2').size
        if made.size != ours.size:
            sys.exit(f'audit_ours.py: {table}: this game.pack is not of this build')
        for sheet, part in (('top', slice(0, first)), ('second', slice(first, None))):
            left = (made[part] != ours[part]).reshape(-1, 512)
            counts = []
            if sheet == 'second' and i > 1:  # (a main board's backglass is all ours)
                counts.append(('backglass', int(left[PANEL].sum()), PANEL_PAINTED.get(table, PAINTED)))
                left = left.copy()
                left[PANEL] = False
            if sheet == 'top' or table not in ONLY_PANEL:
                counts.append((f'{sheet} sheet', int(left.sum()), PAINTED))
            for what, painted, least in counts:
                if painted < least:
                    bad.append(f'{table}\'s {what} is linked with the game\'s art on it ({painted} pixels left to paint)')
        ours.tofile(os.path.join(out, f'ours_{i}'))
        np.where(made != ours, made, 0).astype('<u2').tofile(os.path.join(out, f'cabinet_{i}'))
    badge = np.fromfile(models_sheet, '<u2').reshape(-1, 1024)[704:768, 384:448]
    effects = linked('kRubyMonFx', '<u4').reshape(-1, 160)[320:]
    if badge.any() or effects.any():
        bad.append(f'the models\' sheet or ruby_models.h has sprites of the game\'s ({np.count_nonzero(badge)} and {np.count_nonzero(effects)} pixels)')
    for line in bad:
        print('GAME DATA ' + line)
    if not bad:
        print('clean     the models\' sheets have only what is ours')
    sys.exit(bool(bad))


main()
