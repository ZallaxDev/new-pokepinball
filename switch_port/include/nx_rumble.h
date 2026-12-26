#ifndef NX_RUMBLE_H
#define NX_RUMBLE_H

#include <SDL.h>
#include <stdbool.h>
#include <stdint.h>

/*
 * The rumble's platform side (nx_rumble.c), for nx_platform.c: the game's
 * part is NxPlatform_Rumble (nx_platform.h).
 */

/* log: rumblelog=1. quiet: no devices (headless), only the log. */
void NxRumble_Init(bool log, bool quiet);
/* Each presented frame: the open SDL controllers (not used on the Switch,
 * which goes through hid), and whether the finger plays (Android: the
 * device's own vibrator then). */
void NxRumble_Frame(SDL_GameController *const *pads, int count, bool finger, uint32_t frame);
#ifdef __ANDROID__
/* A controller came or went: where its rumble goes is looked at again. */
void NxRumble_ControllersChanged(void);
#endif
/* At once, as the app goes to the background (Android); the next frame
 * goes on as the game says. */
void NxRumble_Stop(SDL_GameController *const *pads, int count);
void NxRumble_Shutdown(SDL_GameController *const *pads, int count);

#endif
