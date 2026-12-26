/*
 * The packs of models: see nx_models_get.h.
 *
 * In the data folder, for each (models-gb for the Game Boy's):
 *   models.pack.part  what has come so far
 *   models.pack       a whole one
 *   models.ok         the SHA-256 and size of the models.pack already looked
 *                     at whole, so that it is not done at every start; or
 *                     "damaged", when something in the one in use was
 * One beside the program is good too, if it has this version's size: the data
 * folder's is used before it, so that a bad one there can be got over.
 */
#include <stdio.h>
#include <string.h>
#include <SDL.h>

#include "models_lock.h" /* MODELS_URL, MODELS_SIZE, MODELS_SHA256, and MODELS_GB_*: models.lock */
#include "nx_models.h"
#include "nx_models_get.h"
#include "nx_platform.h"

#ifndef MODELS_GB_URL /* the lock names none yet */
#define MODELS_GB_URL NULL
#define MODELS_GB_SIZE 0
#define MODELS_GB_SHA256 ""
#endif

_Static_assert(MODELS_SIZE > 0 && MODELS_SIZE < 0x7fffffff && MODELS_GB_SIZE < 0x7fffffff, "kept in an atomic int");

typedef struct
{
    const char *file, *part, *ok, *url, *sha256;
    int64_t size;
} Pack;

static const Pack kPacks[NX_PACKS] = {
    [NX_PACK_GAME] = {"models.pack", "models.pack.part", "models.ok", MODELS_URL, MODELS_SHA256, MODELS_SIZE},
    [NX_PACK_GAMEBOY] = {"models-gb.pack", "models-gb.pack.part", "models-gb.ok", MODELS_GB_URL, MODELS_GB_SHA256,
                         MODELS_GB_SIZE},
};

/* ── The files ────────────────────────────────────────────────────────── */

static const char *Path(char path[640], const char *name)
{
    snprintf(path, 640, "%s/%s", NxPlatform_DataDir(), name);
    return path;
}

static int64_t FileSize(const char *name)
{
    char path[640];

    return NxFetch_FileSize(Path(path, name));
}

static void Remove(const char *name)
{
    char path[640];

    remove(Path(path, name));
}

static void Mark(const Pack *p, const char *text)
{
    char path[640];
    FILE *f = fopen(Path(path, p->ok), "w");

    /* (If it cannot be written, the file is looked at again the next time.) */
    if (f != NULL)
    {
        fputs(text, f);
        fclose(f);
    }
}

void NxModelsGet_Distrust(NxModelsPack pack)
{
    Mark(&kPacks[pack], "damaged\n");
}

static bool FoundDamaged(const Pack *p)
{
    char path[640], word[65] = "";
    FILE *f = fopen(Path(path, p->ok), "r");

    if (f == NULL)
        return false;
    if (fscanf(f, "%64s", word) != 1)
        word[0] = 0;
    fclose(f);
    return strcmp(word, "damaged") == 0;
}

static bool Trusted(const Pack *p)
{
    char path[640], sum[65];
    long long size;
    FILE *f = fopen(Path(path, p->ok), "r");
    bool good = f != NULL && fscanf(f, "%64s %lld", sum, &size) == 2 && strcmp(sum, p->sha256) == 0
                && size == p->size && FileSize(p->file) == p->size;

    if (f != NULL)
        fclose(f);
    return good;
}

static void Trust(const Pack *p)
{
    char text[128];

    snprintf(text, sizeof(text), "%s %lld\n", p->sha256, (long long)p->size);
    Mark(p, text);
}

static bool sInData[NX_PACKS]; /* which of the two files is in use: set by NxModelsGet_Ready */

FILE *NxModelsGet_OpenPack(NxModelsPack pack)
{
    char path[640];

    return sInData[pack] ? fopen(Path(path, kPacks[pack].file), "rb") : NxPlatform_OpenCarried(kPacks[pack].file);
}

/* The one beside the program. */
static bool Carried(const Pack *p)
{
    FILE *f = FoundDamaged(p) ? NULL : NxPlatform_OpenCarried(p->file);
    bool good = f != NULL && fseek(f, 0, SEEK_END) == 0 && ftell(f) == (long)p->size;

    if (f != NULL)
        fclose(f);
    return good;
}

bool NxModelsGet_Named(NxModelsPack pack)
{
    return kPacks[pack].url != NULL;
}

const char *NxModelsGet_File(NxModelsPack pack)
{
    return kPacks[pack].file;
}

