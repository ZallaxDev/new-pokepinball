/*
 * Reference frames from the original GBA ROM, through libmgba, driven by the
 * same input script the port reads (3ds_port/scripts/emu/azahar.sh input).
 *
 *   gba_ref ROM SCRIPT OUT_DIR FRAME...
 *
 * Writes OUT_DIR/ref_NNNNN.ppm for each requested frame.
 * Script lines: "<frame> <KEY+KEY|->", keys held from that frame on.
 * With POKE=FILE and PINBALL_PTR=<address of gCurrentPinballGame>, the lines
 * "<frame> <offset> <size> <value> [main]" of FILE write into the game's
 * state (gMain with "main") before that frame runs, as the port's poke.txt.
 * With MAIN=<address of gMain>, keys are remapped on a board as the port
 * does (3ds_game_bridge.c GameKeys), so one script drives both the same way.
 */
#include <mgba/core/core.h>
#include <mgba/core/interface.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WIDTH 240
#define HEIGHT 160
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
    {
        unsigned i;
        for (i = 0; i < sizeof(sKeyNames) / sizeof(sKeyNames[0]); i++)
            if (strcmp(tok, sKeyNames[i]) == 0)
                break;
        if (i == sizeof(sKeyNames) / sizeof(sKeyNames[0]))
        {
            fprintf(stderr, "unknown key %s\n", tok);
            exit(1);
        }
        keys |= 1u << i;
    }
    return keys;
}

int main(int argc, char **argv)
{
    static unsigned stepFrame[MAX_STEPS], stepKeys[MAX_STEPS];
    static color_t video[WIDTH * HEIGHT];
    unsigned steps = 0, step = 0, lastDump = 0;
    char line[256];

    if (argc < 5)
    {
        fprintf(stderr, "usage: %s ROM SCRIPT OUT_DIR FRAME...\n", argv[0]);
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
    for (int i = 4; i < argc; i++)
        if ((unsigned)atoi(argv[i]) > lastDump)
            lastDump = atoi(argv[i]);

    struct mCore *core = mCoreFind(argv[1]);
    if (!core || !core->init(core))
        return 1;
    mCoreInitConfig(core, NULL);
    core->setVideoBuffer(core, video, WIDTH);
    if (!mCoreLoadFile(core, argv[1]))
        return 1;
    core->reset(core);

    static unsigned pokeFrame[MAX_STEPS], pokeOffset[MAX_STEPS], pokeSize[MAX_STEPS], pokeValue[MAX_STEPS];
    static bool pokeMain[MAX_STEPS];
    unsigned pokes = 0, nextPoke = 0, pinballPtr = 0;
    FILE *pokeFile = getenv("POKE") ? fopen(getenv("POKE"), "r") : NULL;
    if (getenv("PINBALL_PTR"))
        pinballPtr = strtoul(getenv("PINBALL_PTR"), NULL, 0);
    if (pokeFile)
    {
        while (fgets(line, sizeof(line), pokeFile) && pokes < MAX_STEPS)
        {
            long offset, value;
            unsigned long frame, size;
            char base[8] = "";
            if (line[0] == '#' || sscanf(line, "%lu %li %lu %li %7s", &frame, &offset, &size, &value, base) < 4)
                continue;
            pokeMain[pokes] = strcmp(base, "main") == 0;
            pokeFrame[pokes] = frame, pokeOffset[pokes] = offset, pokeSize[pokes] = size, pokeValue[pokes++] = value;
        }
        fclose(pokeFile);
    }

    // The port counts the frames the game waits for: hardware frames where
    // the game was still busy (loading a board, say) don't count.
    unsigned keys = 0, frame = 0, lastCount = ~0u;
    uint32_t main = getenv("MAIN") ? strtoul(getenv("MAIN"), NULL, 0) : 0;
    while (frame <= lastDump)
    {
        while (step < steps && stepFrame[step] <= frame)
            keys = stepKeys[step++];
        unsigned gameKeys = keys;
        // gMain.mainState == STATE_GAME_MAIN and not paused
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
        for (; nextPoke < pokes && pokeFrame[nextPoke] <= frame; nextPoke++)
        {
            uint32_t at = (pokeMain[nextPoke] ? main : core->busRead32(core, pinballPtr)) + pokeOffset[nextPoke];
            if (pokeFrame[nextPoke] != frame)
                continue;
            if (pokeSize[nextPoke] == 1)
                core->busWrite8(core, at, pokeValue[nextPoke]);
            else if (pokeSize[nextPoke] == 2)
                core->busWrite16(core, at, pokeValue[nextPoke]);
            else
                core->busWrite32(core, at, pokeValue[nextPoke]);
        }
        core->runFrame(core);
        if (main)
        {
            // gMain.systemFrameCount: one a main loop pass
            unsigned count = core->busRead32(core, main + 0x4C);
            bool lag = count == lastCount;
            lastCount = count;
            if (lag)
                continue;
        }
        // WATCH=OFFSET: a byte of gCurrentPinballGame, printed when it
        // changes (finding frames: the ball on a ramp, a mode starting).
        if (getenv("WATCH") && pinballPtr)
        {
            static int last = -1;
            int value = core->busRead8(core, core->busRead32(core, pinballPtr) + strtoul(getenv("WATCH"), NULL, 0));
            if (value != last)
                printf("watch %u %d\n", frame, value);
            last = value;
        }
        for (int i = 4; i < argc; i++)
        {
            if ((unsigned)atoi(argv[i]) != frame)
                continue;
            char path[512];
            snprintf(path, sizeof(path), "%s/ref_%05u.ppm", argv[3], frame);
            FILE *out = fopen(path, "wb");
            if (out == NULL)
            {
                perror(path);
                return 1;
            }
            fprintf(out, "P6\n%d %d\n255\n", WIDTH, HEIGHT);
            for (int p = 0; p < WIDTH * HEIGHT; p++)
            {
                color_t c = video[p];
                unsigned char rgb[3] = {c & 0xFF, (c >> 8) & 0xFF, (c >> 16) & 0xFF};
                fwrite(rgb, 1, 3, out);
            }
            fclose(out);
        }
        frame++;
    }
    core->deinit(core);
    return 0;
}
