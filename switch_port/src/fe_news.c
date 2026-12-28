/* What has changed since the last version played: see fe_news.h. */
#include <stdio.h>
#include <string.h>

#include "fe_news.h"
#include "fe_news_data.h"
#include "fe_options.h"
#include "fe_step.h"
#include "nx_settings.h"
#include "nx_sfx.h"

#if defined(__SWITCH__)
#define PLATFORM FE_NEWS_SWITCH
#elif defined(NX_PHONE)
#define PLATFORM FE_NEWS_ANDROID
#else
#define PLATFORM FE_NEWS_PC
#endif

#define SIZE 38.0f     /* the letters', in 1080ths of the screen's shorter side */
#define STEP 100.0f    /* a press of up or down, or a notch of the wheel: about two lines */
#define DEAF_FRAMES 20 /* a press meant for the menu does not close it unseen */

static struct
{
    bool open;
    int since;     /* the versions after this one */
    unsigned held; /* frames since it opened */
    unsigned frames;
    /* The list, when it is higher than its room: where it is, where it goes,
     * and how far it can (known once drawn). */
    float scroll, goal, most;
    float dragFrom, velocity; /* a finger's: where it took the list, and a fling's, per frame */
    float last;               /* where it was a frame ago */
    bool dragging;
    unsigned turning; /* frames up or down has been held */
} S;

/* Shown: this version's changes, and those of the versions before it after
 * S.since. */
static bool Shown(const FeNewsVersion *v)
{
    if (v->version > NxSettings_ThisVersion() || v->version <= S.since)
        return false;
    for (int i = 0; i < v->count; i++)
        if ((v->lines[i].platforms & PLATFORM) != 0)
            return true;
    return false;
}

static bool Any(void)
{
    for (int i = 0; i < kFeNewsCount; i++)
        if (Shown(&kFeNews[i]))
            return true;
    return false;
}

static void Open(int since)
{
    S.open = true;
    S.since = since;
    S.held = S.turning = 0;
    S.scroll = S.goal = S.most = S.velocity = 0;
    S.dragging = false;
    NxSfx_Play(NX_SFX_WIPE_OUT);
}

void FeNews_Open(void)
{
    if (!S.open)
        Open(0);
}

bool FeNews_Offer(void)
{
    int last = gNxSettings.versionPlayed;

    if (S.open)
        return true;
    if (last >= NxSettings_ThisVersion())
        return false;
    NxSettings_KeepVersion();
    S.since = last;
    if (!Any())
        return false;
    Open(last);
    return true;
}

bool FeNews_IsOpen(void)
{
    return S.open;
}

void FeNews_Wheel(float notches)
{
    S.velocity = 0;
    S.goal = FeUi_Clamp(S.goal - notches * STEP, 0, S.most);
}

void FeNews_Drag(float distance, bool first)
{
    if (first)
        S.dragFrom = S.scroll + distance, S.last = S.scroll, S.velocity = 0;
    S.dragging = true;
    S.scroll = S.goal = FeUi_Clamp(S.dragFrom - distance, 0, S.most);
}

void FeNews_LetGo(void)
{
    S.dragging = false;
    if (gNxSettings.reduceMotion)
        S.velocity = 0;
}

/* The list's place, a frame on: up and down move it, a line or two each press
 * and on while held; a fling dies away. */
static void Scroll(uint16_t pressed, uint16_t held)
{
    const int way = ((held & FE_STEP_DOWN) != 0) - ((held & FE_STEP_UP) != 0);

    S.turning = way != 0 ? S.turning + 1 : 0;
    if (way != 0 || (pressed & (FE_STEP_UP | FE_STEP_DOWN)) != 0)
        S.velocity = 0;
    if ((pressed & (FE_STEP_UP | FE_STEP_DOWN)) != 0)
        S.goal += (pressed & FE_STEP_DOWN) != 0 ? STEP : -STEP;
    else if (S.turning > 18)
        S.goal += way * (S.turning < 90 ? 14.0f : 30.0f);
    if (S.dragging)
        S.velocity = (S.velocity + S.scroll - S.last) / 2, S.last = S.scroll;
    else if (S.velocity != 0)
    {
        S.scroll = S.goal += S.velocity;
        S.velocity = fabsf(S.velocity) < .2f ? 0 : S.velocity * .945f;
    }
    S.goal = FeUi_Clamp(S.goal, 0, S.most);
    S.scroll = gNxSettings.reduceMotion || fabsf(S.goal - S.scroll) < .5f ? S.goal : S.scroll + (S.goal - S.scroll) * .2f;
    S.scroll = FeUi_Clamp(S.scroll, 0, S.most);
}

bool FeNews_Update(uint16_t pressed, uint16_t held)
{
    if (!S.open)
        return false;
    Scroll(pressed, held);
    if (++S.held > DEAF_FRAMES && (pressed & (FE_STEP_A | FE_STEP_B | FE_STEP_START)) != 0)
    {
        S.open = false;
        NxFrontend_MenuSound(1);
    }
    return S.open;
}

/* What is seen of the list: whole between y0 and y1, gone a little further. */
typedef struct
{
    float y0, y1;
} View;

static float Seen(const View *view, float y)
{
    return FeUi_Clamp01(1 - (view->y0 - y) / 28) * FeUi_Clamp01(1 - (y - view->y1) / 28);
}

/* One change, its lines from the left; returns how high it is. No view: only
 * measured. */
