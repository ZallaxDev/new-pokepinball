/*
 * Shared pieces of the frontend's game screens (fe_ui.h).
 */
#include <stdio.h>
#include <string.h>

#include "fe_ui.h"
#include "nx_fold.h"
#include "nx_platform.h"
#include "nx_settings.h"
#include "nx_touch.h"

FeUiFrame gFeUi;

/* What the iPhone's camera and home bar cover, less the margin that the
 * designs have there already; in whole pixels, as a picture may need. */
static void Covered(float unit, float *above, float *below)
{
#if defined(NX_IOS) || defined(NX_PHONE_HOST) /* (there, PINBALL_INSET_TOP and _BOTTOM) */
    NxFoldInsets insets = NxFold_PictureInsets();

    *above = floorf(fmaxf(0, insets.top - 44 * unit)) / unit;
    *below = floorf(fmaxf(0, insets.bottom - 20 * unit)) / unit;
#else
    (void)unit;
    *above = *below = 0;
#endif
}

/* The frame about to begin is FeUi_SafeHeight's, and what it leaves out. */
static bool sSafe;
static float sAbove, sBelow;

float FeUi_SafeHeight(int height, float unit)
{
    Covered(unit, &sAbove, &sBelow);
    sSafe = true;
    return height / unit - sAbove - sBelow;
}

void FeUi_BeginFrame(float w, float h, float unit, float t, int field)
{
    static float lastT;
    float above;
    void FeUi_ClearHits(void);

    gFeUi.dt = t > lastT && t - lastT < .25f ? t - lastT : 1 / 60.0f;
    lastT = t;
    gFeUi.w = w, gFeUi.h = h, gFeUi.land = w >= h, gFeUi.unit = unit, gFeUi.t = t;
    gFeUi.field = field & 1;
    gFeUi.above = gFeUi.below = gFeUi.foot = 0;
    if (sSafe)
        gFeUi.above = sAbove, gFeUi.below = sBelow;
    else
        Covered(unit, &above, &gFeUi.foot);
    if (gFeUi.above > 0 || gFeUi.below > 0)
        FeDraw_Above(gFeUi.above);
    sSafe = false;
    gFeUi.glyphs = NxPlatform_KeyboardLeads() ? FE_GLYPHS_KEYBOARD : FE_GLYPHS_PAD;
    FeUi_ClearHits();
}

FeCol FeUi_Board(int field, bool dark)
{
    if (field & 1)
        return dark ? FE_HEX(0x13307a, 1) : FE_HEX(0x2c63d9, 1);
    return dark ? FE_HEX(0x8e0f22, 1) : FE_HEX(0xe3203a, 1);
}

/* ---------- triangles ---------- */

#define MAX_VERTS 12288
static FeVertex sVerts[MAX_VERTS];
static int sVertCount;

static unsigned char Byte(float v)
{
    return (unsigned char)(FeUi_Clamp01(v) * 255 + .5f);
}

void FeUi_V(float x, float y, FeCol c)
{
    if (sVertCount >= MAX_VERTS)
        return;
    sVerts[sVertCount++] = (FeVertex){x, y, {Byte(c.r), Byte(c.g), Byte(c.b), Byte(c.a)}};
}

void FeUi_Flush(FeMat m, float alpha)
{
    if (sVertCount > 0 && alpha > 0)
        FeDraw_Tris(sVerts, sVertCount, m.m, alpha);
    sVertCount = 0;
}

void FeUi_Quad4(float x0, float y0, float x1, float y1, float x2, float y2, float x3, float y3, FeCol c0, FeCol c1,
                FeCol c2, FeCol c3)
{
    FeUi_V(x0, y0, c0), FeUi_V(x1, y1, c1), FeUi_V(x2, y2, c2);
    FeUi_V(x0, y0, c0), FeUi_V(x2, y2, c2), FeUi_V(x3, y3, c3);
}

void FeUi_Rect(float x, float y, float w, float h, FeCol c)
{
    FeUi_Quad4(x, y, x + w, y, x + w, y + h, x, y + h, c, c, c, c);
}

void FeUi_Line(float ax, float ay, float bx, float by, float width, FeCol c)
{
    float dx = bx - ax, dy = by - ay, l = sqrtf(dx * dx + dy * dy), nx, ny;

    if (l <= 0)
        return;
    nx = -dy / l * width / 2, ny = dx / l * width / 2;
    FeUi_Quad4(ax + nx, ay + ny, bx + nx, by + ny, bx - nx, by - ny, ax - nx, ay - ny, c, c, c, c);
}

static int Segments(float r)
{
    return (int)FeUi_Clamp(r * gFeUi.unit / 3, 16, 128);
}

void FeUi_Disc(float x, float y, float r, FeCol c)
{
    int n = Segments(r);

    for (int i = 0; i < n; i++)
    {
        float a0 = i * 2 * FE_PI / n, a1 = (i + 1) * 2 * FE_PI / n;
        FeUi_V(x, y, c), FeUi_V(x + cosf(a0) * r, y + sinf(a0) * r, c), FeUi_V(x + cosf(a1) * r, y + sinf(a1) * r, c);
    }
}

