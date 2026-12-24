#ifndef FE_UPDATE_H
#define FE_UPDATE_H
/*
 * The updates' screen (fe_update.c): that there is a new version of the game,
 * how it comes and its installing (nx_update.h). It opens once by itself over
 * the title menu for each new version, and from the options' Updates. The
 * game waits underneath without the keys, as with the collection. Drawn on
 * the first run's card (fe_step.h). What the last update changed (fe_news.h)
 * goes through here too, before it, in every build.
 */
#include <stdbool.h>
#include <stdint.h>

#include "fe_news.h"

typedef struct NxGfxTexture NxGfxTexture; /* nx_gfx.h */

#ifdef ROM_IMPORT

/* From the options: it looks for one, if none is known. */
void FeUpdate_Open(void);
/* Each frame the title menu takes keys: open if there is something to say. */
bool FeUpdate_Offer(void);
bool FeUpdate_IsOpen(void);
/* One frame of input, GBA key bits newly pressed and held; false once it closed. */
bool FeUpdate_Update(uint16_t pressed, uint16_t held);
void FeUpdate_Draw(NxGfxTexture *out, int width, int height);

#else /* (a build that is not given out has no updates, only the news) */

static inline bool FeUpdate_Offer(void) { return FeNews_Offer(); }
static inline bool FeUpdate_IsOpen(void) { return FeNews_IsOpen(); }
static inline bool FeUpdate_Update(uint16_t pressed, uint16_t held) { return FeNews_Update(pressed, held); }
static inline void FeUpdate_Draw(NxGfxTexture *out, int width, int height) { (void)out, (void)width, (void)height; }

#endif
#endif
