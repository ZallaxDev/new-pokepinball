/*
 * The collection screen (fe_collection.h): the selected room on the whole
 * screen, a strip of the items below, their objective and progress on a
 * panel, two tabs (Backgrounds, Hands).
 *
 * The rooms are the 3D table drawn from room.pack's moment (nx_room.h) with
 * the background in question and the game's own camera; the hands, the same
 * table seen close as each pulls the plunger, in the room in use. The
 * strip's pictures are made the same way, one a frame as its tab opens.
 */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "fe_collection.h"
#include "fe_draw.h"
#include "fe_options.h"
#include "fe_text.h"
#include "fe_ui.h"
#include "nx_env.h"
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
#define KEY_RIGHT 0x010
#define KEY_LEFT 0x020
#define KEY_R 0x100
#define KEY_L 0x200
#define KEY_ZL 0x1000
#define KEY_ZR 0x2000

/* The rooms are seen from a moment of the board's opening flight (nx_table.c
 * FlyCamera): the camera the game itself shows them with, high and to the
 * side, the whole machine in the room; its sweep round the machine cut to
 * this part, nearer the front, where the cabinet's sides (not modelled
 * below the playfield) do not show. */
#define ROOM_INTRO .75f
#define ROOM_TURN .3f

#define THUMB_W 384
#define THUMB_H 216
/* The middle of a portrait picture's crop for them, from its foot. */
#define PORTRAIT_MIDDLE .59f

enum { TAB_BACKGROUNDS, TAB_HANDS, TAB_COUNT };
#define MOST_ITEMS NX_COLL_BG_COUNT
_Static_assert((int)NX_HAND_COUNT <= (int)MOST_ITEMS, "the strip's pictures");

static struct
{
    bool open;
    int tab;
    int sel[TAB_COUNT];
    float strip[TAB_COUNT]; /* where the strip is, sprung towards sel */
    float stripV[TAB_COUNT];
    float tabX, tabXV, tabW, tabWV;
    unsigned frame;
    float openT, selT, toastT, refusedT;
    char toast[96]; /* the name in the toast (of the tab it was used on) */
    int repeat;
    bool prepared; /* the table made ahead (the first frames show the menu's background) */
    NxGfxTexture *shot; /* a whole picture, for the strip's (freed once they are made) */
    NxGfxTexture *thumb[TAB_COUNT][MOST_ITEMS];
    int thumbsMade[TAB_COUNT];
    int settle; /* frames the room has been drawn */
    float unit;
} S;

static struct
{
    bool down, moved;
    float startX, startStrip;
} sTouch;

static int Kind(int tab)
{
    return tab == TAB_BACKGROUNDS ? NX_COLL_BACKGROUND : NX_COLL_HAND;
}

static int Count(int tab)
{
    return NxProfile_Items(Kind(tab));
}

/* The setting that keeps the item in use. */
static int *InUse(int tab)
{
    return tab == TAB_BACKGROUNDS ? &gNxSettings.background : &gNxSettings.hand;
}

static int UnlockedCount(int tab)
{
    int n = 0;

    for (int i = 0; i < Count(tab); i++)
        n += NxProfile_Unlocked(Kind(tab), i);
    return n;
}

/* ---------- what has been looked at (the NEW tags) ---------- */

static int *Seen(int tab)
{
    return &gNxSettings.collectionSeen[tab];
}

/* The first time: what is won already is not new. */
void FeCollection_StartSeen(void)
{
    for (int tab = 0; tab < TAB_COUNT; tab++)
        if (*Seen(tab) < 0)
        {
            int bits = 0;

            for (int i = 0; i < Count(tab); i++)
                if (NxProfile_Unlocked(Kind(tab), i))
                    bits |= 1 << i;
            *Seen(tab) = bits;
            NxSettings_MarkChanged();
        }
}

static bool IsNew(int tab, int item)
{
    return *Seen(tab) >= 0 && NxProfile_Unlocked(Kind(tab), item) && !(*Seen(tab) >> item & 1);
}

static void LookedAt(int tab, int item)
{
    if (IsNew(tab, item))
    {
        *Seen(tab) |= 1 << item;
        NxSettings_MarkChanged();
    }
}

void FeCollection_MarkNew(int kind, int item)
{
    int tab = kind == NX_COLL_BACKGROUND ? TAB_BACKGROUNDS : TAB_HANDS;

    FeCollection_StartSeen();
    if (item >= 0 && item < Count(tab) && (*Seen(tab) >> item & 1))
    {
        *Seen(tab) &= ~(1 << item);
        NxSettings_MarkChanged();
    }
}

bool FeCollection_HasNew(void)
{
    for (int tab = 0; tab < TAB_COUNT; tab++)
        for (int i = 0; i < Count(tab); i++)
            if (IsNew(tab, i))
                return true;
    return false;
}

/* ---------- open, close, input ---------- */

static void FreeShots(void)
{
    NxGfx_DestroyTexture(&S.shot);
    for (int tab = 0; tab < TAB_COUNT; tab++)
    {
        for (int i = 0; i < MOST_ITEMS; i++)
            NxGfx_DestroyTexture(&S.thumb[tab][i]);
        S.thumbsMade[tab] = 0;
    }
    NxEnv_KeepVillage(false);
}

