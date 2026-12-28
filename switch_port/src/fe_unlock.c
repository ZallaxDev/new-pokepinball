/*
 * What a game has just won (fe_unlock.h): each item in turn, on the whole
 * screen.
 *
 * An item: the room opens from black through a widening circle, a burst of
 * light behind a badge that says what it is, the name, and what won it with
 * a tick. Backgrounds show their room, the camera gliding in along the
 * board's opening flight; hands are seen close, pulling the plunger, in the
 * room in use. With reduce motion: fades alone, the camera still.
 */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "fe_collection.h"
#include "fe_draw.h"
#include "fe_options.h"
#include "fe_text.h"
#include "fe_ui.h"
#include "fe_unlock.h"
#include "nx_gfx.h"
#include "nx_platform.h"
#include "nx_profile.h"
#include "nx_room.h"
#include "nx_settings.h"
#include "nx_sfx.h"
#include "nx_table.h"

#define KEY_A 0x001
#define KEY_B 0x002
#define KEY_START 0x008

#define MOST (NX_COLL_BG_COUNT + NX_HAND_COUNT)

/* The reveal's moments, in seconds from an item's start. */
#define T_IRIS .05f
#define T_BURST .35f
#define T_NAME .6f
#define T_GOAL .8f
#define T_SHOWN 1.15f /* everything in place: a press goes on */
#define T_OUT .3f      /* to black, between items and at the end */
/* The camera's glide along the opening flight (FlyCamera's "left"). */
#define GLIDE_FROM .9f
#define GLIDE_TIME 4.0f
/* Frames the table has to be made before the room is given up on. */
#define PREPARE_MOST 240

static struct
{
    bool open;
    int kinds[MOST], items[MOST], count, now;
    unsigned frame;
    float t;          /* seconds since the item started (held at 0 while the room is made) */
    float outT;       /* seconds since leaving the item (<0: not leaving) */
    bool skipAll;     /* leaving them all */
    bool prepared;    /* the table made for the room */
    int waited;       /* frames spent making it */
    int settle;       /* frames drawn since it was made */
    bool sounded;     /* the burst's sound played */
    float unit;
} S;

static bool Reduced(void)
{
    return gNxSettings.reduceMotion != 0;
}

void FeUnlock_Start(const int *kinds, const int *items, int count)
{
    if (count <= 0)
        return;
    memset(&S, 0, sizeof(S));
    S.count = count > MOST ? MOST : count;
    memcpy(S.kinds, kinds, sizeof(int) * S.count);
    memcpy(S.items, items, sizeof(int) * S.count);
    S.open = true;
    S.outT = -1;
    for (int i = 0; i < S.count; i++)
        FeCollection_MarkNew(S.kinds[i], S.items[i]);
    NxSettings_Save();
    NxLog_Write(NX_LOG_INFO, "unlock: %d won, shown in turn", S.count);
}

bool FeUnlock_Active(void)
{
    return S.open;
}

/* A press: the reveal at once; once shown, the next (or the end). */
static void Advance(bool all)
{
    /* (Nothing before the item shows: the room is being made.) */
    if (!S.open || S.outT >= 0 || S.t <= 0)
        return;
    if (S.t < T_SHOWN && !all)
    {
        S.t = T_SHOWN;
        return;
    }
    S.outT = 0;
    S.skipAll = all;
    NxFrontend_MenuSound(all || S.now + 1 >= S.count ? 2 : 0);
}

bool FeUnlock_Update(uint16_t pressed, uint16_t held)
{
    (void)held;
    if (!S.open)
        return false;
    if (pressed & KEY_B)
        Advance(S.now + 1 < S.count);
    else if (pressed & (KEY_A | KEY_START))
        Advance(false);
    return S.open;
}

