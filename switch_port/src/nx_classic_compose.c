/*
 * The classic mode's picture (nx_classic.h): the GBA's rules for its layers,
 * sprites, blending and mosaic (as src/platform/gba_render.c has them for
 * its 240x160), over any part of the table. The scenery comes from the
 * board's tile rows rather than the 22 that fit in VRAM.
 *
 * On the CPU, for the whole table every frame: most rows are only opaque
 * layers over each other, done in loops the compiler makes vectors of, and
 * what is blended goes the long way only where it is.
 */
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC optimize("O3") /* clang's -O2 vectorizes already */
#endif
#include <string.h>

#include "nx_classic.h"

#define OPAQUE 0x8000
#define BG_TILES_END 0x10000

enum { LAYER_OBJ = 4, LAYER_BACKDROP = 5 };
#define LAYER_SHIFT 16
#define OBJ_SEMI (1u << 20)

enum { R_DISPCNT = 0, R_BGCNT = 4, R_BG0HOFS = 8, R_BG0VOFS = 9, R_MOSAIC = 0x26, R_BLDCNT = 0x28, R_BLDALPHA = 0x29, R_BLDY = 0x2A };

typedef struct
{
    uint16_t bg[4][NX_CLASSIC_COLUMNS];
    uint16_t obj[NX_CLASSIC_COLUMNS];
    uint8_t objPriority[NX_CLASSIC_COLUMNS], objSemi[NX_CLASSIC_COLUMNS];
    uint16_t mixed[NX_CLASSIC_COLUMNS];
    uint32_t top[NX_CLASSIC_COLUMNS], second[NX_CLASSIC_COLUMNS];
    int semiFirst, semiLast; /* where there are half transparent sprites */
} Line;

/* Which of the frame's sprites are on each row of the view. */
typedef struct
{
    uint64_t on[NX_CLASSIC_ROWS][NX_CLASSIC_MAX_SPRITES / 64];
} RowSprites;

static const uint8_t kSizes[4][4][2] = {
    {{8, 8}, {16, 16}, {32, 32}, {64, 64}},
    {{16, 8}, {32, 8}, {32, 16}, {64, 32}},
    {{8, 16}, {8, 32}, {16, 32}, {32, 64}},
};

int NxClassic_SpriteWidth(const NxClassicSprite *s)
{
    unsigned shape = s->attr0 >> 14;

    return shape == 3 || (s->attr0 & 0x300) == 0x200 ? 0 : kSizes[shape][s->attr1 >> 14][0] << ((s->attr0 & 0x300) == 0x300);
}

static const uint16_t *Regs(const NxClassicFrame *f, int line)
{
    return (const uint16_t *)(f->lineRegs + (unsigned)line * f->lineStride);
}

/* width pixels of a text background from its pixel (px, py) on, into out,
 * which is clear already; whether there is any. */