void FeUi_Arc(float x, float y, float r, float width, float a0, float a1, FeCol c)
{
    int n = (int)fmaxf(2, Segments(r) * fabsf(a1 - a0) / (2 * FE_PI));
    float r0 = r - width / 2, r1 = r + width / 2;

    for (int i = 0; i < n; i++)
    {
        /* 0 at the top, clockwise (y grows down). */
        float b0 = a0 + (a1 - a0) * i / n - FE_PI / 2, b1 = a0 + (a1 - a0) * (i + 1) / n - FE_PI / 2;
        FeUi_Quad4(x + cosf(b0) * r1, y + sinf(b0) * r1, x + cosf(b1) * r1, y + sinf(b1) * r1, x + cosf(b1) * r0,
                   y + sinf(b1) * r0, x + cosf(b0) * r0, y + sinf(b0) * r0, c, c, c, c);
    }
}

void FeUi_Ring(float x, float y, float r, float width, FeCol c)
{
    FeUi_Arc(x, y, r, width, 0, 2 * FE_PI, c);
}

void FeUi_Star(float x, float y, float r, float rot, FeCol c)
{
    for (int i = 0; i < 10; i++)
    {
        float a0 = rot + i * FE_PI / 5 - FE_PI / 2, a1 = rot + (i + 1) * FE_PI / 5 - FE_PI / 2;
        float r0 = i % 2 ? r * .45f : r, r1 = i % 2 ? r : r * .45f;
        FeUi_V(x, y, c), FeUi_V(x + cosf(a0) * r0, y + sinf(a0) * r0, c), FeUi_V(x + cosf(a1) * r1, y + sinf(a1) * r1, c);
    }
}

void FeUi_Heart(float x, float y, float r, FeCol c)
{
    float lobe = r * .52f;

    FeUi_Disc(x - lobe * .92f, y - r * .25f, lobe, c);
    FeUi_Disc(x + lobe * .92f, y - r * .25f, lobe, c);
    FeUi_V(x - r * .98f, y - r * .05f, c), FeUi_V(x + r * .98f, y - r * .05f, c), FeUi_V(x, y + r * .95f, c);
    FeUi_Rect(x - lobe, y - r * .3f, lobe * 2, r * .3f, c);
}

/* ---------- boxes ---------- */

static void ColTo(float out[4], FeCol c)
{
    out[0] = c.r, out[1] = c.g, out[2] = c.b, out[3] = c.a;
}

void FeUi_Box(FeMat m, float w, float h, float radius, FeCol top, FeCol bottom, FeCol border, float borderW,
              float alpha)
{
    FeBox b = {0};

    if (alpha <= 0)
        return;
    ColTo(b.top, top), ColTo(b.bottom, bottom), ColTo(b.border, border);
    b.borderWidth = borderW, b.radius = radius;
    FeDraw_Box(m.m, w, h, &b, alpha);
}

void FeUi_Shadow(FeMat m, float w, float h, float radius, float blur, FeCol c)
{
    float col[4];

    if (c.a <= 0)
        return;
    ColTo(col, c);
    FeDraw_BoxShadow(m.m, w, h, radius, blur, col);
}

void FeUi_Pill(FeMat m, float w, float h, float alpha)
{
    FeUi_Box(m, w, h, h / 2, FeUi_A(FE_WHITE, .94f), FeUi_A(FE_WHITE, .94f), FE_HEX(0x2c63b9, .25f), 3, alpha);
}

void FeUi_Selected(FeMat m, float w, float h, float radius, float alpha)
{
    FeUi_Shadow(FeUi_Mul(m, FeUi_T(0, 10)), w, h, radius, 24, FE_HEX(0x0a1a44, .35f * alpha));
    FeUi_Box(m, w, h, radius, FE_BLUE_TOP, FE_BLUE_BOTTOM, FE_WHITE, 7, alpha);
}

void FeUi_Panel(FeMat m, float w, float h, float alpha)
{
    FeUi_Shadow(FeUi_Mul(m, FeUi_T(0, 18)), w, h, 40, 40, FE_HEX(0x000000, .35f * alpha));
    FeUi_Box(m, w, h, 40, FE_HEX(0x0e1838, .96f), FE_HEX(0x0e1838, .96f), FE_HEX(0xffffff, .12f), 3, alpha);
}

void FeUi_Badge(const char *title, float x, float y, float alpha)
{
    FeUi_BadgeFit(title, x, y, alpha, gFeUi.w - 160);
}

