/*
 * The Game Boy tables' walls, made on another thread while the table is
 * chosen, so that entering one does not stop the game. What they are does not
 * depend on it: whoever makes one, it is the same, and the game waits for it.
 */
#ifndef NX_GB_WORK_H
#define NX_GB_WORK_H

#include <stdbool.h>

#ifdef NX_GB_NO_THREAD /* (a program that makes them on its only thread) */
static inline void NxGbWork_Lock(void) {}
static inline void NxGbWork_Unlock(void) {}
#else
/* Calls step with 0, 1... on its thread, each with the lock taken, until it
 * says false. Again, once it has begun: nothing. */
void NxGbWork_Start(bool (*step)(int number));
/* The game's own thread is to look for what is made, or to make it. */
void NxGbWork_Lock(void);
void NxGbWork_Unlock(void);
/* The ROM that it reads goes: it is done with it on return. */
void NxGbWork_Stop(void);
#endif

#endif