void FeCollection_Open(void)
{
    if (S.open)
        return;
    FeCollection_StartSeen();
    S.open = true;
    S.tab = TAB_BACKGROUNDS;
    for (int t = 0; t < TAB_COUNT; t++)
        S.sel[t] = *InUse(t) < Count(t) ? *InUse(t) : 0;
    for (int t = 0; t < TAB_COUNT; t++)
        S.strip[t] = (float)S.sel[t], S.stripV[t] = 0;
    S.openT = S.selT = -1;
    S.toastT = S.refusedT = -1000;
    S.tabW = 0;
    S.prepared = false;
    S.settle = 0;
    S.repeat = 0;
    sTouch.down = false;
    /* (Littleroot's landscape, if there, stays loaded among the others.) */
    NxEnv_KeepVillage(true);
    LookedAt(S.tab, S.sel[S.tab]);
    NxSfx_Play(NX_SFX_WIPE_OUT);
}

bool FeCollection_IsOpen(void)
{
    return S.open;
}

static void Close(void)
{
    S.open = false;
    FreeShots();
    NxSettings_Save();
    NxFrontend_MenuSound(2);
}

static void Select(int item)
{
    int n = Count(S.tab);

    item = item < 0 ? 0 : item >= n ? n - 1 : item;
    if (item == S.sel[S.tab])
        return;
    S.sel[S.tab] = item;
    S.selT = S.frame / 60.0f;
    LookedAt(S.tab, item);
    NxFrontend_MenuSound(0);
}

static void SetTab(int tab)
{
    tab = (tab + TAB_COUNT) % TAB_COUNT;
    if (tab == S.tab)
        return;
    S.tab = tab;
    LookedAt(S.tab, S.sel[S.tab]);
    NxSfx_Play(NX_SFX_TAB);
}


/* A: the room, or the hand, in use from now on. */
static void Use(void)
{
    int item = S.sel[S.tab];

    if (!NxProfile_Unlocked(Kind(S.tab), item))
    {
        S.refusedT = S.frame / 60.0f;
        NxFrontend_MenuSound(2);
        return;
    }
    if (*InUse(S.tab) != item)
    {
        *InUse(S.tab) = item;
        if (S.tab == TAB_BACKGROUNDS)
            S.thumbsMade[TAB_HANDS] = 0; /* they show the room in use */
        NxSettings_MarkChanged();
    }
    S.toastT = S.frame / 60.0f;
    {
        char name[96];
        snprintf(S.toast, sizeof(S.toast), "%s", FeCollection_ItemName(Kind(S.tab), item, name, sizeof(name)));
    }
    NxFrontend_MenuSound(1);
}

bool FeCollection_Update(uint16_t pressed, uint16_t held)
{
    uint16_t keys = pressed;

    if (!S.open)
        return false;
    if (held & (KEY_LEFT | KEY_RIGHT))
        S.repeat++;
    else
        S.repeat = 0;
    if (S.repeat > 18 && S.repeat % 5 == 0)
        keys |= held & (KEY_LEFT | KEY_RIGHT);
    if (keys & KEY_LEFT)
        Select(S.sel[S.tab] - 1);
    else if (keys & KEY_RIGHT)
        Select(S.sel[S.tab] + 1);
    if (pressed & (KEY_L | KEY_ZL))
        SetTab(S.tab - 1);
    else if (pressed & (KEY_R | KEY_ZR))
        SetTab(S.tab + 1);
    if (pressed & (KEY_A | KEY_START))
        Use();
    if (pressed & KEY_B)
        Close();
    return S.open;
}

/* ---------- the room ---------- */

/* A hand's pull, over and over (t: seconds): back slowly, and slowly to its
 * place. It never lets go: seen this close, the open hand that reaches for
 * the knob at a launch does not look well. */
static float HandPull(float t)
{
    float c = fmodf(t, 3.6f), k = c < .4f ? 0 : c < 1.8f ? (c - .4f) / 1.4f : c < 2.2f ? 1 : c < 3.3f ? 1 - (c - 2.2f) / 1.1f : 0;

    return k * k * (3 - 2 * k);
}

/* How a hand is seen: NxTable_SetHandView's. */
typedef struct
{
    float units, x, y;
} HandView;

/* The table into target with that background, as the game shows it with
 * Whole machine and the default camera, or that hand (not -1) on the
 * plunger, close; the player's settings as they were afterwards. */
