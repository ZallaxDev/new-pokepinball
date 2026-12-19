/* nx_rom_tables.h: the 3D tables' floors, painted shadows, ramp heights and
 * flippers, from the player's ROM.
 *
 * A port of 3ds_port/tools/board/ (gen_table.py and what it uses), which
 * explains what each step is for; here the notes are about getting the very
 * same bits. tools/rom_check/check_tables.c compares the two.
 *
 * - Where Python takes the most common colour, ties go to the one seen first:
 *   Tally keeps that order.
 * - Python's sets are only ever tested or grown whole (a flood's result does
 *   not depend on where it starts), so here they are maps of flags. The one
 *   walk whose order shows (model_floor's fill) starts from a list in Python.
 * - Every distance is compared as the integer it is the square root of where
 *   it can be; the few sums of roots add as Python's sum() does (Sum).
 * - A product that is then added goes through Mul: compilers for ARM join the
 *   two in one instruction that rounds once instead of twice (halving, and
 *   other powers of two, are exact either way). So no compiler flag is needed,
 *   and -ffast-math may not be used. */
#include "nx_rom_tables.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "rom_assets.h"

enum
{
    WIDTH = 256,
    ROWS = NX_ROM_TABLE_ROWS,
    MAP = ROWS * WIDTH,     /* pixels of the longest board */
    HALF_WIDTH = 2 * WIDTH, /* the collision maps' samples: half-pixels */
    PAGE_ROWS = 512,
    HALF_MAP = 2 * PAGE_ROWS * HALF_WIDTH,
    CELL = NX_ROM_TABLE_RAMP_CELL,
    COLUMNS = NX_ROM_TABLE_RAMP_COLUMNS,
    CELL_ROWS = NX_ROM_TABLE_RAMP_ROWS,
    TILE_BYTES = 32,
    TILES_SIZE = 32768, /* a tile set, unpacked */

    /* gen_table.py's constants, under its names. */
    RADIUS = 14, /* the ball's, half-pixels */
    FLOOR_EDGE = 10,
    BALL_EDGE = 8,
    RAMP_SIDE = 4,
    CABINET_PAINT = 18,
    EDGE_LOOK = 6,
    LANE_X = 225,
    RAMP_REACH = 10,
    DRAWING_REACH = 4,
    FIELD_MIN = 8000,
    BASE_MIN = 2500,
    CABINET_HEIGHT = 24,
    WALL_HEIGHT = 16,
    RAMP_SMOOTH = 6,
    RAMP_RISE = 36,
    TRIGGER_UP = 2,
    TRIGGER_DOWN = 3,
};
#define RAMP_TOP 32.0
#define RAMP_CLEARANCE 5.0

_Static_assert(sizeof(NxRomTable) == 16 + 512 * 256 * 2 + NX_ROM_TABLE_SHADOW_PAIRS * 6 + MAP + CELL_ROWS * COLUMNS + MAP,
               "NxRomTable has padding");

typedef struct
{
    uint32_t at, size;
} Blob;

#define BLOB(name) {ROM_##name, ROM_##name##_SIZE}
#define PAGE(name) {BLOB(COLLISION_##name##_TILEDATA_BIN), BLOB(COLLISION_##name##_TYPEDATA_BIN)}

typedef struct
{
    Blob tiles, types;
} CollisionPage;

typedef struct
{
    int length, floorEnd, floorPages, rampPages;
    CollisionPage floor[2], ramps[2];
    /* A main board: its layers' tile sets; a bonus one: top, for both layers. */
    Blob palette, top, bottom, extra, ramp;
    Blob bg3, bg2, bg1;
} Board;

static const Blob sTimerPalette = BLOB(STAGE_MAIN_DEFAULT_TIMER_GBAPAL);

#define BONUS(length, collision, palette, tiles, bg3, bg2) \
    {length, length, 1, 0, {PAGE(collision)}, {{{0, 0}, {0, 0}}}, BLOB(palette), BLOB(tiles), {0, 0}, {0, 0}, {0, 0}, \
     BLOB(bg3), BLOB(bg2), {0, 0}}

static const Board sBoards[NX_ROM_TABLE_COUNT] = {
    {472, 448, 2, 1, {PAGE(RUBY_BOARDTOP_NORMAL), PAGE(RUBY_BOARDBOTTOM)}, {PAGE(RUBY_TOPRAMPS)},
     BLOB(STAGE_RUBY_RUBY_BOARD_GBAPAL), BLOB(STAGE_RUBY_RUBY_BOARD_BGTOP_TILES_4BPP_LZ),
     BLOB(STAGE_RUBY_RUBY_BOARD_BGBOTTOM_TILES_4BPP_LZ), BLOB(STAGE_RUBY_RUBY_BOARD_BG1_TILES_4BPP),
     BLOB(STAGE_RUBY_RUBY_BOARD_BGRAMP_TILES_4BPP_LZ), BLOB(STAGE_RUBY_RUBY_BOARD_BG3_TILEMAP_BIN),
     BLOB(STAGE_RUBY_RUBY_BOARD_RAMP_TILEMAP_BIN), BLOB(STAGE_RUBY_RUBY_BOARD_BG1_TILEMAP_BIN)},
    {472, 448, 2, 2, {PAGE(SAPPHIRE_BOARDTOP), PAGE(SAPPHIRE_BOARDBOTTOM)},
     {PAGE(SAPPHIRE_TOPRAMP), PAGE(SAPPHIRE_HATCHEXITRAMP)},
     BLOB(STAGE_SAPPHIRE_SAPPHIRE_BOARD_GBAPAL), BLOB(STAGE_SAPPHIRE_SAPPHIRE_BOARD_BGTOP_TILES_4BPP_LZ),
     BLOB(STAGE_SAPPHIRE_SAPPHIRE_BOARD_BGBOTTOM_TILES_4BPP_LZ), BLOB(STAGE_SAPPHIRE_SAPPHIRE_BOARD_BG1_TILES_4BPP),
     BLOB(STAGE_SAPPHIRE_SAPPHIRE_BOARD_BGRAMP_TILES_4BPP_LZ), BLOB(STAGE_SAPPHIRE_SAPPHIRE_BOARD_BG3_TILEMAP_BIN),
     BLOB(STAGE_SAPPHIRE_SAPPHIRE_BOARD_BGRAMP_TILEMAP_BIN), BLOB(STAGE_SAPPHIRE_SAPPHIRE_BOARD_BG1_TILEMAP_BIN)},
    BONUS(216, DUSCLOPS_BOARD, STAGE_DUSCLOPS_DUSCLOPS_BOARD_GBAPAL, STAGE_DUSCLOPS_DUSCLOPS_BOARD_BG_TILES_4BPP_LZ,
          STAGE_DUSCLOPS_DUSCLOPS_BOARD_BG3_TILEMAP_BIN, STAGE_DUSCLOPS_DUSCLOPS_BOARD_BG2_TILEMAP_BIN),
    BONUS(216, KECLEON_BOARD, STAGE_KECLEON_KECLEON_BOARD_GBAPAL, STAGE_KECLEON_KECLEON_BOARD_BG_TILES_4BPP_LZ,
          STAGE_KECLEON_KECLEON_BOARD_BG3_TILEMAP_BIN, STAGE_KECLEON_KECLEON_BOARD_BG2_TILEMAP_BIN),
    BONUS(256, KYOGRE_BOARD, STAGE_KYOGRE_KYOGRE_BOARD_GBAPAL, STAGE_KYOGRE_KYOGRE_BOARD_BG_TILES_4BPP_LZ,
          STAGE_KYOGRE_KYOGRE_BOARD_BG3_TILEMAP_BIN, STAGE_KYOGRE_KYOGRE_BOARD_BG2_TILEMAP_BIN),
    /* Groudon's basin has Kyogre's walls. */
    BONUS(256, KYOGRE_BOARD, STAGE_GROUDON_GROUDON_LAVA_GBAPAL, STAGE_GROUDON_GROUDON_BOARD_BG_TILES_4BPP_LZ,
          STAGE_GROUDON_GROUDON_BOARD_BG3_TILEMAP_BIN, STAGE_GROUDON_GROUDON_BOARD_BG2_TILEMAP_BIN),
    BONUS(256, RAYQUAZA_BOARD, STAGE_RAYQUAZA_RAYQUAZA_BOARD_GBAPAL, STAGE_RAYQUAZA_RAYQUAZA_BOARD_BG_TILES_4BPP_LZ,
          STAGE_RAYQUAZA_RAYQUAZA_BOARD_BG3_TILEMAP_BIN, STAGE_RAYQUAZA_RAYQUAZA_BOARD_BG2_TILEMAP_BIN),
    BONUS(256, SPHEAL_BOARD, STAGE_SPHEAL_SPHEAL_BOARD_GBAPAL, STAGE_SPHEAL_SPHEAL_BOARD_BG_TILES_4BPP_LZ,
          STAGE_SPHEAL_SPHEAL_BOARD_BGWATER_TILEMAP_BIN, STAGE_SPHEAL_SPHEAL_BOARD_BG_TILEMAP_BIN),
};

typedef struct
{
    uint8_t r, g, b;
} Rgb;

/* Colours are numbered in the order Python sorts them (by r, g, b) from 1;
 * 0 is see-through (None). A set of colours is a flag per number. */
enum { COLOURS = 257 };
typedef bool ColourSet[COLOURS];

static const Rgb kRampColours[] = {{255, 165, 8}, {16, 90, 8}, {24, 189, 24}, {214, 255, 214}, {41, 222, 33}, {8, 156, 16}};
static const Rgb kRampPaintToo[] = {{214, 123, 8}, {181, 99, 8}};
static const Rgb kRampShading[] = {{66, 90, 90}, {41, 222, 33}, {214, 255, 214}, {24, 189, 24}, {8, 156, 16}, {16, 90, 8}};
static const Rgb kPocketColours[] = {{0, 99, 189}, {24, 57, 132}};
static const Rgb kLaneColours[] = {{255, 165, 8}, {214, 123, 8}, {214, 0, 57}};
static const Rgb kNoColour = {200, 80, 90}; /* where there is nothing to take one from */

/* x0, y0, x1, y1 */
static const int kLauncher[4] = {231, 376, 252, 416};
static const int kKickbackHoles[2][4] = {{20, 384, 40, 405}, {198, 384, 218, 405}};
enum { BALL_SEED_X = 128, BALL_SEED_Y = 300, MART_X = 213, MART_Y = 62, MART_RADIUS = 27 };

