/*
 * The extras (fe_ereader.h), the e-Reader's page and the cheats': the row of cards and the words, how the
 * chosen card leaves the row and is swiped, what the two handhelds' screens say
 * meanwhile, and the lights around them. The shapes are fe_ereader_model.c's.
 */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "fe_cheats.h"
#include "fe_ereader.h"
#include "fe_ereader_cards.h"
#include "fe_ereader_model.h"
#include "fe_menu.h"
#include "fe_options.h"
#include "fe_text.h"
#include "fe_ui.h"
#include "nx_ereader.h"
#include "nx_platform.h"
#include "nx_settings.h"
#include "nx_sfx.h"

enum
{
    KEY_A = 1 << 0,
    KEY_B = 1 << 1,
    KEY_START = 1 << 3,
    KEY_RIGHT = 1 << 4,
    KEY_LEFT = 1 << 5,
    KEY_R = 1 << 8,
    KEY_L = 1 << 9,
    KEY_X = 1 << 10,
    KEY_ZL = 1 << 12,
    KEY_ZR = 1 << 13,

    SCREEN_W = 480, SCREEN_H = 320,
};

/* The swipe, in seconds. */
#define T_FLY .80f   /* the card leaves for the slot */
#define T_DROP 1.36f  /* it is beside the slot, turned to it */
#define T_IN 1.50f    /* it is at the slot's height */
#define T_SLIDE 1.56f
#define T_OUT 2.26f
#define T_GOOD 2.40f  /* the handheld has it */
#define T_REST 3.00f
#define T_LEAVE .35f /* to white, for the bonus boards' menu */
#define SLIDE_IN 74.0f /* millimetres, from where the card is set in to the middle: clear of the folding one */
#define SLIDE 98.0f   /* and from there to where it leaves */
#define SLOT_Z (FE_ER_SLOT_Z + FE_ER_CARD_H / 2.0f)
#define UPRIGHT (FE_PI / 2) /* out of the machine's face */
#define MIDDLE 37.0f        /* the machine's, reader and all: it turns round this */
#define CENTRE -46.0f       /* the two machines' middle, across */
#define T_BACK .55f         /* from the swipe to the menu again */

#define T_TURN .40f         /* from one page to the other */
#define T_CODE .75f         /* a cheat's code goes in */
#define T_CODE_END 2.4f     /* the handheld says what is on until then */

enum { MENU, SWIPE, BACK };
enum { READER, CHEATS, PAGES };

static struct
{
    bool open;
    int mode;
    int page, next;  /* the page shown, and the one it is turning to */
    int turn;        /* since which frame; 0: it is not */
    int card;        /* the page's chosen one */
    int others;      /* the other page's */
    int code;        /* since which frame a cheat's code goes in; 0: none */
    int coded;       /* that cheat */
    int frame, start; /* start: the mode's first frame */
    int repeat;       /* frames left or right has been held */
    float unit;
    int width, height;
    float away; /* how much further off the model puts a narrow picture's camera */
    unsigned sounds; /* those played this time */
    bool read;       /* the card has been, this time */
    int leave;       /* since which frame the screen goes white for the bonus boards; 0: it does not */
    float row, rowV; /* where the row is, sprung towards the card */
    int fronts;      /* the row's pictures asked for so far, one a frame */
    FeErScene scene; /* as last drawn */
    FeErScene from;  /* the one the menu comes back from */
} S;

/* The pokeball wipe between the title menu and this, as between the game's own
 * menus (fe_menu.c), with their fades' lengths. None with reduce motion. */
#define WIPE_CLOSES 16
#define WIPE_OPENS 32
enum
{
    WIPE_NONE,
    WIPE_OVER_TITLE, /* open, but the title menu still shows */
    WIPE_ONTO_THIS,
    WIPE_OVER_THIS,
    WIPE_ONTO_TITLE, /* closed already */
};
static struct
{
    int part, frame; /* frame: of the part */
    bool back;       /* B while it came in: it closes as soon as it is there */
} sWipe;

static struct
{
    bool down, moved;
    float startX, startRow;
} sTouch;

/* Where things are, in design units; the picture is the whole screen, from
 * top on, all of it high. */
typedef struct
{
    float top, all;
    float x, y, mm;               /* the machine's middle, and a millimetre there */
    float cardW, chosen, gap, rowY; /* a card, how much larger the chosen one, their middle */
    float panelW, panelH, panelY; /* (its middle) */
} Layout;
static NxGfxTexture *sScreen, *sFoldingScreen;

/* ---------- movement ---------- */

#define VALUES 6
#define ALL 63u
#define ALL_BUT_X 62u

typedef struct
{
    float t;
    unsigned rests; /* which of the values stop there: a bit each */
    float v[VALUES];
    bool world;     /* the card's: in the world, not in the machine's space */
} Key;

/* The card: x, y, z, yaw, pitch, roll. */
static const Key kCard[] = {
    {0.00f, 0, {0, 0, 0, -2 * FE_PI, 0, 0}, true}, /* (at: the row's, OnRow) */
    {0.58f, ALL, {0, 4, 165, 0, .04f, -.05f}, true},
    {T_FLY, ALL, {0, 6, 165, 0, .04f, -.05f}, true},
    /* (Over the folding one's lid, and into the slot from above.) */
    {1.10f, 0, {-62, 80, 96, .15f, .1f, .08f}, true},
    {T_DROP, 0, {-SLIDE_IN - 3, FE_ER_SLOT_Y, SLOT_Z + 24, 0, UPRIGHT, 0}, false},
    {T_IN, ALL, {-SLIDE_IN, FE_ER_SLOT_Y, SLOT_Z, 0, UPRIGHT, 0}, false},
    {T_SLIDE, ALL, {-SLIDE_IN, FE_ER_SLOT_Y, SLOT_Z, 0, UPRIGHT, 0}, false},
    {T_OUT, ALL_BUT_X, {SLIDE, FE_ER_SLOT_Y, SLOT_Z, 0, UPRIGHT, 0}, false},
    {2.52f, 0, {92, 80, 90, 0, 2.6f, -.12f}, true},
    {T_REST, ALL, {0, 72, 110, 0, 2 * FE_PI, 0}, true},
};
/* The camera: where it is, and what it looks at. */
static const Key kCamera[] = {
    {0.00f, ALL, {0, 40, 520, 0, 6, 0}, false},     {T_FLY, ALL, {0, 40, 510, 0, 6, 0}, false},
    {T_IN, 0, {-50, 64, 410, -46, 10, 0}, false}, {T_OUT, 0, {-28, 64, 410, -32, 10, 0}, false},
    {T_REST, ALL, {-42, 40, 510, -42, 16, 0}, false},
};
/* The machine: pitch, yaw, and its middle's height. */
static const Key kMachine[] = {
    {0.00f, ALL, {-.35f, 0, 0}, false},     {T_FLY, ALL, {-.35f, 0, 0}, false},     {T_IN, ALL, {-.95f, .34f, 0}, false},
    {T_OUT, ALL, {-.95f, .30f, 0}, false}, {T_REST, ALL, {-.60f, 0, -10}, false},
};

/* The folding one: where its hinge is, then pitch, yaw. Out of the card's way
 * while that goes by. */
static const Key kFolding[] = {
    {0.00f, ALL, {-124, -4, 0, -.42f, .10f, 0}, false},    {T_FLY, ALL, {-124, -4, 0, -.42f, .10f, 0}, false},
    {T_IN, ALL, {-144, -34, -28, -.50f, .20f, 0}, false},   {T_OUT, ALL, {-144, -34, -28, -.50f, .20f, 0}, false},
    {T_REST, ALL, {-126, 2, 0, -.42f, .12f, 0}, false},
};

/* How many the page's row has, their names and what they give. */
static int Count(void)
{
    return S.page == CHEATS ? FE_CHEATS : FE_ER_CARDS;
}

static const char *Name(int card)
{
    return S.page == CHEATS ? FeCheats_Name(card) : FeEreaderCards_Name(card);
}

