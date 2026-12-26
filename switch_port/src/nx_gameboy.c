/* The Game Boy tables' ROM, battery and games: see nx_gameboy.h. */
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "../tools/gb_board/gb_board.h"
#include "nx_file.h"
#include "nx_gameboy.h"
#include "nx_gb_work.h"
#include "nx_platform.h"
#include "nx_sha1.h"
#include "nx_zip.h"

#define FILE_ROM "gameboy.gbc"
#define FILE_BATTERY "gameboy.sav"
#define FILE_GAMES "gameboy-games.sav"
#define FILE_PICTURES "gameboy.pic"

/* The ROM's memory, by its disassembly's names (pret/pokepinball). */
enum
{
    wSaved = 0xD300,        /* the first of what a saved game holds */
    wScore = 0xD46A,        /* 6 bytes of two digits, the lowest first */
    wCurBallLife = 0xD49D,  /* the ball in play, from 1 */
    wNumBallLives = 0xD49E,
    wCurrentStage = 0xD4AC,
    wSavedGame = 0xD7C2,
    wInGameMenuIndex = 0xD7F9,
    wRumblePattern = 0xD803,
    wRNGModulus = 0xD810,
    wRNGValues = 0xD812,
    wCurrentScreen = 0xD8F1,
    wScreenState = 0xD8F2,
    wFieldSelectPressedButton = 0xD8F6,
    wTitleScreenGameStartCursorSelection = 0xD90A,
    wTitlescreenContinuePromptAnimationFrame = 0xD910,
    wFieldSelectBlinkingBorderTimer = 0xD912,
    wSelectedFieldIndex = 0xD913,
    wKeyConfigs = 0xD948,
    hWY = 0xFFA6,
    SRAM = 0xA000,

    SCREEN_COPYRIGHT = 2,
    SCREEN_TITLE = 3,
    SCREEN_GAME = 4,
    SCREEN_SCORES = 7,
    SCREEN_FIELD_SELECT = 8,
    STATE_BALL = 2, /* of SCREEN_GAME: the ball is played */
    STATE_BONUS = 3, /* the ball was lost: what it scored */
    STATE_BROWSE = 3, /* of SCREEN_SCORES */
    STATE_CONTINUE = 2, /* of SCREEN_TITLE */
    LIST_ROW = 0x60, /* hWY while a list is up */

    KEY_A = 1 << 0,
    KEY_B = 1 << 1,
    KEY_SELECT = 1 << 2,
    KEY_START = 1 << 3,
    KEY_CROSS = 0xF0,

    RNG_VALUES = 54,
};

/* The battery: its parts are data, a signature, a sum of both, and all that
 * twice. */
enum
{
    BATTERY = 0x2000,
    SCORES_AT = 0x000, SCORES_SIZE = 0x82,
    DEX_AT = 0x10C, DEX_SIZE = 0x98,
    GAME_AT = 0x268, GAME_SIZE = 0x4C3,
    GAME_ALL = 2 * (GAME_SIZE + 4),
    SCORE_ROW = 13, /* 6 bytes of points, 3 letters, 4 of its number */
    SCORES_ROM = 0xD42E, /* the original's scores, in the ROM */
};

enum
{
    HIDDEN = 8,         /* frames of the game's in one, while it is not seen */
    HIDDEN_MOST = 1800, /* and at most, to get somewhere */
    FLUSH = 30,         /* frames without a change before the battery is written */
};

#define PICTURES_MAGIC 0x31504247u /* "GBP1" */

static const char kSha1[] = "9402014d14969432142abfde728c6f1a10ee4dac";

static uint8_t *sRom;
static uint8_t sBattery[BATTERY], sGames[NX_GB_TABLES][GAME_ALL];
static bool sUnwritten; /* they are not in their files: no room, no permission */
static uint32_t (*sPictures)[NX_GB_PICTURE_H * NX_GB_PICTURE_W];

static NxRomProblem sProblem;
static _Atomic bool sStop;
static _Atomic float sProgress;
static bool sPosing; /* a game played for its picture: nothing of it is kept */