typedef struct
{
    const uint8_t *rom;
    const Board *board;
    bool main, ruby;
    int length, floorEnd;
    NxRomTable *out;

    uint8_t tiles[4][TILES_SIZE];
    Rgb colours[COLOURS];
    int colourCount; /* the see-through one too */
    uint8_t ids[256]; /* the palette's entries' numbers */
    uint8_t bg3[512 * WIDTH], bg2[512 * WIDTH], bg1[512 * WIDTH], drawn[512 * WIDTH];
    /* The collision maps' types, half-pixels. */
    uint8_t floorTypes[HALF_MAP], rampTypes[HALF_MAP];

    /* Room for Distance and the floods, and half-pixel maps in passing. */
    int32_t queue[HALF_MAP], squared[HALF_MAP], squared2[HALF_MAP];
    int32_t columnDistance[HALF_MAP];
    uint8_t half[HALF_MAP], half2[HALF_MAP];

    double walls[MAP], cabinet[MAP], channel[MAP], whole[MAP];
    float clearance[MAP]; /* hundredths of a pixel, whole numbers */
    uint8_t outer[MAP], play[MAP], keep[MAP], paintedRamps[MAP], rampsDrawn[MAP], byRamps[MAP], nearCabinet[MAP];
    uint8_t faces[MAP], wire[MAP], isStatic[MAP], fill[MAP], seen[MAP], flags[MAP], holeOf[MAP], under[MAP];
    int8_t depth[MAP];
    int32_t steps[MAP];
    uint8_t edge[MAP];
    ColourSet wallPaint, raised, pieces, shadow, rampSet;
    uint8_t shadeOf[COLOURS]; /* painted_shadows: the lit colour, or itself */
    uint8_t lit[COLOURS];     /* floor_fields' shadows, the same way */

    uint8_t mask[CELL_ROWS * COLUMNS], seeds[CELL_ROWS * COLUMNS];
    int32_t entries[CELL_ROWS * COLUMNS], exits[CELL_ROWS * COLUMNS];
    double raw[CELL_ROWS * COLUMNS];
} Work;

static const int kSteps4[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};

static int Min(int a, int b) { return a < b ? a : b; }
static int Max(int a, int b) { return a > b ? a : b; }
static double Clamp(double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }

static double Mul(double a, double b)
{
    volatile double product = a * b;
    return product;
}

/* Python's round(): halves to the even number (rint in the default mode). */
static int Round(double v) { return (int)rint(v); }

/* Python's sum() of floats (since 3.12): with the rounding errors kept apart
 * and added at the end. */
static double Sum(const double *v, int count)
{
    volatile double total = v[0], lost = 0;

    for (int i = 1; i < count; i++)
    {
        volatile double t = total + v[i];
        if (fabs(total) >= fabs(v[i]))
            lost += (total - t) + v[i];
        else
            lost += (v[i] - t) + total;
        total = t;
    }
    return total + lost;
}

/* round(v, 2) as hundredths: v * 100 may land on a half by its own rounding,
 * so what it lost decides there. */
static int Hundredths(double v)
{
    double product = Mul(v, 100), lost = fma(v, 100, -product), whole = floor(product), part = product - whole;

    if (part == 0.5 && lost != 0)
        return (int)whole + (lost > 0);
    return Round(product);
}

/* ── Colours ────────────────────────────────────────────────────────────── */

static int Compare(Rgb a, Rgb b)
{
    return a.r != b.r ? a.r - b.r : a.g != b.g ? a.g - b.g : a.b - b.b;
}

/* A colour's number, or -1 if the board does not have it. */
static int Find(const Work *w, int r, int g, int b)
{
    for (int i = 1; i < w->colourCount; i++)
        if (w->colours[i].r == r && w->colours[i].g == g && w->colours[i].b == b)
            return i;
    return -1;
}

static void AddColours(const Work *w, ColourSet set, const Rgb *list, unsigned count)
{
    for (unsigned i = 0; i < count; i++)
    {
        int id = Find(w, list[i].r, list[i].g, list[i].b);
        if (id > 0)
            set[id] = true;
    }
}
#define ADD_COLOURS(w, set, list) AddColours(w, set, list, sizeof(list) / sizeof(list[0]))

static uint16_t Pack(Rgb c)
{
    return (uint16_t)((c.r >> 3) << 11 | (c.g >> 3) << 6 | (c.b >> 3) << 1);
}

/* How many times each colour was seen, and which came first. */
typedef struct
{
    int n[COLOURS];
    uint8_t order[COLOURS];
    int count;
} Tally;

static void TallyAdd(Tally *t, uint8_t id)
{
    if (t->n[id]++ == 0)
        t->order[t->count++] = id;
}

static void TallyClear(Tally *t)
{
    for (int i = 0; i < t->count; i++)
        t->n[t->order[i]] = 0;
    t->count = 0;
}

/* The most common colour, the first seen of them (0: nothing was). */
static uint8_t TallyBest(const Tally *t)
{
    uint8_t best = 0;

    for (int i = 0; i < t->count; i++)
        if (i == 0 || t->n[t->order[i]] > t->n[best])
            best = t->order[i];
    return best;
}

static double Spread(const double v[3])
{
    double lo = v[0], hi = v[0];

    for (int i = 1; i < 3; i++)
    {
        lo = v[i] < lo ? v[i] : lo;
        hi = v[i] > hi ? v[i] : hi;
    }
    return hi - lo;
}

/* Whether each channel of dark is lo-hi of light's, and how unevenly. */
static bool IsShade(Rgb dark, Rgb light, double lo, double hi, double *spread)
{
    double ratios[3] = {(double)dark.r / light.r, (double)dark.g / light.g, (double)dark.b / light.b};

    for (int i = 0; i < 3; i++)
        if (!(ratios[i] >= lo && ratios[i] <= hi))
            return false;
    *spread = Spread(ratios);
    return *spread < 0.25;
}

/* ── The ROM's art and collision maps ───────────────────────────────────── */

static int Read16(const uint8_t *p) { return p[0] | p[1] << 8; }

/* A tile set as the GBA's BIOS unpacks it (LZ77), or as it is. */
static bool Unpack(const Work *w, Blob blob, bool packed, uint8_t *out)
{
    const uint8_t *in = w->rom + blob.at, *end = in + blob.size;
    unsigned size, done = 0;

    if (!packed)
    {
        memcpy(out, in, blob.size < TILES_SIZE ? blob.size : TILES_SIZE);
        return true;
    }
    if (blob.size < 4 || in[0] != 0x10)
        return false;
    size = in[1] | in[2] << 8 | (unsigned)in[3] << 16;
    if (size > TILES_SIZE)
        return false;
    in += 4;
    while (done < size)
    {
        if (in >= end)
            return false;
        unsigned flags = *in++;
        for (int bit = 7; bit >= 0 && done < size; bit--)
        {
            if (!(flags >> bit & 1))
            {
                if (in >= end)
                    return false;
                out[done++] = *in++;
                continue;
            }
            if (end - in < 2)
                return false;
            unsigned length = (in[0] >> 4) + 3, back = ((in[0] & 15u) << 8 | in[1]) + 1;
            in += 2;
            if (back > done)
                return false;
            for (; length > 0 && done < size; length--, done++)
                out[done] = out[done - back];
        }
    }
    return true;
}

static void LoadPalette(Work *w)
{
    uint8_t data[512] = {0};
    unsigned size = w->board->palette.size;

    if (size > sizeof(data))
        size = sizeof(data);
    memcpy(data, w->rom + w->board->palette.at, size);
    if (w->main)
        memcpy(data + size, w->rom + sTimerPalette.at,
               sTimerPalette.size < sizeof(data) - size ? sTimerPalette.size : sizeof(data) - size);

    Rgb rgb[256];
    w->colourCount = 1;
    for (int i = 0; i < 256; i++)
    {
        int c = Read16(data + 2 * i), r = c & 31, g = c >> 5 & 31, b = c >> 10 & 31, at;
        rgb[i] = (Rgb){(uint8_t)(r << 3 | r >> 2), (uint8_t)(g << 3 | g >> 2), (uint8_t)(b << 3 | b >> 2)};
        if (i % 16 == 0 || Find(w, rgb[i].r, rgb[i].g, rgb[i].b) > 0)
            continue; /* (each bank's first is see-through) */
        for (at = w->colourCount++; at > 1 && Compare(w->colours[at - 1], rgb[i]) > 0; at--)
            w->colours[at] = w->colours[at - 1];
        w->colours[at] = rgb[i];
    }
    for (int i = 0; i < 256; i++)
        w->ids[i] = i % 16 ? (uint8_t)Find(w, rgb[i].r, rgb[i].g, rgb[i].b) : 0;
}

/* A layer as the GBA draws it, over what the picture has. streamed: the main
 * boards' playfield, whose tiles under 704 are the row's own (all_board_setup.c). */
static void Compose(Work *w, Blob map, int rows, int tileSet, bool streamed, uint8_t *image)
{
    for (int r = 0; r < rows; r++)
        for (int c = 0; c < 32; c++)
        {
            int entry = Read16(w->rom + map.at + 2 * (r * 32 + c)), tile = entry & 1023, set = tileSet;
            if (streamed && tile < 704)
            {
                set = r < 32 ? 0 : 1;
                tile = (r % 32) * 32 + tile % 32;
            }
            const uint8_t *data = w->tiles[set] + tile * TILE_BYTES;
            for (int y = 0; y < 8; y++)
                for (int x = 0; x < 8; x++)
                {
                    int xx = entry & 1024 ? 7 - x : x, yy = entry & 2048 ? 7 - y : y;
                    int index = data[yy * 4 + xx / 2] >> (4 * (xx & 1)) & 15;
                    if (index)
                        image[(r * 8 + y) * WIDTH + c * 8 + x] = w->ids[(entry >> 12) * 16 + index];
                }
        }
}

static bool LoadArt(Work *w)
{
    const Board *b = w->board;

    LoadPalette(w);
    if (!Unpack(w, b->top, true, w->tiles[0]))
        return false;
    if (!w->main)
    {
        Compose(w, b->bg3, 32, 0, false, w->bg3);
        Compose(w, b->bg2, 32, 0, false, w->bg3); /* one picture: BG2 over BG3 */
        return true;
    }
    if (!Unpack(w, b->bottom, true, w->tiles[1]) || !Unpack(w, b->extra, false, w->tiles[2])
        || !Unpack(w, b->ramp, true, w->tiles[3]))
        return false;
    Compose(w, b->bg3, 64, 2, true, w->bg3);
    Compose(w, b->bg2, 64, 3, false, w->bg2);
    Compose(w, b->bg1, 64, 2, false, w->bg1);
    ADD_COLOURS(w, w->rampSet, kRampColours);
    /* What is drawn, without the ramps. */
    for (int i = 0; i < 512 * WIDTH; i++)
        w->drawn[i] = w->bg2[i] && !w->rampSet[w->bg2[i]] ? w->bg2[i] : w->bg1[i] ? w->bg1[i] : w->bg3[i];
    for (int i = 0; i < MAP; i++)
        w->rampsDrawn[i] = w->rampSet[w->bg2[i]];
    return true;
}