void FeUi_BadgeFit(const char *title, float x, float y, float alpha, float width)
{
    float size = 46, tw = FeUi_TextWidth(title, size, FE_FONT_BLACK) + size * .12f * 8, h = 92;
    float room = width - 68 - 2 * 60, w, spin = gFeUi.t * 1.6f;

    /* (A long title in smaller letters, the badge no wider than the screen.) */
    if (tw > room)
        size *= room / tw, tw = room;
    w = tw + 68 + 2 * 60;

    if (alpha <= 0)
        return;
    FeUi_Shadow(FeUi_T(x, y + 10), w, h, h / 2, 30, FE_HEX(0x000000, .3f * alpha));
    FeUi_Box(FeUi_T(x, y), w, h, h / 2, FE_NAVY, FE_NAVY, FE_WHITE, 6, alpha);
    FeUi_Pokeball(FeUi_TRS(x - w / 2 + 50, y, spin, 1, 1), 22, alpha);
    FeUi_Pokeball(FeUi_TRS(x + w / 2 - 50, y, -spin, 1, 1), 22, alpha);
    {
        FeTextStyle s = {FE_FONT_BLACK, size, {1, 1, 1, 1}, {0}, 0, {0}, {0}, 0, .5f, .06f};

        FeDraw_Text(title, FE_ID.m, x, y, &s, alpha);
    }
}

void FeUi_MenuBackground(float tint)
{
    float w = gFeUi.w, h = gFeUi.h, t = gFeUi.t, step = 7, off = fmodf(t * 14, step);
    FeCol b = FeUi_Board(gFeUi.field, false);
    FeCol top = FeUi_Mix(FE_WHITE, b, .06f * tint), bottom = FeUi_Mix(FE_HEX(0xdfe9f3, 1), b, .14f * tint);

    FeUi_Quad4(0, -gFeUi.above, w, -gFeUi.above, w, h + gFeUi.below, 0, h + gFeUi.below, top, top, bottom, bottom);
    for (float y = -step * (1 + ceilf(gFeUi.above / step)) + off; y < h + gFeUi.below; y += step)
        FeUi_Rect(0, y, w, 2.2f, (FeCol){170 / 255.0f, 195 / 255.0f, 220 / 255.0f, .16f});
    FeUi_Flush(FE_ID, 1);
    for (int i = 0; i < 6; i++)
    {
        float r = 180 + 90 * (i % 3), sp = 18 + 7 * i;
        float x = (fmodf(i * .37f + t * sp / w, 1.4f) - .2f) * w;
        float y = fmodf(i * .61f + .1f, 1) * h + sinf(t * .4f + i) * 30;
        FeCol c = FeUi_Mix((FeCol){44 / 255.0f, 99 / 255.0f, 185 / 255.0f, .07f}, FeUi_A(b, .07f), tint);

        FeUi_Ring(0, 0, r, 26, c);
        FeUi_Line(-r, 0, -r * .32f, 0, 26, c);
        FeUi_Line(r * .32f, 0, r, 0, 26, c);
        FeUi_Ring(0, 0, r * .32f, 26, c);
        FeUi_Flush(FeUi_TRS(x, y, t * .15f * (i % 2 ? 1 : -1) + i, 1, 1), 1);
    }
}

void FeUi_Dialog(const char *title, const char *text, const char *aWord, const char *bWord, bool loses, float k)
{
    float e = FeUi_OutBack(FeUi_Clamp01(k), 1.4f), w = gFeUi.land ? 980 : 900, h = 420;
    float cx = gFeUi.w / 2, cy = gFeUi.h / 2, bw = 300, bh = 90, by = cy + h / 2 - 90;
    float wide = FeUi_TextWidth(text, 32, FE_FONT_BOLD), room = w - 80;
    bool keys = gFeUi.glyphs == FE_GLYPHS_KEYBOARD;
    FeMat m;

    if (k <= 0)
        return;
    if (FeUi_ByTouch())
        h = 246 + FeUi_AnswersH((aWord != NULL) + (bWord != NULL)) + 46;
    m = FeUi_Mul(FeUi_T(cx, cy), FeUi_TRS(0, 0, 0, .85f + .15f * e, .85f + .15f * e));
    FeUi_Rect(0, -gFeUi.above, gFeUi.w, gFeUi.above + gFeUi.h + gFeUi.below, FE_HEX(0x0a1430, .55f));
    FeUi_Flush(FE_ID, FeUi_Clamp01(k * 2));
    FeUi_Hit(FE_HIT_NONE, 0, cx, cy, gFeUi.w, gFeUi.h);
    FeUi_Panel(m, w, h, FeUi_Clamp01(k * 2));
    FeUi_Title(title, FE_ID, cx, cy - h / 2 + 90, FeUi_FitSize(title, w - 100, 54, FE_FONT_BLACK), .5f,
               FeUi_Clamp01(k * 2));
    /* (Smaller if a language needs it; in two lines if it is much longer.) */
    if (wide > room * 1.35f)
        FeUi_Lines(text, cx, cy - h / 2 + 170, room, 32, FE_HEX(0xc9d6f2, 1), 2, FeUi_Clamp01(k * 2));
    else
        FeUi_Text(text, FE_ID, cx, cy - h / 2 + 190, wide > room ? 32 * room / wide : 32, FE_FONT_BOLD, FE_HEX(0xc9d6f2, 1), .5f,
                  FeUi_Clamp01(k * 2));
    if (FeUi_ByTouch())
    {
        FeUi_Answers(aWord, bWord, loses, cx, cy - h / 2 + 246, FeUi_AnswerW(), FeUi_Clamp01(k * 2));
        return;
    }
    for (int i = 0; i < 2; i++)
    {
        const char *word = i == 0 ? aWord : bWord;
        float x = aWord == NULL ? cx : cx + (i == 0 ? -1 : 1) * (bw / 2 + 20);

        if (word == NULL)
            continue;
        if (i == 0)
            FeUi_Selected(FeUi_T(x, by), bw, bh, bh / 2, FeUi_Clamp01(k * 2));
        else
            FeUi_Pill(FeUi_T(x, by), bw, bh, FeUi_Clamp01(k * 2));
        FeUi_Glyph(i == 0 ? FE_BTN_A : FE_BTN_B, x - bw / 2 + (keys ? 64 : 50), by, 46, FeUi_Clamp01(k * 2));
        {
            /* (Between the button's glyph, if it is drawn, and the edge.) */
            float tx = x + FeUi_Beside(keys ? 36 : 22);
            float left = FeUi_ByTouch() ? x - bw / 2 + 24 : x - bw / 2 + (keys ? 64 : 50) + 33;

            FeUi_TextFit(word, FE_ID, tx, by, 36, FE_FONT_BLACK, i == 0 ? FE_WHITE : FE_NAVY, .5f,
                         FeUi_Clamp01(k * 2), 2 * fminf(tx - left, x + bw / 2 - 24 - tx));
        }
        FeUi_Hit(FE_HIT_BUTTON, i == 0 ? FE_BTN_A : FE_BTN_B, x, by, bw, bh * 1.2f);
    }
}

