#include "../tools/gb_board/gb_cry.h"
#include "nx_gb_cries.h"
#include "nx_platform.h"
#include "nx_settings.h"

/* As loud as the game's own cries, in percent (its chip is louder). */
#define LEVEL 50

void NxGbCries_Load(const uint8_t *rom)
{
    if (rom != NULL && !GbCry_Open(rom, NxPlatform_AudioRate()))
        NxLog_Write(NX_LOG_ERROR, "the Game Boy's cries: no memory for them");
}

bool NxGbCries_Play(const uint8_t *rom, int number)
{
    return rom != NULL && GbCry_Start(rom, number, NxPlatform_AudioRate());
}

bool NxGbCries_PlaySound(const uint8_t *rom, int number)
{
    return rom != NULL && GbCry_StartSound(rom, number, NxPlatform_AudioRate());
}

bool NxGbCries_Playing(void)
{
    return GbCry_Playing();
}

void NxGbCries_Stop(void)
{
    GbCry_Stop();
}

void NxGbCries_Mix(int16_t *stereo, int frames)
{
    int16_t cry[512 * 2];

    while (frames > 0 && GbCry_Playing())
    {
        int n = frames < 512 ? frames : 512;

        GbCry_Read(cry, n);
        for (int i = 0; i < n * 2; i++)
        {
            int32_t v = stereo[i] + cry[i] * LEVEL * gNxSettings.volume / 10000;

            stereo[i] = v > 32767 ? 32767 : v < -32768 ? -32768 : (int16_t)v;
        }
        stereo += n * 2, frames -= n;
    }
}
