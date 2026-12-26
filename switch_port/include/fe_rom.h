#ifndef FE_ROM_H
#define FE_ROM_H
/*
 * The first run's step for the player's ROM (nx_rom.h): asks for it, with a
 * list of folders of our own or the system's (NxPlatform_PickFile), shows how
 * the import goes and what is wrong with a file, and lets it be stopped. Also
 * what is shown while the pictures are made, later (NxPlatform_RecordStart).
 * The Game Boy tables' ROM is asked for with it too, in any build.
 */
#include <stdbool.h>
#include <stdint.h>
#include "fe_step.h"
typedef struct NxGfxTexture NxGfxTexture; /* nx_gfx.h */

typedef enum
{
    FE_ROM_ASK,
    FE_ROM_ASK_AGAIN, /* what there was is damaged */
    FE_ROM_REMAKE,    /* from the ROM's data in game.pack: nothing to ask */
    FE_ROM_PROBLEM,   /* NxRom_Problem, with A to try again and B to leave */
} FeRomStart;

bool FeRom_Active(void);
bool FeRom_ForGameBoy(void); /* the one asked for is theirs */
bool FeRom_Working(void); /* something is under way that is not to be cut */
/* path: a ROM already chosen (rom=PATH), or NULL. first: where the list of
 * folders starts. */
void FeRom_Open(FeRomStart start, const char *path, const char *first);
/* The same for the Game Boy tables' ROM (nx_gameboy.h), which nobody has to
 * have: BACK or QUIT, the player left it. offer: a step of the first run, that
 * says so; else it was asked for from a menu. */
void FeRom_OpenGameBoy(bool offer, const char *first);
/* DONE: the import went well; with FE_ROM_PROBLEM, to try again. */
FeStepResult FeRom_Update(uint16_t pressed);
/* Left from outside: what is under way is stopped, and waited for. */
void FeRom_Close(void);
/* A file given in another way: dropped on the window, chosen in the system's
 * list (path NULL: none, after all). name: what the player calls it. */
void FeRom_Take(const char *path, const char *name);
/* A row of the list tapped. */
void FeRom_Pick(int row);
/* A finger moving over the list: how far from where it began, in the design's
 * units; first: it has just begun to move. */
void FeRom_Drag(float distance, bool first);
void FeRom_Draw(NxGfxTexture *out, int width, int height);

/* The pictures being made: how much of them, 0..1; below 0, no more. */
void FeRom_Pictures(float part);

#endif
