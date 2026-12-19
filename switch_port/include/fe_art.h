#ifndef FE_ART_H
#define FE_ART_H
/*
 * The frontend's vector art: switch_port/art/ (SVG files), drawn by hand, turned
 * into triangles by scripts/vector_art.py at build time (fe_art.c in the
 * build folder). One vertex is two floats (x, y in the drawing's units, the
 * SVG's user units) and a colour (R, G, B, A bytes): 12 bytes.
 */
#include "fe_art_ids.h"

typedef struct
{
    unsigned first, count; /* vertices in gFeArtVertices (triangles) */
    float view[4];         /* the SVG's viewBox: x, y, width, height */
} FeArtAsset;

#define FE_ART_VERTEX_SIZE 12
extern const unsigned char gFeArtVertices[];
extern const unsigned gFeArtVertexCount;
extern const FeArtAsset gFeArtAssets[FE_ART_COUNT];
extern const char *const gFeArtNames[FE_ART_COUNT]; /* the SVG's file name */

#endif
