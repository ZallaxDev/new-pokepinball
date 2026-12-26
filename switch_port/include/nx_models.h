/*
 * models.pack: the 3D Pokémon, apart from the program. A build carries it or,
 * made with ROM_DATA=import, gets it on the first run (nx_models_get.h).
 * models-gb.pack: those that only the Game Boy's tables use. Nothing stops
 * without it: an entry of its is then not there, as if it had no model. Each
 * entry is read when it is needed, most of them ahead of that by a thread, so
 * that no frame waits for the disk. scripts/models_pack.py makes it and has
 * its format.
 */
#ifndef NX_MODELS_H
#define NX_MODELS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

/* Finds the pack and reads its table. False: there is none, or it is not
 * whole. Called again, it looks again. */
bool NxModels_Open(void);
/* The Game Boy tables', after it and at any time: true, it is in use. Asked
 * again it costs nothing, unless something in it has turned out damaged. */
bool NxModels_OpenGameBoy(void);
/* It is in use, and good as far as it is known. */
bool NxModels_HasGameBoy(void);
/* What was read of an entry in pieces is not good: its pack is damaged. */
void NxModels_EntryDamaged(const char *name);
/* Another number when what is in the packs may be other than before. */
unsigned NxModels_Generation(void);
void NxModels_Close(void);
/* A whole entry, unpacked and checked: free() it. NULL: there is none good. */
void *NxModels_Load(const char *name, size_t *size);
/* An entry as it is in the file, to read in pieces: the file, its position at
 * the entry's start. fclose() it. */
FILE *NxModels_OpenEntry(const char *name);

/* These will be needed soon: the thread reads them if it is free, so ask in
 * every frame until then. A species of the game's, a NX_BOSS_*. */
void NxModels_ExpectCatch(unsigned species);
void NxModels_ExpectBoss(unsigned boss);

#endif
