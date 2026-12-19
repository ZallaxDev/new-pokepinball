/*
 * The modelled tables' textures from the ROM: nx_rom_cabinets.h.
 *
 * A port to C of what 3ds_port/tools/board does with the game's art: art.py
 * (the layers), gen_table.py (ramp_drawing), blender/hd.py (redraw) and, in
 * blender/, each board's prepare and backglass. tools/rom_check/
 * check_cabinets.c compares the result with the arrays Blender's run bakes:
 * change both sides together.
 *
 * Only integers here: the places where the Python rounds a float have no
 * ties, so the same choice is made exactly.
 */
#include "nx_rom_cabinets.h"

#include <stdlib.h>
#include <string.h>

#include "rom_assets.h"

enum
{
    BOARD_W = 256,
    BOARD_H = 512,
    SHEET_W = NX_ROM_CABINET_WIDTH,
    TILE_BYTES = 0x8000, /* every board's set of tiles */
    /* The logo's place on the first sheet, the backglass's on the second. */
    PANEL_TOP = 900,
    LOGO_W = 200,
    LOGO_H = 120,
};

enum { RUBY, SAPPHIRE, DUSCLOPS, KECLEON, KYOGRE, GROUDON, RAYQUAZA, SPHEAL };

/* A colour is 0xRRGGBB. NONE: the layer is transparent there. */
typedef uint32_t Rgb;
#define NONE 0xFF000000u
#define RGB(r, g, b) ((Rgb)(r) << 16 | (Rgb)(g) << 8 | (Rgb)(b))
#define OR(a, b) ((a) != NONE ? (a) : (b))

typedef struct
{
    Rgb px[BOARD_H][BOARD_W];
} Layer;

/* What one table needs while it is made: 6 MB, on the heap. */
typedef struct
{
    uint8_t tiles[4][TILE_BYTES];
    Layer bg3, bg2, bg1, art, piece, sheet;
    Rgb twice[2 * BOARD_H][2 * BOARD_W];
    uint8_t mask[BOARD_H][BOARD_W], mask2[BOARD_H][BOARD_W];
    uint8_t sky[LOGO_H][LOGO_W];
    uint16_t logo[LOGO_H][LOGO_W];
} Work;

/* ------------------------------------------------------------ the ROM's art */

static unsigned U16(const uint8_t *p)
{
    return p[0] | (unsigned)p[1] << 8;
}

/* The game's LZ77 (as the BIOS's), which must give exactly size bytes. */
static bool Unpack(const uint8_t *src, size_t srcSize, uint8_t *dst, size_t size)
{
    if (srcSize < 4 || src[0] != 0x10 || (src[1] | (size_t)src[2] << 8 | (size_t)src[3] << 16) != size)
        return false;
    size_t in = 4, out = 0;
    while (out < size)
    {
        if (in >= srcSize)
            return false;
        unsigned flags = src[in++];
        for (int i = 0; i < 8 && out < size; i++, flags <<= 1)
        {
            if (!(flags & 0x80))
            {
                if (in >= srcSize)
                    return false;
                dst[out++] = src[in++];
                continue;
            }
            if (srcSize - in < 2)
                return false;
            size_t count = (src[in] >> 4) + 3u, back = ((src[in] & 15u) << 8 | src[in + 1]) + 1u;
            in += 2;
            if (back > out)
                return false;
            for (; count && out < size; count--, out++)
                dst[out] = dst[out - back];
        }
    }
    return true;
}

#define UNPACK(rom, NAME, to) Unpack((rom) + NAME, NAME##_SIZE, to, TILE_BYTES)

static Rgb Colour(unsigned c)
{
    unsigned r = c & 31, g = c >> 5 & 31, b = c >> 10 & 31;
    return RGB(r << 3 | r >> 2, g << 3 | g >> 2, b << 3 | b >> 2);
}

/* The other scale in use (the logo, Kecleon): c * 255 / 31, rounded down. */
static Rgb ColourScaled(unsigned c)
{
    return RGB((c & 31) * 255 / 31, (c >> 5 & 31) * 255 / 31, (c >> 10 & 31) * 255 / 31);
}

static void Palette(Rgb *pal, const uint8_t *src, unsigned bytes)
{
    for (unsigned i = 0; i < bytes / 2; i++)
        pal[i] = Colour(U16(src + i * 2));
}

static unsigned Pixel4(const uint8_t *tile, int x, int y)
{
    return tile[y * 4 + x / 2] >> (x & 1) * 4 & 15;
}

/* A background layer, rows of 32 tiles. A main board's BG3 has tiles below 704
 * that the game streams: each board row's own, from one set per half. */
static void Compose(Layer *out, const uint8_t *map, int rows, const uint8_t *tiles, const uint8_t *top,
                    const uint8_t *bottom, const Rgb *pal)
{
    for (int r = 0; r < rows; r++)
        for (int c = 0; c < 32; c++)
        {
            unsigned entry = U16(map + (r * 32 + c) * 2), t = entry & 1023;
            const uint8_t *tile = tiles + t * 32;
            if (top && t < 704)
                tile = (r < 32 ? top : bottom) + (r % 32 * 32 + t % 32) * 32;
            for (int y = 0; y < 8; y++)
                for (int x = 0; x < 8; x++)
                {
                    unsigned i = Pixel4(tile, entry & 1024 ? 7 - x : x, entry & 2048 ? 7 - y : y);
                    out->px[r * 8 + y][c * 8 + x] = i ? pal[(entry >> 12) * 16 + i] : NONE;
                }
        }
}

typedef struct
{
    unsigned palette, paletteSize, top, topSize, bottom, bottomSize, ramp, rampSize, extra, map3, map2, map1;
} MainArt;

