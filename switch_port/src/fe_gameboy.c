/* A game on the Game Boy tables, on the screen: see fe_gameboy.h. */
#include <string.h>

#include "../tools/gb_board/gb_board.h"
#include "fe_draw.h"
#include "fe_gameboy.h"
#include "nx_gameboy.h"
#include "nx_gfx.h"
#include "nx_platform.h"
#include "nx_classic_look.h"
#include "nx_settings.h"

enum
{
    KEY_A = 1 << 0,
    KEY_B = 1 << 1,
    KEY_START = 1 << 3,
    KEYS_SIDES = 0x30,
    KEYS_UP_DOWN = 0xC0,
    KEYS_CROSS = 0xF0,

    BAR = GB_BAR, /* the score's rows, under the table */
    TABLE_ROWS = GB_TABLE_H + BAR,

    FADE = 14, /* frames, in and out */

    /* The frame round the picture, as classic mode's (nx_classic.c). */
    BAND = 3,
};

/* What is around the picture, by table: at the top and at the foot. */
static const float kAround[NX_GB_TABLES][2][3] = {
    {{.46f, .10f, .12f}, {.17f, .03f, .06f}},
    {{.10f, .24f, .50f}, {.03f, .07f, .19f}},
};

static struct
{
    bool open, paused, leaving;
    bool resumed; /* this frame: the keys read for it are the pause's */
    int table;
    int fade;     /* FADE: all white */
    bool whole;   /* the picture is the table's, not the screen's */
    bool drawn;   /* there is a picture */
    uint64_t score;
    int balls;
} S;

static uint32_t sTable[TABLE_ROWS][GB_TABLE_W], sScreen[GB_SCREEN_H][GB_SCREEN_W];
static NxGfxTexture *sTableTex, *sScreenTex;

/* ARGB, as gb_board has them, to the texture's. */
static uint32_t Rgba(uint32_t c)
{
    return 0xFF000000u | (c & 0xFF) << 16 | (c & 0xFF00) | (c >> 16 & 0xFF);
}

/* The table, and over its foot what the game has in its window layer: the
 * score's bar, or a panel (the end of a ball) that rises over it. */
static void Compose(void)
{
    const GbBoard *b = NxGameBoy_Board();
    int rows = GB_SCREEN_H - b->panelY;
    const uint32_t (*panel)[GB_SCREEN_W] = rows <= BAR ? b->bar : b->screen + b->panelY; /* (a panel has its own sprites) */

    if (NxGameBoy_Blank())
    {
        memset(sTable, 0xFF, sizeof(sTable));
        S.whole = true;
        return;
    }
    S.whole = b->table;
    S.drawn = true;
    if (!b->table)
    {
        for (int y = 0; y < GB_SCREEN_H; y++)
            for (int x = 0; x < GB_SCREEN_W; x++)
                sScreen[y][x] = Rgba(b->screen[y][x]);
        return;
    }
    for (int y = 0; y < TABLE_ROWS; y++)
        for (int x = 0; x < GB_TABLE_W; x++)
            sTable[y][x] = y < GB_TABLE_H ? Rgba(b->picture[y][x]) : 0xFF000000u;
    for (int y = 0; y < rows; y++)
        for (int x = 0; x < GB_SCREEN_W; x++)
            sTable[TABLE_ROWS - rows + y][(GB_TABLE_W - GB_SCREEN_W) / 2 + x] = Rgba(panel[y][x]);
}

/* ── The game ───────────────────────────────────────────────────────────── */

void FeGameBoy_Open(int table, bool resume)
{
    memset(&S, 0, sizeof(S));
    S.open = true;
    S.table = table;
    S.fade = FADE;
    FeBoard_NewGame();
    /* (The Game Boy's frames are a little shorter than the port's: each is
     * shown for one of these, and its sound is as long.) */
    if (!NxGameBoy_Start(table, resume, NxPlatform_GameBoyRate()))
        S.leaving = true;
}

bool FeGameBoy_Active(void)
{
    return S.open;
}

void FeGameBoy_Close(void)
{
    NxGameBoy_Stop();
    NxPlatform_Rumble(false);
    S.open = S.paused = false;
}

