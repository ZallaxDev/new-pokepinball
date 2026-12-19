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
#include <sys/stat.h>
#include <unistd.h>
#include <SDL.h>

#include "models_lock.h" /* MODELS_URL, MODELS_SIZE, MODELS_SHA256: models.lock */
#include "nx_http.h"
#include "nx_models.h"
#include "nx_models_get.h"
#include "nx_platform.h"

#define BLOCK (256 * 1024)
#define TRIES 4 /* without a byte more, before it is said */

/* ── SHA-256 ──────────────────────────────────────────────────────────── */

typedef struct
{
    uint32_t h[8];
    uint8_t block[64];
    uint64_t size;
} Sha;

static uint32_t Ror(uint32_t v, int n)
{
    return v >> n | v << (32 - n);
}

static void ShaBlock(Sha *s, const uint8_t *p)
{
    static const uint32_t k[64] = {
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
        0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
        0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
        0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
        0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
        0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
        0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
        0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
    uint32_t w[64], v[8];

    for (int i = 0; i < 16; i++)
        w[i] = (uint32_t)p[4 * i] << 24 | p[4 * i + 1] << 16 | p[4 * i + 2] << 8 | p[4 * i + 3];
    for (int i = 16; i < 64; i++)
        w[i] = w[i - 16] + (Ror(w[i - 15], 7) ^ Ror(w[i - 15], 18) ^ w[i - 15] >> 3) + w[i - 7]
               + (Ror(w[i - 2], 17) ^ Ror(w[i - 2], 19) ^ w[i - 2] >> 10);
    memcpy(v, s->h, sizeof(v));
    for (int i = 0; i < 64; i++)
    {
        uint32_t a = v[7] + (Ror(v[4], 6) ^ Ror(v[4], 11) ^ Ror(v[4], 25)) + ((v[4] & v[5]) ^ (~v[4] & v[6])) + k[i] + w[i];
        uint32_t b = (Ror(v[0], 2) ^ Ror(v[0], 13) ^ Ror(v[0], 22)) + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));

        memmove(v + 1, v, 7 * sizeof(*v));
        v[4] += a;
        v[0] = a + b;
    }
    for (int i = 0; i < 8; i++)
        s->h[i] += v[i];
}

static void ShaStart(Sha *s)
{
    *s = (Sha){.h = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19}};
}

static void ShaAdd(Sha *s, const void *data, size_t size)
{
    const uint8_t *p = data;

    while (size > 0)
    {
        size_t at = s->size % 64, n = size < 64 - at ? size : 64 - at;

        if (n == 64)
            ShaBlock(s, p);
        else
        {
            memcpy(s->block + at, p, n);
            if (at + n == 64)
                ShaBlock(s, s->block);
        }
        s->size += n, p += n, size -= n;
    }
}

static bool ShaIsOurs(const Sha *sum)
{
    Sha s = *sum;
    uint64_t bits = s.size * 8;
    uint8_t tail[72] = {0x80};
    size_t pad = (s.size % 64 < 56 ? 56 : 120) - s.size % 64;
    char hex[65];

    for (int i = 0; i < 8; i++)
        tail[pad + i] = (uint8_t)(bits >> (56 - 8 * i));
    ShaAdd(&s, tail, pad + 8);
    for (int i = 0; i < 8; i++)
        snprintf(hex + 8 * i, 9, "%08x", s.h[i]);
    return strcmp(hex, MODELS_SHA256) == 0;
}

/* ── The files ────────────────────────────────────────────────────────── */

static const char *Path(char path[640], const char *name)
{
    snprintf(path, 640, "%s/%s", NxPlatform_DataDir(), name);
    return path;
}

static int64_t FileSize(const char *name)
{
    char path[640];
    struct stat st;

    return stat(Path(path, name), &st) == 0 && S_ISREG(st.st_mode) ? (int64_t)st.st_size : -1;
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
    SDL_atomic_t state, error, have, stop;
    bool download;
    const char *url; /* a test's */
    /* Only the thread's: */
    FILE *part;
    Sha sha;
    int64_t size; /* of the part */
    int64_t most; /* that there has been: from a server that always starts again nothing is gained */
} G;