static void DrawRoomAt(int background, int hand, const HandView *view, float t, float flight, NxGfxTexture *target)
{
    NxSettings saved = gNxSettings, d;
    NxTableState *state = NxRoom_State();
    float grip = state->grip, pull = state->pull, intro = state->intro;

    NxSettings_Defaults(&d);
    gNxSettings.view = NX_VIEW_MACHINE;
    gNxSettings.pitch = d.pitch, gNxSettings.zoom = d.zoom, gNxSettings.look = d.look;
    gNxSettings.bonusPitch = d.bonusPitch, gNxSettings.bonusZoom = d.bonusZoom, gNxSettings.bonusLook = d.bonusLook;
    gNxSettings.background = background;
    gNxSettings.launchCamera = hand >= 0;
    gNxSettings.reduceMotion = 0;
    if (hand >= 0)
    {
        gNxSettings.hand = hand;
        NxTable_SetHandView(view->units, view->x, view->y);
        state->grip = 1, state->pull = HandPull(t);
        state->intro = 0;
    }
    else
    {
        state->grip = state->pull = 0;
        state->intro = flight;
    }
    NxTable_SetFlightTurn(ROOM_TURN);
    NxTable_LeaveBackglass(); /* (a game left with the shop on it) */
    NxTable_Draw(NxRoom_Frame(), state, target);
    NxTable_SetFlightTurn(1);
    NxTable_SetHandView(0, 0, 0);
    state->grip = grip, state->pull = pull, state->intro = intro;
    gNxSettings = saved;
}

/* The room behind a hand: the one in use. */
static int HandRoom(void)
{
    return gNxSettings.background < Count(TAB_BACKGROUNDS) ? gNxSettings.background : NX_COLL_BG_ARCADE;
}

void FeCollection_DrawRoom(int kind, int item, float t, float intro, NxGfxTexture *target)
{
    if (kind == NX_COLL_BACKGROUND)
        DrawRoomAt(item, -1, NULL, t, intro, target);
    else
    {
        /* Between the badge and the name, nearer as the room's camera is. */
        bool land = NxGfx_TextureWidth(target) > NxGfx_TextureHeight(target);
        HandView view = {(land ? 76 : 100) + 260 * fmaxf(0, intro - ROOM_INTRO), 0, land ? -.28f : -.2f};

        DrawRoomAt(HandRoom(), item, &view, t, 0, target);
    }
}

float FeCollection_RoomIntro(void)
{
    return ROOM_INTRO;
}

/* One more of the pictures of the tab shown: drawn whole, then shrunk. */
static void MakeThumb(int width, int height)
{
    int tab = S.tab;
    int i = S.thumbsMade[tab], levels = 1;
    NxGfxTexture **thumb = &S.thumb[tab][i];
    float sa = width / (float)height, ta = THUMB_W / (float)THUMB_H, uv[4] = {0, 0, 1, 1};

    while ((width >> levels) >= THUMB_W / 2 && levels < 8)
        levels++;
    if (S.shot == NULL || NxGfx_TextureWidth(S.shot) != width || NxGfx_TextureHeight(S.shot) != height)
    {
        NxGfx_DestroyTexture(&S.shot);
        S.shot = NxGfx_CreateTexture(width, height, NXG_RGBA8, levels, 0, NXG_SAMPLE_MIPMAPS, NXG_TEX_RENDER);
    }
    if (*thumb == NULL)
        *thumb = NxGfx_CreateTexture(THUMB_W, THUMB_H, NXG_RGBA8, 1, 0, NXG_SAMPLE_LINEAR, NXG_TEX_RENDER);
    if (S.shot == NULL || *thumb == NULL)
    {
        S.thumbsMade[tab] = Count(tab); /* none: the tiles go without */
        return;
    }
    if (tab == TAB_BACKGROUNDS)
        DrawRoomAt(i, -1, NULL, 0, ROOM_INTRO, S.shot);
    else
    {
        /* The hand holding the plunger, its wrist in the middle, as large
         * whatever the picture's shape: its middle is kept. */
        HandView near = {40 * fmaxf(1, ta / sa), 0, -.3f * fminf(1, sa / ta)};

        DrawRoomAt(HandRoom(), i, &near, .9f, 0, S.shot);
    }
    NxGfx_GenerateMipmaps(S.shot);
    /* The middle of a wide picture. A narrower landscape one (4:3) a little
     * lower; of a portrait one, where so little of the height fits, the
     * backbox and the board's far end. (A drawn picture's rows run from its
     * foot: v is counted from there.) */
    if (sa >= ta * .999f)
        uv[0] = (1 - ta / sa) / 2, uv[2] = 1 - uv[0];
    else if (tab == TAB_HANDS)
        uv[1] = (1 - sa / ta) / 2, uv[3] = 1 - uv[1];
    else
        uv[1] = sa > 1 ? fminf(.08f, 1 - sa / ta) : PORTRAIT_MIDDLE - sa / ta / 2, uv[3] = uv[1] + sa / ta;
    NxGfx_SetTarget(*thumb, NULL);
    NxTable_DrawImagePart(S.shot, uv, 0, 0, THUMB_W, THUMB_H, THUMB_W, THUMB_H);
    if (++S.thumbsMade[tab] == Count(tab))
        NxGfx_DestroyTexture(&S.shot);
}

/* ---------- drawing ---------- */

static float Spring(float *x, float *v, float goal)
{
    float dt = 1 / 60.0f;

    *v += ((goal - *x) * 220 - *v * 26) * dt;
    *x += *v * dt;
    return *x;
}