static void LoadCollision(const Work *w, const CollisionPage *pages, int count, uint8_t *types)
{
    for (int p = 0; p < count; p++)
        for (int y = 0; y < PAGE_ROWS; y++)
            for (int x = 0; x < HALF_WIDTH; x++)
            {
                uint32_t tile = (uint32_t)Read16(w->rom + pages[p].tiles.at + 2 * (y / 8 * 64 + x / 8));
                uint32_t i = tile * 64 + (uint32_t)(y % 8 * 8 + x % 8);
                types[(p * PAGE_ROWS + y) * HALF_WIDTH + x] = i < pages[p].types.size ? w->rom[pages[p].types.at + i] : 0;
            }
}

/* ── Floods and distances ───────────────────────────────────────────────── */

/* Grows `region` from its `count` cells in w->queue through `open` ones. */
static void Flood(Work *w, uint8_t *region, const uint8_t *open, int width, int height, int count, bool corners)
{
    for (int head = 0; head < count; head++)
    {
        int x = w->queue[head] % width, y = w->queue[head] / width;
        for (int dy = -1; dy <= 1; dy++)
            for (int dx = -1; dx <= 1; dx++)
            {
                int nx = x + dx, ny = y + dy, j = ny * width + nx;
                if ((!corners && dx && dy) || nx < 0 || nx >= width || ny < 0 || ny >= height || region[j] || !open[j])
                    continue;
                region[j] = 1;
                w->queue[count++] = j;
            }
    }
}

/* The free samples joined to one of them. */
static void FloodFrom(Work *w, uint8_t *region, const uint8_t *open, int width, int height, int start)
{
    memset(region, 0, (size_t)width * (size_t)height);
    region[start] = 1;
    w->queue[0] = start;
    Flood(w, region, open, width, height, 1, false);
}

/* Steps (four ways) from the cells whose distance is 0, through the open ones
 * (NULL: all), up to `cap`; -1 beyond. */
static void Walk(Work *w, int32_t *steps, const uint8_t *open, int width, int height, int cap)
{
    int count = 0;

    for (int i = 0; i < width * height; i++)
        if (steps[i] == 0)
            w->queue[count++] = i;
    for (int head = 0; head < count; head++)
    {
        int i = w->queue[head], x = i % width, y = i / width;
        if (steps[i] >= cap)
            continue;
        for (int k = 0; k < 4; k++)
        {
            int nx = x + kSteps4[k][0], ny = y + kSteps4[k][1], j = ny * width + nx;
            if (nx < 0 || nx >= width || ny < 0 || ny >= height || steps[j] >= 0 || (open && !open[j]))
                continue;
            steps[j] = steps[i] + 1;
            w->queue[count++] = j;
        }
    }
}

/* The square of the distance from each cell to the nearest source, exact
 * (Meijster, Roerdink and Hesselink's method, all in whole numbers). Without
 * any source it is farther than the map's size, which every use here takes as
 * Python's infinity. */
static void Distance(Work *w, const uint8_t *source, int width, int height, int32_t *out)
{
    const int far = width + height;
    int32_t *g = w->columnDistance;
    int at[HALF_WIDTH], from[HALF_WIDTH];

    for (int x = 0; x < width; x++)
        g[x] = source[x] ? 0 : far;
    for (int i = width; i < width * height; i++)
        g[i] = source[i] ? 0 : Min(far, g[i - width] + 1);
    for (int i = width * (height - 1) - 1; i >= 0; i--)
        g[i] = Min(g[i], g[i + width] + 1);
    for (int y = 0; y < height; y++)
    {
        const int32_t *row = g + y * width;
        int q = 0;

        at[0] = from[0] = 0;
        for (int u = 1; u < width; u++)
        {
            while (q >= 0)
            {
                int here = from[q] - at[q], there = from[q] - u;
                if (here * here + row[at[q]] * row[at[q]] <= there * there + row[u] * row[u])
                    break;
                q--;
            }
            if (q < 0)
            {
                q = 0;
                at[0] = u, from[0] = 0;
                continue;
            }
            /* The first column nearer to u than to the last one kept. */
            int i = at[q], n = u * u - i * i + row[u] * row[u] - row[i] * row[i], d = 2 * (u - i);
            int first = 1 + (n >= 0 ? n / d : -((-n + d - 1) / d));
            if (first < width)
            {
                q++;
                at[q] = u, from[q] = first;
            }
        }
        for (int u = width - 1; u >= 0; u--)
        {
            int dx = u - at[q], dy = row[at[q]];
            out[y * width + u] = dx * dx + dy * dy;
            if (u == from[q])
                q--;
        }
    }
}

/* The sum of the distances at a pixel's four samples. */
static double FourDistances(const int32_t *squared, int x, int y)
{
    int i = 2 * y * HALF_WIDTH + 2 * x;
    double v[4] = {sqrt(squared[i]), sqrt(squared[i + 1]), sqrt(squared[i + HALF_WIDTH]),
                   sqrt(squared[i + HALF_WIDTH + 1])};

    return Sum(v, 4);
}

/* ── The relief's outline ───────────────────────────────────────────────── */

/* Where the ball's centre can be (half-pixels): the free samples joined to
 * the one over the drain (regions.py), and on the main boards the launcher's
 * lane, which a one-way gate closes off. In w->half2. */
static void PlayRegion(Work *w)
{
    int height = 2 * w->length;
    uint8_t *open = w->half, *play = w->half2;

    for (int i = 0; i < HALF_WIDTH * height; i++)
        open[i] = !(w->floorTypes[i] & 15);
    int seed = 2 * (w->length - 48) * HALF_WIDTH + 256;
    while (!open[seed] && seed >= HALF_WIDTH)
        seed -= HALF_WIDTH;
    FloodFrom(w, play, open, HALF_WIDTH, height, seed);
    if (!w->main)
        return;

    const int x0 = kLauncher[0], y0 = kLauncher[1], x1 = kLauncher[2];
    const int left = 2 * (x0 - 41), top = 2 * (y0 - 246), bottom = 2 * (y0 + 4);
    for (int y = 0; y < height; y++)
        for (int x = 0; x < HALF_WIDTH; x++)
            if (x < left || y < top || y > bottom)
                open[y * HALF_WIDTH + x] = 0;
    uint8_t *lane = (uint8_t *)w->squared; /* (free until the distances) */
    FloodFrom(w, lane, open, HALF_WIDTH, height, 2 * (y0 - 76) * HALF_WIDTH + x0 + x1);
    int last = 0, from = HALF_WIDTH, to = 0;
    for (int i = 0; i < HALF_WIDTH * height; i++)
        if (lane[i])
            play[i] = 1, last = i / HALF_WIDTH;
    for (int x = 0; x < HALF_WIDTH; x++)
        if (lane[last * HALF_WIDTH + x])
            from = Min(from, x), to = Max(to, x);
    for (int y = last + 1; y <= bottom; y++)
        memset(play + y * HALF_WIDTH + from, 1, (size_t)(to - from + 1));
}

/* relief_shape: the two levels' signed distances per pixel. */
static void Relief(Work *w)
{
    double *raised = w->channel; /* (free until the ramps) */
    int count = 0, size = w->length * WIDTH;

    PlayRegion(w);
    Distance(w, w->half2, HALF_WIDTH, 2 * w->length, w->squared);
    for (int y = 0; y < w->length; y++)
        for (int x = 0; x < WIDTH; x++)
            raised[y * WIDTH + x] = y >= w->floorEnd ? 40.0
                                                     : Clamp(FourDistances(w->squared, x, y) / 4 / 2 - 7.0, -10.0, 40.0);
    if (w->main)
    {
        /* fit_to_art_exact's vote: the colours mostly on the relief. */
        int votes[COLOURS][2] = {{0}};
        for (int i = 0; i < w->floorEnd * WIDTH; i++)
            if (w->drawn[i] && !w->rampSet[w->bg2[i]])
                votes[w->drawn[i]][raised[i] > 0]++;
        for (int c = 1; c < w->colourCount; c++)
            w->raised[c] = votes[c][0] + votes[c][1] > 0 && votes[c][1] >= votes[c][0];
    }
    /* What is raised and joined to the board's edge is the cabinet. */
    for (int i = 0; i < size; i++)
    {
        int x = i % WIDTH, y = i / WIDTH;
        w->flags[i] = raised[i] > 0;
        w->outer[i] = w->flags[i] && (x == 0 || x == 255 || y == 0 || y == w->length - 1);
        if (w->outer[i])
            w->queue[count++] = i;
    }
    Flood(w, w->outer, w->flags, WIDTH, w->length, count, false);
    for (int i = 0; i < size; i++)
    {
        w->walls[i] = w->outer[i] ? -10.0 : raised[i];
        w->cabinet[i] = w->outer[i] || raised[i] <= 0 ? raised[i] : -10.0;
    }
}

/* ── The pockets and the floor's drawing that stays ─────────────────────── */

static void Keep(Work *w, int x0, int y0, int x1, int y1)
{
    for (int y = y0; y < y1; y++)
        memset(w->keep + y * WIDTH + x0, 1, (size_t)(x1 - x0));
}

/* The kickback pockets (the art's blues in their boxes) and the launcher's
 * lane, each open to the floor one pixel in from its edge: w->holeOf has
 * which is whose (from 1; none of them overlap). */
static void Pockets(Work *w)
{
    ColourSet blues = {0}, lane = {0};

    ADD_COLOURS(w, blues, kPocketColours);
    ADD_COLOURS(w, lane, kLaneColours);
    for (int h = 0; h < 2; h++)
        for (int y = kKickbackHoles[h][1]; y < kKickbackHoles[h][3]; y++)
            for (int x = kKickbackHoles[h][0]; x < kKickbackHoles[h][2]; x++)
                if (blues[w->drawn[y * WIDTH + x]])
                    w->holeOf[y * WIDTH + x] = (uint8_t)(h + 1);

    const int x0 = kLauncher[0], y0 = kLauncher[1], x1 = kLauncher[2], y1 = kLauncher[3];
    memset(w->flags, 0, sizeof(w->flags));
    for (int y = y0 - 236; y < y1; y++)
        for (int x = x0 - 16; x <= x1; x++)
            w->flags[y * WIDTH + x] = lane[w->drawn[y * WIDTH + x]];
    FloodFrom(w, w->seen, w->flags, WIDTH, w->length, (y0 - 76) * WIDTH + (x0 + x1) / 2);
    int right = -1;
    for (int x = 0; x < WIDTH; x++)
        if (w->seen[(y0 - 16) * WIDTH + x])
            right = x;
    if (right < 0)
        right = x1;
    for (int y = y0; y < y1; y++)
        for (int x = x0; x <= right; x++)
            w->seen[y * WIDTH + x] = 1;
    for (int i = 0; i < MAP; i++)
    {
        if (w->seen[i])
            w->holeOf[i] = 3;
        w->keep[i] = w->holeOf[i] != 0;
    }
    for (int i = WIDTH; i < MAP - WIDTH; i++)
    {
        uint8_t h = w->holeOf[i];
        if (h && w->holeOf[i - 1] == h && w->holeOf[i + 1] == h && w->holeOf[i - WIDTH] == h && w->holeOf[i + WIDTH] == h)
        {
            w->walls[i] = fmin(w->walls[i], -1.0);
            w->cabinet[i] = fmin(w->cabinet[i], -1.0);
        }
    }
}