static const char *Help(int card)
{
    return S.page == CHEATS ? FeCheats_Help(card) : FeEreaderCards_Help(card);
}

static bool IsOn(int card)
{
    return S.page == CHEATS ? FeCheats_IsOn(card) : card == NxEreader_Card();
}

static bool AnyOn(void)
{
    return S.page == CHEATS ? FeCheats_AnyOn() : NxEreader_Card() >= 0;
}

/* How far the page is turned: 0, 1 as it changes, 0. */
static float Turned(void)
{
    float k = S.turn > 0 ? FeUi_Clamp01((S.frame - S.turn) / 60.0f / T_TURN) : 0;

    return 1 - fabsf(2 * k - 1);
}

/* Along smooth curves through the keys. */
static void Follow(const Key *keys, int count, float t, float out[VALUES])
{
    int i = 0;
    float d, k, h[4];

    while (i < count - 2 && t >= keys[i + 1].t)
        i++;
    d = keys[i + 1].t - keys[i].t, k = FeUi_Clamp01((t - keys[i].t) / d);
    h[0] = (2 * k - 3) * k * k + 1, h[1] = ((k - 2) * k + 1) * k, h[2] = (3 - 2 * k) * k * k, h[3] = (k - 1) * k * k;
    for (int n = 0; n < VALUES; n++)
    {
        float slope[2];

        for (int end = 0; end < 2; end++)
        {
            int at = i + end, a = at > 0 ? at - 1 : 0, b = at < count - 1 ? at + 1 : at;

            slope[end] = keys[at].rests >> n & 1 ? 0 : (keys[b].v[n] - keys[a].v[n]) / (keys[b].t - keys[a].t);
        }
        out[n] = h[0] * keys[i].v[n] + h[1] * d * slope[0] + h[2] * keys[i + 1].v[n] + h[3] * d * slope[1];
    }
}

/* A knock at t0 that dies away: 0, then around it. */
static float Knock(float t, float t0, float speed, float fade)
{
    return t < t0 ? 0 : sinf((t - t0) * speed) * expf(-(t - t0) * fade);
}

/* Where the card is in the slot: straight on, and a little faster in the
 * middle, as a hand does it. */
static float SlideX(float t)
{
    float k = FeUi_Tw(t, T_SLIDE, T_OUT - T_SLIDE);

    return -SLIDE_IN + (SLIDE_IN + SLIDE) * (k * .8f + .2f * k * k * (3 - 2 * k));
}

/* How much of the dot code has gone by the reading head. */
static float ReadPart(float t)
{
    return t < T_SLIDE ? 0 : FeUi_Clamp01((SlideX(t) + FE_ER_CARD_W / 2.0f) / FE_ER_CARD_W);
}

static Layout Lay(void)
{
    const float w = gFeUi.w, h = gFeUi.h, land = gFeUi.land;
    Layout l = {.top = -gFeUi.above, .all = h + gFeUi.above + gFeUi.below, .x = w / 2};
    float from = land ? 24 : 178, to, high;

    l.cardW = land ? 226 : 262, l.chosen = land ? 1.35f : 1.3f, l.gap = land ? 26 : 22;
    high = l.cardW * FE_ER_CARD_H / FE_ER_CARD_W * l.chosen;
    l.rowY = h - (land ? 100 : 150) - high / 2;
    l.panelW = fminf(land ? 1000 : 960, w - 80), l.panelH = land ? 158 : 236;
    l.panelY = l.rowY - high / 2 - 44 - l.panelH / 2;
    to = l.panelY - l.panelH / 2 - 20;
    /* (The cable's box stands higher over the middle than anything is below.) */
    if (S.page == CHEATS)
        l.mm = fminf((to - from) / 172, w * .8f / 145), l.y = (from + to) / 2 + 2 * l.mm;
    else
        l.mm = fminf((to - from) / 202, w * .92f / 246), l.y = (from + to) / 2 + 7 * l.mm;
    return l;
}

/* The menu's camera: straight on, and moved down for the machine to be up
 * there. (gFeUi has the frame's size: Begin.) */
static float MenuCamera(const Layout *l, float eye[3], float look[3])
{
    float y = -(l->top + l->all / 2 - l->y) / l->mm, far = FeEreaderModel_Distance(S.width, S.height, l->mm / l->all);

    eye[0] = look[0] = S.page == CHEATS ? 0 : CENTRE, eye[1] = look[1] = y, eye[2] = far, look[2] = 0;
    return far;
}

/* Where the chosen card of the row is, in the world as that camera sees it. */
static void OnRow(const Layout *l, float at[3])
{
    float eye[3], look[3], far = MenuCamera(l, eye, look), mm = l->cardW * l->chosen / FE_ER_CARD_W;

    /* (What is k times as large as at the middle is that much nearer.) */
    at[0] = eye[0], at[1] = eye[1] - (l->rowY - l->top - l->all / 2) / mm;
    at[2] = far * S.away * (1 - l->mm / mm);
}

/* The machine in the menu: it hops to a beat of its own. */
static void Bob(float t, FeErPose *m)
{
    float beat = t * 3.3f, hop = gNxSettings.reduceMotion ? 0 : fabsf(sinf(beat)), side = gNxSettings.reduceMotion ? 0 : sinf(beat);

    m->pitch = -.62f + .05f * hop, m->yaw = .13f * side, m->roll = -.055f * side;
    m->at[0] = 0, m->at[1] = -MIDDLE * cosf(m->pitch) - 5 + 11 * hop, m->at[2] = -MIDDLE * sinf(m->pitch);
}

/* The folding one, half a beat after it. */
static void BobFolding(float t, FeErPose *m)
{
    float beat = t * 3.3f + FE_PI / 2, hop = gNxSettings.reduceMotion ? 0 : fabsf(sinf(beat)), side = gNxSettings.reduceMotion ? 0 : sinf(beat);

    *m = (FeErPose){{-124, -10 + 8 * hop, 0}, .10f + .08f * side, -.42f + .04f * hop, .035f * side};
}

/* From the world to the machine's space. (Of the turns only the pitch: it has
 * next to no other while a card is out in the world.) */
static void Inside(const FeErPose *m, float v[VALUES])
{
    float cy = cosf(m->yaw), sy = sinf(m->yaw), cp = cosf(m->pitch), sp = sinf(m->pitch), cr = cosf(m->roll), sr = sinf(m->roll);
    float x = v[0] - m->at[0], y = v[1] - m->at[1], z = v[2] - m->at[2], a = cy * x - sy * z, b, c = sy * x + cy * z;

    b = cp * y + sp * c, c = cp * c - sp * y;
    v[0] = cr * a + sr * b, v[1] = cr * b - sr * a, v[2] = c;
    v[4] -= m->pitch;
}

static float Mix(float a, float b, float k)
{
    return a + (b - a) * k;
}

static void MixPose(FeErPose *to, const FeErPose *from, float k)
{
    for (int i = 0; i < 3; i++)
        to->at[i] = Mix(from->at[i], to->at[i], k);
    to->yaw = Mix(from->yaw, to->yaw, k), to->pitch = Mix(from->pitch, to->pitch, k), to->roll = Mix(from->roll, to->roll, k);
}

static void MixCamera(FeErScene *to, const FeErScene *from, float k)
{
    for (int i = 0; i < 3; i++)
        to->eye[i] = Mix(from->eye[i], to->eye[i], k), to->look[i] = Mix(from->look[i], to->look[i], k);
}

