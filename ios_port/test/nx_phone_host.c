/* A phone that is not there: nx_android.h's services for the Linux build
 * that tries the iPhone's renderer and screens (make PHONE=1). */
#include <SDL.h>
#include <stdlib.h>
#include <string.h>

#include "nx_android.h"
#include "nx_http.h"

const char *NxAndroid_DataDir(void) { const char *d = getenv("PINBALL_DATA_DIR"); return d != NULL ? d : "."; }
FILE *NxAndroid_OpenAsset(const char *name)
{
    char path[1024], *base = SDL_GetBasePath();
    FILE *f;
    snprintf(path, sizeof(path), "%s%s", base != NULL ? base : "", name);
    SDL_free(base);
    f = fopen(path, "rb");
    return f;
}
void NxAndroid_Language(char *out, size_t size) { snprintf(out, size, "es-ES"); }
float NxAndroid_PixelsPerInch(void) { return 460; }
int NxAndroid_Controllers(void) { return 0; }
bool NxAndroid_PickFile(void) { return false; }
int NxAndroid_Picked(char *path, size_t a, char *name, size_t b) { (void)path, (void)a, (void)name, (void)b; return -1; }
void NxAndroid_PickCancel(void) {}
bool NxAndroid_IsPicked(const char *path) { (void)path; return false; }
bool NxAndroid_Install(const char *path, const char *sum) { (void)path, (void)sum; return false; }
int NxAndroid_InstallAnswer(void) { return -1; }
int NxAndroid_RumbleKind(void) { return 0; }
/* The controllers' own goes through SDL's calls (sdl_ios.m); the rest, here. */
int NxAndroid_RumbleRoute(char *pads, size_t size)
{
    if (size > 0)
        pads[0] = 0;
    return 0;
}

void NxAndroid_RumbleDevice(char *name, size_t size)
{
    snprintf(name, size, "iPhone");
}

void NxAndroid_RumbleStart(int where, int ms, int strength, int level) { (void)where, (void)ms, (void)strength, (void)level; }
void NxAndroid_RumbleEnd(void) {}
void NxAndroid_RumbleStop(void) {}
int NxHttp_Get(const char *url, int64_t from, bool test, const NxHttpSink *sink)
{
    (void)url, (void)from, (void)test, (void)sink;
    return NX_HTTP_CONNECTION;
}
