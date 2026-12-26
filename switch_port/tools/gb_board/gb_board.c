#include "gb_board.h"
#include "gb_physics.h"

#include <fcntl.h>
#include <mgba/core/blip_buf.h>
#include <mgba/core/core.h>
#include <mgba/core/log.h>
#include <mgba/internal/gb/gb.h>
#include <mgba/internal/gb/io.h>
#include <mgba/internal/sm83/sm83.h>
#include <mgba-util/vfs.h>
#include <stdlib.h>
#include <string.h>

/* The ROM's addresses, by pret/pokepinball's names (its pokepinball.sym). */
enum
{
    ROM_Sentinel = 0x0100, /* the entry point: never run again */
    ROM_LoadVideoData = 0x06A4,
    ROM_ClearSpriteBuffer = 0x0916,
    ROM_LoadStageData = 0x66C2, /* bank 3 */
    ROM_DrawSpritesForStage = 0x44B7, /* bank 2 */
    wSpriteBuffer = 0xD000,
    wCurrentStage = 0xD4AC,
    wBallXPos = 0xD4B3,
    wBallYPos = 0xD4B5,
    wPinballIsVisible = 0xD548,
    wSCX = 0xD7AB,
    wPendingQueue = 0xD7FB, /* wd7fb, wd7fc: what is left to copy to VRAM */
    wAudioEngineEnabled = 0xD85D,
    wTimerActive = 0xD57D,
    wCurrentScreen = 0xD8F1,
    wScreenState = 0xD8F2,
    hLCDC = 0xFF9E,
    hSCY = 0xFFA0,
    hSCX = 0xFFA1,
    hWY = 0xFFA6,
    hLoadedROMBank = 0xFFF8,
    MBC5RomBank = 0x2000,
    SCREEN_PINBALL_GAME = 4,
    STATE_PLAY = 2, /* GameScreenFunction_HandleBallPhysics; then HandleBallLoss, EndBall */
    STATE_END = 4,
};

/* One half's video memory, from either machine. */
typedef struct
{
    const uint8_t *vram; /* both banks */
    const uint16_t *palette;
    const uint8_t *oam;
    uint8_t lcdc;
    int scx, scy; /* the sprites are placed by them, not the table */
} Half;

bool gGbBoardMusicRuns, gGbBoardPhysics;

static struct mCore *sGame, *sCopy;
static color_t sGameVideo[GB_SCREEN_H][GB_SCREEN_W], sCopyVideo[GB_SCREEN_H][GB_SCREEN_W];
static void *sState;
static uint16_t sPixels[GB_TABLE_H][GB_TABLE_W], sUnder[GB_TABLE_H][GB_TABLE_W];
static uint8_t sOver[GB_TABLE_H][GB_TABLE_W];
static int sStage = -1; /* the half on show; the game's own changes a frame before */
static unsigned sKeys;  /* the last frame's */

/* What moves by itself as a half is drawn: kept from a copy to the next while
 * the ball is in the other. */
static const struct
{
    uint16_t address;
    uint8_t stage, size;
} kIdle[] = {
    {0xD4CD, 0, 9}, /* wVoltorb1Animation to wVoltorb3Animation */
    {0xD504, 0, 3}, /* wStaryuAnimation */
};
static uint8_t sIdle[2][9];
static int sIdleStage = -1; /* whose they are */

/* What LoadVideoData leaves for a half: tiles, maps and colours straight from
 * the ROM, the same every time, and nine tenths of the work of a load. It is
 * run once for each half; from then on what it wrote is put there. */
typedef struct
{
    bool known;
    uint16_t list; /* what it was given to load (hl) */
    uint8_t vram[GB_SIZE_VRAM], wrote[GB_SIZE_VRAM]; /* wrote: 0xFF where it did */
    uint16_t palette[64];
    bool wrotePalette[64];
    uint16_t af, bc, de, hl; /* as it returns */
} VideoData;

static VideoData sVideoData[6]; /* by wCurrentStage */