bool NxModelsGet_Ready(NxModelsPack pack)
{
    const Pack *p = &kPacks[pack];
    bool inData = p->url != NULL && Trusted(p);

    if (p->url == NULL || (!inData && !Carried(p)))
        return false;
    sInData[pack] = inData;
    if (pack == NX_PACK_GAME ? NxModels_Open() : NxModels_OpenGameBoy())
        return true;
    NxModelsGet_Distrust(pack);
    return false;
}

/* ── The work, on its thread ──────────────────────────────────────────── */

typedef struct
{
    const Pack *pack;
    SDL_Thread *thread;
    bool download;
    const char *url; /* a test's */
    NxFetch fetch;
} Get;

static Get sGets[NX_PACKS];

static void Set(Get *g, NxGetState state)
{
    SDL_AtomicSet(&g->fetch.state, state);
}

static void Say(Get *g, NxGetError error)
{
    SDL_AtomicSet(&g->fetch.error, error);
}

/* The pack in the data folder, copied there by hand or of before. */
static bool CheckCopy(Get *g)
{
    const Pack *p = g->pack;
    char path[640], hex[65];
    int64_t size = FileSize(p->file);
    FILE *f;
    NxSha256 sha;
    bool good;

    if (size < 0)
        return false;
    good = size == p->size && (f = fopen(Path(path, p->file), "rb")) != NULL;
    if (good)
    {
        Set(g, NX_GET_CHECKING);
        good = NxFetch_Sum(&g->fetch, f, &sha);
        NxSha256_Hex(&sha, hex);
        good = good && strcmp(hex, p->sha256) == 0;
        fclose(f);
    }
    if (good)
    {
        Trust(p);
        Remove(p->part); /* (a download left half way before it) */
    }
    else if (!NxFetch_Stopped(&g->fetch))
    {
        NxLog_Write(NX_LOG_INFO, "%s: the one in the data folder is not this version's", p->file);
        Say(g, NX_GET_WRONG_COPY);
    }
    return good;
}

static int Work(void *data)
{
    Get *g = data;
    bool whole;

    if (CheckCopy(g))
    {
        Set(g, NX_GET_READY);
        return 0;
    }
    whole = g->download && !NxFetch_Stopped(&g->fetch) && NxFetch_Run(&g->fetch);
    if (whole)
        Trust(g->pack);
    else
        NxFetch_Rest(&g->fetch);
    Set(g, whole ? NX_GET_READY : NX_GET_WAITING);
    return 0;
}

/* ── From the main thread ─────────────────────────────────────────────── */

void NxModelsGet_SetUrl(NxModelsPack pack, const char *url)
{
    sGets[pack].url = url;
}

void NxModelsGet_AskStop(NxModelsPack pack)
{
    SDL_AtomicSet(&sGets[pack].fetch.stop, 1);
}

void NxModelsGet_Stop(NxModelsPack pack)
{
    Get *g = &sGets[pack];

    if (g->thread != NULL)
    {
        SDL_AtomicSet(&g->fetch.stop, 1);
        SDL_WaitThread(g->thread, NULL);
        g->thread = NULL;
    }
    SDL_AtomicSet(&g->fetch.stop, 0); /* (it can be asked for with nothing running) */
}

void NxModelsGet_Start(NxModelsPack pack, bool download)
{
    const Pack *p = &kPacks[pack];
    Get *g = &sGets[pack];

    NxModelsGet_Stop(pack);
    g->pack = p;
    g->download = download;
    g->fetch.url = g->url != NULL ? g->url : p->url;
    g->fetch.test = g->url != NULL;
    g->fetch.size = p->size, g->fetch.sha256 = p->sha256;
    Path(g->fetch.path, p->file);
    Path(g->fetch.part, p->part);
    Say(g, NX_GET_NO_ERROR);
    NxFetch_Rest(&g->fetch);
    if (p->url == NULL || (!download && FileSize(p->file) < 0))
    {
        Set(g, NX_GET_WAITING);
        return;
    }
    Set(g, NX_GET_CHECKING);
    g->thread = SDL_CreateThread(Work, "models", g);
    if (g->thread == NULL)
        Set(g, NX_GET_WAITING), Say(g, NX_GET_DISK);
}

NxGetStatus NxModelsGet_Status(NxModelsPack pack)
{
    NxFetch *f = &sGets[pack].fetch;
    NxGetStatus status = {.state = (NxGetState)SDL_AtomicGet(&f->state), .total = (uint64_t)kPacks[pack].size};

    status.error = (NxGetError)SDL_AtomicGet(&f->error);
    status.have = status.state == NX_GET_READY ? status.total : (uint64_t)SDL_AtomicGet(&f->have);
    return status;
}
