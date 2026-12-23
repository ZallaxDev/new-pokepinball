#ifndef FE_UNLOCK_H
#define FE_UNLOCK_H
/*
 * What a game has just won for the collection (fe_unlock.c): after the game
 * leaves its board, before the screens that follow, each new background or
 * hand is shown in turn on the whole screen (the room drawn live, as the
 * collection shows it), its name and what won it. The game waits meanwhile
 * (bridge/nx_game_bridge.c holds its frame), so its own timing is not
 * touched.
 *
 * A or a tap: the reveal at once, then the next; B: the rest skipped.
 */
#include <stdbool.h>
#include <stdint.h>

typedef struct NxGfxTexture NxGfxTexture; /* nx_gfx.h */

/* kinds[i] NX_COLL_*, items[i] the item (nx_profile.h), oldest first. */
void FeUnlock_Start(const int *kinds, const int *items, int count);
bool FeUnlock_Active(void);
/* One frame of input: GBA key bits, newly pressed and held; false once it
 * has closed. */
bool FeUnlock_Update(uint16_t pressed, uint16_t held);
/* The whole picture into out (width x height). */
void FeUnlock_Draw(NxGfxTexture *out, int width, int height);
/* A finger, in the picture's pixels: phase 0 down, 1 moved, 2 up. */
void FeUnlock_Touch(int phase, float x, float y);

#endif
