/* A known file brought over HTTPS: see nx_fetch.h. */
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "nx_fetch.h"
#include "nx_http.h"
#include "nx_platform.h"

#define BLOCK (256 * 1024)
#define TRIES 4 /* without a byte more, before it is said */

static void Set(NxFetch *f, NxGetState state)
{
    SDL_AtomicSet(&f->state, state);
}

static void Say(NxFetch *f, NxGetError error)
{
    SDL_AtomicSet(&f->error, error);
}

bool NxFetch_Stopped(NxFetch *f)
{
    return SDL_AtomicGet(&f->stop) != 0;
}

int64_t NxFetch_FileSize(const char *path)
{
    struct stat st;

    return stat(path, &st) == 0 && S_ISREG(st.st_mode) ? (int64_t)st.st_size : -1;
}

bool NxFetch_Sum(NxFetch *f, FILE *file, NxSha256 *sha)
{
    static uint8_t block[BLOCK]; /* (one fetch runs at a time) */
    size_t n;

    NxSha256_Start(sha);
    while (!NxFetch_Stopped(f) && (n = fread(block, 1, sizeof(block), file)) > 0)
    {
        NxSha256_Add(sha, block, n);
        SDL_AtomicSet(&f->have, (int)((int64_t)sha->size < f->size ? (int64_t)sha->size : f->size));
    }
    return !NxFetch_Stopped(f) && !ferror(file);
}

static bool OnHead(void *context, int status, int64_t from, int64_t size)
{
    NxFetch *f = context;

    NxLog_Write(NX_LOG_INFO, "download: the server says %d, from %lld of %lld", status, (long long)from, (long long)size);
    if (status == 416) /* nothing after what there is: it was not this file's */
    {
        f->at = -1;
        return false;
    }
    if (status != 200 && status != 206)
    {
        Say(f, NX_GET_SERVER);
        return false;
    }
    if ((size >= 0 && size != f->size) || (from != 0 && from != f->at))
    {
        Say(f, NX_GET_WRONG);
        return false;
    }
    if (from == 0 && f->at > 0) /* all of it again: the server does not go on from a place */
    {
        fclose(f->file);
        f->file = fopen(f->part, "wb");
        if (f->file == NULL)
        {
            Say(f, NX_GET_DISK);
            return false;
        }
        NxSha256_Start(&f->sha);
        f->at = 0;
        SDL_AtomicSet(&f->have, 0);
    }
    Set(f, NX_GET_COMING);
    return true;
}

static bool OnData(void *context, const void *data, size_t size)
{
    NxFetch *f = context;

    if (NxFetch_Stopped(f))
        return false;
    if ((int64_t)size > f->size - f->at)
    {
        Say(f, NX_GET_WRONG);
        return false;
    }
    if (fwrite(data, 1, size, f->file) != size)
    {
        Say(f, NX_GET_DISK);
        return false;
    }
    NxSha256_Add(&f->sha, data, size);
    f->at += (int64_t)size;
    SDL_AtomicSet(&f->have, (int)f->at);
    return true;
}

static bool Going(void *context)
{
    return !NxFetch_Stopped(context);
}

/* The part opened to go on with it, its sum taken. */
static bool OpenPart(NxFetch *f)
{
    if (NxFetch_FileSize(f->part) > f->size)
        remove(f->part);
    f->file = fopen(f->part, "ab+");
    if (f->file == NULL || fseek(f->file, 0, SEEK_SET) != 0)
        return false;
    if (!NxFetch_Sum(f, f->file, &f->sha))
        return false;
    f->at = (int64_t)f->sha.size;
    return fseek(f->file, 0, SEEK_END) == 0;
}

static bool ClosePart(NxFetch *f)
{
    bool good = f->file != NULL;

    if (good)
    {
        good = fflush(f->file) == 0;
#ifndef __SWITCH__
        good = fsync(fileno(f->file)) == 0 && good;
#endif
        good = fclose(f->file) == 0 && good;
    }
    f->file = NULL;
    return good;
}

/* Until all has come: false with the reason said, or stopped. */
static bool Bring(NxFetch *f)
{
    const NxHttpSink sink = {OnHead, OnData, Going, f};

    f->most = 0;
    for (int tries = 0; f->at < f->size;)
    {
        int result;

        f->most = f->at > f->most ? f->at : f->most;
        Set(f, NX_GET_CONNECTING);
        result = NxHttp_Get(f->url, f->at, f->test, &sink);
        if (NxFetch_Stopped(f) || SDL_AtomicGet(&f->error) != NX_GET_NO_ERROR)
            return false;
        if (result == NX_HTTP_DATE) /* (trying again changes nothing) */
        {
            Say(f, NX_GET_DATE);
            return false;
        }
        if (result == NX_HTTP_STOPPED && f->at < 0)
        {
            fclose(f->file);
            f->file = NULL;
            remove(f->part);
            if (!OpenPart(f))
            {
                Say(f, NX_GET_DISK);
                return false;
            }
        }
        /* Lost: gone on with by itself, a little later each time. */
        if (f->at < f->size)
        {
            tries = f->at > f->most ? 1 : tries + 1;
            if (tries == TRIES)
            {
                Say(f, NX_GET_NO_CONNECTION);
                return false;
            }
            Set(f, NX_GET_CONNECTING);
            for (int i = 0; i < tries * 10 && !NxFetch_Stopped(f); i++)
                SDL_Delay(100);
            if (NxFetch_Stopped(f))
                return false;
        }
    }
    return true;
}

void NxFetch_Rest(NxFetch *f)
{
    int64_t part = NxFetch_FileSize(f->part);

    SDL_AtomicSet(&f->have, part > 0 && part <= f->size ? (int)part : 0);
}

bool NxFetch_Run(NxFetch *f)
{
    char hex[65];
    bool whole;

    Say(f, NX_GET_NO_ERROR);
    Set(f, NX_GET_CHECKING);
    whole = OpenPart(f);
    if (!whole && !NxFetch_Stopped(f))
        Say(f, NX_GET_DISK);
    whole = whole && Bring(f);
    if (!ClosePart(f) && !NxFetch_Stopped(f) && SDL_AtomicGet(&f->error) == NX_GET_NO_ERROR)
        Say(f, NX_GET_DISK), whole = false;
    if (whole)
    {
        NxSha256_Hex(&f->sha, hex);
        if (strcmp(hex, f->sha256) != 0)
            Say(f, NX_GET_WRONG), whole = false;
    }
    if (SDL_AtomicGet(&f->error) == NX_GET_WRONG)
        remove(f->part); /* nothing to go on with */
    if (whole)
    {
        remove(f->path); /* (the Switch does not rename over another) */
        whole = rename(f->part, f->path) == 0;
        if (!whole)
            Say(f, NX_GET_DISK);
    }
    if (SDL_AtomicGet(&f->error) != NX_GET_NO_ERROR)
        NxLog_Write(NX_LOG_INFO, "download: ended by error %d with %lld of %lld bytes", SDL_AtomicGet(&f->error),
                    (long long)f->at, (long long)f->size);
    return whole;
}
