/* Adding the Game Boy tables: see fe_addgb.h. */
#include <stdio.h>
#include <string.h>

#include <SDL.h>

#include "fe_addgb.h"
#include "fe_dex_model.h"
#include "fe_models.h"
#include "fe_options.h"
#include "fe_rom.h"
#include "fe_step.h"
#include "nx_gameboy.h"
#include "nx_models_get.h"
#include "nx_platform.h"
#include "nx_sfx.h"

typedef enum
{
    CLOSED,
    STATE, /* what there is */
    ROM,
    MODELS,
} Screen;

static struct
{
    Screen screen;
    bool options; /* it began with STATE, and goes back there */
    bool models;  /* they are here: looked at as they may change, not at every frame */
    unsigned frames;
} S;

static bool Named(void)
{
    return NxModelsGet_Named(NX_PACK_GAMEBOY);
}

bool FeAddGb_HasModelsToGet(void)
{
    return Named();
}

static void ShowState(void)
{
    S.screen = STATE;
    S.models = Named() && NxModelsGet_Ready(NX_PACK_GAMEBOY);
#ifdef ROM_IMPORT
    if (Named() && !S.models)
        NxModelsGet_Start(NX_PACK_GAMEBOY, false); /* a file copied there by hand */
#endif
}

static void LeaveState(void)
{
#ifdef ROM_IMPORT
    NxModelsGet_Stop(NX_PACK_GAMEBOY);
#endif
}

static void AskRom(void)
{
    S.screen = ROM;
    FeRom_OpenGameBoy(false, NxPlatform_FirstFolder());
}

#ifdef ROM_IMPORT
static void AskModels(FeModelsStart start)
{
    S.screen = MODELS;
    FeDexModel_LetGo(); /* (a file in use cannot be replaced everywhere) */
    FeModels_Open(start, 1u << NX_PACK_GAMEBOY);
}
#endif

void FeAddGb_Open(FeAddGbStart start)
{
    if (S.screen != CLOSED)
        return;
    memset(&S, 0, sizeof(S));
    S.options = start == FE_ADDGB_OPTIONS;
    if (S.options)
    {
        NxSfx_Play(NX_SFX_WIPE_OUT);
        ShowState();
    }
#ifdef ROM_IMPORT
    else if (start == FE_ADDGB_MODELS)
        AskModels(FE_MODELS_ASK);
#endif
    else
        AskRom();
}

bool FeAddGb_IsOpen(void)
{
    return S.screen != CLOSED;
}

bool FeAddGb_Active(void)
{
    return S.screen == STATE;
}

void FeAddGb_Close(void)
{
    if (S.screen == ROM)
        FeRom_Close();
#ifdef ROM_IMPORT
    else if (S.screen == MODELS)
        FeModels_Close();
#endif
    else if (S.screen == STATE)
        LeaveState();
    S.screen = CLOSED;
}

/* One of the other screens is over. */
static void Back(void)
{
    if (S.options)
        ShowState();
    else
        S.screen = CLOSED;
}

#ifdef ROM_IMPORT
static NxGetStatus Models(void)
{
    return NxModelsGet_Status(NX_PACK_GAMEBOY);
}

static bool Checking(void)
{
    return Named() && !S.models && Models().state == NX_GET_CHECKING;
}
#else
static bool Checking(void)
{
    return false;
}
#endif

static bool Whole(void)
{
    return NxGameBoy_Have() && (!Named() || S.models);
}

static void UpdateState(uint16_t pressed)
{
    const bool a = (pressed & (FE_STEP_A | FE_STEP_START)) != 0;

#ifdef ROM_IMPORT
    if (Named() && !S.models && Models().state == NX_GET_READY)
    {
        LeaveState();
        S.models = NxModelsGet_Ready(NX_PACK_GAMEBOY);
    }
#endif
    if ((pressed & FE_STEP_B) != 0 || (a && Whole()))
    {
        NxFrontend_MenuSound(2);
        FeAddGb_Close();
    }
    else if (a && !Checking())
    {
        NxFrontend_MenuSound(1);
        LeaveState();
        if (!NxGameBoy_Have())
            AskRom();
#ifdef ROM_IMPORT
        else
            AskModels(FE_MODELS_GO);
#endif
    }
}

bool FeAddGb_Update(uint16_t pressed)
{
    FeStepResult result;

    if (S.screen != ROM && NxPlatform_Headless()) /* what it waits for takes time, not frames */
        SDL_Delay(15);
    switch (S.screen)
    {
    case STATE:
        UpdateState(pressed);
        break;
    case ROM:
        result = FeRom_Update(pressed);
        if (result == FE_STEP_GOING)
            break;
#ifdef ROM_IMPORT
        if (result == FE_STEP_DONE && Named() && !NxModelsGet_Ready(NX_PACK_GAMEBOY))
        {
            AskModels(FE_MODELS_ASK);
            break;
        }
#endif
        Back();
        break;
#ifdef ROM_IMPORT
    case MODELS:
        if (FeModels_Update(pressed) != FE_STEP_GOING)
        {
            NxModelsGet_Ready(NX_PACK_GAMEBOY); /* (in use from now on) */
            Back();
        }
        break;
#endif
    default:
        break;
    }
    return S.screen != CLOSED;
}