/* One frame further: the item's clock, leaving it. */
static void Step(bool roomReady)
{
    float dt = 1 / 60.0f;

    if (S.outT >= 0)
    {
        S.outT += dt;
        if (S.outT >= (Reduced() ? .2f : T_OUT))
        {
            if (S.skipAll || ++S.now >= S.count)
            {
                S.open = false;
                return;
            }
            S.t = 0, S.outT = -1, S.sounded = false;
        }
        return;
    }
    /* The room first (black meanwhile): its first frames, while the
     * camera eases onto the room's, are not shown. */
    if (!roomReady)
        return;
    if (S.t == 0)
        NxSfx_Play(NX_SFX_WIPE_IN);
    S.t += dt;
    if (!S.sounded && S.t >= T_BURST)
    {
        S.sounded = true;
        NxFrontend_MenuSound(3); /* the game's fanfare for a prize */
    }
}

/* ---------- drawing ---------- */

/* Black around a circle of radius r at (x, y), its edge soft. */
static void Iris(float x, float y, float r, float alpha)
{
    FeCol black = FE_HEX(0x000000, 1), clear = FE_HEX(0x000000, 0);
    float soft = 60, far = hypotf(gFeUi.w, gFeUi.h) * 2;
    int n = 96;

    for (int i = 0; i < n; i++)
    {
        float a0 = 2 * FE_PI * i / n, a1 = 2 * FE_PI * (i + 1) / n;
        float c0 = cosf(a0), s0 = sinf(a0), c1 = cosf(a1), s1 = sinf(a1);

        FeUi_Quad4(x + c0 * r, y + s0 * r, x + c1 * r, y + s1 * r, x + c1 * (r + soft), y + s1 * (r + soft),
                   x + c0 * (r + soft), y + s0 * (r + soft), clear, clear, black, black);
        FeUi_Quad4(x + c0 * (r + soft), y + s0 * (r + soft), x + c1 * (r + soft), y + s1 * (r + soft), x + c1 * far,
                   y + s1 * far, x + c0 * far, y + s0 * far, black, black, black, black);
    }
    FeUi_Flush(FE_ID, alpha);
}

/* A ring of light along the opening circle. */
static void IrisGlow(float x, float y, float r, float alpha)
{
    FeCol warm = FE_HEX(0xfff2c0, .9f), clear = FE_HEX(0xfff2c0, 0);
    int n = 96;

    for (int i = 0; i < n; i++)
    {
        float a0 = 2 * FE_PI * i / n, a1 = 2 * FE_PI * (i + 1) / n;
        float c0 = cosf(a0), s0 = sinf(a0), c1 = cosf(a1), s1 = sinf(a1), in = r - 40, out = r + 14;

        FeUi_Quad4(x + c0 * in, y + s0 * in, x + c1 * in, y + s1 * in, x + c1 * r, y + s1 * r, x + c0 * r, y + s0 * r,
                   clear, clear, warm, warm);
        FeUi_Quad4(x + c0 * r, y + s0 * r, x + c1 * r, y + s1 * r, x + c1 * out, y + s1 * out, x + c0 * out,
                   y + s0 * out, warm, warm, clear, clear);
    }
    FeUi_Flush(FE_ID, alpha);
}

/* Rays of light turning slowly about (x, y). */
static void Rays(float x, float y, float length, float turn, float alpha)
{
    FeCol core = FE_HEX(0xffe58a, .4f), clear = FE_HEX(0xffe58a, 0);
    int n = 14;

    for (int i = 0; i < n; i++)
    {
        float a = turn + 2 * FE_PI * i / n, half = FE_PI / n * .45f;
        float ax = cosf(a - half), ay = sinf(a - half), bx = cosf(a + half), by = sinf(a + half);

        FeUi_Quad4(x, y, x, y, x + bx * length, y + by * length, x + ax * length, y + ay * length, core, core, clear,
                   clear);
    }
    FeUi_Flush(FE_ID, alpha);
}

