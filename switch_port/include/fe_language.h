#ifndef FE_LANGUAGE_H
#define FE_LANGUAGE_H
/*
 * The first run's language list, with the system's already chosen. The whole
 * screen is in the language of the chosen row (gNxSettings.language, which is
 * saved only once the player goes on).
 */
#include <stdbool.h>
#include <stdint.h>
#include "fe_step.h"
#include "nx_gfx.h"

#ifdef ROM_IMPORT
bool FeLanguage_Active(void);
#else
static inline bool FeLanguage_Active(void) { return false; }
#endif
void FeLanguage_Open(void);
/* One frame: the keys just pressed (NxPlatform_Keys' bits). */
FeStepResult FeLanguage_Update(uint16_t pressed);
/* A row tapped (FE_HIT_ROW). */
void FeLanguage_Pick(int row);
void FeLanguage_Draw(NxGfxTexture *out, int width, int height);

#endif
