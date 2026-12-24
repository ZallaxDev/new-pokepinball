/*
 * The buttons' names as drawn (fe_ui.h): those of the controller that plays
 * (Nintendo's, Xbox's or PlayStation's, NxPlatform_PadStyle) or the
 * keyboard's keys. All of them shapes and letters of the frontend's own font.
 */
#include <string.h>

#include "fe_ui.h"
#include "nx_platform.h"
#include "nx_settings.h"
#include "nx_touch.h"

static bool sGlyphLight;

void FeUi_GlyphLight(bool light)
{
    sGlyphLight = light;
}

bool FeUi_ByTouch(void)
{
    return NxTouch_Leads();
}

void FeUi_Keycap(float x, float y, float w, float h, FeCol edge, float alpha)
{
    FeUi_Box(FeUi_T(x, y + h * .07f), w, h, h * .26f, edge, edge, edge, 0, alpha);
    FeUi_Box(FeUi_T(x, y), w, h, h * .26f, FE_WHITE, FE_WHITE, edge, h * .06f, alpha);
}

/* ---------- which button it is ---------- */

static bool Keyboard(void)
{
    return gFeUi.glyphs == FE_GLYPHS_KEYBOARD;
}

/* The key that is a menus' button (FE_BTN_A .. START); 0: the D-pad's. */
static uint16_t ButtonKey(int button)
{
    bool right = Keyboard() || NxPlatform_PadAcceptsRight();

    switch (button)
    {
    case FE_BTN_A:
        return right ? NX_KEY_A : NX_KEY_B;
    case FE_BTN_B:
        return right ? NX_KEY_B : NX_KEY_A;
    case FE_BTN_X:
        return NX_KEY_X;
    case FE_BTN_Y:
        return NX_KEY_Y;
    case FE_BTN_L:
        return NX_KEY_L;
    case FE_BTN_R:
        return NX_KEY_R;
    case FE_BTN_START:
        return NX_KEY_START;
    default:
        return 0;
    }
}

/* The keyboard's key of one of the game's (nx_platform.c's KeyboardKey; Enter
 * is Start, which some screens take for A and others do not; Esc quits);
 * NULL: an arrow, or none. */
static const char *KeyName(uint16_t key)
{
    switch (key)
    {
    case NX_KEY_A:
        return NxPlatform_KeyLabel('X');
    case NX_KEY_B:
        return NxPlatform_KeyLabel('Z');
    case NX_KEY_X:
        return NxPlatform_KeyLabel('E');
    case NX_KEY_Y:
        return "Tab";
    case NX_KEY_L:
        return NxPlatform_KeyLabel('Q');
    case NX_KEY_R:
        return NxPlatform_KeyLabel('W');
    case NX_KEY_ZL:
        return NxPlatform_KeyLabel('A');
    case NX_KEY_ZR:
        return NxPlatform_KeyLabel('S');
    case NX_KEY_START:
        return "Enter";
    case NX_KEY_SELECT:
        return "Bksp";
    default:
        return NULL;
    }
}

/* A controller's shoulder and middle buttons by their names; NULL: drawn. */
static const char *PillName(uint16_t key)
{
    static const char *const kNames[][6] = {
        /* L, R, ZL, ZR, SELECT, START, of each NX_PAD_* */
        {"L", "R", "ZL", "ZR", "-", "+"},
        {"LB", "RB", "LT", "RT", NULL, NULL},
        {"L1", "R1", "L2", "R2", "SELECT", "START"},
        {"L1", "R1", "L2", "R2", "SHARE", "OPTIONS"},
        {"L1", "R1", "L2", "R2", "CREATE", "OPTIONS"},
    };
    const char *const *names = kNames[NxPlatform_PadStyle()];

    switch (key)
    {
    case NX_KEY_L:
        return names[0];
    case NX_KEY_R:
        return names[1];
    case NX_KEY_ZL:
        return names[2];
    case NX_KEY_ZR:
        return names[3];
    case NX_KEY_SELECT:
        return names[4];
    case NX_KEY_START:
        return names[5];
    default:
        return NULL;
    }
}

