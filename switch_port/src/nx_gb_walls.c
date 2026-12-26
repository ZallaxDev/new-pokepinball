/* See nx_gb_walls.h. */
#include "nx_gb_walls.h"

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

/* All of it is in whole numbers: a recorded game has to meet the same walls
 * on every machine, and their floating point does not round alike. */

enum
{
    MAP_W = GB_MAP_W, MAP_H = GB_MAP_H,
    SEAM = 152,         /* over it the upper half's map, from it the lower's */
    LOWER = 136,        /* where the lower half begins */
    DRAIN = 304,        /* under it the ball is lost */
    BONUS_DRAIN = 176,  /* (the bonus boards' maps end there) */
    POST_TOP = 286, POST_LEFT = 74, POST_RIGHT = 86,
    KIND_NORMAL = 1, KIND_BUMPER = 2, KIND_SLINGSHOT = 3, KIND_OUTER = 4,
    SIDE_MASKS = 0x3800, /* the walls beside the flippers, in 3 positions */
    BONUS_SIDE_MASKS = 0x3B00,
};

/* A pixel of the old game is 56 of these, and half a one of the new table's 20. */
#define UNIT 56
#define HALF 20

/* The ball's, for CheckStageCollision: its points are 4 pixels from the centre,
 * and the lanes beside the slingshots leave no room for more. */
#define RADIUS (7 * UNIT / 2)
#define AROUND (13 * UNIT / 2) /* what of the wall gives its direction */

typedef GbMap Map;

/* StageRedFieldTopCollisionAttributesPointers: map and masks of each state. */
static const struct { uint8_t mapBank; uint16_t map; uint8_t maskBank; uint16_t masks; } kRedTop[GB_WALLS_STATES] = {
    {0x2E, 0x5800, 0x2E, 0x7000}, {0x2E, 0x5000, 0x2E, 0x7000},
    {0x2E, 0x4800, 0x2E, 0x7800}, {0x2E, 0x4000, 0x2E, 0x7800},
    {0x2D, 0x7400, 0x2F, 0x4000}, {0x2D, 0x6C00, 0x2F, 0x4000},
    {0x2C, 0x7000, 0x2F, 0x4800}, {0x2F, 0x5000, 0x2F, 0x4800},
};

/* StageBlueFieldTopCollisionAttributesPointers, which has only the launcher's
 * lane to open and close. */
static const uint16_t kBlueTop[2] = {0x5000, 0x6800};

static const uint8_t *Rom(const uint8_t *rom, int bank, int address)
{
    return rom + bank * 0x4000 + (address & 0x3FFF);
}

/* Rows from..to of a half that begins at the row top, into the whole table's
 * map. sideMasks: where the walls beside the flippers are, if it has them. */
static void ReadHalf(const uint8_t *rom, const uint8_t *map, const uint8_t *masks, int sideMasks, int top, int from, int to, Map *out)
{
    for (int y = from; y < to; y++)
    {
        int row = y - top;

        for (int x = 0; x < MAP_W; x++)
        {
            int id = map[(row >> 3) * 32 + (x >> 3)], bits;

            if (sideMasks == 0 || id < 0xD0)
                bits = masks[id * 8 + (row & 7)];
            else if (id < 0xE0)
                bits = 0; /* where the Pokémon to catch is */
            else
            {
                /* The rail, without the flipper, that is in none of the three alike. */
                const uint8_t *side = rom + sideMasks + (id >> 4 & 1) * 0x180 + (id & 15) * 8 + (row & 7);
                bits = side[0] & side[0x80] & side[0x100];
            }
            out->solid[y][x] = bits >> (7 - (x & 7)) & 1;
            out->id[y][x] = id;
        }
    }
}

/* Red's Digletts, a little further into the wall, for the ball that comes down an
 * alley: on the old table it goes by them without touching, by two or three
 * pixels, and with Ruby's physics it comes that much nearer. */
#define DIGLETT_BACK 3

static void DrawBackDigletts(GbMap *map)
{
    for (int y = SEAM; y < GB_MAP_H; y++)
        for (int x = DIGLETT_BACK; x < MAP_W; x++)
        {
            int left = x - DIGLETT_BACK, right = MAP_W - 1 - left;

            /* (Each from its wall's side on, so that what is read is still as it was.) */
            if (map->id[y][left] == 0x64 || map->id[y][left] == 0x65)
                map->solid[y][left] &= map->solid[y][x];
            if (map->id[y][right] == 0x68 || map->id[y][right] == 0x69)
                map->solid[y][right] &= map->solid[y][right - DIGLETT_BACK];
        }
}