/* The menu's scene, with the card where the row has it. */
static void MenuPose(const Layout *l, float clock, FeErScene *scene)
{
    float v[VALUES] = {0};

    MenuCamera(l, scene->eye, scene->look);
    Bob(clock, &scene->machine);
    BobFolding(clock, &scene->folding);
    scene->cheats = S.page == CHEATS;
    if (scene->cheats)
    {
        float t = S.code > 0 ? (S.frame - S.code) / 60.0f : T_CODE_END, on = FeCheats_AnyOn();

        /* Red as the code goes in, then green while any is on. */
        scene->slot = t < T_CODE ? .75f + .25f * sinf(t * 50) : on ? .8f : 0;
        scene->good = t < T_CODE ? 0 : 1;
        scene->machine.at[1] += 10 * Knock(t, T_CODE, 12, 6);
    }
    /* (Up and out as the page turns, the other's down and in.) */
    scene->machine.at[1] += 250 * FeUi_InOut(Turned()), scene->folding.at[1] += 250 * FeUi_InOut(Turned());
    OnRow(l, v);
    Inside(&scene->machine, v);
    scene->card = (FeErPose){{v[0], v[1], v[2]}, v[3], v[4], v[5]};
}

/* The swipe's, t seconds after it began in the menu. */
static void Pose(const Layout *l, float clock, float t, FeErScene *scene)
{
    const int keys = sizeof(kCard) / sizeof(kCard[0]);
    Key card[sizeof(kCard) / sizeof(kCard[0])];
    float v[VALUES], good = FeUi_Tw(t, T_GOOD, .15f), k = FeUi_InOut(FeUi_Tw(t, 0, .6f)), sway = gNxSettings.reduceMotion ? 0 : 1, c;
    FeErPose *m = &scene->machine;
    FeErScene menu = {0};

    MenuPose(l, clock, &menu);
    Follow(kMachine, sizeof(kMachine) / sizeof(kMachine[0]), t, v);
    m->pitch = v[0] + .02f * sway * sinf(t * 1.3f), m->yaw = v[1] + .04f * sway * sinf(t * .9f);
    /* The card set to it, drawn through it, and read. */
    m->roll = .02f * Knock(t, T_IN - .03f, 20, 8);
    m->yaw -= .06f * Knock(t, T_OUT, 12, 5);
    c = cosf(m->pitch);
    m->at[1] = v[2] - MIDDLE * c - 3 * Knock(t, T_IN - .03f, 24, 9) + 12 * Knock(t, T_GOOD, 11, 5);
    m->at[2] = -MIDDLE * sinf(m->pitch);
    MixPose(m, &menu.machine, k);
    Follow(kFolding, sizeof(kFolding) / sizeof(kFolding[0]), t, v);
    /* (It hops as the card arrives.) */
    scene->folding = (FeErPose){{v[0], v[1] + 10 * Knock(t, T_GOOD + .08f, 11, 5), v[2]}, v[4] + .03f * sway * sinf(t * 1.1f), v[3], 0};
    MixPose(&scene->folding, &menu.folding, k);

    /* The keys that are in the world, as the machine sees them. */
    memcpy(card, kCard, sizeof(card));
    OnRow(l, card[0].v);
    for (int i = 0; i < keys; i++)
        if (card[i].world)
            Inside(m, card[i].v);
    Follow(card, keys, t, v);
    if (t >= T_SLIDE && t < T_OUT)
        v[0] = SlideX(t);
    scene->card = (FeErPose){{v[0], v[1], v[2]}, v[3], v[4], v[5]};
    if (t < T_FLY || t > T_REST)
    {
        /* Shown, it is never quite still. */
        float shown = sway * (t < T_FLY ? FeUi_Tw(t, .58f, .1f) * (1 - FeUi_Tw(t, T_FLY - .1f, .1f)) : FeUi_Tw(t, T_REST, .6f));

        scene->card.at[1] += shown * 1.6f * sinf(t * 2.6f);
        scene->card.roll += shown * .03f * sinf(t * 1.7f);
    }
    Follow(kCamera, sizeof(kCamera) / sizeof(kCamera[0]), t, v);
    memcpy(scene->eye, v, sizeof(scene->eye)), memcpy(scene->look, v + 3, sizeof(scene->look));
    MixCamera(scene, &menu, k);

    scene->slot = good > 0 ? .75f + .25f * cosf((t - T_GOOD) * 5) : ReadPart(t) > 0 ? .8f + .2f * sinf(t * 70) : 0;
    scene->good = good;
    scene->flow = FeUi_Tw(t, T_SLIDE + .2f, .1f) * (1 - FeUi_Tw(t, T_GOOD + .1f, .15f));
    scene->flowAt = (t - T_SLIDE) * 1.5f;
}

/* And from there, wherever it had got to, to the menu again. */
static void BackPose(const Layout *l, float clock, float t, FeErScene *scene)
{
    float k = FeUi_InOut(FeUi_Tw(t, 0, T_BACK));

    MenuPose(l, clock, scene);
    /* (The same way up, however many times the card has turned over.) */
    scene->card.pitch += 2 * FE_PI * roundf((S.from.card.pitch - scene->card.pitch) / (2 * FE_PI));
    scene->card.yaw += 2 * FE_PI * roundf((S.from.card.yaw - scene->card.yaw) / (2 * FE_PI));
    MixPose(&scene->machine, &S.from.machine, k), MixPose(&scene->card, &S.from.card, k);
    MixPose(&scene->folding, &S.from.folding, k);
    scene->over = true; /* (the row can be further off than the machine) */
    MixCamera(scene, &S.from, k);
    scene->slot = S.from.slot * (1 - k), scene->good = S.from.good;
}

/* ---------- pictures ---------- */

/* What the folding one shows, the one with the game: a Poké Ball that waits,
 * then fills with what comes through the cable, then the card. */
static void DrawFoldingScreen(float t, float clock)
{
    const float w = 240, h = 160, done = t - T_GOOD - .08f, part = FeUi_Clamp01((t - T_SLIDE - .25f) / (T_GOOD - T_SLIDE - .2f));
    const bool still = gNxSettings.reduceMotion;
    NxGfxTexture *front = FeEreaderCards_Front(S.card);
    FeCol top = FE_HEX(0xe8574a, 1), bottom = FE_HEX(0x9c2340, 1);

    if (sFoldingScreen == NULL)
        sFoldingScreen = NxGfx_CreateTexture(SCREEN_W, SCREEN_H, NXG_RGBA8, 1, 0, NXG_SAMPLE_LINEAR, NXG_TEX_RENDER);
    if (sFoldingScreen == NULL)
        return;
    FeDraw_BeginOn(sFoldingScreen, SCREEN_W, SCREEN_H, w, h);
    FeUi_BeginFrame(w, h, SCREEN_W / w, t, 1);
    if (done >= 0)
        top = FE_HEX(0xffd84a, 1), bottom = FE_HEX(0xf59a23, 1);
    FeUi_Quad4(0, 0, w, 0, w, h, 0, h, top, top, bottom, bottom);
    for (int i = 0; i < 14; i++)
    {
        float a = i * FE_PI / 7 + (still ? 0 : clock * .35f), b = a + FE_PI / 14;
        FeCol c = FE_HEX(0xffffff, done >= 0 ? .28f : .09f);

        FeUi_V(w / 2, h / 2, c), FeUi_V(w / 2 + cosf(a) * 260, h / 2 + sinf(a) * 260, c), FeUi_V(w / 2 + cosf(b) * 260, h / 2 + sinf(b) * 260, c);
    }
    FeUi_Flush(FE_ID, 1);
    if (done < 0)
    {
        float r = 40 * (still ? 1 : 1 + .05f * sinf(clock * 4) + .10f * part);

        if (part > 0)
        {
            FeUi_Ring(w / 2, h / 2, 60, 9, FE_HEX(0x5a1230, .7f));
            FeUi_Arc(w / 2, h / 2, 60, 9, 0, 2 * FE_PI * part, FE_YELLOW);
            FeUi_Flush(FE_ID, 1);
        }
        FeUi_Pokeball(FeUi_TRS(w / 2, h / 2, still ? 0 : .22f * sinf(clock * 3.3f), 1, 1), r, 1);
    }
    else
    {
        const float pop = still ? 1 : FeUi_OutBack(FeUi_Tw(done, .02f, .35f), 2), cw = 178, ch = cw * FE_ER_CARD_H / FE_ER_CARD_W;
        const FeMat at = FeUi_TRS(w / 2, h / 2, -.05f, pop, pop);

        FeUi_Box(at, cw + 8, ch + 8, 10, FE_WHITE, FE_WHITE, FE_HEX(0x14234f, 1), 3, 1);
        if (front != NULL)
            FeDraw_Sprite(front, FeUi_Mul(at, FeUi_TRS(0, 0, 0, 1, -1)).m, -cw / 2, -ch / 2, cw, ch, FE_TINT_NONE);
        FeUi_Rect(0, 0, w, h, FE_HEX(0xffffff, 1 - FeUi_Tw(done, 0, .3f)));
        FeUi_Flush(FE_ID, 1);
    }
    FeDraw_End(sFoldingScreen);
}

