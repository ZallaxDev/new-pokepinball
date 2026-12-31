#ifndef FE_EREADER_H
#define FE_EREADER_H
/*
 * The extras (fe_ereader.c), over the title menu: two pages, L and R between
 * them. The cheats' is the handheld with a cheat cartridge at the top, the row
 * of cheats (fe_cheats.h) below, and A turns one on or off, X all of them off.
 * The e-Reader's: the handheld with its card reader at the top, a row of the five cards below (fe_ereader_
 * cards.h) and what the chosen one gives; A swipes it, X turns off the one that
 * is on.
 * What the cards do in the game: nx_ereader.h.
 */
#include <stdbool.h>
#include <stdint.h>

typedef struct NxGfxTexture NxGfxTexture; /* nx_gfx.h */

void FeEreader_Open(void);
bool FeEreader_IsOpen(void);
/* It is what shows: open, and the wipe has closed over the title menu. */
bool FeEreader_Shows(void);
/* The wipe over the title menu, before this shows and after it has closed; once
 * a frame that draws the title. False: none. */
bool FeEreader_TitleWipe(float *k, bool *closing);
/* The keys of a frame (GBA bits), new and held. False: it has closed. */
bool FeEreader_Update(uint16_t pressed, uint16_t held);
void FeEreader_Draw(NxGfxTexture *out, int width, int height);
/* phase: 0 down, 1 moved, 2 up; picture pixels. */
void FeEreader_Touch(int phase, float x, float y);
void FeEreader_Shutdown(void);

#endif