static struct
{
    NxGameBoyPhase phase;
    int table;
    bool resume, open;
    bool started;    /* the game's screen has come */
    bool white;      /* a table was on show, and the next ball's is to come */
    unsigned hidden; /* frames gone by unseen */
    unsigned frames; /* played */
    unsigned quiet;  /* frames since the battery changed; 0: as it is written */
    GbBoard board;
} S;

static bool Signed(const uint8_t *part, size_t size)
{
    unsigned sum = 0;

    if (part[size] != 0x4E || part[size + 1] != 0x54)
        return false;
    for (size_t i = 0; i < size + 2; i++)
        sum += part[i];
    return (sum & 0xFFFF) == (part[size + 2] | (unsigned)part[size + 3] << 8);
}

/* A part of the battery as the game would read it, NULL if it would not. */
static const uint8_t *Part(const uint8_t *part, size_t size)
{
    return Signed(part, size) ? part : Signed(part + size + 4, size) ? part + size + 4 : NULL;
}

/* ── Files ──────────────────────────────────────────────────────────────── */

static void Path(char *path, size_t size, const char *name)
{
    snprintf(path, size, "%s/%s", NxPlatform_DataDir(), name);
}

static bool ReadFile(const char *name, void *data, size_t size)
{
    char path[1024];

    Path(path, sizeof(path), name);
    return NxFile_Read(path, data, size);
}

static bool WriteFile(const char *name, const void *data, size_t size)
{
    char path[1024];

    Path(path, sizeof(path), name);
    return NxFile_Write(path, data, size);
}

/* ── The ROM ────────────────────────────────────────────────────────────── */