static int FloorDiv(int a, int b)
{
    return a >= 0 ? a / b : -((-a + b - 1) / b);
}

/* What the old game counts as struck (*_stage_game_object_collision.asm): the
 * ball touches one of the thing's pieces, and its centre is within the thing's
 * box. (The pieces are drawn in other walls too.) The box: half its size, and
 * its places on the table, in the old game's pixels. */
typedef struct
{
    uint8_t object;
    bool lower; /* its pieces are the lower half's: each half has its own */
    uint8_t w, h, pieces[22], count;
    struct { uint8_t x, y; } at[3];
} Thing;

static const Thing kRedThings[] = {
    {GB_OBJECT_VOLTORB, false, 14, 14, {0xE0, 0xE1, 0xE2, 0xE3, 0xE4, 0xE5, 0xE6, 0xE7, 0xE8, 0xE9, 0xEA, 0xEB, 0xEC, 0xED, 0xEE, 0xEF, 0xF0, 0xF1, 0xF2, 0xF3, 0xF4, 0xF5}, 22,
     {{0x42, 0x66}, {0x5A, 0x5C}, {0x55, 0x78}}},
    {GB_OBJECT_STARYU, false, 8, 6, {0x10, 0x11, 0x12}, 3, {{0x40, 0x90}}},
    {GB_OBJECT_STARYU, true, 8, 6, {0x56, 0x5B, 0x5C}, 3, {{0x40, LOWER + 0x08}}},
    {GB_OBJECT_SLINGSHOT, true, 6, 11, {0x32, 0x3F, 0x37, 0x3C, 0x34, 0x31, 0x3E, 0x36, 0x3B, 0x3D}, 10, {{0x30, LOWER + 0x66}, {0x6F, LOWER + 0x66}}},
    {GB_OBJECT_MULTIPLIER, true, 7, 7, {0x4C, 0x4B, 0x48, 0x47, 0x4D, 0x4A}, 6, {{0x2C, LOWER + 0x20}, {0x74, LOWER + 0x20}}},
    {GB_OBJECT_DIGLETT, true, 8, 12, {0x64, 0x65, 0x68, 0x69}, 4, {{0x20, LOWER + 0x40}, {0x80, LOWER + 0x40}}},
};

static const Thing kBlueThings[] = {
    {GB_OBJECT_VOLTORB, false, 14, 14, {0x5E, 0x5F, 0x60, 0x61, 0x62, 0x63, 0x64, 0x65, 0x98, 0x66, 0x67, 0x68, 0x69, 0x6A, 0x6B, 0x99, 0x6C, 0x6D, 0x6E, 0x6F}, 20,
     {{0x3A, 0x56}, {0x4F, 0x45}, {0x64, 0x56}}},
    {GB_OBJECT_SLINGSHOT, true, 6, 11, {0x34, 0x3F, 0x39, 0x3C, 0x38, 0x37, 0x33, 0x32, 0x3E, 0x3D, 0x3B, 0x3A, 0x36, 0x35, 0x31, 0x30}, 16,
     {{0x30, LOWER + 0x66}, {0x6F, LOWER + 0x66}}},
    {GB_OBJECT_MULTIPLIER, true, 9, 8, {0x56, 0x59, 0x58, 0x57, 0x1C, 0x5A, 0x5B, 0x5C, 0x5D, 0x1D}, 10, {{0x2C, LOWER + 0x20}, {0x74, LOWER + 0x20}}},
    {GB_OBJECT_DIGLETT, true, 8, 12, {0x5E, 0x5F, 0x24, 0x25}, 4, {{0x22, LOWER + 0x3E}, {0x7D, LOWER + 0x3D}}},
};

/* The piece touched, id at the row idY; the ball's centre at x, y, in units. */
static int ObjectAt(bool blue, int id, int idY, int x, int y)
{
    const Thing *things = blue ? kBlueThings : kRedThings;
    int count = blue ? sizeof(kBlueThings) / sizeof(Thing) : sizeof(kRedThings) / sizeof(Thing);

    x = FloorDiv(x, UNIT), y = FloorDiv(y, UNIT);
    for (const Thing *t = things; t < things + count; t++)
        if (t->lower == (idY >= SEAM) && memchr(t->pieces, id, t->count) != NULL)
            for (int i = 0; i < 3 && t->at[i].x != 0; i++)
                if (abs(x - t->at[i].x) < t->w && abs(y - t->at[i].y) < t->h)
                    return t->object;
    return GB_OBJECT_WALL;
}