/* What the face button in a key's place is called there: 0 .. 3, as SDL's A,
 * B, X, Y (PlayStation's cross, circle, square, triangle). Nintendo's have A
 * on the right; so has a console with the buttons swapped, whose letters go
 * with them. */
static int FaceName(uint16_t key)
{
    bool letters = NxPlatform_PadStyle() == NX_PAD_NINTENDO || gNxSettings.swapButtons;

    return key == NX_KEY_A   ? (letters ? 0 : 1)
           : key == NX_KEY_B ? (letters ? 1 : 0)
           : key == NX_KEY_X ? (letters ? 2 : 3)
                             : (letters ? 3 : 2);
}

/* ---------- drawing ---------- */

#define FACE_KEYS (NX_KEY_A | NX_KEY_B | NX_KEY_X | NX_KEY_Y)
#define DPAD_KEYS (NX_KEY_UP | NX_KEY_DOWN | NX_KEY_LEFT | NX_KEY_RIGHT)
#define STICK_KEYS (NX_KEY_STICK_LEFT | NX_KEY_STICK_RIGHT)

static float CapWidth(const char *name, float s)
{
    return fmaxf(s * 1.1f, name != NULL ? FeUi_TextWidth(name, s * .44f, FE_FONT_BLACK) + s * .6f : 0);
}

static float PillText(const char *name, float s)
{
    return strlen(name) > 2 ? s * .4f : strlen(name) == 2 ? s * .5f : s * .6f;
}

float FeUi_KeyGlyphWidth(uint16_t key, float s)
{
    const char *name;

    if (key & STICK_KEYS)
        return s * 1.5f;
    if (Keyboard())
        return CapWidth(KeyName(key), s);
    if (key & (FACE_KEYS | DPAD_KEYS))
        return s;
    name = PillName(key);
    return name == NULL ? s : fmaxf(s * 1.35f, FeUi_TextWidth(name, PillText(name, s), FE_FONT_BLACK) + s * .56f);
}

static void Triangle(float x, float y, float r, float dx, float dy, FeCol c)
{
    /* Pointing along (dx, dy), a unit vector. */
    FeUi_V(x + dx * r, y + dy * r, c);
    FeUi_V(x - dx * r * .55f - dy * r * .8f, y - dy * r * .55f + dx * r * .8f, c);
    FeUi_V(x - dx * r * .55f + dy * r * .8f, y - dy * r * .55f - dx * r * .8f, c);
}

static void Cap(const char *name, uint16_t key, float x, float y, float w, float s, float alpha)
{
    FeUi_Keycap(x, y, w, s, FE_HEX(0x9fb0cf, 1), alpha);
    if (name != NULL)
    {
        FeUi_Text(name, FE_ID, x, y, s * .44f, FE_FONT_BLACK, FE_NAVY, .5f, alpha);
        return;
    }
    Triangle(x, y, s * .22f, key == NX_KEY_LEFT ? -1 : key == NX_KEY_RIGHT ? 1 : 0,
             key == NX_KEY_UP ? -1 : key == NX_KEY_DOWN ? 1 : 0, FE_NAVY);
    FeUi_Flush(FE_ID, alpha);
}

/* A cross; the arms it is about darker. */
static void Dpad(uint16_t arms, float x, float y, float s, float alpha)
{
    float a = s * .34f, l = s / 2;
    FeCol c = sGlyphLight ? FE_WHITE : FE_NAVY, on = FeUi_A(c, .9f), off = FeUi_A(c, .3f);

    FeUi_Rect(x - a / 2, y - l, a, l - a / 2, arms & NX_KEY_UP ? on : off);
    FeUi_Rect(x - a / 2, y + a / 2, a, l - a / 2, arms & NX_KEY_DOWN ? on : off);
    FeUi_Rect(x - l, y - a / 2, l - a / 2, a, arms & NX_KEY_LEFT ? on : off);
    FeUi_Rect(x + a / 2, y - a / 2, l - a / 2, a, arms & NX_KEY_RIGHT ? on : off);
    FeUi_Rect(x - a / 2, y - a / 2, a, a, arms != 0 ? on : off);
    FeUi_Flush(FE_ID, alpha);
}

