/* The Pokémon that are always on the main boards (and the first wild ones),
 * with the one sheet they share: entries table/NAME of models.pack, packed
 * from the models of switch_port/assets by scripts/ruby_models.py. The
 * renderer poses them (src/nx_table.c). */
#pragma once

#include <stdbool.h>
#include <stdint.h>

/* As KINDS in ruby_models.py. */
enum
{
    NX_SET_POND, NX_SET_LOTAD, NX_SET_GULPIN, NX_SET_SHARPEDO, NX_SET_CHIKORITA, NX_SET_MAKUHITA, NX_SET_NUZLEAF,
    NX_SET_PIKACHU, NX_SET_PICHU, NX_SET_SPOINK, NX_SET_CYNDAQUIL, NX_SET_ZIGZAGOON, NX_SET_TORCHIC, NX_SET_TREECKO,
    NX_SET_WAILMER, NX_SET_POOCHYENA, NX_SET_SILCOON, NX_SET_CASCOON,
    NX_SET_COUNT
};

typedef struct
{
    uint32_t vertexCount, poseCount, indexCount;
    uint32_t weightCount; /* numbers a vertex, for the first weightRows of them */
    uint32_t weightRows;
    uint32_t marks[5];    /* vertices or indices where a part starts: MARKS there */
    const float (*vertices)[8]; /* poseCount * vertexCount: position, u, v, normal */
    const float *weights;
    const uint32_t *indices;
    void *data; /* (what holds them) */
} NxSetModel;

/* Both are the caller's: NxSetModel_Free, free. False, NULL: no good entry. */
bool NxSetModel_Load(unsigned kind, NxSetModel *model);
void NxSetModel_Free(NxSetModel *model);
/* The sheet, RGB565, 1024 pixels wide and `height` high. */
uint16_t *NxSetModels_Sheet(unsigned height);
