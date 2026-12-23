/*
 * GBA graphics decoded on the CPU into RGBA8888 for the 3D table's textures:
 * the board's playfield layer whole (its 64 tile rows, streamed or not), the
 * GBA screen's overlay (the HUD layer and the screen-space sprites) and the
 * actors' sprites. The 3DS port does this on its GPU (3ds_gba_gpu.c); here the
 * CPU has the time, and the result is the same pixels for any GPU.
 */
#include <stdlib.h>
#include <string.h>

#include "nx_table.h"

#define OBJ_TILES 0x10000
#define VRAM_END 0x18000

static inline uint32_t Rgba(uint16_t bgr555)
{
    uint32_t r = bgr555 & 31, g = (bgr555 >> 5) & 31, b = (bgr555 >> 10) & 31;

    r = (r << 3) | (r >> 2);
    g = (g << 3) | (g >> 2);
    b = (b << 3) | (b >> 2);
    return r | g << 8 | b << 16 | 0xFF000000u;
}

/* Byte offset in a text background's map of tile (x, y), by screen size. */
static unsigned TextMapOffset(unsigned x, unsigned y, unsigned size)
{
    unsigned block;

    switch (size)
    {
    case 1: block = (x / 32) & 1; break;
    case 2: block = (y / 32) & 1; break;
    case 3: block = ((x / 32) & 1) + ((y / 32) & 1) * 2; break;
    default: block = 0; break;
    }
    return block * 0x800 + (y % 32) * 64 + (x % 32) * 2;
}

static inline uint16_t Read16(const uint8_t *vram, unsigned offset)
{
    return vram[offset] | vram[offset + 1] << 8;
}

/* One pixel's colour index in a tile (4 or 8 bits per pixel). */
static inline unsigned TilePixel(const uint8_t *tile, unsigned x, unsigned y, bool color256)
{
    if (color256)
        return tile[y * 8 + x];
    return (tile[y * 4 + x / 2] >> ((x & 1) * 4)) & 15;
}

void NxGba_DecodeBoardLayer(const NxBoardFrame *frame, unsigned bg, unsigned rows, uint32_t *out)
{
    uint16_t control = frame->bgControl[bg & 3];
    unsigned size = control >> 14, map = ((control >> 8) & 31) * 0x800, chars = ((control >> 2) & 3) * 0x4000;
    bool color256 = (control & 128) != 0;
    /* The playfield is opaque: its empty pixels show the backdrop. */
    uint32_t clear = bg == 3 ? Rgba(frame->palette[0]) : 0;

    for (unsigned ty = 0; ty < rows; ty++)
        for (unsigned tx = 0; tx < 32; tx++)
        {
            unsigned entry = Read16(frame->vram, map + TextMapOffset(tx, ty, size));
            unsigned tile = entry & 1023, bank = color256 ? 0 : entry >> 12;
            bool hflip = entry & 0x400, vflip = entry & 0x800;
            const uint8_t *data = NULL;
            uint32_t *dst = out + ty * 8 * 256 + tx * 8;

            /* Streamed board tiles: the row's own graphics, from the board's
             * buffers unless the row is in VRAM right now (live lights). */
            if (bg == 3 && tile < frame->streamedTiles && ty < 64 && frame->rowTiles[ty] != NULL)
                data = frame->rowTiles[ty] + (tile % 32) * 32;
            else
            {
                unsigned address = chars + tile * (color256 ? 64 : 32);
                if (address < OBJ_TILES)
                    data = frame->vram + address;
            }
            for (unsigned y = 0; y < 8; y++)
                for (unsigned x = 0; x < 8; x++)
                {
                    unsigned index = data ? TilePixel(data, hflip ? 7 - x : x, vflip ? 7 - y : y, color256) : 0;
                    dst[y * 256 + x] = index ? Rgba(frame->palette[bank * 16 + index]) : clear;
                }
        }
}

unsigned NxGba_BoardIndex(const NxBoardFrame *frame, bool plain, unsigned x, unsigned y)
{
    uint16_t control = frame->bgControl[3];
    unsigned size = control >> 14, map = ((control >> 8) & 31) * 0x800, chars = ((control >> 2) & 3) * 0x4000;
    bool color256 = (control & 128) != 0;
    unsigned tx = (x / 8) & 31, ty = (y / 8) & 63;
    unsigned entry = Read16(frame->vram, map + TextMapOffset(tx, ty, size));
    unsigned tile = entry & 1023, bank = color256 ? 0 : entry >> 12, index;
    const uint8_t *rows = plain ? frame->plainRows[ty] : frame->rowTiles[ty];
    const uint8_t *data = NULL;

    /* As NxGba_DecodeBoardLayer reads BG3; plain: the board's own rows. */
    if (tile < frame->streamedTiles && rows != NULL)
        data = rows + (tile % 32) * 32;
    else if (chars + tile * (color256 ? 64 : 32) < OBJ_TILES)
        data = frame->vram + chars + tile * (color256 ? 64 : 32);
    if (data == NULL)
        return 0;
    index = TilePixel(data, entry & 0x400 ? 7 - x % 8 : x % 8, entry & 0x800 ? 7 - y % 8 : y % 8, color256);
    return index ? bank * 16 + index : 0;
}