/* The direction x, y (y down): 0x4000 is up and 0 to the right. (By turning
 * it to the right in halving steps; within 2 of 65536.) */
static uint16_t Direction(int64_t x, int64_t y)
{
    static const uint16_t steps[] = {0x2000, 0x12E4, 0x09FB, 0x0511, 0x028B, 0x0146, 0x00A3, 0x0051, 0x0029, 0x0014, 0x000A, 0x0005, 0x0003, 0x0001};
    uint16_t angle = 0;

    y = -y;
    if (x < 0)
        x = -x, y = -y, angle = 0x8000;
    x *= 1 << 14, y *= 1 << 14; /* (they are under 2^40) */
    for (unsigned i = 0; i < sizeof(steps) / sizeof(steps[0]); i++)
    {
        int64_t dx = x >> i, dy = y >= 0 ? y >> i : -(-y >> i); /* (x is never under 0) */

        if (y > 0)
            x += dy, y -= dx, angle += steps[i];
        else if (y < 0)
            x -= dy, y += dx, angle -= steps[i];
    }
    return angle;
}

/* The same walls with what is all round them, and for each row what lets a run
 * of its pixels be added up at once. */
#define PAD 32
#define ROW_W (MAP_W + 2 * PAD)

typedef struct
{
    int16_t before[ROW_W + 1], after[ROW_W + 1]; /* the nearest wall before each pixel, and from it on */
    int32_t sum[4][ROW_W + 1];                   /* of the walls before it: how many, and their places, squared and cubed */
} Row;

static uint16_t roots[AROUND]; /* for each distance up or down, the farthest to a side (Roots) */

static void Roots(void)
{
    for (int dy = 0, half = AROUND - 1; dy < AROUND; dy++)
    {
        while (half * half >= AROUND * AROUND - dy * dy)
            half--;
        roots[dy] = half;
    }
}

/* (Beyond the map all is wall, but for the way out at its foot.) */
static void ReadRows(const Map *map, Row *rows)
{
    Roots();
    for (int j = 0; j < MAP_H + PAD; j++)
    {
        const uint8_t *solid = j >= PAD ? map->solid[j - PAD] : NULL;
        Row *row = &rows[j];

        for (int k = 0; k < 4; k++)
            row->sum[k][0] = 0;
        row->before[0] = -10000;
        for (int i = 0; i < ROW_W; i++)
        {
            int wall = solid == NULL || i < PAD || i >= PAD + MAP_W || solid[i - PAD], at = wall;

            for (int k = 0; k < 4; k++, at *= i)
                row->sum[k][i + 1] = row->sum[k][i] + at;
            row->before[i + 1] = wall ? i : row->before[i];
        }
        row->after[ROW_W] = 10000;
        for (int i = ROW_W - 1; i >= 0; i--)
            row->after[i] = row->sum[0][i + 1] != row->sum[0][i] ? i : row->after[i + 1];
    }
}

/* The ball's centre at x, y: the piece of the nearest wall, if it is nearer
 * than its radius. */
static bool Nearest(const Map *map, const Row *rows, int x, int y, int *id, int *idY)
{
    int best = RADIUS * RADIUS, column = FloorDiv(x, UNIT) + PAD, row0 = FloorDiv(y, UNIT), u = x + PAD * UNIT - UNIT / 2;

    for (int j = row0 - 4; j <= row0 + 4 && j < MAP_H; j++)
    {
        const Row *row = &rows[j + PAD];
        int dy = abs(y - (j * UNIT + UNIT / 2)) - UNIT / 2, at[3] = {row->before[column], column, row->after[column + 1]};

        dy = dy > 0 ? dy : 0;
        if (dy >= RADIUS)
            continue;
        for (int k = 0; k < 3; k++)
        {
            int dx = abs(u - at[k] * UNIT) - UNIT / 2, d;

            if (k == 1 && row->after[column] != column)
                continue;
            dx = dx > 0 ? dx : 0;
            d = dx * dx + dy * dy;
            if (dx < RADIUS && d < best)
            {
                bool inside = j >= 0 && at[k] >= PAD && at[k] < PAD + MAP_W;

                best = d;
                *id = inside ? map->id[j][at[k] - PAD] : 0, *idY = j;
            }
        }
    }
    return best < RADIUS * RADIUS;
}

