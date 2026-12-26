#ifndef FE_ADDGB_H
#define FE_ADDGB_H
/*
 * Adding the Game Boy tables (nx_gameboy.h) to a game that is already played:
 * their ROM, asked for with fe_rom.h, and then their 3D models, if they are
 * missing, with fe_models.h. From the options it begins with a screen of its
 * own, that says what there is and what is still to come; from the page of
 * Red and Blue, with the ROM, or with the models for a table that cannot be
 * played without them. Drawn on the first run's card (fe_step.h); the
 * game waits meanwhile (bridge/nx_gameboy_bridge.c).
 */
#include <stdbool.h>
#include <stdint.h>

typedef struct NxGfxTexture NxGfxTexture; /* nx_gfx.h */

typedef enum
{
    FE_ADDGB_OPTIONS,
    FE_ADDGB_ROM,
    FE_ADDGB_MODELS, /* only where FeAddGb_HasModelsToGet() */
} FeAddGbStart;

/* This version has models of theirs to download, whether they are here or not. */
bool FeAddGb_HasModelsToGet(void);
void FeAddGb_Open(FeAddGbStart start);
bool FeAddGb_IsOpen(void);
/* Its own screen is the one on show, not one of the other two's. */
bool FeAddGb_Active(void);
/* One frame: the keys just pressed (NxPlatform_Keys' bits); false once over. */
bool FeAddGb_Update(uint16_t pressed);
void FeAddGb_Draw(NxGfxTexture *out, int width, int height);
/* Left from outside: what is under way is stopped, and waited for. */
void FeAddGb_Close(void);

#endif