/* What it shows with the cheat cartridge in: the code going in, then what is on. */
static void DrawCheatScreen(float clock)
{
    static const char kDigits[] = "0123456789ABCDEF";
    const float w = 240, h = 160, t = S.code > 0 ? (S.frame - S.code) / 60.0f : T_CODE_END;
    const bool shown = t < T_CODE_END, in = shown && t >= T_CODE;
    char code[16];

    if (sScreen == NULL)
        sScreen = NxGfx_CreateTexture(SCREEN_W, SCREEN_H, NXG_RGBA8, 1, 0, NXG_SAMPLE_LINEAR, NXG_TEX_RENDER);
    if (sScreen == NULL)
        return;
    FeDraw_BeginOn(sScreen, SCREEN_W, SCREEN_H, w, h);
    FeUi_BeginFrame(w, h, SCREEN_W / w, clock, 1);
    FeUi_Rect(0, 0, w, h, in ? FE_HEX(0x1d9a62, 1) : FE_HEX(0x10151f, 1));
    FeUi_Flush(FE_ID, 1);
    /* Codes run down behind. */
    for (int i = 0; i < 9; i++)
        for (int k = 0; k < 6; k++)
        {
            int n = i * 7 + k * 5 + (int)(clock * 3 + i * .37f);
            char one[2] = {kDigits[(n * 11 + i * k) & 15], 0};

            FeUi_Text(one, FE_ID, 14 + i * 26.5f, fmodf(k * 30 + clock * (14 + i % 3 * 6) + i * 17, 180) - 10, 15, FE_FONT_BLACK,
                      in ? FE_HEX(0xffffff, .16f) : FE_HEX(0x37d67a, .22f), .5f, 1);
        }
    snprintf(code, sizeof(code), "%s", shown ? FeCheats_Code(S.coded) : "---- ----");
    if (shown && !in)
        for (int i = 0; code[i]; i++)
            if (code[i] != ' ' && i >= t / T_CODE * 9) /* (one after the other they stand still) */
                code[i] = kDigits[(S.frame * 7 + i * 5) & 15];
    FeUi_Rect(18, 58, w - 36, 42, FE_HEX(0x05080e, in ? .45f : .85f));
    FeUi_Flush(FE_ID, 1);
    FeUi_Text(code, FE_ID, w / 2, 79, 30, FE_FONT_BLACK, in ? FE_WHITE : FE_HEX(0x5cf29a, 1), .5f, 1);
    FeUi_TextFit(FeText(in ? TX_EREADER_CODE_ON : TX_EREADER_ENTER_CODE), FE_ID, w / 2, 34, 21, FE_FONT_BLACK, FE_WHITE, .5f, 1, w - 24);
    if (shown)
        FeUi_TextFit(FeCheats_Name(S.coded), FE_ID, w / 2, 124, 20, FE_FONT_BLACK, FE_HEX(0xffe35a, 1), .5f, 1, w - 24);
    FeDraw_End(sScreen);
}

/* What the one with the reader shows: waiting (t below the slide), reading, done. */
static void DrawScreen(float t, float clock)
{
    const float w = 240, h = 160, read = ReadPart(t), done = t - T_GOOD;

    if (sScreen == NULL)
        sScreen = NxGfx_CreateTexture(SCREEN_W, SCREEN_H, NXG_RGBA8, 1, 0, NXG_SAMPLE_LINEAR, NXG_TEX_RENDER);
    if (sScreen == NULL)
        return;
    FeDraw_BeginOn(sScreen, SCREEN_W, SCREEN_H, w, h);
    FeUi_BeginFrame(w, h, SCREEN_W / w, t, 1);
    if (done < 0)
    {
        FeCol top = FE_HEX(0x2b4fa6, 1), bottom = FE_HEX(0x172a63, 1);

        FeUi_Quad4(0, 0, w, 0, w, h, 0, h, top, top, bottom, bottom);
        for (int i = 0; i < 12; i++)
            FeUi_Rect(0, fmodf(i * 14 + clock * 10, 168) - 4, w, 1.5f, FE_HEX(0xffffff, .07f));
        FeUi_Flush(FE_ID, 1);
        if (t < T_SLIDE)
        {
            /* A little card goes through a little slot. */
            float k = fmodf(clock, 1.4f) / 1.4f, x = FeUi_Lerp(62, 178, FeUi_InOut(k)), a = FeUi_Clamp01(fminf(k, 1 - k) * 6);

            FeUi_Rect(x - 22, 48, 44, 32, FE_HEX(0xffffff, a));
            FeUi_Rect(x - 18, 53, 36, 18, FE_HEX(0x5d94ea, a));
            FeUi_Rect(x - 18, 75, 36, 2, FE_HEX(0x222222, a));
            FeUi_Rect(56, 76, 128, 14, FE_HEX(0x0d1838, 1));
            FeUi_Flush(FE_ID, 1);
            FeUi_TextFit(FeText(TX_EREADER_WAITING), FE_ID, w / 2, 122, 21, FE_FONT_BLACK, FE_WHITE, .5f, 1, w - 24);
        }
        else
        {
            FeUi_TextFit(FeText(TX_EREADER_READING), FE_ID, w / 2, 50, 24, FE_FONT_BLACK, FE_WHITE, .5f, 1, w - 24);
            for (int i = 0; i < 16; i++)
                FeUi_Rect(26 + i * 11.8f, 84, 9.6f, 24, i < read * 16 ? FE_YELLOW : FE_HEX(0x0d1838, 1));
            FeUi_Flush(FE_ID, 1);
        }
    }
    else
    {
        float pop = FeUi_OutBack(FeUi_Tw(done, .05f, .35f), 2.2f);

        FeUi_Rect(0, 0, w, h, FE_HEX(0x1d9a62, 1));
        for (int i = 0; i < 12; i++)
        {
            float a = i * FE_PI / 6 + (gNxSettings.reduceMotion ? 0 : done * .5f), b = a + FE_PI / 14;
            FeCol c = FE_HEX(0x43bd84, 1);

            FeUi_V(w / 2, 64, c), FeUi_V(w / 2 + cosf(a) * 260, 64 + sinf(a) * 260, c), FeUi_V(w / 2 + cosf(b) * 260, 64 + sinf(b) * 260, c);
        }
        FeUi_Flush(FE_ID, 1);
        FeUi_Disc(0, 0, 36, FE_WHITE);
        FeUi_Line(-17, 1, -5, 14, 9, FE_GREEN), FeUi_Line(-8, 14, 18, -13, 9, FE_GREEN);
        FeUi_Flush(FeUi_TRS(w / 2, 54, 0, pop, pop), 1);
        FeUi_TextFit(FeText(TX_EREADER_CARD_READ), FE_ID, w / 2, 116, 21, FE_FONT_BLACK, FE_WHITE, .5f, FeUi_Tw(done, .1f, .2f), w - 24);
        FeUi_TextFit(FeEreaderCards_Name(S.card), FE_ID, w / 2, 141, 21, FE_FONT_BLACK, FE_HEX(0xffe35a, 1), .5f, FeUi_Tw(done, .2f, .2f), w - 24);
        FeUi_Rect(0, 0, w, h, FE_HEX(0xffffff, 1 - FeUi_Tw(done, 0, .3f)));
        FeUi_Flush(FE_ID, 1);
    }
    FeDraw_End(sScreen);
}

