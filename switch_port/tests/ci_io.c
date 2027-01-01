/* Test production HTTP/download/update logic against a local fixture server.
 * Only SDL scheduling and platform UI/logging are replaced. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nx_fetch.h"
#include "nx_platform.h"
#include "nx_settings.h"
#include "nx_update.h"
#include "nx_http.h"

static const char *directory;
static NxFetch fetch;
static bool cancelOnDelay;
struct SDL_Thread { int result; };
static SDL_Thread thread;
NxSettings gNxSettings;

const char *NxPlatform_DataDir(void) { return directory; }
bool NxPlatform_Headless(void) { return true; }
void NxLog_Write(int channel, const char *fmt, ...) { (void)channel; (void)fmt; }
void SDL_Delay(uint32_t ms)
{
    (void)ms;
    if (cancelOnDelay)
        SDL_AtomicSet(&fetch.stop, 1);
}
SDL_Thread *SDL_CreateThread(int (*work)(void *), const char *name, void *data)
{
    (void)name;
    thread.result = work(data);
    return &thread;
}
void SDL_WaitThread(SDL_Thread *t, int *status) { if (status) *status = t->result; }
int SDL_OpenURL(const char *url) { (void)url; assert(!"unexpected URL open"); return -1; }

static void download(int argc, char **argv)
{
    assert(argc == 9);
    fetch.url = argv[2];
    directory = argv[3];
    fetch.sha256 = argv[4];
    fetch.size = strtoll(argv[5], NULL, 10);
    int expected = atoi(argv[6]), error = atoi(argv[7]), mode = atoi(argv[8]);
    fetch.test = mode != 2;
    cancelOnDelay = mode == 1;
    snprintf(fetch.path, sizeof(fetch.path), "%s/final.dat", directory);
    snprintf(fetch.part, sizeof(fetch.part), "%s/partial.dat", directory);
    NxFetch_Rest(&fetch);
    bool result = NxFetch_Run(&fetch);
    if (result != (expected != 0) || SDL_AtomicGet(&fetch.error) != error)
        fprintf(stderr, "%s: result=%d error=%d at=%lld\n", argv[2], result,
                SDL_AtomicGet(&fetch.error), (long long)fetch.at);
    assert(result == (expected != 0));
    assert(SDL_AtomicGet(&fetch.error) == error);
}

static void update(int argc, char **argv)
{
    assert(argc == 6);
    directory = argv[3];
    NxUpdate_SetUrl(argv[2]);
    NxUpdate_Start(argc, argv);
    NxUpdate_Look();
    NxUpdateStatus status = NxUpdate_Status();
    if ((int)status.state != atoi(argv[4]))
        fprintf(stderr, "status=%d expected=%s\n", status.state, argv[4]);
    assert((int)status.state == atoi(argv[4]));
    if (status.state == NX_UPDATE_FOUND)
    {
        assert(status.code == atoi(argv[5]));
        assert(status.how == NX_UPDATE_BY_HAND); /* never a real install here */
    }
    NxUpdate_Stop();
}

int main(int argc, char **argv)
{
    assert(argc > 1);
    if (strcmp(argv[1], "fetch") == 0)
        download(argc, argv);
    else if (strcmp(argv[1], "update") == 0)
        update(argc, argv);
    else if (strcmp(argv[1], "clock") == 0)
    {
        int64_t now = (int64_t)time(NULL);
        assert(!NxHttp_BlameClock(now, true));
        assert(NxHttp_BlameClock(now + 86400, false));
        assert(NxHttp_BlameClock(-1, true));
    }
    else
        assert(!"unknown test");
    return 0;
}