static bool Background(const NxClassicFrame *f, uint16_t control, bool board, int px, int py, int width, uint16_t *out)
{
    unsigned chars = ((control >> 2) & 3) * 0x4000, map = ((control >> 8) & 31) * 0x800, size = control >> 14;
    bool color256 = control & 0x80;
    bool any = false;
    unsigned mapX = size & 1 ? 511 : 255, mapY = size & 2 ? 511 : 255;

    py &= mapY;
    map += (unsigned)(py >> 8) * (size & 1 ? 0x1000 : 0x800) + (unsigned)((py >> 3) & 31) * 64;
    for (int x = 0; x < width;)
    {
        unsigned mx = (unsigned)(px + x) & mapX, entry, tile, row = py & 7, column = mx & 7;
        const uint8_t *data = NULL;
        int count = 8 - (int)column;

        entry = f->vram[map + (mx >> 8) * 0x800 + ((mx >> 3) & 31) * 2];
        entry |= (unsigned)f->vram[map + (mx >> 8) * 0x800 + ((mx >> 3) & 31) * 2 + 1] << 8;
        tile = entry & 1023;
        if (count > width - x)
            count = width - x;
        if (entry & 0x800)
            row = 7 - row;
        if (board && tile < f->streamedTiles && f->rowTiles[(py >> 3) & 63] != NULL)
            data = f->rowTiles[(py >> 3) & 63] + (tile % 32) * 32 + row * 4;
        else if (chars + tile * (color256 ? 64 : 32) < BG_TILES_END)
            data = f->vram + chars + tile * (color256 ? 64 : 32) + row * (color256 ? 8 : 4);
        if (data == NULL)
        {
            x += count;
            continue;
        }
        if (!color256)
        {
            const uint16_t *colours = f->palette + (entry >> 12) * 16;
            uint32_t pixels = data[0] | (uint32_t)data[1] << 8 | (uint32_t)data[2] << 16 | (uint32_t)data[3] << 24;

            if (pixels == 0)
            {
                x += count;
                continue;
            }
            any = true;
            /* Its first pixel in the lowest bits; the tile's other way round
             * when it is flipped. */
            if (entry & 0x400)
            {
                pixels = (pixels & 0x0F0F0F0Fu) << 4 | (pixels >> 4 & 0x0F0F0F0Fu);
                pixels = pixels << 24 | (pixels & 0xFF00u) << 8 | (pixels >> 8 & 0xFF00u) | pixels >> 24;
            }
            pixels >>= column * 4;
            for (int i = 0; i < count; i++, pixels >>= 4)
                out[x + i] = pixels & 15 ? colours[pixels & 15] | OPAQUE : 0;
            x += count;
            continue;
        }
        for (int i = 0; i < count; i++)
        {
            unsigned c = column + (unsigned)i, index;

            if (entry & 0x400)
                c = 7 - c;
            index = data[c];
            out[x + i] = index ? f->palette[index] | OPAQUE : 0;
            any |= index != 0;
        }
        x += count;
    }
    return any;
}

/* Dusclops's trees, for the whole table. Their picture is made for what the
 * GBA shows: its map has nothing in its first columns, nor past the right
 * trunk's edge, nor below that trunk's foot. The trunks go on there with
 * their own pixels. */
enum
{
    TREES_LEFT = 4,   /* the first column with art */
    BUSHES_LEFT = 5,  /* and the bushes', on the ground */
    TREES_FOOT = 184, /* the first row without the right trunk */
    /* So many rows down for TREES_LEFT columns out: along the bark's grain
     * and, from TREES_PLAIN down, where it has none, along the trunk's side. */
    TREES_GRAIN = 9,
    TREES_PLAIN = 84,
    TREES_SIDE = 22,
    TREES_RIGHT = 240, /* the right trunk is there in every row */
};

/* A row of their map, 256 pixels, with the trunks to its edges. */
static void Trees(const NxClassicFrame *f, uint16_t control, int y, uint16_t out[256])
{
    int step = y < TREES_PLAIN ? TREES_GRAIN : TREES_SIDE, end = 255;

    y = y < 0 ? 0 : y;
    y = y >= TREES_FOOT ? 2 * TREES_FOOT - 1 - y : y;
    memset(out, 0, 256 * sizeof(out[0]));
    Background(f, control, false, 0, y, 256, out);
    if (y >= step)
        Background(f, control, false, TREES_LEFT, y - step, TREES_LEFT, out);
    else
        for (int x = 0; x < TREES_LEFT; x++)
            out[x] = out[2 * TREES_LEFT - 1 - x];
    while (end > TREES_RIGHT && out[end] == 0)
        end--;
    if (end > TREES_RIGHT)
        for (int x = end + 1; x < 256; x++)
            out[x] = out[2 * end + 1 - x];
}

/* A row of the ground's under them: the bushes go on to its left edge. */
static void Bushes(const NxClassicFrame *f, uint16_t control, int y, uint16_t out[256])
{
    memset(out, 0, 256 * sizeof(out[0]));
    Background(f, control, true, 0, y, 256, out);
    for (int x = 0; x < BUSHES_LEFT; x++)
        out[x] = out[2 * BUSHES_LEFT - 1 - x];
}