/* ---------- the light around it ---------- */

/* A soft round light. */
static void Glow(float x, float y, float r, FeCol c)
{
    const int n = 40;
    FeCol out = FeUi_A(c, 0), half = FeUi_A(c, .35f);

    for (int i = 0; i < n; i++)
    {
        float a = i * 2 * FE_PI / n, b = (i + 1) * 2 * FE_PI / n, m = r * .4f;
        float ax = cosf(a), ay = sinf(a), bx = cosf(b), by = sinf(b);

        FeUi_V(x, y, c), FeUi_V(x + ax * m, y + ay * m, half), FeUi_V(x + bx * m, y + by * m, half);
        FeUi_Quad4(x + ax * m, y + ay * m, x + ax * r, y + ay * r, x + bx * r, y + by * r, x + bx * m, y + by * m, half, out, out,
                   half);
    }
}

/* A point of the machine's on the screen; returns a millimetre's length there. */
static float At(float x, float y, float z, float out[2])
{
    const float point[3] = {x, y, z};

    FeEreaderModel_Project(point, out);
    out[0] *= gFeUi.w, out[1] = out[1] * (gFeUi.h + gFeUi.above + gFeUi.below) - gFeUi.above;
    return FeEreaderModel_Scale(point) * (gFeUi.h + gFeUi.above + gFeUi.below);
}

/* Behind the machines: their shadows, and rays from the card once it is read. */
static void DrawBehind(float t, const FeErScene *scene)
{
    float at[2], v[VALUES] = {0}, mm, k = FeUi_OutCubic(FeUi_Tw(t, T_GOOD + .25f, .6f));

    mm = At(0, -30, -75, at);
    Glow(0, 0, 1, FE_HEX(0x14234f, .38f));
    FeUi_Flush(FeUi_TRS(at[0], at[1], 0, 105 * mm, 17 * mm), 1);
    if (scene->cheats)
        return;
    v[0] = scene->folding.at[0], v[1] = scene->machine.at[1] - 34, v[2] = scene->folding.at[2] - 20;
    Inside(&scene->machine, v);
    mm = At(v[0], v[1], v[2], at);
    Glow(0, 0, 1, FE_HEX(0x14234f, .38f));
    FeUi_Flush(FeUi_TRS(at[0], at[1], 0, 62 * mm, 14 * mm), 1);
    if (k <= 0)
        return;
    mm = At(scene->card.at[0], scene->card.at[1], scene->card.at[2], at);
    for (int i = 0; i < 14; i++)
    {
        float a = i * FE_PI / 7 + (gNxSettings.reduceMotion ? 0 : t * .35f), b = a + FE_PI / 16, r = 150 * mm * k;
        FeCol c = FE_HEX(0xffcf1f, .55f), o = FE_HEX(0xffcf1f, 0);

        FeUi_V(at[0], at[1], c), FeUi_V(at[0] + cosf(a) * r, at[1] + sinf(a) * r, o), FeUi_V(at[0] + cosf(b) * r, at[1] + sinf(b) * r, o);
    }
    Glow(at[0], at[1], 95 * mm * k, FE_HEX(0xfff2b0, .9f));
    FeUi_Flush(FE_ID, 1);
}

/* In front of it: the slot's light, sparks from the slot, stars. */
static void DrawFront(float t, const FeErScene *scene)
{
    float at[2], mm, read = ReadPart(t), done = t - T_GOOD;

    if (read > 0 && t < T_OUT + .1f)
    {
        float a = .75f * (1 - FeUi_Tw(t, T_OUT, .1f));

        mm = At(0, FE_ER_SLOT_Y, 26, at);
        Glow(at[0], at[1], (26 + 3 * sinf(t * 70)) * mm, FE_HEX(0xff4a3a, a));
        FeUi_Flush(FE_ID, 1);
    }
    for (int i = 0; i < 36; i++)
    {
        /* Each leaves the slot in its turn, as the card goes by. */
        float born = T_SLIDE + .23f + i * .010f, age = (t - born) / .5f, r = fmodf(i * .618f, 1), x, z;

        if (age <= 0 || age >= 1)
            continue;
        x = (i & 1 ? 1 : -1) * 14.0f + ((i & 1 ? 1 : -1) * (12 + 26 * r)) * age, z = 24 + (18 + 30 * fmodf(i * .37f, 1)) * age - 34 * age * age;
        mm = At(x, FE_ER_SLOT_Y - 3, z, at);
        FeUi_Star(at[0], at[1], (1.2f + 1.8f * r) * mm * (1 - age), i + t * 4, FeUi_Mix(FE_YELLOW, FE_WHITE, r * .6f));
    }
    FeUi_Flush(FE_ID, 1);
    if (done > .02f && done < .5f)
    {
        float k = FeUi_OutCubic(done / .5f);

        mm = At(0, FE_ER_SLOT_Y, 26, at);
        FeUi_Ring(at[0], at[1], (14 + 110 * k) * mm, 9 * (1 - k) * mm, FE_HEX(0xffffff, .9f));
        FeUi_Flush(FE_ID, 1);
    }
    for (int i = 0; i < 22 && done > .3f; i++)
    {
        float age = (done - .3f - .012f * i) / 1.1f, a = i * 2.39996f, k, r;

        if (age <= 0 || age >= 1)
            continue;
        k = FeUi_OutCubic(age), r = 36 + (34 + 46 * fmodf(i * .618f, 1)) * k;
        mm = At(scene->card.at[0], scene->card.at[1], scene->card.at[2], at);
        FeUi_Star(at[0] + cosf(a) * r * 1.25f * mm, at[1] + (sinf(a) * r + 22 * age * age) * mm, (3.4f + 2 * fmodf(i * .37f, 1)) * mm * (1 - age),
                  a + t * 3, i % 3 == 0 ? FE_WHITE : i % 3 == 1 ? FE_YELLOW : FE_HEX(0x5fb0ff, 1));
    }
    FeUi_Flush(FE_ID, 1);
}

/* Stars from the cartridge, as a cheat goes on. */
static void DrawCheatOn(void)
{
    float at[2], mm, t = S.code > 0 ? (S.frame - S.code) / 60.0f - T_CODE : -1;

    if (t <= 0 || t > 1.1f)
        return;
    mm = At(0, 70, 14, at);
    if (t < .5f)
        FeUi_Ring(at[0], at[1], (20 + 70 * FeUi_OutCubic(t / .5f)) * mm, 8 * (1 - t / .5f) * mm, FE_HEX(0xffffff, .9f));
    for (int i = 0; i < 18; i++)
    {
        float age = (t - .010f * i) / .9f, a = i * 2.39996f, r;

        if (age <= 0 || age >= 1)
            continue;
        r = 34 + (30 + 40 * fmodf(i * .618f, 1)) * FeUi_OutCubic(age);
        FeUi_Star(at[0] + cosf(a) * r * 1.3f * mm, at[1] + (sinf(a) * r * .8f + 20 * age * age) * mm, (3.4f + 2 * fmodf(i * .37f, 1)) * mm * (1 - age),
                  a + t * 3, i % 3 == 0 ? FE_WHITE : i % 3 == 1 ? FE_YELLOW : FE_HEX(0x43d884, 1));
    }
    FeUi_Flush(FE_ID, 1);
}

/* ---------- the menu ---------- */