/* Stars thrown out from (x, y) at the burst, k 0..1 through their flight. */
static void Sparkles(float x, float y, float spread, float k, float alpha)
{
    static const float kAngle[] = {.1f, .9f, 1.6f, 2.3f, 2.9f, 3.5f, 4.2f, 4.8f, 5.5f, 6.0f, .5f, 3.2f};
    static const float kFar[] = {1, .75f, .9f, .65f, 1, .8f, .95f, .7f, 1, .85f, .55f, .6f};
    float fade = 1 - k * k;

    if (k <= 0 || k >= 1)
        return;
    for (int i = 0; i < (int)(sizeof(kAngle) / sizeof(kAngle[0])); i++)
    {
        float d = spread * kFar[i] * FeUi_OutCubic(k), sx = x + cosf(kAngle[i]) * d * 1.6f, sy = y + sinf(kAngle[i]) * d;
        float r = (i % 3 == 0 ? 22 : 14) * (1 - k * .5f);

        FeUi_Star(sx, sy, r, k * 3 + i, FeUi_A(i % 2 ? FE_WHITE : FE_HEX(0xffe58a, 1), fade));
    }
    FeUi_Flush(FE_ID, alpha);
}

/* A small tick in a green disc. */
static void Tick(float x, float y, float s, float alpha)
{
    FeUi_Disc(x, y, s * .62f, FE_GREEN);
    FeUi_Flush(FE_ID, alpha);
    FeUi_Line(x - s * .28f, y + s * .02f, x - s * .08f, y + s * .22f, s * .13f, FE_WHITE);
    FeUi_Line(x - s * .08f, y + s * .22f, x + s * .3f, y - s * .2f, s * .13f, FE_WHITE);
    FeUi_Flush(FE_ID, alpha);
}

