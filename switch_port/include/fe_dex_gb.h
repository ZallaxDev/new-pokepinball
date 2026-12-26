#ifndef FE_DEX_GB_H
#define FE_DEX_GB_H
/*
 * The Pokédex's second collection: the 151 Pokémon of the Game Boy's Pokémon
 * Pinball (the Red and Blue tables), from the player's own ROM of it. The
 * screen is the Pokédex's (fe_dex.c), with a selector over its list while
 * there is a ROM; without one it is as it always was.
 *
 * The part that has the ROM and the save calls these two, whenever it wants:
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define FE_DEX_GB_COUNT 151

/* The whole ROM (SHA-1 9402014d14969432142abfde728c6f1a10ee4dac: whoever
 * reads the file checks that). What the Pokédex needs is copied: rom can be
 * freed. NULL: there is none any more. False, and none: it is not that ROM. */
bool FeDexGb_SetRom(const uint8_t *rom, size_t size);
/* What is known of each, by National number from 1, as the game keeps it at
 * wPokedexFlags (0xD962): bit 0 seen, bit 1 caught, FE_DEX_GB_COUNT
 * bytes. Copied; all unseen until the first call, and with NULL. */
void FeDexGb_SetFlags(const uint8_t *flags);

/* To try it without either: PINBALL_GB_DEX=FILE is the ROM, and
 * PINBALL_GB_DEX_FLAGS none, some (every state), all, or a file of 151 bytes. */

/* ---------- for the screen (fe_dex.c) ---------- */

struct FeDexEntry; /* fe_dex.h */

bool FeDexGb_Available(void);
/* How many the list has: Mew only once met, as in the game. */
int FeDexGb_Count(void);
uint8_t FeDexGb_Flags(int index);
const struct FeDexEntry *FeDexGb_Entry(int index);
/* Its picture in the game's own Pokédex, or its shape when only seen
 * (transparent round it): 48 x 32 RGBA. */
void FeDexGb_Portrait(int index, bool shape, uint8_t rgba[48 * 32 * 4]);

/* ---------- its list, while it is the one on screen ---------- */

bool FeDexGb_Shown(void);
void FeDexGb_Show(bool shown);
/* The screen opens: from the first one (the collection stays the one shown last). */
void FeDexGb_Open(void);
int FeDexGb_Selected(void);
bool FeDexGb_Reading(void); /* the entry's text is open */
/* Chosen at once (the touch list); false: it was, or cannot be now. */
bool FeDexGb_Select(int index);

enum
{
    FE_DEX_GB_NOTHING,
    FE_DEX_GB_MOVED,
    FE_DEX_GB_OPENED,
    FE_DEX_GB_CLOSED,
    FE_DEX_GB_REFUSED, /* A on one not caught */
    FE_DEX_GB_LEAVE,   /* B on the list */
};
/* A frame of keys (NX_KEY_*): the list moves as the other collection's. */
int FeDexGb_Keys(uint16_t pressed, uint16_t held);

/* ---------- the game's side (bridge/nx_frontend_bridge.c) ---------- */

/* A tap on the selector: 0 Ruby and Sapphire, 1 Red and Blue. */
void NxFrontend_DexCollection(int collection);
/* The game's keys on the Pokédex, every frame: L and R change the collection,
 * and while the second one is up the game waits without the rest. */
uint16_t NxFrontend_DexKeys(uint16_t keys, uint16_t pressed);

#endif