static void Quiet(struct mLogger *logger, int category, enum mLogLevel level, const char *format, va_list args)
{
    (void)logger, (void)category, (void)level, (void)format, (void)args;
}

static struct mLogger sLogger = {.log = Quiet};

static void CloseCore(struct mCore **core)
{
    if (*core)
    {
        mCoreConfigDeinit(&(*core)->config);
        (*core)->deinit(*core);
    }
    *core = NULL;
}

static struct mCore *OpenCore(const char *rom, color_t *video)
{
    struct mCore *core = mCoreFind(rom);

    if (!core || !core->init(core))
        return NULL;
    mCoreInitConfig(core, NULL);
    mCoreConfigSetValue(&core->config, "gb.model", "CGB");
    core->setVideoBuffer(core, video, GB_SCREEN_W);
    if (!mCoreLoadFile(core, rom))
    {
        CloseCore(&core);
        return NULL;
    }
    core->reset(core);
    return core;
}

bool GbBoard_Open(const char *romPath, const char *savePath, unsigned sampleRate)
{
    mLogSetDefaultLogger(&sLogger);
    memset(sVideoData, 0, sizeof(sVideoData)); /* (of the ROM before, if any) */
    sGame = OpenCore(romPath, &sGameVideo[0][0]);
    sCopy = OpenCore(romPath, &sCopyVideo[0][0]);
    if (!sGame || !sCopy)
    {
        GbBoard_Close();
        return false;
    }
    if (savePath)
    {
        struct VFile *save = VFileOpen(savePath, O_CREAT | O_RDWR);
        if (save)
            sGame->loadSave(sGame, save), sGame->reset(sGame);
    }
    for (int i = 0; i < 2; i++)
        blip_set_rates(sGame->getAudioChannel(sGame, i), sGame->frequency(sGame), sampleRate);
    sState = calloc(1, sGame->stateSize(sGame));
    if (!sState)
        GbBoard_Close();
    return sState != NULL;
}

void GbBoard_Close(void)
{
    if (sGame)
        GbPhysics_Set(sGame, false);
    CloseCore(&sGame);
    CloseCore(&sCopy);
    free(sState);
    sState = NULL;
}

uint8_t GbBoard_Read(uint16_t address)
{
    return sGame->busRead8(sGame, address);
}

void GbBoard_Write(uint16_t address, uint8_t value)
{
    sGame->busWrite8(sGame, address, value);
}

static VideoData *sNoting; /* the one being run */
static void (*sStore)(struct SM83Core *, uint16_t, int8_t);

static void NoteStore(struct SM83Core *cpu, uint16_t address, int8_t value)
{
    const struct GBVideo *video = &((struct GB *)cpu->master)->video;

    if (address >= GB_BASE_VRAM && address < GB_BASE_EXTERNAL_RAM)
        sNoting->wrote[video->vramCurrentBank * GB_SIZE_VRAM_BANK0 + address - GB_BASE_VRAM] = 0xFF;
    else if (address == GB_BASE_IO + GB_REG_BCPD)
        sNoting->wrotePalette[video->bcpIndex >> 1] = true;
    else if (address == GB_BASE_IO + GB_REG_OCPD)
        sNoting->wrotePalette[32 + (video->ocpIndex >> 1)] = true;
    sStore(cpu, address, value);
}

