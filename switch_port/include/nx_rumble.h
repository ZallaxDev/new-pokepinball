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
 * phone's vibrator then). */
void NxRumble_Frame(SDL_GameController *const *pads, int count, bool finger, uint32_t frame);
void NxRumble_Shutdown(SDL_GameController *const *pads, int count);

#endif
