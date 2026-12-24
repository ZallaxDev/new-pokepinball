#ifndef NX_PROFILE_H
#define NX_PROFILE_H

#include <stdbool.h>
#include <stdint.h>

/*
 * The collection's progress: profile.dat in the data
 * folder, apart from the GBA save. What it holds is read from the game's
 * state by the bridge (bridge/nx_profile_bridge.c), the game left as it is;
 * what it unlocks follows the objectives' table at the top of nx_profile.c
 * (its figures are still to be tuned).
 *
 * Made the first time from what the save already has: its caught species
 * and the player's own high scores. Games in either mode count; games with
 * debug actions (PINBALL_DEBUG, an input script) and practice on a bonus
 * board from its own menu do not. save=0 neither reads nor writes it.
 */

/* The bonus boards whose clearing is an objective. */
enum
{
    NX_BONUS_DUSCLOPS,
    NX_BONUS_KECLEON,
    NX_BONUS_SPHEAL,
    NX_BONUS_KYOGRE,
    NX_BONUS_GROUDON,
    NX_BONUS_RAYQUAZA,
    NX_BONUS_COUNT
};

/* Backgrounds: the first ones are the options' own (NX_BG_*, nx_settings.h). */
enum
{
    NX_COLL_BG_BLACK, /* "no background": always there */
    NX_COLL_BG_ARCADE,
    NX_COLL_BG_BEACH,
    NX_COLL_BG_NIGHT,
    NX_COLL_BG_NEON,
    NX_COLL_BG_TRAINER,
    NX_COLL_BG_MANOR,
    NX_COLL_BG_SAFARI,
    NX_COLL_BG_ICE,
    NX_COLL_BG_TRENCH,
    NX_COLL_BG_VOLCANO,
    NX_COLL_BG_SKY_PILLAR,
    NX_COLL_BG_HALL_OF_FAME,
    NX_COLL_BG_LITTLEROOT, /* always last (absent from a build without its data: NxProfile_Items) */
    NX_COLL_BG_COUNT
};

/* Hands: the usual one, then one per generation up to the seventh. */
enum
{
    NX_HAND_TODAY,
    NX_HAND_GEN1,
    NX_HAND_GEN2,
    NX_HAND_GEN3,
    NX_HAND_GEN4,
    NX_HAND_GEN5,
    NX_HAND_GEN6,
    NX_HAND_GEN7,
    NX_HAND_COUNT
};

enum { NX_COLL_BACKGROUND, NX_COLL_HAND, NX_COLL_KIND_COUNT };

/* What an item asks for. */
enum
{
    NX_OBJ_START,   /* there from the start */
    NX_OBJ_SPECIES, /* different species caught */
    NX_OBJ_SCORE,   /* points in one game, either table */
    NX_OBJ_BONUS,   /* a bonus board cleared (which: NxObjective.bonus) */
    NX_OBJ_OTHERS,  /* every other item of its kind unlocked */
};

typedef struct
{
    int type;          /* NX_OBJ_* */
    int bonus;         /* NX_BONUS_*, for NX_OBJ_BONUS */
    uint64_t target;   /* species, points, other items, or 1 */
    uint64_t progress; /* how far the player is, up to target */
} NxObjective;

/* ── Questions (the collection screen, the unlock animation) ─────────── */

int NxProfile_Species(void);              /* different species caught */
bool NxProfile_Caught(int species);       /* the game's species number */
uint64_t NxProfile_BestScore(int field);  /* 0 Ruby, 1 Sapphire, -1 either */
bool NxProfile_BonusCleared(int bonus);

/* NX_HAND_COUNT; NX_COLL_BG_COUNT (one fewer only in a build made without
 * Littleroot's data, which then lists no Littleroot at all). */
int NxProfile_Items(int kind);
bool NxProfile_Unlocked(int kind, int item);
NxObjective NxProfile_Objective(int kind, int item);
/* Unlocked since last asked (for an animation after Game Over): one at a
 * time, in the collection's order; false when none is left. Each is given once. What the
 * save already had when the profile was made is not given. */
bool NxProfile_TakeUnlock(int *kind, int *item);

/* ── Kept up by the bridge ────────────────────────────────────────────── */

/* Read profile.dat (once). False: none yet, NxProfile_Import makes it. */
bool NxProfile_Load(void);
/* This run reads it and never writes it (debug actions, a script). */
void NxProfile_ReadOnly(void);
typedef struct
{
    uint8_t caught[32]; /* a bit per species */
    uint64_t best[2];   /* the player's best high score on each table */
} NxProfileImport;
void NxProfile_Import(const NxProfileImport *save);

void NxProfile_AddSpecies(int species);
/* The game's score now (live: kept in memory, written at the next Flush
 * with force, as at a game's end). */
void NxProfile_Score(int field, uint64_t score);
void NxProfile_ClearBonus(int bonus);
void NxProfile_SphealResults(unsigned spheal, unsigned balls);
void NxProfile_GameOver(bool classic);

/* A ball in play: changes wait for a forced Flush (pause, the game's end,
 * a board change), so that writing never stops a ball. */
void NxProfile_Playing(bool playing);
/* Written if changed (force: also during play, and a new best score),
 * atomically. */
void NxProfile_Flush(bool force);

#endif
