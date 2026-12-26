/*
 * The game's data from the player's own ROM (a build made with
 * ROM_DATA=import, which carries none of it; ROM_IMPORT is defined there).
 * The first run is given the ROM (fe_rom.h asks for it, or rom=PATH), checks it
 * and writes game.pack in the data folder; the next ones only read that. The
 * ROM is not kept.
 * It is done in two parts, each kept once it is whole: the ROM's data and what
 * is made from it alone (NxRom_Import); then, with the 3D models there, the
 * intro's and the boards' pictures (NxRom_AddPictures, bridge/nx_rom_record.c).
 *
 * The game's data objects are linked with their bytes taken out
 * (scripts/rom_split.py), only their pointers left; their recipes, below, say
 * which bytes of the ROM go back where.
 */
#ifndef NX_ROM_H
#define NX_ROM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#define NX_ROM_SIZE 0x800000u

/* What scripts/rom_split.py writes for each data file (gRomRecipe_*). */
typedef struct
{
    uint32_t at, rom, size; /* bytes into the part, where they are in the ROM, how many */
} NxRomRun;

typedef struct
{
    uint8_t *data;
    const NxRomRun *runs;
    uint32_t count, zero;
} NxRomPart;

typedef struct
{
    uint32_t rom, size; /* the ROM's range the file is: all of it goes in game.pack, used here or not */
    uint32_t parts, zero;
    NxRomPart part[];
} NxRomRecipe;

/* What went wrong, for the player (fe_rom.c has the texts); the Game
 * Boy tables' ROM too (nx_gameboy.h). */
typedef enum
{
    NX_ROM_FINE,
    NX_ROM_STOPPED,  /* NxRom_AskStop */
    /* The file they chose: */
    NX_ROM_NOT_GAME,
    NX_ROM_REGION,   /* another region's: its code */
    NX_ROM_CUT,      /* shorter than the original: its size */
    NX_ROM_LONG,
    NX_ROM_CHANGED,
    NX_ROM_ZIP,
    NX_ROM_UNOPENED,
    NX_ROM_UNREAD,
    /* The machine: */
    NX_ROM_SPACE,
    NX_ROM_FOLDER,   /* the data folder cannot be written */
    NX_ROM_MEMORY,
    NX_ROM_APPLET,   /* Switch: opened from the album, with little memory */
    NX_ROM_PACK,     /* game.pack is there and cannot be opened */
    NX_ROM_FAILED,
} NxRomError;

typedef struct
{
    NxRomError error;
    char region[5];
    uint32_t size;
    int room; /* NX_ROM_SPACE: the MB that have to be free; 0: as for a ROM that is imported */
} NxRomProblem;

#define NX_ROM_CHECKED .12f /* of an import's progress, its file being read */

#ifdef ROM_IMPORT

/* The last one; the log says more. */
const NxRomProblem *NxRom_Problem(void);

typedef enum
{
    NX_ROM_READY,    /* the game's data is filled */
    NX_ROM_PICTURES, /* the same, and the pictures are still to be made */
    NX_ROM_AGAIN,    /* another version's: NxRom_Import(NULL) */
    NX_ROM_NEEDED,   /* there is none: the player's ROM is needed */
    NX_ROM_DAMAGED,  /* there is one that cannot be used: needed too */
    NX_ROM_PROBLEM,
} NxRomState;

/* Fills the game's data from game.pack, if it is good. Nothing of the game may
 * run before that, or NxRom_Import, has gone well. */
NxRomState NxRom_LoadPack(void);
/* Makes game.pack from the ROM at a path, or (NULL) from the ROM's data in the
 * one there is, and fills the game's data. It takes a while: it can run in
 * another thread, the two below being for the rest. After a failure it can be
 * called again. */
bool NxRom_Import(const char *romPath);
float NxRom_Progress(void); /* 0..1; up to NX_ROM_CHECKED it is the file's */
void NxRom_AskStop(bool stop); /* false: before the next one starts */
/* The pictures' part, before NxRom_Finish. */
bool NxRom_AddPictures(void);
/* There are pictures, but not one that can be made since: all again. False:
 * there is nothing to make. For before NxRom_AddPictures. */
bool NxRom_RemakePictures(void);
void NxRom_DropPictures(void); /* they did not go well: NxRom_Problem */

/* The ROM's data at its offsets (NX_ROM_SIZE bytes, zeros where the game's
 * code and the gaps were) during an import; NULL with none. */
const uint8_t *NxRom_Data(void);
/* An entry added in one call, or begun and written in pieces. */
bool NxRom_Add(const char *name, const void *data, size_t size);
bool NxRom_Begin(const char *name);
bool NxRom_Write(const void *data, size_t size);
bool NxRom_End(void);
/* The pack checked and closed, and what was added now part of it. Cut short at
 * any point before, that part is made again. */
bool NxRom_Finish(void);

/* An entry of game.pack, read whole and checked (free() it), or opened for
 * reading from its start (fclose() it; the file goes on past its end). */
void *NxRom_Load(const char *name, size_t *size);
FILE *NxRom_Open(const char *name);
/* NxRom_Load gave no good entry: tells the player why and ends. If the pack is
 * damaged, the next start makes it again from the ROM's data in it, if that
 * is good. */
void NxRom_LoadFailed(void) __attribute__((noreturn));

#endif
#endif