static void Tabs(float cy, float alpha)
{
    const int names[TAB_COUNT] = {TX_COLLECTION_TAB_BACKGROUNDS, TX_COLLECTION_TAB_HANDS};
    float font = gFeUi.land ? 30 : 32, th = 70, widths[TAB_COUNT], total = 20, x;
    char counts[TAB_COUNT][16];

    for (int i = 0; i < TAB_COUNT; i++)
    {
        snprintf(counts[i], sizeof(counts[i]), "%d/%d", UnlockedCount(i), Count(i));
        widths[i] = 30 + FeUi_TextWidth(FeText(names[i]), font, FE_FONT_BLACK) + 14
                    + FeUi_TextWidth(counts[i], 22, FE_FONT_BLACK) + 22 + 30;
        total += widths[i] + (i ? 8 : 0);
    }
    x = gFeUi.w / 2 - total / 2 + 10;
    FeUi_Shadow(FeUi_T(gFeUi.w / 2, cy + 8), total, th + 20, (th + 20) / 2, 24, FE_HEX(0x000000, .25f * alpha));
    FeUi_Box(FeUi_T(gFeUi.w / 2, cy), total, th + 20, (th + 20) / 2, FeUi_A(FE_WHITE, .92f), FeUi_A(FE_WHITE, .92f),
             FE_WHITE, 0, alpha);
    {
        float tx = x, goalX;

        for (int i = 0; i < S.tab; i++)
            tx += widths[i] + 8;
        goalX = tx + widths[S.tab] / 2;
        if (S.tabW <= 0)
            S.tabX = goalX, S.tabW = widths[S.tab];
        Spring(&S.tabX, &S.tabXV, goalX);
        Spring(&S.tabW, &S.tabWV, widths[S.tab]);
        FeUi_Shadow(FeUi_T(S.tabX, cy + 6), S.tabW, th, th / 2, 16, FE_HEX(0x2350a6, .4f * alpha));
        FeUi_Box(FeUi_T(S.tabX, cy), S.tabW, th, th / 2, FE_BLUE_TOP, FE_BLUE_BOTTOM, FE_WHITE, 0, alpha);
    }
    for (int i = 0; i < TAB_COUNT; i++)
    {
        float on = FeUi_Clamp01(1 - fabsf(S.tabX - (x + widths[i] / 2)) / fmaxf(widths[i], 1));
        FeCol c = FeUi_Mix(FE_NAVY, FE_WHITE, on);
        float tx = x + 30, nw = FeUi_TextWidth(counts[i], 22, FE_FONT_BLACK) + 22;

        FeUi_Text(FeText(names[i]), FE_ID, tx, cy, font, FE_FONT_BLACK, c, 0, alpha);
        tx += FeUi_TextWidth(FeText(names[i]), font, FE_FONT_BLACK) + 14;
        FeUi_Box(FeUi_T(tx + nw / 2, cy), nw, 34, 17, FeUi_Mix(FE_HEX(0xe3ebf9, 1), FeUi_A(FE_WHITE, .25f), on),
                 FeUi_Mix(FE_HEX(0xe3ebf9, 1), FeUi_A(FE_WHITE, .25f), on), FE_WHITE, 0, alpha);
        FeUi_Text(counts[i], FE_ID, tx + nw / 2, cy, 22, FE_FONT_BLACK, FeUi_Mix(FE_BLUE_BOTTOM, FE_WHITE, on), .5f, alpha);
        FeUi_Hit(FE_HIT_TAB, i, x + widths[i] / 2, cy, widths[i] + 8, th + 20);
        x += widths[i] + 8;
    }
    FeUi_Glyph(FE_BTN_L, gFeUi.w / 2 - total / 2 - 46, cy, 44, alpha);
    FeUi_Glyph(FE_BTN_R, gFeUi.w / 2 + total / 2 + 46, cy, 44, alpha);
}

static void Padlock(float x, float y, float s, FeCol c, float alpha)
{
    FeUi_Arc(x, y - s * .2f, s * .26f, s * .11f, FE_PI, 2 * FE_PI, c);
    FeUi_Line(x - s * .26f, y - s * .2f, x - s * .26f, y - s * .05f, s * .11f, c);
    FeUi_Line(x + s * .26f, y - s * .2f, x + s * .26f, y - s * .05f, s * .11f, c);
    FeUi_Flush(FE_ID, alpha);
    FeUi_Box(FeUi_T(x, y + s * .16f), s * .74f, s * .5f, s * .1f, c, c, c, 0, alpha);
    FeUi_Disc(x, y + s * .14f, s * .07f, FE_NAVY);
    FeUi_Flush(FE_ID, alpha);
}

static void Tick(float x, float y, float s, FeCol c, float alpha)
{
    FeUi_Line(x - s * .42f, y + s * .02f, x - s * .12f, y + s * .32f, s * .2f, c);
    FeUi_Line(x - s * .12f, y + s * .32f, x + s * .44f, y - s * .3f, s * .2f, c);
    FeUi_Flush(FE_ID, alpha);
}

