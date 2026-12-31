#ifndef NX_EREADER_BRIDGE_H
#define NX_EREADER_BRIDGE_H
/* The e-Reader's cards in the game (nx_ereader_bridge.c), for nx_game_bridge.c. */

/* Once a frame. */
void NxEreader_Frame(void);
/* A game starts on Ruby or Sapphire, not one taken up again; before the game
 * sets its board up. */
void NxEreader_NewGame(void);

#endif
