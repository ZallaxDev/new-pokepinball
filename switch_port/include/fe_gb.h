#ifndef FE_GB_H
#define FE_GB_H
/* The Pokémon and the areas of the Game Boy tables on the frontend's screens:
 * where a species or an area is asked for, theirs have numbers of their own. */
#include <stdbool.h>

enum
{
    FE_GB_AREAS = 100,    /* + the old game's area (nx_gb_mons.h) */
    FE_GB_SPECIES = 1000, /* + its National number minus 1 */
    FE_GB_SPECIES_END = FE_GB_SPECIES + 151,
};

/* One of theirs in Ruby and Sapphire's numbers, or -1 if it is not in that game. */
int NxFrontend_GbInRuby(int species);
/* Its name, as the player's ROM has it, in small letters. */
const char *NxFrontend_GbName(int species);

#endif
