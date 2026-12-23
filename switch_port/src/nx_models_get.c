/*
 * models.pack on the first run: see nx_models_get.h.
 *
 * In the data folder:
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

#include "models_lock.h" /* MODELS_URL, MODELS_SIZE, MODELS_SHA256: models.lock */
#include "nx_models.h"
#include "nx_models_get.h"
#include "nx_platform.h"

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

static void Mark(const char *text)
{
    char path[640];
    FILE *f = fopen(Path(path, "models.ok"), "w");

    /* (If it cannot be written, the file is looked at again the next time.) */
    if (f != NULL)
    {
        fputs(text, f);
        fclose(f);
    }
}

void NxModelsGet_Distrust(void)
{
    Mark("damaged\n");
}

static bool FoundDamaged(void)
{
    char path[640], word[65] = "";
    FILE *f = fopen(Path(path, "models.ok"), "r");

    if (f == NULL)
        return false;
    if (fscanf(f, "%64s", word) != 1)
        word[0] = 0;
    fclose(f);
    return strcmp(word, "damaged") == 0;
}

static bool Trusted(void)
{
    char path[640], sum[65];
    long long size;
    FILE *f = fopen(Path(path, "models.ok"), "r");
    bool good = f != NULL && fscanf(f, "%64s %lld", sum, &size) == 2 && strcmp(sum, MODELS_SHA256) == 0
                && size == MODELS_SIZE && FileSize("models.pack") == MODELS_SIZE;

    if (f != NULL)
        fclose(f);
    return good;
}

static void Trust(void)
{
    char text[128];

    snprintf(text, sizeof(text), "%s %lld\n", MODELS_SHA256, (long long)MODELS_SIZE);
    Mark(text);
}

static bool sInData; /* which one is in use: set by NxModelsGet_Ready */

FILE *NxModelsGet_OpenPack(void)
{
    char path[640];

    return sInData ? fopen(Path(path, "models.pack"), "rb") : NxPlatform_OpenCarried("models.pack");
}

bool NxModelsGet_Ready(void)
{
    sInData = Trusted();
    if (!sInData)
    {
        FILE *f = FoundDamaged() ? NULL : NxPlatform_OpenCarried("models.pack");
        bool good = f != NULL && fseek(f, 0, SEEK_END) == 0 && ftell(f) == (long)MODELS_SIZE;

        if (f != NULL)
            fclose(f);
        if (!good)
            return false;
    }
    if (NxModels_Open())
        return true;
    NxModelsGet_Distrust();
    return false;
}

/* ── The work, on its thread ──────────────────────────────────────────── */

static struct
{
    SDL_Thread *thread;
    bool download;
    const char *url; /* a test's */
    NxFetch fetch;
} G;

_Static_assert(MODELS_SIZE > 0 && MODELS_SIZE < 0x7fffffff, "kept in an atomic int");

static void Set(NxGetState state)
{
    SDL_AtomicSet(&G.fetch.state, state);
}

static void Say(NxGetError error)
{
    SDL_AtomicSet(&G.fetch.error, error);
}

/* The models.pack in the data folder, copied there by hand or of before. */
static bool CheckCopy(void)
{
    char path[640], hex[65];
    int64_t size = FileSize("models.pack");
    FILE *f;
    NxSha256 sha;
    bool good;

    if (size < 0)
        return false;
    good = size == MODELS_SIZE && (f = fopen(Path(path, "models.pack"), "rb")) != NULL;
    if (good)
    {
        Set(NX_GET_CHECKING);
        good = NxFetch_Sum(&G.fetch, f, &sha);
        NxSha256_Hex(&sha, hex);
        good = good && strcmp(hex, MODELS_SHA256) == 0;
        fclose(f);
    }
    if (good)
    {
        Trust();
        Remove("models.pack.part"); /* (a download left half way before it) */
    }
    else if (!NxFetch_Stopped(&G.fetch))
    {
        NxLog_Write(NX_LOG_INFO, "models.pack: the one in the data folder is not this version's");
        Say(NX_GET_WRONG_COPY);
    }
    return good;
}

static int Work(void *unused)
{
    bool whole;

    (void)unused;
    if (CheckCopy())
    {
        Set(NX_GET_READY);
        return 0;
    }
    whole = G.download && !NxFetch_Stopped(&G.fetch) && NxFetch_Run(&G.fetch);
    if (whole)
        Trust();
    else
        NxFetch_Rest(&G.fetch);
    Set(whole ? NX_GET_READY : NX_GET_WAITING);
    return 0;
}

/* ── From the main thread ─────────────────────────────────────────────── */

void NxModelsGet_SetUrl(const char *url)
{
    G.url = url;
}

void NxModelsGet_AskStop(void)
{
    SDL_AtomicSet(&G.fetch.stop, 1);
}

void NxModelsGet_Stop(void)
{
    if (G.thread == NULL)
        return;
    SDL_AtomicSet(&G.fetch.stop, 1);
    SDL_WaitThread(G.thread, NULL);
    G.thread = NULL;
    SDL_AtomicSet(&G.fetch.stop, 0);
}

void NxModelsGet_Start(bool download)
{
    NxModelsGet_Stop();
    G.download = download;
    G.fetch.url = G.url != NULL ? G.url : MODELS_URL;
    G.fetch.test = G.url != NULL;
    G.fetch.size = MODELS_SIZE, G.fetch.sha256 = MODELS_SHA256;
    snprintf(G.fetch.path, sizeof(G.fetch.path), "%s/models.pack", NxPlatform_DataDir());
    snprintf(G.fetch.part, sizeof(G.fetch.part), "%s/models.pack.part", NxPlatform_DataDir());
    Say(NX_GET_NO_ERROR);
    NxFetch_Rest(&G.fetch);
    if (!download && FileSize("models.pack") < 0)
    {
        Set(NX_GET_WAITING);
        return;
    }
    Set(NX_GET_CHECKING);
    G.thread = SDL_CreateThread(Work, "models", NULL);
    if (G.thread == NULL)
        Set(NX_GET_WAITING), Say(NX_GET_DISK);
}

NxGetStatus NxModelsGet_Status(void)
{
    NxGetStatus status = {.state = (NxGetState)SDL_AtomicGet(&G.fetch.state), .total = MODELS_SIZE};

    status.error = (NxGetError)SDL_AtomicGet(&G.fetch.error);
    status.have = (uint64_t)SDL_AtomicGet(&G.fetch.have);
    return status;
}
