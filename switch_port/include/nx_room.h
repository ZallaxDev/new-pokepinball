#ifndef NX_ROOM_H
#define NX_ROOM_H
/*
 * A moment of the Ruby board kept to draw the 3D table again away from a
 * game (the collection's rooms, fe_collection.c): the board frame and table
 * state as the renderer reads them (nx_table.h), with copies of the GBA
 * memory they point to. room.pack holds one, recorded with the board
 * pictures of the field select (scripts/menu_boards.sh, or on the device by
 * bridge/nx_rom_record.c): it is the game's art, as boards.pack is.
 *
 * Written as this build lays the structs out, its sizes in the header: a
 * build that lays them out otherwise does not read it.
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "nx_table.h"

/* The moment as bytes (malloc'd, NULL if it cannot be): room.pack's. */
uint8_t *NxRoom_Pack(const NxBoardFrame *frame, const NxTableState *state, size_t *size);
/* room.pack read (once); false: none or not readable. */
bool NxRoom_Load(void);
const NxBoardFrame *NxRoom_Frame(void);
/* Kept by the reader: its copy may be changed (the hand's pull). */
NxTableState *NxRoom_State(void);
void NxRoom_Free(void);

#endif
