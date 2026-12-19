/* Are the Pokédex's entries and the sprites' pieces made on the device the ones
 * the build bakes?
 *
 *   check_texts pokepinballrs.gba SHEET [FILE]
 *
 * SHEET is build/models/table/sheet.bin, the models' sheet with the badge's
 * room blank. Built twice from this file: the second time only for what
 * scripts/ruby_models.py leaves in the effects' sheet with ROM_IMPORT=1, so
 * with -DROM_IMPORT and that ruby_models.h in the include path:
 *
 *   cc -c -DROM_IMPORT -Ibuild/host-import tools/rom_check/check_texts.c -o blank.o
 *   cc -Ibuild/host tools/rom_check/check_texts.c blank.o src/nx_rom_texts.c
 *
 * with -I for include/, rom_assets.h and fe_dex_data.h. FILE, if given, is
 * written with the entries and read back. The status is not 0 if anything
 * differs. */
#include "nx_rom_texts.h"

#include "ruby_models.h"

extern const uint32_t *const kBlankFx;

#ifdef ROM_IMPORT

const uint32_t *const kBlankFx = kRubyMonFx;

#else

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* (as in src/fe_dex.c) */
typedef struct
{
    const char *name, *category, *number;
    int feet, inches, pounds10;
    const char *text;
} FeDexEntry;

#include "fe_dex_data.h"

static uint8_t sRom[0x800000];
static int sBad;

static void Result(const char *what, int bad, int total)
{
    if (bad)
        printf("%-34s DIFFERS: %d of %d\n", what, bad, total);
    else
        printf("%-34s identical: %d\n", what, total);
    sBad += bad != 0;
}

static void CheckDex(const NxRomDex *dex, const char *how)
{
    static const char *const kWhat[] = {"names", "categories", "numbers", "texts", "heights and weights"};
    int bad[5] = {0}, count = (int)(sizeof(kFeDex) / sizeof(kFeDex[0]));
    if (count != NX_ROM_DEX_COUNT || !dex || (int)dex->count != count)
    {
        printf("Pokédex %s: not made, or another count\n", how);
        sBad++;
        return;
    }
    for (int i = 0; i < count; i++)
    {
        const FeDexEntry *b = &kFeDex[i];
        const NxRomDexEntry *e = &dex->entries[i];
        bad[0] += strcmp(b->name, NxRomDex_String(dex, e->name)) != 0;
        bad[1] += strcmp(b->category, NxRomDex_String(dex, e->category)) != 0;
        bad[2] += strcmp(b->number, NxRomDex_String(dex, e->number)) != 0;
        bad[3] += strcmp(b->text, NxRomDex_String(dex, e->text)) != 0;
        bad[4] += b->feet != e->feet || b->inches != e->inches || b->pounds10 != e->pounds10;
    }
    for (int k = 0; k < 5; k++)
    {
        char what[64];
        snprintf(what, sizeof(what), "Pokédex %s, %s", how, kWhat[k]);
        Result(what, bad[k], count);
    }
}

int main(int argc, char **argv)
{
    FILE *f = argc > 2 ? fopen(argv[1], "rb") : NULL;
    if (!f || fread(sRom, 1, sizeof(sRom), f) != sizeof(sRom))
    {
        fprintf(stderr, "usage: check_texts pokepinballrs.gba SHEET [FILE]\n");
        return 2;
    }
    fclose(f);

    NxRomDex *dex = NxRomDex_Make(sRom);
    CheckDex(dex, "made");
    if (dex && argc > 3)
    {
        size_t size = dex->size;
        NxRomDex *back = malloc(size);
        if (back && (f = fopen(argv[3], "wb")))
        {
            bool done = fwrite(dex, 1, size, f) == size;
            done = !fclose(f) && done && (f = fopen(argv[3], "rb"));
            done = done && fread(back, 1, size, f) == size && !fclose(f);
            CheckDex(done && NxRomDex_Valid(back, size) ? back : NULL, "read");
        }
        else
            sBad++;
        /* A file cut short, or with a string outside it, is refused. */
        if (back)
        {
            back->entries[7].text = (uint32_t)size;
            if (NxRomDex_Valid(back, size) || NxRomDex_Valid(dex, size - 1))
            {
                printf("a broken file was taken as good\n");
                sBad++;
            }
        }
        free(back);
    }
    free(dex);

    NxRomRubySprites *s = malloc(sizeof(*s));
    if (!s)
        return 2;
    NxRomRubySprites_Make(sRom, s);
    int bad = 0;
    for (int y = 0; y < NX_ROM_BADGE_SIZE; y++)
        for (int x = 0; x < NX_ROM_BADGE_SIZE; x++)
            bad += s->badge[y * NX_ROM_BADGE_SIZE + x] !=
                   kRubyMonBadge[y * NX_ROM_BADGE_SIZE + x];
    Result("paddle's badge, pixels", bad, NX_ROM_BADGE_SIZE * NX_ROM_BADGE_SIZE);
    if (sizeof(kRubyMonFx) != 4 * NX_ROM_FX_WIDTH * (NX_ROM_FX_FIRST_ROW + NX_ROM_FX_ROWS))
    {
        printf("kRubyMonFx has another size\n");
        return 1;
    }
    const uint32_t *fx = kRubyMonFx + NX_ROM_FX_FIRST_ROW * NX_ROM_FX_WIDTH;
    static const struct { const char *what; int first, rows; } kFx[] = {
        {"Lotad's spray, pixels", 0, 160}, {"Gulpin's gas, pixels", 160, 60}, {"Nuzleaf's sweat drops, pixels", 220, 40}};
    for (int k = 0; k < 3; k++)
    {
        bad = 0;
        for (int i = kFx[k].first * NX_ROM_FX_WIDTH; i < (kFx[k].first + kFx[k].rows) * NX_ROM_FX_WIDTH; i++)
            bad += s->fx[i] != fx[i];
        Result(kFx[k].what, bad, kFx[k].rows * NX_ROM_FX_WIDTH);
    }
    /* The public build's arrays, with the pieces put in, are the normal ones. */
    bad = 0;
    int game = 0;
    static uint16_t sheet[1024 * 1024];
    f = fopen(argv[2], "rb");
    if (!f || fread(sheet, 1, sizeof(sheet), f) != sizeof(sheet))
        return 2;
    fclose(f);
    for (int y = 0; y < NX_ROM_BADGE_SIZE; y++)
        for (int x = 0; x < NX_ROM_BADGE_SIZE; x++)
            game += sheet[(NX_ROM_BADGE_Y + y) * 1024 + NX_ROM_BADGE_X + x] != 0;
    for (int i = 0; i < NX_ROM_FX_WIDTH * (NX_ROM_FX_FIRST_ROW + NX_ROM_FX_ROWS); i++)
    {
        bool piece = i >= NX_ROM_FX_WIDTH * NX_ROM_FX_FIRST_ROW;
        game += piece && kBlankFx[i];
        bad += !piece && kBlankFx[i] != kRubyMonFx[i];
    }
    Result("ROM_IMPORT=1, the rest of it", bad, NX_ROM_FX_WIDTH * NX_ROM_FX_FIRST_ROW);
    Result("ROM_IMPORT=1, pieces not blank", game, 0);
    free(s);
    return sBad != 0;
}

#endif