/* The direction away from all the wall that is near: from each pixel, more the
 * nearer it is. */
static void Away(const Row *rows, int x, int y, int64_t *awayX, int64_t *awayY)
{
    int64_t sumX = 0, sumY = 0, u = x + PAD * UNIT - UNIT / 2; /* (from the middle of the first one) */
    int top = FloorDiv(y - AROUND, UNIT);

    for (int j = top; j <= top + 14 && j < MAP_H; j++)
    {
        const Row *row = &rows[j + PAD];
        int dy = y - (j * UNIT + UNIT / 2), reach = AROUND * AROUND - dy * dy, half, from, to;
        int64_t n, s1, s2, s3, dx1, dx2, dx3;

        if (reach <= 0)
            continue;
        half = roots[abs(dy)]; /* the pixels whose middle is nearer than that */
        from = ((int)u - half + UNIT - 1) / UNIT, to = ((int)u + half) / UNIT + 1;
        n = row->sum[0][to] - row->sum[0][from];
        if (n == 0)
            continue;
        s1 = row->sum[1][to] - row->sum[1][from], s2 = row->sum[2][to] - row->sum[2][from], s3 = row->sum[3][to] - row->sum[3][from];
        s1 *= UNIT, s2 *= UNIT * UNIT, s3 *= UNIT * UNIT * UNIT;
        dx1 = u * n - s1;
        dx2 = u * u * n - 2 * u * s1 + s2;
        dx3 = u * u * u * n - 3 * u * u * s1 + 3 * u * s2 - s3;
        sumX += reach * dx1 - dx3, sumY += dy * (reach * n - dx2);
    }
    *awayX = sumX, *awayY = sumY;
}

/* Of the pixels over and to the left of each corner, how many are wall, with
 * what is all round the map; and how many are not as in another state of it. */
typedef struct
{
    int32_t wall[MAP_H + 2 * PAD + 1][ROW_W + 1], other[MAP_H + 2 * PAD + 1][ROW_W + 1];
} Counts;

static void Count(const Map *map, const Map *base, Counts *c)
{
    memset(c->wall[0], 0, sizeof(c->wall[0])), memset(c->other[0], 0, sizeof(c->other[0]));
    for (int y = 0; y < MAP_H + 2 * PAD; y++)
    {
        int32_t wall = 0, other = 0;

        c->wall[y + 1][0] = c->other[y + 1][0] = 0;
        for (int x = 0; x < ROW_W; x++)
        {
            int mx = x - PAD, my = y - PAD;
            bool inside = mx >= 0 && mx < MAP_W && my >= 0 && my < MAP_H;

            wall += inside ? map->solid[my][mx] : my < MAP_H;
            other += base != NULL && inside && (map->solid[my][mx] != base->solid[my][mx] || map->id[my][mx] != base->id[my][mx]);
            c->wall[y + 1][x + 1] = c->wall[y][x + 1] + wall, c->other[y + 1][x + 1] = c->other[y][x + 1] + other;
        }
    }
}

/* In the 15 x 15 pixels round x, y, in units: how many. */
static int Around(int32_t count[MAP_H + 2 * PAD + 1][ROW_W + 1], int x, int y)
{
    int left = FloorDiv(x, UNIT) + PAD - 7, top = FloorDiv(y, UNIT) + PAD - 7;

    return count[top + 15][left + 15] - count[top][left + 15] - count[top + 15][left] + count[top][left];
}

/* Those are all on the map. */
static bool OnMap(int x, int y)
{
    int left = FloorDiv(x, UNIT) - 7, top = FloorDiv(y, UNIT) - 7;

    return left >= 0 && top >= 0 && left + 15 <= MAP_W && top + 15 <= MAP_H;
}

