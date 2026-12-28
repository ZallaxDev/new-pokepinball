#ifndef FE_UI_H
#define FE_UI_H
/*
 * Shared pieces of the frontend's game screens (fe_scores.c, and the
 * screens after it): the frame's design space, shapes, boxes, run-time
 * text in the frontend's styles, a vector pokeball, button hints, what can
 * be tapped. The title screen and field select (fe_menu.c) keep their own
 * copies of the small helpers; fe_menu.c hands a frame to these screens and
 * draws the wipe over them.
 *
 * Design units as fe_menu.c's: 1 = a 1080th of the screen's shorter side.
 */
#include <math.h>
#include <stdbool.h>
#include <stdint.h>

#include "fe_draw.h"
#include "fe_menu.h"
#include "fe_text.h"

#define FE_PI 3.14159265f

/* ---------- the frame ---------- */

typedef struct
{
    float w, h;  /* design size of the picture */
    bool land;   /* w >= h */
    float unit;  /* picture pixels per design unit */
    float t;     /* seconds, the frontend's clock */
    float dt;
    int field;   /* 0 Ruby, 1 Sapphire: the colours of the screen */
    int glyphs;  /* FE_GLYPHS_*: how buttons are drawn */
    /* The iPhone's (0 elsewhere). In a frame of FeUi_SafeHeight, what is
     * shown over y 0 and under y h: backgrounds go there too. In the others,
     * how much higher the buttons at the bottom are. */
    float above, below, foot;
} FeUiFrame;

enum
{
    FE_GLYPHS_PAD, /* the controller's own: NxPlatform_PadStyle */
    FE_GLYPHS_KEYBOARD,
};

extern FeUiFrame gFeUi;

/* Per frame, from each screen that draws with these (the hits start empty). */
void FeUi_BeginFrame(float w, float h, float unit, float t, int field);
/* The design height of a menu's frame, to begin both the drawing and the
 * frame with: the picture's. On the iPhone, only what is clear of the camera
 * and of the home bar; the frame's y 0 is then under the camera. */
float FeUi_SafeHeight(int height, float unit);

/* ---------- maths ---------- */

static inline float FeUi_Clamp01(float x) { return x < 0 ? 0 : x > 1 ? 1 : x; }
static inline float FeUi_Clamp(float x, float a, float b) { return x < a ? a : x > b ? b : x; }
static inline float FeUi_Lerp(float a, float b, float k) { return a + (b - a) * k; }
/* How far t is into [t0, t0 + d]. */
static inline float FeUi_Tw(float t, float t0, float d) { return FeUi_Clamp01((t - t0) / d); }
static inline float FeUi_OutCubic(float k) { return 1 - powf(1 - k, 3); }
static inline float FeUi_InOut(float k) { return k < .5f ? 4 * k * k * k : 1 - powf(-2 * k + 2, 3) / 2; }
static inline float FeUi_OutBack(float k, float s) { return 1 + (s + 1) * powf(k - 1, 3) + s * powf(k - 1, 2); }
/* A damped spring from 0 to 1 over about d seconds. */
static inline float FeUi_Spring(float t, float d)
{
    return t <= 0 ? 0 : 1 - expf(-6 * t / d) * cosf(9 * t / d);
}
/* Eases cur towards goal with a time constant of tau seconds. */
static inline float FeUi_Approach(float cur, float goal, float tau)
{
    return cur + (goal - cur) * (1 - expf(-gFeUi.dt / tau));
}

/* Affine transforms as SVG's matrix(a, b, c, d, e, f). */
typedef struct
{
    float m[6];
} FeMat;

static inline FeMat FeUi_T(float x, float y) { return (FeMat){{1, 0, 0, 1, x, y}}; }
static inline FeMat FeUi_TRS(float x, float y, float rot, float sx, float sy)
{
    float c = cosf(rot), s = sinf(rot);
    return (FeMat){{c * sx, s * sx, -s * sy, c * sy, x, y}};
}
/* a then b: b(a(p)). */
static inline FeMat FeUi_Mul(FeMat b, FeMat a)
{
    return (FeMat){{b.m[0] * a.m[0] + b.m[2] * a.m[1], b.m[1] * a.m[0] + b.m[3] * a.m[1],
                    b.m[0] * a.m[2] + b.m[2] * a.m[3], b.m[1] * a.m[2] + b.m[3] * a.m[3],
                    b.m[0] * a.m[4] + b.m[2] * a.m[5] + b.m[4], b.m[1] * a.m[4] + b.m[3] * a.m[5] + b.m[5]}};
}
/* Scaled by s about (x, y). */
static inline FeMat FeUi_ScaleAt(float x, float y, float s) { return FeUi_TRS(x * (1 - s), y * (1 - s), 0, s, s); }

#define FE_ID ((FeMat){{1, 0, 0, 1, 0, 0}})

/* ---------- colours ---------- */

typedef struct
{
    float r, g, b, a;
} FeCol;