static void FindSprites(const NxClassicFrame *f, const NxClassicView *v, RowSprites *rows)
{
    memset(rows->on, 0, (size_t)v->height * sizeof(rows->on[0]));
    for (unsigned n = 0; n < f->spriteCount; n++)
    {
        const NxClassicSprite *s = &f->sprites[n];
        unsigned shape = s->attr0 >> 14;
        int top = s->y + (s->screen ? v->screenY : -v->y), last;

        if (shape == 3 || (s->attr0 & 0x300) == 0x200)
            continue;
        last = top + (kSizes[shape][s->attr1 >> 14][1] << ((s->attr0 & 0x300) == 0x300));
        if (s->clip)
        {
            if (top < f->cameraY - v->y)
                top = f->cameraY - v->y;
            if (last > f->cameraY - v->y + 160)
                last = f->cameraY - v->y + 160;
        }
        for (int row = top < 0 ? 0 : top; row < last && row < v->height; row++)
            rows->on[row][n / 64] |= (uint64_t)1 << (n % 64);
    }
}

/* The sprites on a row of the view; the priorities there (bits 0-3), and bit
 * 4 if any is half transparent. */
static unsigned Sprites(const NxClassicFrame *f, const NxClassicView *v, int row, const RowSprites *rows, Line *l)
{
    unsigned present = 0;
    bool oneDimensional = Regs(f, 0)[R_DISPCNT] & 0x40;
    int boardRow = v->y + row, line = row - v->screenY;

    l->semiFirst = v->width, l->semiLast = 0;
    for (int word = NX_CLASSIC_MAX_SPRITES / 64 - 1; word >= 0; word--)
    for (uint64_t left64 = rows->on[row][word]; left64 != 0;)
    {
        int bit = 63 - __builtin_clzll(left64);
        const NxClassicSprite *s = &f->sprites[word * 64 + bit];
        unsigned shape = s->attr0 >> 14, sizeIndex = s->attr1 >> 14, mode = (s->attr0 >> 10) & 3;
        bool affine = s->attr0 & 0x100, color256 = s->attr0 & 0x2000;
        int dy = (s->screen ? line : boardRow) - s->y, w = kSizes[shape][sizeIndex][0], h = kSizes[shape][sizeIndex][1];
        int boxW = w, boxH = h, left = s->screen ? s->x + v->screenX : s->x - v->x, first, last;
        unsigned tile = s->attr2 & 1023, priority = (s->attr2 >> 10) & 3, rowTiles;
        const uint16_t *colours = s->palette ? f->ownPalette : &f->objPalette[s->bank][color256 ? 0 : (s->attr2 >> 12) * 16];
        const uint8_t *tiles = f->objTiles[s->bank];
        int pa = 256, pb = 0, pc = 0, pd = 256;

        left64 &= ~((uint64_t)1 << bit);
        if (dy < 0 || (s->screen ? line < 0 || line >= 160 : boardRow < f->top || boardRow >= f->bottom))
            continue;
        if (affine && (s->attr0 & 0x200))
            boxW *= 2, boxH *= 2;
        if (dy >= boxH || (!affine && (s->attr0 & 0x200)) || mode >= 2 || shape == 3)
            continue;
        if (affine)
        {
            const int16_t *m = f->affine[s->bank][(s->attr1 >> 9) & 31];
            pa = m[0], pb = m[1], pc = m[2], pd = m[3];
        }
        rowTiles = oneDimensional ? (unsigned)(w / 8) * (color256 ? 2 : 1) : 32;
        first = left < 0 ? -left : 0;
        last = left + boxW > v->width ? v->width - left : boxW;
        /* What is past the edges of the GBA's screen, or of the table, is
         * hidden; what crosses them goes on if there is something there. */
        {
            int leftEdge = s->screen ? 0 : f->left, rightEdge = s->screen ? 240 : f->right;

            if (!s->screen && (s->x + boxW <= leftEdge || s->x >= rightEdge))
                continue;
            if ((v->around == NULL || !s->over) && s->x + first < leftEdge)
                first = leftEdge - s->x;
            if ((v->around == NULL || !s->over) && s->x + last > rightEdge)
                last = rightEdge - s->x;
        }
        if (mode == 1 && first < last)
        {
            l->semiFirst = left + first < l->semiFirst ? left + first : l->semiFirst;
            l->semiLast = left + last > l->semiLast ? left + last : l->semiLast;
        }
        for (int dx = first; dx < last; dx++)
        {
            int tx, ty, x = left + dx;
            unsigned index, at;

            if (affine)
            {
                int cx = dx - boxW / 2, cy = dy - boxH / 2;
                tx = ((pa * cx + pb * cy) >> 8) + w / 2;
                ty = ((pc * cx + pd * cy) >> 8) + h / 2;
                if (tx < 0 || ty < 0 || tx >= w || ty >= h)
                    continue;
            }
            else
            {
                tx = s->attr1 & 0x1000 ? w - 1 - dx : dx;
                ty = s->attr1 & 0x2000 ? h - 1 - dy : dy;
            }
            at = ((color256 ? tile & ~1u : tile) + (unsigned)(ty / 8) * rowTiles + (unsigned)(tx / 8) * (color256 ? 2 : 1)) & 1023;
            at *= 32;
            index = color256 ? tiles[at + (unsigned)((ty & 7) * 8 + (tx & 7))]
                             : (tiles[at + (unsigned)((ty & 7) * 4 + (tx & 7) / 2)] >> ((tx & 1) * 4)) & 15;
            if (index == 0 || (l->obj[x] != 0 && l->objPriority[x] < priority))
                continue;
            l->obj[x] = (colours[index] & 0x7FFF) | OPAQUE;
            l->objPriority[x] = (uint8_t)priority;
            l->objSemi[x] = mode == 1;
            present |= 1u << priority | (unsigned)(mode == 1) << 4;
        }
    }
    return present;
}