static void ReadTable(const uint8_t *rom, bool blue, int state, Map *map)
{
    memset(map, 0, sizeof(*map));
    if (blue)
        ReadHalf(rom, Rom(rom, 0x30, kBlueTop[state]), Rom(rom, 0x30, 0x4800), 0, 0, 0, SEAM, map),
        ReadHalf(rom, Rom(rom, 0x31, 0x4000), Rom(rom, 0x2B, 0x7000), SIDE_MASKS, LOWER, SEAM, DRAIN, map);
    else
        ReadHalf(rom, Rom(rom, kRedTop[state].mapBank, kRedTop[state].map), Rom(rom, kRedTop[state].maskBank, kRedTop[state].masks),
                 0, 0, 0, SEAM, map),
        ReadHalf(rom, Rom(rom, 0x2F, 0x5800), Rom(rom, 0x36, 0x5000), SIDE_MASKS, LOWER, SEAM, DRAIN, map);
    /* The post between the flippers is only drawn, as Ruby's: her flippers come
     * down closer to it than the old table's, and the ball stayed on the three
     * for good. */
    for (int y = POST_TOP; y < DRAIN; y++)
        memset(&map->solid[y][POST_LEFT], 0, POST_RIGHT - POST_LEFT);
    /* The way out goes on down. */
    for (int y = DRAIN; y < MAP_H; y++)
        memcpy(map->solid[y], map->solid[DRAIN - 1], MAP_W), memcpy(map->id[y], map->id[DRAIN - 1], MAP_W);
}

int GbWalls_TableSolid(const uint8_t *rom, bool blue, int state, int x, int y)
{
    static Map map;
    static int read = -1;

    if (state + blue * GB_WALLS_STATES != read)
        ReadTable(rom, blue, state, &map), read = state + blue * GB_WALLS_STATES;
    return x >= 0 && x < MAP_W && y >= 0 && y < MAP_H && map.solid[y][x];
}

/* What the ball's centre touches at x, y: 0, nothing; or the direction away
 * from it, and KIND_OUTER. */
static uint16_t Cell(const Map *map, const Row *rows, Counts *count, int x, int y, int64_t *awayX, int64_t *awayY, int *id, int *idY)
{
    int walls = Around(count->wall, x, y);

    *awayX = *awayY = 0, *id = -1;
    if (walls == 0)
        return 0;
    /* (Deep in a wall there is no direction: the ball does not get there.) */
    if (walls == 15 * 15 && OnMap(x, y))
        return KIND_OUTER;
    if (!Nearest(map, rows, x, y, id, idY))
        return 0;
    Away(rows, x, y, awayX, awayY);
    return (Direction(*awayX, *awayY) & 0xFFF0) | KIND_OUTER;
}

/* The skin of a wall is its inner side, where the ball stays. (With
 * openFoot, what is under the last row is another's.) */
static void Skin(uint16_t *cells, int rows, bool openFoot)
{
    for (int py = 0; py < rows; py++)
        for (int px = 0; px < GB_WALLS_W; px++)
        {
            uint16_t *cell = &cells[py * GB_WALLS_W + px];

            if ((*cell & 15) == KIND_OUTER
                && ((px > 0 && !cell[-1]) || (px < GB_WALLS_W - 1 && !cell[1]) || (py > 0 && !cell[-GB_WALLS_W])
                    || ((py < rows - 1 || openFoot) && !cell[GB_WALLS_W])))
                *cell = (*cell & 0xFFF0) | KIND_NORMAL;
        }
}

/* One cell of a table's walls, and its object. */
static uint16_t TableCell(bool blue, const Map *map, const Row *lines, Counts *count, int x, int y, uint8_t *object)
{
    int64_t awayX, awayY;
    int id, idY = 0;
    uint16_t cell = Cell(map, lines, count, x, y, &awayX, &awayY, &id, &idY);

    *object = GB_OBJECT_WALL;
    if (cell == 0 || id < 0)
        return cell;
    *object = ObjectAt(blue, id, idY, x, y);
    if (*object == GB_OBJECT_VOLTORB)
        return (cell & 0xFFF0) | KIND_BUMPER;
    /* (Only its long side throws the ball.) */
    if (*object == GB_OBJECT_SLINGSHOT && awayY < 0 && (x < 80 * UNIT ? awayX > 0 : awayX < 0) && llabs(awayX) > llabs(awayY))
        return (cell & 0xFFF0) | KIND_SLINGSHOT;
    return cell;
}

/* The middle of a cell, in units. */
static int CellX(int px)
{
    return 80 * UNIT + (px * 10 - GB_AXIS_X10) * HALF / 10;
}