bool FeGameBoy_OnTable(void)
{
    return S.open && !S.paused && !S.leaving && NxGameBoy_Phase() == NX_GB_PLAYING;
}

bool FeGameBoy_Paused(void)
{
    return S.open && S.paused;
}

uint16_t FeGameBoy_Asks(void)
{
    if (!S.open || S.paused || S.leaving || NxGameBoy_Phase() != NX_GB_ASKING)
        return 0;
    /* Letters go sideways, a list up and down. */
    return KEY_A | KEY_B | (NxGameBoy_CanPause() ? KEYS_UP_DOWN : KEYS_SIDES);
}

bool FeGameBoy_BoardState(FeBoardState *out)
{
    memset(out, 0, sizeof(*out));
    if (!S.paused)
        return false;
    out->field = S.table;
    out->paused = true;
    out->pause.score = S.score;
    out->pause.balls = S.balls;
    return true;
}

static void Pause(bool on)
{
    S.paused = on;
    S.score = NxGameBoy_Points();
    S.balls = NxGameBoy_BallsLeft();
    NxPlatform_Rumble(false);
}

/* What the pause's lines ask; START goes on, too. */
static void Paused(uint16_t pressed)
{
    int action = FeBoard_PauseAction();

    if (action == FE_PAUSE_CONTINUE || (action == FE_PAUSE_NONE && (pressed & KEY_START)))
    {
        /* (The press that chose it is not the table's, nor the answer to what the
         * pause was over: as in PauseKeys, nx_game_bridge.c.) */
        NxPlatform_MaskKeys(KEY_A | KEY_B);
        S.resumed = true;
        Pause(false);
    }
    else if (action == FE_PAUSE_SAVE_QUIT)
    {
        Pause(false);
        NxGameBoy_Save();
    }
    else if (action == FE_PAUSE_QUIT)
    {
        Pause(false);
        S.leaving = true;
        NxLog_Write(NX_LOG_INFO, "gameboy: left without saving");
    }
}

void FeGameBoy_Frame(unsigned table, uint16_t keys, uint16_t pressed)
{
    static int16_t sound[2048 * 2];
    NxGameBoyPhase before = NxGameBoy_Phase(), phase;

    if (!S.open)
        return;
    if (S.leaving)
    {
        NxPlatform_QueueGameBoy(NULL, 0);
        NxPlatform_Rumble(false);
        if (++S.fade > FADE)
            FeGameBoy_Close();
        return;
    }
    if (S.paused)
        Paused(pressed);
    else if ((pressed & KEY_START) && NxGameBoy_CanPause())
        Pause(true);
    if (S.paused || S.leaving)
    {
        NxPlatform_QueueGameBoy(NULL, 0);
        return;
    }
    if (S.resumed)
        table = keys = 0, S.resumed = false;
    phase = NxGameBoy_Frame(table, keys & (KEY_A | KEY_B | KEYS_CROSS));
    if (phase != before)
        NxLog_Write(NX_LOG_INFO, "gameboy: phase %d, score %llu", phase, (unsigned long long)NxGameBoy_Points());
    if (before == NX_GB_SAVING && (phase == NX_GB_PLAYING || (phase == NX_GB_ASKING && NxGameBoy_CanPause())))
    {
        /* It did not get to its own save: the pause is still there, for the player
         * to know, to try again or to leave. */
        NxLog_Write(NX_LOG_ERROR, "gameboy: the game could not be saved");
        Compose();
        Pause(true);
        NxPlatform_QueueGameBoy(NULL, 0);
        return;
    }
    NxPlatform_Rumble(NxGameBoy_Rumbles());
    if (phase == NX_GB_LOADING || phase == NX_GB_SAVING)
        NxPlatform_QueueGameBoy(NULL, 0);
    else
        NxPlatform_QueueGameBoy(sound, NxGameBoy_Audio(sound, 2048));
    if (phase == NX_GB_SAVED || phase == NX_GB_OVER || phase == NX_GB_FAILED)
        S.leaving = true;
    else if (phase == NX_GB_PLAYING || phase == NX_GB_ASKING)
    {
        Compose();
        if (S.fade > 0)
            S.fade--;
    }
}