/* The floor's drawing that stays even next to the relief (KEEP_PAINT). */
static void KeepDrawing(Work *w)
{
    static const int upper[2][3] = {{118, 138, 160}, {88, 109, 130}}, lower[4] = {33, 57, 183, 207};
    static const int switches[5][2] = {{37, 132}, {67, 129}, {64, 192}, {31, 248}, {210, 248}};

    /* The seven rollovers: their rings and the switches below them. */
    for (int i = 0; i < 7; i++)
    {
        int x = i < 3 ? upper[w->ruby ? 0 : 1][i] : lower[i - 3], y = i < 3 ? 109 : 348;
        Keep(w, x - 6, y - 6, x + 6, y + 6);
        Keep(w, x - 4, y + 6, x + 4, y + 16);
    }
    if (!w->ruby)
        return;
    /* The MART arrow's fill and outline, the central display's outline behind
     * the arch, and the lanes' own switches. */
    int brown = Find(w, 181, 99, 8), charcoal = Find(w, 66, 90, 90), navy = Find(w, 24, 57, 132);
    for (int y = 229; y < 249; y++)
        for (int x = 144; x < 167; x++)
            if (w->bg3[y * WIDTH + x] == brown || w->bg3[y * WIDTH + x] == charcoal)
                w->keep[y * WIDTH + x] = 1;
    for (int y = 125; y < 201; y++)
        for (int x = 119; x < 174; x++)
            if (w->bg3[y * WIDTH + x] == navy && !w->bg1[y * WIDTH + x])
                w->keep[y * WIDTH + x] = 1;
    for (int i = 0; i < 5; i++)
        Keep(w, switches[i][0] - 4, switches[i][1] - 6, switches[i][0] + 4, switches[i][1] + 6);
}

/* ── What of the floor's picture is paint of the pieces ─────────────────── */

/* piece_colours: those found mostly well inside the raised parts. */
static void PieceColours(Work *w)
{
    int inside[COLOURS] = {0}, outside[COLOURS] = {0};

    for (int i = 0; i < w->floorEnd * WIDTH; i++)
    {
        double d = fmax(w->walls[i], w->cabinet[i]);
        if (d > 2)
            inside[w->drawn[i]]++;
        else if (d < -6)
            outside[w->drawn[i]]++;
    }
    for (int c = 1; c < w->colourCount; c++)
        w->pieces[c] = inside[c] >= 20 && inside[c] > 1.5 * outside[c];
}

/* ramp_paint: the ramps' ends painted on Ruby's floor. */
static void RampPaint(Work *w)
{
    ColourSet paint = {0}, shading = {0};
    int count = 0;

    /* The ramps' drawing, and where it goes on on the layers below. */
    for (int i = 0; i < MAP; i++)
    {
        w->steps[i] = w->rampsDrawn[i] ? 0 : -1;
        w->flags[i] = w->rampSet[w->bg1[i] ? w->bg1[i] : w->bg3[i]];
    }
    Walk(w, w->steps, w->flags, WIDTH, ROWS, DRAWING_REACH);

    ADD_COLOURS(w, paint, kRampColours);
    ADD_COLOURS(w, paint, kRampPaintToo);
    ADD_COLOURS(w, shading, kRampShading);
    for (int i = 0; i < MAP; i++)
    {
        w->seen[i] = w->steps[i] >= 0 && i % WIDTH < LANE_X;
        w->flags[i] = i % WIDTH < LANE_X && !w->keep[i] && paint[w->bg3[i]];
        if (w->seen[i])
            w->queue[count++] = i;
    }
    Flood(w, w->seen, w->flags, WIDTH, ROWS, count, false);
    for (int i = 0; i < MAP; i++)
    {
        w->paintedRamps[i] = w->seen[i] && paint[w->bg3[i]];
        w->steps[i] = w->seen[i] ? 0 : -1;
        w->flags[i] = i % WIDTH < LANE_X;
    }
    Walk(w, w->steps, w->flags, WIDTH, ROWS, RAMP_REACH);
    for (int i = 0; i < MAP; i++)
        if (w->steps[i] >= 0 && !w->keep[i] && (paint[w->bg3[i]] || shading[w->bg3[i]]))
            w->paintedRamps[i] = 1;
}

/* collision.py's ball_clearance: the signed distance to the edge of where the
 * ball rolls (negative inside), from a point of the playfield. */
static void BallClearance(Work *w)
{
    int height = 2 * ROWS;

    for (int i = 0; i < HALF_WIDTH * height; i++)
    {
        int t = w->floorTypes[i] & 15;
        w->half[i] = !(t == 1 || t == 3 || t == 4); /* not the bumpers nor the gates */
    }
    FloodFrom(w, w->half2, w->half, HALF_WIDTH, height, 2 * BALL_SEED_Y * HALF_WIDTH + 2 * BALL_SEED_X);
    Distance(w, w->half2, HALF_WIDTH, height, w->squared);
    for (int i = 0; i < HALF_WIDTH * height; i++)
        w->half[i] = w->squared[i] > RADIUS * RADIUS;
    Distance(w, w->half, HALF_WIDTH, height, w->squared2);
    for (int y = 0; y < ROWS; y++)
        for (int x = 0; x < WIDTH; x++)
        {
            double outside = FourDistances(w->squared, x, y) / 4 - RADIUS, inside = FourDistances(w->squared2, x, y) / 4;
            w->clearance[y * WIDTH + x] = (float)Hundredths((outside > 0 ? outside : -inside) / 2);
        }
}

/* painted_shadows: the floor's common colours that are a darker shade of a
 * commoner one. */
static void PaintedShadows(Work *w)
{
    Tally tally = {0};
    uint8_t common[COLOURS];
    int count = 0;

    for (int i = 0; i < w->floorEnd * WIDTH; i++)
        if (w->bg3[i] && w->play[i])
            TallyAdd(&tally, w->bg3[i]);
    /* The most common first, ties as they were seen. */
    for (int i = 0; i < tally.count; i++)
    {
        uint8_t c = tally.order[i];
        int at;
        if (tally.n[c] < 300)
            continue;
        for (at = count++; at > 0 && tally.n[common[at - 1]] < tally.n[c]; at--)
            common[at] = common[at - 1];
        common[at] = c;
    }
    for (int c = 0; c < COLOURS; c++)
        w->shadeOf[c] = (uint8_t)c;
    for (int i = 0; i < count; i++)
        for (int j = 0; j < count; j++)
        {
            Rgb light = w->colours[common[j]];
            double spread;
            if (tally.n[common[j]] <= tally.n[common[i]] || light.r <= 40 || light.g <= 40 || light.b <= 40
                || !IsShade(w->colours[common[i]], light, 0.6, 0.92, &spread))
                continue;
            w->shadeOf[common[i]] = common[j];
            w->shadow[common[i]] = true;
            break;
        }
}

/* The walls' painted faces next to where the ball rolls (the main boards). */
static void PaintedFaces(Work *w)
{
    int counts[COLOURS] = {0}, count = 0;

    for (int i = 0; i < MAP; i++)
    {
        if (!w->rampsDrawn[i])
            continue;
        int x = i % WIDTH, y = i / WIDTH, x0 = Max(0, x - RAMP_SIDE), x1 = Min(255, x + RAMP_SIDE);
        for (int yy = Max(0, y - RAMP_SIDE); yy <= Min(ROWS - 1, y + RAMP_SIDE); yy++)
            memset(w->byRamps + yy * WIDTH + x0, 1, (size_t)(x1 - x0 + 1));
    }
    for (int i = 0; i < w->floorEnd * WIDTH; i++)
        if (w->clearance[i] < 0)
            counts[w->bg3[i]]++;
    memset(w->flags, 0, sizeof(w->flags));
    for (int i = 0; i < w->floorEnd * WIDTH; i++)
    {
        uint8_t c = w->bg3[i];
        w->flags[i] = fabsf(w->clearance[i]) < 100 * BALL_EDGE && !w->keep[i] && !w->byRamps[i] && c && counts[c] < BASE_MIN
                      && !w->shadow[c];
        w->faces[i] = w->flags[i] && w->clearance[i] > -150;
        if (w->faces[i])
            w->queue[count++] = i;
    }
    Flood(w, w->faces, w->flags, WIDTH, ROWS, count, true);
}

/* The playfield's edge and the cabinet's surroundings: each pixel's colour
 * from the playfield just beyond. w->depth: 0 off the playfield, then pixels
 * in from there, -1 past FLOOR_EDGE. */
static void Edge(Work *w)
{
    int size = w->length * WIDTH;
    Tally tally = {0};

    for (int i = 0; i < size; i++)
        w->steps[i] = w->cabinet[i] > 0 ? 0 : -1;
    Walk(w, w->steps, NULL, WIDTH, w->length, CABINET_PAINT);
    for (int i = 0; i < size; i++)
    {
        w->nearCabinet[i] = w->steps[i] > 0;
        w->steps[i] = w->play[i] ? -1 : 0;
    }
    Walk(w, w->steps, NULL, WIDTH, w->length, FLOOR_EDGE);
    for (int i = 0; i < size; i++)
    {
        w->depth[i] = (int8_t)w->steps[i];
        /* What an edge pixel can take. */
        w->flags[i] = w->bg3[i] && w->play[i] && w->depth[i] < 0 && !w->wallPaint[w->bg3[i]];
    }
    for (int i = 0; i < size; i++)
    {
        int x = i % WIDTH, y = i / WIDTH;
        if (!w->play[i] || (w->depth[i] < 0 && !w->nearCabinet[i]))
            continue;
        for (int yy = Max(0, y - EDGE_LOOK); yy <= Min(w->length - 1, y + EDGE_LOOK); yy++)
            for (int xx = Max(0, x - EDGE_LOOK); xx <= Min(255, x + EDGE_LOOK); xx++)
                if (w->flags[yy * WIDTH + xx])
                    TallyAdd(&tally, w->bg3[yy * WIDTH + xx]);
        w->edge[i] = TallyBest(&tally);
        TallyClear(&tally);
    }
}