static bool Fail(NxRomError error, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static bool Fail(NxRomError error, const char *fmt, ...)
{
    char text[400];
    va_list args;

    sProblem.error = error;
    va_start(args, fmt);
    vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    NxLog_Write(error == NX_ROM_STOPPED ? NX_LOG_INFO : NX_LOG_ERROR, "gameboy: %s", text);
    return false;
}

const NxRomProblem *NxGameBoy_Problem(void)
{
    return &sProblem;
}

float NxGameBoy_Progress(void)
{
    return sProgress;
}

void NxGameBoy_AskStop(bool stop)
{
    sStop = stop;
}

bool NxGameBoy_Have(void)
{
    return sRom != NULL;
}

const uint8_t *NxGameBoy_Rom(void)
{
    return sRom;
}

static void Hashed(float part)
{
    sProgress = NX_ROM_CHECKED * (.3f + .7f * part);
}

/* The player's file into rom, if it is the game. */
static bool ReadRom(const char *path, uint8_t *rom)
{
    static const char kCode[] = "VPHE";
    char hex[41];
    FILE *f = fopen(path, "rb");
    size_t got;
    bool more;

    if (f == NULL)
        return Fail(NX_ROM_UNOPENED, "the ROM could not be opened (%s)", strerror(errno));
    got = fread(rom, 1, NX_GB_ROM_SIZE, f);
    more = got == NX_GB_ROM_SIZE && fgetc(f) != EOF;
    if (ferror(f))
    {
        fclose(f);
        return Fail(NX_ROM_UNREAD, "the ROM could not be read to its end");
    }
    if (got >= 4 && memcmp(rom, "PK\3\4", 4) == 0)
    {
        static const char *const kExts[] = {".gbc", ".gb", NULL};
        NxZipResult zr = NxZip_ExtractRom(f, kExts, rom, NX_GB_ROM_SIZE, &got, &more);

        fclose(f);
        if (zr == NX_ZIP_UNREAD)
            return Fail(NX_ROM_UNREAD, "the ROM archive could not be read");
        if (zr == NX_ZIP_NO_ROM)
            return Fail(NX_ROM_NOT_GAME, "no .gbc or .gb file found inside this .zip archive");
        if (zr != NX_ZIP_OK)
            return Fail(NX_ROM_ZIP, "this .zip file could not be extracted: take the .gbc file out of it");
    }
    else
    {
        fclose(f);
        if (got >= 4 && (memcmp(rom, "7z\xBC\xAF", 4) == 0 || memcmp(rom, "Rar!", 4) == 0))
            return Fail(NX_ROM_ZIP, "this file is compressed: take the .gbc file out of it");
    }
    /* The header: the title at 134h, the game's code after it. */
    if (got < 0x150 || memcmp(rom + 0x134, "POKEPINBALL", 11) != 0)
        return Fail(NX_ROM_NOT_GAME, "this file is not Pokemon Pinball for Game Boy Color");
    if (memcmp(rom + 0x13F, kCode, 4) != 0)
    {
        for (int i = 0; i < 4; i++)
            sProblem.region[i] = rom[0x13F + i] > ' ' && rom[0x13F + i] < 127 ? (char)rom[0x13F + i] : '?';
        return Fail(NX_ROM_REGION, "this is the game's version for another region (%.4s): the American one (%s) is needed",
                    sProblem.region, kCode);
    }
    sProblem.size = (uint32_t)got;
    if (got < NX_GB_ROM_SIZE)
        return Fail(NX_ROM_CUT, "the ROM is cut short: %lu bytes of %lu", (unsigned long)got, (unsigned long)NX_GB_ROM_SIZE);
    if (more)
        return Fail(NX_ROM_LONG, "the ROM is longer than the original: this one has been changed");
    NxSha1_Hex(rom, NX_GB_ROM_SIZE, hex, Hashed);
    if (strcmp(hex, kSha1) != 0)
        return Fail(NX_ROM_CHANGED, "the ROM is not an exact copy of the original: it is damaged or has been changed (SHA-1 %s)", hex);
    return true;
}

/* A table as a game on it begins, without the bar and with its own colours. */
static bool TakePicture(int table, float from, float to)
{
    NxGameBoyPhase phase = NX_GB_LOADING;

    if (!NxGameBoy_Start(table, false, 48000))
        return false;
    for (int frame = 0; frame < 400 && phase != NX_GB_FAILED; frame++)
    {
        int16_t sound[2048 * 2];

        phase = NxGameBoy_Frame(0, 0);
        while (NxGameBoy_Audio(sound, 2048) == 2048)
            ;
        sProgress = from + (to - from) * (float)frame / 160;
        if (phase == NX_GB_PLAYING && S.board.table && ++S.hidden > 40) /* (the fade has gone) */
            break;
    }
    if (S.board.table)
        for (int y = 0; y < NX_GB_PICTURE_H; y++)
            for (int x = 0; x < NX_GB_PICTURE_W; x++)
            {
                uint32_t c = S.board.picture[y][x];

                sPictures[table][y * NX_GB_PICTURE_W + x] = 0xFF000000u | (c & 0xFF) << 16 | (c & 0xFF00) | (c >> 16 & 0xFF);
            }
    phase = S.board.table ? NX_GB_PLAYING : NX_GB_FAILED;
    NxGameBoy_Stop();
    return phase == NX_GB_PLAYING;
}

static bool MakePictures(void)
{
    static uint8_t battery[BATTERY];
    const size_t size = NX_GB_TABLES * sizeof(sPictures[0]);
    uint32_t *file;
    bool good;

    if (sPictures == NULL && (sPictures = calloc(NX_GB_TABLES, sizeof(sPictures[0]))) == NULL)
        return false;
    /* (On a cartridge of its own: the player's stays as it is.) */
    memcpy(battery, sBattery, sizeof(battery));
    sPosing = true;
    good = TakePicture(NX_GB_RED, .2f, .6f) && TakePicture(NX_GB_BLUE, .6f, 1);
    sPosing = false;
    memcpy(sBattery, battery, sizeof(battery));
    if (!good)
    {
        free(sPictures);
        sPictures = NULL;
        return false;
    }
    if ((file = malloc(size + 4)) != NULL)
    {
        file[0] = PICTURES_MAGIC;
        memcpy(file + 1, sPictures, size);
        if (!WriteFile(FILE_PICTURES, file, size + 4))
            NxLog_Write(NX_LOG_ERROR, "gameboy: the tables' pictures could not be kept: %s", strerror(errno));
        free(file);
    }
    return true;
}

static void LoadPictures(void)
{
    const size_t size = NX_GB_TABLES * sizeof(sPictures[0]);
    uint32_t *file = malloc(size + 4);

    if (file != NULL && ReadFile(FILE_PICTURES, file, size + 4) && file[0] == PICTURES_MAGIC
        && (sPictures = malloc(size)) != NULL)
        memcpy(sPictures, file + 1, size);
    free(file);
    if (sPictures == NULL)
        MakePictures();
}

const uint32_t *NxGameBoy_Picture(int table)
{
    return sPictures != NULL && table >= 0 && table < NX_GB_TABLES ? sPictures[table] : NULL;
}

bool NxGameBoy_Import(const char *path)
{
    uint8_t *rom;

    memset(&sProblem, 0, sizeof(sProblem));
    sProgress = 0;
    if ((rom = malloc(NX_GB_ROM_SIZE)) == NULL)
        return Fail(NX_ROM_MEMORY, "no memory for the ROM");
    if (!ReadRom(path, rom))
    {
        free(rom);
        return false;
    }
    if (sStop)
    {
        free(rom);
        return Fail(NX_ROM_STOPPED, "stopped by the player");
    }
    if (!WriteFile(FILE_ROM, rom, NX_GB_ROM_SIZE))
    {
        int why = errno;

        free(rom);
        return Fail(why == ENOSPC ? NX_ROM_SPACE : NX_ROM_FOLDER, "the ROM could not be kept in the data folder: %s", strerror(why));
    }
    if (!MakePictures())
    {
        /* (Refused is refused: the next start would have the tables. Not if they
         * were there already: this file is the same as that one.) */
        if (sRom == NULL)
        {
            char kept[1024];

            Path(kept, sizeof(kept), FILE_ROM);
            remove(kept);
        }
        free(rom);
        return Fail(NX_ROM_FAILED, "the ROM does not start");
    }
    NxGbWork_Stop();
    free(sRom);
    sRom = rom;
    sProgress = 1;
    NxLog_Write(NX_LOG_INFO, "gameboy: the ROM is right, the Red and Blue tables are there");
    return true;
}

void NxGameBoy_Init(void)
{
    char path[1024];
    uint8_t *rom;
    FILE *f;

    memset(sBattery, 0xFF, sizeof(sBattery));
    memset(sGames, 0xFF, sizeof(sGames));
    if (NxSave_Enabled())
    {
        if (!ReadFile(FILE_BATTERY, sBattery, sizeof(sBattery)))
            memset(sBattery, 0xFF, sizeof(sBattery));
        if (!ReadFile(FILE_GAMES, sGames, sizeof(sGames)))
        {
            /* (A battery from elsewhere: its saved game goes to its table.) */
            const uint8_t *game = Part(sBattery + GAME_AT, GAME_SIZE);
            int stage = game != NULL ? game[wCurrentStage - wSaved] : 0xFF;

            memset(sGames, 0xFF, sizeof(sGames));
            if (stage < 8)
                memcpy(sGames[stage / 4], sBattery + GAME_AT, GAME_ALL);
        }
    }
    Path(path, sizeof(path), FILE_ROM);
    if ((f = fopen(path, "rb")) == NULL)
        return;
    fclose(f);
    if ((rom = malloc(NX_GB_ROM_SIZE)) == NULL || !ReadRom(path, rom))
    {
        free(rom);
        return;
    }
    sRom = rom;
    LoadPictures();
}

/* ── The battery ────────────────────────────────────────────────────────── */

/* Points, as the game shows them: with a 0 after the ones it keeps. */
static uint64_t Digits(const uint8_t *p)
{
    uint64_t value = 0;

    for (int i = 5; i >= 0; i--)
        value = value * 100 + (p[i] >> 4) * 10 + (p[i] & 15);
    return value * 10;
}

bool NxGameBoy_Score(int table, int place, NxGameBoyScore *out)
{
    const uint8_t *scores = Part(sBattery + SCORES_AT, SCORES_SIZE), *row;
    int letter = 0x37; /* what the ROM takes from its own letters */

    memset(out, 0, sizeof(*out));
    if (table < 0 || table >= NX_GB_TABLES || place < 0 || place >= NX_GB_SCORES)
        return false;
    if (scores != NULL)
        row = scores + (table * NX_GB_SCORES + place) * SCORE_ROW, letter = 0;
    else if (sRom != NULL)
        row = sRom + SCORES_ROM + place * SCORE_ROW;
    else
        return false;
    out->score = Digits(row);
    for (int i = 0; i < 3; i++)
    {
        int c = row[6 + i] - letter; /* 10 is A; 37h, a space */

        out->name[i] = c >= 10 && c < 36 ? (char)('A' + c - 10) : ' ';
    }
    return true;
}

bool NxGameBoy_Dex(uint8_t flags[NX_GB_DEX])
{
    const uint8_t *dex = Part(sBattery + DEX_AT, DEX_SIZE);

    memset(flags, 0, NX_GB_DEX);
    if (dex == NULL)
        return false;
    for (int i = 0; i < NX_GB_DEX; i++)
        flags[i] = dex[i] & 3;
    return true;
}

bool NxGameBoy_Saved(int table)
{
    const uint8_t *game = table >= 0 && table < NX_GB_TABLES ? Part(sGames[table], GAME_SIZE) : NULL;

    /* (One gone on with, or begun, leaves its place signed and marked empty.) */
    return game != NULL && game[wSavedGame - wSaved] != 0;
}

static void WriteBattery(void)
{
    bool before = sUnwritten;

    if (!NxSave_Enabled())
        return;
    /* (The games first: cut short between the two, no game is lost.) */
    sUnwritten = !WriteFile(FILE_GAMES, sGames, sizeof(sGames)) || !WriteFile(FILE_BATTERY, sBattery, sizeof(sBattery));
    if (sUnwritten && !before)
        NxLog_Write(NX_LOG_ERROR, "gameboy: the save could not be written: %s", strerror(errno));
}

void NxGameBoy_Flush(void)
{
    if (sPosing || (S.quiet == 0 && !sUnwritten))
        return;
    WriteBattery();
    S.quiet = 0;
}

bool NxGameBoy_Unwritten(void)
{
    return sUnwritten;
}

/* The game's battery as it is now: kept here at once, and in its files when
 * the game has done with it (or now). */
static void FollowBattery(bool now)
{
    bool changed = false;

    for (int i = 0; i < BATTERY; i++)
    {
        uint8_t value = GbBoard_Read((uint16_t)(SRAM + i));

        changed |= value != sBattery[i];
        sBattery[i] = value;
    }
    if (changed)
    {
        memcpy(sGames[S.table], sBattery + GAME_AT, GAME_ALL);
        S.quiet = 1;
    }
    else if (S.quiet > 0)
        S.quiet++;
    if (S.quiet > 0 && (now || S.quiet > FLUSH))
        WriteBattery(), S.quiet = 0;
}

/* ── A game ─────────────────────────────────────────────────────────────── */

const GbBoard *NxGameBoy_Board(void)
{
    return &S.board;
}

NxGameBoyPhase NxGameBoy_Phase(void)
{
    return S.phase;
}

bool NxGameBoy_Blank(void)
{
    return S.white;
}

int NxGameBoy_Audio(int16_t *out, int max)
{
    return S.open ? GbBoard_Audio(out, max) : 0;
}

uint64_t NxGameBoy_Points(void)
{
    uint8_t digits[6];

    if (!S.open)
        return 0;
    for (int i = 0; i < 6; i++)
        digits[i] = GbBoard_Read((uint16_t)(wScore + i));
    return Digits(digits);
}

int NxGameBoy_BallsLeft(void)
{
    int left = S.open ? GbBoard_Read(wNumBallLives) - GbBoard_Read(wCurBallLife) + 1 : 0;

    return left < 0 ? 0 : left;
}

bool NxGameBoy_Rumbles(void)
{
    return S.open && S.phase == NX_GB_PLAYING && (GbBoard_Read(wRumblePattern) & 1) != 0;
}

void NxGameBoy_Stop(void)
{
    if (S.open)
        GbBoard_Close();
    NxGameBoy_Flush();
    S.quiet = 0;
    S.open = false;
    S.phase = NX_GB_NONE;
}

bool NxGameBoy_Start(int table, bool resume, unsigned audioRate)
{
    char path[1024];

    NxGameBoy_Stop();
    memset(&S, 0, sizeof(S));
    S.table = table, S.resume = resume;
    memcpy(sBattery + GAME_AT, sGames[table], GAME_ALL);
    Path(path, sizeof(path), FILE_ROM);
    if (!GbBoard_Open(path, NULL, audioRate))
    {
        NxLog_Write(NX_LOG_ERROR, "gameboy: the game could not be started");
        S.phase = NX_GB_FAILED;
        return false;
    }
    S.open = true;
    S.phase = NX_GB_LOADING;
    return true;
}

bool NxGameBoy_CanPause(void)
{
    return (S.phase == NX_GB_PLAYING || S.phase == NX_GB_ASKING) && GbBoard_Read(wCurrentScreen) == SCREEN_GAME;
}

void NxGameBoy_Save(void)
{
    if (!NxGameBoy_CanPause())
        return;
    S.phase = NX_GB_SAVING, S.hidden = 0;
    GbBoard_Write(wInGameMenuIndex, 0xFF); /* (its menu puts a 1 as it opens) */
}

/* A battery's worth of the game's own, once it can be written and before the
 * game reads it. */
static void PutBattery(void)
{
    for (int i = 0; i < BATTERY; i++)
        GbBoard_Write((uint16_t)(SRAM + i), sBattery[i]);
}

/* From the title on, as its menus would: the table chosen and A pressed on it,
 * or "continue" and A. */
static unsigned LeaveTitle(void)
{
    static const uint8_t kKeys[] = {KEY_A, 0, 1 << 5, 0, KEY_A, 0, 1 << 7, 0, KEY_B, 0, KEY_SELECT, 0, KEY_START, 0};

    /* The buttons are the port's to set: the game has its own. */
    for (unsigned i = 0; i < sizeof(kKeys); i++)
        GbBoard_Write((uint16_t)(wKeyConfigs + i), kKeys[i]);
    /* It begins with the same numbers each time it is turned on, and counts on
     * the player's waits to be elsewhere in them. (Not a recorded game.) */
    if (!NxPlatform_Scripted() && !NxPlatform_Headless())
    {
        static uint32_t seed;
        unsigned modulus = GbBoard_Read(wRNGModulus);

        seed ^= (uint32_t)time(NULL) * 2654435761u ^ NxPlatform_FrameCount();
        for (int i = 0; i < RNG_VALUES && modulus > 0; i++)
        {
            seed = seed * 1664525u + 1013904223u;
            GbBoard_Write((uint16_t)(wRNGValues + i), (uint8_t)((seed >> 16) % modulus));
        }
    }
    if (S.resume)
    {
        GbBoard_Write(wTitleScreenGameStartCursorSelection, 1);
        GbBoard_Write(wTitlescreenContinuePromptAnimationFrame, 6);
        GbBoard_Write(wScreenState, STATE_CONTINUE);
        return KEY_A;
    }
    GbBoard_Write(wSelectedFieldIndex, (uint8_t)S.table);
    GbBoard_Write(wFieldSelectPressedButton, KEY_A);
    GbBoard_Write(wFieldSelectBlinkingBorderTimer, 1);
    GbBoard_Write(wCurrentScreen, SCREEN_FIELD_SELECT);
    GbBoard_Write(wScreenState, 2);
    return 0;
}

static void DropSound(void)
{
    static int16_t sound[2048 * 2];

    while (GbBoard_Audio(sound, 2048) == 2048)
        ;
}

/* One frame of the way from the start to the table. */
static void Load(void)
{
    static unsigned keys;
    int screen = GbBoard_Read(wCurrentScreen), state = GbBoard_Read(wScreenState);

    if (S.hidden == 0)
        keys = 0;
    if (screen < SCREEN_COPYRIGHT || (screen == SCREEN_COPYRIGHT && state < 2))
        PutBattery(); /* (nothing is written while it is off) */
    if (screen == SCREEN_COPYRIGHT)
        keys ^= KEY_A;
    else if (screen == SCREEN_TITLE && state == 1)
        keys = LeaveTitle();
    else if (screen == SCREEN_TITLE && state == STATE_CONTINUE)
        keys ^= KEY_A;
    else
        keys = 0;
    GbBoard_Frame(keys, &S.board);
    DropSound();
    if (GbBoard_Read(wCurrentScreen) == SCREEN_GAME && GbBoard_Read(wScreenState) == STATE_BALL)
        S.phase = NX_GB_PLAYING;
    /* (A saved game that is not good leaves the title for its next menu.) */
    if (screen == SCREEN_TITLE && state > STATE_CONTINUE)
        S.phase = NX_GB_FAILED;
}

/* One frame of the way to the game's own save. */
static void Leave(void)
{
    int menu = GbBoard_Read(wInGameMenuIndex);
    bool even = S.hidden % 4 < 2; /* (a key counts as it is pressed) */
    unsigned keys;

    if (menu == 1 || menu == 0)
    {
        GbBoard_Write(wInGameMenuIndex, 0); /* its first line: save */
        keys = even ? KEY_A : 0;
    }
    else if (GbBoard_Read(wScreenState) == STATE_BALL && GbBoard_Read(hWY) != LIST_ROW)
        /* (Not until a place is chosen, with A, as a game begins.) */
        keys = !even ? 0 : S.hidden % 64 < 48 ? KEY_START : KEY_A;
    else /* what a ball scored, or a list: gone through first */
        keys = even ? KEY_A : 0;
    GbBoard_Frame(keys, &S.board);
    DropSound();
    if (GbBoard_Read(wCurrentScreen) == SCREEN_TITLE)
        S.phase = NX_GB_SAVED;
    else if (GbBoard_Read(wCurrentScreen) == SCREEN_SCORES)
        S.phase = NX_GB_ASKING;
}

/* PINBALL_GB_WRITE="FRAME:ADDRESS=VALUE,..." (hexadecimal but the frame, which
 * counts from the game's first): situations forced, to look at them. */
static void DebugWrites(void)
{
    static const char *next;
    static bool parsed;
    char *end;

    if (!parsed)
        parsed = true, next = getenv("PINBALL_GB_WRITE");
    while (next != NULL && *next != 0 && strtoul(next, &end, 10) <= S.frames && *end == ':')
    {
        unsigned long at = strtoul(end + 1, &end, 16);

        if (*end == '=')
            GbBoard_Write((uint16_t)at, (uint8_t)strtoul(end + 1, &end, 16));
        next = *end == ',' ? end + 1 : NULL;
    }
}

static void Play(unsigned table, unsigned menu)
{
    int screen = GbBoard_Read(wCurrentScreen), state = GbBoard_Read(wScreenState), stage;
    unsigned keys = table & ~KEY_START;
    bool shown = S.board.table || S.white;

    S.frames++;
    DebugWrites();

    if (screen == SCREEN_SCORES)
        /* (Not to its printer, nor to erase them.) */
        keys = menu & (state >= STATE_BROWSE ? KEY_A | KEY_B : KEY_A | KEY_B | KEY_CROSS);
    else if (S.phase == NX_GB_ASKING)
        keys = menu & (KEY_A | KEY_CROSS);
    else if (state >= STATE_BONUS)
        keys |= menu & KEY_A;
    GbBoard_Frame(keys, &S.board);

    screen = GbBoard_Read(wCurrentScreen), state = GbBoard_Read(wScreenState), stage = GbBoard_Read(wCurrentStage);
    S.white = shown && !S.board.table && screen == SCREEN_GAME && state != STATE_BALL && stage <= 5;
    if (screen == SCREEN_TITLE)
        S.phase = NX_GB_OVER;
    else if (screen == SCREEN_SCORES || GbBoard_Read(hWY) == LIST_ROW)
        S.phase = NX_GB_ASKING;
    else
        S.phase = NX_GB_PLAYING;
}

NxGameBoyPhase NxGameBoy_Frame(unsigned table, unsigned menu)
{
    NxGameBoyPhase before = S.phase;

    if (!S.open)
        return S.phase;
    if (S.phase == NX_GB_LOADING || S.phase == NX_GB_SAVING)
    {
        for (int i = 0; i < HIDDEN && S.phase == before; i++, S.hidden++)
            before == NX_GB_LOADING ? Load() : Leave();
        if (S.phase == before && S.hidden > HIDDEN_MOST)
            S.phase = before == NX_GB_LOADING ? NX_GB_FAILED : NX_GB_PLAYING;
        if (before == NX_GB_LOADING && S.phase == NX_GB_LOADING)
            return S.phase;
        if (S.phase != before)
            S.hidden = 0;
    }
    else if (S.phase == NX_GB_PLAYING || S.phase == NX_GB_ASKING)
        Play(table, menu);
    if (S.phase != NX_GB_FAILED && !sPosing)
        FollowBattery(S.phase == NX_GB_SAVED || S.phase == NX_GB_OVER);
    return S.phase;
}
