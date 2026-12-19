/* Compares what src/nx_rom_tables.c makes from the ROM with what the host
 * build bakes (build/tables/): every value has to be the same.
 *
 *   python3 scripts/rom_assets.py DIR/rom_assets.h ../pokepinballrs.gba .. tools/rom_assets/tables.txt
 *   cc -std=c11 -O2 -Iinclude -IDIR -Ibuild/tables tools/rom_check/check_tables.c src/nx_rom_tables.c \
 *      -lm -o DIR/check_tables
 *   DIR/check_tables ../pokepinballrs.gba
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "nx_rom_tables.h"

/* (The headers hold much more than is compared.) */
#pragma GCC diagnostic ignored "-Wunused-variable"
#ifdef __clang__
#pragma GCC diagnostic ignored "-Wunused-const-variable"
#endif

#include "ruby_geometry.h"
#define TABLE_FLOOR_SHADOWS 1
#include "ruby_table.h"
#include "sapphire_table.h"
#include "dusclops_table.h"
#include "kecleon_table.h"
#include "kyogre_table.h"
#include "groudon_table.h"
#include "rayquaza_table.h"
#include "spheal_table.h"

#include "ruby_model.h"
#include "sapphire_model.h"
#include "dusclops_model.h"
#include "kecleon_model.h"
#include "kyogre_model.h"
#include "groudon_model.h"
#include "rayquaza_model.h"
#include "spheal_model.h"

typedef struct
{
    const char *name;
    unsigned rows, textureRows, liveArt, backdrop, rampRows, rampColumns, rampCell;
    const unsigned short *floor;
    const unsigned char *rampHeight;
    const unsigned char (*shape)[3];
    const unsigned char *shadows;
    size_t shadowCount;
    const unsigned char (*pairs)[6];
    unsigned pairCount;
    const unsigned char *heights;
    unsigned heightRows;
} Baked;

