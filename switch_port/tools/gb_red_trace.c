/*
 * The original's pictures of the Red table, to compare the 3D one with: at the
 * frames asked for, and a kilobyte of the ROM's memory a frame (0xD400 on) to
 * read which state each one shows.
 *
 *   gb_red_trace ROM SCRIPT OUT FIRST LAST [FRAME...]
 *
 * SCRIPT is tools/gb_board/headless.c's: "<frame> <KEY+KEY|->" and "<frame>
 * poke <address> <value>"; BOT=N plays by itself after it. FRAME counts from
 * FIRST; its picture is OUT.FRAME.ppm. What it writes comes
 * from the player's ROM: it stays in build/, out of git.
 */
#include "gb_board/gb_board.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned Keys(const char *text)
{
    static const char *const names[] = {"A", "B", "SELECT", "START", "RIGHT", "LEFT", "UP", "DOWN"};
    unsigned keys = 0;

    for (int i = 0; i < 8; i++)
        for (const char *t = text; (t = strstr(t, names[i])) != NULL; t++)
            if ((t == text || t[-1] == '+') && (t[strlen(names[i])] == 0 || t[strlen(names[i])] == '+'))
                keys |= 1u << i;
    return keys;
}

int main(int argc, char **argv)
{
    static GbBoard board;
    static int16_t sound[8192 * 2];
    static struct { unsigned frame, address; int value; char what[64]; } steps[1024];
    unsigned count = 0, next = 0, keys = 0;
    int bot = getenv("BOT") ? atoi(getenv("BOT")) : 0;
    char line[256];
    FILE *script, *out;

    if (argc < 6 || !(script = fopen(argv[2], "r")) || !(out = fopen(argv[3], "wb")) || !GbBoard_Open(argv[1], NULL, 48000))
        return fprintf(stderr, "usage: %s ROM SCRIPT OUT FIRST LAST [FRAME...]\n", argv[0]), 1;
    while (fgets(line, sizeof(line), script) && count < 1024)
        if (line[0] != '#' && sscanf(line, "%u %63s %x %i", &steps[count].frame, steps[count].what, &steps[count].address, &steps[count].value) >= 2)
            count++;
    fclose(script);
    unsigned first = atoi(argv[4]), last = atoi(argv[5]);
    for (unsigned frame = 0; frame <= last; frame++)
    {
        for (; next < count && steps[next].frame <= frame; next++)
            if (!strcmp(steps[next].what, "poke"))
                GbBoard_Write(steps[next].address, steps[next].value);
            else
                keys = Keys(steps[next].what);
        if (bot && next == count)
        {
            bool beat = frame % 24 < 8;
            keys = !board.table || board.ballX > 160 ? beat
                   : board.ballY < GB_HALF + 128 - bot || board.ballY > GB_HALF + 140 || !beat ? 0 : board.ballX < 80 ? 32 : 1;
        }
        GbBoard_Frame(keys, &board);
        GbBoard_Audio(sound, 8192);
        if (frame < first)
            continue;
        for (unsigned a = 0xD400; a < 0xD800; a++)
            fputc(GbBoard_Read(a), out);
        fputc(GbBoard_Read(0xFFB3), out);
        for (int i = 6; i < argc; i++)
            if ((unsigned)atoi(argv[i]) == frame - first)
            {
                char path[1024];
                snprintf(path, sizeof(path), "%s.%s.ppm", argv[3], argv[i]);
                FILE *f = fopen(path, "wb");
                if (f == NULL)
                    continue;
                fprintf(f, "P6\n%d %d\n255\n", GB_TABLE_W, GB_TABLE_H);
                for (int k = 0; k < GB_TABLE_W * GB_TABLE_H; k++)
                {
                    uint32_t p = (&board.picture[0][0])[k];
                    fputc(p >> 16 & 255, f), fputc(p >> 8 & 255, f), fputc(p & 255, f);
                }
                fclose(f);
                printf("%s: state %d, ball %.1f %.1f\n", path, GbBoard_Read(0xD4AF), board.ballX, board.ballY);
            }
    }
    fclose(out);
    GbBoard_Close();
    return 0;
}