static void DrawUi(bool room)
{
    int kind = S.kinds[S.now], item = S.items[S.now];
    bool land = gFeUi.land, reduced = Reduced();
    float w = gFeUi.w, h = gFeUi.h, t = S.t, first = -gFeUi.above;
    float badgeY = land ? 130 : 210, nameY = land ? h - (FeUi_ByTouch() ? 400 : 290) : h - (FeUi_ByTouch() ? 700 : 470), goalY = nameY + (land ? 92 : 104);
    float irisX = w / 2, irisY = land ? h * .45f : h * .42f;
    float burst = reduced ? FeUi_Tw(t, 0, .3f) : FeUi_Tw(t, T_BURST, .45f);
    char name[96], goal[256];
    FeCol shade = FE_HEX(0x0a1430, room ? .8f : .5f), clear = FE_HEX(0x0a1430, 0);

    if (!room)
    {
        /* No room to show: the menus' night blue. */
        FeCol top = FE_HEX(0x1c2a5c, 1), bottom = FE_HEX(0x070b1c, 1);
        FeUi_Quad4(0, first, w, first, w, h + gFeUi.below, 0, h + gFeUi.below, top, top, bottom, bottom);
        FeUi_Flush(FE_ID, 1);
    }
    /* Darker at the top and the bottom, for the words. */
    FeUi_Quad4(0, first, w, first, w, land ? 300 : 420, 0, land ? 300 : 420, shade, shade, clear, clear);
    FeUi_Quad4(0, h * (land ? .45f : .55f), w, h * (land ? .45f : .55f), w, h * (land ? .7f : .72f), 0,
               h * (land ? .7f : .72f), clear, clear, shade, shade);
    FeUi_Rect(0, h * (land ? .7f : .72f), w, h * (land ? .3f : .28f) + 1 + gFeUi.below, shade);
    FeUi_Flush(FE_ID, FeUi_Tw(t, reduced ? 0 : T_BURST, .4f));

    /* The light behind the badge. */
    if (!reduced)
    {
        Rays(w / 2, badgeY, land ? 700 : 620, gFeUi.t * .25f, burst * .9f);
        Sparkles(w / 2, badgeY, land ? 380 : 300, FeUi_Tw(t, T_BURST, 1.1f), 1);
    }
    {
        float k = reduced ? burst : FeUi_OutBack(FeUi_Tw(t, T_BURST, .45f), 2.2f);
        const char *title = FeText(kind == NX_COLL_BACKGROUND ? TX_UNLOCK_NEW_BACKGROUND : TX_UNLOCK_NEW_HAND);

        /* (Dropping in from above, a little past its place and back.) */
        if (k > 0)
            FeUi_BadgeFit(title, w / 2, badgeY - (reduced ? 0 : (1 - k) * 60), FeUi_Clamp01(k * 2), w - 120);
    }
    if (S.count > 1)
    {
        char count[32];
        float cw, cx, cy = land ? badgeY : badgeY + 92;

        snprintf(count, sizeof(count), "%d / %d", S.now + 1, S.count);
        cw = FeUi_TextWidth(count, 26, FE_FONT_BLACK) + 40;
        cx = land ? w - 60 - cw / 2 : w / 2;
        FeUi_Box(FeUi_T(cx, cy), cw, 48, 24, FE_HEX(0x0e1838, .85f), FE_HEX(0x0e1838, .85f), FE_HEX(0xffffff, .5f), 2,
                 burst);
        FeUi_Text(count, FE_ID, cx, cy, 26, FE_FONT_BLACK, FE_WHITE, .5f, burst);
    }

    /* The name, and what won it. */
    {
        float k = reduced ? FeUi_Tw(t, .1f, .3f) : FeUi_OutCubic(FeUi_Tw(t, T_NAME, .4f));
        float rise = reduced ? 0 : (1 - k) * 40;

        const char *shown = FeCollection_ItemName(kind, item, name, sizeof(name));

        if (k > 0)
        {
            float size = FeUi_FitSize(shown, w - 120, land ? 92 : 96, FE_FONT_BLACK);
            FeUi_Title(shown, FE_ID, w / 2, nameY + rise, size, .5f, k);
        }
    }
    {
        float k = reduced ? FeUi_Tw(t, .2f, .3f) : FeUi_OutCubic(FeUi_Tw(t, T_GOAL, .35f));
        float size = land ? 32 : 34, width = fminf(w - 140, 1300) - 60, y = goalY, widest = 0;
        const char *rest = goal;
        char lines[2][256];
        int n = 0;

        FeCollection_ItemGoal(kind, item, goal, sizeof(goal));
        if (k > 0)
        {
            /* At most two lines, the tick at the left of them all. */
            while (n < 2 && *rest)
            {
                rest = FeUi_BreakLine(rest, width, size, FE_FONT_BOLD, lines[n], sizeof(lines[n]));
                widest = fmaxf(widest, FeUi_TextWidth(lines[n], size, FE_FONT_BOLD));
                n++;
            }
            widest = fminf(widest, width);
            Tick(w / 2 - (widest + 60) / 2 + 22, y, 40, k);
            for (int i = 0; i < n; i++, y += size * 1.35f)
                FeUi_TextFit(lines[i], FE_ID, w / 2 - (widest + 60) / 2 + 60, y, size, FE_FONT_BOLD, FE_HEX(0xe8eefc, 1), 0,
                             k, width);
            FeUi_Text(FeText(TX_UNLOCK_IN_COLLECTION), FE_ID, w / 2, y + (land ? 20 : 30), land ? 26 : 28, FE_FONT_BOLD,
                      FE_HEX(0xa9b8dc, 1), .5f, k);
        }
    }

    /* Anywhere but the prompts (the last hit made wins): a tap as A. */
    FeUi_Hit(FE_HIT_NONE, 0, w / 2, h / 2, w, h);
    /* The prompts: on, then the rest skipped. */
    {
        static const int buttons[] = {FE_BTN_B, FE_BTN_A};
        const char *words[] = {FeText(TX_UNLOCK_SKIP_ALL), FeText(TX_HINT_CONTINUE)};
        bool more = S.now + 1 < S.count;
        float a = reduced ? FeUi_Tw(t, .3f, .3f) : FeUi_Tw(t, T_SHOWN - .2f, .3f);

        if (FeUi_ByTouch())
            FeUi_AnswersFloat(words[1], more ? words[0] : NULL, w / 2, h - 32 - gFeUi.foot, a);
        else
            FeUi_Prompts(more ? buttons : buttons + 1, more ? words : words + 1, more ? 2 : 1, a);
    }

    /* The opening circle over all of it. */
    if (!reduced)
    {
        float k = FeUi_OutCubic(FeUi_Tw(t, T_IRIS, .7f)), far = hypotf(w, h) * .62f + 80;
        float r = k * far;

        if (k < 1)
        {
            Iris(irisX, irisY, r, 1);
            IrisGlow(irisX, irisY, r, FeUi_Clamp01(k * 6) * (1 - k));
        }
    }
    else if (t < .3f)
    {
        FeUi_Rect(0, first, w, h + gFeUi.below - first, FE_HEX(0x000000, 1 - t / .3f));
        FeUi_Flush(FE_ID, 1);
    }
}

