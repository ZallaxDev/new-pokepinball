"""The backglass as a dot-matrix LED panel, like the machine's score display.

The panel is the 200 x 120 texels at rows 900-1020, columns 0-200 of a sheet.
It shows 106 x 64 round dots, centred, a dot every 1.875 texels both ways:
their colours are the first 106 x 64 texels of that rectangle, and table.frag draws them as display.frag does the score display's
pixels. The picture is made at that size: a background, a bonus board's
Pokémon (the game's art), the port's logo over both. In the public build
switch_port/src/nx_rom_cabinets.c puts the Pokémon in on the device from the
player's ROM, under the logo exported with its alpha (kNAMEModelBackglassLogo),
so `sprite` and `compose` must stay the same as its Sprite, integer for integer.
"""
from pathlib import Path

import numpy as np

W, H = 106, 64            # dots
PITCH = 120 / H           # texels a dot, both ways
LEFT = (200 - W * PITCH) / 2


def centres():
    """The dots' centres in the panel's texels: x, y (H x W each)."""
    j, i = np.mgrid[:H, :W]
    return LEFT + (i + .5) * PITCH, (j + .5) * PITCH


def store(atlas, dots):
    # The texels past the dots are never seen; not black, which on the public
    # sheet means drawn from the ROM.
    atlas[900:1020, :200] = (0, 4, 0)
    atlas[900:900 + H, :W] = dots


def compose(background, logo, under=None):
    """The dots: background (H x W x 3, float), where under = (colours, mask)
    is set its colours instead, and the logo (premultiplied RGB, alpha;
    8 bits) over them."""
    b = np.rint(background).clip(0, 255).astype(np.int64)
    if under is not None:
        colours, mask = under
        b[mask] = colours[mask]
    rgb, alpha = logo
    return np.minimum(rgb + (b * (255 - alpha[..., None]) + 127) // 255, 255).astype(np.uint8)


def sprite(colours, mask, scale):
    """A sprite's colours where mask, scale dots a pixel, placed on the panel:
    on its bottom and right edges if its last row is not clear (cut there:
    the portraits, which fill the panel's height), else centred on
    (SPRITE_X, SPRITE_Y)."""
    h, w = mask.shape
    hh, ww = h * scale, w * scale
    cut = mask[-1].any()
    top, left = (H - hh, W - ww) if cut else (SPRITE_Y - hh // 2, SPRITE_X - ww // 2)
    out = np.zeros((H, W, 3), np.int64), np.zeros((H, W), bool)
    out[0][top:top + hh, left:left + ww] = colours.repeat(scale, axis=0).repeat(scale, axis=1)
    out[1][top:top + hh, left:left + ww] = mask.repeat(scale, axis=0).repeat(scale, axis=1)
    return out


# A whole sprite's centre (Kecleon's, in its ring), in dots.
SPRITE_X, SPRITE_Y = 80, 31


def _image(path):
    """A PNG as float RGBA rows from the top, through Blender (its Python has no
    PIL): no colour conversion, no scaling."""
    import bpy
    image = bpy.data.images.load(str(path))
    image.colorspace_settings.name = 'Non-Color'
    w, h = image.size
    pixels = np.array(image.pixels[:], dtype=np.float32).reshape(h, w, 4)[::-1]
    bpy.data.images.remove(image)
    return pixels


_LOGO = Path(__file__).resolve().parents[4] / 'switch_port/art/menu/logo'
# Ball and swoosh, PINBALL, NEW, Poké: the logo without its smallest line,
# which no panel of 106 x 64 dots can show.
LAYERS = (0, 3, 4, 6)
_LOGO_RGBA = []


def _logo():
    if not _LOGO_RGBA:
        rgba = None
        for n in LAYERS:  # (layer 0 at the back)
            layer = _image(_LOGO / f'{n}.png')
            if rgba is None:
                rgba = np.zeros_like(layer)
            a = layer[..., 3:]
            rgba[..., :3] = layer[..., :3] * a + rgba[..., :3] * (1 - a)
            rgba[..., 3:] = a + rgba[..., 3:] * (1 - a)
        ys, xs = np.nonzero(rgba[..., 3] > 0.02)
        _LOGO_RGBA.append(rgba[ys.min():ys.max() + 1, xs.min():xs.max() + 1])
    return _LOGO_RGBA[0]


def logo(left, top, width, height):
    """The port's logo fitted in the box of dots and centred in it, each dot
    the mean of the logo's pixels it covers: premultiplied RGB and alpha,
    8 bits, H x W."""
    rgba = _logo()
    scale = min(width / rgba.shape[1], height / rgba.shape[0])
    w, h = round(rgba.shape[1] * scale), round(rgba.shape[0] * scale)
    x0, y0 = left + (width - w) // 2, top + (height - h) // 2
    rows = np.linspace(0, rgba.shape[0], h + 1).round().astype(int)
    cols = np.linspace(0, rgba.shape[1], w + 1).round().astype(int)
    premul = np.concatenate((rgba[..., :3] * rgba[..., 3:], rgba[..., 3:]), axis=2)
    sums = np.add.reduceat(np.add.reduceat(premul, rows[:-1], axis=0), cols[:-1], axis=1)
    mean = sums / np.outer(np.diff(rows), np.diff(cols))[..., None]
    out = np.zeros((H, W, 4))
    out[y0:y0 + h, x0:x0 + w] = mean
    out = np.rint(out * 255).astype(np.int64)
    return out[..., :3], out[..., 3]
