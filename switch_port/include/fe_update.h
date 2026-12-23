#ifndef FE_UPDATE_H
#define FE_UPDATE_H
/*
 * The updates' screen (fe_update.c): that there is a new version of the game,
 * how it comes and its installing (nx_update.h). It opens once by itself over
 * the title menu for each new version, and from the options' Updates. The
 * game waits underneath without the keys, as with the collection. Drawn on
 * the first run's card (fe_step.h).
 */
#include <stdbool.h>
#include <stdint.h>

typedef struct NxGfxTexture NxGfxTexture; /* nx_gfx.h */

#ifdef ROM_IMPORT

/* From the options: it looks for one, if none is known. */
void FeUpdate_Open(void);
/* Each frame the title menu takes keys: open if there is something to say. */
bool FeUpdate_Offer(void);
bool FeUpdate_IsOpen(void);
/* One frame of input, GBA key bits newly pressed; false once it closed. */
bool FeUpdate_Update(uint16_t pressed);
void FeUpdate_Draw(NxGfxTexture *out, int width, int height);

#else /* (a build that is not given out has no updates) */

static inline bool FeUpdate_Offer(void) { return false; }
static inline bool FeUpdate_IsOpen(void) { return false; }
static inline bool FeUpdate_Update(uint16_t pressed) { return (void)pressed, false; }
static inline void FeUpdate_Draw(NxGfxTexture *out, int width, int height) { (void)out, (void)width, (void)height; }

#endif
#endif
