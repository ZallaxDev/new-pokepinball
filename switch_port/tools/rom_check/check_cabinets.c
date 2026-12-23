/* Are the modelled tables' textures made on the device the ones Blender bakes?
 *
 *   check_cabinets pokepinballrs.gba
 *
 * Built twice from this file, since NAME_model.h has either today's arrays or
 * (ROM_IMPORT) only what is ours in them, under the same names:
 *
 *   cc -c -DROM_IMPORT tools/rom_check/check_cabinets.c -o ours.o
 *   cc tools/rom_check/check_cabinets.c ours.o src/nx_rom_cabinets.c
 *
 * with -I for include/, rom_assets.h and the folder of the *_model.h. One line
 * per texture; the status is not 0 if any differs. */
#include "nx_rom_cabinets.h"

#include "dusclops_model.h"
#include "groudon_model.h"
#include "kecleon_model.h"
#include "kyogre_model.h"
#include "rayquaza_model.h"
#include "ruby_model.h"
#include "sapphire_model.h"
#include "spheal_model.h"

typedef struct
{
    const char *name;
    const uint16_t *top, *rampTop;
    int topRows, rampRows;
    const uint8_t *backglassLogo;
} Baked;

#define TABLE(N, Name)                                                                            \
    {#Name, k##Name##ModelTopTexture, k##Name##ModelRampTopTexture, N##_MODEL_TOPTEXTURE_ROWS,    \
     N##_MODEL_RAMPTOPTEXTURE_ROWS, k##Name##ModelBackglassLogo}
#define TABLES                                                                                    \
    {TABLE(RUBY, Ruby), TABLE(SAPPHIRE, Sapphire), TABLE(DUSCLOPS, Dusclops), TABLE(KECLEON, Kecleon), \
     TABLE(KYOGRE, Kyogre), TABLE(GROUDON, Groudon), TABLE(RAYQUAZA, Rayquaza), TABLE(SPHEAL, Spheal)}

#ifdef ROM_IMPORT

extern const Baked kOurs[NX_ROM_CABINET_COUNT];
const Baked kOurs[NX_ROM_CABINET_COUNT] = TABLES;

#else

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern const Baked kOurs[NX_ROM_CABINET_COUNT];
static const Baked kBaked[NX_ROM_CABINET_COUNT] = TABLES;
static uint8_t sRom[0x800000];

static int Compare(const char *table, const char *what, const uint16_t *made, const uint16_t *baked,
                   const uint16_t *ours, int rows)
{
    int bad = 0, own = 0, total = rows * NX_ROM_CABINET_WIDTH, first = -1;
    for (int i = 0; i < total; i++)
    {
        own += ours[i] != 0;
        if (made[i] != baked[i])
        {
            first = first < 0 ? i : first;
            bad++;
        }
    }
    if (bad)
        printf("%-9s %-14s DIFFERS: %d of %d pixels, the first at %d, %d\n", table, what, bad, total,
               first % NX_ROM_CABINET_WIDTH, first / NX_ROM_CABINET_WIDTH);
    else
        printf("%-9s %-14s identical: %d pixels, %d of them exported as ours\n", table, what, total, own);
    return bad != 0;
}

int main(int argc, char **argv)
{
    FILE *f = argc > 1 ? fopen(argv[1], "rb") : NULL;
    if (!f || fread(sRom, 1, sizeof(sRom), f) != sizeof(sRom))
    {
        fprintf(stderr, "usage: check_cabinets pokepinballrs.gba\n");
        return 2;
    }
    fclose(f);
    int bad = 0;
    for (int i = 0; i < NX_ROM_CABINET_COUNT; i++)
    {
        const Baked *b = &kBaked[i], *o = &kOurs[i];
        if (b->topRows != NX_ROM_CABINET_TOP_ROWS || b->rampRows != NxRomCabinets_RampRows(i))
        {
            printf("%-9s the sheets have another size\n", b->name);
            bad++;
            continue;
        }
        size_t topSize = (size_t)b->topRows * NX_ROM_CABINET_WIDTH * 2;
        size_t rampSize = (size_t)b->rampRows * NX_ROM_CABINET_WIDTH * 2;
        uint16_t *top = malloc(topSize), *ramp = malloc(rampSize);
        if (!top || !ramp || !NxRomCabinets_Make(sRom, i, &(NxCabinetArt){o->top, o->rampTop, o->backglassLogo}, top, ramp))
        {
            printf("%-9s could not be made\n", b->name);
            bad++;
        }
        else
        {
            bad += Compare(b->name, "TopTexture", top, b->top, o->top, b->topRows);
            bad += Compare(b->name, "RampTopTexture", ramp, b->rampTop, o->rampTop, b->rampRows);
        }
        free(top);
        free(ramp);
    }
    /* Data that is not the game's is refused, not drawn. */
    memset(sRom, 0, sizeof(sRom));
    uint16_t *sheet = malloc(2 * NX_ROM_CABINET_TOP_ROWS * NX_ROM_CABINET_WIDTH * 2);
    uint16_t *second = sheet + NX_ROM_CABINET_TOP_ROWS * NX_ROM_CABINET_WIDTH;
    for (int i = -1; sheet && i <= NX_ROM_CABINET_COUNT; i++)
    {
        const Baked *o = &kOurs[i < 0 || i >= NX_ROM_CABINET_COUNT ? 0 : i];
        if (NxRomCabinets_Make(sRom, i, &(NxCabinetArt){o->top, o->rampTop, o->backglassLogo}, sheet, second))
        {
            printf("table %d was made from an empty ROM\n", i);
            bad++;
        }
    }
    free(sheet);
    return bad != 0;
}

#endif