#define FE_HEX(v, a) ((FeCol){((v) >> 16 & 255) / 255.0f, ((v) >> 8 & 255) / 255.0f, ((v) & 255) / 255.0f, (a)})
#define FE_NAVY FE_HEX(0x14234f, 1)
#define FE_YELLOW FE_HEX(0xffcf1f, 1)
#define FE_RED FE_HEX(0xe3203a, 1)
#define FE_WHITE FE_HEX(0xffffff, 1)
#define FE_BLUE_TOP FE_HEX(0x3f82ea, 1)
#define FE_BLUE_BOTTOM FE_HEX(0x2350a6, 1)
#define FE_GREEN FE_HEX(0x1f9d55, 1)

static inline FeCol FeUi_A(FeCol c, float a) { return (FeCol){c.r, c.g, c.b, c.a * a}; }
static inline FeCol FeUi_Mix(FeCol a, FeCol b, float k)
{
    return (FeCol){a.r + (b.r - a.r) * k, a.g + (b.g - a.g) * k, a.b + (b.b - a.b) * k, a.a + (b.a - a.a) * k};
}
/* The board's colours: light, dark. */
FeCol FeUi_Board(int field, bool dark);

/* ---------- triangles (batched, drawn by Flush) ---------- */

void FeUi_V(float x, float y, FeCol c);
void FeUi_Flush(FeMat m, float alpha);
void FeUi_Quad4(float x0, float y0, float x1, float y1, float x2, float y2, float x3, float y3, FeCol c0, FeCol c1,
                FeCol c2, FeCol c3);
void FeUi_Rect(float x, float y, float w, float h, FeCol c);
void FeUi_Line(float ax, float ay, float bx, float by, float width, FeCol c);
void FeUi_Disc(float x, float y, float r, FeCol c);
void FeUi_Ring(float x, float y, float r, float width, FeCol c);
/* A slice of a ring from angle a0 to a1 (radians, 0 at the top, clockwise). */
void FeUi_Arc(float x, float y, float r, float width, float a0, float a1, FeCol c);
/* A five-pointed star. */
void FeUi_Star(float x, float y, float r, float rot, FeCol c);
/* A heart (the high score names' ♥), r its half width. */
void FeUi_Heart(float x, float y, float r, FeCol c);

/* ---------- boxes ---------- */

/* A rounded box centred on m's origin; border 0: none. */
void FeUi_Box(FeMat m, float w, float h, float radius, FeCol top, FeCol bottom, FeCol border, float borderW,
              float alpha);
void FeUi_Shadow(FeMat m, float w, float h, float radius, float blur, FeCol c);
/* The frontend's pieces: a white pill; the blue selection; the dark panel. */
void FeUi_Pill(FeMat m, float w, float h, float alpha);
void FeUi_Selected(FeMat m, float w, float h, float radius, float alpha);
void FeUi_Panel(FeMat m, float w, float h, float alpha);
/* The navy badge with a title at the top of a screen, its pokeballs turning. */
void FeUi_Badge(const char *title, float x, float y, float alpha);
/* The same, no wider than width (its title smaller if need be). */
void FeUi_BadgeFit(const char *title, float x, float y, float alpha, float width);

/* The menus' background (the title's: light, drifting pokeball outlines),
 * tinted towards the board's colour by tint (0..1). */
void FeUi_MenuBackground(float tint);
/* A dimmed layer and a centred dialog: title, text, and A / B answers
 * (aWord NULL: B alone); tappable as FE_HIT_BUTTON. loses: A gives up
 * something for good (red for the finger). k 0..1 its entrance. */
void FeUi_Dialog(const char *title, const char *text, const char *aWord, const char *bWord, bool loses, float k);

/* ---------- text ---------- */

/* Text centred on y (the middle of its capitals); align 0 left, .5, 1 right. */
void FeUi_Text(const char *s, FeMat m, float x, float y, float size, int font, FeCol c, float align, float alpha);
/* White with a navy outline and a soft shadow, as the frontend's titles. */
void FeUi_Title(const char *s, FeMat m, float x, float y, float size, float align, float alpha);
float FeUi_TextWidth(const char *s, float size, int font);
/* The size, at most size, at which s fits in width. */
float FeUi_FitSize(const char *s, float width, float size, int font);
/* FeUi_Text in letters small enough for s to fit in width. */
void FeUi_TextFit(const char *s, FeMat m, float x, float y, float size, int font, FeCol c, float align, float alpha,
                  float width);
/* The first line of text no wider than width, into line (lineSize bytes);
 * returns where the next starts (at the 0 after the last). Lines break at
 * \n, after a space, at a soft hyphen (U+00AD, shown as - there and nowhere
 * else) and between Japanese letters but where Japanese does not (before
 * 、。ー or a small kana, after 「); a word longer than the line, at the last
 * letter that fits. font | FE_BREAK_SPACES: a word's line has room for the
 * space after it too (as the options' texts always had). */