/* ── The picture ────────────────────────────────────────────────────────── */

/* The largest whole scale; or the player's (the options' classic size). */
static int Scale(int width, int height, int columns, int rows)
{
    int wide = width / columns, high = height / rows, most = wide < high ? wide : high;

    most = most < 1 ? 1 : most;
    return gNxSettings.classicScale > 0 && gNxSettings.classicScale < most ? gNxSettings.classicScale : most;
}

static void Around(int width, int height)
{
    static const float kIdentity[6] = {1, 0, 0, 1, 0, 0};
    const float w = (float)width, h = (float)height;
    const float at[6][2] = {{0, 0}, {w, 0}, {w, h}, {0, 0}, {w, h}, {0, h}};
    FeVertex v[6];

    for (int i = 0; i < 6; i++)
    {
        const float *c = kAround[S.table][at[i][1] > 0];

        v[i] = (FeVertex){at[i][0], at[i][1], {(uint8_t)(c[0] * 255), (uint8_t)(c[1] * 255), (uint8_t)(c[2] * 255), 255}};
    }
    FeDraw_Tris(v, 6, kIdentity, 1);
}

void FeGameBoy_Draw(NxGfxTexture *out, int width, int height)
{
    int columns = S.whole ? GB_TABLE_W : GB_SCREEN_W, rows = S.whole ? TABLE_ROWS : GB_SCREEN_H, scale;
    float x, y, w, h, band;

    if (sTableTex == NULL)
        sTableTex = NxGfx_CreateTexture(GB_TABLE_W, TABLE_ROWS, NXG_RGBA8, 1, 0, NXG_SAMPLE_NEAREST, 0);
    if (sScreenTex == NULL)
        sScreenTex = NxGfx_CreateTexture(GB_SCREEN_W, GB_SCREEN_H, NXG_RGBA8, 1, 0, NXG_SAMPLE_NEAREST, 0);
    scale = Scale(width, height, columns, rows);
    w = (float)(columns * scale), h = (float)(rows * scale), band = (float)(BAND * scale);
    x = (float)((width - columns * scale) / 2), y = (float)((height - rows * scale) / 2);
    if (S.whole)
        NxGfx_Upload(sTableTex, 0, 0, 0, GB_TABLE_W, TABLE_ROWS, sTable, 0);
    else
        NxGfx_Upload(sScreenTex, 0, 0, 0, GB_SCREEN_W, GB_SCREEN_H, sScreen, 0);

    FeDraw_BeginOn(out, width, height, (float)width, (float)height);
    Around(width, height);
    if (S.drawn)
    {
        const NxClassicPicture picture = {.texture = S.whole ? sTableTex : sScreenTex, .textureWidth = columns,
                                          .textureHeight = rows, .uv = {0, 0, 1, 1}, .x = x, .y = y, .w = w, .h = h, .scale = scale};
        const float centre[6] = {1, 0, 0, 1, x + w / 2, y + h / 2}, shade[4] = {0, 0, 0, .5f};
        const float *c = kAround[S.table][1];
        FeBox box = {.radius = band};

        for (int i = 0; i < 3; i++)
            box.top[i] = box.bottom[i] = c[i] * .6f;
        box.top[3] = box.bottom[3] = 1;
        NxClassicLook_Back(&picture, out, width, height);
        FeDraw_BoxShadow(centre, w + 2 * band, h + 2 * band, band, 10.0f * scale, shade);
        FeDraw_Box(centre, w + 2 * band, h + 2 * band, &box, 1);
        NxClassicLook_Picture(&picture, width, height);
    }
    if (S.fade > 0)
        FeDraw_Fill(1, 1, 1, S.fade >= FADE ? 1 : (float)S.fade / FADE);
    FeDraw_End(out);
}

void FeGameBoy_Shutdown(void)
{
    FeGameBoy_Close();
    NxGfx_DestroyTexture(&sTableTex);
    NxGfx_DestroyTexture(&sScreenTex);
}
