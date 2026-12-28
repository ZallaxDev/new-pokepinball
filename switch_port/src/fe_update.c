/* The updates' screen: see fe_update.h. */
#include <stdio.h>
#include <string.h>

#include "fe_options.h"
#include "fe_step.h"
#include "fe_update.h"
#include "nx_product.h"
#include "nx_settings.h"
#include "nx_sfx.h"
#include "nx_update.h"

static struct
{
    bool open;
    bool wentBack; /* it opened to say that the last update did not take */
    bool noPage;   /* the page could not be opened */
    unsigned frames;
    unsigned asked; /* frames with Android's question out */
    float shown, ball; /* the bar and the pokeball's turn, as in fe_models.c */
} S;

static void Open(void)
{
    memset(&S, 0, sizeof(S));
    S.open = true;
    NxSfx_Play(NX_SFX_WIPE_OUT);
}

void FeUpdate_Open(void)
{
    if (S.open)
        return;
    Open();
    NxUpdate_Look();
}

bool FeUpdate_Offer(void)
{
    static bool told;
    NxUpdateStatus status = NxUpdate_Status();

    if (S.open || FeNews_Offer())
        return true;
    if (!told && NxUpdate_WentBack())
    {
        told = true;
        Open();
        S.wentBack = true;
        return true;
    }
    if (status.state != NX_UPDATE_FOUND || status.code == gNxSettings.updateAsked)
        return false;
    Open();
    return true;
}

bool FeUpdate_IsOpen(void)
{
    return S.open || FeNews_IsOpen();
}

static bool Close(void)
{
    S.open = false;
    NxFrontend_MenuSound(2);
    return false;
}

/* How the version of the page is put in this one's place. */
#if defined(NX_IOS)
#define PAGE_WHY TX_UPDATE_PAGE_WHY_IOS
#elif defined(NX_MACOS)
#define PAGE_WHY TX_UPDATE_PAGE_WHY_MACOS
#else
#define PAGE_WHY TX_UPDATE_PAGE_WHY
#endif

/* A's word when it has the size in it, which is no TX_* alone. */
#define GET (1 << 20)

/* What A does now; TX_NONE: nothing. */
static int Action(const NxUpdateStatus *s)
{
    if (S.wentBack)
        return TX_UPDATE_OK;
    switch (s->state)
    {
    case NX_UPDATE_UNKNOWN:
        return TX_MODELS_TRY_AGAIN;
    case NX_UPDATE_FOUND:
        if (s->how == NX_UPDATE_BY_HAND)
#ifdef __SWITCH__
            return TX_NONE; /* it has no browser for it */
#else
            return S.noPage ? TX_NONE : TX_UPDATE_OPEN_PAGE;
#endif
        return s->error != NX_GET_NO_ERROR ? TX_MODELS_TRY_AGAIN : s->have > 0 ? TX_MODELS_GO_ON : GET;
    case NX_UPDATE_ASKED:
        /* The player came back without answering. */
        return S.asked > 300 ? TX_UPDATE_INSTALL : TX_NONE;
    case NX_UPDATE_READY:
        return s->how == NX_UPDATE_BY_SYSTEM ? TX_UPDATE_INSTALL : TX_UPDATE_RESTART;
    default:
        return TX_NONE;
    }
}

bool FeUpdate_Update(uint16_t pressed, uint16_t held)
{
    NxUpdateStatus status = NxUpdate_Status();
    int action = Action(&status);

    if (FeNews_IsOpen())
        return FeNews_Update(pressed, held);
    if (!S.open)
        return false;
    S.asked = status.state == NX_UPDATE_ASKED ? S.asked + 1 : 0;
    if (!S.wentBack && status.state == NX_UPDATE_FOUND && status.code != gNxSettings.updateAsked)
    {
        gNxSettings.updateAsked = status.code; /* told: it does not open by itself again */
        NxSettings_MarkChanged();
        NxSettings_Save();
    }
    if (status.state == NX_UPDATE_ENDING)
        return true;
    if ((pressed & FE_STEP_B) != 0)
    {
        if (status.state != NX_UPDATE_COMING)
            return Close();
        NxUpdate_AskStop();
        NxFrontend_MenuSound(2);
    }
    else if ((pressed & (FE_STEP_A | FE_STEP_START)) != 0 && action != TX_NONE)
    {
        NxFrontend_MenuSound(1);
        if (S.wentBack)
            return Close();
        if (status.state == NX_UPDATE_UNKNOWN)
            NxUpdate_Look();
        else if (status.state >= NX_UPDATE_READY)
            S.asked = 0, NxUpdate_Install();
        else if (status.how == NX_UPDATE_BY_HAND)
            S.noPage = !NxUpdate_OpenPage();
        else
        {
            S.shown = 0;
            NxUpdate_Download();
        }
    }
    return true;
}