_Static_assert(MODELS_SIZE > 0 && MODELS_SIZE < 0x7fffffff, "kept in an atomic int");

static void Set(NxGetState state)
{
    SDL_AtomicSet(&G.state, state);
}

static void Say(NxGetError error)
{
    SDL_AtomicSet(&G.error, error);
}

static bool Stopped(void)
{
    return SDL_AtomicGet(&G.stop) != 0;
}

static uint8_t sBlock[BLOCK];

/* The file's sum, up to its end; its size is in it. */
static bool Sum(FILE *f, Sha *sha)
{
    size_t n;

    ShaStart(sha);
    while (!Stopped() && (n = fread(sBlock, 1, sizeof(sBlock), f)) > 0)
    {
        ShaAdd(sha, sBlock, n);
        SDL_AtomicSet(&G.have, (int)(sha->size < MODELS_SIZE ? sha->size : MODELS_SIZE));
    }
    return !Stopped() && !ferror(f);
}

/* The models.pack in the data folder, copied there by hand or of before. */
static bool CheckCopy(void)
{
    char path[640];
    int64_t size = FileSize("models.pack");
    FILE *f;
    Sha sha;
    bool good;

    if (size < 0)
        return false;
    good = size == MODELS_SIZE && (f = fopen(Path(path, "models.pack"), "rb")) != NULL;
    if (good)
    {
        Set(NX_GET_CHECKING);
        good = Sum(f, &sha) && ShaIsOurs(&sha);
        fclose(f);
    }
    if (good)
    {
        Trust();
        Remove("models.pack.part"); /* (a download left half way before it) */
    }
    else if (!Stopped())
    {
        NxLog_Write(NX_LOG_INFO, "models.pack: the one in the data folder is not this version's");
        Say(NX_GET_WRONG_COPY);
    }
    return good;
}

static bool OnHead(void *unused, int status, int64_t from, int64_t size)
{
    (void)unused;
    NxLog_Write(NX_LOG_INFO, "download: the server says %d, from %lld of %lld", status, (long long)from, (long long)size);
    if (status == 416) /* nothing after what there is: it was not this file's */
    {
        G.size = -1;
        return false;
    }
    if (status != 200 && status != 206)
    {
        Say(NX_GET_SERVER);
        return false;
    }
    if ((size >= 0 && size != MODELS_SIZE) || (from != 0 && from != G.size))
    {
        Say(NX_GET_WRONG);
        return false;
    }
    if (from == 0 && G.size > 0) /* all of it again: the server does not go on from a place */
    {
        char path[640];

        fclose(G.part);
        G.part = fopen(Path(path, "models.pack.part"), "wb");
        if (G.part == NULL)
        {
            Say(NX_GET_DISK);
            return false;
        }
        ShaStart(&G.sha);
        G.size = 0;
        SDL_AtomicSet(&G.have, 0);
    }
    Set(NX_GET_COMING);
    return true;
}

static bool OnData(void *unused, const void *data, size_t size)
{
    (void)unused;
    if (Stopped())
        return false;
    if ((int64_t)size > MODELS_SIZE - G.size)
    {
        Say(NX_GET_WRONG);
        return false;
    }
    if (fwrite(data, 1, size, G.part) != size)
    {
        Say(NX_GET_DISK);
        return false;
    }
    ShaAdd(&G.sha, data, size);
    G.size += (int64_t)size;
    SDL_AtomicSet(&G.have, (int)G.size);
    return true;
}

static bool Going(void *unused)
{
    (void)unused;
    return !Stopped();
}

/* The part opened to go on with it, its sum taken. */
static bool OpenPart(void)
{
    char path[640];

    if (FileSize("models.pack.part") > MODELS_SIZE)
        Remove("models.pack.part");
    G.part = fopen(Path(path, "models.pack.part"), "ab+");
    if (G.part == NULL || fseek(G.part, 0, SEEK_SET) != 0)
        return false;
    if (!Sum(G.part, &G.sha))
        return false;
    G.size = (int64_t)G.sha.size;
    return fseek(G.part, 0, SEEK_END) == 0;
}