static inline uint16_t Blend(uint32_t a, uint32_t b, uint32_t eva, uint32_t evb)
{
    uint32_t out = 0;

    for (int sh = 0; sh < 15; sh += 5)
    {
        uint32_t c = (((a >> sh) & 31) * eva + ((b >> sh) & 31) * evb) >> 4;
        out |= (c > 31 ? 31 : c) << sh;
    }
    return (uint16_t)out;
}

static inline uint16_t Brightness(uint32_t a, uint32_t evy, bool lighten)
{
    uint32_t out = 0;

    for (int sh = 0; sh < 15; sh += 5)
    {
        uint32_t c = (a >> sh) & 31;
        c = lighten ? c + (((31 - c) * evy) >> 4) : c - ((c * evy) >> 4);
        out |= c << sh;
    }
    return (uint16_t)out;
}

static inline uint32_t Rgba(uint32_t c)
{
    uint32_t r = c & 31, g = (c >> 5) & 31, b = (c >> 10) & 31;

    return (r << 3 | r >> 2) | (g << 3 | g >> 2) << 8 | (b << 3 | b >> 2) << 16 | 0xFF000000u;
}

static inline uint32_t Colour15(uint32_t c)
{
    return ((c >> 3) & 31) | ((c >> 11) & 31) << 5 | ((c >> 19) & 31) << 10;
}

/* The layers of a row (the background colour or what is around already in
 * l->mixed), the farthest first, none of them blended. */
static void Stack(Line *l, unsigned shown, const uint16_t *r, unsigned objects, int width)
{
    uint16_t *restrict mixed = l->mixed;

    for (int priority = 3; priority >= 0; priority--)
    {
        for (int bg = 3; bg >= 0; bg--)
        {
            const uint16_t *restrict layer = l->bg[bg];

            if ((shown & (1u << bg)) && (r[R_BGCNT + bg] & 3) == priority)
                for (int x = 0; x < width; x++)
                    mixed[x] = layer[x] ? layer[x] : mixed[x];
        }
        if (objects & (1u << priority))
        {
            const uint16_t *restrict layer = l->obj;
            const uint8_t *restrict at = l->objPriority;

            for (int x = 0; x < width; x++)
                mixed[x] = layer[x] && at[x] == priority ? layer[x] : mixed[x];
        }
    }
}

/* The same from first to last, with the two nearest of each pixel, and their
 * blending. */
