/* The question before the game closes: see fe_quit.h. */
#include "fe_options.h"
#include "fe_quit.h"
#include "fe_step.h"
#include "nx_platform.h"
#include "nx_settings.h"

static struct
{
    bool open;
    unsigned frames; /* since it opened */
} S;

void FeQuit_Open(void)
{
    if (S.open)
        return;
    S.open = true;
    S.frames = 0;
    NxFrontend_MenuSound(1);
}

bool FeQuit_IsOpen(void)
{
    return S.open;
}

bool FeQuit_Update(uint16_t pressed)
{
    /* (B first: both at once do not close the game. Nor does START, which the
     * title is asking for underneath.) */
    if (S.open && (pressed & (FE_STEP_A | FE_STEP_B)) != 0)
    {
        S.open = false;
        NxFrontend_MenuSound((pressed & FE_STEP_B) != 0 ? 2 : 1);
        NxLog_Write(NX_LOG_INFO, "back: %s", (pressed & FE_STEP_B) != 0 ? "stays" : "closes");
        return (pressed & FE_STEP_B) == 0;
    }
    return false;
}

void FeQuit_Draw(NxGfxTexture *out, int width, int height)
{
    float unit = fminf((float)width, (float)height) / 1080.0f;

    S.frames++;
    FeDraw_BeginOver(out, width, height, width / unit, height / unit);
    FeUi_BeginFrame(width / unit, height / unit, unit, S.frames / 60.0f, 0);
    FeUi_Dialog(FeText(TX_CLOSE_QUESTION), FeText(TX_CLOSE_TEXT), FeText(TX_HINT_QUIT), FeText(TX_HINT_CANCEL),
                false, gNxSettings.reduceMotion ? 1 : FeUi_Clamp01(S.frames / 18.0f));
}
