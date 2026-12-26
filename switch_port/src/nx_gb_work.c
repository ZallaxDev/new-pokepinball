/* See nx_gb_work.h. */
#include "nx_gb_work.h"

#include <SDL.h>

#include "nx_platform.h"

static SDL_SpinLock sMaking;
static SDL_mutex *sLock;
static SDL_Thread *sThread;
static SDL_atomic_t sStop, sWaiting;
static bool (*sStep)(int number);

static SDL_mutex *Lock(void)
{
    SDL_AtomicLock(&sMaking);
    if (sLock == NULL)
        sLock = SDL_CreateMutex();
    SDL_AtomicUnlock(&sMaking);
    return sLock;
}

static int Work(void *unused)
{
    unsigned long long start = NxPlatform_Micros();
    bool more = true;
    int number = 0;

    (void)unused;
    SDL_SetThreadPriority(SDL_THREAD_PRIORITY_LOW);
    while (more && !SDL_AtomicGet(&sStop))
    {
        /* (A lock that is let go and taken again would not go to who waits.) */
        while (SDL_AtomicGet(&sWaiting))
            SDL_Delay(1);
        SDL_LockMutex(sLock);
        more = sStep(number++);
        SDL_UnlockMutex(sLock);
    }
    NxLog_Write(NX_LOG_INFO, "gb: %d parts of the tables seen to in %u ms", number, (unsigned)((NxPlatform_Micros() - start) / 1000));
    return 0;
}

void NxGbWork_Start(bool (*step)(int number))
{
    if (sThread != NULL || Lock() == NULL)
        return;
    sStep = step;
    SDL_AtomicSet(&sStop, 0);
    sThread = SDL_CreateThread(Work, "gb tables", NULL); /* (without it the game makes them) */
}

void NxGbWork_Lock(void)
{
    SDL_AtomicAdd(&sWaiting, 1);
    SDL_LockMutex(Lock());
    SDL_AtomicAdd(&sWaiting, -1);
}

void NxGbWork_Unlock(void)
{
    SDL_UnlockMutex(sLock);
}

void NxGbWork_Stop(void)
{
    if (sThread == NULL)
        return;
    SDL_AtomicSet(&sStop, 1);
    SDL_WaitThread(sThread, NULL);
    sThread = NULL;
}