static int CellY(int py)
{
    return 553 * UNIT / 2 + (py - GB_PIVOT_Y) * HALF;
}

void GbWalls_DiglettsBack(const uint8_t *rom, const GbWalls *walls, GbDigletts *out)
{
    static Map map;
    static Counts count;
    static Row lines[MAP_H + PAD];

    ReadTable(rom, false, 0, &map), DrawBackDigletts(&map);
    Count(&map, NULL, &count), ReadRows(&map, lines);
    for (int i = 0; i < GB_DIGLETTS_H; i++)
        for (int px = 0; px < GB_WALLS_W; px++)
            out->cell[i][px] = TableCell(false, &map, lines, &count, CellX(px), CellY(GB_DIGLETTS_TOP + i), &out->object[i][px]);
    Skin(out->cell[0], GB_DIGLETTS_H, false);
    /* (The first row and the last are as the table's: no Diglett is that far.) */
    for (int i = 0; i < GB_DIGLETTS_H; i += GB_DIGLETTS_H - 1)
        memcpy(out->cell[i], walls->cell[GB_DIGLETTS_TOP + i], sizeof(out->cell[i]));
}

void GbWalls_Table(const uint8_t *rom, bool blue, int state, const GbWalls *first, GbWalls *walls)
{
    static Map map, base;
    static Counts count;
    static Row lines[MAP_H + PAD];
    int rows = first != NULL ? GB_WALLS_TOP_H : GB_WALLS_H;

    ReadTable(rom, blue, state, &map);
    if (first != NULL)
        ReadTable(rom, blue, 0, &base);
    Count(&map, first != NULL ? &base : NULL, &count), ReadRows(&map, lines);
    for (int py = 0; py < rows; py++)
        for (int px = 0; px < GB_WALLS_W; px++)
        {
            int x = CellX(px), y = CellY(py);

            /* (Nothing near is other than in the first state. Skin does its part again.) */
            if (first != NULL && Around(count.other, x, y) == 0)
            {
                uint16_t cell = first->cell[py][px];

                walls->cell[py][px] = (cell & 15) == KIND_NORMAL ? (cell & 0xFFF0) | KIND_OUTER : cell;
                walls->object[py][px] = first->object[py][px];
            }
            else
                walls->cell[py][px] = TableCell(blue, &map, lines, &count, x, y, &walls->object[py][px]);
        }

    /* The launcher's lane is as deep as Ruby's: the launcher moves as Spoink does. */
    for (int py = GB_LANE_FOOT; py < rows; py++)
        for (int px = GB_LANE_X; px < GB_WALLS_W; px++)
            walls->cell[py][px] = 0x4000 | KIND_OUTER, walls->object[py][px] = GB_OBJECT_WALL;

    Skin(walls->cell[0], rows, first != NULL);
}

/* ── The bonus boards ───────────────────────────────────────────────────── */

/* The walls with the way in open and closed, and what is drawn with their
 * pieces and is not wall: the things on the board (from, to). */
static const struct { uint8_t mapBank; uint16_t map[2]; uint8_t maskBank; uint16_t masks; uint8_t things[2][2]; } kBonus[GB_BONUS_COUNT] = {
    [GB_BONUS_GENGAR] = {0, {0, 0}, 0x36, 0x7600, {{0x19, 0x20}, {0x27, 0x27}}}, /* (its two maps are in two banks) */
    [GB_BONUS_MEWTWO] = {0x32, {0x6000, 0x6800}, 0x36, 0x7C80, {{0x10, 0x1B}, {0, 0}}},
    [GB_BONUS_MEOWTH] = {0x33, {0x4800, 0x5000}, 0x0D, 0x7F00, {{0, 0}, {0, 0}}},
    [GB_BONUS_SEEL] = {0x35, {0x4000, 0x4800}, 0x37, 0x4600, {{0, 0}, {0, 0}}},
    [GB_BONUS_DIGLETT] = {0x33, {0x6800, 0x7000}, 0x20, 0x7D00, {{0x14, 0x4B}, {0, 0}}},
};

static bool IsThing(int board, int id)
{
    for (int i = 0; i < 2; i++)
        if (kBonus[board].things[i][0] != 0 && id >= kBonus[board].things[i][0] && id <= kBonus[board].things[i][1])
            return true;
    return false;
}

