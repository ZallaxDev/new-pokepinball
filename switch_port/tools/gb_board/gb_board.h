#ifndef GB_BOARD_H
#define GB_BOARD_H

#include <stdbool.h>
#include <stdint.h>

/*
 * Prototype: the whole table of Pokémon Pinball (Game Boy Color) in one
 * picture, played by the original ROM in an emulator core (mGBA).
 *
 * The game has a table's two halves apart: it loads, runs and draws the one
 * the ball is in. The other is loaded here, by the game's own routine, in a
 * copy of the machine that is thrown away afterwards: the game going on never
 * knows. Both are then drawn from their video memory into one picture.
 */

enum
{
    GB_SCREEN_W = 160,
    GB_SCREEN_H = 144,
    GB_HALF = 136,              /* what the ball's y changes by from a half to the other */
    GB_TABLE_W = 192,           /* the screen and the 32 pixels it scrolls to the launch lane */
    GB_TABLE_H = GB_HALF + 144,
    GB_BAR = 10,                /* the score's rows, at the screen's foot */
};

typedef struct GbBoard
{
    bool table;                       /* a two-half table is up: .picture is it */
    uint32_t picture[GB_TABLE_H][GB_TABLE_W];
    uint32_t screen[GB_SCREEN_H][GB_SCREEN_W]; /* the Game Boy's own, as it was shown */
    int panelY;                       /* its rows from here on are the score's bar, or a panel */
    /* The bar without the sprites that the screen has over it: a ball on its way
     * from the upper half to the lower goes by there, and it is in .picture. */
    uint32_t bar[GB_BAR][GB_SCREEN_W];
    int stage;                        /* the game's wCurrentStage */
    /* The game's own place for the ball, the lower half's GB_HALF further down.
     * On .picture its centre is drawn 1 pixel to the right of it and 15 above. */
    float ballX, ballY;
    bool ballVisible;
    unsigned skipped;                 /* frames of a change of half passed over in this one */
    unsigned copySteps;               /* instructions the copy ran */
} GbBoard;

/* Lets the music go on through a change of half, as in the ROM: it jumps in what
 * is heard. Stopped meanwhile (the default) it does not, but the game then has
 * its slow frames at other moments, and a recorded game would not play the same.
 * Nothing else is written to the game with its own physics. */
extern bool gGbBoardMusicRuns;

/* Ruby and Sapphire's physics (gb_physics.c), for the new mode; off, the
 * Game Boy's own. Read at every frame: to be set before a game. */
extern bool gGbBoardPhysics;

/* savePath: the cartridge's battery, NULL for none. */
bool GbBoard_Open(const char *romPath, const char *savePath, unsigned sampleRate);
void GbBoard_Close(void);
/* One frame. keys: bits A, B, Select, Start, Right, Left, Up, Down. */
void GbBoard_Frame(unsigned keys, GbBoard *out);
/* How many pixels of the live half are not the Game Boy screen's (a test),
 * and the box on that screen they are in. */
unsigned GbBoard_Compare(const GbBoard *board, int box[4]);
/* The frame's sound, 16-bit stereo; returns how many samples (pairs). */
int GbBoard_Audio(int16_t *out, int max);
uint8_t GbBoard_Read(uint16_t address);
void GbBoard_Write(uint16_t address, uint8_t value);

#endif
