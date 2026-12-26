#ifndef FE_MODELS_H
#define FE_MODELS_H
/*
 * The screen for the 3D models that are missing (nx_models_get.h): a button to
 * download them and how it goes, one pack after the other as if they were
 * one. It is a step of the first run, before the game and its renderers are
 * started, and the Game Boy tables' (fe_addgb.h) opens it over a menu; it
 * needs the frontend's kit alone (fe_ui.h).
 */
#include <stdbool.h>
#include <stdint.h>
#include "fe_step.h"
#include "nx_gfx.h"

typedef enum
{
    FE_MODELS_STEP, /* the first run's */
    FE_MODELS_ASK,
    FE_MODELS_GO, /* the download, already asked for */
} FeModelsStart;

/* packs: a bit for each NxModelsPack that is missing. */
void FeModels_Open(FeModelsStart start, unsigned packs);
/* Is it on screen? (its buttons are then what is tapped) */
#ifdef ROM_IMPORT
bool FeModels_Active(void);
#else
static inline bool FeModels_Active(void) { return false; }
#endif
/* One frame: the keys just pressed (NxPlatform_Keys' bits). DONE: all of them
 * are here. QUIT: left without the game's, BACK: without the Game Boy's. */
FeStepResult FeModels_Update(uint16_t pressed);
/* Left from outside: what is under way is stopped, and waited for. */
void FeModels_Close(void);
void FeModels_Draw(NxGfxTexture *out, int width, int height);

#endif