/* One of the strip's tiles, w x h, centred on (cx, cy). */
static void Tile(int item, float cx, float cy, float w, float h, bool on, float alpha)
{
    bool open = NxProfile_Unlocked(Kind(S.tab), item);
    float frame = on ? 7 : 3;

    if (on)
        FeUi_Shadow(FeUi_T(cx, cy + 10), w + 14, h + 14, 24, 24, FE_HEX(0x000000, .5f * alpha));
    FeUi_Box(FeUi_T(cx, cy), w + frame * 2, h + frame * 2, on ? 24 : 20, on ? FE_WHITE : FE_HEX(0xc9d6ec, .7f),
             on ? FE_WHITE : FE_HEX(0xc9d6ec, .7f), FE_WHITE, 0, alpha);
    if (item < S.thumbsMade[S.tab] && S.thumb[S.tab][item] != NULL)
    {
        FeTint tint = FE_TINT_NONE;

        tint.alpha = alpha;
        if (!open)
            tint.mul[0] = tint.mul[1] = .42f, tint.mul[2] = .5f;
        FeDraw_Image(S.thumb[S.tab][item], cx - w / 2, cy - h / 2, w, h, tint);
    }
    else
        FeUi_Box(FeUi_T(cx, cy), w, h, 4, FE_HEX(0x1c2546, 1), FE_HEX(0x0d1124, 1), FE_WHITE, 0, alpha);
    if (!open)
        Padlock(cx, cy - 4, h * .34f, FE_WHITE, alpha);
    if (item == *InUse(S.tab))
    {
        FeUi_Disc(cx + w / 2 - 22, cy - h / 2 + 22, 20, FE_WHITE);
        FeUi_Disc(cx + w / 2 - 22, cy - h / 2 + 22, 17, FE_GREEN);
        FeUi_Flush(FE_ID, alpha);
        Tick(cx + w / 2 - 22, cy - h / 2 + 22, 17, FE_WHITE, alpha);
    }
    if (IsNew(S.tab, item))
    {
        const char *word = FeText(TX_OPTIONS_TAG_NEW);
        float nw = FeUi_TextWidth(word, 18, FE_FONT_BLACK) + 22;

        FeUi_Box(FeUi_T(cx - w / 2 + 12 + nw / 2, cy - h / 2 + 22), nw, 30, 15, FE_WHITE, FE_WHITE, FE_GREEN, 2.5f, alpha);
        FeUi_Text(word, FE_ID, cx - w / 2 + 12 + nw / 2, cy - h / 2 + 22, 18, FE_FONT_BLACK, FE_GREEN, .5f, alpha);
    }
}

static void Strip(float sy, float alpha)
{
    int n = Count(S.tab), sel = S.sel[S.tab];
    float w = gFeUi.land ? 214 : 188, h = w * 9 / 16, gap = 18, selW = w * 1.3f, selH = selW * 9 / 16;
    float pos = Spring(&S.strip[S.tab], &S.stripV[S.tab], sTouch.down && sTouch.moved ? S.strip[S.tab] : (float)sel);

    for (int i = 0; i < n; i++)
    {
        float d = i - pos, k = FeUi_Clamp01(1 - fabsf(d)), tw = w + (selW - w) * k, th = h + (selH - h) * k;
        float x = gFeUi.w / 2 + d * (w + gap) + (d > 0 ? 1 : -1) * fminf(fabsf(d), 1) * (selW - w) / 2;

        if (x + tw / 2 < -20 || x - tw / 2 > gFeUi.w + 20)
            continue;
        Tile(i, x, sy - 18 * k, tw, th, i == sel, alpha);
        FeUi_Hit(FE_HIT_ROW, i, x, sy, w + gap, selH + 30);
    }
    /* Arrows at the ends (by touch: a step each). */
    if (sel > 0)
    {
        FeUi_Quad4(40, sy, 64, sy - 28, 64, sy + 28, 40, sy, FE_WHITE, FE_WHITE, FE_WHITE, FE_WHITE);
        FeUi_Flush(FE_ID, alpha);
    }
    if (sel < n - 1)
    {
        FeUi_Quad4(gFeUi.w - 40, sy, gFeUi.w - 64, sy - 28, gFeUi.w - 64, sy + 28, gFeUi.w - 40, sy, FE_WHITE, FE_WHITE,
                   FE_WHITE, FE_WHITE);
        FeUi_Flush(FE_ID, alpha);
    }
}

/* Lines from the left at (x, y), at most most of them; the next one's y. */
static float LeftLines(const char *text, float x, float y, float width, float size, FeCol c, int most, float alpha)
{
    char line[256];

    for (int i = 0; i < most && text != NULL && *text; i++)
    {
        text = FeUi_BreakLine(text, width, size, FE_FONT_BOLD, line, sizeof(line));
        FeUi_TextFit(line, FE_ID, x, y, size, FE_FONT_BOLD, c, 0, alpha, width);
        y += size * 1.4f;
    }
    return y;
}

