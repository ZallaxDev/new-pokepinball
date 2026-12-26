/*
 * How a build that does not carry the 3D models (ROM_DATA=import) gets them:
 * downloaded from their own repository, or copied by hand into the data
 * folder. Which file each has to be is fixed in each version of the game
 * (models.lock): any other is refused. The screen is fe_models.c.
 *
 * There are two packs. The game's, models.pack, is needed to play. The Game
 * Boy tables', models-gb.pack, is only for who has their ROM, and nothing
 * stops without it; what both use is in the first. In models.lock its lines
 * are the first's with gameboy_ before (gameboy_url, gameboy_size,
 * gameboy_sha256); without them there is no such pack, and nobody is told of
 * one.
 */
#ifndef NX_MODELS_GET_H
#define NX_MODELS_GET_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "nx_fetch.h"

typedef struct
{
    NxGetState state;
    NxGetError error; /* why it is WAITING again */
    uint64_t have, total;
} NxGetStatus;

typedef enum
{
    NX_PACK_GAME,
    NX_PACK_GAMEBOY,
    NX_PACKS,
} NxModelsPack;

#ifdef ROM_IMPORT

/* This version has that pack (the game's, always). */
bool NxModelsGet_Named(NxModelsPack pack);
const char *NxModelsGet_File(NxModelsPack pack); /* its name */
/* Whether there is a good one already, which is then open (nx_models.h).
 * Nothing is read whole, so it can be asked at each start. */
bool NxModelsGet_Ready(NxModelsPack pack);
/* From its start (nx_models.c). */
FILE *NxModelsGet_OpenPack(NxModelsPack pack);
/* On a thread, each pack its own: looks at the one in the data folder, if
 * there is one, and if it is not good and `download`, brings it, going on from
 * where the last time ended. */
void NxModelsGet_Start(NxModelsPack pack, bool download);
NxGetStatus NxModelsGet_Status(NxModelsPack pack);
/* What has come is kept for the next time. Stop waits until it has ended;
 * after AskStop it is WAITING a moment later. */
void NxModelsGet_Stop(NxModelsPack pack);
void NxModelsGet_AskStop(NxModelsPack pack);
/* Another address (arguments models_url= and models_gb_url=), to test with. */
void NxModelsGet_SetUrl(NxModelsPack pack, const char *url);
/* It was good and something in it no longer is: look at it whole at the next
 * start. */
void NxModelsGet_Distrust(NxModelsPack pack);

#else /* (a build that carries them has nothing to get) */

static inline bool NxModelsGet_Named(NxModelsPack pack) { (void)pack; return false; }
static inline bool NxModelsGet_Ready(NxModelsPack pack) { (void)pack; return true; }

#endif

#endif