/* A painted face's replacement off the relief's edge: the commonest colour of
 * the floor deeper in the ball's area. */
static uint8_t Around(const Work *w, int x, int y)
{
    Tally tally = {0};

    for (int reach = EDGE_LOOK; reach <= 2 * EDGE_LOOK && tally.count == 0; reach += EDGE_LOOK)
        for (int yy = Max(0, y - reach); yy <= Min(w->length - 1, y + reach); yy++)
            for (int xx = Max(0, x - reach); xx <= Min(255, x + reach); xx++)
            {
                int i = yy * WIDTH + xx;
                if (w->bg3[i] && w->play[i] && !w->wallPaint[w->bg3[i]] && w->clearance[i] <= -100 * BALL_EDGE)
                    TallyAdd(&tally, w->bg3[i]);
            }
    return TallyBest(&tally);
}

/* What fills a ramp's paint: the floor's main colour most around it. */
static uint8_t Unramped(const Work *w, const ColourSet base, int x, int y)
{
    Tally tally = {0};

    for (int reach = 6; reach <= 24 && tally.count == 0; reach *= 2)
        for (int yy = Max(0, y - reach); yy <= Min(w->length - 1, y + reach); yy++)
            for (int xx = Max(0, x - reach); xx <= Min(255, x + reach); xx++)
            {
                int i = yy * WIDTH + xx;
                uint8_t c = w->shadeOf[w->bg3[i]];
                if (base[c] && w->play[i] && !w->paintedRamps[i])
                    TallyAdd(&tally, c);
            }
    return tally.count ? TallyBest(&tally) : w->bg3[y * WIDTH + x];
}

/* zones(bg3, LENGTH, 4, 14) for the rows past the floor's end: the art in its
 * four commonest colours, each pixel the one most of its surroundings have. */
static void Below(Work *w)
{
    enum { COUNT = 4, REACH = 14 };
    Tally tally = {0};
    uint8_t common[COUNT], nearest[COLOURS] = {0};
    int kept = 0;

    for (int i = 0; i < MAP; i++)
        if (w->bg3[i])
            TallyAdd(&tally, w->bg3[i]);
    for (int i = 0; i < tally.count; i++)
    {
        uint8_t c = tally.order[i];
        int at = kept;
        while (at > 0 && tally.n[common[at - 1]] < tally.n[c])
            at--;
        if (at == COUNT)
            continue;
        kept = Min(kept + 1, COUNT);
        memmove(common + at + 1, common + at, (size_t)(kept - 1 - at));
        common[at] = c;
    }
    for (int i = 0; i < tally.count; i++)
    {
        Rgb c = w->colours[tally.order[i]];
        int best = 0;
        for (int k = 0; k < kept; k++)
        {
            Rgb o = w->colours[common[k]];
            int d = (o.r - c.r) * (o.r - c.r) + (o.g - c.g) * (o.g - c.g) + (o.b - c.b) * (o.b - c.b);
            if (k == 0 || d < best)
                best = d, nearest[tally.order[i]] = common[k];
        }
    }
    for (int y = w->floorEnd; y < NX_ROM_TABLE_TEXTURE_ROWS; y++)
        for (int x = 0; x < WIDTH; x++)
        {
            int counts[COLOURS] = {0}, best = 0, sy = Min(y, ROWS - 1);
            Rgb c = kNoColour;
            if (y >= ROWS)
            {
                w->out->floor[y * WIDTH + x] = w->out->floor[sy * WIDTH + x];
                continue;
            }
            for (int yy = sy - REACH; yy <= Min(ROWS - 1, sy + REACH); yy++)
                for (int xx = Max(0, x - REACH); xx <= Min(255, x + REACH); xx++)
                    counts[nearest[w->bg3[yy * WIDTH + xx]]]++;
            /* (Ties: the lowest colour, as the zones are sorted.) */
            for (int k = 1; k < w->colourCount; k++)
                if (counts[k] > counts[best] || best == 0)
                    best = k;
            if (w->bg3[sy * WIDTH + x])
                c = w->colours[best];
            c.r = (uint8_t)(c.r * 0.78), c.g = (uint8_t)(c.g * 0.78), c.b = (uint8_t)(c.b * 0.78);
            w->out->floor[y * WIDTH + x] = Pack(c);
        }
}

/* floor_texture: the board's art, with the pieces' paint replaced by the floor
 * around it; on the main boards 0xFFFF where the game draws it live. */
static void FloorTexture(Work *w)
{
    ColourSet base = {0};
    int counts[COLOURS] = {0};

    for (int i = 0; i < w->floorEnd * WIDTH; i++)
        if (w->play[i])
            counts[w->bg3[i]]++;
    for (int c = 1; c < w->colourCount; c++)
        base[c] = counts[c] >= BASE_MIN;
    for (int i = 0; i < w->floorEnd * WIDTH; i++)
    {
        uint8_t c = w->bg3[i], use = c;
        if (w->play[i] && w->paintedRamps[i])
            use = Unramped(w, base, i % WIDTH, i / WIDTH);
        else if (!w->keep[i]
                 && ((w->play[i] && !w->byRamps[i]
                      && ((w->depth[i] >= 0
                           && (!w->main || w->pieces[c] || c == 0 || w->raised[c] || w->wallPaint[c]))
                          || (w->nearCabinet[i] && w->wallPaint[c])))
                     || w->faces[i]))
        {
            if (w->edge[i])
                use = w->edge[i];
            else if (w->main && (use = Around(w, i % WIDTH, i / WIDTH)) == 0)
                use = c;
        }
        else if (w->main)
        {
            w->out->floor[i] = 0xFFFF;
            continue;
        }
        w->out->floor[i] = Pack(use ? w->colours[use] : kNoColour);
    }
    if (w->main)
        Below(w);
    else
        for (int y = w->length; y < NX_ROM_TABLE_TEXTURE_ROWS; y++)
            memcpy(w->out->floor + y * WIDTH, w->out->floor + (w->length - 1) * WIDTH, WIDTH * sizeof(w->out->floor[0]));
}

/* ── The ramps' heights ─────────────────────────────────────────────────── */

/* ramp_channel and restrict_channel: how far inside the ramps' floor each
 * pixel is (the ramp layer's free samples that its walls enclose, grown by
 * the ball); w->whole, all of the layer's, w->channel, where a ramp is drawn
 * or it runs into the Mart. */
static void RampChannel(Work *w)
{
    int height = Min(w->board->rampPages * PAGE_ROWS, 2 * ROWS), count = 0;
    uint8_t *open = w->half, *border = w->half2;

    for (int i = 0; i < HALF_WIDTH * height; i++)
    {
        int x = i % HALF_WIDTH, y = i / HALF_WIDTH;
        open[i] = !(w->rampTypes[i] & 15);
        border[i] = open[i] && (x == 0 || x == HALF_WIDTH - 1 || y == 0 || y == height - 1);
        if (border[i])
            w->queue[count++] = i;
    }
    Flood(w, border, open, HALF_WIDTH, height, count, false);
    for (int i = 0; i < HALF_WIDTH * height; i++)
        open[i] = open[i] && !border[i];
    Distance(w, open, HALF_WIDTH, height, w->squared);

    memset(w->flags, 0, sizeof(w->flags));
    for (int i = 0; i < MAP; i++)
    {
        if (!w->bg2[i])
            continue;
        int x = i % WIDTH, y = i / WIDTH, x0 = Max(0, x - 3), x1 = Min(255, x + 3);
        for (int yy = Max(0, y - 3); yy <= Min(ROWS - 1, y + 3); yy++)
            memset(w->flags + yy * WIDTH + x0, 1, (size_t)(x1 - x0 + 1));
    }
    for (int i = 0; i < MAP; i++)
    {
        int x = i % WIDTH, y = i / WIDTH, dx = x - MART_X, dy = y - MART_Y;
        bool mart = w->ruby && dx * dx + dy * dy < (MART_RADIUS + 24) * (MART_RADIUS + 24);
        w->whole[i] = 2 * y < height ? Clamp(7.0 - FourDistances(w->squared, x, y) / 4 / 2, -10.0, 10.0) : -10.0;
        w->channel[i] = w->flags[i] || mart ? w->whole[i] : -10.0;
    }
}

/* The ramp cells at (and around) a trigger of a collision map. */
static void Seeds(Work *w, const uint8_t *types, int rows, int trigger)
{
    memset(w->seeds, 0, sizeof(w->seeds));
    for (int i = 0; i < Min(rows, 2 * ROWS) * HALF_WIDTH; i++)
    {
        if (types[i] >> 4 != trigger)
            continue;
        int cx = i % HALF_WIDTH / 2 / CELL, cy = i / HALF_WIDTH / 2 / CELL;
        for (int y = Max(0, cy - 1); y <= Min(CELL_ROWS - 1, cy + 1); y++)
            for (int x = Max(0, cx - 1); x <= Min(COLUMNS - 1, cx + 1); x++)
                if (w->mask[y * COLUMNS + x])
                    w->seeds[y * COLUMNS + x] = 1;
    }
}

static void CellSteps(Work *w, int32_t *steps)
{
    for (int i = 0; i < CELL_ROWS * COLUMNS; i++)
        steps[i] = w->seeds[i] ? 0 : -1;
    Walk(w, steps, w->mask, COLUMNS, CELL_ROWS, CELL_ROWS * COLUMNS);
}

/* What a cell's surface needs to clear the relief under it and the cells
 * around it. */
static double Need(const Work *w, int cx, int cy)
{
    int best = 0;

    for (int y = Max(0, (cy - 1) * CELL); y < Min(ROWS, (cy + 2) * CELL); y++)
        for (int x = Max(0, (cx - 1) * CELL); x < Min(WIDTH, (cx + 2) * CELL); x++)
            best = Max(best, w->under[y * WIDTH + x]);
    return best > 0 ? best + RAMP_CLEARANCE : 0.0;
}

/* ramp_field: up from the entries, down to the exits, over the relief,
 * smoothed inside the ramps. */