static int ErrorText(NxGetError error)
{
    return error == NX_GET_NO_CONNECTION ? TX_MODELS_NO_CONNECTION
           : error == NX_GET_DATE        ? TX_MODELS_DATE
           : error == NX_GET_SERVER      ? TX_UPDATE_SERVER
           : error == NX_GET_DISK        ? TX_MODELS_DISK
                                         : TX_UPDATE_WRONG;
}

static void Draw(void)
{
    NxUpdateStatus s = NxUpdate_Status();
    int action = Action(&s);
    bool touch = FeUi_ByTouch(); /* (both answers are on the card then) */
    bool looking = !S.wentBack && (s.state == NX_UPDATE_LOOKING || s.state == NX_UPDATE_IDLE);
    bool coming = !S.wentBack && s.state == NX_UPDATE_COMING;
    bool ending = !S.wentBack && (s.state == NX_UPDATE_ENDING || s.state == NX_UPDATE_ASKED);
    bool failed = !S.wentBack && s.state == NX_UPDATE_FOUND && s.error != NX_GET_NO_ERROR;
    bool page = !S.wentBack && s.state == NX_UPDATE_FOUND && s.how == NX_UPDATE_BY_HAND;
    bool refused = !S.wentBack && s.state == NX_UPDATE_READY && s.refused;
    FeStepCard c = FeStep_Card(FeText(TX_UPDATE_BADGE), 0, NULL, touch ? 780 : 720, touch ? 1010 : 900, touch ? 40 : 0);
    FeStepHead head = FE_HEAD_BALL;
    float part = s.total != 0 ? (float)s.have / (float)s.total : 0, y, button = c.bottom - (gFeUi.land ? 190 : 270);
    char title[160], text[400] = "", have[24], total[24], word[96];

    S.shown = part < S.shown ? part : FeUi_Approach(S.shown, part, .12f);
    if ((looking || coming || ending) && !gNxSettings.reduceMotion)
        S.ball += gFeUi.dt * 2.4f;
    else
        S.ball = FeUi_Approach(S.ball, 0, .2f);
    FeStep_Megabytes(have, s.have), FeStep_Megabytes(total, s.total);
    title[0] = 0;

    if (S.wentBack)
    {
        head = FE_HEAD_WARNING;
        snprintf(title, sizeof(title), "%s", FeText(TX_UPDATE_WENT_BACK));
        FeTextf(TX_UPDATE_WENT_BACK_WHY, text, sizeof(text), NX_GAME_VERSION);
    }
    else if (looking)
        snprintf(title, sizeof(title), "%s", FeText(TX_UPDATE_LOOKING));
    else if (s.state == NX_UPDATE_NONE)
    {
        head = FE_HEAD_DONE;
        snprintf(title, sizeof(title), "%s", FeText(TX_UPDATE_LATEST));
        FeTextf(TX_UPDATE_LATEST_WHY, text, sizeof(text), NX_GAME_VERSION);
    }
    else if (s.state == NX_UPDATE_UNKNOWN)
    {
        head = FE_HEAD_WARNING;
        snprintf(title, sizeof(title), "%s", FeText(TX_UPDATE_UNKNOWN));
        snprintf(text, sizeof(text), "%s", FeText(s.error == NX_GET_DATE ? TX_MODELS_DATE : TX_UPDATE_UNKNOWN_WHY));
    }
    else if (coming)
        snprintf(title, sizeof(title), "%s",
                 FeText(s.get == NX_GET_CHECKING     ? TX_MODELS_CHECKING
                        : s.get == NX_GET_CONNECTING ? TX_MODELS_CONNECTING
                                                     : TX_UPDATE_DOWNLOADING));
    else if (ending)
    {
        FeTextf(TX_UPDATE_INSTALLING, title, sizeof(title), s.version);
        if (s.state == NX_UPDATE_ASKED)
            snprintf(text, sizeof(text), "%s", FeText(TX_UPDATE_INSTALL_WHY));
    }
    else if (failed || refused)
    {
        head = FE_HEAD_ERROR;
        snprintf(title, sizeof(title), "%s", FeText(refused ? TX_UPDATE_REFUSED : TX_MODELS_FAILED));
        snprintf(text, sizeof(text), "%s", FeText(refused ? TX_UPDATE_REFUSED_WHY : ErrorText(s.error)));
    }
    else if (s.state == NX_UPDATE_READY)
    {
        head = FE_HEAD_DONE;
        FeTextf(TX_UPDATE_READY, title, sizeof(title), s.version);
        snprintf(text, sizeof(text), "%s",
                 FeText(s.how == NX_UPDATE_BY_SYSTEM ? TX_UPDATE_INSTALL_WHY : TX_UPDATE_RESTART_WHY));
    }
    else
    {
        FeTextf(TX_UPDATE_FOUND, title, sizeof(title), s.version);
        if (page)
            snprintf(text, sizeof(text), "%s", FeText(PAGE_WHY));
        else
            FeTextf(TX_UPDATE_FOUND_WHY, text, sizeof(text), NX_GAME_VERSION);
    }

    y = FeStep_Head(&c, head, coming ? S.shown : 0, S.ball);
    FeStep_Line(title, c.cx, y, 50, FE_FONT_BLACK, head == FE_HEAD_ERROR ? FE_RED : FE_NAVY, c.cw - 100);
    if (coming)
    {
        FeTextf(TX_MODELS_PROGRESS, text, sizeof(text), have, total);
        FeStep_Bar(&c, y + (gFeUi.land ? 96 : 112), S.shown, text, false);
    }
    else if (text[0] != 0)
        FeUi_Lines(text, c.cx, y + 72, c.cw - 200, 34, FE_STEP_GREY, gFeUi.land ? 2 : 4, 1);
    {
        const int buttons[] = {FE_BTN_B};
        const char *no = S.wentBack || s.state == NX_UPDATE_ENDING ? NULL
                         : FeText(coming ? TX_MODELS_STOP
                                  : s.state == NX_UPDATE_FOUND || s.state == NX_UPDATE_READY ? TX_UPDATE_NOT_NOW
                                                                                           : TX_HINT_BACK);
        const char *yes = action == GET ? word : action != TX_NONE ? FeText(action) : NULL;
        float under = button + 84, address = action != TX_NONE ? button + 96 : button;

        if (action == GET)
            FeTextf(TX_UPDATE_GET, word, sizeof(word), total);
        if (touch && (yes != NULL || no != NULL))
            under = address = FeStep_Answers(&c, yes, no) - (gFeUi.land ? 26 : 44);
        else if (!touch && yes != NULL)
            FeStep_Button(yes, c.cx, button, c.cw - 80);
        if (page)
            FeStep_Line(NxUpdate_Page(), c.cx, address, 32, FE_FONT_BOLD, FE_STEP_GREY, c.cw - 80);
        else if (!S.wentBack && s.state == NX_UPDATE_FOUND && s.have > 0)
        {
            FeTextf(TX_MODELS_PART_HERE, text, sizeof(text), have, total);
            FeStep_Line(text, c.cx, under, 28, FE_FONT_BOLD, FE_STEP_GREY, c.cw - 80);
        }
        if (!touch && no != NULL)
            FeUi_Prompts(buttons, &no, 1, 1);
    }
}

void FeUpdate_Draw(NxGfxTexture *out, int width, int height)
{
    FeStep_Frame(out, width, height, S.frames++, Draw);
}