/* The copy is at the start of LoadVideoData: takes it to its end. */
static bool LoadVideo(unsigned *steps)
{
    struct SM83Core *cpu = sCopy->cpu;
    struct GBVideo *video = &((struct GB *)sCopy->board)->video;
    uint16_t sp = cpu->sp, back = sCopy->busRead8(sCopy, sp) | sCopy->busRead8(sCopy, sp + 1) << 8;
    VideoData *data = &sVideoData[cpu->a];

    if (!data->known || data->list != cpu->hl)
    {
        memset(data, 0, sizeof(*data));
        data->list = cpu->hl;
        sNoting = data, sStore = cpu->memory.store8;
        cpu->memory.store8 = NoteStore;
        for (unsigned i = 0; i < 1000000 && !data->known; i++, ++*steps)
        {
            sCopy->step(sCopy);
            data->known = cpu->pc == back && cpu->sp == (uint16_t)(sp + 2);
        }
        cpu->memory.store8 = sStore;
        memcpy(data->vram, video->vram, sizeof(data->vram));
        memcpy(data->palette, video->palette, sizeof(data->palette));
        data->af = cpu->af, data->bc = cpu->bc, data->de = cpu->de, data->hl = cpu->hl;
        return data->known;
    }
    for (int i = 0; i < GB_SIZE_VRAM; i++)
        video->vram[i] = (video->vram[i] & ~data->wrote[i]) | (data->vram[i] & data->wrote[i]);
    for (int i = 0; i < 64; i++)
        if (data->wrotePalette[i])
            video->palette[i] = data->palette[i];
    cpu->af = data->af, cpu->bc = data->bc, cpu->de = data->de, cpu->hl = data->hl;
    cpu->sp = sp + 2;
    cpu->pc = back;
    cpu->memory.setActiveRegion(cpu, back);
    return true;
}

/* Runs one of the game's routines in the copy, to its end. */
static bool Call(unsigned bank, uint16_t address, unsigned *steps)
{
    struct SM83Core *cpu = sCopy->cpu;

    sCopy->busWrite8(sCopy, hLoadedROMBank, bank);
    sCopy->busWrite8(sCopy, MBC5RomBank, bank);
    cpu->sp -= 2;
    sCopy->busWrite8(sCopy, cpu->sp, ROM_Sentinel & 0xFF);
    sCopy->busWrite8(sCopy, cpu->sp + 1, ROM_Sentinel >> 8);
    cpu->halted = false;
    cpu->pc = address;
    cpu->memory.setActiveRegion(cpu, address);
    for (unsigned i = 0; i < 1000000; i++, ++*steps)
    {
        if (cpu->pc == ROM_Sentinel)
            return true;
        /* (With the stack out of its place the game is starting again, over its own
         * variables: what is loaded then is not to be kept.) */
        if (cpu->pc == ROM_LoadVideoData && cpu->a < sizeof(sVideoData) / sizeof(sVideoData[0]) && cpu->sp < GB_BASE_OAM)
        {
            if (!LoadVideo(steps))
                return false;
            continue;
        }
        sCopy->step(sCopy);
    }
    return false;
}

/* Loads the half the ball is not in. */
static bool LoadOther(int other, unsigned *steps)
{
    if (!sGame->saveState(sGame, sState) || !sCopy->loadState(sCopy, sState))
        return false;
    sCopy->busWrite8(sCopy, wCurrentStage, other);
    sCopy->busWrite8(sCopy, wPinballIsVisible, 0);
    sCopy->busWrite8(sCopy, wSCX, 0);
    sCopy->busWrite8(sCopy, hSCX, 0);
    sCopy->busWrite8(sCopy, hSCY, 0);
    /* (Func_1129: what the live half was about to copy is not for this one.) */
    sCopy->busWrite8(sCopy, wPendingQueue + 1, sCopy->busRead8(sCopy, wPendingQueue));
    /* With the LCD off there is no waiting for the vertical blank. */
    sCopy->busWrite8(sCopy, hLCDC, sCopy->busRead8(sCopy, hLCDC) & 0x7F);
    sCopy->busWrite8(sCopy, 0xFF00 + GB_REG_LCDC, sCopy->busRead8(sCopy, hLCDC));
    if (!Call(3, ROM_ClearSpriteBuffer, steps) || !Call(3, ROM_LoadStageData, steps))
        return false;
    for (unsigned i = 0; i < 2 && sIdleStage == other; i++)
        for (int j = 0; j < kIdle[i].size && kIdle[i].stage == other; j++)
            sCopy->busWrite8(sCopy, kIdle[i].address + j, sIdle[i][j]);
    sCopy->busWrite8(sCopy, wTimerActive, 0); /* the live half has it */
    if (!Call(2, ROM_DrawSpritesForStage, steps))
        return false;
    for (unsigned i = 0; i < 2; i++)
        for (int j = 0; j < kIdle[i].size; j++)
            sIdle[i][j] = sCopy->busRead8(sCopy, kIdle[i].address + j);
    sIdleStage = other;
    return true;
}