static void RampField(Work *w)
{
    for (int i = 0; i < MAP; i++)
        w->under[i] = w->cabinet[i] > -1 ? CABINET_HEIGHT : w->walls[i] > -1 ? WALL_HEIGHT : 0;
    for (int i = 0; i < CELL_ROWS * COLUMNS; i++)
    {
        const double *p = w->channel + i / COLUMNS * CELL * WIDTH + i % COLUMNS * CELL;
        const double v[4] = {p[0], p[1], p[WIDTH], p[WIDTH + 1]};
        w->mask[i] = Sum(v, 4) > 0;
    }
    Seeds(w, w->floorTypes, 2 * PAGE_ROWS, TRIGGER_UP);
    CellSteps(w, w->entries);
    Seeds(w, w->rampTypes, w->board->rampPages * PAGE_ROWS, TRIGGER_DOWN);
    /* The layer also comes down where it runs on at the floor's level. */
    for (int i = 0; i < CELL_ROWS * COLUMNS; i++)
    {
        int cx = i % COLUMNS, cy = i / COLUMNS;
        if (!w->mask[i])
            continue;
        for (int y = Max(0, (cy - 1) * CELL); y < Min(ROWS, (cy + 2) * CELL); y++)
            for (int x = Max(0, (cx - 1) * CELL); x < Min(WIDTH, (cx + 2) * CELL); x++)
                if (w->whole[y * WIDTH + x] > 0 && w->channel[y * WIDTH + x] <= 0)
                    w->seeds[i] = 1;
    }
    CellSteps(w, w->exits);
    for (int i = 0; i < CELL_ROWS * COLUMNS; i++)
    {
        double rise = 1.0;
        if (!w->mask[i])
            continue;
        if (w->entries[i] >= 0)
            rise = fmin(rise, (w->entries[i] + 1) / (double)RAMP_RISE);
        if (w->exits[i] >= 0)
            rise = fmin(rise, (w->exits[i] + 1) / (double)RAMP_RISE);
        double up = Mul(Mul(3, rise), rise), down = Mul(Mul(Mul(2, rise), rise), rise);
        w->raw[i] = fmax(RAMP_TOP * (up - down), Need(w, i % COLUMNS, i / COLUMNS));
    }
    for (int i = 0; i < CELL_ROWS * COLUMNS; i++)
    {
        int cx = i % COLUMNS, cy = i / COLUMNS, n = 0;
        double total = 0;
        if (!w->mask[i])
            continue;
        for (int y = Max(0, cy - RAMP_SMOOTH); y <= Min(CELL_ROWS - 1, cy + RAMP_SMOOTH); y++)
            for (int x = Max(0, cx - RAMP_SMOOTH); x <= Min(COLUMNS - 1, cx + RAMP_SMOOTH); x++)
                if (w->mask[y * COLUMNS + x])
                    total += w->raw[y * COLUMNS + x], n++;
        w->out->rampHeight[cy][cx] = (uint8_t)Max(Max(1, Round(total / n)), (int)ceil(Need(w, cx, cy)));
    }
}

/* Ruby's ramps, modelled: strokes along the drawing's centre line, and
 * whether the last point comes down to the floor (the first never does). */
typedef struct
{
    int count;
    bool down;
    int points[11][2];
} RampPath;

static const RampPath kRampPaths[3] = {
    {10, true, {{86, 64}, {76, 68}, {52, 79}, {33, 97}, {23, 120}, {21, 143}, {24, 167}, {31, 190}, {43, 210}, {55, 230}}},
    {11, true, {{129, 64}, {135, 67}, {159, 78}, {169, 86}, {179, 98}, {188, 120}, {193, 137}, {200, 153}, {192, 175},
                {179, 201}, {170, 222}}},
    {4, false, {{222, 108}, {218, 120}, {214, 134}, {208, 147}}},
};

typedef struct
{
    double x, y, along, height;
} Sample;

static double Length(double dx, double dy) { return sqrt(Mul(dx, dx) + Mul(dy, dy)); }

/* path_line and ramp_profiles for one path: its curve's samples, with one
 * straight slope up from its end on the floor. How many. */
static int PathSamples(const Work *w, const RampPath *path, Sample *out)
{
    int count = 0, last = path->count - 1;

    for (int i = 0; i < last; i++)
    {
        const int *p0 = path->points[Max(0, i - 1)], *p1 = path->points[i], *p2 = path->points[i + 1],
                  *p3 = path->points[Min(last, i + 2)];
        int n = Max(1, (int)Length(p2[0] - p1[0], p2[1] - p1[1]));
        for (int k = 0; k < n; k++)
        {
            double t = (double)k / n, v[2];
            for (int j = 0; j < 2; j++)
            {
                int a = -p0[j] + p2[j], b = 2 * p0[j] - 5 * p1[j] + 4 * p2[j] - p3[j], c = -p0[j] + 3 * p1[j] - 3 * p2[j] + p3[j];
                v[j] = 0.5 * (2 * p1[j] + Mul(a, t) + Mul(Mul(b, t), t) + Mul(Mul(Mul(c, t), t), t));
            }
            out[count++] = (Sample){v[0], v[1], 0, RAMP_TOP};
        }
    }
    out[count++] = (Sample){path->points[last][0], path->points[last][1], 0, RAMP_TOP};
    for (int i = 1; i < count; i++)
        out[i].along = out[i - 1].along + Length(out[i].x - out[i - 1].x, out[i].y - out[i - 1].y);
    if (!path->down)
        return count;

    /* As gentle as RAMP_RISE allows, steep enough for the guides under it. */
    double slope = RAMP_TOP / (RAMP_RISE * CELL), total = out[count - 1].along;
    for (int i = 0; i < count; i++)
    {
        int best = 0, x = (int)out[i].x, y = (int)out[i].y;
        double d = total - out[i].along;
        for (int yy = Max(0, y - 2); yy <= Min(ROWS - 1, y + 2); yy++)
            for (int xx = Max(0, x - 2); xx <= Min(255, x + 2); xx++)
                if (w->under[yy * WIDTH + xx] < CABINET_HEIGHT)
                    best = Max(best, w->under[yy * WIDTH + xx]);
        if (best > 0 && d > 0)
            slope = fmax(slope, (best + RAMP_CLEARANCE) / d);
    }
    for (int i = 0; i < count; i++)
        out[i].height = fmin(RAMP_TOP, slope * (total - out[i].along));
    return count;
}

/* ramp_profiles: Ruby's cells take the height of the path beside them. False:
 * no memory. */
static bool RampProfiles(Work *w)
{
    enum { MAX_SAMPLES = 1024 }; /* about one a pixel: 440 */
    Sample *samples = malloc(MAX_SAMPLES * sizeof(*samples));
    int count = 0;

    if (samples == NULL)
        return false;
    for (int i = 0; i < 3; i++)
        count += PathSamples(w, &kRampPaths[i], samples + count);
    for (int i = 0; i < CELL_ROWS * COLUMNS; i++)
    {
        int cx = i % COLUMNS, cy = i / COLUMNS, x = 2 * cx + 1, y = 2 * cy + 1;
        uint8_t *height = &w->out->rampHeight[cy][cx];
        const Sample *best = samples;
        double bestD = INFINITY;

        if (!*height)
            continue;
        for (int k = 0; k < count; k++)
        {
            double dx = samples[k].x - x, dy = samples[k].y - y, d = Mul(dx, dx) + Mul(dy, dy);
            if (d < bestD)
                bestD = d, best = &samples[k];
        }
        *height = (uint8_t)Max(1, Round(best->height));
        /* The return comes down through the gap between the guides, before
         * its painted tip (ruby_return_height). */
        if (y < 140 || x >= 68)
            continue;
        if (x >= 49 && y >= 182 && y < 198)
        {
            *height = 1;
            continue;
        }
        double down = 247 - Mul(.72, x + CELL) - (y + CELL);
        *height = (uint8_t)Max(1, Min(*height, Round(Clamp(.56 * down, 0., RAMP_TOP))));
    }
    free(samples);
    return true;
}

/* ── The floor beside the model ─────────────────────────────────────────── */

/* floor_fields: the floor's large fields, its main colours, and its painted
 * shadows (w->lit). */
static void FloorFields(Work *w, ColourSet fields, ColourSet base)
{
    int counts[COLOURS] = {0};

    for (int i = 0; i < w->floorEnd * WIDTH; i++)
        if (w->play[i])
            counts[w->bg3[i]]++;
    for (int c = 0; c < COLOURS; c++)
    {
        fields[c] = c && counts[c] >= FIELD_MIN;
        base[c] = c && counts[c] >= BASE_MIN;
        w->lit[c] = (uint8_t)c;
    }
    for (int dark = 1; dark < w->colourCount; dark++)
    {
        double best = INFINITY, spread;
        if (counts[dark] < 300 || fields[dark])
            continue;
        /* (Python goes over a set here: no colour has two fields equally
         * good, so the order is nothing to the result.) */
        for (int light = 1; light < w->colourCount; light++)
            if (fields[light] && IsShade(w->colours[dark], w->colours[light], 0.6, 0.96, &spread) && spread < best)
                best = spread, w->lit[dark] = (uint8_t)light;
    }
}

/* Where wire ramps' rails run: the ramp cells and one around them. */
static void WireCells(Work *w)
{
    for (int i = 0; i < CELL_ROWS * COLUMNS; i++)
    {
        int cx = i % COLUMNS, cy = i / COLUMNS, x0 = Max(0, (cx - 1) * CELL), x1 = Min(WIDTH, (cx + 2) * CELL);
        if (!w->out->rampHeight[cy][cx])
            continue;
        for (int y = Max(0, (cy - 1) * CELL); y < Min(ROWS, (cy + 2) * CELL); y++)
            memset(w->wire + y * WIDTH + x0, 1, (size_t)(x1 - x0));
    }
}

/* model_floor: no paint of the pieces stays beside the model, and what the
 * texture fills goes on with the zones of the floor around it. */
