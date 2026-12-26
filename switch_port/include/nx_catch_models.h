/* Wild encounters' 3D models for the catch mode, one per species.
 * scripts/catch_models.py packs each from switch_port/assets/catch/NAME.glb
 * and NAME.json into its own entry of models.pack, and scripts/gb_catch_models.py
 * those only the Game Boy's tables have, from assets/gb_catch/NAME.json; the
 * renderer loads only the encounter on the board (src/nx_table.c, LoadCatchModel). */
#pragma once

#include <stdint.h>

typedef struct
{
    uint16_t species; /* the game's species ID (include/constants/species.h), or fe_gb.h's */
    uint16_t width, height; /* the RGB565 texture */
    const uint16_t *pixels;
    uint32_t vertexCount, indexCount;
    /* The idle pose, the hit pose and the one halfway between them, where
     * limbs that turn keep their shape: vertexCount each. Board pixels with
     * x to the right, y up and z towards the player; u, v; the normal. */
    const float (*vertices)[8];
    const uint32_t *indices;
    float foot; /* board row of the model's origin within the 48x48 target */
    float tint[3]; /* material colour, towards the sprite's palette */
    float dimTint[3]; /* colour scale of its shaded palette (gCatchSpritePalettes[2]) */
} NxCatchModel;

/* The model for a species, or NULL: the sprite stays. Read if it is not in
 * memory, where it stays until the next one is asked for. */
const NxCatchModel *NxCatchModelFor(unsigned species);