static uint32_t Colour(uint16_t c)
{
    unsigned r = c & 31, g = c >> 5 & 31, b = c >> 10 & 31;

    return 0xFF000000u | (r << 3 | r >> 2) << 16 | (g << 3 | g >> 2) << 8 | (b << 3 | b >> 2);
}

static int TilePixel(const uint8_t *tile, int x, int y)
{
    return (tile[y * 2] >> (7 - x) & 1) | (tile[y * 2 + 1] >> (7 - x) & 1) << 1;
}

/* The background's pixel (x, y): its colour, and in *over what a sprite needs
 * to know: bits 0-1 the colour's number, bit 7 the tile's priority. */
static uint16_t Background(const Half *h, int x, int y, uint8_t *over)
{
    unsigned map = (h->lcdc & 0x08 ? 0x1C00 : 0x1800) + (y >> 3 & 31) * 32 + (x >> 3 & 31);
    uint8_t id = h->vram[map], attr = h->vram[0x2000 + map];
    const uint8_t *tile = h->vram + (attr & 0x08 ? 0x2000 : 0) + (h->lcdc & 0x10 ? id * 16 : 0x1000 + (int8_t)id * 16);
    int c = TilePixel(tile, attr & 0x20 ? 7 - (x & 7) : x & 7, attr & 0x40 ? 7 - (y & 7) : y & 7);

    *over = c | (attr & 0x80);
    return h->palette[(attr & 7) * 4 + c];
}

/* A half's own rows of the picture, from..to; at: where the half's row 0 is. */
static void DrawHalf(const Half *h, int from, int to, int at)
{
    for (int y = from; y < to; y++)
        for (int x = 0; x < GB_TABLE_W; x++)
            sPixels[y][x] = sUnder[y][x] = Background(h, x, y - at, &sOver[y][x]);
}

/* A half's sprites, in the rows from..to of the picture: the live half's go on
 * past it (the ball between the two), the other's do not. timer: the first four
 * are the clock's digits, which each half has at its top: here the table's. */
static void DrawSprites(const Half *h, int from, int to, int at, bool timer)
{
    int height = h->lcdc & 0x04 ? 16 : 8;

    if (!(h->lcdc & 0x02))
        return;
    for (int i = 39; i >= 0; i--) /* the first is on top */
    {
        const uint8_t *s = h->oam + i * 4;
        const uint8_t *tile = h->vram + (s[3] & 0x08 ? 0x2000 : 0) + (height == 16 ? s[2] & 0xFE : s[2]) * 16;
        int left = (s[1] - 8 + h->scx) & 0xFF, top = s[0] - 16 + h->scy + (timer && i < 4 ? 0 : at);

        if (s[0] == 0 || s[0] >= 160)
            continue;
        for (int row = 0; row < height; row++)
            for (int col = 0; col < 8; col++)
            {
                int y = top + row, x = (left + col) & 0xFF;
                int c = TilePixel(tile, s[3] & 0x20 ? 7 - col : col, s[3] & 0x40 ? height - 1 - row : row);

                if (c == 0 || x >= GB_TABLE_W || y < from || y >= to)
                    continue;
                if ((h->lcdc & 1) && (sOver[y][x] & 3) && ((sOver[y][x] | s[3]) & 0x80))
                    sPixels[y][x] = sUnder[y][x]; /* (it hides the later ones there all the same) */
                else
                    sPixels[y][x] = h->palette[32 + (s[3] & 7) * 4 + c];
            }
    }
}

static Half Live(void)
{
    /* (Not the register: the bar at the foot is drawn from other tiles, by an
     * interrupt on its first line that leaves it changed.) */
    struct GB *gb = sGame->board;

    return (Half){gb->video.vram, gb->video.palette, gb->video.oam.raw, GbBoard_Read(hLCDC),
                  gb->memory.io[GB_REG_SCX], (int8_t)gb->memory.io[GB_REG_SCY]};
}