#define BAKED(Name, NAME)                                                                                       \
    {#Name, NAME##_LENGTH, NAME##_TEXTURE_ROWS, NAME##_LIVE_ART, NAME##_BACKDROP,                               \
     sizeof(k##Name##RampHeight) / sizeof(k##Name##RampHeight[0]), sizeof(k##Name##RampHeight[0]),              \
     NAME##_RAMP_CELL, k##Name##FloorTexture, &k##Name##RampHeight[0][0], k##Name##Shape, k##Name##FloorShadows, \
     sizeof(k##Name##FloorShadows), k##Name##FloorShadowPairs, NAME##_FLOOR_SHADOW_PAIRS, k##Name##ModelHeights, \
     NAME##_MODEL_HEIGHT_ROWS}

static const Baked sBaked[NX_ROM_TABLE_COUNT] = {
    BAKED(Ruby, RUBY),     BAKED(Sapphire, SAPPHIRE), BAKED(Dusclops, DUSCLOPS), BAKED(Kecleon, KECLEON),
    BAKED(Kyogre, KYOGRE), BAKED(Groudon, GROUDON),   BAKED(Rayquaza, RAYQUAZA), BAKED(Spheal, SPHEAL),
};

static unsigned sFailed;

static void Report(const char *board, const char *field, size_t count, size_t wrong, size_t first)
{
    if (wrong)
        printf("%-9s %-14s %7zu values  DIFFERENT: %zu, the first at %zu\n", board, field, count, wrong, first);
    else
        printf("%-9s %-14s %7zu values  same\n", board, field, count);
    sFailed += wrong != 0;
}

#define COMPARE(board, field, count, made, baked)      \
    do                                                 \
    {                                                  \
        size_t wrong = 0, first = 0;                   \
        for (size_t i = 0; i < (size_t)(count); i++)   \
            if ((made) != (baked) && wrong++ == 0)     \
                first = i;                             \
        Report(board, field, (size_t)(count), wrong, first); \
    } while (0)

static double Now(void)
{
    struct timespec t;
    timespec_get(&t, TIME_UTC);
    return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6;
}

int main(int argc, char **argv)
{
    static uint8_t rom[8 << 20];
    static NxRomFlippers flippers;
    NxRomTable *table = malloc(sizeof(*table));
    FILE *file = argc == 2 ? fopen(argv[1], "rb") : NULL;
    double total = 0;

    if (table == NULL || file == NULL || fread(rom, 1, sizeof(rom), file) != sizeof(rom))
    {
        fprintf(stderr, "usage: check_tables pokepinballrs.gba\n");
        return 2;
    }
    fclose(file);
    for (int t = 0; t < NX_ROM_TABLE_COUNT; t++)
    {
        const Baked *b = &sBaked[t];
        memset(table, 0xA5, sizeof(*table)); /* nothing may be left as it was */
        double start = Now();
        bool made = NxRomTables_Make(rom, t, b->heights, b->heightRows, table);
        double took = Now() - start;
        total += took;
        if (!made)
        {
            printf("%-9s not made\n", b->name);
            sFailed++;
            continue;
        }
        const unsigned sizes[7] = {table->rows, NX_ROM_TABLE_TEXTURE_ROWS, table->liveArt, table->rows / NX_ROM_TABLE_RAMP_CELL,
                                   NX_ROM_TABLE_RAMP_COLUMNS, NX_ROM_TABLE_RAMP_CELL, table->floorShadowPairCount};
        const unsigned baked[7] = {b->rows, b->textureRows, b->liveArt, b->rampRows, b->rampColumns, b->rampCell, b->pairCount};
        COMPARE(b->name, "sizes", 7, sizes[i], baked[i]);
        COMPARE(b->name, "backdrop", 1, table->backdrop, b->backdrop);
        COMPARE(b->name, "floor", b->textureRows * 256, table->floor[i], b->floor[i]);
        COMPARE(b->name, "shadowPairs", b->pairCount * 6, table->floorShadowPairs[i / 6][i % 6], b->pairs[i / 6][i % 6]);
        /* (A board without them has one 0 baked.) */
        COMPARE(b->name, "floorShadows", NX_ROM_TABLE_ROWS * 256, table->floorShadows[i], i < b->shadowCount ? b->shadows[i] : 0);
        COMPARE(b->name, "rampHeight", NX_ROM_TABLE_RAMP_ROWS * NX_ROM_TABLE_RAMP_COLUMNS,
                table->rampHeight[i / NX_ROM_TABLE_RAMP_COLUMNS][i % NX_ROM_TABLE_RAMP_COLUMNS],
                i < b->rampRows * b->rampColumns ? b->rampHeight[i] : 0);
        COMPARE(b->name, "floorCover", NX_ROM_TABLE_ROWS * 256, table->floorCover[i], i < b->rows * 256 ? b->shape[i][2] & 1 : 0);
        printf("%-9s made in %.1f ms\n", b->name, took);
    }

    memset(&flippers, 0xA5, sizeof(flippers));
    double start = Now();
    if (!NxRomTables_Flippers(rom, &flippers))
    {
        printf("flippers not made\n");
        return 1;
    }
    total += Now() - start;
    if (sizeof(kFlipperFrames) / sizeof(kFlipperFrames[0]) != NX_ROM_FLIPPER_FRAMES)
        sFailed++;
    for (int f = 0; f < NX_ROM_FLIPPER_FRAMES; f++)
    {
        char name[16];
        snprintf(name, sizeof(name), "Flipper%d", f);
        const unsigned counts[2] = {flippers.frames[f].count, flippers.frames[f].triangleCount};
        const unsigned baked[2] = {kFlipperFrames[f].count, kFlipperFrames[f].triangleCount};
        COMPARE(name, "counts", 2, counts[i], baked[i]);
        if (counts[0] != baked[0] || counts[1] != baked[1])
            continue;
        COMPARE(name, "points", baked[0] * 2, flippers.frames[f].points[i / 2][i % 2], kFlipperFrames[f].points[i / 2][i % 2]);
        COMPARE(name, "triangles", baked[1] * 3, flippers.frames[f].triangles[i / 3][i % 3],
                kFlipperFrames[f].triangles[i / 3][i % 3]);
    }
    printf("%s: %u fields differ; everything made in %.0f ms (%zu bytes a table)\n", sFailed ? "FAILED" : "passed", sFailed,
           total, sizeof(*table));
    free(table);
    return sFailed != 0;
}