/* The two pages' names, the one shown lit; their middle. */
static void Tabs(float x, float y, float alpha)
{
    const char *names[PAGES] = {FeText(TX_EREADER_TITLE), FeText(TX_EREADER_CHEATS)};
    const float font = gFeUi.land ? 32 : 36, high = gFeUi.land ? 66 : 74;
    float widths[PAGES], total = 16;

    for (int i = 0; i < PAGES; i++)
        widths[i] = FeUi_TextWidth(names[i], font, FE_FONT_BLACK) + 56, total += widths[i];
    FeUi_Shadow(FeUi_T(x, y + 8), total, high + 16, (high + 16) / 2, 24, FE_HEX(0x000000, .25f * alpha));
    FeUi_Box(FeUi_T(x, y), total, high + 16, (high + 16) / 2, FE_NAVY, FE_NAVY, FE_WHITE, 5, alpha);
    FeUi_Glyph(FE_BTN_L, x - total / 2 - 44, y, 44, alpha), FeUi_Glyph(FE_BTN_R, x + total / 2 + 44, y, 44, alpha);
    x -= total / 2 - 8;
    for (int i = 0; i < PAGES; i++)
    {
        const bool on = i == S.next;

        if (on)
            FeUi_Box(FeUi_T(x + widths[i] / 2, y), widths[i], high, high / 2, FE_WHITE, FE_WHITE, FE_WHITE, 0, alpha);
        FeUi_Text(names[i], FE_ID, x + widths[i] / 2, y, font, FE_FONT_BLACK, on ? FE_NAVY : FE_WHITE, .5f, alpha);
        if (S.mode == MENU)
            FeUi_Hit(FE_HIT_TAB, i, x + widths[i] / 2, y, widths[i], high + 24);
        x += widths[i];
    }
}

/* One of the row's cards, w wide, its middle at x, y. */
static void Tile(int card, float x, float y, float w, bool on, float alpha)
{
    const float h = w * FE_ER_CARD_H / FE_ER_CARD_W, edge = on ? 7 : 0;
    NxGfxTexture *front = S.page == READER && card < S.fronts ? FeEreaderCards_Front(card) : NULL;

    FeUi_Shadow(FeUi_T(x, y + 8), w, h, 18, on ? 26 : 16, FE_HEX(0x0a1430, (on ? .4f : .22f) * alpha));
    if (on)
        FeUi_Box(FeUi_T(x, y), w + 2 * edge, h + 2 * edge, 22, FE_BLUE_TOP, FE_BLUE_BOTTOM, FE_WHITE, 0, alpha);
    if (S.page == CHEATS)
    {
        FeCheats_Tile(card, x, y, w, h, alpha);
        return;
    }
    FeUi_Box(FeUi_T(x, y), w, h, w * .045f, FE_HEX(0xf6f7f5, 1), FE_HEX(0xf6f7f5, 1), FE_WHITE, 0, alpha);
    if (front != NULL)
    {
        /* (Inside the rounded paper; its first row is the bottom one.) */
        const float in = w * .014f;
        FeTint tint = FE_TINT_NONE;

        tint.alpha = alpha;
        FeDraw_Sprite(front, FeUi_TRS(x, y, 0, 1, -1).m, in - w / 2, in - h / 2, w - 2 * in, h - 2 * in, tint);
    }
}

/* The mark of one that is on, on its corner. */
static void Mark(float x, float y, float w, float alpha)
{
    const float k = w / 262, r = 27;

    FeUi_Disc(0, 0, r + 5, FE_WHITE), FeUi_Disc(0, 0, r, FE_GREEN);
    FeUi_Line(-12, 1, -4, 10, 7, FE_WHITE), FeUi_Line(-5, 10, 13, -9, 7, FE_WHITE);
    FeUi_Flush(FeUi_TRS(x + w / 2 - 8 * k, y - w * FE_ER_CARD_H / FE_ER_CARD_W / 2 + 8 * k, 0, k, k), alpha);
}

static void Row(const Layout *l, float alpha)
{
    const float step = l->cardW + l->gap, more = l->cardW * (l->chosen - 1);
    float dt = 1 / 60.0f;

    if (gNxSettings.reduceMotion && !sTouch.down)
        S.row = S.card, S.rowV = 0;
    else if (!(sTouch.down && sTouch.moved))
        S.rowV += ((S.card - S.row) * 220 - S.rowV * 26) * dt, S.row += S.rowV * dt;
    /* (The chosen one last, over its neighbours.) */
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < Count(); i++)
        {
            float d = i - S.row, k = FeUi_Clamp01(1 - fabsf(d));
            float x = l->x + d * step + (d > 0 ? 1 : -1) * fminf(fabsf(d), 1) * more / 2;

            if ((i == S.card) != (pass == 1) || x + l->cardW < 0 || x - l->cardW > gFeUi.w)
                continue;
            if (i == S.card && S.mode != MENU)
                continue; /* (it is the one in the air) */
            Tile(i, x, l->rowY, l->cardW + more * k, i == S.card, alpha);
            if (IsOn(i))
                Mark(x, l->rowY, l->cardW + more * k, alpha);
            if (S.mode == MENU && S.turn == 0)
                FeUi_Hit(FE_HIT_ROW, i, x, l->rowY, step, l->cardW);
        }
}

static void Details(const Layout *l, float alpha)
{
    const float size = gFeUi.land ? 29 : 34, w = l->panelW - 80;
    const char *help = Help(S.card);
    char line[256];
    const char *rest = help;
    int lines = 0;
    float y;

    while (rest != NULL && *rest && lines < (gFeUi.land ? 2 : 3))
        rest = FeUi_BreakLine(rest, w, size, FE_FONT_BOLD, line, sizeof(line)), lines++;
    y = l->panelY - (size * 1.65f + (lines - 1) * size * 1.35f) / 2;

    FeUi_Shadow(FeUi_T(l->x, l->panelY + 10), l->panelW, l->panelH, 30, 26, FE_HEX(0x000000, .25f * alpha));
    FeUi_Box(FeUi_T(l->x, l->panelY), l->panelW, l->panelH, 30, FE_HEX(0x0e1838, .94f), FE_HEX(0x0e1838, .94f), FE_HEX(0x2a3350, 1), 3, alpha);
    FeUi_TextFit(Name(S.card), FE_ID, l->x, y, size * 1.3f, FE_FONT_BLACK, FE_WHITE, .5f, alpha, w);
    y += size * 1.65f;
    for (int i = 0; i < lines; i++, y += size * 1.35f)
    {
        help = FeUi_BreakLine(help, w, size, FE_FONT_BOLD, line, sizeof(line));
        FeUi_TextFit(line, FE_ID, l->x, y, size, FE_FONT_BOLD, FE_HEX(0xc9d6f2, 1), .5f, alpha, w);
    }
}

/* What a card that is on is for, on a green tag, or what cheats cost, on a red one; its middle. */
static void Tag(float x, float y, float alpha)
{
    const char *text = FeText(S.page == CHEATS ? TX_EREADER_NO_SCORE : TX_EREADER_READY);
    const FeCol c = S.page == CHEATS ? FE_RED : FE_GREEN;
    float size = gFeUi.land ? 26 : 31, h = size * 1.75f, most = gFeUi.w - 140, w = fminf(FeUi_TextWidth(text, size, FE_FONT_BLACK), most);

    FeUi_Box(FeUi_T(x, y), w + h * 1.3f, h, h / 2, c, c, FE_WHITE, 4, alpha);
    FeUi_TextFit(text, FE_ID, x, y, size, FE_FONT_BLACK, FE_WHITE, .5f, alpha, most);
}

static void DrawMenu(const Layout *l, float alpha)
{
    int buttons[4] = {FE_BTN_LEFTRIGHT, FE_BTN_B}, count = 2;
    const char *words[4] = {FeText(TX_HINT_CHOOSE), FeText(TX_HINT_BACK)};
    const float turned = 1 - Turned();

    if (alpha <= 0)
        return;
    if (AnyOn())
        buttons[count] = FE_BTN_X, words[count++] = FeText(S.page == CHEATS ? TX_EREADER_ALL_OFF : TX_EREADER_TURN_OFF);
    if (S.page == CHEATS)
        buttons[count] = FE_BTN_A, words[count++] = FeText(IsOn(S.card) ? TX_EREADER_TURN_OFF : TX_EREADER_TURN_ON);
    else if (S.card != NxEreader_Card())
        buttons[count] = FE_BTN_A, words[count++] = FeText(TX_EREADER_SWIPE);
    /* (On its side the machine has the middle.) */
    Tabs(gFeUi.land ? 330 : l->x, gFeUi.land ? 72 : 104, alpha);
    alpha *= turned;
    Details(l, alpha);
    if (S.page == CHEATS ? AnyOn() : IsOn(S.card))
        Tag(l->x, l->panelY - l->panelH / 2 - (gFeUi.land ? 16 : 0), alpha);
    Row(l, alpha);
    if (S.mode == MENU)
        FeUi_Prompts(buttons, words, count, alpha);
}

