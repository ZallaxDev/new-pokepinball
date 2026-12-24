/* See nx_sockets.h. */
#ifdef __SWITCH__

#include <pthread.h>
#include <switch.h>

#include "nx_platform.h"
#include "nx_sockets.h"

static pthread_mutex_t sLock = PTHREAD_MUTEX_INITIALIZER;
static unsigned sUsers;

bool NxSockets_Take(void)
{
    Result rc = 0;

    pthread_mutex_lock(&sLock);
    if (sUsers == 0)
        rc = socketInitializeDefault();
    if (R_SUCCEEDED(rc))
        sUsers++;
    pthread_mutex_unlock(&sLock);
    if (R_FAILED(rc))
        NxLog_Write(NX_LOG_INFO, "no sockets (0x%x)", rc);
    return R_SUCCEEDED(rc);
}

void NxSockets_Give(void)
{
    pthread_mutex_lock(&sLock);
    if (sUsers > 0 && --sUsers == 0)
        socketExit();
    pthread_mutex_unlock(&sLock);
}

#endif
