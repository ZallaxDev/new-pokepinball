#ifndef NX_AUDIO_SWITCH_H
#define NX_AUDIO_SWITCH_H

/* The Switch's sound output, driven from the game's own thread (see
 * nx_audio_switch.c for why not SDL's). Stereo 16-bit at 48 kHz. */

#include <stdbool.h>
#include <stdint.h>

bool NxAudioSwitch_Open(void);
/* After a failed open: the step that failed. */
const char *NxAudioSwitch_Failed(void);
/* The rate it opened at. */
int NxAudioSwitch_Rate(void);
/* Bytes queued and not yet played (as SDL_GetQueuedAudioSize). */
uint32_t NxAudioSwitch_Queued(void);
/* Adds FRAMES stereo frames (false: no room, nothing added). */
bool NxAudioSwitch_Queue(const int16_t *samples, int frames);
void NxAudioSwitch_Pause(bool paused);
/* Drops what is queued and not yet played, and pauses (until
 * NxAudioSwitch_Pause(false)). */
void NxAudioSwitch_Clear(void);
void NxAudioSwitch_Close(void);

#endif
