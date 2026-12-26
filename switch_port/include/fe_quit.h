#ifndef FE_QUIT_H
#define FE_QUIT_H
/*
 * "Close the game?" (fe_quit.c): what Escape on a PC and the Back key on
 * Android ask on the title, the screen with nothing to go back to. The game
 * waits underneath, its music going on (bridge/nx_game_bridge.c). Everywhere
 * else those keys go back, or pause (src/nx_platform.c).
 */
#include <stdbool.h>
#include <stdint.h>

typedef struct NxGfxTexture NxGfxTexture; /* nx_gfx.h */

void FeQuit_Open(void);
bool FeQuit_IsOpen(void);
/* One frame of input, GBA key bits newly pressed; true: close the game. */
bool FeQuit_Update(uint16_t pressed);
/* Over what is drawn on out. */
void FeQuit_Draw(NxGfxTexture *out, int width, int height);

/* nx_frontend_bridge.c: the GBA key that goes back from the screen shown, 0 on
 * the title's first one, where the player is asked. (Not for a board.) */
uint16_t NxFrontend_BackKey(void);

#endif
