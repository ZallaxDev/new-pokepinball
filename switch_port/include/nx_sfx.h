#ifndef NX_SFX_H
#define NX_SFX_H
/*
 * The new frontend's own sounds (nx_sfx.c): button and transition sounds
 * made with Lumina SFX (art/sfx), packed by the build into sfx.pack and
 * mixed over the game's sound. Only for what the game has no sound for
 * (the pokeball wipe, the new options' controls): where the original
 * plays a sound, the game's own plays.
 */
#include <stdint.h>

enum
{
    NX_SFX_TAB,
    NX_SFX_TOGGLE_ON,
    NX_SFX_TOGGLE_OFF,
    NX_SFX_SLIDER,
    NX_SFX_HOLD,
    NX_SFX_WIPE_IN,
    NX_SFX_WIPE_OUT,
    NX_SFX_COUNT,
};

/* Reads sfx.pack (once; without it every sound is silent). */
void NxSfx_Load(void);
/* Starts a sound (from its start again if it is playing); false if there
 * is no such sound (no sfx.pack). */
#include <stdbool.h>
bool NxSfx_Play(int sound);
void NxSfx_Stop(int sound);
/* Adds what is playing to frames of stereo sound at rate. */
void NxSfx_Mix(int16_t *stereo, int frames, int rate);

#endif