/* ---------- text ---------- */

/* The letter at *s (UTF-8), *s moved past it. */
static unsigned Letter(const char **s)
{
    const unsigned char *p = (const unsigned char *)*s;
    unsigned c = *p++;
    int more = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : c >= 0xc0 ? 1 : 0;

    c &= more == 3 ? 7 : more == 2 ? 15 : more == 1 ? 31 : 0xff;
    for (; more > 0 && (*p & 0xc0) == 0x80; more--)
        c = c << 6 | (*p++ & 63);
    *s = (const char *)p;
    return c;
}

/* Japanese (and the rest of CJK): a line may break between two letters. */
static bool Ideographic(unsigned c)
{
    return (c >= 0x2e80 && c < 0xa000) || (c >= 0xf900 && c < 0xfb00) || (c >= 0xff00 && c < 0xffa0);
}

/* What Japanese does not start a line with (kinsoku): closing marks, ー,
 * small kana; nor end one with: opening marks. */
static bool NoLineStart(unsigned c)
{
    static const char kNo[] = "、。，．・：；？！ー～〜）」』】〕〉》］｝"
                              "ぁぃぅぇぉっゃゅょゎゕゖァィゥェォッャュョヮヵヶ々ゝゞヽヾ"
                              ",.:;?!)]}%";
    const char *s = kNo;

    while (*s)
        if (Letter(&s) == c)
            return true;
    return false;
}

static bool NoLineEnd(unsigned c)
{
    return c == 0xff08 || c == 0x300c || c == 0x300e || c == 0x3010 || c == 0x3014 || c == 0x3008 ||
           c == 0x300a || c == 0xff3b || c == 0xff5b || c == '(' || c == '[' || c == '{';
}

#define SOFT_HYPHEN 0xad

/* Whether a line may break between a and b. */
static bool Breaks(unsigned a, unsigned b)
{
    if (b == ' ' || NoLineStart(b) || NoLineEnd(a))
        return false;
    /* (Not after a hyphen: English broke only at spaces, and a word that
     * needs a break gets a soft hyphen.) */
    if (a == ' ' || a == SOFT_HYPHEN)
        return true;
    return Ideographic(a) || Ideographic(b);
}

static void Copy(char *line, int lineSize, const char *s, size_t n, bool hyphen)
{
    size_t at = 0;

    if (lineSize < 2)
    {
        if (lineSize == 1)
            line[0] = 0;
        return;
    }
    if (n > (size_t)lineSize - 2)
        for (n = (size_t)lineSize - 2; n > 0 && ((unsigned char)s[n] & 0xc0) == 0x80;)
            n--;
    memcpy(line, s, n);
    at = n;
    /* (A soft hyphen left in the line is drawn as nothing.) */
    if (hyphen)
        line[at++] = '-';
    line[at] = 0;
}

