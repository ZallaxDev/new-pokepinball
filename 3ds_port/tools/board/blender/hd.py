"""High-definition redraws of pixel art: the same colours and shapes, with
smooth outlines instead of the pixels' staircases.

redraw: Scale2x (EPX) twice, 4 times the source, averaged down to SCALE
times it (antialiased edges): steps along diagonals become slopes while
one-pixel lines, outlines and text keep every pixel (a smoothing by
majority would eat them). Needs numpy (Blender's Python has it).

redraw_soft is the earlier redraw by softened colour masks (smoother
curves, but thin lines break).
"""
import numpy as np

SUPER = 8
BLUR = 4      # box radius at SUPER scale, run twice
STRIP = 32    # source rows per pass
MARGIN = 3    # source rows of context around each strip


def _box(a, radius, axis):
    """Box blur along an axis (edges clamped), via cumulative sums."""
    pad = [(0, 0)] * a.ndim
    pad[axis] = (radius + 1, radius)
    p = np.pad(a, pad, mode='edge')
    c = np.cumsum(p, axis=axis, dtype=np.float32)
    n = a.shape[axis]
    hi = np.take(c, np.arange(2 * radius + 1, 2 * radius + 1 + n), axis=axis)
    lo = np.take(c, np.arange(0, n), axis=axis)
    return (hi - lo) / (2 * radius + 1)


def scale2x(rgb):
    """Scale2x (EPX): each pixel becomes four, a corner taking a neighbour's
    colour where two neighbours agree across it and the others don't."""
    p = np.pad(rgb, ((1, 1), (1, 1), (0, 0)), mode='edge')
    e = p[1:-1, 1:-1]
    b, h = p[:-2, 1:-1], p[2:, 1:-1]
    d, f = p[1:-1, :-2], p[1:-1, 2:]

    def same(x, y):
        return np.all(x == y, axis=2)[..., None]

    bd, bf, dh, hf = same(b, d), same(b, f), same(d, h), same(h, f)
    e0 = np.where(bd & ~bf & ~dh, d, e)
    e1 = np.where(bf & ~bd & ~hf, f, e)
    e2 = np.where(dh & ~bd & ~hf, d, e)
    e3 = np.where(hf & ~dh & ~bf, f, e)
    height, width, _ = rgb.shape
    out = np.empty((height * 2, width * 2, 3), rgb.dtype)
    out[0::2, 0::2], out[0::2, 1::2], out[1::2, 0::2], out[1::2, 1::2] = e0, e1, e2, e3
    return out


def redraw(rgb, scale=2):
    """rgb: (height, width, 3) uint8. Returns (height * scale, width * scale,
    3) uint8."""
    big = scale2x(scale2x(rgb))
    step = 4 // scale
    h, w, _ = rgb.shape
    image = big.astype(np.float32).reshape(h * scale, step, w * scale, step, 3).mean(axis=(1, 3))
    return np.clip(image + 0.5, 0, 255).astype(np.uint8)


def redraw_soft(rgb, scale=2):
    """rgb: (height, width, 3) uint8. Returns (height * scale, width * scale,
    3) uint8."""
    h, w, _ = rgb.shape
    keys = (rgb[..., 0].astype(np.int32) << 16) | (rgb[..., 1].astype(np.int32) << 8) | rgb[..., 2]
    palette, labels = np.unique(keys, return_inverse=True)
    labels = labels.reshape(h, w)
    colours = np.stack([(palette >> 16) & 255, (palette >> 8) & 255, palette & 255], axis=1).astype(np.float32)
    out = np.zeros((h * scale, w * scale, 3), np.float32)
    step = SUPER // scale
    for r0 in range(0, h, STRIP):
        r1 = min(h, r0 + STRIP)
        a0, a1 = max(0, r0 - MARGIN), min(h, r1 + MARGIN)
        sub = labels[a0:a1]
        present = np.unique(sub)
        best = None
        best_label = None
        for k in present:
            mask = (sub == k).astype(np.float32)
            big = np.repeat(np.repeat(mask, SUPER, axis=0), SUPER, axis=1)
            for _ in range(2):
                big = _box(big, BLUR, 0)
                big = _box(big, BLUR, 1)
            if best is None:
                best = big
                best_label = np.full(big.shape, k, np.int32)
            else:
                stronger = big > best
                best = np.where(stronger, big, best)
                best_label = np.where(stronger, k, best_label)
        top = (r0 - a0) * SUPER
        rows = (r1 - r0) * SUPER
        image = colours[best_label[top:top + rows]]
        # Down to the output scale: the mean of each step x step block.
        image = image.reshape(rows // step, step, w * scale, step, 3).mean(axis=(1, 3))
        out[r0 * scale:r1 * scale] = image
    return np.clip(out + 0.5, 0, 255).astype(np.uint8)