static bool Playing(void)
{
    int stage = GbBoard_Read(wCurrentStage), state = GbBoard_Read(wScreenState);

    return GbBoard_Read(wCurrentScreen) == SCREEN_PINBALL_GAME && state >= STATE_PLAY && state <= STATE_END
           && (stage <= 1 || stage == 4 || stage == 5);
}

static bool LcdOn(void)
{
    return (((struct GB *)sGame->board)->memory.io[GB_REG_LCDC] & 0x80) != 0;
}

/* Emulates on to where the ball is in the half it went to. The game stops for
 * 16 frames to load it, with the screen blank; here both are on show and there
 * is nothing to wait for. Neither the music nor the keys see them go by. */
static unsigned FinishChange(void)
{
    static int16_t dropped[2048 * 2];
    uint8_t from = GbBoard_Read(wBallYPos + 1);
    unsigned frames = 0;

    if (!gGbBoardMusicRuns)
        GbBoard_Write(wAudioEngineEnabled, 0);
    sGame->setKeys(sGame, sKeys);
    while (frames < 60 && (!LcdOn() || abs(GbBoard_Read(wBallYPos + 1) - from) < 64))
    {
        sGame->runFrame(sGame), frames++;
        while (GbBoard_Audio(dropped, 2048) == 2048)
            ;
    }
    if (!gGbBoardMusicRuns)
        GbBoard_Write(wAudioEngineEnabled, 1);
    return frames;
}

unsigned GbBoard_Compare(const GbBoard *b, int box[4])
{
    int at = b->stage & 1 ? GB_HALF : 0, scx = GbBoard_Read(0xFF00 + GB_REG_SCX), scy = (int8_t)GbBoard_Read(0xFF00 + GB_REG_SCY);
    unsigned wrong = 0;

    box[0] = box[1] = 999, box[2] = box[3] = -1;
    for (int y = 0; y < GB_SCREEN_H && y < b->panelY; y++)
        for (int x = 0; x < GB_SCREEN_W; x++)
        {
            int row = y + scy + at, col = x + scx;
            if (row >= at && row < (at ? GB_TABLE_H : GB_HALF) && col >= 0 && col < GB_TABLE_W)
            {
                /* (Not the clock, which is at the table's top here.) */
                if (!(at && y < 16 && x >= 127 && GbBoard_Read(wTimerActive)) && b->picture[row][col] != b->screen[y][x])
                {
                    wrong++;
                    box[0] = x < box[0] ? x : box[0], box[1] = y < box[1] ? y : box[1];
                    box[2] = x > box[2] ? x : box[2], box[3] = y > box[3] ? y : box[3];
                }
            }
        }
    return wrong;
}

/* The game fades to white the half it has: the other's colours as far on. Each
 * has a black, so that the darkest there is says how far. */
static const uint16_t *Faded(const uint16_t *live, const uint16_t *other)
{
    static uint16_t faded[64];
    int white = 31;

    for (int i = 0; i < 32; i++)
    {
        int r = live[i] & 31, g = live[i] >> 5 & 31, b = live[i] >> 10 & 31;
        int most = r > g ? r : g;
        most = most > b ? most : b;
        white = most < white ? most : white;
    }
    if (white == 0)
        return other;
    for (int i = 0; i < 64; i++)
    {
        faded[i] = 0;
        for (int shift = 0; shift < 15; shift += 5)
        {
            int c = other[i] >> shift & 31;
            faded[i] |= (c + (31 - c) * white / 31) << shift;
        }
    }
    return faded;
}

/* The window's first rows as the bar has them: its tiles are those of the
 * register as the frame leaves it (Live). */