static void ModelFloor(Work *w, const uint8_t *footprint, int rows)
{
    ColourSet fields, base, grey = {0};
    Tally tally = {0};
    int count = 0, size = w->floorEnd * WIDTH, modelled = Min(w->floorEnd, rows) * WIDTH;
    int white = Find(w, 255, 255, 255);

    FloorFields(w, fields, base);
    memset(w->flags, 0, sizeof(w->flags));
    for (int i = 0; i < modelled; i++)
        w->flags[i] = footprint[i] > 0;
    Distance(w, w->flags, WIDTH, ROWS, w->squared);
    for (int i = 0; i < MAP; i++)
        w->isStatic[i] = !(w->out->floor[i] & 1);
    for (int i = 0; i < modelled; i++)
        /* (FRINGE_REACH: 2.5 pixels.) */
        if (!w->isStatic[i] && !w->keep[i] && (w->flags[i] || (w->squared[i] <= 6 && !fields[w->lit[w->bg3[i]]])))
            w->isStatic[i] = 1, w->queue[count++] = i;

    /* Sapphire's rails painted on the floor: patches of grey, and the white on
     * them, that reach where the model's run, with their outline. */
    for (int c = 1; c < w->colourCount; c++)
    {
        Rgb p = w->colours[c];
        grey[c] = Max(p.r, Max(p.g, p.b)) - Min(p.r, Min(p.g, p.b)) <= 12;
    }
    int32_t *patch = w->squared2, patched = 0;
    memset(w->seen, 0, sizeof(w->seen));
    for (int i = 0; i < modelled; i++)
        if (w->wire[i] && grey[w->bg3[i]] && w->bg3[i] != white)
            w->seen[i] = 1, patch[patched++] = i;
    for (int32_t head = 0; head < patched; head++)
    {
        int x = patch[head] % WIDTH, y = patch[head] / WIDTH;
        for (int yy = y - 1; yy <= y + 1; yy++)
            for (int xx = x - 1; xx <= x + 1; xx++)
            {
                int j = yy * WIDTH + xx;
                if (xx < 0 || xx > 255 || yy < 0 || j >= modelled)
                    continue;
                if (grey[w->bg3[j]] && !w->seen[j])
                    w->seen[j] = 1, patch[patched++] = j;
                if ((w->seen[j] || (w->wire[j] && !fields[w->lit[w->bg3[j]]])) && !w->isStatic[j] && !w->keep[j])
                    w->isStatic[j] = 1, w->queue[count++] = j;
            }
    }
    /* The pieces' paint joined to all that, up to FLOOR_EDGE from the model. */
    for (int i = 0; i < MAP; i++)
        w->flags[i] = i < modelled && !w->keep[i] && w->squared[i] <= FLOOR_EDGE * FLOOR_EDGE
                      && (w->pieces[w->bg3[i]] || w->raised[w->bg3[i]] || w->wallPaint[w->bg3[i]]);
    Flood(w, w->isStatic, w->flags, WIDTH, ROWS, count, false);

    /* The nearest floor that stays, its shadows lit. Two zones can be equally
     * near: the order of the walk (rows, then eight ways) is Python's. */
    count = 0;
    for (int i = 0; i < size; i++)
    {
        uint8_t c = w->lit[w->bg3[i]];
        if (!w->isStatic[i] && w->play[i] && base[c])
            w->fill[i] = c, w->queue[count++] = i;
    }
    for (int head = 0; head < count; head++)
    {
        int x = w->queue[head] % WIDTH, y = w->queue[head] / WIDTH;
        for (int yy = y - 1; yy <= y + 1; yy++)
            for (int xx = x - 1; xx <= x + 1; xx++)
                if (xx >= 0 && xx < WIDTH && yy >= 0 && yy < w->floorEnd && !w->fill[yy * WIDTH + xx])
                {
                    w->fill[yy * WIDTH + xx] = w->fill[y * WIDTH + x];
                    w->queue[count++] = yy * WIDTH + xx;
                }
    }
    for (int i = 0; i < size; i++)
    {
        int x = i % WIDTH, y = i / WIDTH;
        uint8_t best;
        if (!w->isStatic[i] || w->paintedRamps[i] || !w->fill[i])
            continue;
        for (int yy = Max(0, y - 2); yy <= Min(w->floorEnd - 1, y + 2); yy++)
            for (int xx = Max(0, x - 2); xx <= Min(255, x + 2); xx++)
                if (w->fill[yy * WIDTH + xx])
                    TallyAdd(&tally, w->fill[yy * WIDTH + xx]);
        best = TallyBest(&tally);
        if (tally.n[w->fill[i]] == tally.n[best])
            best = w->fill[i]; /* its own wins a tie */
        TallyClear(&tally);
        w->out->floor[i] = Pack(w->colours[best]);
    }
}

enum
{
    GREEN = 17 << 11 | 27 << 6 | 18 << 1,
    SAND = 31 << 11 | 27 << 6 | 21 << 1,
    ORANGE = 31 << 11 | 20 << 6 | 1 << 1,
};

/* ruby_side_lanes: Ruby's sand lanes and felt by hand, where the fill leaves
 * strips of the GBA's bevels. */
static void RubySideLanes(Work *w)
{
    static const int stations[13][3] = {{124, 28, 54}, {144, 16, 43}, {166, 10, 36}, {198, 7, 37}, {218, 8, 39},
                                        {240, 12, 45}, {258, 17, 51}, {276, 24, 55}, {290, 37, 61}, {300, 50, 67},
                                        {310, 65, 74}, {320, 78, 82}, {330, 90, 90}};
    uint16_t *floor = w->out->floor;
    const uint8_t *bg3 = w->bg3;
    const int sandShade = Find(w, 206, 181, 115), feltShade = Find(w, 99, 189, 115), felt = Find(w, 140, 222, 148);
    const int letters[3] = {Find(w, 8, 173, 0), Find(w, 181, 0, 66), Find(w, 66, 90, 90)};
    const int amber = Find(w, 255, 165, 8), brown = Find(w, 214, 123, 8);
    const int navy = Find(w, 24, 57, 132), pale = Find(w, 214, 231, 255);

    for (int s = 0; s < 12; s++)
        for (int y = stations[s][0]; y < stations[s + 1][0]; y++)
        {
            const int *from = stations[s], *to = stations[s + 1];
            double t = (double)(y - from[0]) / (to[0] - from[0]);
            double outer = from[1] + Mul(t, to[1] - from[1]), inner = from[2] + Mul(t, to[2] - from[2]);
            int margin = y >= 295 ? 4 : 0;
            for (int x = Round(outer) - margin; x < Round(inner) + margin; x++)
                for (int side = 0; side < 2; side++)
                {
                    int i = y * WIDTH + (side ? 239 - x : x), c = bg3[i];
                    if (w->keep[i] && c != sandShade && c != feltShade)
                        continue;
                    if (y >= 252 && (c == letters[0] || c == letters[1] || c == letters[2]))
                        continue;
                    if (margin)
                    {
                        double weight = fmax(0, fmin(1, fmin(x + 1 - outer, inner - x)));
                        floor[i] = (uint16_t)(Round(17 + Mul(14, weight)) << 11 | 27 << 6 | Round(18 + Mul(3, weight)) << 1);
                    }
                    else
                        floor[i] = SAND;
                }
        }
    for (int y = 80; y < 155; y++)
        for (int x = 16; x < 222; x++)
        {
            int c = bg3[y * WIDTH + x];
            if ((c == sandShade || c == feltShade || c == felt)
                && (x - 120) * (x - 120) + (y - 194) * (y - 194) > 102 * 102)
                floor[y * WIDTH + x] = SAND;
        }
    for (int y = 148; y < 204; y++)
        for (int x = 44; x < 55; x++)
            floor[y * WIDTH + x] = GREEN;
    for (int y = 188; y < 235; y++)
        for (int x = 23; x < 59; x++)
            if (!(x + y < 224 || y > 188 + Mul(.74, x) || x < 25 + Mul(.53, y - 200)))
                floor[y * WIDTH + x] = bg3[y * WIDTH + x] == amber ? ORANGE : GREEN;
    for (int y = 168; y < 216; y++)
        for (int x = 152; x < 187; x++)
        {
            int c = bg3[y * WIDTH + x];
            if (2 * x + y >= 2 * 261 && 2 * x + y <= 2 * 268 && c != navy && c != pale)
                floor[y * WIDTH + x] = GREEN;
        }
    for (int y = 215; y < 249; y++)
        for (int x = 154; x < 191; x++)
        {
            int i = y * WIDTH + x;
            if (y < 241 && (bg3[i] == amber || bg3[i] == brown))
                floor[i] = ORANGE;
            else if (171 <= x && x < 188 && y >= 228)
                floor[i] = 2 * x + y >= 2 * 299 ? SAND : GREEN;
        }
    for (int y = 228; y < 241; y++)
    {
        double edge = 178 - Mul(.96, y - 228);
        for (int x = 166; x < 179; x++)
        {
            uint16_t *p = &floor[y * WIDTH + x];
            double t = Clamp(edge - x, 0, 1);
            if (*p == GREEN || *p == ORANGE)
                *p = (uint16_t)(Round(17 + Mul(14, t)) << 11 | Round(27 - Mul(7, t)) << 6 | Round(18 - Mul(17, t)) << 1);
        }
    }
}

/* Sapphire's EVO and GET: the live sand and arrows back, up to their brown
 * outline on each row. */
static void SapphireArrows(Work *w)
{
    static const Rgb live[] = {{255, 173, 115}, {255, 222, 173}, {239, 140, 82}, {239, 198, 156}};
    ColourSet set = {0};
    int keyline = Find(w, 99, 82, 66);
    uint16_t *floor = w->out->floor;

    ADD_COLOURS(w, set, live);
    for (int y = 240; y < 310; y++)
        for (int side = 0; side < 2; side++)
            for (int k = 0; k < (side ? 55 : 62); k++)
            {
                int i = y * WIDTH + (side ? 224 - k : 8 + k);
                if (w->bg3[i] == keyline)
                    break;
                if (set[w->bg3[i]])
                    floor[i] = 0xFFFF;
                else if (y >= 254 && y < 306)
                    floor[i] = 31 << 11 | 21 << 6 | 14 << 1;
            }
    for (int y = 242; y < 254; y++)
        for (int x = -5; x < 5; x++)
            floor[y * WIDTH + 30 + x] = floor[y * WIDTH + 210 + x] = 0xFFFF;
}

/* floor_shadows: the painted shadows the floor still shows live, where their
 * patch touches something raised. False: more kinds than there is room for. */
static bool FloorShadows(Work *w, const uint8_t *footprint, int rows)
{
    uint8_t index[COLOURS] = {0};
    int pairs = 0;

    /* (The colours' numbers are in Python's order for the pairs.) */
    for (int c = 1; c < w->colourCount; c++)
    {
        if (w->lit[c] == c)
            continue;
        if (pairs == NX_ROM_TABLE_SHADOW_PAIRS)
            return false;
        Rgb dark = w->colours[c], lit = w->colours[w->lit[c]];
        memcpy(w->out->floorShadowPairs[pairs], (uint8_t[6]){dark.r, dark.g, dark.b, lit.r, lit.g, lit.b}, 6);
        index[c] = (uint8_t)++pairs;
    }
    w->out->floorShadowPairCount = (uint32_t)pairs;
    for (int i = 0; i < MAP; i++)
        w->flags[i] = w->walls[i] > 0 || w->cabinet[i] > 0 || w->rampsDrawn[i] || (i < rows * WIDTH && footprint[i]);
    Distance(w, w->flags, WIDTH, ROWS, w->squared);
    /* Grown from the shadows near a piece: the same patches whole. */
    int count = 0;
    memset(w->seen, 0, sizeof(w->seen));
    for (int i = 0; i < MAP; i++)
    {
        w->flags[i] = i < w->floorEnd * WIDTH && (w->out->floor[i] & 1) && index[w->bg3[i]];
        if (w->flags[i] && w->squared[i] <= 2 * 2) /* SHADOW_NEAR */
            w->seen[i] = 1, w->queue[count++] = i;
    }
    Flood(w, w->seen, w->flags, WIDTH, ROWS, count, true);
    for (int i = 0; i < MAP; i++)
        w->out->floorShadows[i] = w->seen[i] ? index[w->bg3[i]] : 0;
    return true;
}

