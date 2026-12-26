#ifndef NX_GAMEBOY_H
#define NX_GAMEBOY_H
/*
 * The Red and Blue tables of Pokémon Pinball (Game Boy Color), played by the
 * player's own ROM of that game in mGBA's core, with the whole table in one
 * picture (tools/gb_board/gb_board.h). Optional: without the ROM there is
 * nothing of it.
 *
 * In the data folder:
 *   gameboy.gbc       the ROM: the player's file, checked and copied
 *   gameboy.sav       the cartridge's battery, as an emulator writes it: the high
 *                     scores, the Pokédex and the last game saved
 *   gameboy-games.sav each table's saved game, which in the cartridge are one
 *   gameboy.pic       the two tables' pictures, for the menu
 *
 * Its title and its menus are gone through unseen: a game starts at the table
 * (NxGameBoy_Start) and ends after the ROM's own high scores.
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "nx_rom.h"

typedef struct GbBoard GbBoard;

enum
{
    NX_GB_RED,
    NX_GB_BLUE,
    NX_GB_TABLES,
};

/* ── The ROM ────────────────────────────────────────────────────────────── */

#define NX_GB_ROM_SIZE 0x100000u

/* Reads what there is in the data folder (once, before the rest). */
void NxGameBoy_Init(void);
bool NxGameBoy_Have(void); /* there is a ROM, and it is the right one */
/* From the player's file. It can run in another thread, with the others for the
 * rest: how much is done, to stop it, and what went wrong. */
bool NxGameBoy_Import(const char *path);
float NxGameBoy_Progress(void);
void NxGameBoy_AskStop(bool stop);
const NxRomProblem *NxGameBoy_Problem(void);
/* Its NX_GB_ROM_SIZE bytes; NULL without one. */
const uint8_t *NxGameBoy_Rom(void);
/* A table's picture (NX_GB_PICTURE_*, RGBA, the top row first); NULL: none. */
enum
{
    NX_GB_PICTURE_W = 192,
    NX_GB_PICTURE_H = 280,
};
const uint32_t *NxGameBoy_Picture(int table);

/* ── The battery ────────────────────────────────────────────────────────── */

typedef struct
{
    uint64_t score;
    char name[4];
} NxGameBoyScore;

#define NX_GB_SCORES 5
/* A place (0..4) of a table's high scores: the original's at first. */
bool NxGameBoy_Score(int table, int place, NxGameBoyScore *out);
/* Its Pokédex, by National number from 1 (flags[0] is Bulbasaur's): bit 0 seen,
 * bit 1 caught. false: nothing yet (and all are 0). */
#define NX_GB_DEX 151
bool NxGameBoy_Dex(uint8_t flags[NX_GB_DEX]);
/* A table has a game saved, to go on with. */
bool NxGameBoy_Saved(int table);

/* Writes the battery now, if it is not in its files: it waits for a pause of
 * the game's. Unwritten: the last try failed (it is still here, for another). */
void NxGameBoy_Flush(void);
bool NxGameBoy_Unwritten(void);

/* ── A game ─────────────────────────────────────────────────────────────── */

typedef enum
{
    NX_GB_NONE,    /* no game */
    NX_GB_LOADING, /* on its way to the table: nothing to show yet */
    NX_GB_PLAYING,
    NX_GB_ASKING,  /* the ROM's own screen wants its keys: a list, a name, the scores */
    NX_GB_SAVING,  /* NxGameBoy_Save: on its way out */
    NX_GB_SAVED,   /* over: saved */
    NX_GB_OVER,    /* over: played to its end */
    NX_GB_FAILED,
} NxGameBoyPhase;

/* A new game on a table, or the saved one. audioRate: samples in a second. */
bool NxGameBoy_Start(int table, bool resume, unsigned audioRate);
/* A frame. table: the table's keys, menu: the plain ones, both as the Game
 * Boy's (A, B, Select, Start, Right, Left, Up, Down from bit 0): the phase
 * after the frame before says which are for it. */
NxGameBoyPhase NxGameBoy_Frame(unsigned table, unsigned menu);
NxGameBoyPhase NxGameBoy_Phase(void);
/* On its table (or another stage), and not on the scores after it. */
bool NxGameBoy_CanPause(void);
/* The game's own save, from the next frame on: until NX_GB_SAVED, or
 * NX_GB_ASKING if the game ended before it could be. */
void NxGameBoy_Save(void);
/* Leaves the game as it is, and closes it. */
void NxGameBoy_Stop(void);
uint64_t NxGameBoy_Points(void);
int NxGameBoy_BallsLeft(void); /* with the one in play */
bool NxGameBoy_Rumbles(void);
/* What there is to see. */
const GbBoard *NxGameBoy_Board(void);
/* The table is about to come back (the next ball): white meanwhile. */
bool NxGameBoy_Blank(void);
/* The last frame's sound, 16-bit stereo pairs; how many. */
int NxGameBoy_Audio(int16_t *out, int max);

#endif
