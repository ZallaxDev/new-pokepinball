/* The 3D tables' data that comes from the game, made on the device from the
 * player's ROM (ROM_DATA=import): bit for bit what 3ds_port/tools/board/
 * gen_table.py and gen_walls.py bake into NAME_table.h and ruby_geometry.h.
 *
 * Only what nx_table.c reads when the table has its model (NAME_model.h): the
 * outlines, walls and ramps of the table made without one are not here. */
#ifndef NX_ROM_TABLES_H
#define NX_ROM_TABLES_H

#include <stdbool.h>
#include <stdint.h>

enum
{
    NX_ROM_TABLE_COUNT = 8, /* ruby, sapphire, dusclops, kecleon, kyogre, groudon, rayquaza, spheal */
    NX_ROM_TABLE_ROWS = 472, /* the longest board's */
    NX_ROM_TABLE_TEXTURE_ROWS = 512,
    NX_ROM_TABLE_RAMP_CELL = 2,
    NX_ROM_TABLE_RAMP_COLUMNS = 128,
    NX_ROM_TABLE_RAMP_ROWS = NX_ROM_TABLE_ROWS / NX_ROM_TABLE_RAMP_CELL,
    NX_ROM_TABLE_SHADOW_PAIRS = 16,
    NX_ROM_FLIPPER_FRAMES = 11,
    NX_ROM_FLIPPER_POINTS = 32,
};

/* No pointers and no padding: it can be written to a file as it is. Rows past
 * the board's are 0, except the floor's, which repeat the last one. */
typedef struct
{
    uint32_t rows;     /* the board's rows (gen_table.py's LENGTH) */
    uint32_t liveArt;  /* 1: a main board, where the game draws the floor (0xFFFF in it) */
    uint32_t backdrop; /* 0xRRGGBB, the cabinet around the table */
    uint32_t floorShadowPairCount;
    uint16_t floor[NX_ROM_TABLE_TEXTURE_ROWS * 256]; /* RGBA5551 */
    /* The floor's painted shadows: per pixel 1 + its (dark, lit) pair, 0 none. */
    uint8_t floorShadowPairs[NX_ROM_TABLE_SHADOW_PAIRS][6];
    uint8_t floorShadows[NX_ROM_TABLE_ROWS * 256];
    uint8_t rampHeight[NX_ROM_TABLE_RAMP_ROWS][NX_ROM_TABLE_RAMP_COLUMNS]; /* pixels, 0: no ramp */
    /* 1 where the floor is laid: bit 0 (COVER_FLOOR) of the baked Shape's third
     * value. Only Ruby's floor is cut along it. */
    uint8_t floorCover[NX_ROM_TABLE_ROWS * 256];
} NxRomTable;

/* The left flipper per frame, half-pixels from its origin. */
typedef struct
{
    struct
    {
        uint16_t count, triangleCount;
        int16_t points[NX_ROM_FLIPPER_POINTS][2];
        uint8_t triangles[NX_ROM_FLIPPER_POINTS][3];
    } frames[NX_ROM_FLIPPER_FRAMES];
} NxRomFlippers;

/* table: the game's field order, as nx_table.c's sTables. rom: 8 MiB with the
 * ROM's data at its offsets. modelHeights: kNAMEModelHeights, heightRows rows
 * of 256 (needed by the two main boards; the bonus ones ignore it). False:
 * no memory, or a wrong argument. */
bool NxRomTables_Make(const uint8_t *rom, int table, const uint8_t *modelHeights, unsigned heightRows,
                      NxRomTable *out);
bool NxRomTables_Flippers(const uint8_t *rom, NxRomFlippers *out);

#endif