#define MAIN_ART(N, RAMP_MAP)                                                                                    \
    {ROM_STAGE_##N##_BOARD_GBAPAL, ROM_STAGE_##N##_BOARD_GBAPAL_SIZE, ROM_STAGE_##N##_BOARD_BGTOP_TILES_4BPP_LZ, \
     ROM_STAGE_##N##_BOARD_BGTOP_TILES_4BPP_LZ_SIZE, ROM_STAGE_##N##_BOARD_BGBOTTOM_TILES_4BPP_LZ,               \
     ROM_STAGE_##N##_BOARD_BGBOTTOM_TILES_4BPP_LZ_SIZE, ROM_STAGE_##N##_BOARD_BGRAMP_TILES_4BPP_LZ,              \
     ROM_STAGE_##N##_BOARD_BGRAMP_TILES_4BPP_LZ_SIZE, ROM_STAGE_##N##_BOARD_BG1_TILES_4BPP,                      \
     ROM_STAGE_##N##_BOARD_BG3_TILEMAP_BIN, RAMP_MAP, ROM_STAGE_##N##_BOARD_BG1_TILEMAP_BIN}

/* bg3, bg2 (the ramps) and bg1 of a main board. */
static bool MainLayers(Work *w, const uint8_t *rom, int table)
{
    static const MainArt kArt[2] = {
        MAIN_ART(RUBY_RUBY, ROM_STAGE_RUBY_RUBY_BOARD_RAMP_TILEMAP_BIN),
        MAIN_ART(SAPPHIRE_SAPPHIRE, ROM_STAGE_SAPPHIRE_SAPPHIRE_BOARD_BGRAMP_TILEMAP_BIN),
    };
    const MainArt *a = &kArt[table];
    if (!Unpack(rom + a->top, a->topSize, w->tiles[0], TILE_BYTES) ||
        !Unpack(rom + a->bottom, a->bottomSize, w->tiles[1], TILE_BYTES) ||
        !Unpack(rom + a->ramp, a->rampSize, w->tiles[2], TILE_BYTES))
        return false;
    /* The timer's palettes follow Ruby's, which are fewer. */
    Rgb pal[256] = {0};
    unsigned own = a->paletteSize < 512 ? a->paletteSize : 512, rest = 512 - own;
    if (rest > ROM_STAGE_MAIN_DEFAULT_TIMER_GBAPAL_SIZE)
        rest = ROM_STAGE_MAIN_DEFAULT_TIMER_GBAPAL_SIZE;
    Palette(pal, rom + a->palette, own);
    Palette(pal + own / 2, rom + ROM_STAGE_MAIN_DEFAULT_TIMER_GBAPAL, rest);
    Compose(&w->bg3, rom + a->map3, 64, rom + a->extra, w->tiles[0], w->tiles[1], pal);
    Compose(&w->bg2, rom + a->map2, 64, w->tiles[2], NULL, NULL, pal);
    Compose(&w->bg1, rom + a->map1, 64, rom + a->extra, NULL, NULL, pal);
    return true;
}

/* ----------------------------------------------------------- the HD redraw */

/* Scale2x: a pixel's four, a corner taking a neighbour's colour where two
 * neighbours agree across it and the others do not. */
static void Corners(const Rgb *up, const Rgb *row, const Rgb *down, int x, int width, Rgb out[4])
{
    Rgb e = row[x], b = up[x], h = down[x], d = row[x ? x - 1 : 0], f = row[x < width - 1 ? x + 1 : x];
    bool bd = b == d, bf = b == f, dh = d == h, hf = h == f;
    out[0] = bd && !bf && !dh ? d : e;
    out[1] = bf && !bd && !hf ? f : e;
    out[2] = dh && !bd && !hf ? d : e;
    out[3] = hf && !dh && !bf ? f : e;
}

static uint16_t Pack(Rgb c)
{
    return (uint16_t)((c >> 19 & 31) << 11 | (c >> 10 & 63) << 5 | (c >> 3 & 31));
}

/* hd.py's redraw of a drawing with no transparent pixel left, twice its size:
 * Scale2x twice, the second one averaged back to w->twice's size. This is the
 * first. */
static void Twice(Work *w, const Layer *art, int width, int height)
{
    Rgb four[4];
    for (int y = 0; y < height; y++)
        for (int x = 0; x < width; x++)
        {
            Corners(art->px[y ? y - 1 : 0], art->px[y], art->px[y < height - 1 ? y + 1 : y], x, width, four);
            w->twice[2 * y][2 * x] = four[0];
            w->twice[2 * y][2 * x + 1] = four[1];
            w->twice[2 * y + 1][2 * x] = four[2];
            w->twice[2 * y + 1][2 * x + 1] = four[3];
        }
}

/* And the second, for the rows from first to last, down rows below where they
 * belong. Only where the sheet is 0: what is there already is ours and goes
 * over the drawing. */
static void Redraw(const Work *w, int width, int height, uint16_t *sheet, int first, int last, int down)
{
    Rgb four[4];
    width *= 2;
    height *= 2;
    for (int y = first; y < last; y++)
        for (int x = 0; x < width; x++)
        {
            uint16_t *to = &sheet[(y + down) * SHEET_W + x];
            if (*to)
                continue;
            Corners(w->twice[y ? y - 1 : 0], w->twice[y], w->twice[y < height - 1 ? y + 1 : y], x, width, four);
            Rgb sum[3] = {2, 2, 2};
            for (int i = 0; i < 4; i++)
                for (int k = 0; k < 3; k++)
                    sum[k] += four[i] >> (16 - 8 * k) & 255;
            *to = Pack(RGB(sum[0] >> 2, sum[1] >> 2, sum[2] >> 2));
        }
}

/* scene.py's hd_textures on a board's rows: what is transparent filled and the
 * last row repeated past the board's length; then redrawn, from first on. */
static void FillBoard(Work *w, Layer *art, int length, Rgb fill)
{
    for (int y = 0; y < length; y++)
        for (int x = 0; x < BOARD_W; x++)
            art->px[y][x] = OR(art->px[y][x], fill);
    for (int y = length; y < BOARD_H; y++)
        memcpy(art->px[y], art->px[length - 1], sizeof(art->px[y]));
    Twice(w, art, BOARD_W, BOARD_H);
}

static void RedrawBoard(Work *w, Layer *art, int length, Rgb fill, uint16_t *sheet, int first)
{
    FillBoard(w, art, length, fill);
    Redraw(w, BOARD_W, BOARD_H, sheet, first, 2 * BOARD_H, 0);
}

/* The most common colour of the rows, the first seen of those that tie. */
static Rgb MostCommon(const Layer *art, int length)
{
    /* At most a palette's colours. */
    struct { Rgb colour; unsigned count; } seen[256];
    int colours = 0, last = 0, best = 0;
    for (int y = 0; y < length; y++)
        for (int x = 0; x < BOARD_W; x++)
        {
            Rgb c = art->px[y][x];
            if (c == NONE)
                continue;
            if (last >= colours || seen[last].colour != c)
            {
                for (last = 0; last < colours && seen[last].colour != c; last++)
                    ;
                if (last == 256)
                    return 0;
                if (last == colours)
                {
                    seen[colours].colour = c;
                    seen[colours++].count = 0;
                }
            }
            seen[last].count++;
        }
    for (int i = 1; i < colours; i++)
        if (seen[i].count > seen[best].count)
            best = i;
    return colours ? seen[best].colour : 0;
}

static bool OneOf(Rgb c, const Rgb *set, int count)
{
    for (int i = 0; i < count; i++)
        if (set[i] == c)
            return true;
    return false;
}

/* -------------------------------------------------------------- the main boards */

/* (build_model.py's and gen_table.py's colours, of the game's drawing.) */
#define RAMP_PLATE RGB(255, 165, 8)
#define RAMP_SIDE RGB(16, 90, 8)
#define CABINET_WALL RGB(24, 57, 132)
#define GUIDE_TOP RGB(33, 181, 239)
#define GUIDE_SIDE RGB(0, 99, 189)
#define SLING_SIDE RGB(165, 16, 74)
#define RUBY_PINK RGB(247, 90, 115)
#define SAPPHIRE_BLUE RGB(0, 132, 255)
#define WHITE RGB(255, 255, 255)
#define COUNT(a) (int)(sizeof(a) / sizeof((a)[0]))

enum { MAIN_LENGTH = 472, MAIN_FLOOR_END = 448 };

static const Rgb kRampColours[] = {RAMP_PLATE, RAMP_SIDE, RGB(24, 189, 24), RGB(214, 255, 214), RGB(41, 222, 33),
                                   RGB(8, 156, 16)};

/* The scene's floor_original: BG3 with BG1, the tops of guides and walls,
 * over it. */
static Rgb Drawn(const Work *w, int x, int y)
{
    return OR(w->bg1.px[y][x], w->bg3.px[y][x]);
}

/* build_model.py's cabinet_art: Ruby's drawing without what the model has as
 * shapes (wall faces, ramp ends, the shop). */
static void RubyCabinet(Work *w, const uint8_t *rom)
{
    static const Rgb kOwn[] = {RGB(255, 222, 222), RGB(214, 0, 57), RUBY_PINK, RGB(222, 16, 74), WHITE,
                               RGB(239, 66, 99), SLING_SIDE, RGB(231, 41, 82)};
    static const Rgb kTrim[] = {CABINET_WALL, GUIDE_SIDE, RGB(206, 181, 115), RGB(255, 222, 173), RGB(140, 222, 148),
                                RGB(99, 189, 115)};
    enum { SHOP_X = 186, SHOP_TOP = 16, SHOP_BOTTOM = 114 };
    Layer *out = &w->art;
    for (int y = 0; y < MAIN_LENGTH; y++)
    {
        /* Behind the shop the rows carry on from the column beside it (the
         * header's stripes). */
        Rgb beside = OR(Drawn(w, SHOP_X - 1, y), RUBY_PINK);
        bool besideOwn = OneOf(beside, kOwn, COUNT(kOwn));
        for (int x = 0; x < BOARD_W; x++)
        {
            Rgb c = OR(Drawn(w, x, y), RUBY_PINK), to = RUBY_PINK;
            bool shop = x >= SHOP_X && y >= SHOP_TOP && y < SHOP_BOTTOM;
            bool badge = x >= 4 && x < 64 && y >= 14 && y < 72;
            bool own = badge || OneOf(c, kOwn, COUNT(kOwn));
            /* (In the shop's box only the plain pinks stay: its white is the
             * shop's.) */
            if (shop && c != RUBY_PINK && c != RGB(222, 16, 74))
                own = false;
            if (own)
                to = c;
            else if (shop && besideOwn)
                to = beside;
            /* The upper arch and the launcher's lip have their own bevels. */
            if ((y >= 74 && y < 122 && x < 184) || (y >= 85 && y < 112 && x >= 202) || y >= MAIN_FLOOR_END)
                to = RUBY_PINK;
            /* The printed orange lane, up to the launcher's outer lip, the
             * return walls and the red shadow against the drain. */
            if ((y >= 124 && y < 416 && x >= 229 && x < 253) ||
                (y >= 310 && y < 448 && OneOf(c, kTrim, COUNT(kTrim))))
                to = c;
            out->px[y][x] = to;
        }
    }
    /* The plaque, from the introduction: there the door does not overlap its
     * bottom edge. Outside of its oval there are a few roof and wall pixels;
     * the model's surround has its own white enamel. */
    Rgb pal[16];
    Palette(pal, rom + ROM_STAGE_RUBY_SHOPSIGN_GBAPAL, 32);
    const uint8_t *roof = rom + ROM_STAGE_RUBY_INTRO_SPRITE_INTRO_SPRITE_SHOP_ROOF_4BPP;
    for (int y = 0; y < 40; y++)
        for (int x = 0; x < 64; x++)
        {
            /* u = (x + .5 - 36) / 25, v = (y + .5 - 21 - 4u) / 14.7 */
            int64_t u = 2 * x - 71, v = 50 * (2 * y - 41) - 8 * u; /* over 50 and 1470 */
            int64_t rim = u * u * 2160900 + v * v * 2500;          /* (u² + v²) * 2500 * 1470² */
            bool outside = rim > INT64_C(2275) * 2160900 || (v < -1029 && rim > INT64_C(1900) * 2160900);
            out->px[290 + y][96 + x] = outside ? WHITE : pal[Pixel4(roof + (y / 8 * 8 + x / 8) * 32, x % 8, y % 8)];
        }
    /* The multiplier's digits in the unused centre of the sheet, each with one
     * pixel of its edge repeated around for the filter. */
#define DIGITS(P)                                                                                        \
    {ROM_STAGE_RUBY_PROGRESS_DIGITS_DIGIT0_##P##_4BPP, ROM_STAGE_RUBY_PROGRESS_DIGITS_DIGIT1_##P##_4BPP, \
     ROM_STAGE_RUBY_PROGRESS_DIGITS_DIGIT2_##P##_4BPP, ROM_STAGE_RUBY_PROGRESS_DIGITS_DIGIT3_##P##_4BPP, \
     ROM_STAGE_RUBY_PROGRESS_DIGITS_DIGIT4_##P##_4BPP, ROM_STAGE_RUBY_PROGRESS_DIGITS_DIGIT5_##P##_4BPP, \
     ROM_STAGE_RUBY_PROGRESS_DIGITS_DIGIT6_##P##_4BPP, ROM_STAGE_RUBY_PROGRESS_DIGITS_DIGIT7_##P##_4BPP, \
     ROM_STAGE_RUBY_PROGRESS_DIGITS_DIGIT8_##P##_4BPP, ROM_STAGE_RUBY_PROGRESS_DIGITS_DIGIT9_##P##_4BPP}
    static const unsigned kDigits[2][10] = {DIGITS(TENS), DIGITS(ONES)};
#undef DIGITS
    Palette(pal, rom + ROM_STAGE_RUBY_RUBY_BOARD_GBAPAL + 48 * 2, 32);
    for (int place = 0; place < 2; place++)
        for (int value = 0; value < 10; value++)
            for (int y = 0; y < 10; y++)
                for (int x = 0; x < 10; x++)
                {
                    int px = x < 1 ? 0 : x > 8 ? 7 : x - 1, py = y < 1 ? 0 : y > 8 ? 7 : y - 1;
                    out->px[260 + place * 10 + y][64 + value * 10 + x] =
                        pal[Pixel4(rom + kDigits[place][value], px, py)];
                }
    /* Plain colours the arch's shadowed faces sample. */
    static const struct { int x; Rgb colour; } kSwatches[] = {
        {98, RGB(206, 181, 115)}, {106, RAMP_PLATE}, {114, RGB(24, 189, 24)}, {122, RGB(214, 255, 214)}};
    for (int i = 0; i < COUNT(kSwatches); i++)
        for (int y = 251; y < 257; y++)
            for (int x = -3; x < 3; x++)
                out->px[y][kSwatches[i].x + x] = kSwatches[i].colour;
}

/* gen_table.py's ramp_drawing: the ramp layer's own colours, and where the
 * ramps come down, their ends painted on the layers below, within four
 * pixels. */
static void RubyRampDrawing(Work *w, Layer *out)
{
    static const int kNear[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    for (int y = 0; y < BOARD_H; y++)
        for (int x = 0; x < BOARD_W; x++)
        {
            Rgb c = y < MAIN_LENGTH ? w->bg2.px[y][x] : NONE;
            out->px[y][x] = OneOf(c, kRampColours, COUNT(kRampColours)) ? c : NONE;
            w->mask[y][x] = out->px[y][x] != NONE ? 1 : 0;
        }
    for (int step = 1; step <= 4; step++)
        for (int y = 0; y < MAIN_LENGTH; y++)
            for (int x = 0; x < BOARD_W; x++)
            {
                if (w->mask[y][x] != step)
                    continue;
                for (int i = 0; i < 4; i++)
                {
                    int nx = x + kNear[i][0], ny = y + kNear[i][1];
                    if (nx < 0 || nx >= BOARD_W || ny < 0 || ny >= MAIN_LENGTH || w->mask[ny][nx])
                        continue;
                    Rgb c = Drawn(w, nx, ny);
                    if (OneOf(c, kRampColours, COUNT(kRampColours)))
                    {
                        w->mask[ny][nx] = (uint8_t)(step + 1);
                        out->px[ny][nx] = c;
                    }
                }
            }
}

/* build_model.py's detail_art: the colours of each raised part, apart from what
 * is around it, on a sheet of 256 x 256 (w->sheet). */
static void RubyDetails(Work *w)
{
    static const struct
    {
        int x0, y0, x1, y1, u, v;
        bool transpose;
    } kIslands[] = {
        {0, 46, 256, 172, 0, 0, false},       /* the lane */
        {41, 336, 94, 408, 54, 46, false},    /* the two lower guides */
        {146, 336, 199, 408, 109, 46, false},
        {30, 115, 81, 288, 0, 128, true},     /* west */
        {153, 109, 213, 267, 0, 182, true},   /* east */
        {67, 93, 121, 205, 176, 128, false},  /* the arch */
        {122, 90, 134, 124, 234, 130, false}, /* the fins */
        {143, 92, 155, 124, 234, 170, false},
    };
    enum { LANE, LOWER_LEFT, LOWER_RIGHT, WEST, EAST };
    static const Rgb kBlue[] = {GUIDE_TOP, GUIDE_SIDE, CABINET_WALL, WHITE, RGB(214, 231, 255), RGB(8, 132, 214)};
    static const Rgb kRed[] = {SLING_SIDE, RGB(214, 0, 57), RUBY_PINK, RGB(255, 156, 140)};
    static const int kFrom[4][2] = {{0, -1}, {0, 1}, {-1, 0}, {1, 0}}; /* dy, dx */
    Layer *ramps = &w->art, *tile = &w->piece, *sheet = &w->sheet;
    RubyRampDrawing(w, ramps);
    memset(sheet, 0, sizeof(*sheet));
    for (int i = 0; i < COUNT(kIslands); i++)
    {
        int width = kIslands[i].x1 - kIslands[i].x0, height = kIslands[i].y1 - kIslands[i].y0;
        memset(w->mask, 0, sizeof(w->mask));
        for (int y = 0; y < height; y++)
            for (int x = 0; x < width; x++)
            {
                int bx = kIslands[i].x0 + x, by = kIslands[i].y0 + y;
                Rgb c;
                if (i == LANE)
                {
                    /* The mouth of the shop stays open under its door; the
                     * rest goes on as the ramps' dark side. */
                    c = OR(ramps->px[by][bx], RAMP_SIDE);
                    if (y < 62 && x >= 207 && x < 245)
                        c = RAMP_PLATE;
                }
                else
                {
                    c = Drawn(w, bx, by);
                    if (i == EAST && bx < 183 && by > 141)
                        c = OR(w->bg2.px[by][bx], c);
                    bool own = OneOf(c, kBlue, COUNT(kBlue));
                    if (i == LOWER_LEFT || i == LOWER_RIGHT)
                        own = own || OneOf(c, kRed, COUNT(kRed));
                    if (i == EAST)
                        own = own || (c != RAMP_PLATE && OneOf(c, kRampColours, COUNT(kRampColours)));
                    if (!own)
                        continue;
                }
                tile->px[y][x] = c;
                w->mask[y][x] = 1;
            }
        /* Bleed into the bevels, never across the islands. */
        for (int pass = 0; pass < 10; pass++)
        {
            memcpy(w->mask2, w->mask, sizeof(w->mask));
            for (int d = 0; d < 4; d++)
                for (int y = 0; y < height; y++)
                    for (int x = 0; x < width; x++)
                    {
                        int sx = x + kFrom[d][1], sy = y + kFrom[d][0];
                        if (w->mask[y][x] || sx < 0 || sx >= width || sy < 0 || sy >= height || !w->mask2[sy][sx])
                            continue;
                        tile->px[y][x] = tile->px[sy][sx];
                        w->mask[y][x] = 1;
                    }
        }
        for (int y = 0; y < height; y++)
            for (int x = 0; x < width; x++)
            {
                Rgb c = w->mask[y][x] ? tile->px[y][x] : GUIDE_SIDE;
                int u = kIslands[i].u + (kIslands[i].transpose ? y : x);
                int v = kIslands[i].v + (kIslands[i].transpose ? x : y);
                sheet->px[v][u] = c;
            }
    }
}

/* sapphire.py's prepare. The raised hardware has its own geometry: its wires
 * and highlights come off the blue fascia, and nothing of them is projected on
 * the apron. */
static void SapphireCabinet(Work *w)
{
    for (int y = 0; y < MAIN_LENGTH; y++)
        for (int x = 0; x < BOARD_W; x++)
        {
            Rgb c = Drawn(w, x, y), to = c;
            if (y < 84)
            {
                Rgb seen = OR(c, SAPPHIRE_BLUE);
                int r = (int)(seen >> 16), g = seen >> 8 & 255, b = seen & 255;
                int high = r > g ? r : g, low = r < g ? r : g;
                high = high > b ? high : b;
                low = low < b ? low : b;
                if ((y < 82 && x > 155) || x >= 229)
                    to = RGB(0, 108, 214);
                else if (y < 83 && r > 65 && high - low < 40 && (x > 98 || y > 52))
                    to = y < 45 ? RGB(16, 107, 206) : SAPPHIRE_BLUE;
            }
            else if (y < 172 && ((y < 114 && x < 67) || x > 226 || (y < 106 && x > 180)))
                to = SAPPHIRE_BLUE;
            w->art.px[y][x] = to;
        }
    /* The blue goes on past the white keyline, down the chamfer: the sand and
     * the arrows' tips stay on the floor. */
    for (int y = 209; y < 311; y++)
        for (int side = 0; side < 2; side++)
        {
            bool white = false;
            for (int i = 0; i < (side ? 42 : 58); i++)
            {
                Rgb *c = &w->art.px[y][side ? 224 - i : i];
                if (*c == WHITE)
                    white = true;
                else if (white)
                    *c = RGB(0, 99, 189);
            }
        }
}

static void SapphireRock(Work *w)
{
    for (int y = 0; y < MAIN_LENGTH; y++)
        for (int x = 0; x < BOARD_W; x++)
        {
            bool gone = y >= 164 && y < 186 && x >= 147 && x < 161;
            w->art.px[y][x] = Drawn(w, gone ? 162 : x, y);
        }
}

/* ------------------------------------------------------------ the bonus boards */

typedef struct
{
    unsigned tiles, tilesSize, palette, map3, map2;
} BonusArt;

#define BONUS_ART(N, PALETTE, MAP3, MAP2)                                                                        \
    {ROM_STAGE_##N##_BOARD_BG_TILES_4BPP_LZ, ROM_STAGE_##N##_BOARD_BG_TILES_4BPP_LZ_SIZE, ROM_STAGE_##PALETTE##_GBAPAL, \
     ROM_STAGE_##N##_BOARD_##MAP3##_TILEMAP_BIN, ROM_STAGE_##N##_BOARD_##MAP2##_TILEMAP_BIN}

/* BG3 and BG2 of a bonus board. Dusclops's has only its floor and the last of
 * the introduction's palettes. */
static bool BonusLayers(Work *w, const uint8_t *rom, int table)
{
    static const BonusArt kArt[] = {
        [DUSCLOPS] = BONUS_ART(DUSCLOPS_DUSCLOPS, DUSCLOPS_ANIM_FRAME_20, BG3, BG3),
        [KECLEON] = BONUS_ART(KECLEON_KECLEON, KECLEON_KECLEON_BOARD, BG3, BG2),
        [KYOGRE] = BONUS_ART(KYOGRE_KYOGRE, KYOGRE_KYOGRE_BOARD, BG3, BG2),
        [GROUDON] = BONUS_ART(GROUDON_GROUDON, GROUDON_GROUDON_LAVA, BG3, BG2),
        [RAYQUAZA] = BONUS_ART(RAYQUAZA_RAYQUAZA, RAYQUAZA_RAYQUAZA_BOARD, BG3, BG2),
        [SPHEAL] = BONUS_ART(SPHEAL_SPHEAL, SPHEAL_SPHEAL_BOARD, BGWATER, BG),
    };
    const BonusArt *a = &kArt[table];
    if (!Unpack(rom + a->tiles, a->tilesSize, w->tiles[0], TILE_BYTES))
        return false;
    Rgb pal[256] = {0};
    if (table == DUSCLOPS)
    {
        static const unsigned kFrames[] = {
            ROM_STAGE_DUSCLOPS_ANIM_FRAME_20_GBAPAL, ROM_STAGE_DUSCLOPS_ANIM_FRAME_21_GBAPAL,
            ROM_STAGE_DUSCLOPS_ANIM_FRAME_22_GBAPAL, ROM_STAGE_DUSCLOPS_ANIM_FRAME_23_GBAPAL,
            ROM_STAGE_DUSCLOPS_ANIM_FRAME_24_GBAPAL};
        for (int i = 0; i < COUNT(kFrames); i++)
            Palette(pal + 16 * i, rom + kFrames[i], 32);
    }
    else
        Palette(pal, rom + a->palette, 512);
    int rows = table == RAYQUAZA ? 64 : 32;
    Compose(&w->bg3, rom + a->map3, rows, w->tiles[0], NULL, NULL, pal);
    if (table != DUSCLOPS)
        Compose(&w->bg2, rom + a->map2, rows, w->tiles[0], NULL, NULL, pal);
    return true;
}

enum { SMALL_LENGTH = 216, LEGEND_LENGTH = 256 };

#define MOSS RGB(15, 169, 138)

/* kecleon.py's prepare: the sand and the turf without the trees, the ropes and
 * their shadows, which are models. */
static void KecleonGround(Work *w)
{
    Layer *art = &w->art;
    for (int y = 0; y < SMALL_LENGTH; y++)
        for (int x = 0; x < BOARD_W; x++)
        {
            Rgb c = OR(OR(w->bg2.px[y][x], w->bg3.px[y][x]), MOSS);
            int r = (int)(c >> 16), g = c >> 8 & 255, b = c & 255;
            bool sand = r > 220 && g > 120 && b < 160;
            bool water = x >= 108 && x <= 158 && y >= 84 && y <= 117 && b > 180;
            bool turf = r < 35 && g > 105 && b > 80 && g > b;
            art->px[y][x] = sand || water || turf ? c : MOSS;
        }
    for (int y = 58; y < 84; y++)
        for (int x = 179; x < 204; x++)
            art->px[y][x] = RGB(255, 209, 94);
    for (int y = 82; y < 113; y++)
        memmove(&art->px[y][54], &art->px[y][29], 26 * sizeof(Rgb));
    for (int y = 20; y < 53; y++)
        for (int x = 99; x < 161; x++)
            art->px[y][x] = art->px[y][163];
    for (int y = 182; y < 193; y++)
        for (int x = 88; x < 152; x++)
            art->px[y][x] = RGB(235, 144, 61);
}

/* The four boards whose first sheet is a picture of ours down to the board's
 * end: past it there is the board's last row, as gen_table.py cleans it (its
 * walls in one colour each). Where those walls are comes from the collision
 * map; here, from the result. */
static void LegendEdge(Work *w, int table)
{
    enum { LEFT = 91, RIGHT = 149, GUIDE = 160 };
    static const struct { Rgb wall, guide; } kWalls[] = {
        [KYOGRE] = {RGB(107, 66, 41), RGB(72, 148, 242)},
        [GROUDON] = {RGB(132, 90, 41), RGB(132, 90, 41)},
        [RAYQUAZA] = {RGB(72, 148, 242), RGB(72, 148, 242)},
        [SPHEAL] = {RGB(72, 148, 242), RGB(72, 148, 242)},
    };
    memset(&w->art, 0, sizeof(w->art)); /* (the rows above are not seen) */
    for (int y = LEGEND_LENGTH - 2; y < LEGEND_LENGTH; y++)
        for (int x = 0; x < BOARD_W; x++)
        {
            Rgb c = OR(w->bg2.px[y][x], w->bg3.px[y][x]);
            if (x < LEFT || x >= GUIDE)
                c = kWalls[table].wall;
            else if (x >= RIGHT)
                c = kWalls[table].guide;
            /* The end of a slide's shade, too thin to be taken for a guide. */
            if (table == SPHEAL && x >= GUIDE && x < GUIDE + y - 252)
                c = RGB(132, 173, 255);
            w->art.px[y][x] = c;
        }
}

/* -------------------------------------------------------------- the lettering */

/* machine.py's print_art: the title screen's logo, and where its striped
 * background is, the light behind it (ours, already on the sheet). The stripes
 * are followed in from the edges, to keep the white inside the letters. */
static void Logo(Work *w, const uint8_t *rom, uint16_t *sheet)
{
    const uint8_t *tiles = rom + ROM_TITLESCREEN_TITLESCREEN_BG_8BPP;
    const uint8_t *map = rom + ROM_TITLESCREEN_TITLESCREEN_BG_TILEMAP_BIN;
    const uint8_t *pal = rom + ROM_TITLESCREEN_TITLESCREEN_BG_GBAPAL;
    uint8_t(*sky)[LOGO_W] = w->sky, (*stripe)[BOARD_W] = w->mask;
    for (int y = 0; y < LOGO_H; y++)
        for (int x = 0; x < LOGO_W; x++)
        {
            /* 120 rows of the first 126, rounded to the nearest. */
            int sy = (2 * y * 125 + 119) / (2 * 119), sx = x + 20;
            unsigned t = U16(map + (sy / 8 * 32 + sx / 8) * 2) & 1023;
            unsigned i = tiles[(t * 64 + (unsigned)(sy % 8 * 8 + sx % 8)) % ROM_TITLESCREEN_TITLESCREEN_BG_8BPP_SIZE];
            stripe[y][x] = i == 129 || i == 116 || i == 239;
            sky[y][x] = stripe[y][x] && (y == 0 || x == 0 || x == LOGO_W - 1);
            w->logo[y][x] = Pack(ColourScaled(U16(pal + i * 2)));
        }
    /* 160 steps, each one pixel down, up, right and left: walked against the
     * step, so that it does not run ahead of itself. */
    for (int step = 0; step < 160; step++)
    {
        for (int y = LOGO_H - 1; y > 0; y--)
            for (int x = 0; x < LOGO_W; x++)
                sky[y][x] |= sky[y - 1][x] & stripe[y][x];
        for (int y = 0; y < LOGO_H - 1; y++)
            for (int x = 0; x < LOGO_W; x++)
                sky[y][x] |= sky[y + 1][x] & stripe[y][x];
        for (int y = 0; y < LOGO_H; y++)
        {
            for (int x = LOGO_W - 1; x > 0; x--)
                sky[y][x] |= sky[y][x - 1] & stripe[y][x];
            for (int x = 0; x < LOGO_W - 1; x++)
                sky[y][x] |= sky[y][x + 1] & stripe[y][x];
        }
    }
    for (int y = 0; y < LOGO_H; y++)
        for (int x = 0; x < LOGO_W; x++)
            if (!sky[y][x])
                sheet[(PANEL_TOP + y) * SHEET_W + x] = w->logo[y][x];
}

/* The logo again, smaller, on a bonus board's backglass. */
static void SmallLogo(const Work *w, uint16_t *panel, int top, int rows, int cols, bool nearest)
{
    for (int y = 0; y < rows; y++)
        for (int x = 0; x < cols; x++)
        {
            int sy = nearest ? (2 * y * (LOGO_H - 1) + rows - 1) / (2 * (rows - 1)) : y * (LOGO_H - 1) / (rows - 1);
            int sx = nearest ? (2 * x * (LOGO_W - 1) + cols - 1) / (2 * (cols - 1)) : x * (LOGO_W - 1) / (cols - 1);
            if (!w->sky[sy][sx])
                panel[(top + y) * SHEET_W + x] = w->logo[sy][sx];
        }
}

/* machine.py's bonus_backglass: the portrait, 48 x 32 in six blocks of four
 * tiles, at twice its size. */
static void Portrait(const uint8_t *rom, int table, uint16_t *panel)
{
#define PORTRAIT(N) {ROM_MON_PORTRAITS_##N##_PORTRAIT_4BPP, ROM_MON_PORTRAITS_##N##_PORTRAIT_GBAPAL}
    static const struct { unsigned tiles, palette; } kArt[] = {
        [DUSCLOPS] = PORTRAIT(DUSCLOPS), [KYOGRE] = PORTRAIT(KYOGRE),     [GROUDON] = PORTRAIT(GROUDON),
        [RAYQUAZA] = PORTRAIT(RAYQUAZA), [SPHEAL] = PORTRAIT(SPHEAL),
    };
#undef PORTRAIT
    const uint8_t *tiles = rom + kArt[table].tiles;
    unsigned clear = Pixel4(tiles, 0, 0);
    for (int y = 0; y < 64; y++)
        for (int x = 0; x < 96; x++)
        {
            int px = x / 2, py = y / 2;
            int tile = (py / 16 * 3 + px / 16) * 4 + py / 8 % 2 * 2 + px / 8 % 2;
            unsigned i = Pixel4(tiles + tile * 32, px % 8, py % 8);
            if (i != clear)
                panel[(28 + y) * SHEET_W + 104 + x] = Pack(Colour(U16(rom + kArt[table].palette + i * 2)));
        }
}

/* kecleon.py's: the catch sprite, 48 x 48 in four hardware objects, at 94 x 94. */
static void KecleonSprite(const uint8_t *rom, uint16_t *panel)
{
    const uint8_t *tiles = rom + ROM_MON_CATCH_SPRITES_CATCH_MON_58_KECLEON_0_4BPP;
    Rgb clear = 0;
    for (int y = 0; y < 94; y++)
        for (int x = 0; x < 94; x++)
        {
            int px = (2 * x * 47 + 93) / (2 * 93), py = (2 * y * 47 + 93) / (2 * 93);
            int tx = px / 8, ty = py / 8;
            int tile = ty < 4 ? (tx < 4 ? ty * 4 + tx : 16 + ty * 2 + tx - 4)
                              : (tx < 4 ? 24 + (ty - 4) * 4 + tx : 32 + (ty - 4) * 2 + tx - 4);
            unsigned i = Pixel4(tiles + tile * 32, px % 8, py % 8);
            Rgb c = ColourScaled(U16(rom + ROM_MON_CATCH_SPRITES_CATCH_MON_58_KECLEON_0_GBAPAL + i * 2));
            if (!x && !y)
                clear = c;
            if (c != clear)
                panel[(10 + y) * SHEET_W + 106 + x] = Pack(c);
        }
}

/* ------------------------------------------------------------------ the tables */

int NxRomCabinets_RampRows(int table)
{
    if (table < 0 || table >= NX_ROM_CABINET_COUNT)
        return 0;
    return table == RUBY ? NX_ROM_CABINET_RUBY_RAMP_ROWS : NX_ROM_CABINET_RAMP_ROWS;
}

static bool Make(Work *w, const uint8_t *rom, int table, uint16_t *top, uint16_t *rampTop)
{
    /* The rows our pictures take. They have blacks of their own, which are 0
     * too: the game's drawing begins below them. */
    enum { PICTURE = 512, KECLEON_PICTURE = 432, KECLEON_SHARP = 448 };
    if (!(table <= SAPPHIRE ? MainLayers(w, rom, table) : BonusLayers(w, rom, table)))
        return false;
    switch (table)
    {
    case RUBY:
        RubyCabinet(w, rom);
        RedrawBoard(w, &w->art, MAIN_LENGTH, RUBY_PINK, top, 0);
        RubyDetails(w);
        Twice(w, &w->sheet, 256, 256);
        Redraw(w, 256, 256, rampTop, 0, NX_ROM_CABINET_RUBY_RAMP_ROWS, 0);
        break;
    case SAPPHIRE:
        SapphireCabinet(w);
        RedrawBoard(w, &w->art, MAIN_LENGTH, SAPPHIRE_BLUE, top, 0);
        SapphireRock(w);
        RedrawBoard(w, &w->art, MAIN_LENGTH, MostCommon(&w->art, MAIN_LENGTH), rampTop, 0);
        break;
    case DUSCLOPS:
        RedrawBoard(w, &w->bg3, SMALL_LENGTH, RGB(9, 21, 69), top, 0);
        break;
    case KECLEON:
        /* Our ground is over the sheet's first rows. The game's is kept for
         * "Sharp" below it, where the sheet only repeats its last row. */
        KecleonGround(w);
        FillBoard(w, &w->art, SMALL_LENGTH, MOSS);
        Redraw(w, BOARD_W, BOARD_H, top, 0, KECLEON_PICTURE, KECLEON_SHARP);
        Redraw(w, BOARD_W, BOARD_H, top, KECLEON_PICTURE, KECLEON_SHARP, 0);
        Redraw(w, BOARD_W, BOARD_H, top, KECLEON_SHARP + KECLEON_PICTURE, 2 * BOARD_H, 0);
        break;
    default:
        LegendEdge(w, table);
        RedrawBoard(w, &w->art, LEGEND_LENGTH, 0, top, PICTURE); /* (nothing transparent left) */
        if (table == RAYQUAZA)
        {
            /* The tower, unfiltered: the lower half of its layer. */
            for (int y = 0; y < PICTURE; y++)
                for (int x = 0; x < SHEET_W; x++)
                    rampTop[y * SHEET_W + x] = Pack(OR(w->bg2.px[256 + y / 2][x / 2], 0));
            memmove(w->bg2.px, w->bg2.px[256], 256 * sizeof(w->bg2.px[0]));
            w->bg3 = w->bg2;
        }
        RedrawBoard(w, &w->bg3, LEGEND_LENGTH, MostCommon(&w->bg3, LEGEND_LENGTH), rampTop,
                    table == GROUDON || table == RAYQUAZA ? PICTURE : 0);
        break;
    }
    Logo(w, rom, top);
    uint16_t *panel = rampTop + PANEL_TOP * SHEET_W;
    if (table == KECLEON)
    {
        SmallLogo(w, panel, 18, 72, 119, false);
        KecleonSprite(rom, panel);
    }
    else if (table > SAPPHIRE)
    {
        SmallLogo(w, panel, 25, 70, 116, true);
        Portrait(rom, table, panel);
    }
    return true;
}

bool NxRomCabinets_Make(const uint8_t *rom, int table, const NxCabinetArt *ours, uint16_t *top, uint16_t *rampTop)
{
    int rampRows = NxRomCabinets_RampRows(table);
    if (!rom || !ours || !ours->top || !ours->rampTop || !top || !rampTop || !rampRows)
        return false;
    Work *w = malloc(sizeof(*w));
    if (!w)
        return false;
    if (top != ours->top)
        memcpy(top, ours->top, (size_t)SHEET_W * NX_ROM_CABINET_TOP_ROWS * 2);
    if (rampTop != ours->rampTop)
        memcpy(rampTop, ours->rampTop, (size_t)SHEET_W * (size_t)rampRows * 2);
    bool made = Make(w, rom, table, top, rampTop);
    free(w);
    return made;
}
