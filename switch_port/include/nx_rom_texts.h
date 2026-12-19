/* The Pokédex's entries and the four pieces of sprites on the Ruby table's
 * model sheets, made on the device from the player's ROM (ROM_DATA=import):
 * the same strings, numbers and pixels as scripts/fe_dex.py's kFeDex and
 * scripts/ruby_models.py's kRubyMonPixels and kRubyMonFx. */
#ifndef NX_ROM_TEXTS_H
#define NX_ROM_TEXTS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { NX_ROM_DEX_COUNT = 205 };

/* Every entry in one block of `size` bytes with no pointers in it: it can be
 * written to a file as it is and loaded again (NxRomDex_Valid). Strings are
 * offsets from the block's start, UTF-8 and ended by a zero. */
typedef struct
{
    uint32_t name, category, number, text;
    int32_t feet, inches, pounds10; /* tenths of pounds */
} NxRomDexEntry;

typedef struct
{
    uint32_t size, count;
    NxRomDexEntry entries[NX_ROM_DEX_COUNT]; /* in the game's species order */
    /* (the strings follow) */
} NxRomDex;

/* rom: 8 MiB with the ROM's data at its offsets. NULL: no memory, or the table
 * is not the game's. free() it. */
NxRomDex *NxRomDex_Make(const uint8_t *rom);

/* Whether a block read from a file is whole: every string inside it. */
bool NxRomDex_Valid(const void *block, size_t size);

static inline const char *NxRomDex_String(const NxRomDex *dex, uint32_t offset)
{
    return (const char *)dex + offset;
}

enum
{
    /* The charge paddle's badge on the models' sheet (table/sheet in
     * models.pack, 1024 wide)... */
    NX_ROM_BADGE_X = 384,
    NX_ROM_BADGE_Y = 704,
    NX_ROM_BADGE_SIZE = 64,
    /* ...and the effects' rows that are the game's, the last of kRubyMonFx:
     * Lotad's spray, Gulpin's gas and Nuzleaf's sweat drops. */
    NX_ROM_FX_WIDTH = 160,
    NX_ROM_FX_FIRST_ROW = 320,
    NX_ROM_FX_ROWS = 160 + 60 + 40,
};

/* No pointers and no padding: it can be written to a file as it is. */
typedef struct
{
    uint16_t badge[NX_ROM_BADGE_SIZE * NX_ROM_BADGE_SIZE]; /* RGB565 */
    uint32_t fx[NX_ROM_FX_ROWS * NX_ROM_FX_WIDTH];         /* RGBA8, red first */
} NxRomRubySprites;

void NxRomRubySprites_Make(const uint8_t *rom, NxRomRubySprites *out);

#endif
