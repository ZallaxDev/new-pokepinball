/* The first run's step for the 3D models: see fe_models.h. */
#include <stdio.h>
#include <string.h>

#include "fe_models.h"
#include "nx_models_get.h"
#include "nx_settings.h"

static struct
{
    bool active;
    const char *copyTo;
    unsigned frames;
    unsigned readyFrames; /* shown full for a moment before going on */
    float shown;          /* the bar, easing to what there is */
    float ball;           /* the pokeball's turn */
} S;

void FeModels_Open(const char *copyTo)
{
    memset(&S, 0, sizeof(S));
    S.active = true;
    S.copyTo = copyTo;
    NxModelsGet_Start(false); /* a file copied there by hand */
}

bool FeModels_Active(void)
{
    return S.active;
}

static bool Busy(NxGetState state)
{
    return state == NX_GET_CONNECTING || state == NX_GET_COMING || state == NX_GET_CHECKING;
}

FeStepResult FeModels_Update(uint16_t pressed)
{
    NxGetStatus status = NxModelsGet_Status();

    if (status.state == NX_GET_READY)
    {
        if (++S.readyFrames < 40)
            return FE_STEP_GOING;
        NxModelsGet_Stop();
        S.active = false;
        return FE_STEP_DONE;
    }
    if ((pressed & FE_STEP_B) != 0)
    {
        if (Busy(status.state))
        {
            NxModelsGet_AskStop();
            return FE_STEP_GOING;
        }
        S.active = false;
        return FE_STEP_QUIT;
    }
    if ((pressed & (FE_STEP_A | FE_STEP_START)) != 0 && status.state == NX_GET_WAITING)
        NxModelsGet_Start(true);
    return FE_STEP_GOING;
}

static const char *Megabytes(char out[24], uint64_t bytes)
{
    char number[16];

    FeText_Tenths(number, sizeof(number), (unsigned)((bytes * 10 + 500000) / 1000000));
    FeTextf(TX_FORMAT_MEGABYTES, out, 24, number);
    return out;
}

static const char *ErrorText(NxGetError error)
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
        return FeText(TX_MODELS_WRONG_COPY);
    default:
        return NULL;
    }
}

static void Draw(void)
{
    NxGetStatus status = NxModelsGet_Status();
    bool busy = Busy(status.state), ready = status.state == NX_GET_READY;
    const char *error = !busy && !ready ? ErrorText(status.error) : NULL;
    FeStepCard c = FeStep_Card(FeText(TX_MODELS_BADGE), 3, FeText(TX_MODELS_STEP), 720, 900);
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
                                : FeText(TX_MODELS_TITLE),
                c.cx, y, 50, FE_FONT_BLACK, error != NULL ? FE_RED : FE_NAVY, c.cw - 100);
    if (busy || ready)
    {
        FeTextf(TX_MODELS_PROGRESS, text, sizeof(text), Megabytes(have, ready ? status.total : status.have),
                Megabytes(total, status.total));
        FeStep_Bar(&c, y + (gFeUi.land ? 96 : 112), S.shown, text, ready);
    }
    else
    {
        float button = c.bottom - (gFeUi.land ? 190 : 270);

        Megabytes(total, status.total);
        if (error == NULL)
            FeTextf(TX_MODELS_WHY, text, sizeof(text), total);
        FeUi_Lines(error != NULL ? error : text, c.cx, y + 72, c.cw - 200, 34, FE_STEP_GREY, gFeUi.land ? 2 : 4, 1);
        FeStep_Button(error != NULL && status.error != NX_GET_WRONG_COPY ? FeText(TX_MODELS_TRY_AGAIN)
                      : status.have > 0 ? FeText(TX_MODELS_GO_ON)
                                        : FeText(TX_MODELS_DOWNLOAD),
                      c.cx, button, c.cw - 80);
        if (status.have > 0)
        {
            FeTextf(TX_MODELS_PART_HERE, text, sizeof(text), Megabytes(have, status.have), total);
            FeStep_Line(text, c.cx, button + 84, 28, FE_FONT_BOLD, FE_STEP_GREY, c.cw - 80);
        }
    }
    if (S.copyTo != NULL && !ready && status.state != NX_GET_COMING)
    {
        FeStep_Line(FeText(TX_MODELS_BY_HAND), c.cx, c.bottom - 68, 26, FE_FONT_BOLD, FE_STEP_PALE, c.cw - 60);
        FeStep_Line(S.copyTo, c.cx, c.bottom - 32, 26, FE_FONT_BOLD, FE_STEP_PALE, c.cw - 60);
    }
    if (!ready)
    {
        const int buttons[] = {FE_BTN_B};
        const char *words[] = {busy ? FeText(TX_MODELS_STOP) : FeText(TX_HINT_QUIT)};

        FeUi_Prompts(buttons, words, 1, 1);
    }
}

void FeModels_Draw(NxGfxTexture *out, int width, int height)
{
    FeStep_Frame(out, width, height, S.frames++, Draw);
}
