/* The 3D models that are missing: see fe_models.h. */
#include <stdio.h>
#include <string.h>

#include "fe_models.h"
#include "nx_models_get.h"
#include "nx_platform.h"
#include "nx_settings.h"

static struct
{
    bool active, step;
    unsigned packs;
    bool going;       /* A was pressed: one after the other, until all are here */
    NxModelsPack now; /* the one that comes, or that failed */
    NxModelsPack failed; /* whose error is told */
    unsigned frames;
    unsigned readyFrames; /* shown full for a moment before going on */
    float shown;          /* the bar, easing to what there is */
    float ball;           /* the pokeball's turn */
} S;

static bool Busy(NxGetState state)
{
    return state == NX_GET_CONNECTING || state == NX_GET_COMING || state == NX_GET_CHECKING;
}

/* The packs as one. */
static NxGetStatus Status(void)
{
    NxGetStatus all = {.state = NX_GET_READY};

    for (int i = 0; i < NX_PACKS; i++)
    {
        NxGetStatus one;

        if ((S.packs >> i & 1) == 0)
            continue;
        one = NxModelsGet_Status((NxModelsPack)i);
        all.have += one.have, all.total += one.total;
        if (Busy(one.state) || (all.state == NX_GET_READY && one.state != NX_GET_READY))
            all.state = one.state;
        if (all.error == NX_GET_NO_ERROR && one.state == NX_GET_WAITING && one.error != NX_GET_NO_ERROR)
            all.error = one.error, S.failed = (NxModelsPack)i;
    }
    if (all.state == NX_GET_WAITING && S.going) /* (between one and the next) */
        all.state = NX_GET_CONNECTING;
    return all;
}

static bool Missing(NxModelsPack pack)
{
    return (S.packs >> pack & 1) != 0 && NxModelsGet_Status(pack).state != NX_GET_READY;
}

/* The next one that is missing. */
static void Bring(void)
{
    for (int i = 0; i < NX_PACKS; i++)
        if (Missing((NxModelsPack)i))
        {
            S.going = true, S.now = (NxModelsPack)i;
            NxModelsGet_Start(S.now, true);
            return;
        }
    S.going = false;
}

static void Stop(void)
{
    for (int i = 0; i < NX_PACKS; i++)
        if (S.packs >> i & 1)
            NxModelsGet_Stop((NxModelsPack)i);
}

void FeModels_Open(FeModelsStart start, unsigned packs)
{
    memset(&S, 0, sizeof(S));
    S.active = true;
    S.step = start == FE_MODELS_STEP;
    S.packs = packs;
    for (int i = 0; i < NX_PACKS; i++)
        if (packs >> i & 1)
            NxModelsGet_Start((NxModelsPack)i, false); /* a file copied there by hand */
    if (start == FE_MODELS_GO)
        Bring();
}

bool FeModels_Active(void)
{
    return S.active;
}

void FeModels_Close(void)
{
    if (S.active)
        Stop();
    S.active = false;
}

FeStepResult FeModels_Update(uint16_t pressed)
{
    NxGetStatus status;

    if (S.going)
    {
        NxGetState now = NxModelsGet_Status(S.now).state;

        if (now == NX_GET_READY)
            Bring();
        else if (now == NX_GET_WAITING) /* it failed */
            S.going = false;
    }
    status = Status();
    if (status.state == NX_GET_READY)
    {
        if (++S.readyFrames < 40)
            return FE_STEP_GOING;
        FeModels_Close();
        return FE_STEP_DONE;
    }
    if ((pressed & FE_STEP_B) != 0)
    {
        if (Busy(status.state))
        {
            S.going = false;
            for (int i = 0; i < NX_PACKS; i++)
                if (S.packs >> i & 1)
                    NxModelsGet_AskStop((NxModelsPack)i);
            return FE_STEP_GOING;
        }
        FeModels_Close();
        return Missing(NX_PACK_GAME) ? FE_STEP_QUIT : FE_STEP_BACK;
    }
    if ((pressed & (FE_STEP_A | FE_STEP_START)) != 0 && status.state == NX_GET_WAITING)
        Bring();
    return FE_STEP_GOING;
}

static const char *ErrorText(NxGetError error, char *text, size_t size)
{
    switch (error)
    {
    case NX_GET_NO_CONNECTION:
        return FeText(TX_MODELS_NO_CONNECTION);
    case NX_GET_DATE:
        return FeText(TX_MODELS_DATE);
    case NX_GET_SERVER:
        return FeText(TX_MODELS_SERVER);
    case NX_GET_DISK:
        return FeText(TX_MODELS_DISK);
    case NX_GET_WRONG:
        return FeText(TX_MODELS_WRONG);
    case NX_GET_WRONG_COPY:
        FeTextf(TX_MODELS_WRONG_COPY, text, size, NxModelsGet_File(S.failed));
        return text;
    default:
        return NULL;
    }
}

