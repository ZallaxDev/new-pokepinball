/* The modelled tables' two textures, made on the device from the player's ROM
 * (ROM_DATA=import): bit for bit what 3ds_port/tools/board/blender/scene.py
 * bakes into NAME_model.h (kNAMEModelTopTexture, kNAMEModelRampTopTexture).
 *
 * The public build's NAME_model.h has the same arrays with only what is ours
 * in them (our pictures, the cabinet's printed art, the backglass's light) and
 * 0 where the game's drawing goes; this paints it there. */
#ifndef NX_ROM_CABINETS_H
#define NX_ROM_CABINETS_H

#include <stdbool.h>
#include <stdint.h>

enum
{
    NX_ROM_CABINET_COUNT = 8, /* ruby, sapphire, dusclops, kecleon, kyogre, groudon, rayquaza, spheal */
    NX_ROM_CABINET_WIDTH = 512,
    NX_ROM_CABINET_TOP_ROWS = 1024,
    NX_ROM_CABINET_RAMP_ROWS = 1024,
    NX_ROM_CABINET_RUBY_RAMP_ROWS = 512, /* Ruby's ramps have a sheet of their own */
};

typedef struct
{
    const uint16_t *top, *rampTop; /* kNAMEModelTopTexture, kNAMEModelRampTopTexture */
    const uint8_t *backglassLogo;  /* kNAMEModelBackglassLogo: 64 x 106 dots, premultiplied RGB and alpha */
} NxCabinetArt;

/* Rows of a table's second texture (0: no such table). */
int NxRomCabinets_RampRows(int table);

/* table: the game's field order, as nx_table.c's sTables. rom: 8 MiB with the
 * ROM's data at its offsets. top and rampTop: RGB565, NX_ROM_CABINET_WIDTH
 * wide, of the rows above; they may be ours' own arrays, if those can be
 * written. False: no memory, a wrong argument, or data that is not the
 * game's (top and rampTop are then half made). */
bool NxRomCabinets_Make(const uint8_t *rom, int table, const NxCabinetArt *ours, uint16_t *top, uint16_t *rampTop);

#endif