void FeUnlock_Draw(NxGfxTexture *out, int width, int height)
{
    float unit = fminf((float)width, (float)height) / 1080.0f, t, h;
    bool room;
    int kind, item;

    if (!S.open)
        return;
    t = S.frame++ / 60.0f;
    S.unit = unit;
    h = FeUi_SafeHeight(height, unit);
    {
        /* The room, made over the first frames (or none: no room.pack, or
         * too long to make). */
        bool any = NxRoom_Load(), late;

        if (any && !S.prepared && S.waited <= PREPARE_MOST)
        {
            S.prepared = NxTable_PrepareStep(NxRoom_State()->table, width, height);
            S.waited++;
        }
        late = !S.prepared && S.waited > PREPARE_MOST;
        room = any && S.prepared;
        if (room && S.settle < 30)
            S.settle++;
        Step(!any || late || S.settle >= 30);
    }
    if (!S.open)
    {
        /* (The last frame: black, as the game's own screens start from.) */
        FeDraw_BeginOn(out, width, height, width / unit, h);
        FeUi_BeginFrame(width / unit, h, unit, t, 0);
        FeUi_Rect(0, -gFeUi.above, gFeUi.w, gFeUi.above + gFeUi.h + gFeUi.below, FE_HEX(0x000000, 1));
        FeUi_Flush(FE_ID, 1);
        return;
    }
    kind = S.kinds[S.now], item = S.items[S.now];
    if (room)
    {
        float glide = Reduced() ? 0 : 1 - FeUi_OutCubic(FeUi_Clamp01(S.t / GLIDE_TIME));
        float intro = FeCollection_RoomIntro() + (GLIDE_FROM - FeCollection_RoomIntro()) * glide;

        FeCollection_DrawRoom(kind, item, S.t, intro, out);
        FeDraw_BeginOver(out, width, height, width / unit, h);
    }
    else
        FeDraw_BeginOn(out, width, height, width / unit, h);
    FeUi_BeginFrame(width / unit, h, unit, t, 0);
    if (S.t <= 0 && S.outT < 0)
    {
        /* Waiting for the room: black. */
        FeUi_Rect(0, -gFeUi.above, gFeUi.w, gFeUi.above + gFeUi.h + gFeUi.below, FE_HEX(0x000000, 1));
        FeUi_Flush(FE_ID, 1);
        return;
    }
    DrawUi(room);
    if (S.outT >= 0)
    {
        FeUi_Rect(0, -gFeUi.above, gFeUi.w, gFeUi.above + gFeUi.h + gFeUi.below, FE_HEX(0x000000, FeUi_Clamp01(S.outT / (Reduced() ? .2f : T_OUT))));
        FeUi_Flush(FE_ID, 1);
    }
}

/* ---------- touch ---------- */

void FeUnlock_Touch(int phase, float px, float py)
{
    FeMenuHit hit;

    if (!S.open || S.unit <= 0 || phase != 2)
        return;
    hit = FeUi_HitTest(px, py);
    Advance(hit.kind == FE_HIT_BUTTON && hit.index == FE_BTN_B && S.now + 1 < S.count);
}