const char *FeUi_BreakLine(const char *text, float width, float size, int font, char *line, int lineSize)
{
    const char *s = text, *cut = NULL;
    unsigned prev = 0;
    bool hyphen = false, spaces = (font & FE_BREAK_SPACES) != 0;
    float w = 0, dash;

    font &= ~FE_BREAK_SPACES;
    dash = FeUi_TextWidth("-", size, font);

    while (*s != 0 && *s != '\n')
    {
        const char *at = s;
        unsigned c = Letter(&s);
        char one[8];

        /* (At a soft hyphen only if the - it becomes fits too.) */
        if (at != text && Breaks(prev, c) && (prev != SOFT_HYPHEN || w + dash <= width))
            cut = at, hyphen = prev == SOFT_HYPHEN;
        memcpy(one, at, (size_t)(s - at));
        one[s - at] = 0;
        w += FeUi_TextWidth(one, size, font);
        if (w > width && (c != ' ' || spaces) && at != text)
        {
            const char *end;

            if (cut == NULL) /* one word, longer than the line */
                cut = at, hyphen = false;
            for (end = cut; end > text && end[-1] == ' ';)
                end--;
            Copy(line, lineSize, text, (size_t)(end - text), hyphen);
            while (*cut == ' ')
                cut++;
            return cut;
        }
        prev = c;
    }
    {
        const char *end = s;

        while (end > text && end[-1] == ' ')
            end--;
        Copy(line, lineSize, text, (size_t)(end - text), false);
    }
    return *s == '\n' ? s + 1 : s;
}

int FeUi_CountLines(const char *text, float width, float size, int font)
{
    char line[512];
    int n = 0;

    while (*text != 0)
        text = FeUi_BreakLine(text, width, size, font, line, sizeof(line)), n++;
    return n;
}

/* text broken into lines no wider than width (FeUi_BreakLine); draws them if
 * it is given a place. Returns how many. */
static int Broken(const char *text, float width, float size, float cx, float y, FeCol c, float alpha, bool draw)
{
    int lines = 0;

    while (*text != 0)
    {
        char line[512];

        text = FeUi_BreakLine(text, width, size, FE_FONT_BOLD, line, sizeof(line));
        if (draw)
            FeUi_Text(line, FE_ID, cx, y + lines * size * 1.4f, size, FE_FONT_BOLD, c, .5f, alpha);
        lines++;
    }
    return lines;
}

float FeUi_Lines(const char *text, float cx, float y, float width, float size, FeCol c, int most, float alpha)
{
    const float least = size * .7f;

    while (size > least && Broken(text, width, size, cx, y, c, 0, false) > most)
        size -= 1;
    /* As narrow as they can be: no word alone in the last one. */
    for (int lines = Broken(text, width, size, cx, y, c, 0, false), i = 0; i < 12; i++)
    {
        if (lines < 2 || Broken(text, width * .95f, size, cx, y, c, 0, false) > lines)
            break;
        width *= .95f;
    }
    return y + Broken(text, width, size, cx, y, c, alpha, true) * size * 1.4f;
}

void FeUi_Text(const char *s, FeMat m, float x, float y, float size, int font, FeCol c, float align, float alpha)
{
    FeTextStyle st = {font, size, {c.r, c.g, c.b, c.a}, {0}, 0, {0}, {0}, 0, align, 0};
    const char *icon = FeUi_FindIcon(s);

    if (icon == NULL)
    {
        FeDraw_Text(s, m.m, x, y, &st, alpha);
        return;
    }
    /* Buttons among the words: piece by piece from the left. */
    x -= FeUi_TextWidth(s, size, font) * align;
    st.align = 0;
    for (; *s != 0; icon = FeUi_FindIcon(s))
    {
        char piece[512];
        size_t n = icon != NULL ? (size_t)(icon - s) : strlen(s);

        n = n < sizeof(piece) - 1 ? n : sizeof(piece) - 1;
        memcpy(piece, s, n), piece[n] = 0;
        if (n > 0)
            FeDraw_Text(piece, m.m, x, y, &st, alpha), x += FeUi_TextWidth(piece, size, font);
        s += n;
        if (s == icon)
        {
            float w = FeUi_IconWidth(icon, size), at = x + w / 2;

            FeUi_Icon(icon, m.m[0] * at + m.m[2] * y + m.m[4], m.m[1] * at + m.m[3] * y + m.m[5],
                      size * hypotf(m.m[0], m.m[1]), c.r + c.g + c.b > 1.8f, alpha * c.a);
            x += w, s += 3;
        }
    }
}

void FeUi_Title(const char *s, FeMat m, float x, float y, float size, float align, float alpha)
{
    FeCol n = FE_NAVY;
    FeTextStyle st = {FE_FONT_BLACK, size, {1, 1, 1, 1}, {n.r, n.g, n.b, 1}, .14f,
                      {0.02f, 0.04f, 0.12f, .45f}, {0, .07f}, .05f, align, .01f};

    FeDraw_Text(s, m.m, x, y, &st, alpha);
}

