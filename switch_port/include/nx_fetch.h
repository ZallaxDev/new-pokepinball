/*
 * A file whose size and SHA-256 are known beforehand, brought over HTTPS
 * (nx_http.h): what has come is kept in PATH's part and gone on with after a
 * lost connection or at the next start, and only the whole, right file gets
 * its name. The models (nx_models_get.c) and the game's updates
 * (nx_update.c) come so.
 */
#ifndef NX_FETCH_H
#define NX_FETCH_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <SDL.h>

#include "nx_sha256.h"

typedef enum
{
    NX_GET_WAITING,  /* for a start */
    NX_GET_CHECKING, /* that the file that is there, or has come, is the one */
    NX_GET_CONNECTING,
    NX_GET_COMING,
    NX_GET_READY,
} NxGetState;

typedef enum
{
    NX_GET_NO_ERROR,
    NX_GET_NO_CONNECTION, /* none, or lost and not back */
    NX_GET_SERVER,        /* it answers, but not with the file */
    NX_GET_DISK,          /* it cannot be written: no room */
    NX_GET_WRONG,         /* what came is not the file */
    NX_GET_WRONG_COPY,    /* nor is the models.pack found in the data folder */
    NX_GET_DATE,          /* refused: this device's date or time is wrong */
} NxGetError;

typedef struct
{
    /* Which file, from where (test: http will do) and to where; part: until it
     * is whole. Set before NxFetch_Run, and left alone while it runs. */
    const char *url, *sha256;
    int64_t size; /* under 2 GB */
    bool test;
    char path[700], part[700];
    /* How it goes, from any thread; stop: asked for by one. */
    SDL_atomic_t state, error, have, stop;
    /* The running thread's. */
    FILE *file;
    NxSha256 sha;
    int64_t at;   /* the part's size */
    uint8_t block[256 * 1024]; /* of a file being summed */
    int64_t most; /* that there has been: from a server that always starts again nothing is gained */
} NxFetch;

/* On a thread: true once the file is there. It never sets WAITING nor READY:
 * who calls it does, when all else is done. Stopped, no error is set. */
bool NxFetch_Run(NxFetch *f);
bool NxFetch_Stopped(NxFetch *f);
/* The sum of an open file from its start, saying in `have` how it goes; false:
 * stopped, or it cannot be read. */
bool NxFetch_Sum(NxFetch *f, FILE *file, NxSha256 *sha);
/* `have`: how much there is to go on from. */
void NxFetch_Rest(NxFetch *f);
/* A file's size; -1: there is none. */
int64_t NxFetch_FileSize(const char *path);

#endif