static void Objective(int kind, int item, char *goal, size_t goalSize, char *bar, size_t barSize, float *part)
{
    static const int kBeat[NX_BONUS_COUNT] = {TX_COLLECTION_BEAT_DUSCLOPS, TX_COLLECTION_BEAT_KECLEON,
                                              TX_COLLECTION_CLEAR_SPHEAL, TX_COLLECTION_BEAT_KYOGRE,
                                              TX_COLLECTION_BEAT_GROUDON, TX_COLLECTION_BEAT_RAYQUAZA};
    NxObjective o = NxProfile_Objective(kind, item);
    char number[32];

    *bar = 0;
    *part = o.target > 0 ? (float)o.progress / (float)o.target : 1;
    switch (o.type)
    {
    case NX_OBJ_SPECIES:
        FeTextf(TX_COLLECTION_SPECIES, goal, (int)goalSize, (int)o.target);
        FeTextf(TX_COLLECTION_SPECIES_PROGRESS, bar, (int)barSize, (int)o.progress, (int)o.target);
        break;
    case NX_OBJ_SCORE:
        FeText_Number(number, sizeof(number), o.target);
        FeTextf(TX_COLLECTION_SCORE, goal, (int)goalSize, number);
        FeText_Number(number, sizeof(number), NxProfile_BestScore(-1));
        FeTextf(TX_COLLECTION_SCORE_PROGRESS, bar, (int)barSize, number);
        break;
    case NX_OBJ_BONUS:
        snprintf(goal, goalSize, "%s", FeText(kBeat[o.bonus >= 0 && o.bonus < NX_BONUS_COUNT ? o.bonus : 0]));
        snprintf(bar, barSize, "%s", FeText(o.progress >= o.target ? TX_COLLECTION_DONE : TX_COLLECTION_NOT_YET));
        break;
    case NX_OBJ_OTHERS:
        snprintf(goal, goalSize, "%s", FeText(TX_COLLECTION_ALL_BACKGROUNDS));
        FeTextf(TX_COLLECTION_BACKGROUNDS_PROGRESS, bar, (int)barSize, (int)o.progress, (int)o.target);
        break;
    default:
        snprintf(goal, goalSize, "%s",
                 FeText(kind == NX_COLL_BACKGROUND && item == NX_COLL_BG_BLACK ? TX_COLLECTION_NO_BACKGROUND
                                                                             : TX_COLLECTION_FROM_START));
        break;
    }
}

void FeCollection_ItemGoal(int kind, int item, char *out, size_t size)
{
    char bar[96];
    float part;

    Objective(kind, item, out, size, bar, sizeof(bar), &part);
}

const char *FeCollection_ItemName(int kind, int item, char *out, size_t size)
{
    static const int kRooms[NX_COLL_BG_COUNT] = {
        TX_OPT_BACKGROUND_BLACK,     TX_OPT_BACKGROUND_ARCADE,  TX_OPT_BACKGROUND_BEACH,      TX_OPT_BACKGROUND_NIGHT,
        TX_OPT_BACKGROUND_NEON,      TX_OPT_BACKGROUND_BEDROOM, TX_OPT_BACKGROUND_MANOR,      TX_OPT_BACKGROUND_SAFARI,
        TX_OPT_BACKGROUND_ICE,       TX_OPT_BACKGROUND_TRENCH,  TX_OPT_BACKGROUND_VOLCANO,    TX_OPT_BACKGROUND_SKY_PILLAR,
        TX_OPT_BACKGROUND_HALL_OF_FAME, TX_OPT_BACKGROUND_LITTLEROOT};

    if (kind == NX_COLL_BACKGROUND)
        return FeText(kRooms[item]);
    if (item == NX_HAND_TODAY)
        return FeText(TX_COLLECTION_HAND_USUAL);
    FeTextf(TX_COLLECTION_HAND_GENERATION, out, (int)size, item);
    return out;
}

/* A capsule at the right of (x, y): green IN USE, dark LOCKED, dark green UNLOCKED. */
static void Chip(const char *word, float rx, float y, int kind, float alpha)
{
    float size = 22, w = FeUi_TextWidth(word, size, FE_FONT_BLACK) + size * 1.5f + (kind != 2 ? size * 1.1f : 0);
    float cx = rx - w / 2, tx = cx + (kind != 2 ? size * .5f : 0);
    FeCol fill = kind == 0 ? FE_GREEN : kind == 1 ? FE_HEX(0x2a3350, 1) : FE_HEX(0x1c3a2a, 1);

    FeUi_Box(FeUi_T(cx, y), w, size * 1.75f, size * .875f, fill, fill, FE_WHITE, 0, alpha);
    if (kind == 0)
        Tick(cx - w / 2 + size * 1.05f, y, size * .9f, FE_WHITE, alpha);
    else if (kind == 1)
        Padlock(cx - w / 2 + size * 1.05f, y - size * .05f, size * 1.05f, FE_WHITE, alpha);
    FeUi_Text(word, FE_ID, tx, y, size, FE_FONT_BLACK, kind == 2 ? FE_HEX(0x35c173, 1) : FE_WHITE, .5f, alpha);
}

