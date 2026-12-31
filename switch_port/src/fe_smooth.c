/*
 * Edge-smoothing upscale for the original's pixel art (fe_smooth.h).
 *
 * The art is palettised: each pixel is one of a few exact colours (or
 * clear). For a new pixel, the 4 x 4 original pixels around it are
 * weighted with a cubic B-spline (smooth, never negative) and the weights
 * are summed per colour; the colour with the most wins. That is each
 * colour region's indicator interpolated smoothly and cut at one half:
 * stairs become slopes and curves, corners round off by about a pixel, a
 * one-pixel line stays one pixel wide (its middle weighs 2/3). The result
 * is palette indices: a quarter of the memory of colours, filtered by the
 * shader that draws it (fe_indexed.frag).
 */
#include <stdlib.h>
#include <string.h>

#include "fe_smooth.h"

static float BSpline(float t)
{
    t = t < 0 ? -t : t;
    if (t < 1)
        return (4 - 6 * t * t + 3 * t * t * t) / 6;
    if (t < 2)
        return (2 - t) * (2 - t) * (2 - t) / 6;
    return 0;
}

/* The picture as indices into its palette (0 clear): how many colours, or 0
 * when they are more than 256. */
static int Indices(const uint8_t *rgba, int pixels, uint8_t *out, uint32_t palette[256])
{
    int n = 1;

    palette[0] = 0; /* clear */
    for (int i = 0; i < pixels; i++)
    {
        uint32_t c;
        int k;
        memcpy(&c, rgba + i * 4, 4);
        if ((c >> 24) == 0)
            c = 0;
        for (k = 0; k < n && palette[k] != c; k++)
            ;
        if (k == n)
        {
            if (n == 256)
                return 0;
            palette[n++] = c;
        }
        out[i] = (uint8_t)k;
    }
    return n;
}

uint8_t *FeSmooth_Enlarge(const uint8_t *rgba, int w, int h, int factor, uint32_t palette[256], int *count)
{
    int W = w * factor, H = h * factor;
    uint8_t *src = malloc((size_t)w * h), *dst = malloc((size_t)W * H);
    int n = src != NULL && dst != NULL ? Indices(rgba, w * h, src, palette) : 0;

    if (n == 0)
    {
        free(src), free(dst);
        return NULL;
    }
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
            dst[(size_t)y * W + x] = src[y / factor * w + x / factor];
    free(src);
    *count = n;
    return dst;
}

uint8_t *FeSmooth_Upscale(const uint8_t *rgba, int w, int h, int factor, bool wrap, uint32_t palette[256], int *count)
{
    int W = w * factor, H = h * factor, n;
    uint8_t *src = malloc((size_t)w * h), *dst = malloc((size_t)W * H);
    float (*weights)[4] = malloc(sizeof(float[4]) * factor);
    int *first = malloc(sizeof(int) * factor);

    if (src == NULL || dst == NULL || weights == NULL || first == NULL)
        goto fail;
    n = Indices(rgba, w * h, src, palette);
    if (n == 0)
        goto fail;
    /* Per sub-pixel position: the first of the 4 taps and their weights. */
    for (int s = 0; s < factor; s++)
    {
        float c = (s + 0.5f) / factor - 0.5f; /* offset from the source pixel's centre */
        int f = c < 0 ? -2 : -1;
        float sum = 0;
        first[s] = f;
        for (int k = 0; k < 4; k++)
            sum += weights[s][k] = BSpline(c - (f + k));
        for (int k = 0; k < 4; k++)
            weights[s][k] /= sum;
    }
    for (int y = 0; y < h; y++)
        for (int sy = 0; sy < factor; sy++)
            for (int x = 0; x < w; x++)
                for (int sx = 0; sx < factor; sx++)
                {
                    uint8_t index[16];
                    float weight[16];
                    int m = 0, best = 0;
                    for (int j = 0; j < 4; j++)
                    {
                        int yy = y + first[sy] + j;
                        if (wrap)
                            yy = (yy % h + h) % h;
                        for (int i = 0; i < 4; i++)
                        {
                            int xx = x + first[sx] + i, k;
                            uint8_t c;
                            float wgt = weights[sy][j] * weights[sx][i];
                            if (wrap)
                                xx = (xx % w + w) % w;
                            c = xx < 0 || yy < 0 || xx >= w || yy >= h ? 0 : src[yy * w + xx];
                            for (k = 0; k < m && index[k] != c; k++)
                                ;
                            if (k == m)
                                index[m] = c, weight[m++] = 0;
                            weight[k] += wgt;
                        }
                    }
                    for (int k = 1; k < m; k++)
                        if (weight[k] > weight[best])
                            best = k;
                    dst[(size_t)(y * factor + sy) * W + x * factor + sx] = index[best];
                }
    free(src), free(weights), free(first);
    *count = n;
    return dst;
fail:
    free(src), free(dst), free(weights), free(first);
    return NULL;
}
