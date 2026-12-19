#!/usr/bin/env python3
"""A board's background layers as RGB images, from the repository's graphics.

Used only as a colour reference for the 3D table (zone colours of the
playfield, walls and ramps), never as a texture.
"""
import struct

ROWS, COLS = 64, 32


def palette(*paths):
    data = b''.join(open(p, 'rb').read() for p in paths)
    data = data[:512].ljust(512, b'\0')
    return struct.unpack('<256H', data)


def rgb(colour):
    return ((colour & 31) << 3 | (colour & 31) >> 2,
            ((colour >> 5) & 31) << 3 | ((colour >> 5) & 31) >> 2,
            ((colour >> 10) & 31) << 3 | ((colour >> 10) & 31) >> 2)


def compose(tilemap_path, tile_of, pal, rows=ROWS):
    """(width x height) list of rows of (r, g, b) or None for transparent.
    tile_of(row, col, tile) gives the tile's 32 bytes or None."""
    tilemap = struct.unpack(f'<{rows * COLS}H', open(tilemap_path, 'rb').read()[:rows * COLS * 2])
    image = [[None] * (COLS * 8) for _ in range(rows * 8)]
    for r in range(rows):
        for c in range(COLS):
            entry = tilemap[(r // 32) * 1024 + (r % 32) * 32 + c]
            data = tile_of(r, c, entry & 1023)
            if not data or len(data) < 32:
                continue
            bank = entry >> 12
            for y in range(8):
                for x in range(8):
                    xx = 7 - x if entry & 1024 else x
                    yy = 7 - y if entry & 2048 else y
                    index = (data[yy * 4 + xx // 2] >> (4 * (xx & 1))) & 15
                    if index:
                        image[r * 8 + y][c * 8 + x] = rgb(pal[bank * 16 + index])
    return image


def ruby_layers(root):
    """BG3 (playfield) and BG2 (ramps) of the Ruby board."""
    g = f'{root}/graphics/stage/ruby/'
    pal = palette(g + 'ruby_board.gbapal', f'{root}/graphics/stage/main/default_timer.gbapal')
    top = open(g + 'ruby_board_bgtop_tiles.4bpp', 'rb').read()
    bottom = open(g + 'ruby_board_bgbottom_tiles.4bpp', 'rb').read()
    extra = open(g + 'ruby_board_bg1_tiles.4bpp', 'rb').read()
    ramp = open(g + 'ruby_board_bgramp_tiles.4bpp', 'rb').read()

    # BG3 tiles below 704 are streamed: board row r's own graphics, column
    # tile % 32 (all_board_setup.c); the rest are the BG1 set's.
    def playfield(r, c, t):
        if t < 704:
            src = top if r < 32 else bottom
            base = ((r % 32) * 32 + t % 32) * 32
        else:
            src, base = extra, t * 32
        return src[base:base + 32]

    bg3 = compose(g + 'ruby_board_bg3_tilemap.bin', playfield, pal)
    bg2 = compose(g + 'ruby_board_ramp_tilemap.bin', lambda r, c, t: ramp[t * 32:t * 32 + 32], pal)
    return bg3, bg2, pal


def main_layers(root, name):
    """BG3 and BG2 of a main board (ruby, sapphire)."""
    g = f'{root}/graphics/stage/{name}/{name}_board'
    pal = palette(g + '.gbapal', f'{root}/graphics/stage/main/default_timer.gbapal')
    top = open(g + '_bgtop_tiles.4bpp', 'rb').read()
    bottom = open(g + '_bgbottom_tiles.4bpp', 'rb').read()
    extra = open(g + '_bg1_tiles.4bpp', 'rb').read()
    ramp = open(g + '_bgramp_tiles.4bpp', 'rb').read()

    def playfield(r, c, t):
        if t < 704:
            src = top if r < 32 else bottom
            base = ((r % 32) * 32 + t % 32) * 32
        else:
            src, base = extra, t * 32
        return src[base:base + 32]

    bg3 = compose(g + '_bg3_tilemap.bin', playfield, pal)
    ramp_map = g + ('_ramp_tilemap.bin' if name == 'ruby' else '_bgramp_tilemap.bin')
    bg2 = compose(ramp_map, lambda r, c, t: ramp[t * 32:t * 32 + 32], pal)
    return bg3, bg2


def bonus_layers(root, name, bg3_map, bg2_map, pal_file, tiles_file, rows=32):
    """A bonus board's floor art: BG3 with BG2 over it, all from the board's
    own tiles (character block 2)."""
    g = f'{root}/graphics/stage/{name}/'
    pal = palette(g + pal_file)
    tiles = open(g + tiles_file, 'rb').read()

    def tile_of(r, c, t):
        return tiles[t * 32:t * 32 + 32]

    bg3 = compose(g + bg3_map, tile_of, pal, rows)
    bg2 = compose(g + bg2_map, tile_of, pal, rows)
    floor = [[b if b is not None else a for a, b in zip(r3, r2)] for r3, r2 in zip(bg3, bg2)]
    return floor


def main_bg1(root, name):
    """BG1 of a main board: the layer over the playfield and the ramps
    (tops of guides and walls the ball passes under the ramps beside)."""
    g = f'{root}/graphics/stage/{name}/{name}_board'
    pal = palette(g + '.gbapal', f'{root}/graphics/stage/main/default_timer.gbapal')
    tiles = open(g + '_bg1_tiles.4bpp', 'rb').read()
    return compose(g + '_bg1_tilemap.bin', lambda r, c, t: tiles[t * 32:t * 32 + 32], pal)