static const uint8_t sObjSizes[3][4][2] = {
    {{8, 8}, {16, 16}, {32, 32}, {64, 64}},
    {{16, 8}, {32, 8}, {32, 16}, {64, 32}},
    {{8, 16}, {8, 32}, {16, 32}, {32, 64}},
};

/* One sprite into out at (left, top); depth (optional) holds the priority
 * already drawn per pixel, and a pixel is drawn only where the sprite's
 * priority is at least as high (number at most as large). */
static void DrawSprite(const uint8_t *vram, const uint16_t *objPalette, bool mapping1d, const NxTableSprite *sprite,
                       const int16_t (*affine)[4], int left, int top, uint32_t *out, uint8_t *depth, int width,
                       int height, int stride)
{
    uint16_t a0 = sprite->attr0, a1 = sprite->attr1, a2 = sprite->attr2;
    unsigned shape = a0 >> 14, sizeIndex = a1 >> 14;
    bool isAffine = a0 & 0x100, color256 = a0 & 0x2000;
    unsigned priority = (a2 >> 10) & 3;

    if (shape == 3 || (!isAffine && (a0 & 0x200)) || ((a0 >> 10) & 3) == 2)
        return;
    int w = sObjSizes[shape][sizeIndex][0], h = sObjSizes[shape][sizeIndex][1];
    int boxW = w, boxH = h;
    int pa = 256, pb = 0, pc = 0, pd = 256;
    if (isAffine)
    {
        const int16_t *m = affine[(a1 >> 9) & 31];
        pa = m[0], pb = m[1], pc = m[2], pd = m[3];
        if (a0 & 0x200)
            boxW *= 2, boxH *= 2;
    }
    unsigned base = a2 & 1023;
    unsigned rowTiles = mapping1d ? (unsigned)(w / 8) * (color256 ? 2 : 1) : 32;
    for (int dy = 0; dy < boxH; dy++)
    {
        int oy = top + dy;
        if (oy < 0 || oy >= height)
            continue;
        for (int dx = 0; dx < boxW; dx++)
        {
            int ox = left + dx, tx, ty;
            if (ox < 0 || ox >= width)
                continue;
            if (isAffine)
            {
                int cx = dx - boxW / 2, cy = dy - boxH / 2;
                tx = ((pa * cx + pb * cy) >> 8) + w / 2;
                ty = ((pc * cx + pd * cy) >> 8) + h / 2;
                if (tx < 0 || tx >= w || ty < 0 || ty >= h)
                    continue;
            }
            else
            {
                tx = (a1 & 0x1000) ? w - 1 - dx : dx;
                ty = (a1 & 0x2000) ? h - 1 - dy : dy;
            }
            unsigned tile = base + (ty / 8) * rowTiles + (tx / 8) * (color256 ? 2 : 1);
            unsigned address = OBJ_TILES + (tile & 1023) * 32;
            if (address + (color256 ? 64 : 32) > VRAM_END)
                continue;
            unsigned index = TilePixel(vram + address, tx & 7, ty & 7, color256);
            if (index == 0)
                continue;
            int at = oy * stride + ox;
            if (depth != NULL)
            {
                if (priority > depth[at])
                    continue;
                depth[at] = priority;
            }
            out[at] = Rgba(objPalette[color256 ? index : (a2 >> 12) * 16 + index]);
        }
    }
}

void NxGba_DecodeLens(const NxBoardFrame *frame, unsigned top, unsigned rows, uint32_t *out)
{
    uint16_t control = frame->bgControl[1];
    unsigned size = control >> 14, map = ((control >> 8) & 31) * 0x800, chars = ((control >> 2) & 3) * 0x4000;
    unsigned mapW = size & 1 ? 512 : 256, mapH = size & 2 ? 512 : 256;
    bool color256 = (control & 128) != 0;
    uint32_t alpha = (uint32_t)((frame->lensAlpha * 255 + 8) / 16) << 24;
    uint32_t *picture = out + top * 240;

    if (rows < 160 || top > rows - 160)
        return;
    memset(picture, 0, 240 * 160 * sizeof(uint32_t));
    for (unsigned y = 0; y < 160; y++)
        for (unsigned x = 0; x < 240; x++)
        {
            unsigned mx = (x + frame->lensScroll[0]) & (mapW - 1), my = (y + frame->lensScroll[1]) & (mapH - 1);
            unsigned entry = Read16(frame->vram, map + TextMapOffset(mx / 8, my / 8, size));
            unsigned tile = entry & 1023, px = mx & 7, py = my & 7;
            unsigned address = chars + tile * (color256 ? 64 : 32);
            if (address >= OBJ_TILES)
                continue;
            if (entry & 0x400)
                px = 7 - px;
            if (entry & 0x800)
                py = 7 - py;
            unsigned index = TilePixel(frame->vram + address, px, py, color256);
            if (index != 0)
                picture[y * 240 + x] = (Rgba(frame->palette[(color256 ? 0 : (entry >> 12) * 16) + index]) & 0xFFFFFF) | alpha;
        }
    /* Only the scan lines run on (two lines in three): the colour of the
     * first column of the first or last three lines, in step with them. */
    for (unsigned r = 0; r < rows; r++)
    {
        if (r >= top && r < top + 160)
            continue;
        unsigned from = r < top ? (3 - (top - r) % 3) % 3 : 157 + (r - top - 157) % 3;
        uint32_t line = picture[from * 240];
        for (unsigned x = 0; x < 240; x++)
            out[r * 240 + x] = line;
    }
}