/* ---------- the screen ---------- */

static void Go(int mode)
{
    S.mode = mode;
    S.start = S.frame;
}

static void Select(int card)
{
    card = card < 0 ? 0 : card >= Count() ? Count() - 1 : card;
    if (card == S.card)
        return;
    S.card = card;
    NxFrontend_MenuSound(0);
}

static void ShowPage(void)
{
    int card = S.card;

    S.page = S.next, S.card = S.others, S.others = card;
    S.row = S.card, S.rowV = 0, S.code = 0;
}

static void Turn(int page)
{
    if (page == S.next || S.turn > 0 || S.mode != MENU)
        return;
    S.next = page;
    NxSfx_Play(NX_SFX_TAB);
    if (gNxSettings.reduceMotion)
        ShowPage();
    else
        S.turn = S.frame > 0 ? S.frame : 1;
}

static void Swipe(void)
{
    Go(SWIPE);
    S.sounds = 0, S.read = false;
    S.row = S.card, S.rowV = 0;
    if (gNxSettings.reduceMotion)
    {
        /* Read at once: only that is heard. */
        S.start -= (int)(T_REST * 60);
        S.sounds = 7;
    }
    else
        NxFrontend_MenuSound(1);
}

static void Return(void)
{
    S.from = S.scene;
    if (gNxSettings.reduceMotion)
        Go(MENU);
    else
        Go(BACK);
    NxFrontend_MenuSound(2);
}

static void Wipe(int part)
{
    sWipe.part = part, sWipe.frame = 0;
    if (part != WIPE_NONE)
        NxSfx_Play(part == WIPE_OVER_TITLE || part == WIPE_OVER_THIS ? NX_SFX_WIPE_IN : NX_SFX_WIPE_OUT);
}

/* The wipe of this frame: how far it is, and whether it closes. */
static bool WipeStep(float *k, bool *closing)
{
    if (sWipe.part == WIPE_NONE)
        return false;
    sWipe.frame++;
    *closing = sWipe.part == WIPE_OVER_TITLE || sWipe.part == WIPE_OVER_THIS;
    *k = FeUi_Clamp01(*closing ? sWipe.frame * 1.15f / WIPE_CLOSES : (float)sWipe.frame / WIPE_OPENS);
    return true;
}

bool FeEreader_TitleWipe(float *k, bool *closing)
{
    if (sWipe.part != WIPE_OVER_TITLE && sWipe.part != WIPE_ONTO_TITLE)
        return false;
    if (sWipe.part == WIPE_ONTO_TITLE && sWipe.frame >= WIPE_OPENS)
        Wipe(WIPE_NONE);
    return WipeStep(k, closing);
}

void FeEreader_Open(void)
{
    if (S.open)
        return;
    memset(&S, 0, sizeof(S));
    memset(&sTouch, 0, sizeof(sTouch));
    S.open = true;
    sWipe.back = false;
    if (gNxSettings.reduceMotion)
    {
        Wipe(WIPE_NONE);
        NxSfx_Play(NX_SFX_WIPE_OUT);
    }
    else
        Wipe(WIPE_OVER_TITLE);
}

bool FeEreader_IsOpen(void)
{
    return S.open;
}

bool FeEreader_Shows(void)
{
    return S.open && sWipe.part != WIPE_OVER_TITLE;
}

static void Close(void)
{
    NxFrontend_MenuSound(2);
    if (!gNxSettings.reduceMotion)
    {
        Wipe(WIPE_OVER_THIS);
        return;
    }
    S.open = false;
    FeEreader_Shutdown();
}

/* The keys wait for the wipe, but for a B as it comes in. */
static void UpdateWipe(uint16_t pressed)
{
    if (sWipe.part != WIPE_OVER_THIS && (pressed & KEY_B))
        sWipe.back = true;
    if (sWipe.part == WIPE_OVER_TITLE && sWipe.frame >= WIPE_CLOSES)
        Wipe(WIPE_ONTO_THIS);
    else if (sWipe.part == WIPE_ONTO_THIS && sWipe.frame >= WIPE_OPENS)
    {
        Wipe(WIPE_NONE);
        if (sWipe.back)
            Close();
    }
    else if (sWipe.part == WIPE_OVER_THIS && sWipe.frame >= WIPE_CLOSES)
    {
        S.open = false;
        FeEreader_Shutdown();
        Wipe(WIPE_ONTO_TITLE);
    }
}

/* The card that is on goes off, whichever is chosen: the row goes to it, for
 * it to be seen. Of the cheats, all of them. */
static void TurnOff(void)
{
    if (S.page == CHEATS)
    {
        if (!FeCheats_AnyOn())
            return;
        FeCheats_AllOff();
        S.code = 0;
        NxSfx_Play(NX_SFX_TOGGLE_OFF);
        return;
    }
    if (NxEreader_Card() < 0)
        return;
    S.card = NxEreader_Card();
    NxEreader_Insert(-1);
    NxFrontend_MenuSound(2);
}

/* A on the chosen card: it is swiped, or turned off if it is the one that is on. */
static void Press(void)
{
    if (S.page == CHEATS)
    {
        bool on = !FeCheats_IsOn(S.card);

        FeCheats_Set(S.card, on);
        S.code = on && !gNxSettings.reduceMotion ? S.frame : 0, S.coded = S.card;
        NxSfx_Play(on ? NX_SFX_TOGGLE_ON : NX_SFX_TOGGLE_OFF);
    }
    else if (S.card == NxEreader_Card())
        TurnOff();
    else
        Swipe();
}

/* The card has been read and is held up. */
static bool Shown(void)
{
    return S.mode == SWIPE && S.frame - S.start >= (int)(T_REST * 60);
}

/* And from there on: the Bonus Stage card opens its menu. */
static void Done(void)
{
    if (S.card != FE_ER_BONUS_STAGE)
    {
        Return();
        return;
    }
    NxFrontend_MenuSound(1);
    S.leave = S.frame;
}

bool FeEreader_Update(uint16_t pressed, uint16_t held)
{
    uint16_t keys = pressed;
    float t = (S.frame - S.start) / 60.0f;

    if (!S.open)
        return false;
    if (sWipe.part != WIPE_NONE)
    {
        UpdateWipe(pressed);
        return S.open;
    }
    S.repeat = held & (KEY_LEFT | KEY_RIGHT) ? S.repeat + 1 : 0;
    if (S.repeat > 18 && S.repeat % 5 == 0)
        keys |= held & (KEY_LEFT | KEY_RIGHT);
    if (S.mode == MENU && S.turn > 0)
    {
        if (pressed & KEY_B)
            Close();
    }
    else if (S.mode == MENU)
    {
        if (pressed & (KEY_L | KEY_ZL))
            Turn(READER);
        else if (pressed & (KEY_R | KEY_ZR))
            Turn(CHEATS);
        else if (keys & KEY_LEFT)
            Select(S.card - 1);
        else if (keys & KEY_RIGHT)
            Select(S.card + 1);
        if (pressed & KEY_B)
            Close();
        else if (pressed & (KEY_A | KEY_START))
            Press();
        else if (pressed & KEY_X)
            TurnOff();
    }
    else if (S.mode == SWIPE)
    {
        if (!S.read && t >= T_GOOD)
        {
            S.read = true;
            NxEreader_Insert(S.card);
        }
        if (S.leave > 0)
        {
            if (S.frame - S.leave < (int)(T_LEAVE * 60))
                return true;
            S.open = false;
            FeEreader_Shutdown();
            NxEreader_PlayBonus();
        }
        else if (pressed & KEY_B)
            Return();
        else if (Shown() && (pressed & (KEY_A | KEY_START)))
            Done();
    }
    return S.open;
}

