/*
 * How a build that does not carry models.pack (ROM_DATA=import) gets it on its
 * first run: downloaded from the models' own repository, or copied by hand
 * into the data folder. Which file it has to be is fixed in each version of
 * the game (models.lock): any other is refused. The screen is fe_models.c.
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

/* Whether there is a good models.pack already: it is then open
 * (nx_models.h). Nothing is read whole, so it can be asked at each start. */
bool NxModelsGet_Ready(void);
/* That one, from its start (nx_models.c). */
FILE *NxModelsGet_OpenPack(void);
/* On a thread: looks at the models.pack in the data folder, if there is one,
 * and if it is not good and `download`, brings it, going on from where the
 * last time ended. */
void NxModelsGet_Start(bool download);
NxGetStatus NxModelsGet_Status(void);
/* What has come is kept for the next time. Stop waits until it has ended;
 * after AskStop it is WAITING a moment later. */
void NxModelsGet_Stop(void);
void NxModelsGet_AskStop(void);
/* Another address (argument models_url=), to test with. */
void NxModelsGet_SetUrl(const char *url);
/* The file was good and something in it no longer is: look at it whole at the
 * next start. */
void NxModelsGet_Distrust(void);

#endif
