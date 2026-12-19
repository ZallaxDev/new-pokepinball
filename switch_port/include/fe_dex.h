#ifndef FE_DEX_H
#define FE_DEX_H
/*
 * The Pokédex (fe_dex.c), drawn by fe_menu.c's frame (fe_ui.h's design
 * space) from the game's state.
 */
#include "fe_menu.h"

/* The screen came up again (its animations start over). */
void FeDex_Reset(void);
void FeDex_Draw(const FeMenuState *state);
/* Before each of its frames begins: the 3D model's own picture. */
void FeDex_Prepare(void);
/* Its textures freed (with the frontend's). */
void FeDex_Shutdown(void);

#ifdef ROM_IMPORT
/* The entries made from the ROM, added to game.pack (nx_rom.h). */
bool FeDex_Import(const uint8_t *rom);
#endif

#endif