static void Details(float px, float py, float pw, float ph, float alpha)
{
    int item = S.sel[S.tab];
    bool open = NxProfile_Unlocked(Kind(S.tab), item);
    bool use = item == *InUse(S.tab);
    char name[96], goal[256], bar[96];
    const char *state = FeText(use ? TX_COLLECTION_IN_USE : open ? TX_COLLECTION_UNLOCKED : TX_COLLECTION_LOCKED);
    float part, x = px + 40, w = pw - 80, y = py + 54, chipW = FeUi_TextWidth(state, 22, FE_FONT_BLACK) + 22 * 2.8f;
    float shake = gFeUi.t - S.refusedT < .35f ? sinf((gFeUi.t - S.refusedT) * 60) * 10 * (1 - (gFeUi.t - S.refusedT) / .35f) : 0;

    FeUi_Shadow(FeUi_T(px + pw / 2, py + ph / 2 + 14), pw, ph, 30, 30, FE_HEX(0x000000, .35f * alpha));
    FeUi_Box(FeUi_T(px + pw / 2 + shake, py + ph / 2), pw, ph, 30, FE_HEX(0x0e1838, .9f), FE_HEX(0x0e1838, .9f),
             FE_HEX(0x2a3350, 1), 3, alpha);
    x += shake;
    FeUi_TextFit(FeCollection_ItemName(Kind(S.tab), item, name, sizeof(name)), FE_ID, x, y, 42, FE_FONT_BLACK, FE_WHITE, 0, alpha, w - chipW - 24);
    Chip(state, x + w, y, use ? 0 : open ? 2 : 1, alpha);
    Objective(Kind(S.tab), item, goal, sizeof(goal), bar, sizeof(bar), &part);
    y = LeftLines(goal, x, y + 62, w, 30, FE_HEX(0xc9d6f2, 1), 2, alpha);
    if (*bar)
    {
        float by = py + ph - 74, full = 22 + (w - 22) * FeUi_Clamp01(part);
        bool done = part >= 1;

        FeUi_Box(FeUi_T(x + w / 2, by), w, 22, 11, FE_HEX(0xdde5f2, 1), FE_HEX(0xe7edf7, 1), FE_WHITE, 0, alpha);
        if (part > 0)
            FeUi_Box(FeUi_T(x + full / 2, by), full, 22, 11, done ? FE_HEX(0x35c173, 1) : FE_BLUE_TOP,
                     done ? FE_GREEN : FE_BLUE_BOTTOM, FE_WHITE, 0, alpha);
        FeUi_TextFit(bar, FE_ID, x, by + 40, 26, FE_FONT_BLACK, FE_WHITE, 0, alpha, w * .7f);
        if (NxProfile_Objective(Kind(S.tab), item).type == NX_OBJ_SPECIES)
        {
            char percent[16];

            snprintf(percent, sizeof(percent), "%d%%", (int)(part * 100 + .5f));
            FeUi_Text(percent, FE_ID, x + w, by + 40, 26, FE_FONT_BOLD, FE_HEX(0xc9d6f2, 1), 1, alpha);
        }
    }
    FeUi_Hit(FE_HIT_NONE, 0, px + pw / 2, py + ph / 2, pw, ph);
}

static void Toast(float alpha)
{
    float k = gFeUi.t - S.toastT;
    char line[160];
    float a, w, y = gFeUi.land ? 290 : 330;

    if (k < 0 || k > 2.2f)
        return;
    a = alpha * FeUi_Clamp01(k / .15f) * FeUi_Clamp01((2.2f - k) / .3f);
    FeTextf(TX_COLLECTION_NOW_IN_USE, line, (int)sizeof(line), S.toast);
    w = FeUi_TextWidth(line, 30, FE_FONT_BLACK) + 100;
    FeUi_Shadow(FeUi_T(gFeUi.w / 2, y + 8), w, 76, 38, 20, FE_HEX(0x0a1430, .35f * a));
    FeUi_Box(FeUi_T(gFeUi.w / 2, y), w, 76, 38, FE_HEX(0x35c173, 1), FE_GREEN, FE_WHITE, 0, a);
    Tick(gFeUi.w / 2 - w / 2 + 44, y, 28, FE_WHITE, a);
    FeUi_Text(line, FE_ID, gFeUi.w / 2 + 18, y, 30, FE_FONT_BLACK, FE_WHITE, .5f, a);
}

