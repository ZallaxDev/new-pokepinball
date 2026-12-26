#ifndef NX_RED_TABLE_H
#define NX_RED_TABLE_H

#include <stdbool.h>
#include <stdint.h>

/* The Red and Blue tables of the Game Boy's Pokémon Pinball, as the renderer
 * (src/nx_red_draw.h) is told of them each frame. Each is played by the engine as
 * a table on the Ruby board: ball, flippers, launcher, portrait and visitors
 * are told as Ruby's; here is what only this table has
 * (bridge/nx_red_table_bridge.h fills it). */

/* NxTableState.table: after the game's own eight. */
#define NX_TABLE_GB_RED 8
#define NX_TABLE_GB_BLUE 9
/* Their bonus boards. */
#define NX_TABLE_GB_DIGLETT 10
#define NX_TABLE_GB_GENGAR 11
#define NX_TABLE_GB_MEWTWO 12
#define NX_TABLE_GB_MEOWTH 13
#define NX_TABLE_GB_SEEL 14
#define NX_TABLE_COUNT 15

enum { NX_GB_DITTO_MIDDLE, NX_GB_DITTO_LARGE, NX_GB_DITTO_SMALL };

typedef struct
{
    bool roof;       /* the three shutters over the Voltorb are up */
    bool flap;       /* the crescent's way is shut on the right */
    bool lane;       /* the launch lane's end is open */
    uint8_t ditto;   /* NX_GB_DITTO_* */
    uint8_t charge;  /* Pikachu's, 0 .. 15 */
    uint8_t upgrade; /* the lit ones of the three, bits */
    uint16_t arrows; /* the lit ones of the nine: left, right, inner */
    uint8_t cave;    /* the lit ones of the four */
    uint8_t slot;    /* its two lids: 0 shut, 1 half open, 2 open */
    bool picture;    /* there is one in the frame */
    uint8_t balls[3]; /* the three lamps under the picture: 0 off, 1 lit, a Poké Ball;
                         2 and 3 the same for catching, 4 and 5 for evolving */
    uint8_t digits[2]; /* the bonus multiplier's */
    bool saver, again; /* the ball comes back; there is one more to play */
    float plunger; /* how far down it is drawn, board pixels: the ball goes with it */
    uint8_t struck;  /* just hit, bits: the three Voltorb, Staryu, the left Diglett, the right;
                        on Blue the three Shellder, Poliwag's button is in,
                        and it is lit */
    /* Blue's own. */
    uint8_t field;      /* where the field between its channels pushes: 0 up, 1 right, 2 down, 3 left */
    uint8_t count[2];   /* the figure that is lit over Poliwag and under Psyduck, 0 none */
    uint8_t steady[2];  /* how many of the three each side has counted */
    uint8_t balloon;    /* what Psyduck thinks: 0 "...", 1 "?", 2 "!!" */
} NxGbRed;

/* A bonus board's (bridge/nx_gb_bonus_bridge.h). Its Pokémon are among
 * NxTableState.bosses. */
typedef struct
{
    bool closed;      /* the way in */
    bool gravestones; /* they are there */
    bool burrow;      /* Dugtrio's hole is */
    struct
    {
        float x, y;   /* board pixels */
        float size;   /* 0 none .. 1 */
        float burst;  /* 0 .. 1, struck: it goes in a flash */
    } orbs[6];
    uint8_t meter;    /* Meowth's and Seel's: how many of the 20 are lit */
    struct
    {
        float x, y, z;
        float turn, tumble; /* as it flies */
        uint8_t count;    /* 0 none, 1 one coin, 2 two: down, or nearly */
        bool down;
        float burst;      /* 0 .. 1, taken: a star */
    } coins[6];
    struct
    {
        float x, y;
        float level;      /* 0 none .. 1: the rings round a head that is out */
        float splash;     /* 0 .. 1, of the water thrown up; 0 and 1 none */
    } waters[3];
    uint16_t times;       /* what the last blow counted for, over it; 0 none */
    float timesX, timesY, timesAge; /* and since when, 0 .. 1 */
} NxGbBonus;

#endif