float FeUi_TextWidth(const char *s, float size, int font)
{
    FeTextStyle st = {font, size, {0}, {0}, 0, {0}, {0}, 0, 0, 0};
    const char *icon = FeUi_FindIcon(s);
    float w = 0;

    for (; icon != NULL; icon = FeUi_FindIcon(s))
    {
        char piece[512];
        size_t n = (size_t)(icon - s) < sizeof(piece) - 1 ? (size_t)(icon - s) : sizeof(piece) - 1;

        memcpy(piece, s, n), piece[n] = 0;
        w += (n > 0 ? FeDraw_TextWidth(piece, &st) : 0) + FeUi_IconWidth(icon, size);
        s = icon + 3;
    }
    return w + (*s != 0 ? FeDraw_TextWidth(s, &st) : 0);
}

float FeUi_FitSize(const char *s, float width, float size, int font)
{
    float w = FeUi_TextWidth(s, size, font);

    /* (Never under a quarter: a room worked out as nothing or less would
     * make the text vanish or turn round.) */
    return w > width && w > 0 ? fmaxf(size * width / w, size * .25f) : size;
}

void FeUi_TextFit(const char *s, FeMat m, float x, float y, float size, int font, FeCol c, float align, float alpha,
                  float width)
{
    FeUi_Text(s, m, x, y, FeUi_FitSize(s, width, size, font), font, c, align, alpha);
}

/* ---------- pokeball ---------- */

static void HalfDisc(float r, float rot, FeCol c)
{
    int n = Segments(r) / 2 + 2;

    for (int i = 0; i < n; i++)
    {
        float a0 = rot + FE_PI + i * FE_PI / n, a1 = rot + FE_PI + (i + 1) * FE_PI / n;
        FeUi_V(0, 0, c), FeUi_V(cosf(a0) * r, sinf(a0) * r, c), FeUi_V(cosf(a1) * r, sinf(a1) * r, c);
    }
}

/* The mockup's 40 x 40 ball (radius 18, outlines 3), r its outer radius. */
static void BallShape(float s)
{
    HalfDisc(18 * s, 0, FE_RED);
    HalfDisc(18 * s, FE_PI, FE_WHITE);
    FeUi_Rect(-18 * s, -1.5f * s, 36 * s, 3 * s, FE_NAVY);
    FeUi_Ring(0, 0, 18 * s, 3 * s, FE_NAVY);
    FeUi_Disc(0, 0, 5.5f * s, FE_WHITE);
    FeUi_Ring(0, 0, 5.5f * s, 3 * s, FE_NAVY);
}

void FeUi_Pokeball(FeMat m, float r, float alpha)
{
    if (alpha <= 0)
        return;
    /* (m turns and scales it about (0, 0); r and a little more.) */
    float reach = r * 1.05f * fmaxf(hypotf(m.m[0], m.m[1]), hypotf(m.m[2], m.m[3])) + 1;

    FeDraw_BeginGroupIn(m.m[4] - reach, m.m[5] - reach, m.m[4] + reach, m.m[5] + reach);
    BallShape(r / 19.5f);
    FeUi_Flush(m, 1);
    FeDraw_EndGroup(alpha);
}

/* ---------- buttons (their glyphs: fe_buttons.c) ---------- */

void FeUi_TapButtons(const int *buttons, const char *const *words, int count, float alpha)
{
    FeUi_TapButtonsAt(buttons, words, count, alpha, 1, gFeUi.h - 78 - gFeUi.foot, gFeUi.land);
}

void FeUi_TapButtonsAt(const int *buttons, const char *const *words, int count, float alpha, float k, float y,
                       bool right)
{
    float size = 34 * k, gap = 22 * k, h = 92 * k, w = -gap, ws[8], x, wordsW = 0;
    float room = gFeUi.w - 80, pad = 80 * k;

    if (alpha <= 0 || count <= 0)
        return;
    count = count > 8 ? 8 : count;
    for (int i = 0; i < count; i++)
        wordsW += FeUi_TextWidth(words[i], size, FE_FONT_BLACK);
    /* (Smaller letters if a language's words do not fit across.) */
    if (wordsW + count * (pad + gap) - gap > room)
        size *= fmaxf(.4f, (room - count * (pad + gap) + gap) / wordsW);
    for (int i = 0; i < count; i++)
        w += (ws[i] = fmaxf(190 * k, FeUi_TextWidth(words[i], size, FE_FONT_BLACK) + pad)) + gap;
    /* (A short word's button is wider than it needs: not if they then go over the edges.) */
    for (int i = 0; i < count && w > room; i++)
    {
        float narrow = fmaxf(FeUi_TextWidth(words[i], size, FE_FONT_BLACK) + pad, ws[i] - (w - room));

        w -= ws[i] - narrow, ws[i] = narrow;
    }
    x = right ? gFeUi.w - w - 40 : (gFeUi.w - w) / 2;
    for (int i = 0; i < count; i++)
    {
        FeMat m = FeUi_T(x + ws[i] / 2, y);
        /* What goes on is the blue one; leaving and the rest, white. */
        bool main = buttons[i] == FE_BTN_A || buttons[i] == FE_BTN_START;

        FeUi_Shadow(FeUi_Mul(m, FeUi_T(0, 8)), ws[i], h, h / 2, 20, FE_HEX(0x0a1430, .35f * alpha));
        if (main)
            FeUi_Box(m, ws[i], h, h / 2, FE_BLUE_TOP, FE_BLUE_BOTTOM, FE_WHITE, 5, alpha);
        else
            FeUi_Box(m, ws[i], h, h / 2, FE_WHITE, FE_HEX(0xe9f0fb, 1), FE_HEX(0x2c63b9, .35f), 4, alpha);
        FeUi_Text(words[i], m, 0, 0, size, FE_FONT_BLACK, main ? FE_WHITE : FE_NAVY, .5f, alpha);
        if (alpha > .5f)
            FeUi_Hit(FE_HIT_BUTTON, buttons[i], x + ws[i] / 2, y, ws[i] + gap, h * 1.3f);
        x += ws[i] + gap;
    }
}