static void StackBlended(const NxClassicFrame *f, const NxClassicView *v, int row, Line *l, unsigned shown,
                         const uint16_t *r, unsigned objects, int tableFirst, int tableLast, int first, int last)
{
    unsigned effect = (r[R_BLDCNT] >> 6) & 3, control = r[R_BLDCNT];
    unsigned eva = r[R_BLDALPHA] & 31, evb = (r[R_BLDALPHA] >> 8) & 31, evy = r[R_BLDY] & 31;

    eva = eva > 16 ? 16 : eva, evb = evb > 16 ? 16 : evb, evy = evy > 16 ? 16 : evy;
    for (int x = first; x < last; x++)
        l->top[x] = l->second[x] = (uint32_t)LAYER_BACKDROP << LAYER_SHIFT
                                   | (v->around != NULL && (x < tableFirst || x >= tableLast) ? Colour15(v->around[row])
                                                                                              : f->palette[0] & 0x7FFFu);
    for (int priority = 3; priority >= 0; priority--)
    {
        for (int bg = 3; bg >= 0; bg--)
            if ((shown & (1u << bg)) && (r[R_BGCNT + bg] & 3) == priority)
                for (int x = first; x < last; x++)
                {
                    uint32_t colour = l->bg[bg][x], over = (uint32_t)bg << LAYER_SHIFT | (colour & 0x7FFF);

                    l->second[x] = colour ? l->top[x] : l->second[x];
                    l->top[x] = colour ? over : l->top[x];
                }
        if (objects & (1u << priority))
            for (int x = first; x < last; x++)
                if (l->obj[x] != 0 && l->objPriority[x] == priority)
                {
                    l->second[x] = l->top[x];
                    l->top[x] = (uint32_t)LAYER_OBJ << LAYER_SHIFT | (l->obj[x] & 0x7FFF) | (l->objSemi[x] ? OBJ_SEMI : 0);
                }
    }
    for (int x = first; x < last; x++)
    {
        uint32_t top = l->top[x], colour = top & 0x7FFF;
        unsigned layer = (top >> LAYER_SHIFT) & 7, under = (l->second[x] >> LAYER_SHIFT) & 7;

        if ((top & OBJ_SEMI) && (control & (0x100u << under)))
            colour = Blend(colour, l->second[x], eva, evb);
        else if (control & (1u << layer))
        {
            if (effect == 1 && (control & (0x100u << under)))
                colour = Blend(colour, l->second[x], eva, evb);
            else if (effect >= 2)
                colour = Brightness(colour, evy, effect == 2);
        }
        /* (bit 15: not the background colour) */
        l->mixed[x] = (uint16_t)(colour | (layer != LAYER_BACKDROP ? OPAQUE : 0));
    }
}

/* Whether the registers blend anything besides the half transparent sprites
 * (the game leaves a darkening of 0 on while it plays). */
static bool Blends(const uint16_t *r)
{
    unsigned effect = (r[R_BLDCNT] >> 6) & 3;

    return (r[R_BLDCNT] & 0x3F) != 0 && (effect == 1 ? r[R_BLDCNT] >> 8 != 0 : effect != 0 && (r[R_BLDY] & 31) != 0);
}