static const uint8_t *BonusMap(const uint8_t *rom, int board, int closed)
{
    if (board == GB_BONUS_GENGAR)
        return closed ? Rom(rom, 0x32, 0x4000) : Rom(rom, 0x31, 0x7800);
    return Rom(rom, kBonus[board].mapBank, kBonus[board].map[closed]);
}

static void ReadBonus(const uint8_t *rom, int board, int closed, bool things, Map *map)
{
    memset(map, 0, sizeof(*map));
    ReadHalf(rom, BonusMap(rom, board, closed), Rom(rom, kBonus[board].maskBank, kBonus[board].masks), BONUS_SIDE_MASKS, 0, 0,
             BONUS_DRAIN, map);
    for (int y = 0; y < BONUS_DRAIN; y++)
        for (int x = 0; x < MAP_W; x++)
            if (IsThing(board, map->id[y][x]) != things)
                map->solid[y][x] = 0;
    if (things)
        return;
    for (int y = BONUS_DRAIN; y < MAP_H; y++)
        memcpy(map->solid[y], map->solid[BONUS_DRAIN - 1], MAP_W), memcpy(map->id[y], map->id[BONUS_DRAIN - 1], MAP_W);
}

int GbWalls_BonusSolid(const uint8_t *rom, int board, int closed, int x, int y)
{
    static Map map;
    static int read = -1;

    if (board * 2 + closed != read)
        ReadBonus(rom, board, closed, false, &map), read = board * 2 + closed;
    return x >= 0 && x < MAP_W && y >= 0 && y < MAP_H && map.solid[y][x];
}

void GbWalls_Bonus(const uint8_t *rom, int board, int closed, uint16_t *cells)
{
    static Map map;
    static Counts count;
    static Row lines[MAP_H + PAD];

    ReadBonus(rom, board, closed, false, &map);
    Count(&map, NULL, &count), ReadRows(&map, lines);
    for (int py = 0; py < GB_BONUS_H; py++)
        for (int px = 0; px < GB_WALLS_W; px++)
        {
            int64_t awayX, awayY;
            int id, idY;

            cells[py * GB_WALLS_W + px] =
                Cell(&map, lines, &count, 80 * UNIT + (px * 10 - GB_AXIS_X10) * HALF / 10, GB_BONUS_ROW_UNITS(py), &awayX, &awayY, &id, &idY);
        }
    Skin(cells, GB_BONUS_H, false);
}

/* The old game's own shapes of what moves: for each pixel of the ball's centre
 * from a corner, the direction away in 128ths of a turn from the top,
 * clockwise; bit 7, nothing. */
static const struct { uint8_t bank; uint16_t at; uint8_t w, h; } kShapes[] = {
    [GB_SHAPE_ROUND] = {0x3A, 0x5100, 32, 32},
    [GB_SHAPE_HAUNTER] = {0x3A, 0x4C00, 32, 40},
    [GB_SHAPE_GENGAR] = {0x3A, 0x4000, 48, 64},
    [GB_SHAPE_MEOWTH] = {0x3A, 0x5500, 48, 40},
    [GB_SHAPE_JEWEL] = {0x3A, 0x5C80, 24, 24},
};

/* The ones that are a piece of a map: of its things, those in a box. */
static const struct { uint8_t board, x, y, w, h; } kPieces[] = {
    [GB_SHAPE_GRAVESTONE] = {GB_BONUS_GENGAR, 24, 72, 24, 24},
    [GB_SHAPE_MEWTWO] = {GB_BONUS_MEWTWO, 64, 24, 32, 24},
    [GB_SHAPE_DIGLETT] = {GB_BONUS_DIGLETT, 0, 0, 16, 16},
    [GB_SHAPE_DUGTRIO] = {GB_BONUS_DIGLETT, 0, 0, 32, 16},
};

/* Each of these two is put on the map by the game, with these pieces. */
static void PutPieces(const uint8_t *rom, int shape, Map *map)
{
    static const uint8_t diglett[] = {0x19, 0x19, 0x1A, 0x1B}, dugtrio[] = {0x14, 0x14, 0x14, 0x14, 0x15, 0x16, 0x17, 0x18};
    const uint8_t *ids = shape == GB_SHAPE_DIGLETT ? diglett : dugtrio, *masks = Rom(rom, kBonus[GB_BONUS_DIGLETT].maskBank, kBonus[GB_BONUS_DIGLETT].masks);
    int across = kPieces[shape].w / 8;

    for (int y = 0; y < 16; y++)
        for (int x = 0; x < across * 8; x++)
            map->solid[y + 32][x + 32] = masks[ids[(y >> 3) * across + (x >> 3)] * 8 + (y & 7)] >> (7 - (x & 7)) & 1;
}

