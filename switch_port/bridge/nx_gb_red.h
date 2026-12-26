/* The Red and Blue tables of the Game Boy game on Ruby's engine (nx_gb_red.c). */
#ifndef NX_GB_RED_H
#define NX_GB_RED_H

#include "gb_table.h"

/* The menu's: the next game is on this table (GB_TABLE_...), a new one or (with
 * gMain.continueFromSave) its saved one. GB_TABLE_NONE: called off. */
void GbRed_Ask(int table);
/* The table was chosen in the menu, a new game (with the slow ball or not) or its saved
 * one, and it waits there for as long as this says HOLD. first: it was chosen just now. (GO:
 * something else may be put around it by the linker.) */
typedef enum { GB_RED_HOLD, GB_RED_GO, GB_RED_BACK } GbRedStart;
GbRedStart GbRed_MayStart(int table, bool8 first, bool8 fresh, bool8 slow);
/* Asked for, or being played (its bonus boards too). */
bool8 GbRed_Playing(void);
/* Which (GB_TABLE_...). */
int GbRed_Table(void);
/* There is none for a table's walls or a bonus board's: the game ends, saying so. */
void GbRed_NoMemory(const char *what);
/* The old game's ROM, while one of its tables is played. */
const u8 *GbRed_Rom(void);
bool8 GbRed_HasSavedGame(int table);
/* Which table (enum GbTable) the next game to start will be on: what
 * GbTable_Choose does in its first frame, without doing it. */
u8 GbTable_Next(bool8 saved);
/* What Meowth, its coins and the Seel are at (struct GbBonusThing.state, nx_gb_bonus.c). */
enum { MEOWTH_WALKS, MEOWTH_STRUCK, MEOWTH_SITS };
enum { JEWEL_NONE, JEWEL_FLIES, JEWEL_LIES, JEWEL_TAKEN };
enum { SEEL_PEEKS, SEEL_SWIMS, SEEL_RISES, SEEL_SINKS, SEEL_TURNS, SEEL_STRUCK, SEEL_FLEES };
#define TIMES_TICKS 44 /* that what a blow counts for is seen */
/* The tables may be entered soon (each frame of the page where they are chosen): what they
 * need of the ROM is made meanwhile, on another thread (nx_gb_work.h). */
void GbRed_Prepare(void);
/* A part of the bonus boards, if it is not made; FALSE: there are no more. */
bool8 GbBonus_Make(const u8 *rom, int number);
/* On a bonus board (nx_gb_bonus.c): whose it is, its National number. */
int GbBonus_Species(void);
/* What was saved of one can be gone on with: none of its numbers is out of its table. */
bool8 GbBonus_IsSound(const struct GbBonusState *bonus);
/* The corner of one of the 31, in the old game's pixels. */
void GbBonus_DiglettAt(int i, s16 *x, s16 *y);
/* For the tests: a blow to the next thing that takes one, and its state in the log. */
void GbBonus_Strike(void);
void GbBonus_Nearly(void);
void GbBonus_Log(void);
/* The same of a table: a blow on a side's Diglett, its state, and who comes of 1,600 catches. */
void GbRed_StrikeDiglett(int side);
void GbRed_Log(void);
void GbRed_LogWild(void);
/* What the ball does at a cell of its walls (nx_gb_walls.h): whether it touches. */
s16 GbRed_Bounce(u16 cell, u16 *collisionAngle);
void GbRed_FreeBall(void); // once a tick: a ball that cannot leave its place is pushed
/* It is being saved: what the engine's own saved game has no place for. */
void GbRed_GameSaved(void);
/* A table's NUM_HIGH_SCORES best (GbTable_KeepScores writes the last asked for, once changed). */
struct HighScoreEntry *GbRed_Scores(int table);
/* The table as the classic mode shows it, its lights included; NULL: another's. */
const u16 *GbRed_Picture(void);

#endif