static void ComposeRow(const NxClassicFrame *f, const NxClassicView *v, int row, const RowSprites *rows, Line *l, uint32_t *out)
{
    int line = v->line[row], boardRow = v->y + row, width = v->width;
    /* Off the GBA screen's lines, the registers as its top has them. */
    const uint16_t *r = Regs(f, line >= 0 ? line : 0);
    unsigned display = r[R_DISPCNT], shown = 0, objects = 0;
    uint32_t around = v->around != NULL ? v->around[row] : 0;
    int first = f->left - v->x, last = f->right - v->x;

    first = first < 0 ? 0 : first;
    last = last > width ? width : last;
    if (v->around != NULL)
        boardRow = boardRow < f->top ? f->top : boardRow >= f->bottom ? f->bottom - 1 : boardRow;
    if (boardRow < f->top || boardRow >= f->bottom || last < first)
        first = last = 0;
    if (display & 0x80) /* blank: white, as on the GBA */
    {
        for (int x = 0; x < width; x++)
            out[x] = x >= first && x < last ? 0xFFFFFFFFu : 0;
        return;
    }
    for (int bg = 1; bg < 4; bg++)
    {
        uint16_t control = r[R_BGCNT + bg];
        int y = boardRow, size = 1;

        if (!(display & (0x100u << bg)) || (f->screenLayers & (1u << bg)) || first == last)
            continue;
        memset(l->bg[bg], 0, (size_t)width * sizeof(l->bg[bg][0]));
        if (f->picture != NULL)
        {
            if (bg == 3)
                memcpy(l->bg[bg] + first, f->picture + (y + f->layerY[bg]) * 256 + v->x + first + f->layerX[bg],
                       (size_t)(last - first) * sizeof(l->bg[bg][0])), shown |= 1u << bg;
            continue;
        }
        if (bg != 2 && f->trees && !v->window)
        {
            uint16_t whole[256];

            /* Both with background 2, the gravestones, which goes with the
             * ground: where the GBA has the three with its camera at the top. */
            (bg == 1 ? Trees : Bushes)(f, control, y + f->layerY[2], whole);
            for (int x = first; x < last; x++)
            {
                int column = v->x + x + f->layerX[2];

                l->bg[bg][x] = whole[column < 0 ? 0 : column > 255 ? 255 : column];
            }
            shown |= 1u << bg;
            continue;
        }
        if ((control & 0x40) && r[R_MOSAIC])
        {
            /* Its squares are the GBA screen's. */
            int tall = ((r[R_MOSAIC] >> 4) & 15) + 1;
            size = (r[R_MOSAIC] & 15) + 1;
            y -= (((boardRow - f->cameraY) % tall) + tall) % tall;
        }
        if (Background(f, control, bg == 3, v->x + first + f->layerX[bg], y + f->layerY[bg], last - first, l->bg[bg] + first))
            shown |= 1u << bg;
        if (size > 1)
            for (int x = first; x < last; x++)
            {
                int back = (((v->x + x - f->cameraX) % size) + size) % size;
                if (x - back >= first)
                    l->bg[bg][x] = l->bg[bg][x - back];
            }
    }
    for (int bg = 0; bg < 4 && line >= 0; bg++)
    {
        int left = v->lineX[row], from = left < 0 ? 0 : left, to = left + 240 > width ? width : left + 240;

        if (!(display & (0x100u << bg)) || (bg != 0 && (!(f->screenLayers & (1u << bg)) || line != row - v->screenY)))
            continue;
        memset(l->bg[bg], 0, (size_t)width * sizeof(l->bg[bg][0]));
        if (Background(f, r[R_BGCNT + bg], false, from - left + r[R_BG0HOFS + bg * 2], line + r[R_BG0VOFS + bg * 2],
                       to - from, l->bg[bg] + from))
            shown |= 1u << bg;
    }
    if (display & 0x1000)
    {
        memset(l->obj, 0, (size_t)width * sizeof(l->obj[0]));
        objects = Sprites(f, v, row, rows, l);
    }

    if (Blends(r))
        StackBlended(f, v, row, l, shown, r, objects, first, last, 0, width);
    else
    {
        for (int x = 0; x < width; x++)
            l->mixed[x] = f->palette[0] & 0x7FFF;
        Stack(l, shown, r, objects, width);
        if (objects & 16)
            StackBlended(f, v, row, l, shown, r, objects, first, last, l->semiFirst, l->semiLast);
    }
    for (int x = 0; x < width; x++)
        out[x] = Rgba(l->mixed[x]);
    /* Past the table, where there is nothing: what is around it. */
    for (int x = 0; x < first; x++)
        out[x] = l->mixed[x] & OPAQUE ? out[x] : around;
    for (int x = last; x < width; x++)
        out[x] = l->mixed[x] & OPAQUE ? out[x] : around;
}

void NxClassic_Compose(const NxClassicFrame *frame, const NxClassicView *view, uint32_t *out)
{
    static Line line;
    static RowSprites rows;

    FindSprites(frame, view, &rows);
    for (int row = 0; row < view->height; row++)
        ComposeRow(frame, view, row, &rows, &line, out + row * view->width);
}
