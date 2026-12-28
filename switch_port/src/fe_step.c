/* The card of the first run's screens: see fe_step.h. */
#include "fe_step.h"
#include "fe_text.h"
#include "nx_platform.h"

void FeStep_Frame(NxGfxTexture *out, int width, int height, unsigned frame, void (*draw)(void))
{
    float unit = fminf((float)width, (float)height) / 1080.0f;
    float h = FeUi_SafeHeight(height, unit);

    FeDraw_Begin(width, height, width / unit, h);
    FeUi_BeginFrame(width / unit, h, unit, frame / 60.0f, 0);
    draw();
    FeDraw_End(out);
}

FeStepCard FeStep_Card(const char *badge, int step, const char *name, float landHeight, float portHeight, float below)
{
    /* In portrait the steps and the badge are above the card, the buttons
     * below: on a 4:3 tablet the card is lower. */
    const float above = 306;
    FeStepCard c = {.cx = gFeUi.w / 2};

    below = below > 0 ? below : 130;
    c.cw = gFeUi.land ? fminf(1240, gFeUi.w - 80) : 960;
    c.ch = gFeUi.land ? landHeight : fminf(portHeight, gFeUi.h - above - below);
    c.cy = gFeUi.land ? gFeUi.h / 2 + 14 + fmaxf(0, (landHeight - 720) / 2 - 10) : fmaxf(gFeUi.h / 2, above + c.ch / 2);
    c.top = c.cy - c.ch / 2, c.bottom = c.cy + c.ch / 2;
    FeUi_MenuBackground(0);
    FeUi_Badge(badge, c.cx, gFeUi.land ? 96 : c.top - 110, 1);
    if (step > 0)
        FeUi_Steps(step, name, gFeUi.land ? gFeUi.h - 64 : c.top - 250);
    FeUi_Shadow(FeUi_T(c.cx, c.cy + 16), c.cw, c.ch, 44, 36, FE_HEX(0x0a1a44, .22f));
    FeUi_Box(FeUi_T(c.cx, c.cy), c.cw, c.ch, 44, FE_WHITE, FE_HEX(0xf4f7fc, 1), FE_HEX(0x2c63b9, .18f), 3, 1);
    return c;
}

/* A cartridge of no brand, s wide. */
static void Cartridge(float x, float y, float s)
{
    float u = s / 100;

    FeUi_Box(FeUi_T(x, y + 6 * u), 70 * u, 64 * u, 6 * u, FE_NAVY, FE_NAVY, FE_NAVY, 0, 1);
    FeUi_Box(FeUi_T(x, y - 28 * u), 92 * u, 20 * u, 7 * u, FE_NAVY, FE_NAVY, FE_NAVY, 0, 1);
    FeUi_Box(FeUi_T(x, y - 1 * u), 62 * u, 42 * u, 5 * u, FE_WHITE, FE_WHITE, FE_WHITE, 0, 1);
    for (int i = 0; i < 6; i++)
        FeUi_Rect(x + (-26 + 9.4f * i) * u, y + 27 * u, 5 * u, 4 * u, FE_HEX(0xffffff, .7f));
    FeUi_Flush(FE_ID, 1);
    FeUi_Pokeball(FeUi_T(x, y - 1 * u), 16 * u, 1);
}

/* A disc with a smooth edge at any size. */
static void Round(float x, float y, float r, FeCol c)
{
    FeUi_Box(FeUi_T(x, y), r * 2, r * 2, r, c, c, c, 0, 1);
}

float FeStep_Head(const FeStepCard *c, FeStepHead head, float part, float turn)
{
    static const FeCol kRing[] = {
        [FE_HEAD_BALL] = FE_HEX(0xdde5f2, 1),    [FE_HEAD_GAME] = FE_HEX(0xdde5f2, 1),
        [FE_HEAD_WARNING] = FE_HEX(0xffe9a0, 1), [FE_HEAD_ERROR] = FE_HEX(0xf6c9d0, 1),
        [FE_HEAD_DONE] = FE_GREEN,
    };
    const float x = c->cx, y = c->top + (gFeUi.land ? 146 : 180), r = 74;

    Round(x, y, r + 33, kRing[head]);
    Round(x, y, r + 19, FE_WHITE);
    if (part > 0)
        FeUi_Arc(x, y, r + 26, 14, 0, part * 2 * FE_PI, FE_BLUE_TOP);
    switch (head)
    {
    case FE_HEAD_WARNING:
        Round(x, y, r, FE_YELLOW);
        FeUi_Line(x, y - 34, x, y + 8, 17, FE_NAVY);
        FeUi_Disc(x, y + 34, 10, FE_NAVY);
        break;
    case FE_HEAD_ERROR:
        Round(x, y, r, FE_RED);
        FeUi_Line(x - 26, y - 26, x + 26, y + 26, 16, FE_WHITE);
        FeUi_Line(x + 26, y - 26, x - 26, y + 26, 16, FE_WHITE);
        break;
    case FE_HEAD_DONE:
        Round(x, y, r, FE_GREEN);
        FeUi_Line(x - 35, y + 2, x - 10, y + 27, 17, FE_WHITE);
        FeUi_Line(x - 10, y + 27, x + 37, y - 25, 17, FE_WHITE);
        FeUi_Disc(x - 10, y + 27, 8.5f, FE_WHITE);
        break;
    default:
        break;
    }
    FeUi_Flush(FE_ID, 1);
    if (head == FE_HEAD_BALL)
        FeUi_Pokeball(FeUi_TRS(x, y, turn, 1, 1), r, 1);
    else if (head == FE_HEAD_GAME)
        Cartridge(x, y, 124);
    return y + (gFeUi.land ? 156 : 190);
}

