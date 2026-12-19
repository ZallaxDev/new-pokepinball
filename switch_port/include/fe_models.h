#ifndef FE_MODELS_H
#define FE_MODELS_H
/*
 * The first run's step for the 3D models (nx_models_get.h): a button to
 * download them and how it goes. It runs before the game and its renderers
 * are started, on the frontend's kit alone (fe_ui.h).
 */
#include <stdbool.h>
#include <stdint.h>
#include "fe_step.h"
#include "nx_gfx.h"

/* copyTo: the folder to say for copying the file by hand; NULL: not said. */
void FeModels_Open(const char *copyTo);
/* Is it on screen? (its buttons are then what is tapped) */
#ifdef ROM_IMPORT
bool FeModels_Active(void);
#else
static inline bool FeModels_Active(void) { return false; }
#endif
/* One frame: the keys just pressed (NxPlatform_Keys' bits). */
FeStepResult FeModels_Update(uint16_t pressed);
void FeModels_Draw(NxGfxTexture *out, int width, int height);

#endif
