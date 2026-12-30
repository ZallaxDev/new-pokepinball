#ifndef NX_TOUCH_H
#define NX_TOUCH_H
/*
 * Touch controls (nx_touch.c): phones and tablets (Android), and any build
 * with the "touch" setting on (a PC's mouse then acts as one finger). The
 * platform hands over fingers in the picture's pixels; this turns them into
 * the same keys a controller gives (NxPlatform_Keys' bits), into camera
 * moves on a board, and into taps on the options menu and the remastered
 * menus, and draws what can be touched.
 *
 * On a board: a finger in the lower left or lower right of the screen holds
 * that flipper; a tap elsewhere nudges the table: to the side it is on, or
 * upwards (B) from the middle, by where it went down; dragging one finger
 * looks up or down the table, pinching zooms, two fingers dragged up or
 * down tilt the camera. A small button at the bottom centre pauses the
 * game (START), shown while the finger leads; the options are in the pause
 * menu. The intro is skipped by a tap (A); the
 * title screen, main menu and field select take taps on their own buttons;
 * screens without taps of their own get an on-screen D-pad with A, B, START
 * and SELECT, while no controller is in use.
 */
#include <stdbool.h>
#include <stdint.h>

#include "nx_gfx.h"

/* A board under the finger. The width has three parts: NX_TOUCH_SIDE of it at
 * each edge, and the middle. The flippers' zones are the sides below
 * NxTouch_FlipperTop, where the thumbs rest; a phone on its side is short,
 * so there they take a little more of the height. */
#define NX_TOUCH_SIDE 0.35f

static inline float NxTouch_FlipperTop(float width, float height)
{
    return height * (height > width ? 0.70f : 0.60f);
}

enum
{
    NX_TOUCH_DOWN,
    NX_TOUCH_MOVE,
    NX_TOUCH_UP,
};

/* The controls are on (the setting): fingers count and the buttons show.
 * On a phone with no controller connected they are on whatever the setting
 * says: the finger is then the only control. Never without a screen to
 * touch (a docked Switch). */
bool NxTouch_Enabled(void);
/* There is a screen to touch: always, except on a Switch in its dock (told
 * each frame by the platform). The setting is kept for when there is one. */
void NxTouch_SetHasScreen(bool hasScreen);
/* The setting can turn them off: there is another control (always, except on
 * a phone with no controller connected). */
bool NxTouch_Optional(void);
/* The game is played with the finger: the last thing used was one (a phone
 * starts so), not a controller or a keyboard. The screens then draw no
 * controller buttons: their prompts are buttons to tap. */
bool NxTouch_Leads(void);
/* Keys came from a controller or a keyboard: those lead. */
void NxTouch_OtherInput(void);
/* A controller was connected (Android): it leads until a finger is used. */
void NxTouch_PadArrived(void);
/* No controller is left connected. */
void NxTouch_PadsGone(void);
/* The picture's size in pixels and the screen's density, each frame. */
void NxTouch_SetScreen(int width, int height, float pixelsPerInch);
/* A finger (id: any number, unique while it is down) in picture pixels. */
void NxTouch_Finger(int64_t id, int phase, float x, float y);
/* A PC's mouse on the first run's screens (fe_first_run.h), whatever the setting. */
void NxTouch_Click(float x, float y);
/* Every finger lifted (the application went to the background). */
void NxTouch_Reset(void);
/* The fingers down are forgotten, with no tap when they lift (the platform
 * lost sight of them: back from the Switch's HOME menu or sleep). */
void NxTouch_Forget(void);
/* Once per presented frame, after the events: steps taps into key presses. */
void NxTouch_Frame(void);
/* The keys the fingers hold this frame (NxPlatform_Keys' bits). */
uint16_t NxTouch_Keys(void);
/* Always (0, 0): no button is in the top right corner since the pause went
 * to the bottom centre. Kept for what still asks (the HUD, the bonus clock). */
void NxTouch_CornerSize(float *width, float *height);
/* The buttons and pad over the picture out, the current target, width x height
 * (as the option touchLook has them, NX_TOUCH_*). */
void NxTouch_Draw(NxGfxTexture *out, int width, int height);

/* ── The deck ─────────────────────────────────────────────────────────────
 * A screen half folded (nx_fold.h) has its lower half for the controls
 * alone: large flippers, the table's nudges and the pause on a board, a
 * D-pad with its buttons everywhere else. */
#include "nx_fold.h"
/* A finger, in the deck's pixels (its top left corner is 0, 0). False when it
 * is not the deck's: it went down on the picture. */
bool NxTouch_DeckFinger(int64_t id, int phase, float x, float y, int width, int height, float pixelsPerInch);
/* The deck, on a target screenWidth x screenHeight. */
void NxTouch_DrawDeck(const NxFoldRect *deck, int screenWidth, int screenHeight, float pixelsPerInch);

#endif