void NxGba_DrawSprites(const uint8_t *vram, const uint16_t *objPalette, bool mapping1d, const NxTableSprite *sprites,
                       unsigned count, const int16_t (*affine)[4], int originX, int originY, uint32_t *out,
                       int width, int height, int stride)
{
    /* Lower priorities first, and within one the earlier sprites on top. */
    for (int priority = 3; priority >= 0; priority--)
        for (int i = (int)count - 1; i >= 0; i--)
            if ((int)((sprites[i].attr2 >> 10) & 3) == priority)
                DrawSprite(vram, objPalette, mapping1d, &sprites[i], affine, sprites[i].x - originX,
                           sprites[i].y - originY, out, NULL, width, height, stride);
}

void NxGba_DecodeOverlay(const NxBoardFrame *frame, unsigned parts, uint32_t *out)
{
    static uint8_t depth[240 * 160];
    uint16_t control = frame->bgControl[0];
    unsigned size = control >> 14, map = ((control >> 8) & 31) * 0x800, chars = ((control >> 2) & 3) * 0x4000;
    unsigned mapW = size & 1 ? 512 : 256, mapH = size & 2 ? 512 : 256;
    bool color256 = (control & 128) != 0;
    unsigned bgPriority = control & 3;
    int16_t affine[32][4];

    memset(out, 0, 240 * 160 * sizeof(uint32_t));
    memset(depth, 4, sizeof(depth));
    if ((frame->dispControl & 0x100) && (parts & NX_OVERLAY_BG0))
        for (unsigned y = 0; y < 160; y++)
            for (unsigned x = 0; x < 240; x++)
            {
                unsigned mx = (x + frame->bg0Scroll[y][0]) & (mapW - 1), my = (y + frame->bg0Scroll[y][1]) & (mapH - 1);
                unsigned entry = Read16(frame->vram, map + TextMapOffset(mx / 8, my / 8, size));
                unsigned tile = entry & 1023, px = mx & 7, py = my & 7;
                unsigned address = chars + tile * (color256 ? 64 : 32);
                if (address >= OBJ_TILES)
                    continue;
                if (entry & 0x400)
                    px = 7 - px;
                if (entry & 0x800)
                    py = 7 - py;
                unsigned index = TilePixel(frame->vram + address, px, py, color256);
                if (index == 0)
                    continue;
                out[y * 240 + x] = Rgba(frame->palette[(color256 ? 0 : (entry >> 12) * 16) + index]);
                if (frame->bg0Fade[y] != 0)
                {
                    uint32_t c = out[y * 240 + x], k = (uint32_t)abs(frame->bg0Fade[y]), t = frame->bg0Fade[y] > 0 ? 255 : 0, m = 0;
                    for (int sh = 0; sh < 24; sh += 8)
                        m |= ((((c >> sh) & 255) * (16 - k) + t * k + 8) / 16) << sh;
                    out[y * 240 + x] = (c & 0xFF000000) | m;
                }
                if (frame->bg0Alpha[y] < 16)
                    out[y * 240 + x] = (out[y * 240 + x] & 0xFFFFFF) | (uint32_t)((frame->bg0Alpha[y] * 255 + 8) / 16) << 24;
                depth[y * 240 + x] = bgPriority;
            }
    if (!(frame->dispControl & 0x1000) || !(parts & NX_OVERLAY_SPRITES))
        return;
    for (unsigned m = 0; m < 32; m++)
        for (unsigned k = 0; k < 4; k++)
            affine[m][k] = (int16_t)frame->oam[(m * 4 + k) * 4 + 3];
    /* The screen sprites, the earlier on top: drawn last to first, each where
     * its priority is at least the layer's. */
    for (int i = 127; i >= 0; i--)
    {
        NxTableSprite sprite;
        if (!frame->screenSprite[i])
            continue;
        sprite.attr0 = frame->oam[i * 4];
        sprite.attr1 = frame->oam[i * 4 + 1];
        sprite.attr2 = frame->oam[i * 4 + 2];
        sprite.x = sprite.attr1 & 0x1FF;
        sprite.y = sprite.attr0 & 0xFF;
        if (sprite.x >= 240)
            sprite.x -= 512;
        if (sprite.y >= 160)
            sprite.y -= 256;
        /* Its own priority competes with what is drawn: a sprite pixel
         * replaces one of equal or lower priority (higher number). */
        DrawSprite(frame->vram, frame->objPalette, frame->dispControl & 0x40, &sprite,
                   (const int16_t (*)[4])affine, sprite.x, sprite.y, out, depth, 240, 160, 240);
    }
}
