#ifndef FE_NEWS_H
#define FE_NEWS_H
/*
 * What has changed (fe_news.c): the first time the game starts in a newer
 * version, a window over the title menu with the few changes a player notices,
 * and again from the options. The texts are in the program, a file for each
 * version (texts/news/VERSION.txt, which says how they are written);
 * scripts/texts.py makes kFeNews of them and stops a build whose version has none.
 *
 * It opens and closes through fe_update.h, as the updates' screen does.
 */
#include <stdbool.h>
#include <stdint.h>

typedef struct NxGfxTexture NxGfxTexture; /* nx_gfx.h */

/* From the options: this version's changes, and those before it. */
void FeNews_Open(void);
/* Each frame the title menu takes keys: opens if the last version played is
 * older than this one, and keeps that this one has been. */
bool FeNews_Offer(void);
bool FeNews_IsOpen(void);
/* One frame of input, GBA key bits newly pressed and held; false once it closed. */
bool FeNews_Update(uint16_t pressed, uint16_t held);
/* A list higher than the window moves: by the mouse's wheel (notches, up is
 * more than 0), and by a finger, distance down from where it was put (design
 * units; first: it starts to move), until it is let go. */
void FeNews_Wheel(float notches);
void FeNews_Drag(float distance, bool first);
void FeNews_LetGo(void);
/* Over what is drawn on out. */
void FeNews_Draw(NxGfxTexture *out, int width, int height);

#endif