static void Draw(void)
{
    NxGetStatus status = Status();
    bool busy = Busy(status.state), ready = status.state == NX_GET_READY, needed = Missing(NX_PACK_GAME);
    bool touch = FeUi_ByTouch(); /* (both answers are on the card then) */
    char said[320];
    const char *error = !busy && !ready ? ErrorText(status.error, said, sizeof(said)) : NULL, *copyTo = NxPlatform_CopyFolder();
    FeStepCard c = FeStep_Card(FeText(TX_MODELS_BADGE), S.step ? 4 : 0, S.step ? FeText(TX_MODELS_STEP) : "",
                               touch ? 760 : 720, touch ? 1110 : 980, touch ? 40 : 0);
    float part = status.total != 0 ? (float)status.have / (float)status.total : 0, y;
    char have[24], total[24], text[320];

    S.shown = ready ? 1 : part < S.shown ? part : FeUi_Approach(S.shown, part, .12f);
    if (busy && !gNxSettings.reduceMotion)
        S.ball += gFeUi.dt * 2.4f;
    else
        S.ball = FeUi_Approach(S.ball, 0, .2f);

    /* The pokeball, and round it how much there is. */
    y = FeStep_Head(&c, ready ? FE_HEAD_DONE : FE_HEAD_BALL, ready ? 0 : S.shown, S.ball);
    FeStep_Line(ready ? FeText(TX_MODELS_READY)
                : status.state == NX_GET_CHECKING ? FeText(TX_MODELS_CHECKING)
                : status.state == NX_GET_CONNECTING ? FeText(TX_MODELS_CONNECTING)
                : status.state == NX_GET_COMING ? FeText(TX_MODELS_DOWNLOADING)
                : error != NULL ? FeText(TX_MODELS_FAILED)
                                : FeText(needed ? TX_MODELS_TITLE : TX_MODELS_GB_TITLE),
                c.cx, y, 50, FE_FONT_BLACK, error != NULL ? FE_RED : FE_NAVY, c.cw - 100);
    if (busy || ready)
    {
        FeTextf(TX_MODELS_PROGRESS, text, sizeof(text), FeStep_Megabytes(have, ready ? status.total : status.have),
                FeStep_Megabytes(total, status.total));
        FeStep_Bar(&c, y + (gFeUi.land ? 96 : 112), S.shown, text, ready);
    }
    else
    {
        float button = c.bottom - (gFeUi.land ? 190 : 270), part = button + 84;
        const char *go = error != NULL && status.error != NX_GET_WRONG_COPY ? FeText(TX_MODELS_TRY_AGAIN)
                         : status.have > 0                                  ? FeText(TX_MODELS_GO_ON)
                                                                            : FeText(TX_MODELS_DOWNLOAD);

        FeStep_Megabytes(total, status.total);
        if (error == NULL)
        {
            if (!needed)
                FeTextf(TX_MODELS_GB_WHY, text, sizeof(text), total);
            else if (Missing(NX_PACK_GAMEBOY))
                FeTextf(TX_MODELS_WHY_BOTH, text, sizeof(text), total);
            else
                FeTextf(TX_MODELS_WHY, text, sizeof(text), total);
        }
        FeUi_Lines(error != NULL ? error : text, c.cx, y + 72, c.cw - 200, 34, FE_STEP_GREY, gFeUi.land ? 2 : 4, 1);
        if (touch)
            part = FeStep_Answers(&c, go, FeText(needed ? TX_HINT_QUIT : TX_UPDATE_NOT_NOW)) - (gFeUi.land ? 22 : 40);
        else
            FeStep_Button(go, c.cx, button, c.cw - 80);
        if (status.have > 0)
        {
            FeTextf(TX_MODELS_PART_HERE, text, sizeof(text), FeStep_Megabytes(have, status.have), total);
            FeStep_Line(text, c.cx, part, 28, FE_FONT_BOLD, FE_STEP_GREY, c.cw - 80);
        }
    }
    if (copyTo != NULL && !ready && status.state != NX_GET_COMING)
    {
        char files[64] = "";

        for (int i = 0; i < NX_PACKS; i++)
            if (Missing((NxModelsPack)i))
                snprintf(files + strlen(files), sizeof(files) - strlen(files), "%s%s", files[0] != 0 ? ", " : "",
                         NxModelsGet_File((NxModelsPack)i));
        FeTextf(TX_MODELS_BY_HAND, text, sizeof(text), files);
        /* (Under the card if the answers are at its foot.) */
        FeStep_Line(text, c.cx, c.bottom + (touch ? 34 : -68), 26, FE_FONT_BOLD, FE_STEP_PALE, c.cw - 60);
        FeStep_Line(copyTo, c.cx, c.bottom + (touch ? 70 : -32), 26, FE_FONT_BOLD, FE_STEP_PALE, c.cw - 60);
    }
    if (touch && busy)
        FeStep_Answers(&c, NULL, FeText(TX_MODELS_STOP));
    else if (!touch && !ready)
    {
        const int buttons[] = {FE_BTN_B};
        const char *words[] = {FeText(busy ? TX_MODELS_STOP : needed ? TX_HINT_QUIT : TX_UPDATE_NOT_NOW)};

        FeUi_Prompts(buttons, words, 1, 1);
    }
}

void FeModels_Draw(NxGfxTexture *out, int width, int height)
{
    FeStep_Frame(out, width, height, S.frames++, Draw);
}
