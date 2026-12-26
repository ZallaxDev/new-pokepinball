/*
 * The Game Boy tables' walls in the form Ruby and Sapphire's collision uses:
 * for each half pixel of the ball's centre, the kind of thing it touches and
 * the direction that pushes it away. Made on the device from the player's ROM.
 */
#ifndef NX_GB_WALLS_H
#define NX_GB_WALLS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum
{
    GB_WALLS_W = 512, GB_WALLS_H = 960, /* half pixels of the new table */
    GB_WALLS_STATES = 8,                /* of the Red table's upper half; the Blue one has 2 */
    GB_WALLS_TOP_H = 453,               /* the rows that change with them */
    GB_ROM_SIZE = 0x100000,
};

enum { GB_MAP_W = 192, GB_MAP_H = 320 };

/* Walls as the old game has them, a pixel each, and the piece each is drawn with. */
typedef struct
{
    uint8_t solid[GB_MAP_H][GB_MAP_W], id[GB_MAP_H][GB_MAP_W];
} GbMap;

/* From the Game Boy's pixels to the new table's half pixels. The flippers'
 * height and the axis are Ruby's; the scale is the plan's 1.4 (2.8 halves). */
#define GB_SCALE_10 28
#define GB_AXIS_X10 2395 /* / 10: over the old table's x = 80 */
#define GB_PIVOT_Y 800   /* over the old table's y = 276.5 */
#define GB_TO_X(x) ((GB_AXIS_X10 + ((x) * 2 - 159) * GB_SCALE_10 / 2) / 10)
#define GB_TO_Y(y) (GB_PIVOT_Y + ((y) - 276) * GB_SCALE_10 / 10)

/* The launcher's lane: from this column on, and its foot. */
#define GB_LANE_X 460
#define GB_LANE_FOOT 740

/* What is touched. */
enum
{
    GB_OBJECT_WALL,
    GB_OBJECT_VOLTORB, /* Blue's Shellder */
    GB_OBJECT_SLINGSHOT,
    GB_OBJECT_DIGLETT, /* Blue's Poliwag and Psyduck */
    GB_OBJECT_STARYU,
    GB_OBJECT_MULTIPLIER,
};

typedef struct
{
    /* The angle in the high 12 bits and the kind (BOARD_COLLISION_TYPE) in the
     * low 4: 0, nothing. The object in the other. */
    uint16_t cell[GB_WALLS_H][GB_WALLS_W];
    uint8_t object[GB_WALLS_H][GB_WALLS_W];
} GbWalls;

/* Makes the Red table's walls, or the Blue one's, in one of its states into
 * walls. With first, those of state 0, which most of it is copied from: just
 * the rows that change with the state. */
void GbWalls_Table(const uint8_t *rom, bool blue, int state, const GbWalls *first, GbWalls *walls);

/* The rows of the Red table's walls where its Digletts are, with them a little
 * further into the wall: for the ball that has come down an alley. walls: the
 * table's, in state 0. */
#define GB_DIGLETTS_TOP 530
#define GB_DIGLETTS_H 120
typedef struct
{
    uint16_t cell[GB_DIGLETTS_H][GB_WALLS_W];
    uint8_t object[GB_DIGLETTS_H][GB_WALLS_W];
} GbDigletts;

void GbWalls_DiglettsBack(const uint8_t *rom, const GbWalls *walls, GbDigletts *out);

/* Whether the old table's pixel is wall, the ball's size left out. */
int GbWalls_TableSolid(const uint8_t *rom, bool blue, int state, int x, int y);

/* ── The bonus boards ── */

/* In the old game's order. */
enum { GB_BONUS_GENGAR, GB_BONUS_MEWTWO, GB_BONUS_MEOWTH, GB_BONUS_DIGLETT, GB_BONUS_SEEL, GB_BONUS_COUNT };

/* The same scale and axis as the table's; their flippers are as high as Kyogre's board's. */
#define GB_BONUS_H 576
#define GB_BONUS_TOP 336 /* rows from the table's to the boards' */
#define GB_BONUS_TO_Y(y) (GB_TO_Y((y) + 136) - GB_BONUS_TOP)
/* (In 56ths of the old game's pixel, as nx_gb_walls.c counts.) */
#define GB_BONUS_ROW_UNITS(py) (281 * 56 / 2 + ((py) - (GB_PIVOT_Y - GB_BONUS_TOP)) * 20)

/* Makes the walls of one, with the way in open or closed, without what is on
 * it, into GB_BONUS_H rows of GB_WALLS_W cells. */
void GbWalls_Bonus(const uint8_t *rom, int board, int closed, uint16_t *cells);
int GbWalls_BonusSolid(const uint8_t *rom, int board, int closed, int x, int y);

/* What is on them: cells as the walls', from a corner of the thing. */
enum
{
    GB_SHAPE_ROUND, /* Gastly, Mewtwo's orbs and Seel's head */
    GB_SHAPE_HAUNTER,
    GB_SHAPE_GENGAR,
    GB_SHAPE_MEOWTH,
    GB_SHAPE_JEWEL,
    GB_SHAPE_FROM_MAP,
    GB_SHAPE_GRAVESTONE = GB_SHAPE_FROM_MAP,
    GB_SHAPE_MEWTWO,
    GB_SHAPE_DIGLETT,
    GB_SHAPE_DUGTRIO,
    GB_SHAPE_COUNT,
};

#define GB_SHAPE_EDGE 10
#define GB_SHAPE_MAX 180

typedef struct
{
    int x, y, w, h; /* half pixels; x, y from the thing's corner */
    uint16_t cell[GB_SHAPE_MAX][GB_SHAPE_MAX];
} GbShape;

void GbWalls_Shape(const uint8_t *rom, int shape, GbShape *out);

/* The Red table or the Blue one as the Game Boy draws it, in one of its states,
 * at the new table's size: a stand-in for the 3D one. 256 x 512, the GBA's
 * colours with bit 15 set. */
void GbPicture_Table(const uint8_t *rom, bool blue, int state, uint16_t *out);

/* What the field between Slowpoke and Cloyster gives a ball there in a frame
 * of the old game, in 256ths of its pixel; x, y are its picture's. False:
 * out of it. (direction: GB_FIELD_...) */
enum { GB_FIELD_UP, GB_FIELD_RIGHT, GB_FIELD_DOWN, GB_FIELD_LEFT };
bool GbWalls_Field(const uint8_t *rom, int direction, int x, int y, int *pushX, int *pushY);

#endif
