#ifndef FE_GAMEBOY_H
#define FE_GAMEBOY_H
/*
 * A game on the Game Boy tables, on the screen: the whole table at a whole
 * number of times its size (or the Game Boy's own 160 x 144 screen, where the
 * game leaves the table), its sound, and the port's pause menu over it
 * (fe_board.c's). The game itself is nx_gameboy.c's; the bridge gives the keys
 * (bridge/nx_gameboy_bridge.c).
 */
#include <stdbool.h>
#include <stdint.h>

#include "fe_board.h"
typedef struct NxGfxTexture NxGfxTexture; /* nx_gfx.h */

void FeGameBoy_Open(int table, bool resume);
bool FeGameBoy_Active(void);
/* A frame of it. table: the Game Boy's keys as the table's buttons press them;
 * keys and pressed: the GBA's, held and new. */
void FeGameBoy_Frame(unsigned table, uint16_t keys, uint16_t pressed);
/* The ball is being played: the buttons are the table's. */
bool FeGameBoy_OnTable(void);
bool FeGameBoy_Paused(void);
/* The keys a screen of the game's waits for (GBA bits), for the touch
 * controls; 0 on the table. */
uint16_t FeGameBoy_Asks(void);
/* The pause, for FeBoard_Draw; false: none. */
bool FeGameBoy_BoardState(FeBoardState *out);
void FeGameBoy_Draw(NxGfxTexture *out, int width, int height);
/* Left at once (the program closes). */
void FeGameBoy_Close(void);
void FeGameBoy_Shutdown(void);

#endif
