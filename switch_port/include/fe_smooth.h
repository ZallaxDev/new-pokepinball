#ifndef FE_SMOOTH_H
#define FE_SMOOTH_H
/*
 * Pixel art made larger with its edges smoothed (fe_smooth.c), for the
 * frontend to show the original's pictures without blocky stairs: each
 * colour's region is interpolated smoothly and every new pixel takes the
 * colour whose region weighs most there, so outlines become curves and
 * one-pixel lines keep their width. Then drawn filtered. Run at build time
 * by tools/intro_pack (intro.pack), at the import of a ROM for the same
 * pictures, and by the Pokédex and the board's menu for their portraits.
 */
#include <stdbool.h>
#include <stdint.h>

/* rgba (w x h, alpha 0 = transparent) made factor times larger, as palette
 * indices: a new buffer of (w * factor) x (h * factor) indices, palette[]
 * filled (index 0 is clear, 0x00000000) and *count set; NULL when out of
 * memory or the picture has more than 256 colours. wrap: the picture
 * repeats (a background map), else it is clear past its edges. */
uint8_t *FeSmooth_Upscale(const uint8_t *rgba, int w, int h, int factor, bool wrap, uint32_t palette[256], int *count);

/* The same with nothing smoothed: every pixel a square of factor x factor. */
uint8_t *FeSmooth_Enlarge(const uint8_t *rgba, int w, int h, int factor, uint32_t palette[256], int *count);

#endif
