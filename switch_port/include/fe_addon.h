#ifndef FE_ADDON_H
#define FE_ADDON_H
/*
 * Where a build may put screens of its own beside the game's: a tab in the
 * options, a second list in the high scores, a row at the end of a game, and
 * whole screens or notices over the rest. The build says FE_ADDON and links
 * the functions; without it each one is nothing, and the screens are the
 * game's alone. No game headers.
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "fe_menu.h"

typedef struct
{
    float x, y, w, h; /* design units (fe_ui.h) */
} FeAddonBox;

/* The high scores' picture: where its parts go, and what the add-on changes. */
typedef struct
{
    float tabsX, tabsY, tabW; /* the two boards' tabs */
    float top, rowH, firstH;  /* the table */
    bool theirs;              /* the add-on draws the table and the prompts (FeAddon_ScoresDraw) */
    int more, board[2];       /* tabs after Sapphire's, and whose (2 Red, 3 Blue): all the tabs' keys and touches are the add-on's then */
    float on;                 /* how far the screen is into them, from Sapphire's (0) */
} FeAddonScores;

#ifdef FE_ADDON

/* ---- whole screens, dialogs and notices ---- */

/* One of its screens or dialogs takes every key and touch. */
bool FeAddon_IsOpen(void);
/* A whole screen of its own: nothing else is seen. */
bool FeAddon_Covers(void);
/* Its keys, while the options are what runs it (they call this themselves). */
void FeAddon_Update(uint16_t pressed, uint16_t held);
/* The game's keys (NxPlatform_Keys' bits), before it has them: true, none is
 * the game's now; else it may have taken some out. */
bool FeAddon_Keys(uint16_t *keys, uint16_t *pressed);
/* true: it drew the whole picture. */
bool FeAddon_Draw(NxGfxTexture *out, int width, int height);
/* Over whatever the picture has. */
void FeAddon_DrawOver(NxGfxTexture *out, int width, int height);
/* A finger (NX_TOUCH_*, picture pixels). As it goes down, true: it is the
 * add-on's until it lifts. */
bool FeAddon_Touch(int phase, float x, float y);
/* The keyboard writes a text: its letters are no buttons. */
bool FeAddon_Typing(void);
/* An SDL_Event, before the game's own look at it; x, y: the mouse, in picture
 * pixels, when it is one of the mouse's. true: it was for the add-on. */
bool FeAddon_Event(const void *event, float x, float y);

/* ---- the options' tab, the last one ---- */

#define FE_ADDON_TABS 1
const char *FeAddon_TabName(void);
void FeAddon_TabIcon(float x, float y, float size, float r, float g, float b);
/* true: the options do nothing more with these keys. */
bool FeAddon_TabKeys(uint16_t pressed, uint16_t repeated);
/* since: when the tab was chosen; preview.w 0: there is no room for one. */
void FeAddon_TabDraw(FeAddonBox list, FeAddonBox help, FeAddonBox preview, float since, bool overlay, float alpha);

/* ---- the high scores ---- */

void FeAddon_ScoresPlace(const FeMenuState *state, FeAddonScores *place);
void FeAddon_ScoresDraw(const FeMenuState *state, const FeAddonScores *place, float alpha);
/* true: it drew the prompts. */
bool FeAddon_ScoresPrompts(const FeMenuState *state, float alpha);

/* ---- a game ---- */

/* How much taller the end's panel is (0: as it is), and what goes there. */
float FeAddon_OverRoom(void);
void FeAddon_OverDraw(float cx, float cy, float w, float alpha);
bool FeAddon_OverPrompts(float alpha);
/* What the pause says of "save and quit", or NULL: what it always says. */
const char *FeAddon_SaveHelp(void);

#else

static inline bool FeAddon_IsOpen(void) { return false; }
static inline bool FeAddon_Covers(void) { return false; }
static inline void FeAddon_Update(uint16_t pressed, uint16_t held) { (void)pressed, (void)held; }
static inline bool FeAddon_Keys(uint16_t *keys, uint16_t *pressed) { (void)keys, (void)pressed; return false; }
static inline bool FeAddon_Draw(NxGfxTexture *out, int width, int height) { (void)out, (void)width, (void)height; return false; }
static inline void FeAddon_DrawOver(NxGfxTexture *out, int width, int height) { (void)out, (void)width, (void)height; }
static inline bool FeAddon_Touch(int phase, float x, float y) { (void)phase, (void)x, (void)y; return false; }
static inline bool FeAddon_Typing(void) { return false; }

#define FE_ADDON_TABS 0
static inline const char *FeAddon_TabName(void) { return ""; }
static inline void FeAddon_TabIcon(float x, float y, float size, float r, float g, float b) { (void)x, (void)y, (void)size, (void)r, (void)g, (void)b; }
static inline bool FeAddon_TabKeys(uint16_t pressed, uint16_t repeated) { (void)pressed, (void)repeated; return false; }
static inline void FeAddon_TabDraw(FeAddonBox list, FeAddonBox help, FeAddonBox preview, float since, bool overlay, float alpha) { (void)list, (void)help, (void)preview, (void)since, (void)overlay, (void)alpha; }

static inline void FeAddon_ScoresPlace(const FeMenuState *state, FeAddonScores *place) { (void)state, (void)place; }
static inline void FeAddon_ScoresDraw(const FeMenuState *state, const FeAddonScores *place, float alpha) { (void)state, (void)place, (void)alpha; }
static inline bool FeAddon_ScoresPrompts(const FeMenuState *state, float alpha) { (void)state, (void)alpha; return false; }

static inline float FeAddon_OverRoom(void) { return 0; }
static inline void FeAddon_OverDraw(float cx, float cy, float w, float alpha) { (void)cx, (void)cy, (void)w, (void)alpha; }
static inline bool FeAddon_OverPrompts(float alpha) { (void)alpha; return false; }
static inline const char *FeAddon_SaveHelp(void) { return NULL; }

#endif
#endif