#define ANSWERS_GAP (gFeUi.land ? 32.0f : 26.0f)

float FeUi_AnswerW(void)
{
    return gFeUi.land ? 420 : 680;
}

float FeUi_AnswerH(void)
{
    return gFeUi.land ? 104 : 138;
}

float FeUi_AnswersH(int count)
{
    return gFeUi.land ? FeUi_AnswerH() : count * FeUi_AnswerH() + (count - 1) * ANSWERS_GAP;
}

void FeUi_Answer(FeAnswer look, int button, const char *word, float cx, float cy, float w, float alpha)
{
    const float h = FeUi_AnswerH();
    const bool no = look == FE_ANSWER_NO, loses = look == FE_ANSWER_LOSES;
    const FeMat m = FeUi_T(cx, cy);

    if (alpha <= 0)
        return;
    FeUi_Shadow(FeUi_Mul(m, FeUi_T(0, 8)), w, h, h / 2, 20, FE_HEX(0x0a1430, .35f * alpha));
    if (no)
        FeUi_Box(m, w, h, h / 2, FE_WHITE, FE_HEX(0xe9f0fb, 1), FE_HEX(0x2c63b9, .35f), 4, alpha);
    else
        FeUi_Box(m, w, h, h / 2, loses ? FE_HEX(0xf0485e, 1) : FE_BLUE_TOP, loses ? FE_HEX(0xbf1730, 1) : FE_BLUE_BOTTOM,
                 FE_WHITE, 6, alpha);
    FeUi_TextFit(word, FE_ID, cx, cy, gFeUi.land ? 42 : 48, FE_FONT_BLACK, no ? FE_NAVY : FE_WHITE, .5f, alpha, w - 60);
    if (alpha > .5f)
        FeUi_Hit(FE_HIT_BUTTON, button, cx, cy, w, h + 26);
}

void FeUi_Answers(const char *yes, const char *no, bool loses, float cx, float top, float w, float alpha)
{
    const bool both = yes != NULL && no != NULL;
    const float y = top + FeUi_AnswerH() / 2;
    /* From the first to the second: beside it if wide, else under it. */
    const float across = both && gFeUi.land ? w + ANSWERS_GAP : 0, down = both && !gFeUi.land ? FeUi_AnswerH() + ANSWERS_GAP : 0;

    if (yes != NULL)
        FeUi_Answer(loses ? FE_ANSWER_LOSES : FE_ANSWER_YES, FE_BTN_A, yes, cx + across / 2, y, w, alpha);
    if (no != NULL)
        FeUi_Answer(FE_ANSWER_NO, FE_BTN_B, no, cx - across / 2, y + down, w, alpha);
}

void FeUi_AnswersFloat(const char *yes, const char *no, float cx, float bottom, float alpha)
{
    /* (Alone, upright, each stays at its height.) */
    FeUi_Answers(yes, no, false, cx, bottom - FeUi_AnswersH(yes != NULL ? 2 : 1), FeUi_AnswerW(), alpha);
}

