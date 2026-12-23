#ifndef FE_COLLECTION_H
#define FE_COLLECTION_H
/*
 * The collection (fe_collection.c): the rooms around the machine and the
 * launching hands, each with what wins it (nx_profile.h) and how far the
 * player is. A screen of the port's own, opened from the title menu's
 * COLLECTION (a row the bridge adds between POKéDEX and OPTIONS: the game's
 * title menu waits underneath, without the keys).
 *
 * The room on the whole screen is the 3D table drawn live from a moment of
 * the Ruby board (nx_room.h), with the game's own camera (Whole machine,
 * the default tilt and zoom: the rooms are made for it).
 */
#include <stdbool.h>
#include <stdint.h>

typedef struct NxGfxTexture NxGfxTexture; /* nx_gfx.h */

void FeCollection_Open(void);
bool FeCollection_IsOpen(void);
/* One frame of input: GBA key bits (bits 10 and 11 the controller's X and
 * Y, 12 and 13 ZL and ZR), newly pressed and held; false once it closed. */
bool FeCollection_Update(uint16_t pressed, uint16_t held);
/* The whole picture into out (width x height). */
void FeCollection_Draw(NxGfxTexture *out, int width, int height);
/* A finger, in the picture's pixels as last drawn: phase 0 down, 1 moved,
 * 2 up. */
void FeCollection_Touch(int phase, float x, float y);
/* Something won and not yet looked at in the collection (the title menu's
 * NEW). */
bool FeCollection_HasNew(void);
/* What is won already the first time this is asked counts as looked at;
 * what is won after it carries NEW until it is looked at (called by the
 * screen as it opens). */
void FeCollection_StartSeen(void);
/* Just won (a game's unlocks, fe_unlock.h): NEW until looked at, even if
 * the screen has never been opened. */
void FeCollection_MarkNew(int kind, int item);

/* For the unlock animation (kind NX_COLL_*, item as nx_profile.h numbers
 * them): */
const char *FeCollection_ItemName(int kind, int item, char *out, size_t size);
void FeCollection_ItemGoal(int kind, int item, char *out, size_t size); /* what wins it */
/* The room as the collection shows the item: a background on its own, a
 * hand pulling the plunger (t: seconds, its pull) in the background in use;
 * intro: where in the board's opening flight the camera is (nx_table.h); a
 * hand is seen the nearer the closer it is to FeCollection_RoomIntro. */
void FeCollection_DrawRoom(int kind, int item, float t, float intro, NxGfxTexture *target);
float FeCollection_RoomIntro(void);

#endif