/* ── Drawing ──────────────────────────────────────────────────────────── */

/* A thing there has to be, and how it is. */
static void Line(const FeStepCard *c, float y, const char *name, const char *how, bool here)
{
    const float w = c->cw - (gFeUi.land ? 260 : 120), h = gFeUi.land ? 84 : 100, left = c->cx - w / 2, x = left + 52;
    const float size = 32, named = FeUi_TextWidth(name, size, FE_FONT_BLACK);

    FeUi_Box(FeUi_T(c->cx, y), w, h, h / 2, FE_WHITE, FE_WHITE, FE_HEX(0xd5dff0, 1), 3, 1);
    FeUi_Disc(x, y, 24, here ? FE_GREEN : FE_HEX(0xdde5f2, 1));
    if (here)
    {
        FeUi_Line(x - 11, y, x - 4, y + 8, 5.5f, FE_WHITE);
        FeUi_Line(x - 4, y + 8, x + 12, y - 9, 5.5f, FE_WHITE);
    }
    else
    {
        FeUi_Line(x, y - 10, x, y + 7, 5, FE_STEP_PALE);
        FeUi_Line(x - 8, y, x, y + 9, 5, FE_STEP_PALE);
        FeUi_Line(x + 8, y, x, y + 9, 5, FE_STEP_PALE);
    }
    FeUi_Flush(FE_ID, 1);
    FeUi_Text(name, FE_ID, x + 46, y, size, FE_FONT_BLACK, FE_NAVY, 0, 1);
    FeUi_TextFit(how, FE_ID, left + w - 42, y, 30, FE_FONT_BOLD, here ? FE_GREEN : FE_STEP_GREY, 1, 1,
                 w - 98 - 42 - named - 30);
}

static void Draw(void)
{
    const bool rom = NxGameBoy_Have(), whole = Whole();
    const bool onCard = FeUi_ByTouch(); /* (both answers) */
    FeStepCard c = FeStep_Card(FeText(TX_GAMEBOY_BADGE), 0, "", 780, onCard ? 1150 : 1000, onCard ? 40 : 0);
    float y = FeStep_Head(&c, whole ? FE_HEAD_DONE : FE_HEAD_GAME, 0, 0), step = gFeUi.land ? 98 : 116;
    char word[96];

    snprintf(word, sizeof(word), "%s", FeText(TX_GAMEBOY_ADD));
    FeStep_Line(FeText(whole ? TX_GAMEBOY_DONE_TITLE : rom ? TX_GAMEBOY_LEFT_TITLE : TX_GAMEBOY_NONE_TITLE), c.cx, y, 50,
                FE_FONT_BLACK, FE_NAVY, c.cw - 100);
    FeUi_Lines(FeText(whole ? TX_GAMEBOY_DONE_WHY : rom ? TX_GAMEBOY_LEFT_WHY : TX_GAMEBOY_NONE_WHY), c.cx,
               y + (gFeUi.land ? 58 : 72), c.cw - 160, 32, FE_STEP_GREY, gFeUi.land ? 1 : 3, 1);
    y += gFeUi.land ? 146 : 220;
    Line(&c, y, FeText(TX_GAMEBOY_ROM_ROW), FeText(rom ? TX_GAMEBOY_ROM_HERE : TX_GAMEBOY_ROM_NONE), rom);
#ifdef ROM_IMPORT
    if (Named())
    {
        NxGetStatus status = Models();
        char how[96], left[24], total[24];

        FeStep_Megabytes(total, status.total), FeStep_Megabytes(left, status.total - status.have);
        if (S.models)
            snprintf(how, sizeof(how), "%s", FeText(TX_GAMEBOY_MODELS_HERE));
        else if (Checking())
            snprintf(how, sizeof(how), "%s", FeText(TX_MODELS_CHECKING));
        else if (status.have > 0)
            FeTextf(TX_GAMEBOY_MODELS_PART, how, sizeof(how), left, total);
        else
            FeTextf(TX_GAMEBOY_MODELS_NONE, how, sizeof(how), total);
        Line(&c, y + step, FeText(TX_GAMEBOY_MODELS_ROW), how, S.models);
        if (rom)
            FeTextf(TX_GAMEBOY_MODELS_GET, word, sizeof(word), left);
    }
#else
    (void)step;
#endif
    if (onCard)
    {
        FeStep_Answers(&c, whole ? NULL : word, FeText(TX_HINT_BACK));
        return;
    }
    if (!whole)
        FeStep_Button(word, c.cx, c.bottom - (gFeUi.land ? 84 : 130), c.cw - 80);
    {
        const int buttons[] = {FE_BTN_B};
        const char *words[] = {FeText(TX_HINT_BACK)};

        FeUi_Prompts(buttons, words, 1, 1);
    }
}

void FeAddGb_Draw(NxGfxTexture *out, int width, int height)
{
    FeStep_Frame(out, width, height, S.frames++, Draw);
}