static void Sounds(float t)
{
    static const struct
    {
        float t;
        int sound;
    } kSounds[] = {{T_FLY, NX_SFX_WIPE_IN}, {T_IN - .03f, NX_SFX_TAB}, {T_SLIDE + .1f, NX_SFX_HOLD}, {T_GOOD, NX_SFX_TOGGLE_ON}};

    for (unsigned i = 0; i < sizeof(kSounds) / sizeof(kSounds[0]); i++)
        if (t >= kSounds[i].t && !(S.sounds & 1u << i))
        {
            S.sounds |= 1u << i;
            NxSfx_Play(kSounds[i].sound);
        }
}

void FeEreader_Draw(NxGfxTexture *out, int width, int height)
{
    static const int buttons[] = {FE_BTN_B, FE_BTN_A};
    const char *words[] = {FeText(TX_HINT_BACK), FeText(TX_EREADER_PLAY)};
    float unit = fminf((float)width, (float)height) / 1080.0f, t, clock, h, menu, leave = 0, wipe;
    bool closing;
    FeErScene scene = {0};
    Layout l;

    if (!S.open)
        return;
    if (S.mode == BACK && S.frame - S.start >= (int)(T_BACK * 60))
        Go(MENU);
    if (S.turn > 0)
    {
        const float k = (S.frame - S.turn) / 60.0f / T_TURN;

        if (k >= .5f && S.page != S.next)
            ShowPage();
        if (k >= 1)
            S.turn = 0;
    }
    clock = S.frame / 60.0f, t = (S.frame - S.start) / 60.0f;
    S.frame++;
    if (S.leave > 0)
        leave = FeUi_Clamp01((S.frame - S.leave) / 60.0f / (T_LEAVE - .08f));
    S.unit = unit, S.width = width, S.height = height;
    /* The row's pictures, one a frame; then the chosen card's, both sides. */
    if (S.fronts < FE_ER_CARDS)
        FeEreaderCards_Front(S.fronts++);
    if (S.mode != MENU)
        scene.face = FeEreaderCards_Picture(S.card);
    if (S.mode == SWIPE)
        Sounds(t);

    /* (The frame's sizes first: where the row is says where the card is.) */
    h = FeUi_SafeHeight(height, unit);
    FeUi_BeginFrame(width / unit, h, unit, clock, 1);
    l = Lay();
    S.away = FeEreaderModel_Distance(1000, 100, 1) / FeEreaderModel_Distance(width, height, 1);
    if (S.mode == MENU)
        MenuPose(&l, clock, &scene);
    else if (S.mode == SWIPE)
        Pose(&l, clock, t, &scene);
    else
        BackPose(&l, clock, t, &scene);
    S.scene = scene;
    if (S.page == CHEATS)
        DrawCheatScreen(gNxSettings.reduceMotion ? 0 : clock);
    else
        DrawScreen(S.mode == SWIPE ? t : 0, gNxSettings.reduceMotion ? .7f : clock);
    if (S.page == READER)
        DrawFoldingScreen(S.mode == SWIPE ? t : 0, clock);
    scene.screen = sScreen, scene.foldingScreen = sFoldingScreen;
    if (sScreen != NULL && (sFoldingScreen != NULL || S.page == CHEATS))
        FeEreaderModel_Draw(width, height, &scene);

    h = FeUi_SafeHeight(height, unit);
    FeDraw_BeginOn(out, width, height, width / unit, h);
    FeUi_BeginFrame(width / unit, h, unit, clock, 1);
    FeUi_MenuBackground(.5f);
    menu = S.mode == MENU ? 1 : S.mode == SWIPE ? 1 - FeUi_Tw(t, 0, .25f) : FeUi_Tw(t, T_BACK * .4f, T_BACK * .6f);
    if (gNxSettings.reduceMotion)
        menu = S.mode == MENU;
    else
        menu *= FeUi_Tw(clock, 0, .3f);
    if (sScreen != NULL && FeEreaderModel_Picture() != NULL)
    {
        float swipe = S.mode == SWIPE ? t : 0;

        /* The machine behind the menu's words, the card in the air over them.
         * (The picture's first row is the bottom one.) */
        DrawBehind(swipe, &scene);
        if (S.mode != MENU)
            DrawMenu(&l, menu);
        FeDraw_Sprite(FeEreaderModel_Picture(), FeUi_TRS(0, l.top + l.all, 0, 1, -1).m, 0, 0, gFeUi.w, l.all, FE_TINT_NONE);
        if (!gNxSettings.reduceMotion)
            DrawFront(swipe, &scene), DrawCheatOn();
    }
    if (S.mode == MENU)
        DrawMenu(&l, menu);
    else if (S.mode == SWIPE)
    {
        const bool play = S.card == FE_ER_BONUS_STAGE && t >= T_REST;

        FeUi_Prompts(buttons, words, play ? 2 : 1, FeUi_Tw(t, .25f, .3f));
        if (S.card == NxEreader_Card())
            Tag(gFeUi.w / 2, gFeUi.h - (gFeUi.land ? 86 : 200), FeUi_Tw(t, T_GOOD + .2f, .25f));
        FeUi_Rect(0, l.top, gFeUi.w, l.all, FE_HEX(0xffffff, leave));
        FeUi_Flush(FE_ID, 1);
    }
    if (WipeStep(&wipe, &closing))
        FeMenu_DrawWipe(gFeUi.w, gFeUi.h, wipe, closing);
    FeDraw_End(out);
}

/* ---------- touch ---------- */

void FeEreader_Touch(int phase, float px, float py)
{
    float x = px / S.unit;
    FeMenuHit hit;

    if (!S.open || S.unit <= 0 || S.leave > 0 || S.turn > 0 || sWipe.part != WIPE_NONE)
        return;
    if (phase == 0)
    {
        sTouch.down = true, sTouch.moved = false;
        sTouch.startX = x, sTouch.startRow = S.row;
        return;
    }
    if (!sTouch.down)
        return;
    if (phase == 1)
    {
        if (S.mode != MENU)
            return;
        if (fabsf(x - sTouch.startX) > 24)
            sTouch.moved = true;
        if (sTouch.moved)
        {
            /* The row follows the finger; the card nearest the middle is chosen. */
            Layout l = Lay();
            float row = sTouch.startRow - (x - sTouch.startX) / (l.cardW + l.gap);

            S.row = fminf(fmaxf(row, -.4f), Count() - .6f), S.rowV = 0;
            Select((int)lroundf(S.row));
        }
        return;
    }
    sTouch.down = false;
    if (sTouch.moved)
        return;
    hit = FeUi_HitTest(px, py);
    if (hit.kind == FE_HIT_BUTTON && hit.index == FE_BTN_B)
    {
        if (S.mode == MENU)
            Close();
        else if (S.mode == SWIPE)
            Return();
    }
    else if (Shown())
        Done(); /* a tap anywhere */
    else if (S.mode != MENU)
        return;
    else if (hit.kind == FE_HIT_BUTTON && hit.index == FE_BTN_A)
        Press();
    else if (hit.kind == FE_HIT_BUTTON && hit.index == FE_BTN_X)
        TurnOff();
    else if (hit.kind == FE_HIT_TAB)
        Turn(hit.index);
    else if (hit.kind == FE_HIT_ROW)
    {
        /* A card picks it; the chosen one again: as A. */
        if (hit.index == S.card)
            Press();
        else
            Select(hit.index);
    }
}

void FeEreader_Shutdown(void)
{
    NxGfx_DestroyTexture(&sScreen);
    NxGfx_DestroyTexture(&sFoldingScreen);
    FeEreaderCards_Shutdown();
    FeEreaderModel_Shutdown();
}
