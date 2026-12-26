#ifndef GB_CRY_H
#define GB_CRY_H

#include <stdbool.h>
#include <stdint.h>

/*
 * The cry of any of the 151, as the player's own Pokémon Pinball (Game Boy
 * Color) ROM plays it: its sound engine, alone in a machine of its own and
 * without a picture. It is made as it is heard, a frame of the Game Boy's at a
 * time, so there is nothing to load before and nothing to keep.
 */

/* rom: that game's, whole; what is needed of it is copied. rate: samples in a
 * second. GbCry_Start does it too if it has not been done. False: no memory. */
bool GbCry_Open(const uint8_t *rom, unsigned rate);
/* number: the National one, 1 to 151. False if it cannot be played. */
bool GbCry_Start(const uint8_t *rom, int number, unsigned rate);
/* The same for one of its sounds (PlaySoundEffect's number, 1 to 4Dh). There is
 * one machine: what was playing is cut, as the old game's channels do. */
bool GbCry_StartSound(const uint8_t *rom, int number, unsigned rate);
/* The next samples (pairs, 16-bit stereo) of the one playing: always as many as
 * asked for, silence once it is over. False if none is playing. */
bool GbCry_Read(int16_t *out, int frames);
bool GbCry_Playing(void);
void GbCry_Stop(void);
void GbCry_Close(void);

#endif