void GbWalls_Shape(const uint8_t *rom, int shape, GbShape *out)
{
    memset(out, 0, sizeof(*out));
    if (shape < GB_SHAPE_FROM_MAP)
    {
        const uint8_t *from = Rom(rom, kShapes[shape].bank, kShapes[shape].at);

        out->w = kShapes[shape].w * GB_SCALE_10 / 10, out->h = kShapes[shape].h * GB_SCALE_10 / 10;
        for (int y = 0; y < out->h; y++)
            for (int x = 0; x < out->w; x++)
            {
                int turn = from[(y * 10 / GB_SCALE_10) * kShapes[shape].w + x * 10 / GB_SCALE_10];

                out->cell[y][x] = turn & 0x80 ? 0 : ((0x4000 - turn * 0x200) & 0xFFF0) | KIND_BUMPER;
            }
    }
    else
    {
        static Map map, piece;
        static Counts count;
        static Row lines[MAP_H + PAD];
        int w = kPieces[shape].w, h = kPieces[shape].h;

        memset(&piece, 0, sizeof(piece));
        if (shape == GB_SHAPE_DIGLETT || shape == GB_SHAPE_DUGTRIO)
            PutPieces(rom, shape, &piece);
        else
        {
            ReadBonus(rom, kPieces[shape].board, 1, true, &map);
            for (int y = 0; y < h; y++)
                memcpy(&piece.solid[y + 32][32], &map.solid[y + kPieces[shape].y][kPieces[shape].x], w);
        }
        Count(&piece, NULL, &count), ReadRows(&piece, lines);
        out->x = out->y = -GB_SHAPE_EDGE;
        out->w = w * GB_SCALE_10 / 10 + 2 * GB_SHAPE_EDGE, out->h = h * GB_SCALE_10 / 10 + 2 * GB_SHAPE_EDGE;
        for (int y = 0; y < out->h; y++)
            for (int x = 0; x < out->w; x++)
            {
                int64_t awayX, awayY;
                int id, idY;
                uint16_t cell = Cell(&piece, lines, &count, 32 * UNIT + (x + out->x) * HALF, 32 * UNIT + (y + out->y) * HALF, &awayX, &awayY, &id, &idY);

                out->cell[y][x] = cell == 0 ? 0 : cell == KIND_OUTER ? 0xC000 | KIND_BUMPER : (cell & 0xFFF0) | KIND_BUMPER;
            }
    }
}

/* BallPhysicsData_ec000: for each pixel of a 48 x 48 square the two pushes of
 * the field when it points up. For another direction the square turns. */
bool GbWalls_Field(const uint8_t *rom, int direction, int x, int y, int *pushX, int *pushY)
{
    enum { SIZE = 48, LEFT = 0x38, TOP = 0x60 - 16 };
    int column = x - LEFT, row = y - TOP, turned, along, across;
    const uint8_t *at;

    if (column < 0 || column >= SIZE || row < 0 || row >= SIZE)
        return false;
    /* (On its way down it is only half as strong: ApplyForceFieldForce_Down
     * passes over every other column.) */
    if (direction == GB_FIELD_DOWN && (column & 1))
        return false;
    switch (direction)
    {
    default:
        break;
    case GB_FIELD_RIGHT:
        turned = SIZE - 1 - column, column = row, row = turned;
        break;
    case GB_FIELD_DOWN:
        row = SIZE - 1 - row;
        break;
    case GB_FIELD_LEFT:
        turned = column, column = SIZE - 1 - row, row = turned;
        break;
    }
    at = Rom(rom, 0x3B, 0x4000) + (row * SIZE + column) * 4;
    across = (int16_t)(at[0] | at[1] << 8), along = (int16_t)(at[2] | at[3] << 8);
    *pushX = direction == GB_FIELD_RIGHT ? -along : direction == GB_FIELD_LEFT ? along : across;
    *pushY = direction == GB_FIELD_UP ? along : direction == GB_FIELD_DOWN ? -along : direction == GB_FIELD_RIGHT ? across : -across;
    return true;
}
