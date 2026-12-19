#ifndef NX_ORIENT_H
#define NX_ORIENT_H
/*
 * Which way the screen is held, from gravity (nx_orient.c): the Switch in
 * handheld, the picture turning with it to either side (portrait). Fed the
 * motion sensor's samples, it answers the picture's turn in quarter turns
 * clockwise on the screen: 0 landscape, 1 the picture's top at the screen's
 * right edge (that edge held up), 3 at its left edge.
 *
 * A shake or a nudge must not turn it. A sample is ignored while the
 * console accelerates (its length far from 1 g) or lies nearly flat; a turn
 * needs gravity within 35 degrees of the new side (the band between the
 * sides keeps the last answer: hysteresis), held there for half a second.
 * Upside down (the screen's top edge down) keeps the last answer too.
 */
#include <stdbool.h>
#include <stdint.h>

typedef struct
{
    float x, y, z;     /* gravity, filtered (g, the screen's terms) */
    uint64_t last;     /* the last sample's time, microseconds (0: none yet) */
    uint64_t since;    /* when the candidate was first seen (0: none) */
    int candidate;     /* the turn gravity points at now (-1: none) */
    int turn;          /* the answer */
} NxOrient;

void NxOrient_Reset(NxOrient *o);
/* A sample of gravity in the screen's terms (g): x towards the screen's
 * right edge, y towards its bottom edge, z out of its back. Returns the
 * turn. */
int NxOrient_Feed(NxOrient *o, float x, float y, float z, uint64_t micros);

#endif