/* The cabinet around the table: the most common colour below the floor. */
static uint32_t Backdrop(const Work *w)
{
    const uint16_t *floor = w->out->floor;
    int from = w->floorEnd * WIDTH, to = w->length * WIDTH, best = 0;
    uint16_t t = 0;

    /* (Four zones' colours at most: counting each where it first comes.) */
    for (int i = from; i < to; i++)
    {
        int n = 0;
        bool first = true;
        if (i > from && floor[i] == floor[i - 1])
            continue;
        for (int j = from; j < i && first; j++)
            first = floor[j] != floor[i];
        for (int j = i; j < to && first; j++)
            n += floor[j] == floor[i];
        if (n > best)
            best = n, t = floor[i];
    }
    return (uint32_t)(t >> 11 & 31) << 19 | (uint32_t)(t >> 6 & 31) << 11 | (uint32_t)(t >> 1 & 31) << 3;
}

static bool MakeTable(Work *w, const uint8_t *modelHeights, int heightRows)
{
    NxRomTable *out = w->out;
    const Board *b = w->board;

    if (!LoadArt(w))
        return false;
    /* wall_paint: the walls' painted faces and outlines. */
    for (int c = 1; c < w->colourCount; c++)
    {
        Rgb p = w->colours[c];
        w->wallPaint[c] = (p.b > p.r + 40 && p.b >= p.g && Min(p.r, Min(p.g, p.b)) < 200)
                          || (p.r == 255 && p.g == 255 && p.b == 255);
    }
    LoadCollision(w, b->floor, b->floorPages, w->floorTypes);
    LoadCollision(w, b->ramps, b->rampPages, w->rampTypes);
    Relief(w);
    if (w->main)
    {
        Pockets(w);
        KeepDrawing(w);
    }
    for (int i = 0; i < w->length * WIDTH; i++)
    {
        w->play[i] = fmax(w->walls[i], w->cabinet[i]) <= 0.25 || w->holeOf[i];
        out->floorCover[i] = w->walls[i] < 1.5; /* SHAPE_MARGIN */
    }
    PaintedShadows(w);
    if (w->main)
    {
        PieceColours(w);
        if (w->ruby)
            RampPaint(w);
        BallClearance(w);
        PaintedFaces(w);
    }
    Edge(w);
    FloorTexture(w);
    if (w->main)
    {
        RampChannel(w);
        RampField(w);
        if (!w->ruby)
            WireCells(w);
        ModelFloor(w, modelHeights, heightRows);
        if (w->ruby)
            RubySideLanes(w);
        else
            SapphireArrows(w);
        if (!FloorShadows(w, modelHeights, heightRows))
            return false;
        if (w->ruby && !RampProfiles(w))
            return false;
    }
    out->rows = (uint32_t)w->length;
    out->liveArt = w->main;
    out->backdrop = Backdrop(w);
    return true;
}

bool NxRomTables_Make(const uint8_t *rom, int table, const uint8_t *modelHeights, unsigned heightRows,
                      NxRomTable *out)
{
    Work *w;
    bool made;

    if (rom == NULL || out == NULL || table < 0 || table >= NX_ROM_TABLE_COUNT || (table < 2 && modelHeights == NULL))
        return false;
    memset(out, 0, sizeof(*out));
    w = calloc(1, sizeof(*w));
    if (w == NULL)
        return false;
    w->rom = rom;
    w->board = &sBoards[table];
    w->main = table < 2;
    w->ruby = table == 0;
    w->length = w->board->length;
    w->floorEnd = w->board->floorEnd;
    w->out = out;
    made = MakeTable(w, modelHeights, Min((int)heightRows, w->length));
    free(w);
    return made;
}

/* ── The flippers (gen_walls.py) ────────────────────────────────────────── */

enum { FLIPPER = 96, FLIPPER_MAP = FLIPPER * FLIPPER };

typedef struct
{
    uint8_t filled[FLIPPER_MAP], edge[FLIPPER_MAP], seen[FLIPPER_MAP];
    int16_t line[FLIPPER_MAP], best[FLIPPER_MAP];
    int points[FLIPPER_MAP][2], hull[2 * FLIPPER_MAP][2];
} FlipperWork;

/* The order a line goes on in. */
static const int kNeighbours[8][2] = {{1, 0}, {0, 1}, {-1, 0}, {0, -1}, {1, 1}, {-1, 1}, {1, -1}, {-1, -1}};

/* The neighbour k of sample i, or -1 off the map. */
static int Neighbour(int i, int k)
{
    int x = i % FLIPPER + kNeighbours[k][0], y = i / FLIPPER + kNeighbours[k][1];
    return x < 0 || x >= FLIPPER || y < 0 || y >= FLIPPER ? -1 : y * FLIPPER + x;
}

/* boundary_loop and trace: the longest line along the filled samples' edge (in
 * f->best; how many samples). */
static int BoundaryLoop(FlipperWork *f)
{
    int longest = 0, longestTotal = 0;

    for (int i = 0; i < FLIPPER_MAP; i++)
    {
        f->edge[i] = 0;
        for (int k = 0; k < 4 && f->filled[i]; k++)
            if (Neighbour(i, k) < 0 || !f->filled[Neighbour(i, k)])
                f->edge[i] = 1;
    }
    memset(f->seen, 0, sizeof(f->seen));
    /* Lines' ends first: by how many neighbours, then by rows. */
    for (int degree = 0; degree <= 8; degree++)
        for (int start = 0; start < FLIPPER_MAP; start++)
        {
            int n = 0, count = 0, at = start;
            if (!f->edge[start] || f->seen[start])
                continue;
            for (int k = 0; k < 8; k++)
                n += Neighbour(start, k) >= 0 && f->edge[Neighbour(start, k)];
            if (n != degree)
                continue;
            while (at >= 0)
            {
                int from = at;
                f->seen[at] = 1;
                f->line[count++] = (int16_t)at;
                at = -1;
                for (int k = 0; k < 8 && at < 0; k++)
                {
                    int j = Neighbour(from, k);
                    if (j >= 0 && f->edge[j] && !f->seen[j])
                        at = j;
                }
            }
            /* A closed line has its first sample twice (only its length
             * counts here: the hull is the same). */
            int end = f->line[count - 1], total = count;
            if (count > 2 && abs(end % FLIPPER - start % FLIPPER) <= 1 && abs(end / FLIPPER - start / FLIPPER) <= 1)
                total++;
            if (total > 1 && total > longestTotal)
            {
                memcpy(f->best, f->line, (size_t)count * sizeof(f->line[0]));
                longest = count, longestTotal = total;
            }
        }
    return longest;
}

static int ComparePoints(const void *a, const void *b)
{
    const int *p = a, *q = b;
    return p[0] != q[0] ? p[0] - q[0] : p[1] - q[1];
}

static int Cross(const int *o, const int *a, const int *b)
{
    return (a[0] - o[0]) * (b[1] - o[1]) - (a[1] - o[1]) * (b[0] - o[0]);
}

/* convex_hull (a monotone chain) of f->points, into f->hull. How many. */
static int ConvexHull(FlipperWork *f, int count)
{
    int n = 1, size = 0;

    if (count == 0)
        return 0;
    qsort(f->points, (size_t)count, sizeof(f->points[0]), ComparePoints);
    for (int i = 1; i < count; i++)
        if (ComparePoints(f->points[i], f->points[n - 1]) != 0)
            memmove(f->points[n++], f->points[i], sizeof(f->points[0]));
    if (n < 3)
    {
        memcpy(f->hull, f->points, (size_t)n * sizeof(f->points[0]));
        return n;
    }
    for (int pass = 0; pass < 2; pass++)
    {
        int base = size;
        for (int i = 0; i < n; i++)
        {
            const int *p = f->points[pass ? n - 1 - i : i];
            while (size - base >= 2 && Cross(f->hull[size - 2], f->hull[size - 1], p) <= 0)
                size--;
            memcpy(f->hull[size++], p, sizeof(f->hull[0]));
        }
        size--; /* the other pass starts there */
    }
    return size;
}

bool NxRomTables_Flippers(const uint8_t *rom, NxRomFlippers *out)
{
    FlipperWork *f;
    bool made = true;

    if (rom == NULL || out == NULL)
        return false;
    memset(out, 0, sizeof(*out));
    f = malloc(sizeof(*f));
    if (f == NULL)
        return false;
    for (int frame = 0; frame < NX_ROM_FLIPPER_FRAMES && made; frame++)
    {
        const uint8_t *values = rom + ROM_COLLISION_FLIPPER_COLLISION_ALL_96X96_BIN + frame * FLIPPER_MAP * 2;
        for (int i = 0; i < FLIPPER_MAP; i++)
            f->filled[i] = (values[2 * i] & 15) != 0;
        int count = BoundaryLoop(f);
        /* Each sample one radius away from the ball. (No angle the map can
         * have puts it near enough to a half for a library's sine to
         * matter.) */
        for (int i = 0; i < count; i++)
        {
            int at = f->best[i];
            double a = (Read16(values + 2 * at) & 0xFFF0) * 2 * 3.14159265358979323846 / 65536;
            f->points[i][0] = Round(at % FLIPPER - Mul(RADIUS, cos(a)));
            f->points[i][1] = Round(at / FLIPPER + Mul(RADIUS, sin(a)));
        }
        count = ConvexHull(f, count);
        made = count <= NX_ROM_FLIPPER_POINTS;
        if (!made)
            break;
        out->frames[frame].count = (uint16_t)count;
        for (int i = 0; i < count; i++)
        {
            out->frames[frame].points[i][0] = (int16_t)f->hull[i][0];
            out->frames[frame].points[i][1] = (int16_t)f->hull[i][1];
        }
        for (int i = 1; i < count - 1; i++)
        {
            uint8_t *t = out->frames[frame].triangles[out->frames[frame].triangleCount++];
            t[0] = 0, t[1] = (uint8_t)i, t[2] = (uint8_t)(i + 1);
        }
    }
    free(f);
    return made;
}