/* The right stick, pushed. */
static void Stick(uint16_t key, float x, float y, float s, float alpha)
{
    FeCol c = sGlyphLight ? FE_WHITE : FeUi_A(FE_NAVY, .92f), letter = sGlyphLight ? FE_NAVY : FE_WHITE;

    FeUi_Disc(x, y, s * .5f, c);
    FeUi_Ring(x, y, s * .3f, s * .06f, letter);
    if (key & NX_KEY_STICK_LEFT)
        Triangle(x - s * .68f, y, s * .16f, -1, 0, c);
    if (key & NX_KEY_STICK_RIGHT)
        Triangle(x + s * .68f, y, s * .16f, 1, 0, c);
    FeUi_Flush(FE_ID, alpha);
    FeUi_Text("R", FE_ID, x, y, s * .32f, FE_FONT_BLACK, letter, .5f, alpha);
}

/* A stick pressed in, by its maker's name, with an arrow onto it. */
static void StickIn(bool right, float x, float y, float s, float alpha)
{
    int style = NxPlatform_PadStyle();
    const char *name = style == NX_PAD_NINTENDO ? (right ? "R" : "L")
                       : style == NX_PAD_XBOX   ? (right ? "RS" : "LS")
                                                : (right ? "R3" : "L3");
    FeCol c = sGlyphLight ? FE_WHITE : FeUi_A(FE_NAVY, .92f), letter = sGlyphLight ? FE_NAVY : FE_WHITE;

    y += s * .14f;
    FeUi_Disc(x, y, s * .46f, c);
    Triangle(x, y - s * .68f, s * .17f, 0, 1, c);
    FeUi_Flush(FE_ID, alpha);
    FeUi_Text(name, FE_ID, x, y, s * (name[1] != 0 ? .46f : .56f), FE_FONT_BLACK, letter, .5f, alpha);
}

/* PlayStation's shapes in lines, s the button's height. */
static void Symbol(int name, float x, float y, float s, FeCol c)
{
    float r = s * .23f, w = s * .085f;

    switch (name)
    {
    case 0: /* cross */
        r *= .86f;
        FeUi_Line(x - r, y - r, x + r, y + r, w, c);
        FeUi_Line(x - r, y + r, x + r, y - r, w, c);
        break;
    case 1: /* circle */
        FeUi_Ring(x, y, r, w, c);
        break;
    case 2: /* square: whole corners, its sides laid end to end */
        r *= .86f;
        FeUi_Rect(x - r - w / 2, y - r - w / 2, 2 * r + w, w, c);
        FeUi_Rect(x - r - w / 2, y + r - w / 2, 2 * r + w, w, c);
        FeUi_Rect(x - r - w / 2, y - r + w / 2, w, 2 * r - w, c);
        FeUi_Rect(x + r - w / 2, y - r + w / 2, w, 2 * r - w, c);
        break;
    default: /* triangle: between two, so that its corners are sharp */
    {
        float out = r * 1.36f, in = out - 2 * w, cy = y + s * .045f;
        float px[2][3], py[2][3];

        for (int i = 0; i < 2; i++)
            for (int k = 0; k < 3; k++)
            {
                float a = k * 2 * FE_PI / 3, d = i ? in : out;

                px[i][k] = x + sinf(a) * d, py[i][k] = cy - cosf(a) * d;
            }
        for (int k = 0; k < 3; k++)
        {
            int n = (k + 1) % 3;

            FeUi_Quad4(px[0][k], py[0][k], px[0][n], py[0][n], px[1][n], py[1][n], px[1][k], py[1][k], c, c, c, c);
        }
        break;
    }
    }
}