static float Change(const char *text, float x, float y, float width, const View *view, float alpha)
{
    char line[400];
    float top = y;

    while (*text != 0)
    {
        text = FeUi_BreakLine(text, width, SIZE, FE_FONT_BOLD, line, sizeof(line));
        if (view != NULL && Seen(view, y) > 0)
            FeUi_Text(line, FE_ID, x, y, SIZE, FE_FONT_BOLD, FE_STEP_GREY, 0, alpha * Seen(view, y));
        y += SIZE * 1.35f;
    }
    return y - top;
}

/* The versions' names and changes from y down, the newest first; returns how
 * high they are. No view: only measured. */
static float List(float x, float y, float width, const View *view, float alpha)
{
    const float indent = SIZE * 1.25f;
    float top = y;

    for (int i = 0; i < kFeNewsCount; i++)
    {
        const FeNewsVersion *v = &kFeNews[i];
        char name[96];

        if (!Shown(v))
            continue;
        if (y > top)
            y += SIZE * .35f;
        if (view != NULL && Seen(view, y) > 0)
        {
            FeTextf(TX_NEWS_VERSION, name, sizeof(name), v->name);
            FeUi_TextFit(name, FE_ID, x, y, SIZE * 1.2f, FE_FONT_BLACK, FE_NAVY, 0, alpha * Seen(view, y), width);
        }
        y += SIZE * 1.8f;
        for (int j = 0; j < v->count; j++)
        {
            const FeNewsLine *l = &v->lines[j];

            if ((l->platforms & PLATFORM) == 0)
                continue;
            if (view != NULL && Seen(view, y) > 0)
                FeUi_Pokeball(FeUi_T(x + SIZE * .42f, y), SIZE * .36f, alpha * Seen(view, y));
            y += Change(l->text[gNxSettings.language], x + indent, y, width - indent, view, alpha) + SIZE * .5f;
        }
    }
    return y - top;
}

/* That there is more that way (-1 up, 1 down), as the credits say it. */
static void More(float x, float y, int way, float alpha)
{
    const float s = 34, w = s * .16f;

    if (alpha <= 0)
        return;
    FeUi_Line(x - s * .38f, y - way * s * .2f, x, y + way * s * .2f, w, FE_STEP_GREY);
    FeUi_Line(x, y + way * s * .2f, x + s * .38f, y - way * s * .2f, w, FE_STEP_GREY);
    FeUi_Flush(FE_ID, alpha);
}

static void Draw(void)
{
    const float cx = gFeUi.w / 2, width = gFeUi.land ? fminf(1180, gFeUi.w - 120) : 940, room = width - 140;
    const float above = 100, below = FeUi_ByTouch() && !gFeUi.land ? 200 : 164; /* the list's, to the window's edges */
    const float most = gFeUi.h - (gFeUi.land ? 130 : 300) - above - below;
    float k = gNxSettings.reduceMotion ? 1 : FeUi_Clamp01(S.held / 16.0f), alpha = FeUi_Clamp01(k * 2);
    float high = List(0, 0, room, NULL, 0), shown = fminf(high, most), h = shown + above + below;
    float cy = gFeUi.h / 2 + 24 + (1 - FeUi_OutCubic(k)) * 40, top = cy - h / 2, y = top + above;
    /* (The first line is whole at the top, and the last one at the end.) */
    const View view = {y, y + shown - 44};

    S.most = fmaxf(0, high - most);
    S.scroll = FeUi_Clamp(S.scroll, 0, S.most), S.goal = FeUi_Clamp(S.goal, 0, S.most);
    FeUi_Rect(0, 0, gFeUi.w, gFeUi.h, FE_HEX(0x0a1430, .55f));
    FeUi_Flush(FE_ID, alpha);
    FeUi_Shadow(FeUi_T(cx, cy + 16), width, h, 44, 36, FE_HEX(0x0a1a44, .3f * alpha));
    FeUi_Box(FeUi_T(cx, cy), width, h, 44, FE_WHITE, FE_HEX(0xf4f7fc, 1), FE_HEX(0x2c63b9, .18f), 3, alpha);
    FeUi_BadgeFit(FeText(TX_NEWS_BADGE), cx, top, alpha, width - 40);
    List(cx - room / 2, y - S.scroll, room, &view, alpha);
    if (S.most > 0)
    {
        /* Where in the whole, and marks above and below, as the credits'. */
        const float track = shown - 10, thumb = fmaxf(60, track * most / high), x = cx + width / 2 - 32;
        const float at = y - 20 + (track - thumb) * (S.scroll / S.most) + thumb / 2;

        FeUi_Box(FeUi_T(x, y - 20 + track / 2), 8, track, 4, FE_HEX(0x2c63b9, .18f), FE_HEX(0x2c63b9, .18f), FE_WHITE, 0, alpha);
        FeUi_Box(FeUi_T(x, at), 8, thumb, 4, FE_BLUE_TOP, FE_BLUE_BOTTOM, FE_WHITE, 0, alpha);
        More(cx, y - 42, -1, alpha * FeUi_Clamp01(S.scroll / 40));
        More(cx, y + shown + 5, 1, alpha * FeUi_Clamp01((S.most - S.scroll) / 40));
    }
    if (k >= 1)
        FeStep_Button(FeText(TX_UPDATE_OK), cx, top + h - (FeUi_ByTouch() && !gFeUi.land ? 102 : 88), width - 80);
}

void FeNews_Draw(NxGfxTexture *out, int width, int height)
{
    float unit = fminf((float)width, (float)height) / 1080.0f;

    FeDraw_BeginOver(out, width, height, width / unit, height / unit);
    FeUi_BeginFrame(width / unit, height / unit, unit, S.frames++ / 60.0f, 0);
    Draw();
}
