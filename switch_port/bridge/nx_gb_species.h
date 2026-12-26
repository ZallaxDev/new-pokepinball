#ifndef NX_GB_SPECIES_H
#define NX_GB_SPECIES_H
/* The 151 of the Game Boy tables for the bridge's own code (nx_gb_species.c);
 * what the engine asks for is in include/gb_table.h. */
#include "gb_table.h"

void GbSpecies_Load(const u8 *rom);
/* Which have been met (bit 0) and caught (bit 1), by National number from 1: as
 * they were saved, with or without a table loaded. */
void GbSpecies_ReadDex(u8 flags[GB_SPECIES_COUNT]);
/* The same as SPECIES_DEX_... (unseen, seen or caught), as a game would start
 * from it now; and the collection made that one, which writes it. */
void GbSpecies_StartDex(u8 dex[GB_SPECIES_COUNT]);
void GbSpecies_SetDex(const u8 dex[GB_SPECIES_COUNT]);
/* The same Pokémon in Ruby and Sapphire's numbers, or SPECIES_NONE. */
s16 GbSpecies_InRuby(int species);

#endif
