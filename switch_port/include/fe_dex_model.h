#ifndef FE_DEX_MODEL_H
#define FE_DEX_MODEL_H
/*
 * A species' 3D model, read from models.pack (scripts/dex_models.py) when it is
 * shown and drawn into a picture of its own: for the Pokédex, standing, that
 * the screen lays on its stage; for the boards' cards, posed as its portrait
 * (scripts/pose_card.py) on white.
 */
#include <stdbool.h>
#include "nx_gfx.h"

typedef enum
{
    FE_DEX_MODEL_NONE,    /* the pack has no such model */
    FE_DEX_MODEL_LOADING, /* a thread is reading it: ask again next frame */
    FE_DEX_MODEL_READY    /* the one drawn from now on (the one before freed) */
} FeDexModelState;

FeDexModelState FeDexModel_Load(int species);
/* The pack has it (the Game Boy's may be missing): told at once. */
bool FeDexModel_Has(int species);
/* Draws the loaded one, outside a FeDraw frame: turned by yaw, standing at
 * foot (0 the bottom .. 1 the top) of a width x height picture and as large
 * as fits whatever way it faces; silhouette 0..1, bright 0..1. */
void FeDexModel_Draw(int width, int height, float foot, float yaw, float silhouette, float bright);
/* Premultiplied, its first row the bottom one; NULL before the first Draw. */
NxGfxTexture *FeDexModel_Picture(void);
/* The Game Boy tables' file is closed, for another to take its place; it is
 * opened again when it is needed. */
void FeDexModel_LetGo(void);
void FeDexModel_Shutdown(void);

/* The card's picture of a species, as it was last drawn (opaque, its first
 * row the bottom one; NULL while it is read), and asks for the next: width
 * pixels wide and two thirds high, and if it is live turned by yaw from its
 * pose. shown: 0..1, since it was read. False: the pack has no such card. */
bool FeCardModel_Want(int species, int width, bool live, float yaw, float silhouette, float bright, NxGfxTexture **picture,
                      float *shown);
/* The card asked for last, all of the Pokémon from the front in place of its
 * portrait's pose: some of those are a close look at a part of it. */
void FeCardModel_Whole(void);
/* Draws what was asked for since the last time, outside a FeDraw frame. */
void FeCardModel_Prepare(void);

#endif