void FeUi_Prompts(const int *buttons, const char *const *words, int count, float alpha)
{
    float s = 44, gap = 30, pad = 30, h = 80, w = pad * 2 - gap, ws[8], x, x0, y = gFeUi.h - 64 - gFeUi.foot;
    float size = s * .6f, wordsW = 0;

    if (FeUi_ByTouch())
    {
        /* The D-pad's are what a finger does by itself. */
        int taps[8], n = 0;
        const char *tapWords[8];

        for (int i = 0; i < count && n < 8; i++)
            if (buttons[i] != FE_BTN_UPDOWN && buttons[i] != FE_BTN_LEFTRIGHT)
                taps[n] = buttons[i], tapWords[n++] = words[i];
        FeUi_TapButtons(taps, tapWords, n, alpha);
        return;
    }
    if (alpha <= 0 || count <= 0 || !gNxSettings.hints)
        return;
    count = count > 8 ? 8 : count;
    for (int i = 0; i < count; i++)
    {
        float tw = FeUi_TextWidth(words[i], size, FE_FONT_BLACK);

        ws[i] = FeUi_GlyphWidth(buttons[i], s) + 12 + tw;
        w += ws[i] + gap;
        wordsW += tw;
    }
    /* (Smaller words if a language's do not fit across.) */
    if (w > gFeUi.w - 80 && wordsW > 0)
    {
        float k = fmaxf(.4f, 1 - (w - (gFeUi.w - 80)) / wordsW);

        size *= k, w -= wordsW * (1 - k);
        for (int i = 0; i < count; i++)
            ws[i] = FeUi_GlyphWidth(buttons[i], s) + 12 + FeUi_TextWidth(words[i], size, FE_FONT_BLACK);
    }
    x0 = gFeUi.land ? gFeUi.w - w - 40 : (gFeUi.w - w) / 2;
    FeUi_Box(FeUi_T(x0 + w / 2, y), w, h, h / 2, FeUi_A(FE_WHITE, .9f), FeUi_A(FE_WHITE, .9f), FE_WHITE, 0, alpha);
    x = x0 + pad;
    for (int i = 0; i < count; i++)
    {
        float gw = FeUi_GlyphWidth(buttons[i], s);

        FeUi_Glyph(buttons[i], x + gw / 2, y, s, alpha);
        FeUi_Text(words[i], FE_ID, x + gw + 12, y, size, FE_FONT_BLACK, FE_NAVY, 0, alpha);
        if (alpha > .5f)
            FeUi_Hit(FE_HIT_BUTTON, buttons[i], x + ws[i] / 2, y, ws[i] + gap, h * 1.3f);
        x += ws[i] + gap;
    }
}

void FeUi_Steps(int now, const char *name, float y)
{
    enum { STEPS = 4 };
    /* (The step's name no wider than leaves room for the prompts beside it.) */
    const float r = 20, gap = 34, size = FeUi_FitSize(name, gFeUi.land ? gFeUi.w * .3f : gFeUi.w - 494, 26, FE_FONT_BLACK);
    const float named = 12 + FeUi_TextWidth(name, size, FE_FONT_BLACK);
    float w = STEPS * 2 * r + (STEPS - 1) * gap + named + 56, x = gFeUi.land ? 40 : (gFeUi.w - w) / 2;
    FeCol track = FE_HEX(0xdde5f2, 1), pale = FE_HEX(0x8592ad, 1);

    FeUi_Box(FeUi_T(x + w / 2, y), w, 72, 36, FeUi_A(FE_WHITE, .9f), FeUi_A(FE_WHITE, .9f), FE_WHITE, 0, 1);
    x += 28;
    for (int i = 1; i <= STEPS; i++)
    {
        char number[2] = {(char)('0' + i), 0};

        if (i > 1)
            FeUi_Line(x - gap + 8, y, x - 8, y, 5, i <= now ? FE_BLUE_TOP : track);
        FeUi_Disc(x + r, y, r, i < now ? FE_GREEN : i == now ? FE_BLUE_BOTTOM : track);
        if (i < now)
        {
            FeUi_Line(x + r - 9, y, x + r - 3, y + 7, 4.5f, FE_WHITE);
            FeUi_Line(x + r - 3, y + 7, x + r + 10, y - 7, 4.5f, FE_WHITE);
        }
        FeUi_Flush(FE_ID, 1);
        if (i >= now)
            FeUi_Text(number, FE_ID, x + r, y, 24, FE_FONT_BLACK, i == now ? FE_WHITE : pale, .5f, 1);
        if (i == now)
            FeUi_Text(name, FE_ID, x + 2 * r + 12, y, size, FE_FONT_BLACK, FE_NAVY, 0, 1);
        x += 2 * r + gap + (i == now ? named : 0);
    }
}

/* ---------- hits ---------- */

#define MAX_HITS 96
static struct
{
    FeMenuHit hit;
    float x0, y0, x1, y1;
} sHits[MAX_HITS];
static int sHitCount;

void FeUi_ClearHits(void)
{
    sHitCount = 0;
}

void FeUi_Hit(int kind, int index, float cx, float cy, float w, float h)
{
    if (sHitCount >= MAX_HITS)
        return;
    sHits[sHitCount].hit = (FeMenuHit){kind, index};
    sHits[sHitCount].x0 = cx - w / 2, sHits[sHitCount].x1 = cx + w / 2;
    sHits[sHitCount].y0 = cy - h / 2, sHits[sHitCount].y1 = cy + h / 2;
    sHitCount++;
}

FeMenuHit FeUi_HitTest(float x, float y)
{
    float dx = gFeUi.unit > 0 ? x / gFeUi.unit : x, dy = gFeUi.unit > 0 ? y / gFeUi.unit : y;

    dy -= gFeUi.above;
    for (int i = sHitCount - 1; i >= 0; i--)
        if (dx >= sHits[i].x0 && dx < sHits[i].x1 && dy >= sHits[i].y0 && dy < sHits[i].y1)
            return sHits[i].hit;
    return (FeMenuHit){FE_HIT_NONE, 0};
}