void FeStep_Line(const char *text, float cx, float y, float size, int font, FeCol c, float room)
{
    float wide = FeUi_TextWidth(text, size, font);

    FeUi_Text(text, FE_ID, cx, y, wide > room ? size * room / wide : size, font, c, .5f, 1);
}

void FeStep_Bar(const FeStepCard *c, float y, float part, const char *left, bool done)
{
    float bw = c->cw - 200, bh = 40, full = bh + (bw - bh) * part, wide = FeUi_TextWidth(left, 34, FE_FONT_BOLD);
    char percent[16];

    FeUi_Box(FeUi_T(c->cx, y + 24), bw, bh, bh / 2, FE_HEX(0xdde5f2, 1), FE_HEX(0xe7edf7, 1), FE_WHITE, 0, 1);
    if (part > 0)
        FeUi_Box(FeUi_T(c->cx - bw / 2 + full / 2, y + 24), full, bh, bh / 2, done ? FE_HEX(0x35c173, 1) : FE_BLUE_TOP,
                 done ? FE_GREEN : FE_BLUE_BOTTOM, FE_WHITE, 0, 1);
    FeUi_Text(left, FE_ID, c->cx - bw / 2 + 4, y + 88, wide > bw - 160 ? 34 * (bw - 160) / wide : 34, FE_FONT_BOLD,
              FE_STEP_GREY, 0, 1);
    FeTextf(TX_MODELS_PERCENT, percent, sizeof(percent), (int)(part * 100));
    FeUi_Text(percent, FE_ID, c->cx + bw / 2 - 4, y + 88, 34, FE_FONT_BLACK, FE_NAVY, 1, 1);
}

static void Button(int button, const char *said, float cx, float cy, float h, float size, float room)
{
    char capitals[128];
    const char *word = FeText_Capitals(capitals, sizeof(capitals), said);
    const bool main = button == FE_BTN_A;
    const float side = h * .54f, g = h / 2, glyph = FeUi_GlyphWidth(button, g), gap = glyph > 0 ? h * .2f : 0;
    float text = FeUi_TextWidth(word, size, FE_FONT_BLACK), w, x;

    if (text + glyph + gap + side * 2 > room)
    {
        size *= (room - glyph - gap - side * 2) / text;
        text = FeUi_TextWidth(word, size, FE_FONT_BLACK);
    }
    w = text + glyph + gap + side * 2, x = cx - (text + glyph + gap) / 2;
    if (main)
    {
        FeUi_Shadow(FeUi_T(cx, cy + 10), w, h, h / 2, 24, FE_HEX(0x0a1430, .3f));
        FeUi_Selected(FeUi_T(cx, cy), w, h, h / 2, 1);
    }
    else
        FeUi_Box(FeUi_T(cx, cy), w, h, h / 2, FE_WHITE, FE_HEX(0xf4f7fc, 1), FE_HEX(0xc3cfe4, 1), 3, 1);
    FeUi_Glyph(button, x + glyph / 2, cy, g, 1);
    FeUi_Text(word, FE_ID, x + glyph + gap, cy, size, FE_FONT_BLACK, main ? FE_WHITE : FE_STEP_GREY, 0, 1);
    FeUi_Hit(FE_HIT_BUTTON, button, cx, cy, w, h * 1.2f);
}

void FeStep_Button(const char *word, float cx, float cy, float room)
{
    if (FeUi_ByTouch())
        FeUi_Answer(FE_ANSWER_YES, FE_BTN_A, word, cx, cy, fminf(FeUi_AnswerW(), room), 1);
    else
        Button(FE_BTN_A, word, cx, cy, 108, 42, room);
}

void FeStep_Other(const char *word, float cx, float cy, float room)
{
    Button(FE_BTN_B, word, cx, cy, 80, 32, room);
}

float FeStep_Answers(const FeStepCard *c, const char *yes, const char *no)
{
    float top = c->bottom - (gFeUi.land ? 36 : 44) - FeUi_AnswersH(yes != NULL ? 2 : 1);

    FeUi_Answers(yes, no, false, c->cx, top, fminf(FeUi_AnswerW(), c->cw - 80), 1);
    return top;
}

void FeStep_Foot(const char *yes, const char *no)
{
    /* (On a 4:3 tablet on its side, clear of the steps, at the left.) */
    const float cx = gFeUi.land ? fmaxf(gFeUi.w / 2, 530 + FeUi_AnswerW() + 16) : gFeUi.w / 2;

    FeUi_AnswersFloat(yes, no, cx, gFeUi.h - 32 - gFeUi.foot, 1);
}

const char *FeStep_Megabytes(char out[24], uint64_t bytes)
{
    char number[16];

    FeText_Tenths(number, sizeof(number), (unsigned)((bytes * 10 + 500000) / 1000000));
    FeTextf(TX_FORMAT_MEGABYTES, out, 24, number);
    return out;
}
