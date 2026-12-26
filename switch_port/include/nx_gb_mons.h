#ifndef NX_GB_MONS_H
#define NX_GB_MONS_H
/*
 * The 151 Pokémon of the Game Boy's Pokémon Pinball and its areas, read from
 * the player's ROM into the shapes Ruby and Sapphire's engine draws: its 4-bit
 * tiles, and palettes of 16 colours (nx_gb_mons.c). Of what is on the Red table,
 * its Pokémon's own sprites too.
 */
#include <stdbool.h>
#include <stdint.h>

enum
{
    GB_MONS = 151,
    GB_WILD = 16, /* of an area's list, each as likely */
    GB_PORTRAIT_SIZE = 0x300, /* 48 x 32 */
    GB_CATCH_SIZE = 0x480,    /* 48 x 48 */
};

/* The old game's areas (constants/map_constants.asm). */
enum
{
    GB_PALLET_TOWN,
    GB_VIRIDIAN_CITY,
    GB_VIRIDIAN_FOREST,
    GB_PEWTER_CITY,
    GB_MT_MOON,
    GB_CERULEAN_CITY,
    GB_VERMILION_SEASIDE,
    GB_VERMILION_STREETS,
    GB_ROCK_MOUNTAIN,
    GB_LAVENDER_TOWN,
    GB_CELADON_CITY,
    GB_CYCLING_ROAD,
    GB_FUCHSIA_CITY,
    GB_SAFARI_ZONE,
    GB_SAFFRON_CITY,
    GB_SEAFOAM_ISLANDS,
    GB_CINNABAR_ISLAND,
    GB_INDIGO_PLATEAU,
    GB_AREAS,
};

/* How one evolves (constants/evolution_type_constants.asm). */
enum
{
    GB_EVOLVES_NOT,
    GB_EVOLVES_THUNDER,
    GB_EVOLVES_MOON,
    GB_EVOLVES_FIRE,
    GB_EVOLVES_LEAF,
    GB_EVOLVES_WATER,
    GB_EVOLVES_LINK,
    GB_EVOLVES_EXPERIENCE,
};

/* By National number, from 1. Its name with the letters the engine has, and spaces. */
void GbMons_Name(const uint8_t *rom, int mon, uint8_t name[10]);
/* What it becomes (0: nothing) and how; Eevee has three (way: 0 to 2). */
int GbMons_Evolution(const uint8_t *rom, int mon, int way, int *how);
/* shadow: the palette with which it is the silhouette of one not uncovered yet. */
void GbMons_Portrait(const uint8_t *rom, int mon, uint8_t tiles[GB_PORTRAIT_SIZE], uint16_t palette[16], uint16_t shadow[16]);
void GbMons_Area(const uint8_t *rom, int area, uint8_t tiles[GB_PORTRAIT_SIZE], uint16_t palette[16]);
/* As it moves on the table to be caught: two standing and one hit. False: the
 * old game has none (it is only met by evolving). */
bool GbMons_Moving(const uint8_t *rom, int mon, uint8_t tiles[3][GB_CATCH_SIZE], uint16_t palette[16]);
/* Those in an area of the Red table or the Blue one, by National number (each has
 * its own areas), its 16 entries; rare: with the three arrows lit. */
const uint8_t *GbMons_Wild(const uint8_t *rom, bool blue, int area, bool rare);

/* ---------- on the tables ---------- */

typedef struct
{
    uint16_t voltorb[3]; /* GB_LOOK_... each */
    uint8_t bellsprout;  /* its mouth, 0 closed to 3 */
    uint8_t staryu;      /* 0 or 1 */
    uint8_t ditto;       /* GB_DITTO_... */
} GbRedLook;

enum { GB_LOOK_HIT, GB_LOOK_STILL, GB_LOOK_SHAKE };
enum { GB_DITTO_SMALL, GB_DITTO_MEDIUM, GB_DITTO_LARGE };

/* The Blue table's. */
typedef struct
{
    uint8_t shellder;           /* just struck, bits */
    uint8_t slowpoke, cloyster; /* 0 to 2, their mouth open */
} GbBlueLook;

/* Drawn on the picture of GbPicture_Table (nx_gb_walls.h). */
void GbPicture_RedPokemon(const uint8_t *rom, const GbRedLook *look, uint16_t *out);
void GbPicture_BluePokemon(const uint8_t *rom, const GbBlueLook *look, uint16_t *out);

/* ---------- shared by the two files ---------- */

enum { GB_CANVAS = 72, GB_CANVAS_X = 24, GB_CANVAS_Y = 32 }; /* where a sprite's own (0, 0) is */

/* One of the game's sprites (data/sprite_frames.asm): 0 clear, or 1 + palette * 4 + colour. */
void GbMons_Sprite(const uint8_t *rom, int sprite, const uint8_t vram[2][0x2000], uint8_t canvas[GB_CANVAS][GB_CANVAS]);

#endif
