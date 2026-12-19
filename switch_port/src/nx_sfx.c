/*
 * The frontend's sounds (nx_sfx.h): sfx.pack read whole, a voice per
 * sound, mixed (linearly resampled) into the game's sound before it goes
 * to the output.
 */
#include <stdlib.h>
#include <string.h>

#include "nx_platform.h"
#include "nx_settings.h"
#include "nx_sfx.h"

static const char *const kNames[NX_SFX_COUNT] = {
    [NX_SFX_TAB] = "ui_tab",         [NX_SFX_TOGGLE_ON] = "ui_toggle_on", [NX_SFX_TOGGLE_OFF] = "ui_toggle_off",
    [NX_SFX_SLIDER] = "ui_slider",   [NX_SFX_HOLD] = "ui_hold",           [NX_SFX_WIPE_IN] = "wipe_in",
    [NX_SFX_WIPE_OUT] = "wipe_out",
};

/* Under the game's sound, which stays the louder. */
#define SFX_GAIN 0.5f

static struct
{
    int16_t *samples; /* NULL: none */
    uint32_t frames, rate;
    double pos; /* < 0: not playing */
} sSounds[NX_SFX_COUNT];
static char *sPack;
static int sLoaded;

static uint32_t Get32(const unsigned char *p)
{
    return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24;
}

void NxSfx_Load(void)
{
    FILE *f;
    long size;
    unsigned char *p, *end;
    uint32_t count;

    if (sLoaded)
        return;
    sLoaded = 1;
    for (int i = 0; i < NX_SFX_COUNT; i++)
        sSounds[i].pos = -1;
    if ((f = NxPlatform_OpenBundled("sfx.pack")) == NULL)
    {
        NxLog_Write(NX_LOG_AUDIO, "no sfx.pack: the menus' own sounds are off");
        return;
    }
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    fseek(f, 0, SEEK_SET);
    sPack = size > 8 ? malloc((size_t)size) : NULL;
    if (sPack == NULL || fread(sPack, 1, (size_t)size, f) != (size_t)size || memcmp(sPack, "NXS1", 4) != 0)
    {
        NxLog_Write(NX_LOG_ERROR, "sfx.pack: unreadable");
        fclose(f);
        free(sPack);
        sPack = NULL;
        return;
    }
    fclose(f);
    p = (unsigned char *)sPack + 8, end = (unsigned char *)sPack + size;
    count = Get32((unsigned char *)sPack + 4);
    for (uint32_t n = 0; n < count && p + 32 <= end; n++)
    {
        char name[25];
        uint32_t rate = Get32(p + 24), frames = Get32(p + 28);

        memcpy(name, p, 24);
        name[24] = 0;
        p += 32;
        if (p + (size_t)frames * 2 > end)
            break;
        for (int i = 0; i < NX_SFX_COUNT; i++)
            if (strcmp(name, kNames[i]) == 0)
                sSounds[i].samples = (int16_t *)p, sSounds[i].frames = frames, sSounds[i].rate = rate;
        p += (size_t)frames * 2;
    }
    for (int i = 0; i < NX_SFX_COUNT; i++)
        if (sSounds[i].samples == NULL)
            NxLog_Write(NX_LOG_AUDIO, "sfx.pack has no %s", kNames[i]);
}

bool NxSfx_Play(int sound)
{
    if (sound < 0 || sound >= NX_SFX_COUNT || sSounds[sound].samples == NULL)
        return false;
    sSounds[sound].pos = 0;
    return true;
}

void NxSfx_Stop(int sound)
{
    if (sound >= 0 && sound < NX_SFX_COUNT)
        sSounds[sound].pos = -1;
}

void NxSfx_Mix(int16_t *stereo, int frames, int rate)
{
    /* The menu sounds' volume within the whole game's. */
    float gain = SFX_GAIN * gNxSettings.uiVolume / 100.0f * gNxSettings.volume / 100.0f;

    for (int s = 0; s < NX_SFX_COUNT; s++)
    {
        double pos = sSounds[s].pos, step;
        const int16_t *x = sSounds[s].samples;
        uint32_t n = sSounds[s].frames;

        if (pos < 0 || x == NULL)
            continue;
        step = (double)sSounds[s].rate / rate;
        for (int i = 0; i < frames; i++, pos += step)
        {
            uint32_t k = (uint32_t)pos;
            float t = (float)(pos - k), v;

            if (k + 1 >= n)
            {
                pos = -1;
                break;
            }
            v = (x[k] + (x[k + 1] - x[k]) * t) * gain;
            for (int c = 0; c < 2; c++)
            {
                int m = stereo[i * 2 + c] + (int)v;
                stereo[i * 2 + c] = (int16_t)(m > 32767 ? 32767 : m < -32768 ? -32768 : m);
            }
        }
        sSounds[s].pos = pos;
    }
}
