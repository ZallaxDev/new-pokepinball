#ifndef NX_CHEATS_BRIDGE_H
#define NX_CHEATS_BRIDGE_H

/* A table's game starts, new or taken up again: a saved one is loaded by then,
 * with its own mark. */
void NxCheats_NewGame(bool8 saved);
void NxCheats_Frame(void);
/* The game on the board had a cheat on at some point: no high score. */
bool8 NxCheats_Used(void);

#endif
