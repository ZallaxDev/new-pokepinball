#ifndef FE_OPTIONS_H
#define FE_OPTIONS_H
/*
 * The options screen (fe_options.c): the game's own options (button
 * configuration, sound test) and the port's (nx_settings.h) in tabs. One
 * screen in two places:
 *
 *   - the title menu's OPTIONS, in place of src/options.c's screen: the game
 *     runs on underneath (its sound plays the sound test) without seeing the
 *     keys, and leaves as it does on B once the screen closes;
 *   - Y (or the touch controls' button) anywhere else: an overlay over the
 *     frozen picture, which shows each change as it is made.
 */
#include <stdbool.h>
#include <stdint.h>

typedef struct NxGfxTexture NxGfxTexture; /* nx_gfx.h */

/* overlay: over a frozen picture (the game waits); else the title menu's
 * screen, drawn by fe_menu.c. */
void FeOptions_Open(bool overlay);
bool FeOptions_IsOpen(void);
/* Open as the overlay. */
bool FeOptions_Overlay(void);
/* The part of the picture its panel will hide, whole, in the overlay's next
 * frame (left, top, right, bottom, 0 .. 1); false: none. */
bool FeOptions_Covers(int width, int height, float part[4]);
/* One frame of input: GBA key bits (bits 10 and 11 the controller's X and
 * Y), newly pressed and held; false once it closed. */
bool FeOptions_Update(uint16_t pressed, uint16_t held);
/* The title menu's screen into the frontend's frame (fe_menu.c, inside
 * FeUi_BeginFrame); drawn as last left once closed, under the wipe. */
void FeOptions_DrawScreen(void);
/* The overlay over out's picture (nothing when not open as one). */
void FeOptions_DrawOverlay(NxGfxTexture *out, int width, int height);
/* A finger on the open screen (nx_touch.c), in the picture's pixels as last
 * drawn: phase 0 down, 1 moved, 2 up. */
void FeOptions_Touch(int phase, float x, float y);

/* ---- the game's side (nx_frontend_bridge.c) ---- */

/* The title menu's options screen is up (the remastered menus on). */
bool NxFrontend_OptionsScreen(void);
/* Its sub-state: 1 while it takes input. */
int NxFrontend_OptionsSubState(void);
/* Button configuration: type 0..3 the GBA's A..D, 4 the player's own. */
int NxFrontend_ButtonConfig(void);
void NxFrontend_SetButtonConfig(int type);
/* The GBA keys of each of the board's inputs (left flipper, right flipper,
 * nudge left, right, up) as the configuration now has them (0: none). */
void NxFrontend_ButtonKeys(uint16_t keys[5][2]);
/* The player's own configuration's keys for one input. */
void NxFrontend_SetCustomKeys(int input, uint16_t a, uint16_t b);
/* Writes the save (the configuration changed over a game or the title). */
void NxFrontend_SaveOptions(void);
/* Sound test: the game's lists (34 songs, 184 sounds); index < 0 stops. */
int NxFrontend_SoundTestCount(bool se);
void NxFrontend_SoundTest(bool se, int index);
/* One of the game's menu sounds: 0 move, 1 select, 2 cancel; 3 its fanfare
 * for a prize won (the Mart's, the slot's). */
void NxFrontend_MenuSound(int which);

#endif