/* Its colours are the controllers', a little lighter to be read on the navy
 * disc; on a dark panel the disc has a rim. */
static void Face(uint16_t key, float x, float y, float s, float alpha)
{
    static const char *const kLetters[] = {"A", "B", "X", "Y"};
    int style = NxPlatform_PadStyle(), name = FaceName(key);
    FeCol disc = sGlyphLight ? FE_WHITE : FeUi_A(FE_NAVY, .9f), letter = sGlyphLight ? FE_NAVY : FE_WHITE;

    if (style != NX_PAD_NINTENDO)
    {
        const FeCol xbox[] = {FE_HEX(0x7fd44e, 1), FE_HEX(0xff6a5c, 1), FE_HEX(0x5cb4ff, 1), FE_HEX(0xffd23f, 1)};
        const FeCol ps[] = {FE_HEX(0x8fb8ff, 1), FE_HEX(0xff7b7b, 1), FE_HEX(0xf49bd6, 1), FE_HEX(0x5fe0b4, 1)};

        letter = style == NX_PAD_XBOX ? xbox[name] : ps[name];
        disc = FE_NAVY;
        if (sGlyphLight)
            FeUi_Disc(x, y, s / 2, FE_WHITE), FeUi_Disc(x, y, s * .455f, FE_HEX(0x0c1737, 1));
    }
    if (style == NX_PAD_NINTENDO || !sGlyphLight)
        FeUi_Disc(x, y, s / 2, disc);
    if (style >= NX_PAD_PS3)
        Symbol(name, x, y, s, letter);
    FeUi_Flush(FE_ID, alpha);
    if (style < NX_PAD_PS3)
        FeUi_Text(kLetters[name], FE_ID, x, y, s * .62f, FE_FONT_BLACK, letter, .5f, alpha);
}

/* Xbox's View (two windows) and Menu (three lines). */
static void Middle(uint16_t key, float x, float y, float s, float alpha)
{
    FeCol disc = sGlyphLight ? FE_WHITE : FE_NAVY, c = sGlyphLight ? FE_NAVY : FE_WHITE;
    float w = s * .07f;

    FeUi_Disc(x, y, s / 2, disc);
    if (key == NX_KEY_START)
        for (int i = -1; i <= 1; i++)
            FeUi_Rect(x - s * .2f, y + i * s * .14f - w / 2, s * .4f, w, c);
    else
        for (int i = 0; i < 2; i++)
        {
            float cx = x + (i ? .06f : -.08f) * s, cy = y + (i ? .07f : -.06f) * s, a = s * .17f, b = s * .13f;

            FeUi_Rect(cx - a, cy - b, 2 * a, 2 * b, c);
            FeUi_Rect(cx - a + w, cy - b + w, 2 * (a - w), 2 * (b - w), disc);
        }
    FeUi_Flush(FE_ID, alpha);
}

float FeUi_KeyGlyph(uint16_t key, float x, float y, float s, float alpha)
{
    float w = FeUi_KeyGlyphWidth(key, s);

    if (key & STICK_KEYS)
        Stick(key, x, y, s, alpha);
    else if (Keyboard())
        Cap(KeyName(key), key, x, y, w, s, alpha);
    else if (key & DPAD_KEYS)
        Dpad(key, x, y, s, alpha);
    else if (key & FACE_KEYS)
        Face(key, x, y, s, alpha);
    else if (PillName(key) == NULL)
        Middle(key, x, y, s, alpha);
    else
    {
        const char *name = PillName(key);
        FeCol n = sGlyphLight ? FE_WHITE : FeUi_A(FE_NAVY, .9f);

        FeUi_Box(FeUi_T(x, y), w, s * .86f, s * .3f, n, n, n, 0, alpha);
        FeUi_Text(name, FE_ID, x, y, PillText(name, s), FE_FONT_BLACK, sGlyphLight ? FE_NAVY : FE_WHITE, .5f, alpha);
    }
    return w;
}