static void DrawBar(uint32_t bar[GB_BAR][GB_SCREEN_W])
{
    struct GB *gb = sGame->board;
    uint8_t lcdc = gb->memory.io[GB_REG_LCDC], over;
    int left = gb->memory.io[GB_REG_WX] - 7;
    Half window = {.vram = gb->video.vram, .palette = gb->video.palette, .lcdc = (lcdc & 0x10) | (lcdc & 0x40 ? 0x08 : 0)};

    for (int y = 0; y < GB_BAR; y++)
        for (int x = 0; x < GB_SCREEN_W; x++)
            bar[y][x] = x < left ? 0xFF000000u : Colour(Background(&window, x - left, y, &over));
}

/* The sprites start with the clock: four digits in a row (DrawTimer). */
static bool Clock(const uint8_t *oam)
{
    for (int i = 1; i < 4; i++)
        if (oam[i * 4] != oam[0] || oam[i * 4 + 1] != oam[1] + i * 8)
            return false;
    return GbBoard_Read(wTimerActive) != 0;
}

void GbBoard_Frame(unsigned keys, GbBoard *out)
{
    struct GB *copy = sCopy->board;
    Half live, other;
    uint8_t sprites[160];
    int stage;

    GbPhysics_Set(sGame, gGbBoardPhysics);
    out->skipped = out->copySteps = 0;
    if (out->table && Playing() && GbBoard_Read(wCurrentStage) == (sStage ^ 1))
        out->skipped = FinishChange(), sStage ^= 1;
    sKeys = keys;
    sGame->setKeys(sGame, keys);
    sGame->runFrame(sGame);

    for (int y = 0; y < GB_SCREEN_H; y++)
        for (int x = 0; x < GB_SCREEN_W; x++)
        {
            uint32_t c = sGameVideo[y][x];
            out->screen[y][x] = 0xFF000000u | (c & 0xFF) << 16 | (c & 0xFF00) | (c >> 16 & 0xFF);
        }
    stage = GbBoard_Read(wCurrentStage);
    if (!out->table || stage != (sStage ^ 1)) /* (a change seen now is still to be shown) */
        sStage = stage;
    out->stage = stage = sStage;
    out->table = Playing() && LcdOn();
    if (!out->table)
        return;
    out->panelY = GbBoard_Read(0xFF00 + GB_REG_WY);
    DrawBar(out->bar);
    out->ballVisible = GbBoard_Read(wPinballIsVisible) != 0;
    out->ballX = GbBoard_Read(wBallXPos + 1) + GbBoard_Read(wBallXPos) / 256.0f;
    out->ballY = GbBoard_Read(wBallYPos + 1) + GbBoard_Read(wBallYPos) / 256.0f + (stage & 1 ? GB_HALF : 0);

    if (!LoadOther(stage ^ 1, &out->copySteps))
    {
        out->table = false;
        return;
    }
    live = Live();
    for (int i = 0; i < 160; i++)
        sprites[i] = sCopy->busRead8(sCopy, wSpriteBuffer + i);
    other = (Half){copy->video.vram, Faded(live.palette, copy->video.palette), sprites, live.lcdc, 0, 0};
    DrawHalf(stage & 1 ? &other : &live, 0, GB_HALF, 0);
    DrawHalf(stage & 1 ? &live : &other, GB_HALF, GB_TABLE_H, GB_HALF);
    if (stage & 1)
        DrawSprites(&other, 0, GB_HALF, 0, false);
    else
        DrawSprites(&other, GB_HALF, GB_TABLE_H, GB_HALF, false);
    DrawSprites(&live, 0, GB_TABLE_H, stage & 1 ? GB_HALF : 0, Clock(live.oam));
    for (int y = 0; y < GB_TABLE_H; y++)
        for (int x = 0; x < GB_TABLE_W; x++)
            out->picture[y][x] = Colour(sPixels[y][x]);
}

int GbBoard_Audio(int16_t *out, int max)
{
    struct blip_t *left = sGame->getAudioChannel(sGame, 0), *right = sGame->getAudioChannel(sGame, 1);
    int n = blip_samples_avail(left);

    if (n > max)
        n = max;
    blip_read_samples(left, out, n, 1);
    blip_read_samples(right, out + 1, n, 1);
    return n;
}
