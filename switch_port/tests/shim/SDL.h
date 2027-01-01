#ifndef CI_TEST_SDL_H
#define CI_TEST_SDL_H
/* Test-only synchronous boundary. The production file/HTTP/crypto/state
 * implementations remain real. No GUI, real SDL threads or timers are tested. */
#include <stdint.h>
typedef struct { int value; } SDL_atomic_t;
typedef struct SDL_Thread SDL_Thread;
static inline int SDL_AtomicGet(SDL_atomic_t *a) { return a->value; }
static inline int SDL_AtomicSet(SDL_atomic_t *a, int value)
{
    int previous = a->value;
    a->value = value;
    return previous;
}
void SDL_Delay(uint32_t ms);
SDL_Thread *SDL_CreateThread(int (*work)(void *), const char *name, void *data);
void SDL_WaitThread(SDL_Thread *thread, int *status);
int SDL_OpenURL(const char *url);
#endif