static bool ClosePart(void)
{
    bool good = G.part != NULL;

    if (good)
    {
        good = fflush(G.part) == 0;
#ifndef __SWITCH__
        good = fsync(fileno(G.part)) == 0 && good;
#endif
        good = fclose(G.part) == 0 && good;
    }
    G.part = NULL;
    return good;
}

/* Until all has come: false with the reason said, or stopped. */
static bool Bring(void)
{
    static const NxHttpSink kSink = {OnHead, OnData, Going, NULL};

    G.most = 0;
    for (int tries = 0; G.size < MODELS_SIZE;)
    {
        int result;

        G.most = G.size > G.most ? G.size : G.most;
        Set(NX_GET_CONNECTING);
        result = NxHttp_Get(G.url != NULL ? G.url : MODELS_URL, G.size, G.url != NULL, &kSink);
        if (Stopped() || SDL_AtomicGet(&G.error) != NX_GET_NO_ERROR)
            return false;
        if (result == NX_HTTP_STOPPED && G.size < 0)
        {
            fclose(G.part);
            G.part = NULL;
            Remove("models.pack.part");
            if (!OpenPart())
            {
                Say(NX_GET_DISK);
                return false;
            }
        }
        /* Lost: gone on with by itself, a little later each time. */
        if (G.size < MODELS_SIZE)
        {
            tries = G.size > G.most ? 1 : tries + 1;
            if (tries == TRIES)
            {
                Say(NX_GET_NO_CONNECTION);
                return false;
            }
            Set(NX_GET_CONNECTING);
            for (int i = 0; i < tries * 10 && !Stopped(); i++)
                SDL_Delay(100);
            if (Stopped())
                return false;
        }
    }
    return true;
}

/* How much there is to go on from. */
static void Rest(void)
{
    int64_t part = FileSize("models.pack.part");

    SDL_AtomicSet(&G.have, part > 0 && part <= MODELS_SIZE ? (int)part : 0);
}

static int Work(void *unused)
{
    char path[640], to[640];
    bool whole;

    (void)unused;
    if (CheckCopy())
    {
        Set(NX_GET_READY);
        return 0;
    }
    if (!G.download || Stopped())
    {
        Rest();
        Set(NX_GET_WAITING);
        return 0;
    }
    Say(NX_GET_NO_ERROR);
    Set(NX_GET_CHECKING);
    whole = OpenPart();
    if (!whole && !Stopped())
        Say(NX_GET_DISK);
    whole = whole && Bring();
    if (!ClosePart() && !Stopped() && SDL_AtomicGet(&G.error) == NX_GET_NO_ERROR)
        Say(NX_GET_DISK), whole = false;
    if (whole && !ShaIsOurs(&G.sha))
    {
        Say(NX_GET_WRONG);
        whole = false;
    }
    if (SDL_AtomicGet(&G.error) == NX_GET_WRONG)
        Remove("models.pack.part"); /* nothing to go on with */
    if (whole)
    {
        Remove("models.pack"); /* (the Switch does not rename over another) */
        whole = rename(Path(path, "models.pack.part"), Path(to, "models.pack")) == 0;
        if (whole)
            Trust();
        else
            Say(NX_GET_DISK);
    }
    if (SDL_AtomicGet(&G.error) != NX_GET_NO_ERROR)
        NxLog_Write(NX_LOG_INFO, "download: ended by error %d with %lld of %lld bytes", SDL_AtomicGet(&G.error),
                    (long long)G.size, (long long)MODELS_SIZE);
    if (!whole)
        Rest();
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
    SDL_AtomicSet(&G.stop, 1);
}

void NxModelsGet_Stop(void)
{
    if (G.thread == NULL)
        return;
    SDL_AtomicSet(&G.stop, 1);
    SDL_WaitThread(G.thread, NULL);
    G.thread = NULL;
    SDL_AtomicSet(&G.stop, 0);
}

void NxModelsGet_Start(bool download)
{
    NxModelsGet_Stop();
    G.download = download;
    Say(NX_GET_NO_ERROR);
    Rest();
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
    NxGetStatus status = {.state = (NxGetState)SDL_AtomicGet(&G.state), .total = MODELS_SIZE};

    status.error = (NxGetError)SDL_AtomicGet(&G.error);
    status.have = (uint64_t)SDL_AtomicGet(&G.have);
    return status;
}
