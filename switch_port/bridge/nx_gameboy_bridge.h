#ifndef NX_GAMEBOY_BRIDGE_H
#define NX_GAMEBOY_BRIDGE_H
/*
 * The Red and Blue tables among the game's own (nx_gameboy_bridge.c): a second
 * page of the field select, and their classic games, which run while the GBA
 * game waits on that screen. It never knows of them: no score, save or statistic
 * of its own has anything of theirs. Red is also played new, on this game's
 * engine (nx_gb_red.c): that is one of its games, with a save and scores apart.
 * New or classic is chosen as Ruby's and Sapphire's is, and by the same setting.
 */
#include "global.h"
#include "fe_menu.h"

/* The field select's keys, before the game has them: the ones for the second
 * page are taken. */
void NxGameBoyBridge_Keys(u16 *keys, u16 pressed);
/* The field select's state with the second page's, if it is on show. */
void NxGameBoyBridge_Menu(FeMenuState *out);
/* Taps on the cards and on the drawer; whether they were on the second page. */
bool8 NxGameBoyBridge_SelectField(int field);
bool8 NxGameBoyBridge_SelectSpeed(int speed);
/* A game chosen, or the ROM asked for: to its end. show presents a frame
 * (FALSE: the program closes). Whether there was one (the keys held are not
 * the game's then); *closed: it was cut by the program closing. */
bool8 NxGameBoyBridge_Run(bool8 (*show)(void), bool8 *closed);

// nx_game_bridge.c's: the page starts a game on this game's engine, a new one or a saved one.
void NxGame_Starts(bool8 continued);

#endif