float FeUi_GlyphWidth(int button, float s)
{
    uint16_t key = ButtonKey(button);

    if (FeUi_ByTouch())
        return 0;
    return key != 0 ? FeUi_KeyGlyphWidth(key, s) : Keyboard() && button == FE_BTN_UPDOWN ? CapWidth(NULL, s) : s;
}

float FeUi_Glyph(int button, float x, float y, float s, float alpha)
{
    uint16_t key = ButtonKey(button);
    float w = FeUi_GlyphWidth(button, s);

    if (FeUi_ByTouch())
        return 0;
    if (key != 0)
        FeUi_KeyGlyph(key, x, y, s, alpha);
    else if (button == FE_BTN_L3 || button == FE_BTN_R3)
        StickIn(button == FE_BTN_R3, x, y, s, alpha);
    else if (Keyboard() && button == FE_BTN_UPDOWN)
    {
        FeUi_Keycap(x, y, w, s, FE_HEX(0x9fb0cf, 1), alpha);
        for (int d = -1; d <= 1; d += 2)
            FeUi_V(x - s * .16f, y + d * s * .07f, FE_NAVY), FeUi_V(x, y + d * s * .28f, FE_NAVY),
                FeUi_V(x + s * .16f, y + d * s * .07f, FE_NAVY);
        FeUi_Flush(FE_ID, alpha);
    }
    else
        Dpad(button == FE_BTN_UPDOWN      ? NX_KEY_UP | NX_KEY_DOWN
             : button == FE_BTN_LEFTRIGHT ? NX_KEY_LEFT | NX_KEY_RIGHT
                                          : DPAD_KEYS,
             x, y, s, alpha);
    return w;
}

/* ---------- in a text ---------- */

/* Letters of their own (Unicode's private ones): U+E000 a key by its bit,
 * U+E020 a menus' button. */
const char *FeUi_KeyIcon(uint16_t key)
{
    static char icons[16][4];
    int bit = 0;

    while (bit < 15 && !(key >> bit & 1))
        bit++;
    icons[bit][0] = (char)0xee, icons[bit][1] = (char)0x80, icons[bit][2] = (char)(0x80 + bit);
    return icons[bit];
}

const char *FeUi_ButtonIcon(int button)
{
    static char icons[16][4];

    icons[button & 15][0] = (char)0xee, icons[button & 15][1] = (char)0x80, icons[button & 15][2] = (char)(0xa0 + (button & 15));
    return icons[button & 15];
}

const char *FeUi_FindIcon(const char *s)
{
    return strstr(s, "\xee\x80");
}

/* A little larger than the letters beside it, and a little room. */
#define ICON_SIZE 1.3f
#define ICON_ROOM .08f

float FeUi_IconWidth(const char *icon, float size)
{
    int code = (unsigned char)icon[2] - 0x80;
    float s = size * ICON_SIZE;

    return (code < 0x20 ? FeUi_KeyGlyphWidth((uint16_t)(1u << (code & 15)), s) : FeUi_GlyphWidth(code - 0x20, s)) +
           2 * ICON_ROOM * size;
}

void FeUi_Icon(const char *icon, float x, float y, float size, bool light, float alpha)
{
    int code = (unsigned char)icon[2] - 0x80;
    float s = size * ICON_SIZE;
    bool was = sGlyphLight;

    sGlyphLight = light;
    if (code < 0x20)
        FeUi_KeyGlyph((uint16_t)(1u << (code & 15)), x, y, s, alpha);
    else
        FeUi_Glyph(code - 0x20, x, y, s, alpha);
    sGlyphLight = was;
}
