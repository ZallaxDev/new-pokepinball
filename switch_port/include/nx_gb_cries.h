#ifndef NX_GB_CRIES_H
#define NX_GB_CRIES_H
/*
 * The cries that Ruby and Sapphire do not have (103 of the Game Boy tables'
 * 151), played from the player's own ROM of that game (tools/gb_board/gb_cry.h)
 * and mixed over the game's sound. Only sound: nothing of the game's sees it.
 */
#include <stdbool.h>
#include <stdint.h>

/* Gets ready, as a table or the Pokédex loads, so that the first one takes no
 * longer than the rest. rom may go afterwards; NULL does nothing. */
void NxGbCries_Load(const uint8_t *rom);
/* number: the National one, 1 to 151. False if it cannot be played. */
bool NxGbCries_Play(const uint8_t *rom, int number);
/* One of that game's sounds, by its number there; it cuts the one before. */
bool NxGbCries_PlaySound(const uint8_t *rom, int number);
bool NxGbCries_Playing(void);
/* With the game's own sounds, when it stops them all (a pause, another screen). */
void NxGbCries_Stop(void);
/* Adds what is playing to frames of the game's stereo sound. */
void NxGbCries_Mix(int16_t *stereo, int frames);

#endif