#define FE_BREAK_SPACES 0x100
const char *FeUi_BreakLine(const char *text, float width, float size, int font, char *line, int lineSize);
/* How many lines FeUi_BreakLine makes of text. */
int FeUi_CountLines(const char *text, float width, float size, int font);
/* Centred lines of bold text no wider than width, the first at y, in smaller
 * letters if they are more than most; returns where the next one would be. */
float FeUi_Lines(const char *text, float cx, float y, float width, float size, FeCol c, int most, float alpha);

/* ---------- pokeball ---------- */

void FeUi_Pokeball(FeMat m, float r, float alpha);

/* ---------- buttons and hints ---------- */

enum
{
    FE_BTN_A,
    FE_BTN_B,
    FE_BTN_X,
    FE_BTN_Y,
    FE_BTN_L,
    FE_BTN_R,
    FE_BTN_START,
    FE_BTN_DPAD,
    FE_BTN_UPDOWN,
    FE_BTN_LEFTRIGHT,
    FE_BTN_L3, /* the sticks pressed in */
    FE_BTN_R3,
};

/* Glyphs drawn on a dark panel (the D-pad's arms white) until reset. */
void FeUi_GlyphLight(bool light);
/* A menus' button centred on (x, y), s its height; returns its width: the one
 * that does its work on the controller that plays, as its maker draws it.
 * (Nothing while the finger plays: FeUi_ByTouch. With FE_GLYPHS_KEYBOARD, the
 * buttons are the keys that do their work, as the keyboard's layout names
 * them, and up and down its arrows.) */
float FeUi_Glyph(int button, float x, float y, float s, float alpha);
float FeUi_GlyphWidth(int button, float s);
/* The same for a key of the table (one of NX_KEY_*, nx_platform.h): the
 * button in its place. Drawn whatever plays. */
float FeUi_KeyGlyph(uint16_t key, float x, float y, float s, float alpha);
float FeUi_KeyGlyphWidth(uint16_t key, float s);
/* Either as a letter for a text: FeUi_Text and what measures and breaks lines
 * draw the glyph there. */
const char *FeUi_KeyIcon(uint16_t key);
const char *FeUi_ButtonIcon(int button);
/* (For FeUi_Text: the next of them in s, or NULL; three bytes each.) */
const char *FeUi_FindIcon(const char *s);
float FeUi_IconWidth(const char *icon, float size);
void FeUi_Icon(const char *icon, float x, float y, float size, bool light, float alpha);
/* An empty key of a keyboard, w x h. */
void FeUi_Keycap(float x, float y, float w, float h, FeCol edge, float alpha);
/* Played with the finger (NxTouch_Leads): no controller buttons drawn. */
bool FeUi_ByTouch(void);
/* How far a word stands from its button's middle beside a glyph (0 while
 * there is none). */
static inline float FeUi_Beside(float offset) { return FeUi_ByTouch() ? 0 : offset; }
/* The prompt bar at the bottom right (centred in portrait): pairs of a
 * button and its word; each pair can be tapped (FE_HIT_BUTTON, index the
 * button). */
void FeUi_Prompts(const int *buttons, const char *const *words, int count, float alpha);

/* The same for the finger: each word a button of its own (Prompts draws them
 * so while the finger plays, the D-pad's left out). */
void FeUi_TapButtons(const int *buttons, const char *const *words, int count, float alpha);
/* The same, k times as large, at this height, at the right or in the middle. */
void FeUi_TapButtonsAt(const int *buttons, const char *const *words, int count, float alpha, float k, float y,
                       bool right);

/* The finger's answers to a question, the same everywhere. Upright, one above
 * the other: yes (A; blue, or red if it loses something for good), no under
 * it (B; white). With the screen on its side, side by side: no at the left,
 * yes at the right. As wide and as high as each other. A white one that large only ever means no:
 * what just changes the view is a small button by it. */
typedef enum
{
    FE_ANSWER_YES,
    FE_ANSWER_LOSES,
    FE_ANSWER_NO,
} FeAnswer;

/* One of them, centred there; its key (FE_BTN_*) as FE_HIT_BUTTON. */
void FeUi_Answer(FeAnswer look, int button, const char *word, float cx, float cy, float w, float alpha);
/* How wide and high one is, and count of them together. */
float FeUi_AnswerW(void);
float FeUi_AnswerH(void);
float FeUi_AnswersH(int count);
/* Both (or the one that is not NULL, in the middle), from top down. */
void FeUi_Answers(const char *yes, const char *no, bool loses, float cx, float top, float w, float alpha);
/* Both by the thumbs, round cx and down to bottom. */
void FeUi_AnswersFloat(const char *yes, const char *no, float cx, float bottom, float alpha);

/* Where in the first run this is: its four parts as numbers, the one now
 * (from 1) with its name; at the left, or centred in portrait. */
void FeUi_Steps(int now, const char *name, float y);

/* ---------- what can be tapped ---------- */

void FeUi_Hit(int kind, int index, float cx, float cy, float w, float h);
FeMenuHit FeUi_HitTest(float x, float y);

#endif