static void DrawUi(bool room)
{
    static const int buttons[] = {FE_BTN_LEFTRIGHT, FE_BTN_B, FE_BTN_A};
    const char *words[] = {FeText(TX_HINT_CHOOSE), FeText(TX_HINT_BACK), FeText(TX_COLLECTION_USE)};
    float alpha = gNxSettings.reduceMotion ? 1 : FeUi_Clamp01((gFeUi.t - S.openT) / .3f);
    float w = gFeUi.w, h = gFeUi.h, top = gFeUi.land ? 300 : 380, sy = gFeUi.land ? h - (FeUi_ByTouch() ? 270 : 180) : h - (FeUi_ByTouch() ? 454 : 240);
    float selH = (gFeUi.land ? 214 : 188) * 1.3f * 9 / 16;
    float pw = gFeUi.land ? fminf(820, w - 120) : w - 80, ph = 290, px = gFeUi.land ? 60 : 40;
    float py = sy - selH / 2 - (gFeUi.land ? 60 : 70) - ph;
    FeCol shade = FE_HEX(0x0a1430, room ? .75f : .35f), clear = FE_HEX(0x0a1430, 0);
    FeCol shadeLow = FE_HEX(0x0a1430, room ? .85f : .45f);

    /* Darker at the top and the bottom, for the words over the room. */
    FeUi_Quad4(0, -gFeUi.above, w, -gFeUi.above, w, top, 0, top, shade, shade, clear, clear);
    FeUi_Quad4(0, h * (gFeUi.land ? .5f : .58f), w, h * (gFeUi.land ? .5f : .58f), w, h + gFeUi.below, 0,
               h + gFeUi.below, clear, clear, shadeLow, shadeLow);
    FeUi_Flush(FE_ID, alpha);
    FeUi_Badge(FeText(TX_COLLECTION_TITLE), w / 2, gFeUi.land ? 80 : 110, alpha);
    Tabs(gFeUi.land ? 186 : 228, alpha);
    Details(px, py, pw, ph, alpha);
    Strip(sy, alpha);
    Toast(alpha);
    if (FeUi_ByTouch())
        FeUi_AnswersFloat(words[2], words[1], w / 2, h - 32 - gFeUi.foot, alpha);
    else
        FeUi_Prompts(buttons, words, 3, alpha);
}

void FeCollection_Draw(NxGfxTexture *out, int width, int height)
{
    float unit = fminf((float)width, (float)height) / 1080.0f, t, h;
    bool room;

    if (!S.open)
        return;
    t = S.frame++ / 60.0f;
    if (S.openT < 0)
        S.openT = t;
    S.unit = unit;
    h = FeUi_SafeHeight(height, unit);
    room = NxRoom_Load();
    /* The table is made over the first frames (the menu's background then). */
    if (room && !S.prepared)
        S.prepared = NxTable_PrepareStep(NxRoom_State()->table, width, height);
    if (room && S.prepared)
    {
        /* (After the camera has eased from the player's onto the default
         * one, a fifth of the way a frame.) */
        if (S.thumbsMade[S.tab] < Count(S.tab) && ++S.settle > 40)
            MakeThumb(width, height);
        if (S.tab == TAB_BACKGROUNDS)
            DrawRoomAt(S.sel[S.tab], -1, NULL, t, ROOM_INTRO, out);
        else
        {
            /* Clear of the panel at the left, or under it in portrait. */
            HandView wide = {78, .6f, -.22f}, tall = {96, 0, -.24f};

            DrawRoomAt(HandRoom(), S.sel[S.tab], width > height ? &wide : &tall, t, 0, out);
        }
        FeDraw_BeginOver(out, width, height, width / unit, h);
        FeUi_BeginFrame(width / unit, h, unit, t, 0);
    }
    else
    {
        FeDraw_BeginOn(out, width, height, width / unit, h);
        FeUi_BeginFrame(width / unit, h, unit, t, 0);
        FeUi_MenuBackground(0);
    }
    DrawUi(room && S.prepared);
}

/* ---------- touch ---------- */

void FeCollection_Touch(int phase, float px, float py)
{
    float x = px / S.unit;
    FeMenuHit hit;

    if (!S.open || S.unit <= 0)
        return;
    if (phase == 0)
    {
        sTouch.down = true, sTouch.moved = false;
        sTouch.startX = x;
        sTouch.startStrip = S.strip[S.tab];
        return;
    }
    if (!sTouch.down)
        return;
    hit = FeUi_HitTest(px, py);
    if (phase == 1)
    {
        float step = gFeUi.land ? 232 : 206;

        if (fabsf(x - sTouch.startX) > 24)
            sTouch.moved = true;
        if (sTouch.moved)
        {
            /* The strip follows the finger; the item under the middle is chosen. */
            float pos = sTouch.startStrip - (x - sTouch.startX) / step;
            S.strip[S.tab] = pos, S.stripV[S.tab] = 0;
            Select((int)lroundf(pos));
        }
        return;
    }
    sTouch.down = false;
    if (sTouch.moved)
        return;
    if (hit.kind == FE_HIT_BUTTON)
    {
        if (hit.index == FE_BTN_B)
            Close();
        else if (hit.index == FE_BTN_A)
            Use();
    }
    else if (hit.kind == FE_HIT_TAB)
        SetTab(hit.index);
    else if (hit.kind == FE_HIT_ROW)
    {
        /* A tile picks it; the chosen one again: as A. */
        if (hit.index == S.sel[S.tab])
            Use();
        else
            Select(hit.index);
    }
    else if (hit.kind == FE_HIT_NONE && py / S.unit > gFeUi.h * .5f && fabsf(x - gFeUi.w / 2) > gFeUi.w / 2 - 90)
        Select(S.sel[S.tab] + (x < gFeUi.w / 2 ? -1 : 1)); /* the arrows at the ends */
}
