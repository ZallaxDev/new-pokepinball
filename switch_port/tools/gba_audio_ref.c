/*
 * The original ROM's sound through libmgba, driven by an input script, for
 * comparing with the port's (wav=1 writes audio.wav in its data folder).
 *
 *   gba_audio_ref ROM SCRIPT OUT.wav FRAMES [CHANNELS]
 *
 * CHANNELS: "cgb" keeps only the Game Boy channels (Direct Sound's outputs
 * turned off in SOUNDCNT_H before every frame); all when left out.
 * Keys are remapped on a board as the port does (MAIN=<gMain address>), and
 * frames where the game was busy don't count, as in gba_ref.c.
 * Writes 16-bit stereo PCM at 32768 Hz (mGBA's own output rate).
 */
#include <mgba/core/blip_buf.h>
#include <mgba/core/core.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RATE 32768
#define MAX_STEPS 4096

static const char *const sKeyNames[] = {"A", "B", "SELECT", "START", "RIGHT", "LEFT", "UP", "DOWN", "R", "L"};

static unsigned ParseKeys(const char *text)
{
    unsigned keys = 0;
    char buf[128];

    if (strcmp(text, "-") == 0)
        return 0;
    snprintf(buf, sizeof(buf), "%s", text);
    for (char *tok = strtok(buf, "+"); tok; tok = strtok(NULL, "+"))
        for (unsigned i = 0; i < sizeof(sKeyNames) / sizeof(sKeyNames[0]); i++)
            if (strcmp(tok, sKeyNames[i]) == 0)
                keys |= 1u << i;
    return keys;
}

int main(int argc, char **argv)
{
    static unsigned stepFrame[MAX_STEPS], stepKeys[MAX_STEPS];
    static color_t video[240 * 160];
    unsigned steps = 0, step = 0;
    char line[256];

    if (argc < 5)
    {
        fprintf(stderr, "usage: %s ROM SCRIPT OUT.wav FRAMES [CHANNELS]\n", argv[0]);
        return 1;
    }
    FILE *script = fopen(argv[2], "r");
    if (script)
    {
        while (fgets(line, sizeof(line), script) && steps < MAX_STEPS)
        {
            char keys[128];
            unsigned frame;
            if (line[0] == '#' || sscanf(line, "%u %127s", &frame, keys) != 2)
                continue;
            stepFrame[steps] = frame;
            stepKeys[steps++] = ParseKeys(keys);
        }
        fclose(script);
    }
    unsigned frames = (unsigned)atoi(argv[4]);

    struct mCore *core = mCoreFind(argv[1]);
    if (!core || !core->init(core))
        return 1;
    mCoreInitConfig(core, NULL);
    core->setVideoBuffer(core, video, 240);
    core->setAudioBufferSize(core, 4096);
    if (!mCoreLoadFile(core, argv[1]))
        return 1;
    core->reset(core);
    bool cgbOnly = argc > 5 && strcmp(argv[5], "cgb") == 0;
    blip_t *left = core->getAudioChannel(core, 0), *right = core->getAudioChannel(core, 1);
    double clock = core->frequency(core);
    blip_set_rates(left, clock, RATE);
    blip_set_rates(right, clock, RATE);

    FILE *out = fopen(argv[3], "wb");
    if (out == NULL)
        return 1;
    fwrite((char[44]){0}, 1, 44, out);
    uint32_t bytes = 0;

    unsigned keys = 0, frame = 0, lastCount = ~0u;
    uint32_t main = getenv("MAIN") ? strtoul(getenv("MAIN"), NULL, 0) : 0;
    while (frame <= frames)
    {
        while (step < steps && stepFrame[step] <= frame)
            keys = stepKeys[step++];
        unsigned gameKeys = keys;
        if (main && core->busRead8(core, main + 2) == 2 && !(core->busRead8(core, main + 0xF) & 2))
        {
            enum { A = 1, B = 2, RIGHT = 16, LEFT = 32, UP = 64, DOWN = 128, R = 256, L = 512 };
            gameKeys = keys & ~(L | R | B | LEFT | RIGHT | UP | DOWN);
            if (keys & L)
                gameKeys |= LEFT;
            if (keys & R)
                gameKeys |= A;
            if (keys & (B | LEFT))
                gameKeys |= L;
            if (keys & (B | RIGHT))
                gameKeys |= R;
        }
        core->setKeys(core, gameKeys);
        if (cgbOnly)
            core->busWrite16(core, 0x04000082, core->busRead16(core, 0x04000082) & ~0x3300);
        core->runFrame(core);
        short buf[4096 * 2];
        int n;
        while ((n = blip_samples_avail(left)) > 0)
        {
            if (n > 4096)
                n = 4096;
            blip_read_samples(left, buf, n, 1);
            blip_read_samples(right, buf + 1, n, 1);
            fwrite(buf, 4, (size_t)n, out);
            bytes += (uint32_t)n * 4;
        }
        if (main)
        {
            unsigned count = core->busRead32(core, main + 0x4C);
            bool lag = count == lastCount;
            lastCount = count;
            if (lag)
                continue;
        }
        frame++;
    }
    uint32_t h[11] = {0x46464952, 36 + bytes, 0x45564157, 0x20746d66, 16, 0x00020001, RATE, RATE * 4,
                      0x00100004, 0x61746164, bytes};
    fseek(out, 0, SEEK_SET);
    fwrite(h, 4, 11, out);
    fclose(out);
    core->deinit(core);
    return 0;
}
