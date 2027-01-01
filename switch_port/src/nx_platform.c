/*
 * System services for the Switch port and its Linux test build: logging,
 * input, the save file, video and audio output, and the per-frame loop.
 * Both builds use SDL2 (switch-sdl2 on Switch); what differs is behind
 * __SWITCH__. Debug files in the data folder, as in the 3DS port:
 *   input_script.txt  "<frame> <KEY+KEY|->" lines, scripted input (LOOKUP and
 *                     LOOKDOWN: the right stick, or R and F, held)
 *   dump_frames.txt   frame numbers to save as frame_NNNNN.bmp (the GBA
 *                     picture) and screen_NNNNN.bmp (the screen as shown)
 *   log.txt           written by the port
 * Linux only (environment): PINBALL_DATA_DIR, PINBALL_OLD_DATA_DIR (the folder
 * to copy when PINBALL_DATA_DIR is missing; also Windows), PINBALL_HEADLESS=1 (hidden
 * window, no audio, no frame pacing), PINBALL_EXIT_FRAME=N (quit after
 * frame N), PINBALL_SIZE=WxH (the screen's size, default 1280x720),
 * PINBALL_KEYBOARD=1 (the first run names the keys, as without a controller),
 * PINBALL_PAD=xbox, ps3, ps4 or ps5 (the buttons named and set as those
 * controllers have them, without one).
 * Android (NX_PHONE, android_port/): OpenGL ES 3.2, data in the app's
 * folder on shared storage, bundled files from the APK's assets, touch
 * controls (nx_touch.c), the Back key as B (the options on a board).
 * Input scripts can touch too: "<frame> TOUCH <id> down|move|up <x> <y>",
 * x and y from 0 to 1 across the picture; and turn the mouse's wheel:
 * "<frame> WHEEL <notches>" (up is more than 0).
 *
 * macOS (NX_MACOS, macos_port/): the desktop game, on OpenGL 4.1 core; data in
 * ~/Library/Application Support, the ROM chosen in the system's open panel, the
 * full screen the system's own.
 *
 * Video is OpenGL 4.3 core (4.1 on macOS, ES 3.2 on Android, deko3d on the
 * Switch): each frame is drawn into an output framebuffer
 * the screen's size (1920x1080 docked, 1280x720 handheld on Switch): the 3D
 * table (src/nx_table.c, which renders and post-processes on its own) or the
 * GBA picture scaled, then the options menu (src/fe_options.c) when open; it
 * is dumped when asked, and shown. While the menu is open the game waits in
 * NxPlatform_EndFrame.
 */
#include <SDL.h>
#include <errno.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef __SWITCH__
#include <switch.h>
#include <arpa/inet.h>
#include "nx_audio_switch.h"
#endif
#if defined(NX_XDG_DATA) || defined(NX_MACOS)
#include <pwd.h>
#endif
#ifdef NX_MACOS
#include "nx_macos.h"
#endif

#include "fe_addon.h"
#include "fe_draw.h"
#include "fe_first_run.h"
#include "fe_gameboy.h"
#include "nx_gameboy.h"
#include "fe_intro.h"
#include "fe_menu.h"
#include "fe_options.h"
#include "fe_text.h"
#include "fe_board.h"
#include "fe_quit.h"
#include "fe_guide.h"
#include "nx_file.h"
#include "nx_gfx.h"
#ifndef __SWITCH__
#include "nx_gl.h"
#endif
#include "nx_profile.h"
#include "nx_room.h"
#include "fe_collection.h"
#include "fe_update.h"
#include "fe_unlock.h"
#include "nx_scripts.h"
#include "nx_models.h"
#include "nx_models_get.h"
#include "nx_platform.h"
#include "nx_product.h"
#include "nx_update.h"
#include "nx_rom.h"
#ifdef ONLINE
#include "online_client_game.h"
#include "online_http.h"
#endif
#include "nx_rumble.h"
#include "nx_settings.h"
#include "nx_sockets.h"
#include "nx_sfx.h"
#include "nx_music.h"
#include "nx_gb_cries.h"
#include "nx_table.h"
#include "nx_classic.h"
#include "nx_orient.h"
#include "nx_screen_rotation.h"
#include "nx_touch.h"
#include "nx_fold.h"
#ifdef NX_PHONE
#include "nx_android.h"
#endif

#define AUDIO_RATE 42060 /* 701 mixer samples per frame at 60 Hz */
#ifdef __SWITCH__
/* (nx_audio_switch.c holds no buffers of its own beyond this queue, where
 * SDL's device held two of 1024 samples more: the same latency.) */
#define AUDIO_MAX_QUEUED_FRAMES 8
#else
#define AUDIO_MAX_QUEUED_FRAMES 6
#endif
/* Mixer frames kept queued ahead of the device: it starts once that many
 * are in, and the rate is nudged (up to AUDIO_RATE_NUDGE) to hold it there,
 * so the video and audio clocks drifting apart or a late frame don't empty
 * the queue (a gap of silence: the small stutters heard on hardware). */
#ifdef __SWITCH__
#define AUDIO_TARGET_FRAMES 5
#else
#define AUDIO_TARGET_FRAMES 3
#endif
#define AUDIO_RATE_NUDGE 0.005f
/* The device's own rate (the Switch mixes at 48 kHz): the game's 42060 Hz
 * are converted here, by a windowed sinc (AUDIO_TAPS taps, AUDIO_PHASES
 * phases), rather than by SDL's converter, which left a grit over the
 * sound on hardware. */
#define AUDIO_OUT_RATE 48000
#define AUDIO_TAPS 16
#define AUDIO_PHASES 256
#define FRAME_SECONDS (1.0 / 60.0)

/* GBA KEYINPUT bits. */
enum
{
    GBA_A = 1 << 0,
    GBA_B = 1 << 1,
    GBA_SELECT = 1 << 2,
    GBA_START = 1 << 3,
    GBA_RIGHT = 1 << 4,
    GBA_LEFT = 1 << 5,
    GBA_UP = 1 << 6,
    GBA_DOWN = 1 << 7,
    GBA_R = 1 << 8,
    GBA_L = 1 << 9,
    /* (The port's own, NX_KEY_*: nx_platform.h.) */
};

static char sDataDir[512];
#ifdef __SWITCH__
static bool sRomfs;
#endif
static FILE *sLog;
static bool sHeadless;
static uint32_t sExitFrame;
static void StepSweep(void);
static uint32_t sFrameCount;
static int sArgc;
static char **sArgv;
static const char *sScriptName = "input_script.txt";
static bool sGfxBench; /* gfxbench=1 */
/* trace=1 (NxPlatform_Trace): this frame's sections, and how many frames
 * more get a line whatever their time. */
static struct
{
    bool on;
    unsigned window, count;
    float audio; /* the audio queue's fill at this frame's audio, in frames (least of the frame) */
    struct
    {
        const char *name;
        uint32_t us;
    } sections[24];
} sTrace = {.audio = 1e9f};
static const char *sGameBoyRom;
#ifdef ROM_IMPORT
static const char *sRomPath; /* rom=PATH: the player's ROM, for the first run */
static const char *sModelsUrl, *sModelsGbUrl; /* models_url=, models_gb_url=URL: the models from another place, to test it */
#endif
static bool sNoSave;   /* save=0: the save file neither read nor written */
static bool sPlayerScript; /* the player's input script drives this run */
static FILE *sWav;     /* wav=1: the mixer's output kept in audio.wav */
static bool sAudioLog; /* audiolog=1: the sound driver's events in the log */
static bool sRumbleLog; /* rumblelog=1: the rumble's changes in the log (nx_rumble.c) */
static uint32_t sWavBytes;
/* The audio queue each profile window: frames dropped (queue full), frames
 * queued when it was nearly empty (the device about to starve), and the
 * least it held, in mixer frames. */
static struct
{
    unsigned dropped, low;
    uint32_t least;
} sAudioStats = {0, 0, UINT32_MAX};
#ifdef __SWITCH__
static int sNxlinkSocket = -1; /* netloaded: the log also goes to nxlink */
#endif

static SDL_Window *sWindow; /* Linux: the GL window (the Switch draws to its screen through deko3d) */
#ifndef __SWITCH__
static SDL_GLContext sGl;
#endif
static bool sGfxReady, sVideoReady; /* what draws, and what draws the game */
static int sWidth = 1280, sHeight = 720;
/* The output framebuffer (the screen's size) and the GBA picture's texture. */
static NxGfxTexture *sOutTex, *sGbaTex;
static NxGfxTexture *sOut; /* this frame's picture: sOutTex, or the screen (PickOutput) */
static uint32_t sGbaPixels[NX_FRAME_STRIDE * NX_GBA_HEIGHT];
static int sOutWidth, sOutHeight;
static const NxBoardFrame *sBoardFrame;
static const NxTableState *sTableState;
static const NxClassicFrame *sClassicFrame;
static bool sBlank;
/* Keys still held when the menu closed: kept from the game until released. */
static uint16_t sKeysMasked;
static SDL_AudioDeviceID sAudio;
static bool sAudioRunning; /* the device unpaused: the queue was filled once */
static int sAudioOutRate;  /* what the device opened at */
static float sSincTable[AUDIO_PHASES + 1][AUDIO_TAPS];
static SDL_GameController *sPads[8];
static int sPadStyle[8]; /* NX_PAD_* */

static uint8_t *sSram;
static uint32_t sSramSize;
static bool sSaveDirty;

static uint32_t sDumpFrames[4096];
static unsigned sDumpCount;

#define MAX_SCRIPT_STEPS 4096
static uint32_t sScriptFrame[MAX_SCRIPT_STEPS];
static uint16_t sScriptKeys[MAX_SCRIPT_STEPS];
static int8_t sScriptLook[MAX_SCRIPT_STEPS], sScriptZoom[MAX_SCRIPT_STEPS];
static unsigned sScriptSteps, sScriptNext;
static uint16_t sScriptHeld;
static int sScriptLookHeld; /* -1 up, 1 down the table */
static int sScriptZoomHeld; /* L3 -1, R3 1 */
static bool sGuideScripted; /* guide=1 */
/* Scripted fingers (TOUCH lines), and the wheel (its phase; y, the notches). */
#define SCRIPT_WHEEL (-1)
#define SCRIPT_KEY (-2) /* id: the SDL_Scancode */
#define MAX_SCRIPT_TOUCHES 1024
static struct
{
    uint32_t frame;
    int id, phase;
    float x, y;
} sScriptTouch[MAX_SCRIPT_TOUCHES];
static unsigned sScriptTouches, sScriptTouchNext;

/* The bridge's word on what the keys drive (NX_INPUT_*). */
static int sInputContext;
/* Where the picture sits on the screen (Present): fingers come in the
 * window's terms. */
static float sShownX, sShownY, sShownScale = 1;
static int sScreenW = 1, sScreenH = 1;
/* The picture's turn on the screen, quarter turns clockwise (nx_orient.h):
 * 0 through 3 on desktop; 0, 1 or 3 for a handheld Switch. Drawn upright
 * at the logical picture size, then turned onto the display. */
static int sTurns;
#ifndef __SWITCH__
static int sHostTurns = -1; /* PINBALL_TURN test override, otherwise use desktop settings */
#endif

/* A point on the screen (its pixels) in the picture's. */
static void ScreenToPicture(float sx, float sy, float *px, float *py)
{
    NxScreenRotation_ToPicture(sTurns, sWidth, sHeight, sShownX, sShownY, sShownScale, sx, sy, px, py);
}
static float sScreenPpi = 96;
/* The Back key (Android) and Escape: GoBack says what they are where. Gesture
 * navigation sends press and release together, so the key lasts a few frames
 * at least. */
static bool sBackHeld;
static uint16_t sBackKey;
static int sBackFrames;

#ifdef ROM_IMPORT
/* A recording being made (NxPlatform_RecordStart), and what it puts back. */
static struct
{
    bool on;
    bool quit;
    uint32_t last;
    uint32_t *picture;
    NxSettings settings;
    bool bigScreen;
    int width, height;
    float from, to;  /* the part of them all it is */
    uint64_t shown;  /* when what is shown last was */
    uint16_t keys;
    uint32_t screens; /* how many times, in all the recordings */
} sRecord;

static bool Recording(void)
{
    return sRecord.on;
}
#else
static bool Recording(void)
{
    return false;
}
#endif

/* ── Paths and log ────────────────────────────────────────────────────── */

static void MakeDirs(const char *path)
{
    char buf[640];

    snprintf(buf, sizeof(buf), "%s", path);
    for (char *p = buf + 1; *p; p++)
    {
        if (*p == '/' && p[-1] != ':')
        {
            *p = '\0';
            mkdir(buf, 0777);
            *p = '/';
        }
    }
    mkdir(buf, 0777);
}

static FILE *OpenData(const char *name, const char *mode)
{
    char path[640];

    snprintf(path, sizeof(path), "%s/%s", sDataDir, name);
    return fopen(path, mode);
}

#ifndef NX_PHONE
/* ── The old data folder's copy ──────────────────────────────────────────
 * The data folder took the game's public name (nx_product.h). When the new
 * folder does not exist yet and the old one does, the new one starts as a copy
 * of it: saves, settings, profile, the files made from the ROM, the models. The
 * old folder is only read, never moved or changed, so an older build goes on
 * finding everything where it was. The copy is made in NEW.copying and renamed
 * NEW once whole, with copied-from.txt in it: a copy cut short is never taken
 * for a finished one, is copied again over at the next start, and once NEW
 * has been played in it is never made again. A NEW that holds only the
 * program (a Switch player's .nro in sdmc:/switch/new-pokepinball) counts as
 * missing: the copy then goes into it, copied-from.txt last. (Android's folder
 * follows the app's id: an app cannot read another's, so there it is copied
 * by hand.) */

static bool CopyFileTo(const char *from, const char *to)
{
    FILE *in = fopen(from, "rb"), *out;
    static char buf[65536];
    size_t n;
    bool ok;

    if (in == NULL)
        return false;
    out = fopen(to, "wb");
    if (out == NULL)
    {
        fclose(in);
        return false;
    }
    while ((n = fread(buf, 1, sizeof(buf), in)) > 0)
        if (fwrite(buf, 1, n, out) != n)
            break;
    ok = !ferror(in) && !ferror(out) && feof(in);
    fclose(in);
    return fclose(out) == 0 && ok;
}

/* Links are not followed (FAT and Windows' folders have none to see). */
#if defined(_WIN32) || defined(__SWITCH__)
#define CopyStat stat
#else
#define CopyStat lstat
#endif

static bool IsProgram(const char *name)
{
    size_t n = strlen(name);

    return n > 4 && strcmp(name + n - 4, ".nro") == 0;
}

/* FROM's files and folders into TO (made if missing), the old logs left out.
 * A file that is gone by the time it is reached was not there; one that cannot
 * be read, or a tree too deep, fails the copy. */
static bool CopyTree(const char *from, const char *to, int depth)
{
    DIR *dir;
    struct dirent *entry;
    bool ok = true;

    if (depth > 16)
        return false;
    mkdir(to, 0777);
    dir = opendir(from);
    if (dir == NULL)
        return false;
    while ((entry = readdir(dir)) != NULL)
    {
        char src[1024], dst[1024];
        struct stat st;
        const char *name = entry->d_name;

        if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0)
            continue;
        /* The old build's logs (the Linux launcher's build.log too) stay with it;
         * a .nro put there is the program, not data. */
        if (depth == 0 && (strcmp(name, "log.txt") == 0 || strcmp(name, "build.log") == 0))
            continue;
        if (IsProgram(name))
            continue;
        if ((size_t)snprintf(src, sizeof(src), "%s/%s", from, name) >= sizeof(src)
            || (size_t)snprintf(dst, sizeof(dst), "%s/%s", to, name) >= sizeof(dst))
        {
            ok = false;
            continue;
        }
        if (CopyStat(src, &st) != 0)
            continue; /* gone since the folder was listed */
        if (S_ISDIR(st.st_mode))
            ok = CopyTree(src, dst, depth + 1) && ok;
        else if (S_ISREG(st.st_mode))
            ok = CopyFileTo(src, dst) && ok;
    }
    closedir(dir);
    return ok;
}

static bool IsDir(const char *path)
{
    struct stat st;

    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

/* Whether NEW, which exists, has never been played in: it holds nothing but
 * programs (.nro) and what a copy cut short left there (names OLD has), and no
 * copied-from.txt nor log.txt (the game writes that at every start). */
static bool OnlyProgram(const char *oldDir, const char *newDir)
{
    DIR *dir = opendir(newDir);
    struct dirent *entry;
    bool only = dir != NULL;

    while (only && (entry = readdir(dir)) != NULL)
    {
        char path[1024];
        struct stat st;
        const char *name = entry->d_name;

        if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0 || IsProgram(name))
            continue;
        snprintf(path, sizeof(path), "%s/%s", oldDir, name);
        only = strcmp(name, "copied-from.txt") != 0 && strcmp(name, "log.txt") != 0 && CopyStat(path, &st) == 0;
    }
    if (dir != NULL)
        closedir(dir);
    return only;
}

/* What happened, for the log (opened only once the folder is settled). */
static char sCopyNote[1200];
static bool sCopyFailed;

/* Copies OLD into NEW if NEW is missing; returns false only if a copy was
 * needed and failed, in which case this run uses OLD as it is. */
static bool CopyOldData(const char *oldDir, const char *newDir)
{
    char tmp[600], marker[640];
    const char *into = tmp;
    FILE *f;

    if (oldDir[0] == '\0' || strcmp(oldDir, newDir) == 0 || !IsDir(oldDir))
        return true;
    if (IsDir(newDir))
    {
        if (!OnlyProgram(oldDir, newDir))
            return true;
        into = newDir; /* the program's own folder: copied into in place */
    }
    snprintf(tmp, sizeof(tmp), "%s.copying", newDir);
    MakeDirs(into); /* its parents too (a new HOME's ~/.local/share) */
    if (!CopyTree(oldDir, into, 0))
    {
        snprintf(sCopyNote, sizeof(sCopyNote),
                 "could not copy the old data folder %s into %s: this run uses the old one, "
                 "and the copy is tried again at the next start", oldDir, into);
        return false;
    }
    snprintf(marker, sizeof(marker), "%s/copied-from.txt", into);
    f = fopen(marker, "w");
    if (f != NULL)
    {
        bool written = fprintf(f, "This folder started as a copy of %s, which was left as it was.\n", oldDir) > 0;

        if (fclose(f) != 0 || !written)
            f = NULL;
    }
    if (f == NULL)
    {
        snprintf(sCopyNote, sizeof(sCopyNote), "could not write %s: this run uses the old data folder %s", marker,
                 oldDir);
        return false;
    }
    if (into == tmp && rename(tmp, newDir) != 0)
    {
        snprintf(sCopyNote, sizeof(sCopyNote),
                 "copied the old data folder %s, but could not rename %s to %s: this run uses "
                 "the old one", oldDir, tmp, newDir);
        return false;
    }
    snprintf(sCopyNote, sizeof(sCopyNote), "the data folder %s is a copy of the old %s (left as it was)",
             newDir, oldDir);
    return true;
}
#endif

const char *NxPlatform_DataDir(void)
{
    return sDataDir;
}

/* From the files that come with the program. */
FILE *NxPlatform_OpenCarried(const char *name)
{
    char path[1024];
    FILE *f;

#if defined(__SWITCH__)
    snprintf(path, sizeof(path), "romfs:/%s", name);
    f = fopen(path, "rb");
#elif defined(NX_PHONE)
    (void)path;
    f = NxAndroid_OpenAsset(name);
#else
    char *base = SDL_GetBasePath();
    snprintf(path, sizeof(path), "%s%s", base != NULL ? base : "", name);
    SDL_free(base);
    f = fopen(path, "rb");
#endif
    return f;
}

FILE *NxPlatform_OpenBundled(const char *name)
{
    FILE *f;

#ifdef ROM_IMPORT
    if ((f = NxRom_Open(name)) != NULL) /* what is made from the ROM */
        return f;
#endif
    f = NxPlatform_OpenCarried(name);
    if (f == NULL)
        f = OpenData(name, "rb");
    return f;
}

void NxPlatform_SetInputContext(int context)
{
    sInputContext = context;
}

int NxPlatform_InputContext(void)
{
    return sInputContext;
}

static const char *const sChannelNames[] = {
    [NX_LOG_INFO] = "info", [NX_LOG_ERROR] = "error", [NX_LOG_GAME] = "game",
    [NX_LOG_VIDEO] = "video", [NX_LOG_AUDIO] = "audio",
};

static char sFirstError[512]; /* shown with a fatal one: a phone has no terminal */

void NxLog_Write(int channel, const char *fmt, ...)
{
    char line[512];
    int prefix;
    va_list args;

    prefix = snprintf(line, sizeof(line), "[%s] ", sChannelNames[channel]);
    va_start(args, fmt);
    vsnprintf(line + prefix, sizeof(line) - prefix, fmt, args);
    va_end(args);
#ifndef __SWITCH__
    fprintf(stderr, "%s\n", line);
#else
    if (sNxlinkSocket >= 0)
    {
        printf("%s\n", line);
        fflush(stdout);
    }
#endif
    if (channel == NX_LOG_ERROR && sFirstError[0] == 0)
        snprintf(sFirstError, sizeof(sFirstError), "%s", line);
    if (sLog != NULL)
    {
        fprintf(sLog, "%s\n", line);
        if (channel == NX_LOG_ERROR)
            fflush(sLog);
    }
}

static void __attribute__((noreturn)) End(int status)
{
#ifdef NX_PHONE
    /* (exit's cleaning breaks the system's threads, which still draw.) */
    fflush(NULL);
    _exit(status);
#else
    exit(status);
#endif
}

void NxPlatform_Fatal(const char *message)
{
#ifdef NX_IOS
    static char whole[1200];

    snprintf(whole, sizeof(whole), "%s\n\n%s", message, sFirstError);
    message = whole;
#endif
    NxLog_Write(NX_LOG_ERROR, "fatal: %s", message);
#ifdef __SWITCH__
    consoleInit(NULL);
    printf("Fatal error\n\n%s\n\nPress + to exit.\n", message); /* the console has no é */
    PadState pad;
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    padInitializeDefault(&pad);
    while (appletMainLoop())
    {
        padUpdate(&pad);
        if (padGetButtonsDown(&pad) & HidNpadButton_Plus)
            break;
        consoleUpdate(NULL);
    }
    consoleExit(NULL);
#ifdef ONLINE
    OnlineClient_Stop();
    if (!OnlineHttp_Stop()) /* (as in NxPlatform_Shutdown) */
        svcExitProcess();
#endif
#else
    /* Never closed without a word. */
    if (!sHeadless)
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, NX_GAME_NAME, message, sWindow);
#endif
    End(1);
}

/* ── Input ────────────────────────────────────────────────────────────── */

static uint16_t ParseKeys(char *text, int8_t *look, int8_t *zoom)
{
    static const char *const names[] = {"A", "B", "SELECT", "START", "RIGHT", "LEFT", "UP", "DOWN", "R", "L", "X", "Y", "ZL", "ZR"};
    uint16_t keys = 0;

    *look = *zoom = 0;
    if (strcmp(text, "-") == 0)
        return 0;
    for (char *tok = strtok(text, "+"); tok != NULL; tok = strtok(NULL, "+"))
    {
        for (unsigned i = 0; i < sizeof(names) / sizeof(names[0]); i++)
            if (strcmp(tok, names[i]) == 0)
                keys |= 1 << i;
        if (strcmp(tok, "LOOKUP") == 0 || strcmp(tok, "LOOKDOWN") == 0)
            *look = tok[4] == 'U' ? -1 : 1;
        if (strcmp(tok, "L3") == 0 || strcmp(tok, "R3") == 0)
            *zoom = tok[0] == 'L' ? -1 : 1;
    }
    return keys;
}

static void AddScriptLine(const char *line)
{
    char keys[96], phase[8];
    unsigned long frame;
    int id;
    float x = 0, y = 0;

    if (line[0] != '#' && sscanf(line, "%lu TOUCH %d %7s %f %f", &frame, &id, phase, &x, &y) >= 3)
    {
        if (sScriptTouches < MAX_SCRIPT_TOUCHES)
        {
            sScriptTouch[sScriptTouches].frame = (uint32_t)frame;
            sScriptTouch[sScriptTouches].id = id;
            sScriptTouch[sScriptTouches].phase = strcmp(phase, "down") == 0   ? NX_TOUCH_DOWN
                                                 : strcmp(phase, "up") == 0   ? NX_TOUCH_UP
                                                                              : NX_TOUCH_MOVE;
            sScriptTouch[sScriptTouches].x = x, sScriptTouch[sScriptTouches].y = y;
            sScriptTouches++;
        }
        return;
    }
    if (line[0] != '#' && sscanf(line, "%lu WHEEL %f", &frame, &y) == 2)
    {
        if (sScriptTouches < MAX_SCRIPT_TOUCHES)
        {
            sScriptTouch[sScriptTouches].frame = (uint32_t)frame;
            sScriptTouch[sScriptTouches].phase = SCRIPT_WHEEL, sScriptTouch[sScriptTouches].y = y;
            sScriptTouches++;
        }
        return;
    }
    /* A key of the keyboard, by SDL's name for it, or Android's Back, pressed
     * and let go. */
    if (line[0] != '#' && sscanf(line, "%lu KEY %31[^\r\n]", &frame, keys) == 2)
    {
        if (sScriptTouches < MAX_SCRIPT_TOUCHES)
        {
            sScriptTouch[sScriptTouches].frame = (uint32_t)frame;
            sScriptTouch[sScriptTouches].phase = SCRIPT_KEY;
            sScriptTouch[sScriptTouches].id = strcmp(keys, "Back") == 0 ? SDL_SCANCODE_AC_BACK : SDL_GetScancodeFromName(keys);
            sScriptTouches++;
        }
        return;
    }
    if (sScriptSteps >= MAX_SCRIPT_STEPS || line[0] == '#' || sscanf(line, "%lu %95s", &frame, keys) != 2)
        return;
    sScriptFrame[sScriptSteps] = (uint32_t)frame;
    sScriptKeys[sScriptSteps] = ParseKeys(keys, &sScriptLook[sScriptSteps], &sScriptZoom[sScriptSteps]);
    sScriptSteps++;
}

static void AddScript(const char *text)
{
    char line[128];

    for (const char *p = text; *p != 0;)
    {
        size_t n = strcspn(p, "\n");

        if (n >= sizeof(line))
            n = sizeof(line) - 1;
        memcpy(line, p, n);
        line[n] = 0;
        AddScriptLine(line);
        p += strcspn(p, "\n");
        if (*p == '\n')
            p++;
    }
}

/* script=FILE in the data folder, or script=@NAME built in (scripts/input). */
static void LoadInputScript(void)
{
    char line[128];

    if (sScriptName[0] == '@')
    {
        unsigned i;

        for (i = 0; i < sizeof(kBuiltinScripts) / sizeof(kBuiltinScripts[0]); i++)
            if (strcmp(kBuiltinScripts[i].name, sScriptName + 1) == 0)
                break;
        if (i == sizeof(kBuiltinScripts) / sizeof(kBuiltinScripts[0]))
        {
            NxLog_Write(NX_LOG_ERROR, "no built-in input script %s", sScriptName + 1);
            return;
        }
        AddScript(kBuiltinScripts[i].text);
    }
    else
    {
        FILE *file = OpenData(sScriptName, "r");

        if (file == NULL)
            return;
        while (fgets(line, sizeof(line), file))
            AddScriptLine(line);
        fclose(file);
    }
    NxLog_Write(NX_LOG_INFO, "input script: %u steps", sScriptSteps);
    sPlayerScript |= sScriptSteps > 0 || sScriptTouches > 0;
}

bool NxPlatform_Scripted(void)
{
    return sPlayerScript;
}

static void GoBack(bool escape);

static void StepInputScript(void)
{
    while (sScriptNext < sScriptSteps && sScriptFrame[sScriptNext] <= sFrameCount)
        sScriptLookHeld = sScriptLook[sScriptNext], sScriptZoomHeld = sScriptZoom[sScriptNext],
        sScriptHeld = sScriptKeys[sScriptNext++];
    while (sScriptTouchNext < sScriptTouches && sScriptTouch[sScriptTouchNext].frame <= sFrameCount)
    {
        const int i = sScriptTouchNext++;

        if (sScriptTouch[i].phase == SCRIPT_WHEEL)
        {
            SDL_Event e = {.wheel = {.type = SDL_MOUSEWHEEL, .y = (int)sScriptTouch[i].y, .preciseY = sScriptTouch[i].y}};

            SDL_PushEvent(&e);
            continue;
        }
#ifdef NX_PHONE_HOST
        {
            /* y from 1 to 2: on the deck of a screen half folded. */
            NxFoldRect deck;

            if (NxFold_Deck(&deck)
                && NxTouch_DeckFinger(1000 + sScriptTouch[i].id, sScriptTouch[i].phase, sScriptTouch[i].x * deck.width,
                                      (sScriptTouch[i].y - 1) * deck.height, deck.width, deck.height, sScreenPpi))
                continue;
        }
#endif
        if (sScriptTouch[i].phase == SCRIPT_KEY && sScriptTouch[i].id == SDL_SCANCODE_AC_BACK)
        {
            GoBack(false); /* (a PC's SDL may not give it back from its queue) */
            sBackHeld = false;
            continue;
        }
        if (sScriptTouch[i].phase == SCRIPT_KEY)
        {
            SDL_Event e = {.key = {.type = SDL_KEYDOWN, .keysym.scancode = (SDL_Scancode)sScriptTouch[i].id}};

            SDL_PushEvent(&e);
            e.type = SDL_KEYUP;
            SDL_PushEvent(&e);
            continue;
        }
        NxTouch_Finger(1000 + sScriptTouch[i].id, sScriptTouch[i].phase, sScriptTouch[i].x * sWidth,
                       sScriptTouch[i].y * sHeight);
    }
}

static float sKeyLook; /* R or F held: -1 up, 1 down */

const char *NxPlatform_KeyLabel(char letter)
{
    static char names[26][2];
    SDL_Keycode key;
    int i = letter - 'A';

    if (i < 0 || i >= 26)
        return "?";
    /* (Unknown before the video starts, and for a letter the font may lack.) */
    key = SDL_GetKeyFromScancode((SDL_Scancode)(SDL_SCANCODE_A + i));
    if (key >= 'a' && key <= 'z')
        names[i][0] = (char)(key - 'a' + 'A');
    else
        names[i][0] = letter;
    return names[i];
}

/* What each key of the keyboard does (0: nothing here). */
static uint16_t KeyboardKey(SDL_Scancode code)
{
    static const struct
    {
        SDL_Scancode code;
        uint16_t key;
    } kKeys[] = {
        {SDL_SCANCODE_X, GBA_A},          {SDL_SCANCODE_RSHIFT, GBA_A},     {SDL_SCANCODE_Z, GBA_B},
        {SDL_SCANCODE_BACKSPACE, GBA_SELECT}, {SDL_SCANCODE_RETURN, GBA_START}, {SDL_SCANCODE_RIGHT, GBA_RIGHT},
        {SDL_SCANCODE_LEFT, GBA_LEFT},    {SDL_SCANCODE_UP, GBA_UP},        {SDL_SCANCODE_DOWN, GBA_DOWN},
        {SDL_SCANCODE_S, NX_KEY_ZR},      {SDL_SCANCODE_SLASH, NX_KEY_ZR},  {SDL_SCANCODE_A, NX_KEY_ZL},
        {SDL_SCANCODE_LSHIFT, NX_KEY_ZL}, {SDL_SCANCODE_W, GBA_R},          {SDL_SCANCODE_Q, GBA_L},
        {SDL_SCANCODE_E, NX_KEY_X},       {SDL_SCANCODE_TAB, NX_KEY_Y},
    };

    if (FeAddon_Typing())
        return 0;
    if (code == SDL_SCANCODE_ESCAPE && FeAddon_IsOpen()) /* (it takes the event: elsewhere, GoBack) */
        return GBA_B;
    for (unsigned i = 0; i < sizeof(kKeys) / sizeof(kKeys[0]); i++)
        if (kKeys[i].code == code)
            return kKeys[i].key;
    return 0;
}

static uint16_t KeyboardKeys(void)
{
    int count;
    const Uint8 *k = SDL_GetKeyboardState(&count);
    uint16_t keys = 0;

    sKeyLook = 0;
    if (FeAddon_Typing())
        return 0;
    for (int i = 0; i < count; i++)
        if (k[i])
            keys |= KeyboardKey((SDL_Scancode)i);
    /* R and F: up and down the table, as the right stick (RightStickY). */
    sKeyLook = (k[SDL_SCANCODE_F] ? 1.0f : 0) - (k[SDL_SCANCODE_R] ? 1.0f : 0);
#ifdef NX_MACOS
    {
        /* SDL's state holds what is typed in the open panel too (see the
         * SDL_KEYDOWN event): none of it is the game's, and what is still held
         * as it closes (Return, on its button) waits to be let go. */
        static bool sPanelWas;
        bool panel = NxPlatform_PickShown() == NX_PICK_WINDOW;

        if (panel)
            keys = 0, sKeyLook = 0;
        else if (sPanelWas)
            sKeysMasked |= keys;
        sPanelWas = panel;
    }
#endif
    return keys;
}

/* As last read (PadKeys): the right stick's up or down, and the sticks
 * pressed in (the right one 1, the left one -1, both 0). */
static float sRightY;
static int sSticksIn;
static bool sAnyStickIn;

static float StickAxis(Sint16 v)
{
    float f = v / 32767.0f, dead = 0.15f;

    if (f > -dead && f < dead)
        return 0;
    f = (f > 0 ? f - dead : f + dead) / (1 - dead);
    return f > 1 ? 1 : f < -1 ? -1 : f;
}

/* A direction (x right, y down) on a controller fixed to the screen, in the
 * picture's terms: turned with it. */
static void TurnDirection(int *x, int *y)
{
    int sx = *x, sy = *y;

    if (sTurns == 1) /* the screen's right edge is the picture's top */
        *x = sy, *y = -sx;
    else if (sTurns == 3)
        *x = -sy, *y = sx;
}

int NxPlatform_SticksIn(void)
{
    return sScriptZoomHeld != 0 ? sScriptZoomHeld : sSticksIn;
}

/* A stick pressed in leans with the thumb, and that is not a direction: from
 * the press until it is upright again, it gives only those it already gave
 * (a flipper held with it stays up). */
typedef struct
{
    bool leans;
    uint16_t held;
} StickPress;
static StickPress sStickPress[8][2]; /* of each controller, the left one and the right one */

static bool StickLeans(StickPress *s, bool in, int x, int y)
{
    s->leans = in || (s->leans && (abs(x) > 8000 || abs(y) > 8000));
    return s->leans;
}

#define TRIGGER_DOWN 16000 /* how far a trigger is a button pressed */

/* Whose buttons a controller has (NX_PAD_*): one SDL does not know, by its
 * maker, else Xbox's, as most are. */
static int PadStyle(SDL_GameController *pad)
{
#ifdef __SWITCH__
    (void)pad;
    return NX_PAD_NINTENDO;
#else
    switch (SDL_GameControllerGetType(pad))
    {
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_PRO:
#if SDL_VERSION_ATLEAST(2, 24, 0)
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
#endif
        return NX_PAD_NINTENDO;
    case SDL_CONTROLLER_TYPE_PS3:
        return NX_PAD_PS3;
    case SDL_CONTROLLER_TYPE_PS4:
        return NX_PAD_PS4;
    case SDL_CONTROLLER_TYPE_PS5:
        return NX_PAD_PS5;
    case SDL_CONTROLLER_TYPE_XBOX360:
    case SDL_CONTROLLER_TYPE_XBOXONE:
        return NX_PAD_XBOX;
    default:
        break;
    }
    switch (SDL_GameControllerGetVendor(pad))
    {
    case 0x057e:
        return NX_PAD_NINTENDO;
    case 0x054c:
        return NX_PAD_PS5;
    default:
        return NX_PAD_XBOX;
    }
#endif
}

/* The buttons' order on the controller that plays: the last one used. */
static int sLeadStyle = NX_PAD_NINTENDO; /* (PINBALL_PAD=xbox, ps5...: pictures without one) */

int NxPlatform_PadStyle(void)
{
    return sLeadStyle;
}

/* The menus' accept on the right, as Nintendo has it, not below. A controller
 * whose buttons are swapped is one laid out as Nintendo's. */
static bool AcceptsRight(int style)
{
    return style == NX_PAD_NINTENDO || gNxSettings.swapButtons;
}

bool NxPlatform_PadAcceptsRight(void)
{
    return AcceptsRight(sLeadStyle);
}

/* What the face buttons do now: the menus' (accept and back where the
 * controller's maker has them), or by their place, on the table. */
static bool sTableButtons;

/* What a button of the controller in that place of sPads does.
 * On the table, by position: the right face button is the GBA's A, the bottom
 * one B (Nintendo's layout), the top and left ones the port's X and Y. In the
 * menus A accepts and B goes back: on a controller that is not Nintendo's, the
 * bottom one accepts and the right one goes back.
 * Shoulders are the GBA's L and R, the triggers the port's ZL and ZR
 * (the bridge makes the triggers the flippers on a board).
 * The D-pad and the sticks turn with the picture on the first controller
 * (SDL's first on the Switch is the handheld's Joy-Cons with player 1's; the
 * picture turns only in handheld). */
static uint16_t PadButtonKey(int index, int button, bool table)
{
    int dx = 0, dy = 0;

    /* A console that names its buttons by their letters, laid out as
     * Nintendo's: SDL's A, the bottom one, is on the right there. */
    if (gNxSettings.swapButtons && button <= SDL_CONTROLLER_BUTTON_Y)
        button ^= 1; /* (A and B, X and Y) */
    if (!table && button <= SDL_CONTROLLER_BUTTON_B && !AcceptsRight(sPadStyle[index]))
        button ^= 1;

    switch (button)
    {
    case SDL_CONTROLLER_BUTTON_B:
        return GBA_A;
    case SDL_CONTROLLER_BUTTON_A:
        return GBA_B;
    case SDL_CONTROLLER_BUTTON_Y:
        return NX_KEY_X;
    case SDL_CONTROLLER_BUTTON_X:
        return NX_KEY_Y;
    case SDL_CONTROLLER_BUTTON_BACK:
        return GBA_SELECT;
    case SDL_CONTROLLER_BUTTON_START:
        return GBA_START;
    case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER:
        return GBA_R;
    case SDL_CONTROLLER_BUTTON_LEFTSHOULDER:
        return GBA_L;
    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT:
        dx = 1;
        break;
    case SDL_CONTROLLER_BUTTON_DPAD_LEFT:
        dx = -1;
        break;
    case SDL_CONTROLLER_BUTTON_DPAD_DOWN:
        dy = 1;
        break;
    case SDL_CONTROLLER_BUTTON_DPAD_UP:
        dy = -1;
        break;
    default:
        return 0;
    }
    if (index == 0)
        TurnDirection(&dx, &dy);
    return dx > 0 ? GBA_RIGHT : dx < 0 ? GBA_LEFT : dy > 0 ? GBA_DOWN : GBA_UP;
}

static uint16_t PadKeys(bool table)
{
    uint16_t all = 0;
    float ry = 0;
    int zoom = 0;
    bool in = false;

    for (unsigned i = 0; i < sizeof(sPads) / sizeof(sPads[0]); i++)
    {
        SDL_GameController *pad = sPads[i];
        uint16_t keys = 0, dirs;
        int x, y;
        bool leftIn, rightIn;

        if (pad == NULL)
            continue;
        leftIn = SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_LEFTSTICK);
        rightIn = SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_RIGHTSTICK);
        zoom += rightIn - leftIn, in |= leftIn || rightIn;
        /* (Each direction turned on its own: two opposite ones held stay two.) */
        for (int b = 0; b < SDL_CONTROLLER_BUTTON_MAX; b++)
            if (SDL_GameControllerGetButton(pad, (SDL_GameControllerButton)b))
                keys |= PadButtonKey((int)i, b, table);
        if (SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > TRIGGER_DOWN)
            keys |= NX_KEY_ZR;
        if (SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > TRIGGER_DOWN)
            keys |= NX_KEY_ZL;
        x = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_RIGHTX);
        y = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_RIGHTY);
        if (i == 0)
            TurnDirection(&x, &y);
        y = y > 32767 ? 32767 : y; /* (-32768 turned) */
        x = x > 32767 ? 32767 : x;
        dirs = x > 16000 ? NX_KEY_STICK_RIGHT : x < -16000 ? NX_KEY_STICK_LEFT : 0;
        if (StickLeans(&sStickPress[i][1], rightIn, x, y))
            dirs &= sStickPress[i][1].held;
        else if (fabsf(StickAxis((Sint16)y)) > fabsf(ry))
            ry = StickAxis((Sint16)y);
        sStickPress[i][1].held = dirs;
        keys |= dirs;
        x = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTX);
        y = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTY);
        if (i == 0)
            TurnDirection(&x, &y);
        dirs = (x > 16000 ? GBA_RIGHT : x < -16000 ? GBA_LEFT : 0) | (y > 16000 ? GBA_DOWN : y < -16000 ? GBA_UP : 0);
        if (StickLeans(&sStickPress[i][0], leftIn, x, y))
            dirs &= sStickPress[i][0].held;
        sStickPress[i][0].held = dirs;
        keys |= dirs;
        if (keys != 0 || leftIn || rightIn)
            sLeadStyle = sPadStyle[i];
        all |= keys;
    }
    sRightY = ry;
    sSticksIn = zoom > 0 ? 1 : zoom < 0 ? -1 : 0, sAnyStickIn = in;
    return all;
}

/* Not while an input script plays (the recorded games): it would stop them. */
bool NxPlatform_GuideAllowed(void)
{
    return sGuideScripted || (sScriptSteps == 0 && sScriptTouches == 0);
}

float NxPlatform_RightStickY(void)
{
    /* (The keys at about the speed of a stick pushed most of the way.) */
    if (sScriptLookHeld != 0)
        return sScriptLookHeld * 0.7f;
    return sRightY != 0 ? sRightY : sKeyLook * 0.7f;
}

/* Played with the keyboard, not a controller: the last of them used, or what
 * there is (a PC without one). */
#if defined(__SWITCH__) || defined(NX_PHONE)
static bool sKeyboardLeads;
#else
static bool sKeyboardLeads = true;
#endif

bool NxPlatform_KeyboardLeads(void)
{
    return sKeyboardLeads;
}

/* ── The controllers' and the keyboard's keys, once a frame ──────────────
 *
 * SDL may change their state at any moment (on Android from the system's own
 * thread), so it is read once, as the frame's events are (PollEvents), and
 * everything in the frame is given that reading: two of them would lose the
 * press that came between. A press is also kept from its event: one that has
 * ended by the reading lasts that frame all the same. */

/* (Shorter than this, a button let go and pressed again is its contact
 * trembling, not a finger.) */
#define TAP_GAP_MS 20

typedef struct
{
    uint16_t keys;    /* the frame's */
    uint16_t pressed; /* by an event since the last reading */
    uint16_t again;   /* those of them let go for a while before it */
    uint16_t owed;    /* shown let go this frame, pressed in the next */
    Uint32 upTime[16]; /* when it was let go, until it is pressed again */
} Reading;

static Reading sReadings[2];   /* the menus' buttons, the table's (sTableButtons) */
static bool sTriggers[8][2];   /* as their last events left them */
static bool sSwapped;          /* swapButtons in the last reading */
static uint16_t RawKeys(void);
static bool sPadPressed, sKeyPressed; /* a button, a key went down since the last reading */

static void KeyEvent(Reading *r, uint16_t keys, bool down, Uint32 time)
{
    for (int i = 0; i < 16; i++)
    {
        if (!(keys & 1u << i))
            continue;
        if (!down)
            r->upTime[i] = time != 0 ? time : 1;
        else
        {
            if (r->upTime[i] != 0 && time - r->upTime[i] >= TAP_GAP_MS)
                r->again |= 1u << i;
            r->upTime[i] = 0; /* (a keyboard says "down" again while it is held) */
            r->pressed |= 1u << i;
        }
    }
}

static void KeyboardEvent(const SDL_KeyboardEvent *e)
{
    sKeyPressed |= e->type == SDL_KEYDOWN && (e->keysym.scancode == SDL_SCANCODE_ESCAPE || KeyboardKey(e->keysym.scancode) != 0);
    for (int table = 0; table < 2; table++)
        KeyEvent(&sReadings[table], KeyboardKey(e->keysym.scancode), e->type == SDL_KEYDOWN, e->timestamp);
}

/* The place in sPads of a controller that sent an event, or -1. */
static int PadIndex(SDL_JoystickID id)
{
    for (unsigned i = 0; i < sizeof(sPads) / sizeof(sPads[0]); i++)
        if (sPads[i] != NULL && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(sPads[i])) == id)
            return (int)i;
    return -1;
}

static void PadEvent(const SDL_Event *e)
{
    int index;

    if (e->type == SDL_CONTROLLERAXISMOTION)
    {
        int right = e->caxis.axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT;
        bool down = e->caxis.value > TRIGGER_DOWN;

        if ((!right && e->caxis.axis != SDL_CONTROLLER_AXIS_TRIGGERLEFT) || (index = PadIndex(e->caxis.which)) < 0
            || down == sTriggers[index][right])
            return;
        sTriggers[index][right] = down, sPadPressed |= down;
        for (int table = 0; table < 2; table++)
            KeyEvent(&sReadings[table], right ? NX_KEY_ZR : NX_KEY_ZL, down, e->caxis.timestamp);
    }
    else if ((index = PadIndex(e->cbutton.which)) >= 0)
    {
        sPadPressed |= e->type == SDL_CONTROLLERBUTTONDOWN;
        for (int table = 0; table < 2; table++)
            KeyEvent(&sReadings[table], PadButtonKey(index, e->cbutton.button, table),
                     e->type == SDL_CONTROLLERBUTTONDOWN, e->cbutton.timestamp);
    }
}

static void Read(Reading *r, uint16_t live)
{
    /* Shown in the last frame, held or as a tap that ended in it, and pressed
     * again since: let go in this one, so that whoever looks for a new press
     * finds it. */
    uint16_t again = r->again & r->keys;
    /* One more, come before the last could be shown: it is next. */
    uint16_t late = r->again & r->owed;

    r->keys = (live | r->pressed | r->owed) & ~again;
    r->owed = again;
    r->pressed = 0;
    r->again = late;
}

/* The frame's reading, once its events are taken. */
static void ReadDevices(void)
{
    static uint16_t sPadWas, sKeysWere;
    static bool sStickWas, sLookWas;
    uint16_t keyboard, pad = 0, before = RawKeys();

    if (sHeadless)
        return;
    keyboard = KeyboardKeys();
    for (int table = 0; table < 2; table++)
        Read(&sReadings[table], (pad = PadKeys(table)) | keyboard);
    /* (R and F look without a key of the GBA's: KeyboardKeys.) */
    /* The last one pressed leads, a tap already over too (some keys are only
     * the keyboard's); what is only held on the other does not take it back. */
    if ((pad & ~sPadWas) != 0 || sPadPressed || (sAnyStickIn && !sStickWas))
        sKeyboardLeads = false;
    else if ((keyboard & ~sKeysWere) != 0 || sKeyPressed || (sKeyLook != 0 && !sLookWas))
        sKeyboardLeads = true;
    sPadWas = pad, sKeysWere = keyboard, sStickWas = sAnyStickIn, sLookWas = sKeyLook != 0;
    sPadPressed = sKeyPressed = false;
    /* The option just changed: what is held means something else now. */
    if (sSwapped != (gNxSettings.swapButtons != 0))
        sSwapped = !sSwapped, sKeysMasked |= RawKeys() & ~before;
}

void NxPlatform_SetTableButtons(bool table)
{
    uint16_t before;

    if (table == sTableButtons)
        return;
    /* A button that means something else from here on waits to be let go: the
     * one that nudged does not answer the question that has just come up, nor
     * the one that closed the pause nudge. */
    before = RawKeys();
    sTableButtons = table;
    sKeysMasked |= RawKeys() & ~before;
}

static uint16_t RawKeys(void)
{
    uint16_t keys = sScriptHeld | sReadings[sTableButtons].keys;

    if (keys != 0 || sKeyLook != 0 || sAnyStickIn)
        NxTouch_OtherInput();
    keys |= NxTouch_Keys();
    /* (Never B on a board, where it would nudge: the one that closed the pause
     * may still be held.) */
    if ((sBackHeld || sBackFrames > 0) && !(sBackKey == GBA_B && sInputContext == NX_INPUT_BOARD && !FeFirstRun_Active() && !Recording()))
        keys |= sBackKey;
    return keys;
}

/* Those held now, but for the ones that wait to be let go. */
static uint16_t HeldKeys(void)
{
    uint16_t keys = RawKeys();

    sKeysMasked &= keys;
    return keys & ~sKeysMasked;
}

uint16_t NxPlatform_TouchKeys(void)
{
    return Recording() ? 0 : NxTouch_Keys() & ~sKeysMasked;
}

uint16_t NxPlatform_Keys(void)
{
#ifdef ROM_IMPORT
    if (sRecord.on) /* (the player's are ShowRecording's) */
        return sScriptHeld;
#endif
    return HeldKeys();
}

#ifdef NX_PHONE
static int sControllers; /* real ones, as Java counts them (rumble: none, the device's) */

/* A phone is played with the finger until a controller comes, and with it
 * until the last one goes: at once, not at its first press. Only a real
 * controller counts, not a keyboard SDL opened as one. */
static void ControllersChanged(void)
{
    static int last;
    int count = NxAndroid_Controllers();

    if (count < 0)
        count = 0;
    sControllers = count;
    NxRumble_ControllersChanged();
    if (count == last)
        return; /* a keyboard, or one pad of several: what leads stays */
    NxLog_Write(NX_LOG_INFO, "controllers connected: %d", count);
    if (count > last)
    {
        sKeyboardLeads = false;
        NxTouch_PadArrived();
    }
    else if (count == 0)
        NxTouch_PadsGone();
    last = count;
}
#endif

static void OpenPad(int index)
{
    SDL_JoystickID id = SDL_JoystickGetDeviceInstanceID(index);

    /* Pads present at start come both from the first scan and as events. */
    for (unsigned i = 0; i < sizeof(sPads) / sizeof(sPads[0]); i++)
        if (sPads[i] != NULL && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(sPads[i])) == id)
            return;
    for (unsigned i = 0; i < sizeof(sPads) / sizeof(sPads[0]); i++)
    {
        if (sPads[i] == NULL)
        {
            sPads[i] = SDL_GameControllerOpen(index);
            if (sPads[i] != NULL)
            {
                static const char *const kStyles[] = {"Nintendo", "Xbox", "PS3", "PS4", "PS5"};

                sPadStyle[i] = sLeadStyle = PadStyle(sPads[i]);
                NxLog_Write(NX_LOG_INFO, "controller %u: %s (%04x:%04x, SDL's type %d), buttons as %s's%s", i,
                            SDL_GameControllerName(sPads[i]), SDL_GameControllerGetVendor(sPads[i]),
                            SDL_GameControllerGetProduct(sPads[i]), (int)SDL_GameControllerGetType(sPads[i]),
                            kStyles[sPadStyle[i]], gNxSettings.swapButtons ? ", swapped" : "");
#ifdef NX_PHONE
                ControllersChanged();
#else
                sKeyboardLeads = false;
#endif
            }
            else
                NxLog_Write(NX_LOG_ERROR, "controller %d: %s", index, SDL_GetError());
            return;
        }
    }
}

static void ClosePad(SDL_JoystickID id)
{
    bool left = false;

    for (unsigned i = 0; i < sizeof(sPads) / sizeof(sPads[0]); i++)
    {
        if (sPads[i] != NULL && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(sPads[i])) == id)
        {
            SDL_GameControllerClose(sPads[i]);
            sPads[i] = NULL;
        }
        if (sPads[i] != NULL)
            left = true, sLeadStyle = sPadStyle[i];
    }
#ifdef NX_PHONE
    ControllersChanged();
    /* None open: the finger, whatever Java counts (a device it takes for a
     * controller that SDL does not open must not keep the touch controls
     * off with nothing else to play with). */
    if (!left)
        NxTouch_PadsGone();
#else
    if (!left)
    {
        NxTouch_PadsGone();
#ifndef __SWITCH__
        sKeyboardLeads = true;
#endif
    }
#endif
}

/* ── Save ─────────────────────────────────────────────────────────────── */

#define SAVE_FILE "pokepinball.sav"

void NxSave_Load(uint8_t *sram, uint32_t size)
{
    char path[640];
    FILE *file;

    sSram = sram;
    sSramSize = size;
    /* Erased SRAM reads as 0xFF; the game then finds no valid signature. */
    memset(sram, 0xFF, size);
    if (sNoSave)
    {
        NxLog_Write(NX_LOG_INFO, "save=0: starting from no save, keeping the save file as it is");
        return;
    }
    snprintf(path, sizeof(path), "%s/" SAVE_FILE, sDataDir);
    if (NxFile_Read(path, sram, size))
        return;
    memset(sram, 0xFF, size);
    file = OpenData(SAVE_FILE, "rb");
    if (file == NULL)
    {
        NxLog_Write(NX_LOG_INFO, "no save file yet");
        return;
    }
    if (fread(sram, 1, size, file) != size)
        NxLog_Write(NX_LOG_ERROR, "save file is shorter than %lu bytes", (unsigned long)size);
    fclose(file);
}

bool NxSave_Enabled(void)
{
    return !sNoSave;
}

void NxSave_MarkDirty(void)
{
    sSaveDirty = true;
}

/* The writing itself, on a thread of its own: the disk takes what it takes
 * (2 to 6 ms on a PC, 420 seen with the disk busy, a memory card more), and
 * a Game Boy table writes its Pokédex in the middle of a game. */
static struct
{
    SDL_Thread *thread;
    SDL_atomic_t done;
    uint8_t *copy; /* what there was to save when it began */
    char path[640];
    bool good;
    int why;
    unsigned turns; /* to let go by before the next try; 0: the last one went well */
} sSaveJob;

static int WriteSave(void *unused)
{
    (void)unused;
    sSaveJob.good = NxFile_Write(sSaveJob.path, sSaveJob.copy, sSramSize);
    sSaveJob.why = errno;
    SDL_AtomicSet(&sSaveJob.done, 1);
    return 0;
}

static void SaveTried(bool good, int why)
{
    if (good && sSaveJob.turns != 0)
        NxLog_Write(NX_LOG_INFO, "the save file is written now");
    else if (!good && sSaveJob.turns == 0)
        NxLog_Write(NX_LOG_ERROR, "the save file could not be written, it is tried again now and then: %s", strerror(why));
    sSaveJob.turns = good ? 0 : 10;
}

/* Whether nothing is being written; `wait`: until it is so. */
static bool SaveWritten(bool wait)
{
    if (sSaveJob.thread == NULL)
        return true;
    if (!wait && SDL_AtomicGet(&sSaveJob.done) == 0)
        return false;
    SDL_WaitThread(sSaveJob.thread, NULL);
    sSaveJob.thread = NULL;
    sSaveDirty |= !sSaveJob.good;
    SaveTried(sSaveJob.good, sSaveJob.why);
    return true;
}

/* Every second or so; `now`: the game is leaving, or may be ended, and it is
 * on the disk when this returns. One that could not be written (no room) is
 * still to be, and is tried again. */
static void FlushSave(bool now)
{
    bool good;

    if (!SaveWritten(now) || !sSaveDirty || sSram == NULL || sNoSave
        || (!now && sSaveJob.turns > 1 && --sSaveJob.turns > 0))
        return;
    snprintf(sSaveJob.path, sizeof(sSaveJob.path), "%s/" SAVE_FILE, sDataDir);
    if (!now && (sSaveJob.copy != NULL || (sSaveJob.copy = malloc(sSramSize)) != NULL))
    {
        memcpy(sSaveJob.copy, sSram, sSramSize);
        SDL_AtomicSet(&sSaveJob.done, 0);
        if ((sSaveJob.thread = SDL_CreateThread(WriteSave, "save", NULL)) != NULL)
        {
            sSaveDirty = false;
            /* (A test's game is as fast as it can be: what it reads is there.) */
            if (sHeadless)
                SaveWritten(true);
            return;
        }
    }
    good = NxFile_Write(sSaveJob.path, sSram, sSramSize);
    sSaveDirty = !good;
    SaveTried(good, errno);
}

/* ── Frame dumps ──────────────────────────────────────────────────────── */

static void LoadDumpList(void)
{
    FILE *file = OpenData("dump_frames.txt", "r");
    unsigned long frame;

    if (file == NULL)
        return;
    while (sDumpCount < sizeof(sDumpFrames) / sizeof(sDumpFrames[0]) && fscanf(file, "%lu", &frame) == 1)
        sDumpFrames[sDumpCount++] = (uint32_t)frame;
    fclose(file);
    NxLog_Write(NX_LOG_INFO, "%u frames to dump", sDumpCount);
}

static void Put32(uint8_t *p, uint32_t v)
{
    p[0] = v, p[1] = v >> 8, p[2] = v >> 16, p[3] = v >> 24;
}

static void WriteBmp(const char *name, const uint8_t *bgr, int width, int height)
{
    uint8_t header[54] = {0};
    FILE *file;

    header[0] = 'B', header[1] = 'M';
    Put32(header + 2, 54 + width * height * 3);
    Put32(header + 10, 54);
    Put32(header + 14, 40);
    Put32(header + 18, width);
    Put32(header + 22, (uint32_t)-height);
    header[26] = 1;
    header[28] = 24;
    file = OpenData(name, "wb");
    if (file == NULL)
        return;
    fwrite(header, 1, sizeof(header), file);
    fwrite(bgr, 1, (size_t)width * height * 3, file);
    fclose(file);
    NxLog_Write(NX_LOG_VIDEO, "dumped %s", name);
}

/* 24-bit BMP of the GBA picture, exactly as the game drew it. */
static void DumpFrame(const uint16_t *frame, uint32_t number)
{
    static uint8_t bgr[NX_GBA_WIDTH * NX_GBA_HEIGHT * 3];
    char name[64];

    for (int y = 0; y < NX_GBA_HEIGHT; y++)
        for (int x = 0; x < NX_GBA_WIDTH; x++)
        {
            uint16_t c = frame[y * NX_FRAME_STRIDE + x]; /* RGBA5551 */
            uint8_t *p = bgr + (y * NX_GBA_WIDTH + x) * 3;
            uint8_t r = (c >> 11) & 31, g = (c >> 6) & 31, b = (c >> 1) & 31;

            p[0] = (b << 3) | (b >> 2);
            p[1] = (g << 3) | (g >> 2);
            p[2] = (r << 3) | (r >> 2);
        }
    snprintf(name, sizeof(name), "frame_%05lu.bmp", (unsigned long)number);
    WriteBmp(name, bgr, NX_GBA_WIDTH, NX_GBA_HEIGHT);
}

/* Classic mode's picture of the GBA's window (classic_*.bmp, to be compared
 * with frame_*.bmp) and of the whole table. */
static void DumpClassic(uint32_t number)
{
    static uint32_t pixels[256 * 512];
    static uint8_t bgr[256 * 512 * 3];
    const int sizes[2][2] = {{240, 160}, {256, 512}};
    char name[64];

    for (int i = 0; i < 2; i++)
    {
        if (i == 0)
            NxClassic_Window(sClassicFrame, pixels);
        else
            NxClassic_Table(sClassicFrame, pixels);
        for (int k = 0; k < sizes[i][0] * sizes[i][1]; k++)
            for (int c = 0; c < 3; c++)
                bgr[k * 3 + c] = (uint8_t)(pixels[k] >> (16 - 8 * c));
        snprintf(name, sizeof(name), "%s_%05u.bmp", i ? "table" : "classic", number);
        WriteBmp(name, bgr, sizes[i][0], sizes[i][1]);
    }
}

/* The screen as shown (the resolved framebuffer). In Ryujinx 1.4.0 only the
 * first quarter of each row comes back (directly, through a pixel buffer or
 * from a drawn copy alike): there, check the screen with window shots. */
static void DumpScreen(uint32_t number)
{
    uint8_t *rgba = malloc((size_t)sWidth * sHeight * 4), *bgr = malloc((size_t)sWidth * sHeight * 3);
    char name[64];

    if (rgba != NULL && bgr != NULL)
    {
        NxGfx_ReadPixels(sOut, 0, 0, sWidth, sHeight, (uint32_t *)rgba);
        for (int y = 0; y < sHeight; y++)
            for (int x = 0; x < sWidth; x++)
            {
                const uint8_t *s = rgba + ((size_t)(sHeight - 1 - y) * sWidth + x) * 4;
                uint8_t *d = bgr + ((size_t)y * sWidth + x) * 3;
                d[0] = s[2], d[1] = s[1], d[2] = s[0];
            }
        snprintf(name, sizeof(name), "%s_%05lu.bmp",
                 FeLanguage_Active()                  ? "language"
                 : Recording()                        ? "pictures"
                 : FeRom_ForGameBoy()                 ? "gbrom"
                 : FeRom_Active()                     ? "rom"
                 : FeModels_Active()                  ? "models"
                 : FeAddGb_Active()                   ? "gameboy"
                 : FeNews_IsOpen()                    ? "news"
                 : FeUpdate_IsOpen()                  ? "update"
                                                      : "screen",
                 (unsigned long)number);
        WriteBmp(name, bgr, sWidth, sHeight);
    }
    free(rgba);
    free(bgr);
}

/* ── Video ────────────────────────────────────────────────────────────── */

void NxVideo_SetBoardFrame(const NxBoardFrame *frame, const NxTableState *table)
{
    sBoardFrame = frame;
    sTableState = table;
}

/* PINBALL_ROOM=FILE: the board frame of a dump frame kept as room.pack
 * (nx_room.h; scripts/menu_boards.sh). */
static void DumpRoom(void)
{
    const char *path = getenv("PINBALL_ROOM");
    size_t size;
    uint8_t *bytes;
    FILE *f;

    if (path == NULL || *path == 0 || sBoardFrame == NULL || sTableState == NULL)
        return;
    bytes = NxRoom_Pack(sBoardFrame, sTableState, &size);
    if (bytes != NULL && (f = fopen(path, "wb")) != NULL)
    {
        if (fwrite(bytes, 1, size, f) == size)
            NxLog_Write(NX_LOG_VIDEO, "room kept in %s", path);
        fclose(f);
    }
    free(bytes);
}

void NxVideo_SetClassicFrame(const NxClassicFrame *frame)
{
    sClassicFrame = frame;
}

void NxVideo_SetBlank(bool blank)
{
    sBlank = blank;
}

/* The output picture, (re)made at the picture's size. */
static bool MakeOutput(void)
{
    if (sOutTex != NULL && sOutWidth == sWidth && sOutHeight == sHeight)
        return true;
    NxGfx_DestroyTexture(&sOutTex);
    sOutTex = NxGfx_CreateTexture(sWidth, sHeight, NXG_RGBA8, 1, 0, NXG_SAMPLE_LINEAR,
                                  NXG_TEX_RENDER | NXG_TEX_COMPRESSED);
    if (sOutTex == NULL)
        return false;
    sOutWidth = sWidth, sOutHeight = sHeight;
    NxLog_Write(NX_LOG_VIDEO, "output %dx%d", sWidth, sHeight);
    return true;
}

/* Where this frame's picture is drawn: straight on the screen when it has
 * the screen's size and the backend can (no copy at the end of the frame,
 * no output picture kept), else the output picture. */
static void PickOutput(int screenWidth, int screenHeight)
{
    NxGfxTexture *screen =
        sHeadless || sTurns != 0 || sWidth != screenWidth || sHeight != screenHeight ? NULL : NxGfx_ScreenTexture();

    if (screen != NULL)
    {
        if (sOutTex != NULL)
            NxGfx_DestroyTexture(&sOutTex);
        if (sOut != screen)
            NxLog_Write(NX_LOG_VIDEO, "output %dx%d, drawn on the screen", sWidth, sHeight);
        sOut = screen;
    }
    else
    {
        MakeOutput();
        sOut = sOutTex;
    }
}

static bool MakeTargets(void)
{
    sGbaTex = NxGfx_CreateTexture(NX_FRAME_STRIDE, NX_GBA_HEIGHT, NXG_RGBA8, 1, 0, NXG_SAMPLE_NEAREST, 0);
    return sGbaTex != NULL;
}

#ifndef __SWITCH__
/* The display's modes, distinct sizes, largest first. */
static int sModes[32][2], sModeCount = -1;

static void ListModes(void)
{
    int display = sWindow != NULL ? SDL_GetWindowDisplayIndex(sWindow) : 0;

    sModeCount = 0;
    for (int i = 0; i < SDL_GetNumDisplayModes(display < 0 ? 0 : display) && sModeCount < 32; i++)
    {
        SDL_DisplayMode mode;
        bool seen = false;

        if (SDL_GetDisplayMode(display < 0 ? 0 : display, i, &mode) != 0 || mode.w < 640 || mode.h < 360)
            continue;
        for (int j = 0; j < sModeCount; j++)
            seen |= sModes[j][0] == mode.w && sModes[j][1] == mode.h;
        if (seen)
            continue;
        sModes[sModeCount][0] = mode.w, sModes[sModeCount][1] = mode.h;
        sModeCount++;
    }
    /* SDL lists them largest first already; keep it so whatever the driver. */
    for (int i = 1; i < sModeCount; i++)
        for (int j = i; j > 0 && sModes[j][0] * sModes[j][1] > sModes[j - 1][0] * sModes[j - 1][1]; j--)
        {
            int w = sModes[j][0], h = sModes[j][1];
            sModes[j][0] = sModes[j - 1][0], sModes[j][1] = sModes[j - 1][1];
            sModes[j - 1][0] = w, sModes[j - 1][1] = h;
        }
}
#endif

bool NxPlatform_DisplayMode(int index, int *width, int *height)
{
#ifdef __SWITCH__
    (void)index, (void)width, (void)height;
    return false;
#else
    if (sModeCount < 0)
        ListModes();
    if (index < 0 || index >= sModeCount)
        return false;
    *width = sModes[index][0], *height = sModes[index][1];
    return true;
#endif
}

#ifndef __SWITCH__
static bool sFixedSize; /* PINBALL_SIZE, or headless: the picture's size never changes */
static int sFullscreenShown;

/* The picture's size and the window's full screen, as the options ask. */
static void FollowDisplaySettings(int drawableWidth, int drawableHeight, int turns)
{
    if (sHeadless)
        return;
#ifndef NX_PHONE /* always the whole screen there */
#ifdef NX_MACOS
    /* The green button and the Window menu's Toggle Full Screen (Ctrl+Cmd+F)
     * take the window in and out behind SDL's back: the option follows, and SDL
     * is told, so that its flags agree and leaving by the option works. */
    int changed = NxMacos_FullScreenChanged();

    if (changed >= 0 && changed != sFullscreenShown)
    {
        sFullscreenShown = gNxSettings.fullscreen = changed;
        NxSettings_MarkChanged();
        SDL_SetWindowFullscreen(sWindow, changed ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
    }
#endif
#if !defined(_WIN32) && !defined(NX_MACOS)
    /* A dialog of the desktop's would be hidden behind a window on the whole
     * screen, by some window managers. (Windows keeps it over its owner, and
     * macOS's is a sheet of the window.) */
    int fullscreen = gNxSettings.fullscreen && NxPlatform_PickShown() != NX_PICK_WINDOW;
#else
    int fullscreen = gNxSettings.fullscreen;
#endif

    if (fullscreen != sFullscreenShown)
    {
        sFullscreenShown = fullscreen;
        SDL_SetWindowFullscreen(sWindow, sFullscreenShown ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
    }
#endif
    if (sFixedSize)
        return;
    if (gNxSettings.screenWidth > 0 && gNxSettings.screenHeight > 0)
        NxScreenRotation_Size(turns, gNxSettings.screenWidth, gNxSettings.screenHeight, &sWidth, &sHeight);
    else if (drawableWidth >= 64 && drawableHeight >= 64)
        NxScreenRotation_Size(turns, drawableWidth, drawableHeight, &sWidth, &sHeight);
    gNxBigScreen = true;
}
#endif

static bool VideoInit(void)
{
#ifdef __SWITCH__
    if (!NxGfx_Init(NULL))
        return false;
#else
    const char *size = getenv("PINBALL_SIZE");
    if (size != NULL)
        sscanf(size, "%dx%d", &sWidth, &sHeight);
    sFixedSize = size != NULL || sHeadless;
    if (getenv("PINBALL_TURN") != NULL) /* test override; do not save it */
    {
        const char *turn = getenv("PINBALL_TURN");
        sHostTurns = turn[0] >= '0' && turn[0] <= '3' && turn[1] == '\0' ? turn[0] - '0' : 0;
    }
    int windowWidth = sWidth, windowHeight = sHeight; /* 1280x720 unless PINBALL_SIZE */
    if (!sFixedSize && gNxSettings.screenWidth > 0 && gNxSettings.screenHeight > 0)
        sWidth = gNxSettings.screenWidth, sHeight = gNxSettings.screenHeight;
    sFullscreenShown = !sHeadless && gNxSettings.fullscreen;
#ifdef NX_PHONE
    /* OpenGL ES 3.2 (3.1 is enough for the shaders, with float targets). */
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
#ifdef NX_ES30
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#else
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 2);
#endif
    SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);
    sFullscreenShown = 1;
#elif defined(NX_GL41)
    /* OpenGL 4.1 core, the last macOS has (and Linux, to try it: GL41=1).
     * macOS gives a core context only to a forward-compatible one. */
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 4);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);
    /* The window's framebuffer only takes colour: what needs depth is drawn
     * into a texture first. */
    SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);
#else
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 4);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
#endif
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    sWindow = SDL_CreateWindow(NX_GAME_NAME, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, windowWidth,
                               windowHeight,
                               SDL_WINDOW_OPENGL
                                   | (sHeadless ? SDL_WINDOW_HIDDEN
                                                : SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI
                                                      | (sFullscreenShown ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0)));
    if (sWindow == NULL)
        return false;
    sGl = SDL_GL_CreateContext(sWindow);
#ifdef NX_PHONE
    if (sGl == NULL)
    {
        NxLog_Write(NX_LOG_VIDEO, "no OpenGL ES 3.2 (%s): trying 3.1", SDL_GetError());
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
        sGl = SDL_GL_CreateContext(sWindow);
    }
#endif
    if (sGl == NULL || !NxGl_Load() || !NxGfx_Init(sWindow))
        return false;
#endif
    {
        int w, h;

        NxGfx_BeginFrame(&w, &h);
#ifdef __SWITCH__
        sWidth = w, sHeight = h;
#else
        /* The window's own size unless the options or PINBALL_SIZE ask one. */
        if (!sFixedSize && !(gNxSettings.screenWidth > 0 && gNxSettings.screenHeight > 0) && w >= 64 && h >= 64)
            sWidth = w, sHeight = h;
#endif
        NxLog_Write(NX_LOG_VIDEO, "%s, screen %dx%d, picture %dx%d", NxGfx_Describe(), w, h, sWidth, sHeight);
#if defined(NX_PHONE)
        sScreenPpi = NxAndroid_PixelsPerInch();
#elif defined(__SWITCH__)
        sScreenPpi = 237; /* the handheld screen: 1280x720 on 6.2 inches (the OLED's 7: 210) */
#else
        {
            float ddpi = 0;
            if (!sHeadless && SDL_GetDisplayDPI(0, &ddpi, NULL, NULL) == 0 && ddpi > 20)
                sScreenPpi = ddpi;
        }
#endif
        if (getenv("PINBALL_PPI") != NULL) /* a phone's, to try the touch controls here */
            sScreenPpi = (float)atof(getenv("PINBALL_PPI"));
        NxLog_Write(NX_LOG_VIDEO, "screen density %.0f ppi", sScreenPpi);
    }
    if (!MakeTargets() || !FeDraw_Init())
        return false;
    NxGfx_EndFrame(false, 0);
    sGfxReady = true;
    return true;
}

/* What draws the game, which needs its models. */
static bool RenderersInit(void)
{
    int w, h;

    NxGfx_BeginFrame(&w, &h);
    if (!NxTable_Init() || !NxMenu_Init() || !NxClassic_Init())
    {
        NxLog_Write(NX_LOG_ERROR, "table renderer failed to start");
        return false;
    }
    NxGfx_EndFrame(false, 0);
    if (sGfxBench)
        NxGfxBench_Run();
    sVideoReady = true;
    return true;
}

/* The GBA picture: the largest 3:2 area of the screen, unfiltered. */
static void DrawGbaPicture(const uint16_t *frame)
{
    float scale = sHeight / (float)NX_GBA_HEIGHT, w;

    if (NX_GBA_WIDTH * scale > sWidth)
        scale = sWidth / (float)NX_GBA_WIDTH;
    w = NX_GBA_WIDTH * scale;
    /* RGB5A1 (GL's UNSIGNED_SHORT_5_5_5_1 order) to RGBA8. */
    for (unsigned i = 0; i < NX_FRAME_STRIDE * NX_GBA_HEIGHT; i++)
    {
        unsigned p = frame[i], r = p >> 11, g = (p >> 6) & 31, b = (p >> 1) & 31;
        sGbaPixels[i] = (r << 3 | r >> 2) | (g << 3 | g >> 2) << 8 | (b << 3 | b >> 2) << 16 | (p & 1 ? 0xFFu << 24 : 0);
    }
    NxGfx_Upload(sGbaTex, 0, 0, 0, NX_FRAME_STRIDE, NX_GBA_HEIGHT, sGbaPixels, 0);
    NxTable_DrawImage(sGbaTex, (sWidth - w) / 2, (sHeight - NX_GBA_HEIGHT * scale) / 2, w * NX_FRAME_STRIDE / NX_GBA_WIDTH,
                      NX_GBA_HEIGHT * scale, sWidth, sHeight);
}

uint64_t NxPlatform_Trace(const char *section, uint64_t start)
{
    if (!sTrace.on)
        return 0;
    uint64_t now = NxPlatform_Micros();
    /* The same section again in a frame: added to its time. */
    for (unsigned i = 0; i < sTrace.count; i++)
        if (strcmp(sTrace.sections[i].name, section) == 0)
        {
            sTrace.sections[i].us += (uint32_t)(now - start);
            return now;
        }
    if (sTrace.count < sizeof(sTrace.sections) / sizeof(sTrace.sections[0]))
        sTrace.sections[sTrace.count].name = section, sTrace.sections[sTrace.count++].us = (uint32_t)(now - start);
    return now;
}

void NxPlatform_TraceWindow(unsigned frames)
{
    if (sTrace.on && frames > sTrace.window)
        sTrace.window = frames;
}

/* Where a frame's time goes, logged every 300 frames: the game and its
 * bridges (from one present to the next), drawing (CPU side, GL calls
 * queued) and the swap (waiting for the GPU and vsync). */
static struct
{
    uint64_t last, game, draw, swap;
    unsigned frames;
    /* Hitches: the longest present-to-present time, and how many went past
     * 25 ms (a frame shown twice or more at 60 Hz). */
    uint64_t worst;
    unsigned late, hitchesLogged;
    /* The GPU's side, from timestamps at a present's start and end read
     * back four frames later: its time on the frame (busy), and from one
     * frame's start to the next (period). Busy well under period: the GPU
     * waits on something (the CPU, a sync) rather than being the limit. */
    unsigned gpuFrames;
    uint64_t gpuBusy, gpuPeriod, gpuLastStart;
    /* What the renderer asked of the driver (NxGfx_Stats), summed. */
    NxGfxStats gfx;
} sFrameProfile;

/* trace=1: this frame's line, if it is due (NxPlatform_Trace). */
static void TraceFrame(uint64_t last, uint64_t t0, uint64_t t1, uint64_t now)
{
    char line[1024];
    uint64_t interval = now - last;
    int n;

    if (interval > 18000 || sTrace.window > 0)
    {
        n = snprintf(line, sizeof(line), "trace %u: %.1f ms (game %.1f, draw %.1f, swap %.1f) audio %.1f", sFrameCount,
                     interval / 1e3, (t0 - last) / 1e3, (t1 - t0) / 1e3, (now - t1) / 1e3,
                     sTrace.audio < 1000 ? sTrace.audio : -1.0f);
        for (unsigned i = 0; i < sTrace.count && n > 0 && n < (int)sizeof(line); i++)
            if (sTrace.sections[i].us >= 100)
                n += snprintf(line + n, sizeof(line) - n, "%s %s %.1f", i == 0 ? ";" : ",", sTrace.sections[i].name,
                              sTrace.sections[i].us / 1e3);
        NxLog_Write(NX_LOG_VIDEO, "%s", line);
    }
    if (sTrace.window > 0)
        sTrace.window--;
    sTrace.count = 0;
    sTrace.audio = 1e9f;
}

#ifndef __SWITCH__
/* How frames are paced (PaceFrame). */
static struct
{
    int refresh;  /* the display's, Hz (0: not known) */
    int interval; /* refreshes a frame is shown for */
    bool timer;   /* held to 60 a second by a timer */
    bool distrust; /* this display's vsync did not hold the frames */
    unsigned frames;
    uint64_t windowStart;
} sPace = {.interval = 1, .timer = true};
static uint64_t sNextFrame;
/* unpaced=1 (a test): as many frames as the machine gives, the game running
 * fast with them: what a frame costs with the CPU and the GPU at full clock
 * (a phone lowers both while the frames fit in the display's refresh). */
static bool sUnpaced;
#endif

/* Marks 14 and 15 (nx_gfx.h): the frame's start and end on the GPU. */
static void GpuFrameBegin(void)
{
    uint64_t start, end;

    if (NxGfx_MarkStamp(14, &start) && NxGfx_MarkStamp(15, &end))
    {
        if (sFrameProfile.gpuLastStart != 0 && start > sFrameProfile.gpuLastStart)
        {
            sFrameProfile.gpuBusy += end > start ? end - start : 0;
            sFrameProfile.gpuPeriod += start - sFrameProfile.gpuLastStart;
            sFrameProfile.gpuFrames++;
        }
        sFrameProfile.gpuLastStart = start;
    }
    NxGfx_Mark(14);
}

static void GpuFrameEnd(void)
{
    NxGfx_Mark(15);
}

#ifdef __SWITCH__
/* The motion sensor, for the picture's turn in handheld (nx_orient.h): the
 * handheld Joy-Cons' (the Lite's own), else the console's own (the
 * SevenSixAxisSensor, read with the Joy-Cons taken off). */
static struct
{
    bool started, console;
    HidSixAxisSensorHandle handles[2];
    int handleCount;
    NxOrient orient;
    int side;          /* the portrait side last seen (1 or 3), for portrait fixed */
    bool log;          /* sensorlog=1: the samples in the log, twice a second */
    uint64_t lastLog;
} sMotion;

static void SwitchMotionStart(void)
{
    Result handheld, console;

    sMotion.started = true;
    sMotion.side = 1;
    NxOrient_Reset(&sMotion.orient);
    /* (Two handles refused on the console, 2026-12-19: libnx's BadInput.) */
    sMotion.handleCount = 2;
    handheld = hidGetSixAxisSensorHandles(sMotion.handles, 2, HidNpadIdType_Handheld, HidNpadStyleTag_NpadHandheld);
    if (R_FAILED(handheld))
        sMotion.handleCount = 1,
        handheld = hidGetSixAxisSensorHandles(sMotion.handles, 1, HidNpadIdType_Handheld, HidNpadStyleTag_NpadHandheld);
    if (R_FAILED(handheld))
        sMotion.handleCount = 0;
    else
    {
        for (int i = 0; i < sMotion.handleCount; i++)
            if (R_FAILED(hidStartSixAxisSensor(sMotion.handles[i])))
                handheld = 1;
    }
    console = hidInitializeSevenSixAxisSensor();
    if (R_SUCCEEDED(console))
        console = hidStartSevenSixAxisSensor();
    sMotion.console = R_SUCCEEDED(console);
    NxLog_Write(NX_LOG_INFO, "motion: handheld sensors 0x%x, console sensor 0x%x", (unsigned)handheld, (unsigned)console);
}

/* A sample (each PollEvents), into the turn. The console's sensor gives
 * gravity itself (lying face up: z -1; held upright in landscape: y -1),
 * x to the screen's right, y to its top, z out of its face (seen on the
 * console, sensorlog=1); the Joy-Cons' are taken to be the same. */
static void SwitchMotion(void)
{
    HidSixAxisSensorState st[2] = {0};
    HidSevenSixAxisSensorState seven = {0};
    bool joyCons = false, attached, have[2] = {false, false}, sevenHave = false;
    uint64_t micros = NxPlatform_Micros();
    size_t total = 0;
    float g[3];

    if (gNxSettings.orientation == NX_ORIENT_LANDSCAPE && !sMotion.log)
        return;
    if (!sMotion.started)
        SwitchMotionStart();
    if (appletGetOperationMode() == AppletOperationMode_Console)
    {
        NxOrient_Reset(&sMotion.orient); /* out of the dock: from what is seen then */
        return;
    }
    attached = (hidGetNpadStyleSet(HidNpadIdType_Handheld) & HidNpadStyleTag_NpadHandheld) != 0;
    for (int i = 0; i < sMotion.handleCount && attached; i++)
        have[i] = hidGetSixAxisSensorStates(sMotion.handles[i], &st[i], 1) == 1
               && (st[i].attributes & HidSixAxisSensorAttribute_IsConnected);
    if (sMotion.console && R_SUCCEEDED(hidGetSevenSixAxisSensorStates(&seven, 1, &total)) && total > 0)
        sevenHave = true;
    /* The console's own first (seen working, with the Joy-Cons on and off);
     * its first three floats are the acceleration. */
    if (sevenHave)
        NxOrient_Feed(&sMotion.orient, seven.unk_x18[0], -seven.unk_x18[1], -seven.unk_x18[2], micros);
    for (int i = 0; i < 2 && !joyCons && !sevenHave; i++)
        if (have[i])
        {
            g[0] = st[i].acceleration.x, g[1] = -st[i].acceleration.y, g[2] = -st[i].acceleration.z;
            NxOrient_Feed(&sMotion.orient, g[0], g[1], g[2], micros);
            joyCons = true;
        }
    if (sMotion.orient.turn != 0)
        sMotion.side = sMotion.orient.turn;
    if (sMotion.log && micros - sMotion.lastLog > 500000)
    {
        sMotion.lastLog = micros;
        NxLog_Write(NX_LOG_INFO,
                    "motion: joycons %d, left %d (%.2f %.2f %.2f), right %d (%.2f %.2f %.2f), console %d (%.2f %.2f %.2f | "
                    "%.2f %.2f %.2f), turn %d",
                    attached, have[0], st[0].acceleration.x, st[0].acceleration.y, st[0].acceleration.z, have[1],
                    st[1].acceleration.x, st[1].acceleration.y, st[1].acceleration.z, sevenHave, seven.unk_x18[0],
                    seven.unk_x18[1], seven.unk_x18[2], seven.unk_x18[3], seven.unk_x18[4], seven.unk_x18[5],
                    sMotion.orient.turn);
    }
}

/* The picture's turn now: handheld only, as the option says. */
static int SwitchTurns(void)
{
    if (appletGetOperationMode() == AppletOperationMode_Console) /* (read here: before the first sample too) */
        return 0;
    switch (gNxSettings.orientation)
    {
    case NX_ORIENT_LANDSCAPE:
        return 0;
    case NX_ORIENT_PORTRAIT:
        return sMotion.side == 3 ? 3 : 1;
    default:
        return sMotion.orient.turn;
    }
}
#endif

/* The mouse acting as a finger follows the setting (PC). */

static void TouchScreen(void)
{
    static int mouseTouch = -1;

    NxTouch_SetScreen(sWidth, sHeight, sScreenPpi / (sShownScale > 0 ? sShownScale : 1));
    if (mouseTouch != gNxSettings.touch)
    {
        mouseTouch = gNxSettings.touch;
        SDL_SetHint(SDL_HINT_MOUSE_TOUCH_EVENTS, mouseTouch ? "1" : "0");
    }
}

#ifdef NX_PHONE_HOST
/* The screen as it is, the deck too (a test). */
static void DumpWhole(uint32_t number, int w, int h)
{
    uint8_t *rgba = malloc((size_t)w * h * 4), *bgr = malloc((size_t)w * h * 3);
    char name[64];

    NxGfx_ReadPixels(NULL, 0, 0, w, h, (uint32_t *)rgba);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            for (int k = 0; k < 3; k++)
                bgr[((size_t)y * w + x) * 3 + k] = rgba[((size_t)(h - 1 - y) * w + x) * 4 + 2 - k];
    snprintf(name, sizeof(name), "whole_%05lu.bmp", (unsigned long)number);
    WriteBmp(name, bgr, w, h);
    free(rgba), free(bgr);
}
#endif

static void Present(const uint16_t *frame, bool dump)
{
    uint64_t t0 = NxPlatform_Micros(), t1;
    FeMenuState menu;

    if (sFrameProfile.last != 0)
        sFrameProfile.game += t0 - sFrameProfile.last;
    if (!sVideoReady && !FeFirstRun_Active())
        return;
    {
        int w, h;

        NxGfx_BeginFrame(&w, &h);
        {
            int turns = sTurns;
#ifdef __SWITCH__
            /* Docked or handheld: the picture follows the screen's size,
             * turned when the console is held upright. */
            turns = SwitchTurns();
            NxScreenRotation_Size(turns, w, h, &sWidth, &sHeight);
            gNxBigScreen = h > 720;
#else
            NxFold_Frame(w, h, !FeFirstRun_Active());
            turns = sHostTurns >= 0 ? sHostTurns : 0;
#ifndef NX_FIXED_SCREEN
            if (sHostTurns < 0)
                turns = gNxSettings.screenRotation;
#endif
            if (sHeadless)
                turns = 0;
            {
                NxFoldRect part = NxFold_Picture();
                FollowDisplaySettings(part.width, part.height, turns);
#ifdef NX_PHONE_HOST
                NxScreenRotation_Size(turns, part.width, part.height, &sWidth, &sHeight);
#endif
            }
            /* Keep the existing debug override's full-screen-sized picture. */
            if (sHostTurns >= 0 && turns != 0)
                NxScreenRotation_Size(turns, w, h, &sWidth, &sHeight);
#endif
            if (turns != sTurns)
            {
                NxTouch_Reset(); /* a finger held in the old coordinate space */
                NxLog_Write(NX_LOG_VIDEO, "picture turned %d (%dx%d on a %dx%d screen)", turns, sWidth, sHeight, w, h);
            }
            sTurns = turns;
        }
        PickOutput(w, h);
        if (sOut == NULL)
            return;
        TouchScreen();
        GpuFrameBegin();
        /* Each of these draws over the whole picture (its first pass on
         * it clears or covers it); the GBA picture, or nothing, does not. */
#ifdef ROM_IMPORT
        if (FeLanguage_Active())
            FeLanguage_Draw(sOut, sWidth, sHeight);
        else if (FeModels_Active())
            FeModels_Draw(sOut, sWidth, sHeight);
        else
#endif
        if (FeRom_Active())
            FeRom_Draw(sOut, sWidth, sHeight);
        else if (FeAddGb_Active())
            FeAddGb_Draw(sOut, sWidth, sHeight);
        else if (FeUnlock_Active())
            FeUnlock_Draw(sOut, sWidth, sHeight);
        else if (FeAddon_Draw(sOut, sWidth, sHeight))
            ;
        else if (FeGameBoy_Active())
        {
            FeBoardState board;

            FeGameBoy_Draw(sOut, sWidth, sHeight);
            FeBoard_Draw(sOut, sWidth, sHeight, FeGameBoy_BoardState(&board) ? &board : NULL);
        }
        else if (sClassicFrame != NULL)
        {
            FeBoardState board; /* (the pause alone) */

            NxClassic_Draw(sClassicFrame, sOut, sWidth, sHeight);
            FeBoard_Draw(sOut, sWidth, sHeight, NxFrontend_BoardState(&board) ? &board : NULL);
            FeGuide_Draw(sOut, sWidth, sHeight);
        }
        else if (sBoardFrame != NULL && sTableState != NULL)
        {
            FeBoardState board;

            float covered[4];

            NxTable_Covered(FeOptions_Covers(sWidth, sHeight, covered) ? covered : NULL);
            NxTable_Draw(sBoardFrame, sTableState, sOut);
            FeBoard_Draw(sOut, sWidth, sHeight, NxFrontend_BoardState(&board) ? &board : NULL);
            FeGuide_Draw(sOut, sWidth, sHeight);
        }
        else if (FeUpdate_IsOpen() && !FeNews_IsOpen()) /* (the news go over the menu) */
            FeUpdate_Draw(sOut, sWidth, sHeight);
        else if (FeCollection_IsOpen())
            FeCollection_Draw(sOut, sWidth, sHeight);
        else if (FeIntro_Active())
        {
            /* The menus' pictures, a little each frame, for their first
             * frame not to stall. */
            FeMenu_Preload(1500);
            FeIntro_Draw(sOut, sWidth, sHeight);
        }
        else if (NxFrontend_MenuState(&menu))
        {
            FeMenu_Draw(sOut, sWidth, sHeight, &menu);
            /* A field chosen: its table is made over the frames that
             * close the menu, a part each, rather than on the board's first
             * frame (a new game is in classic mode as the setting has it). */
            if (menu.screen == FE_MENU_FIELD_SELECT && menu.fieldState == FE_FIELD_CONFIRMED && menu.page == 0
                && !gNxSettings.classic)
                NxTable_PrepareStep(menu.field, sWidth, sHeight);
        }
        else
        {
            NxGfx_SetTarget(sOut, NULL);
            NxGfx_ClearColour(0, 0, 0, 1);
            if (!sBlank && frame != NULL)
                DrawGbaPicture(frame);
        }
        if (!FeFirstRun_Active())
        {
            NxGfx_SetTarget(sOut, NULL);
            FeOptions_DrawOverlay(sOut, sWidth, sHeight);
            FeAddon_DrawOver(sOut, sWidth, sHeight);
            if (FeNews_IsOpen())
                FeNews_Draw(sOut, sWidth, sHeight);
            if (FeQuit_IsOpen())
                FeQuit_Draw(sOut, sWidth, sHeight);
            NxGfx_SetTarget(sOut, NULL);
            NxTouch_Draw(sWidth, sHeight);
        }
        NxGfx_Mark(NX_TABLE_MARK_MENUS);
        {
            /* The picture kept whole and in proportion on the screen. */
            int tw, th;
            NxScreenRotation_Size(sTurns, sWidth, sHeight, &tw, &th);
#ifdef __SWITCH__
            NxFoldRect part = {0, 0, w, h};
#else
            NxFoldRect part = NxFold_Picture(), deck;
#endif
            float scale = fminf(part.width / (float)tw, part.height / (float)th);
            int dw = (int)(tw * scale), dh = (int)(th * scale);

            sShownScale = scale;
            sShownX = part.x + (part.width - dw) / 2.0f, sShownY = part.y + (part.height - dh) / 2.0f;
            sScreenW = w, sScreenH = h;
#ifdef NX_PHONE_HOST
            const bool shows = !sHeadless || NxFold_Deck(NULL); /* (a test looks at the whole screen) */
#else
            const bool shows = !sHeadless;
#endif
            if (shows && sOut == sOutTex && sTurns != 0)
                FeDraw_TurnedToScreen(sOutTex, sWidth, sHeight, sTurns, w, h, sShownX, sShownY, scale);
            else if (shows && sOut == sOutTex)
            {
                NxGfx_SetScreenTarget();
                if (dw != w || dh != h)
                    NxGfx_ClearColour(0, 0, 0, 1);
                else
                    NxGfx_Discard(true, false);
                /* (Rows from the bottom.) */
                NxGfx_BlitToScreen(sOutTex, 0, 0, sWidth, sHeight, (int)sShownX, h - (int)sShownY - dh, dw, dh);
            }
#ifndef __SWITCH__
            if (shows && NxFold_Deck(&deck))
            {
                NxGfx_SetScreenTarget();
                NxTouch_DrawDeck(&deck, w, h, sScreenPpi);
            }
#endif
        }
        GpuFrameEnd();
        if (dump)
        {
            DumpScreen(sFrameCount);
#ifdef NX_PHONE_HOST
            if (NxFold_Deck(NULL))
                DumpWhole(sFrameCount, w, h);
#endif
            if (sClassicFrame != NULL)
                DumpClassic(sFrameCount);
        }
        t1 = NxPlatform_Micros();
#ifdef __SWITCH__
        NxGfx_EndFrame(!sHeadless, 1);
#else
        NxGfx_EndFrame(!sHeadless, sHeadless ? 0 : sPace.interval);
#endif
    }
    {
        uint64_t now = NxPlatform_Micros();
        if (sFrameProfile.last != 0)
        {
            uint64_t interval = now - sFrameProfile.last;
            NxSettings_AdaptFrame((unsigned)(interval > 1000000 ? 1000000 : interval));
            if (interval > sFrameProfile.worst)
                sFrameProfile.worst = interval;
            sFrameProfile.late += interval > 25000;
            if (interval > 25000 && sFrameProfile.hitchesLogged < 30)
            {
                /* The first few, each with where its time went. */
                sFrameProfile.hitchesLogged++;
                NxLog_Write(NX_LOG_VIDEO, "hitch at frame %u: %.1f ms (game %.1f, draw %.1f, swap %.1f)", sFrameCount,
                            interval / 1e3, (t0 - sFrameProfile.last) / 1e3, (t1 - t0) / 1e3, (now - t1) / 1e3);
            }
            if (sTrace.on)
                TraceFrame(sFrameProfile.last, t0, t1, now);
        }
        sFrameProfile.last = now;
    }
    sFrameProfile.draw += t1 - t0;
    sFrameProfile.swap += sFrameProfile.last - t1;
    {
        NxGfxStats stats;

        NxGfx_Stats(&stats);
        sFrameProfile.gfx.passes += stats.passes, sFrameProfile.gfx.draws += stats.draws;
        sFrameProfile.gfx.flushes += stats.flushes, sFrameProfile.gfx.copies += stats.copies;
        sFrameProfile.gfx.vertexBytes += stats.vertexBytes, sFrameProfile.gfx.uniformBytes += stats.uniformBytes;
        sFrameProfile.gfx.uploads += stats.uploads, sFrameProfile.gfx.uploadBytes += stats.uploadBytes;
        sFrameProfile.gfx.mipmaps += stats.mipmaps;
    }
    if (++sFrameProfile.frames == 300)
    {
        static uint64_t start;
        uint64_t now = sFrameProfile.last;
        if (start != 0)
            NxLog_Write(NX_LOG_VIDEO,
                        "frame: %.1f fps, ms game %.2f draw %.2f swap %.2f, gpu busy %.2f period %.2f, worst %.1f, "
                        "%u late (%dx%d)",
                        300e6 / (double)(now - start), sFrameProfile.game / 300e3, sFrameProfile.draw / 300e3,
                        sFrameProfile.swap / 300e3,
                        sFrameProfile.gpuFrames ? sFrameProfile.gpuBusy / 1e3 / sFrameProfile.gpuFrames : 0.0,
                        sFrameProfile.gpuFrames ? sFrameProfile.gpuPeriod / 1e3 / sFrameProfile.gpuFrames : 0.0,
                        sFrameProfile.worst / 1e3, sFrameProfile.late, sWidth, sHeight);
        if (start != 0 && sFrameProfile.gfx.passes != 0)
            NxLog_Write(NX_LOG_VIDEO,
                        "gfx a frame: %.1f passes, %.1f draws in %.1f batches, %.1f copies, %.2f mip chains; "
                        "kB: vertices %.1f, uniforms %.1f, textures %.1f in %.1f uploads",
                        sFrameProfile.gfx.passes / 300.0, sFrameProfile.gfx.draws / 300.0,
                        sFrameProfile.gfx.flushes / 300.0, sFrameProfile.gfx.copies / 300.0,
                        sFrameProfile.gfx.mipmaps / 300.0, sFrameProfile.gfx.vertexBytes / 300e3,
                        sFrameProfile.gfx.uniformBytes / 300e3, sFrameProfile.gfx.uploadBytes / 300e3,
                        sFrameProfile.gfx.uploads / 300.0);
        memset(&sFrameProfile.gfx, 0, sizeof(sFrameProfile.gfx));
        if (start != 0 && sAudio != 0)
            NxLog_Write(NX_LOG_AUDIO, "audio queue: %u dropped, %u nearly empty, least %u frames", sAudioStats.dropped,
                        sAudioStats.low, sAudioStats.least == UINT32_MAX ? 0 : sAudioStats.least);
        sAudioStats.dropped = sAudioStats.low = 0;
        sAudioStats.least = UINT32_MAX;
        start = now;
        sFrameProfile.frames = 0;
        sFrameProfile.game = sFrameProfile.draw = sFrameProfile.swap = 0;
        sFrameProfile.gpuBusy = sFrameProfile.gpuPeriod = 0;
        sFrameProfile.gpuFrames = 0;
        sFrameProfile.worst = 0, sFrameProfile.late = 0;
    }
}

/* ── Audio ────────────────────────────────────────────────────────────── */

/* The device: SDL's, or on the Switch nx_audio_switch.c (whose header says
 * why). sAudio is non-zero once one is open. */
static uint32_t AudioQueued(void)
{
#ifdef __SWITCH__
    return NxAudioSwitch_Queued();
#else
    return SDL_GetQueuedAudioSize(sAudio);
#endif
}

static void AudioPut(const int16_t *samples, int frames)
{
#ifdef __SWITCH__
    if (!NxAudioSwitch_Queue(samples, frames))
        sAudioStats.dropped++;
#else
    SDL_QueueAudio(sAudio, samples, (Uint32)frames * 4);
#endif
}

static void AudioPause(bool paused)
{
#ifdef __SWITCH__
    NxAudioSwitch_Pause(paused);
#else
    SDL_PauseAudioDevice(sAudio, paused);
#endif
}

static void AudioClear(void)
{
#ifdef __SWITCH__
    NxAudioSwitch_Clear();
#else
    SDL_ClearQueuedAudio(sAudio);
#endif
}

static void AudioInit(void)
{
#ifdef __SWITCH__
    if (!NxAudioSwitch_Open())
    {
        NxLog_Write(NX_LOG_AUDIO, "no audio: audren failed at %s", NxAudioSwitch_Failed());
        return;
    }
    sAudio = 1;
    sAudioOutRate = NxAudioSwitch_Rate();
#else
    SDL_AudioSpec want = {0}, have;

    want.freq = AUDIO_OUT_RATE;
    want.format = AUDIO_S16SYS;
    want.channels = 2;
    want.samples = 1024;
    sAudio = SDL_OpenAudioDevice(NULL, 0, &want, &have, SDL_AUDIO_ALLOW_FREQUENCY_CHANGE);
    if (sAudio == 0)
    {
        NxLog_Write(NX_LOG_AUDIO, "no audio: %s", SDL_GetError());
        return;
    }
    sAudioOutRate = have.freq;
#endif
    /* Blackman-windowed sinc, cut off a little under the lower of the two
     * Nyquist rates; tap k of phase p weighs input sample k - TAPS/2 + 1
     * for an output p / PHASES past the last of those before it. */
    {
        float cutoff = 0.95f * (sAudioOutRate < AUDIO_RATE ? (float)sAudioOutRate / AUDIO_RATE : 1.0f);

        for (int p = 0; p <= AUDIO_PHASES; p++)
        {
            float sum = 0;

            for (int k = 0; k < AUDIO_TAPS; k++)
            {
                float x = (float)(k - AUDIO_TAPS / 2 + 1) - (float)p / AUDIO_PHASES;
                float w = 0.42f + 0.5f * cosf(3.14159265f * x / (AUDIO_TAPS / 2)) +
                          0.08f * cosf(2 * 3.14159265f * x / (AUDIO_TAPS / 2));
                float t = 3.14159265f * cutoff * x;
                float v = (fabsf(x) >= AUDIO_TAPS / 2 ? 0 : w) * (x == 0 ? 1 : sinf(t) / t);

                sSincTable[p][k] = v;
                sum += v;
            }
            for (int k = 0; k < AUDIO_TAPS; k++)
                sSincTable[p][k] /= sum;
        }
    }
    /* Unpaused by NxAudio_Queue once AUDIO_TARGET_FRAMES are queued. */
    NxLog_Write(NX_LOG_AUDIO, "audio: %d Hz stereo, the game's %d Hz converted", sAudioOutRate, AUDIO_RATE);
}

/* Set while the game waits (its sound engine does not run): a remastered
 * song waits with it. */
static bool sAudioHeld;

void NxAudio_Queue(const int32_t *samples, int frames)
{
    int16_t out[2048 * 2];

    if (frames <= 0)
        return;
#ifdef ROM_IMPORT
    if (sRecord.on)
        return;
#endif
    if (frames > 2048)
        frames = 2048;
    int volume = gNxSettings.volume; /* percent */

    if (volume == 100)
    {
        for (int i = 0; i < frames * 2; i++)
        {
            int32_t v = samples[i] >> 8;

            out[i] = v > 32767 ? 32767 : v < -32768 ? -32768 : (int16_t)v;
        }
    }
    else
    {
        for (int i = 0; i < frames * 2; i++)
        {
            int32_t v = (int32_t)((int64_t)samples[i] * volume / 100 >> 8);

            out[i] = v > 32767 ? 32767 : v < -32768 ? -32768 : (int16_t)v;
        }
    }
    if (!sAudioHeld)
    {
        NxMusic_Mix(out, frames, AUDIO_RATE);
        NxGbCries_Mix(out, frames);
    }
    NxSfx_Mix(out, frames, AUDIO_RATE);
    if (sWav != NULL)
    {
        fwrite(out, 4, (size_t)frames, sWav);
        sWavBytes += (uint32_t)frames * 4;
    }
    if (sAudio == 0)
        return;
    /* In output frames of 1/60 s. */
    float frameBytes = sAudioOutRate / 60.0f * 4, fill = (float)AudioQueued() / frameBytes;
    if (sAudioRunning && (Uint32)fill < sAudioStats.least)
        sAudioStats.least = (Uint32)fill;
    if (sAudioRunning && fill < 1)
        sAudioStats.low++;
    if (fill < sTrace.audio)
        sTrace.audio = fill;
    /* Keep the latency bounded: drop a frame when too much is queued. */
    if (fill > AUDIO_MAX_QUEUED_FRAMES)
    {
        sAudioStats.dropped++;
        return;
    }
    /* Converted to the device's rate, nudged a little towards the target
     * fill (a fraction of a sample a frame, not heard). The input runs on
     * from the last AUDIO_TAPS samples of the frame before. */
    {
        enum { HISTORY = AUDIO_TAPS };
        static float inL[HISTORY + 2048], inR[HISTORY + 2048];
        static int16_t converted[2600 * 2];
        static double pos = HISTORY / 2 - 1; /* input position of the next output sample */
        float error = (AUDIO_TARGET_FRAMES - fill) / AUDIO_TARGET_FRAMES;
        double step = (double)AUDIO_RATE / sAudioOutRate *
                      (1.0 - AUDIO_RATE_NUDGE * (error > 1 ? 1 : error < -1 ? -1 : error));
        int total = HISTORY + frames, count = 0;

        for (int i = 0; i < frames; i++)
        {
            inL[HISTORY + i] = out[i * 2];
            inR[HISTORY + i] = out[i * 2 + 1];
        }
        while (count < 2600)
        {
            int base = (int)pos;
            float frac = (float)(pos - base) * AUDIO_PHASES;
            int phase = (int)frac;
            float t = frac - phase, l = 0, r = 0;
            const float *h0 = sSincTable[phase], *h1 = sSincTable[phase + 1];
            const float *xL = &inL[base - AUDIO_TAPS / 2 + 1];
            const float *xR = &inR[base - AUDIO_TAPS / 2 + 1];

            if (base + AUDIO_TAPS / 2 >= total)
                break;
            for (int k = 0; k < AUDIO_TAPS; k++)
            {
                float h = h0[k] + (h1[k] - h0[k]) * t;
                l += xL[k] * h;
                r += xR[k] * h;
            }
            converted[count * 2] = (int16_t)(l > 32767 ? 32767 : l < -32768 ? -32768 : l);
            converted[count * 2 + 1] = (int16_t)(r > 32767 ? 32767 : r < -32768 ? -32768 : r);
            count++;
            pos += step;
        }
        /* The last HISTORY samples become the next frame's history. */
        memmove(inL, &inL[frames], HISTORY * sizeof(float));
        memmove(inR, &inR[frames], HISTORY * sizeof(float));
        pos -= frames;
        AudioPut(converted, count);
    }
    if (!sAudioRunning && AudioQueued() >= (Uint32)(frameBytes * AUDIO_TARGET_FRAMES))
    {
        sAudioRunning = true;
        AudioPause(false);
    }
}

/* ── Frame loop ───────────────────────────────────────────────────────── */

uint64_t NxPlatform_Micros(void)
{
    static uint64_t sFreq;

    if (!sFreq)
        sFreq = SDL_GetPerformanceFrequency();
    return SDL_GetPerformanceCounter() * 1000000 / sFreq;
}

bool NxPlatform_AudioLog(void)
{
    return sAudioLog;
}

uint32_t NxPlatform_FrameCount(void)
{
    return sFrameCount;
}

#ifndef __SWITCH__
struct SDL_Window *NxPlatform_SdlWindow(void)
{
    return sWindow;
}
#endif

bool NxPlatform_Headless(void)
{
    return sHeadless;
}

bool NxPlatform_FrameDumpDue(void)
{
    for (unsigned i = 0; i < sDumpCount; i++)
        if (sDumpFrames[i] == sFrameCount)
            return true;
    return false;
}

#ifdef __SWITCH__
/* The Switch's touch screen, read from hid: SDL reads it only with its own
 * video, which the port does not start (deko3d draws). Docked there is no
 * screen to touch: the controls hide, the setting kept for handheld. The
 * screen reports 1280x720 whatever the picture's size. */
static void SwitchTouch(void)
{
    static bool ready;
    static struct
    {
        uint32_t id;
        float x, y; /* where it was last: a lift is a tap there */
    } held[16], now[16];
    static int heldCount;
    static uint64_t last;
    HidTouchScreenState st = {0};
    bool docked = appletGetOperationMode() == AppletOperationMode_Console;
    uint64_t micros = NxPlatform_Micros();

    NxTouch_SetHasScreen(!docked);
    if (!ready)
    {
        hidInitializeTouchScreen();
        ready = true;
    }
    /* Back from HOME or sleep (or a long load): a finger lifted meanwhile
     * is no tap where it was. Those down are forgotten; they touch again. */
    if (last != 0 && micros - last > 500000)
    {
        NxTouch_Forget();
        heldCount = 0;
    }
    last = micros;
    if (hidGetTouchScreenStates(&st, 1) == 0)
        return;
    if (st.count < 0 || st.count > 16 || docked)
        st.count = 0;
    /* Lifted: held before, not now. */
    for (int i = 0; i < heldCount; i++)
    {
        bool still = false;

        for (int j = 0; j < st.count && !still; j++)
            still = st.touches[j].finger_id == held[i].id;
        if (!still)
            NxTouch_Finger(held[i].id, NX_TOUCH_UP, held[i].x, held[i].y);
    }
    for (int j = 0; j < st.count; j++)
    {
        const HidTouchState *t = &st.touches[j];
        bool was = false;
        float x, y;

        ScreenToPicture(t->x / 1280.0f * sScreenW, t->y / 720.0f * sScreenH, &x, &y);

        for (int i = 0; i < heldCount && !was; i++)
            was = held[i].id == t->finger_id;
        NxTouch_Finger(t->finger_id, was ? NX_TOUCH_MOVE : NX_TOUCH_DOWN, x, y);
        now[j].id = t->finger_id, now[j].x = x, now[j].y = y;
    }
    memcpy(held, now, sizeof(held));
    heldCount = st.count;
}
#endif

#ifdef FE_ADDON
static bool AddonEvent(const SDL_Event *e)
{
    float x = 0, y = 0;
    bool moved = e->type == SDL_MOUSEMOTION, pressed = e->type == SDL_MOUSEBUTTONDOWN || e->type == SDL_MOUSEBUTTONUP;

    if (FeFirstRun_Active() || Recording() || FeQuit_IsOpen())
        return false;
    if (moved || pressed || e->type == SDL_MOUSEWHEEL)
    {
        int w, h, mx = moved ? e->motion.x : e->button.x, my = moved ? e->motion.y : e->button.y;

        if (gNxSettings.touch && e->type != SDL_MOUSEWHEEL)
            return false; /* (it comes as a finger) */
        if (!moved && !pressed)
            SDL_GetMouseState(&mx, &my);
        SDL_GetWindowSize(sWindow, &w, &h);
        ScreenToPicture(mx / (float)w * sScreenW, my / (float)h * sScreenH, &x, &y);
    }
    return FeAddon_Event(e, x, y);
}
#endif

/* Escape, or Android's Back: back from what is on, and nothing is lost nor
 * closed without asking. */
static void GoBack(bool escape)
{
    uint16_t key;

    if (Recording() || FeFirstRun_Active()) /* (over a board of the recording's) */
        key = GBA_B;
    else if (FeQuit_IsOpen())
        key = GBA_B;
    else if (FeOptions_Overlay())
    {
        key = FeOptions_Capturing() ? GBA_START : GBA_B; /* (B would be the button to set) */
        NxLog_Write(NX_LOG_INFO, "back: %s", FeOptions_Capturing() ? "no button set" : "the options");
        FeOptions_Update(key, key);
        return;
    }
    else if (sInputContext == NX_INPUT_BOARD)
    {
        /* A PC's has its pause there; Android's has a button for it on the
         * screen, and opens the options. */
        if (!escape)
        {
            NxLog_Write(NX_LOG_INFO, "back: opens the options");
            FeOptions_Open(true);
            return;
        }
        key = GBA_START;
    }
    else if (sInputContext == NX_INPUT_PAUSED)
        key = FeBoard_PauseShown() ? GBA_B : GBA_START; /* (B only cancels its question) */
    else if (FeOptions_Capturing())
        key = GBA_START;
    else if (FeAddon_IsOpen() || FeUpdate_IsOpen() || FeCollection_IsOpen() || FeUnlock_Active())
        key = GBA_B;
    else if ((key = NxFrontend_BackKey()) == 0)
    {
        NxLog_Write(NX_LOG_INFO, "back: asks");
        FeQuit_Open();
        return;
    }
    NxLog_Write(NX_LOG_INFO, "back: %s", key == GBA_START ? "START" : key == GBA_A ? "A" : "B");
    sBackHeld = true, sBackKey = key, sBackFrames = 4;
}

static bool PollEvents(void)
{
    SDL_Event e;

#ifdef __SWITCH__
    SwitchTouch();
    SwitchMotion();
#endif
    while (SDL_PollEvent(&e))
    {
        if (e.type == SDL_MOUSEWHEEL && FeNews_IsOpen())
        {
            FeNews_Wheel(e.wheel.preciseY != 0 ? e.wheel.preciseY : (float)e.wheel.y); /* (a touchpad's, in parts) */
            continue;
        }
#ifdef FE_ADDON
        if (AddonEvent(&e))
            continue;
#endif
        switch (e.type)
        {
        case SDL_QUIT:
            return false;
        case SDL_CONTROLLERDEVICEADDED:
            OpenPad(e.cdevice.which);
            break;
        case SDL_CONTROLLERDEVICEREMOVED:
            ClosePad(e.cdevice.which);
            break;
        case SDL_CONTROLLERBUTTONDOWN:
        case SDL_CONTROLLERBUTTONUP:
        case SDL_CONTROLLERAXISMOTION:
            PadEvent(&e);
            break;
        case SDL_FINGERDOWN:
        case SDL_FINGERMOTION:
        case SDL_FINGERUP:
        {
            /* Normalised to the window: into the picture's pixels. */
            float x, y;
            int phase = e.type == SDL_FINGERDOWN ? NX_TOUCH_DOWN : e.type == SDL_FINGERUP ? NX_TOUCH_UP : NX_TOUCH_MOVE;

#ifndef __SWITCH__
            {
                /* The controls' deck, on a screen half folded, takes its own. */
                int64_t id = (int64_t)e.tfinger.touchId * 64 + e.tfinger.fingerId;
                NxFoldRect deck;

                if (NxFold_Deck(&deck)
                    && NxTouch_DeckFinger(id, phase, e.tfinger.x * sScreenW - deck.x, e.tfinger.y * sScreenH - deck.y,
                                          deck.width, deck.height, sScreenPpi))
                    break;
            }
#endif
            ScreenToPicture(e.tfinger.x * sScreenW, e.tfinger.y * sScreenH, &x, &y);
            /* A finger is a finger, the mouse one only when asked (touch on). */
            NxTouch_Finger((int64_t)e.tfinger.touchId * 64 + e.tfinger.fingerId, phase, x, y);
            break;
        }
        case SDL_MOUSEBUTTONUP:
            /* The first run's screens (and a ROM's) take the mouse too: there
             * are no options yet to turn the touch controls on. */
            if (FeFirstRun_Active() && !gNxSettings.touch && e.button.button == SDL_BUTTON_LEFT)
            {
                int w, h;
                float x, y;

                SDL_GetWindowSize(sWindow, &w, &h);
                ScreenToPicture(e.button.x / (float)w * sScreenW, e.button.y / (float)h * sScreenH, &x, &y);
                NxTouch_Click(x, y);
            }
            break;
        case SDL_MOUSEWHEEL:
            if (FeRom_Active())
                FeRom_Update(e.wheel.y > 0 ? GBA_UP : e.wheel.y < 0 ? GBA_DOWN : 0);
            break;
        case SDL_DROPFILE:
            FeRom_Take(e.drop.file, NULL);
            SDL_free(e.drop.file);
            break;
        case SDL_APP_WILLENTERBACKGROUND:
            /* Android may end the process from the background: save now. */
            sSaveDirty |= sSram != NULL;
            FlushSave(true);
            NxGameBoy_Flush();
            NxProfile_Flush(true);
#ifdef ROM_IMPORT
            if (!sRecord.on) /* (the settings in use are a recording's) */
#endif
                NxSettings_Save();
            NxTouch_Reset();
            sBackHeld = false;
            NxRumble_Stop(sPads, (int)(sizeof(sPads) / sizeof(sPads[0])));
            if (sAudio != 0)
                AudioPause(true);
            break;
        case SDL_APP_DIDENTERFOREGROUND:
            if (sAudio != 0 && sAudioRunning)
            {
                AudioClear();
#ifdef __SWITCH__
                sAudioRunning = false; /* started again once the queue is filled */
#else
                AudioPause(false);
#endif
            }
            break;
        case SDL_KEYUP:
            KeyboardEvent(&e.key);
            if (e.key.keysym.scancode == SDL_SCANCODE_AC_BACK || e.key.keysym.scancode == SDL_SCANCODE_ESCAPE)
                sBackHeld = false;
            break;
        case SDL_KEYDOWN:
#ifdef NX_MACOS
            /* (SDL gives the game what is typed in the open panel too: a Z in
             * its search field, the game's back, would close it.) */
            if (NxPlatform_PickShown() == NX_PICK_WINDOW)
                break;
#endif
            if (!e.key.repeat)
                KeyboardEvent(&e.key);
            if (!e.key.repeat
                && (e.key.keysym.scancode == SDL_SCANCODE_AC_BACK || e.key.keysym.scancode == SDL_SCANCODE_ESCAPE))
            {
                GoBack(e.key.keysym.scancode == SDL_SCANCODE_ESCAPE);
                break;
            }
            if (e.key.keysym.scancode == SDL_SCANCODE_F11 && !e.key.repeat && !Recording())
            {
                gNxSettings.fullscreen ^= 1;
                NxSettings_MarkChanged();
            }
            break;
        }
    }
    ReadDevices();
    return true;
}

#ifndef __SWITCH__
/* Sixty frames a second (the Switch paces with its display's vsync alone).
 * On a display that refreshes at 60 Hz, or a multiple of it where a frame
 * can be held for several refreshes, the display paces the game too: a
 * timer beside the vsync drifts against it, and where the two cross, frames
 * are shown twice or skipped for a while. Any other display (90, 144 Hz),
 * or one whose vsync turns out not to hold the frames, gets the timer. */
static void PickPacing(void)
{
    SDL_DisplayMode mode;
    int refresh = sWindow != NULL && SDL_GetWindowDisplayMode(sWindow, &mode) == 0 ? mode.refresh_rate : 0;
    int k = (refresh + 30) / 60;
    bool byDisplay;

    if (refresh != sPace.refresh)
        sPace.distrust = false;
    byDisplay = k >= 1 && abs(refresh - 60 * k) <= k && !sPace.distrust;
#ifdef NX_PHONE
    byDisplay = byDisplay && k == 1; /* no swap interval above 1 there */
#endif
    if (refresh != sPace.refresh || byDisplay == sPace.timer)
        NxLog_Write(NX_LOG_VIDEO, "pacing: display at %d Hz, frames paced by %s", refresh,
                    byDisplay ? k > 1 ? "every other refresh" : "its refresh" : "a timer");
    sPace.refresh = refresh;
    sPace.timer = !byDisplay;
    sPace.interval = byDisplay ? k : 1;
}

static void PaceFrame(void)
{
    uint64_t freq = SDL_GetPerformanceFrequency(), now = SDL_GetPerformanceCounter();
    uint64_t period = (uint64_t)(freq * FRAME_SECONDS);

    if (sUnpaced)
    {
        sPace.timer = false, sPace.interval = 0;
        return;
    }
    if (sPace.frames == 0)
    {
        PickPacing();
        sPace.windowStart = now;
    }
    ++sPace.frames;
    /* And coming late when each is held for several refreshes: some drivers
     * hold them for longer than that (X11 at 180 Hz gave 29 a second). */
    if (sPace.frames == 30 && !sPace.timer && sPace.interval > 1 && now - sPace.windowStart > period * 30 * 5 / 4)
    {
        sPace.distrust = true;
        PickPacing();
    }
    if (sPace.frames == 120)
    {
        /* Frames coming faster than 60 a second: the display is not
         * holding them (vsync off in the driver, an interval not kept). */
        if (!sPace.timer && now - sPace.windowStart < period * 120 * 9 / 10)
            sPace.distrust = true;
        sPace.frames = 0;
    }
    if (!sPace.timer)
    {
        sNextFrame = 0;
        return;
    }
    if (sNextFrame == 0 || now > sNextFrame + period * 4)
        sNextFrame = now;
    sNextFrame += period;
    while ((now = SDL_GetPerformanceCounter()) < sNextFrame)
    {
        uint64_t left = (sNextFrame - now) * 1000 / freq;

        if (left > 1)
            SDL_Delay((Uint32)(left - 1));
    }
}
#endif

/* Played with the finger (Android, no controller): the rumble goes to the
 * phone itself. */
static bool Finger(void)
{
#ifdef NX_PHONE
    return sControllers == 0;
#else
    return false;
#endif
}

/* One presented frame: shown, paced, the system serviced, the input script
 * stepped. False when the application must quit. */
static bool ShowFrame(const uint16_t *frame)
{
    bool dump = NxPlatform_FrameDumpDue();

    if (dump && frame != NULL && !FeOptions_Overlay())
        DumpFrame(frame, sFrameCount);
    if (dump)
        DumpRoom();
    Present(frame, dump);
#ifndef __SWITCH__
    if (!sHeadless)
        PaceFrame();
#endif
    if (sFrameCount % 60 == 0)
    {
        FlushSave(false);
        NxProfile_Flush(false);
    }
#ifdef __SWITCH__
    if (!appletMainLoop())
        return false;
#endif
    if (!PollEvents())
        return false;
    NxRumble_Frame(sPads, (int)(sizeof(sPads) / sizeof(sPads[0])), Finger(), sFrameCount);
    NxTouch_Frame();
    if (sBackFrames > 0)
        sBackFrames--;
    sFrameCount++;
    if (sExitFrame != 0 && sFrameCount > sExitFrame && !FeRom_Working())
        return false;
    StepSweep();
    StepInputScript();
#ifdef ONLINE
    OnlineHttp_Frame();
    OnlineClient_Frame();
#endif
#ifdef ROM_IMPORT
    NxUpdate_Frame(frame != NULL, !sHeadless && !sNoSave && !sPlayerScript);
    if (sHeadless && FeUpdate_IsOpen()) /* what it waits for takes time, not frames */
        SDL_Delay(15);
    if (NxUpdate_Ending())
        return false;
#endif
    return true;
}

const char *NxPlatform_FirstFolder(void)
{
#ifdef __SWITCH__
    struct stat st;

    return stat("sdmc:/roms", &st) == 0 ? "sdmc:/roms" : "sdmc:/";
#elif defined(_WIN32)
    /* The player's Downloads, where the system's dialog and the game's list begin. */
    static char folder[512];
    const char *home = getenv("USERPROFILE");
    struct stat st;

    char *c;

    if (home == NULL)
        return "C:/";
    /* Forward slashes all through: the list walks up by the last '/'. */
    snprintf(folder, sizeof(folder), "%s/Downloads", home);
    for (c = folder; *c != '\0'; c++)
        if (*c == '\\')
            *c = '/';
    if (stat(folder, &st) != 0)
        folder[strlen(folder) - strlen("/Downloads")] = '\0';
    return folder;
#else
    /* The player's downloads, whatever their name is in their language. */
    static char folder[512];
    const char *home = getenv("HOME"), *config = getenv("XDG_CONFIG_HOME");
    char line[512];
    struct stat st;
    FILE *file;

    if (home == NULL)
        return "/";
    snprintf(folder, sizeof(folder), "%s/Downloads", home);
    snprintf(line, sizeof(line), "%s%s/user-dirs.dirs", config != NULL ? config : home, config != NULL ? "" : "/.config");
    file = fopen(line, "r");
    while (file != NULL && fgets(line, sizeof(line), file) != NULL)
    {
        char rest[400];

        if (sscanf(line, "XDG_DOWNLOAD_DIR=\"$HOME/%399[^\"]", rest) == 1)
            snprintf(folder, sizeof(folder), "%.100s/%s", home, rest);
        else if (sscanf(line, "XDG_DOWNLOAD_DIR=\"/%399[^\"]", rest) == 1)
            snprintf(folder, sizeof(folder), "/%s", rest);
    }
    if (file != NULL)
        fclose(file);
    return stat(folder, &st) == 0 ? folder : home;
#endif
}

const char *NxPlatform_CopyFolder(void)
{
#ifdef NX_PHONE
    return NULL; /* (its folder is closed to other programs) */
#elif defined(__SWITCH__)
    return strchr(sDataDir, '/');
#else
    return sDataDir;
#endif
}

void NxPlatform_StayAwake(bool on)
{
#ifdef __SWITCH__
    appletSetAutoSleepDisabled(on);
#else
    (void)on; /* (SDL keeps the others so) */
#endif
}

bool NxPlatform_TakesDrops(void)
{
#if defined(NX_PHONE) || defined(__SWITCH__)
    return false;
#else
    return true;
#endif
}

#ifdef ROM_IMPORT
static bool sPicturesLeft; /* RomScreen */

/* From frame 0 again, the player's input script too. */
static void RestartFrames(void)
{
    NxTouch_Reset();
    sBackHeld = false, sBackFrames = 0;
    sFrameCount = 0;
    sScriptSteps = sScriptNext = sScriptTouches = sScriptTouchNext = 0;
    sScriptHeld = 0, sScriptLookHeld = sScriptZoomHeld = 0;
    sKeysMasked = 0;
    LoadInputScript();
    StepInputScript();
}

/* ── The first run's screens ──────────────────────────────────────────── */

/* One of them, before the game and its renderers are there, to its end. Its
 * frames are counted, dumped and driven by the input script as the game's,
 * which then starts from 0. */
static FeStepResult FirstRunScreen(FeStepResult (*update)(uint16_t pressed))
{
    FeStepResult result = FE_STEP_GOING;
    unsigned repeat = 0;
    uint16_t previous = 0xFFFF; /* (a button held from before is not this screen's) */

    while (result == FE_STEP_GOING)
    {
        uint16_t keys = RawKeys(), pressed = keys & ~previous, held = keys & (GBA_UP | GBA_DOWN);

        /* Up and down go on while held, for a long list. */
        repeat = held != 0 && held == (previous & (GBA_UP | GBA_DOWN)) ? repeat + 1 : 0;
        if (FeRom_Active() && repeat > 24 && repeat % 4 == 0)
            pressed |= held;
        result = update(pressed);
        previous = keys;
        if (result == FE_STEP_GOING && !ShowFrame(NULL))
            result = FE_STEP_QUIT;
        if (sHeadless) /* what it waits for takes time, not frames */
            SDL_Delay(15);
    }
    RestartFrames();
    return result;
}

static void __attribute__((noreturn)) Leave(void)
{
    NxPlatform_Shutdown();
    End(0);
}

/* Whether the language was never chosen; one who has played (or imported the
 * game) before the list was there keeps the one they have. */
static bool LanguageUnasked(void)
{
    static const char *const kPlayed[] = {"pokepinball.sav", "game.pack"};

    for (unsigned i = 0; i < sizeof(kPlayed) / sizeof(kPlayed[0]); i++)
    {
        FILE *file = OpenData(kPlayed[i], "rb");

        if (file != NULL)
        {
            fclose(file);
            NxSettings_LanguageKnown();
        }
    }
    return !NxSettings_LanguageAsked();
}

static void LanguageScreen(void)
{
    FeLanguage_Open();
    if (FirstRunScreen(FeLanguage_Update) != FE_STEP_DONE)
        Leave();
    NxLog_Write(NX_LOG_INFO, "language: %s", kFeLanguages[gNxSettings.language].code);
}

/* The game's data, from game.pack or the player's ROM: true, there was none.
 * The pictures may be left to make: NxGame_Run does it, once there is a game to
 * take them from. */
static bool RomScreen(void)
{
    NxRomState state = NxRom_LoadPack();
    const char *path = sRomPath;
    bool first = state == NX_ROM_NEEDED;

    while (state != NX_ROM_READY && state != NX_ROM_PICTURES)
    {
        FeStepResult result;

        FeRom_Open(state == NX_ROM_PROBLEM   ? FE_ROM_PROBLEM
                   : state == NX_ROM_AGAIN   ? FE_ROM_REMAKE
                   : state == NX_ROM_DAMAGED ? FE_ROM_ASK_AGAIN
                                             : FE_ROM_ASK,
                   path, NxPlatform_FirstFolder());
        NxPlatform_StayAwake(true);
        result = FirstRunScreen(FeRom_Update);
        NxPlatform_StayAwake(false);
        if (state != NX_ROM_PROBLEM)
            path = NULL;
        if (result == FE_STEP_QUIT)
        {
            FeRom_Close(); /* (the window closed half way) */
            Leave();
        }
        if (result == FE_STEP_BACK)
            LanguageScreen();
        else
            state = NxRom_LoadPack();
    }
    sPicturesLeft = state == NX_ROM_PICTURES;
    return first;
}

/* The game cannot go on without its data. */
static void __attribute__((noreturn)) FirstRunFatal(const char *message)
{
#ifdef __SWITCH__
    /* The message is a console's, which takes the whole screen. */
    FeDraw_Shutdown();
    NxGfx_Shutdown();
#endif
    NxPlatform_Fatal(message);
}

/* The Game Boy tables' ROM, once: whoever passes over it adds it when they
 * want from the options (fe_addgb.h). */
static void GameBoyScreen(void)
{
    FeStepResult result;

    FeRom_OpenGameBoy(true, NxPlatform_FirstFolder());
    NxPlatform_StayAwake(true);
    result = FirstRunScreen(FeRom_Update);
    NxPlatform_StayAwake(false);
    if (result == FE_STEP_QUIT)
    {
        FeRom_Close(); /* (the window closed half way) */
        Leave();
    }
    gNxSettings.gameboyAsked = 1;
    NxSettings_MarkChanged();
    NxSettings_Save();
}

/* What is missing of the 3D models, and the Game Boy tables' ROM before them.
 * Whoever has the game's models has been through this: what the Game Boy's
 * tables lack is then the options' business, and nothing is asked. */
static void ModelsScreen(bool first)
{
    unsigned packs = NxModelsGet_Ready(NX_PACK_GAME) ? 0 : 1u << NX_PACK_GAME;
    FeStepResult result;

    first = first || packs != 0;
    /* (A ROM given by an argument: a test, or who knows what they want.) */
    if (first && sRomPath == NULL && !NxGameBoy_Have() && !gNxSettings.gameboyAsked)
        GameBoyScreen();
    if (first && NxGameBoy_Have() && NxModelsGet_Named(NX_PACK_GAMEBOY) && !NxModelsGet_Ready(NX_PACK_GAMEBOY))
        packs |= 1u << NX_PACK_GAMEBOY;
    if (packs == 0)
        return;
    FeModels_Open(FE_MODELS_STEP, packs);
    NxPlatform_StayAwake(true);
    result = FirstRunScreen(FeModels_Update);
    FeModels_Close();
    NxPlatform_StayAwake(false);
    if (result == FE_STEP_QUIT)
        Leave();
    if (!NxModelsGet_Ready(NX_PACK_GAME))
        FirstRunFatal("the 3D models (models.pack) cannot be read");
}

bool NxPlatform_PicturesLeft(void)
{
    return sPicturesLeft;
}

/* ── Recordings ───────────────────────────────────────────────────────── */

void NxPlatform_RecordStart(const char *script, uint32_t last, int width, int height, uint32_t *picture)
{
    sRecord.last = last, sRecord.picture = picture;
    sRecord.width = sWidth, sRecord.height = sHeight;
    sRecord.settings = gNxSettings, sRecord.bigScreen = gNxBigScreen;
    sRecord.on = true;
    NxSettings_Pictures(&gNxSettings);
    gNxBigScreen = true;
    sWidth = width, sHeight = height;
    NxTable_Restart();
    sFrameCount = 0;
    sScriptSteps = sScriptNext = sScriptTouches = sScriptTouchNext = 0;
    sScriptHeld = 0;
    AddScript(script);
    StepInputScript();
}

static uint8_t *sRecordRoom; /* the last recording's board, as room.pack */
static size_t sRecordRoomSize;

bool NxPlatform_RecordStop(void)
{
    bool whole = sFrameCount > sRecord.last;

    sRecord.on = false;
    gNxSettings = sRecord.settings, gNxBigScreen = sRecord.bigScreen;
    sWidth = sRecord.width, sHeight = sRecord.height;
    NxTable_Restart();
    sBoardFrame = NULL, sTableState = NULL, sClassicFrame = NULL;
    sSaveDirty = false;
    RestartFrames();
    return whole;
}

bool NxPlatform_RecordQuit(void)
{
    return sRecord.quit;
}

void NxPlatform_RecordPart(float from, float to)
{
    sRecord.from = from, sRecord.to = to;
}

/* The screen meanwhile, a few times a second: how it goes, and B to leave. It
 * is the player's, with their settings and size, not the recording's. */
static void ShowRecording(void)
{
    NxSettings settings = gNxSettings;
    bool bigScreen = gNxBigScreen;
    int width = sWidth, height = sHeight;
    uint32_t count = sFrameCount;
    uint16_t held = sScriptHeld, keys;

    sScriptHeld = 0;
    keys = RawKeys();
    sScriptHeld = held;
    if (sRecord.shown != 0 && (keys & ~sRecord.keys & GBA_B) != 0)
        sRecord.quit = true;
    sRecord.keys = keys;
    if (sRecord.shown != 0 && NxPlatform_Micros() - sRecord.shown < 60000)
        return;
    gNxSettings = sRecord.settings, gNxBigScreen = sRecord.bigScreen;
    sWidth = sRecord.width, sHeight = sRecord.height;
    FeRom_Pictures(sRecord.from + (sRecord.to - sRecord.from) * fminf(1, (float)count / sRecord.last));
    sFrameProfile.last = 0; /* (not a frame of the game's) */
    /* (Dumped as its own frames: pictures_00001 is the first.) */
    sFrameCount = ++sRecord.screens;
    Present(NULL, NxPlatform_FrameDumpDue());
    sFrameCount = count;
    sFrameProfile.last = 0;
    NxTouch_Frame();
    sBackFrames = sBackFrames > 0 ? sBackFrames - 1 : 0;
    sRecord.shown = NxPlatform_Micros();
    /* (The size may have changed meanwhile: a window, a dock.) */
    sRecord.settings = gNxSettings, sRecord.bigScreen = gNxBigScreen;
    sRecord.width = sWidth, sRecord.height = sHeight;
    gNxSettings = settings, gNxBigScreen = bigScreen;
    sWidth = width, sHeight = height;
}

void NxPlatform_RecordsEnd(void)
{
    FeRom_Pictures(-1);
}

bool NxPlatform_RecordProblem(void)
{
    FeStepResult result;

    FeRom_Pictures(-1);
    FeRom_Open(FE_ROM_PROBLEM, NULL, NULL);
    result = FirstRunScreen(FeRom_Update);
    return result == FE_STEP_DONE;
}

uint8_t *NxPlatform_RecordedRoom(size_t *size)
{
    uint8_t *room = sRecordRoom;

    *size = sRecordRoomSize;
    sRecordRoom = NULL;
    return room;
}

/* ShowFrame for a recording: the board drawn (from its first frame, as what
 * moves on it goes by the frames drawn) but not shown, as fast as it goes. */
static bool RecordFrame(void)
{
    if (sRecord.picture != NULL && sBoardFrame != NULL && sTableState != NULL)
    {
        int w, h;

        NxGfx_BeginFrame(&w, &h);
        if (!MakeOutput())
            return false;
        NxTable_Draw(sBoardFrame, sTableState, sOutTex);
        FeBoard_Draw(sOutTex, sWidth, sHeight, NULL);
        if (sFrameCount == sRecord.last)
        {
            NxGfx_ReadPixels(sOutTex, 0, 0, sWidth, sHeight, sRecord.picture);
            free(sRecordRoom);
            sRecordRoom = NxRoom_Pack(sBoardFrame, sTableState, &sRecordRoomSize);
        }
        NxGfx_EndFrame(false, 0);
    }
#ifdef __SWITCH__
    sRecord.quit = !appletMainLoop();
#endif
    ShowRecording();
    if (sRecord.quit || !PollEvents())
    {
        sRecord.quit = true;
        return false;
    }
    if (++sFrameCount > sRecord.last)
        return false;
    StepInputScript();
    return true;
}
#endif

bool NxPlatform_EndFrame(const uint16_t *frame)
{
#ifdef ROM_IMPORT
    if (sRecord.on)
        return RecordFrame();
#endif
    if (!ShowFrame(frame))
        return false;
    /* The options menu: the game waits, the same picture is drawn again
     * under it (the table with each change). Input script frames go on
     * counting, so scripts can drive it. */
    if (FeOptions_Overlay())
    {
        uint16_t previous = RawKeys();
        bool table = sTableButtons;

        while (FeOptions_Overlay())
        {
            /* The game's sound waits; the screen's own sounds play over
             * silence. */
            static const int32_t silence[(AUDIO_RATE / 60 + 1) * 2];
            uint16_t keys;

            NxPlatform_SetTableButtons(FeOptions_Capturing()); /* (a button of the table's) */
            keys = HeldKeys();
            FeOptions_Update(keys & ~previous, keys);
            previous = keys;
            sAudioHeld = true;
            NxAudio_Queue(silence, AUDIO_RATE / 60);
            sAudioHeld = false;
            if (!ShowFrame(frame))
                return false;
        }
        NxPlatform_SetTableButtons(table);
        sKeysMasked = RawKeys();
        NxSettings_Save();
    }
    return true;
}

void NxPlatform_MaskHeldKeys(void)
{
    sKeysMasked = RawKeys();
}

void NxPlatform_MaskKeys(uint16_t keys)
{
    sKeysMasked |= RawKeys() & keys;
}

bool NxPlatform_HoldFrame(const uint16_t *frame)
{
    static const int32_t silence[(AUDIO_RATE / 60 + 1) * 2];

    sAudioHeld = true;
    NxAudio_Queue(silence, AUDIO_RATE / 60);
    sAudioHeld = false;
    return NxPlatform_EndFrame(frame);
}

void NxPlatform_LogMemory(const char *when)
{
#ifdef __SWITCH__
    u64 total = 0, used = 0;

    svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
    svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);
    NxLog_Write(NX_LOG_INFO, "memory (%s): %lu of %lu MiB used", when, (unsigned long)(used >> 20),
                (unsigned long)(total >> 20));
#else
    (void)when;
#endif
}

unsigned NxPlatform_AudioRate(void)
{
    return AUDIO_RATE;
}

unsigned NxPlatform_GameBoyRate(void)
{
    return (unsigned)(AUDIO_RATE * (4194304.0 / 70224) / 60 + .5); /* (59.73 frames a second) */
}

void NxPlatform_QueueGameBoy(const int16_t *samples, int count)
{
    static int32_t mix[2048 * 2];

    if (count > 2048)
        count = 2048;
    if (count <= 0)
        count = AUDIO_RATE / 60, memset(mix, 0, sizeof(mix));
    else
        for (int i = 0; i < count * 2; i++)
            mix[i] = samples[i] * 160; /* (as loud as the other tables: its chip is louder) */
    sAudioHeld = true;
    NxAudio_Queue(mix, count);
    sAudioHeld = false;
}

void NxPlatform_SetArgs(int argc, char **argv)
{
    sArgc = argc, sArgv = argv;
}

/* sweep=N: from frame N on (the table running), one setting changed every
 * SWEEP_FRAMES from the settings at that frame, for each effect's cost on
 * the GPU from one run: the table's profile (600 frames) restarts with
 * every change. */
#define SWEEP_FRAMES 660

static uint32_t sSweepFrame;
static bool sSweepProbes;

static void StepSweep(void)
{
    static const char *const kSettings[] = {"base=0",       "shadows=0",    "shadows=1", "shadows=2",  "lights=0",
                                            "bloom=0",      "reflections=0", "glass=0",   "trail=0",    "backbox=0",
                                            "background=0", "room_blur=0",   "art=0",     "art=1",      "art=2",
                                            "vignette=0",   "antialias=1"};
    /* probe=N: parts of the table's frame left out instead (nx_table.c). */
    static const char *const kProbes[] = {"base=0",       "tabledebug=1", "tabledebug=3",  "tabledebug=7",
                                          "tabledebug=8", "tabledebug=16", "tabledebug=32", "tabledebug=64",
                                          "tabledebug=128", "tabledebug=256", "tabledebug=512", "pokemon_3d=0",
                                          "base=0"};
    const char *const *kSteps = sSweepProbes ? kProbes : kSettings;
    unsigned count = sSweepProbes ? sizeof(kProbes) / sizeof(kProbes[0]) : sizeof(kSettings) / sizeof(kSettings[0]);
    static NxSettings base;
    uint32_t step;

    if (sSweepFrame == 0 || sFrameCount < sSweepFrame || (sFrameCount - sSweepFrame) % SWEEP_FRAMES != 0)
        return;
    step = (sFrameCount - sSweepFrame) / SWEEP_FRAMES;
    if (step == 0)
    {
        base = gNxSettings;
        NxLog_Write(NX_LOG_INFO,
                    "sweep from: resolution %d antialias %d art %d shadows %d lights %d bloom %d reflections %d "
                    "glass %d trail %d backbox %d background %d room_blur %d",
                    base.resolution, base.antialias, base.art, base.shadows, base.lights, base.bloom,
                    base.reflections, base.glass, base.trail, base.backbox, base.background, base.roomBlur);
    }
    gNxSettings = base;
    NxTable_Option("tabledebug", 0);
    if (step < count)
    {
        char key[32];
        const char *eq = strchr(kSteps[step], '=');

        snprintf(key, sizeof(key), "%.*s", (int)(eq - kSteps[step]), kSteps[step]);
        /* "base": no such setting, nothing changed */
        if (!NxSettings_Override(key, atoi(eq + 1)))
            NxTable_Option(key, atoi(eq + 1));
        NxLog_Write(NX_LOG_INFO, "sweep: %s", kSteps[step]);
    }
    else
    {
        NxLog_Write(NX_LOG_INFO, "sweep: done");
        sSweepFrame = 0;
    }
    NxSettings_MarkChanged();
}

/* The command line's options (NxPlatform_SetArgs), once the settings are
 * loaded. */
static void ApplyArgs(void)
{
    /* args.txt in the data folder adds options, one per line (for
     * emulators that pass none). */
    static char *argv[64], lines[64][256];
    int argc = 0;
    FILE *file = OpenData("args.txt", "r");

    for (int i = 0; i < sArgc && argc < 64; i++)
        argv[argc++] = sArgv[i];
    if (argc == 0)
        argv[argc++] = "pinballnx";
    while (file != NULL && argc < 64 && fgets(lines[argc], sizeof(lines[0]), file) != NULL)
    {
        lines[argc][strcspn(lines[argc], "\r\n")] = 0;
        if (lines[argc][0] != 0 && lines[argc][0] != '#')
            argv[argc] = lines[argc], argc++;
    }
    if (file != NULL)
        fclose(file);
    sArgc = argc, sArgv = argv;
    for (int i = 1; i < sArgc; i++)
    {
        char key[64];
        const char *eq = strchr(sArgv[i], '=');
        size_t n = eq != NULL ? (size_t)(eq - sArgv[i]) : 0;

        if (eq == NULL || n == 0 || n >= sizeof(key))
        {
            NxLog_Write(NX_LOG_ERROR, "argument %s: not KEY=VALUE", sArgv[i]);
            continue;
        }
        memcpy(key, sArgv[i], n);
        key[n] = 0;
        if (strcmp(key, "exit") == 0)
            sExitFrame = (uint32_t)strtoul(eq + 1, NULL, 10);
        else if (strcmp(key, "save") == 0)
            sNoSave = atoi(eq + 1) == 0;
        else if (strcmp(key, "guide") == 0) /* the first game's guide even with an input script */
            sGuideScripted = atoi(eq + 1) != 0;
        else if (strcmp(key, "songs") == 0)
            setenv("PINBALL_SONGS", eq + 1, 1); /* nx_game_bridge.c PlayTestSongs */
        else if (strcmp(key, "debug") == 0)
            setenv("PINBALL_DEBUG", eq + 1, 1); /* nx_game_bridge.c RunDebugActions */
        else if (strcmp(key, "audiolog") == 0)
            sAudioLog = atoi(eq + 1) != 0;
        else if (strcmp(key, "rumblelog") == 0)
            sRumbleLog = atoi(eq + 1) != 0;
        else if (strcmp(key, "wav") == 0)
        {
            if (atoi(eq + 1) != 0 && sWav == NULL && (sWav = OpenData("audio.wav", "wb")) != NULL)
                fwrite((char[44]){0}, 1, 44, sWav);
        }
#ifdef __SWITCH__
        else if (strcmp(key, "sensorlog") == 0)
            sMotion.log = atoi(eq + 1) != 0;
#endif
        else if (strcmp(key, "gfxbench") == 0)
            sGfxBench = atoi(eq + 1) != 0;
        else if (strcmp(key, "trace") == 0)
            sTrace.on = atoi(eq + 1) != 0;
        else if (strcmp(key, "script") == 0)
            sScriptName = eq + 1;
        else if (strcmp(key, "gbrom") == 0)
        {
            sGameBoyRom = eq + 1; /* the Game Boy tables' ROM, as if chosen in their menu */
            continue;
        }
#ifdef ROM_IMPORT
        else if (strcmp(key, "rom") == 0)
        {
            sRomPath = eq + 1;
            continue; /* (not in the log, which is for sharing) */
        }
        else if (strcmp(key, "models_url") == 0) /* tests: nx_models_get.h */
            sModelsUrl = eq + 1;
        else if (strcmp(key, "models_gb_url") == 0)
            sModelsGbUrl = eq + 1;
        else if (strcmp(key, "update_url") == 0) /* tests: nx_update.h */
            NxUpdate_SetUrl(eq + 1);
#endif
        else if (strcmp(key, "sweep") == 0)
            sSweepFrame = (uint32_t)strtoul(eq + 1, NULL, 10);
        else if (strcmp(key, "probe") == 0)
            sSweepFrame = (uint32_t)strtoul(eq + 1, NULL, 10), sSweepProbes = true;
#ifndef __SWITCH__
        else if (strcmp(key, "unpaced") == 0)
            sUnpaced = atoi(eq + 1) != 0;
#endif
        else if (strcmp(key, "adaptive") == 0)
            NxSettings_Adaptive(atoi(eq + 1) != 0);
        else if (strcmp(key, "dump") == 0)
        {
            /* Frames to dump, as dump_frames.txt: dump=150,800,1900 */
            for (const char *p = eq + 1; *p != 0 && sDumpCount < sizeof(sDumpFrames) / sizeof(sDumpFrames[0]);)
            {
                char *end;
                unsigned long frame = strtoul(p, &end, 10);

                if (end == p)
                    break;
                sDumpFrames[sDumpCount++] = (uint32_t)frame;
                p = *end == ',' ? end + 1 : end;
            }
        }
        else if (!NxSettings_Override(key, atoi(eq + 1)) && !NxGfx_Option(key, atoi(eq + 1))
                 && !NxTable_Option(key, atoi(eq + 1)))
        {
            NxLog_Write(NX_LOG_ERROR, "argument %s: unknown or out of range", sArgv[i]);
            continue;
        }
        NxLog_Write(NX_LOG_INFO, "argument %s", sArgv[i]);
    }
}

#ifdef __SWITCH__
/* libnx reads the console's clock as the program starts, and time() goes on
 * from there. A date put right in the console's settings with the game open
 * counts once it is read again, as the game comes back. */
void __libnx_init_time(void); /* (libnx's own start of it) */
static AppletHookCookie sClockHook;

static void OnApplet(AppletHookType hook, void *unused)
{
    (void)unused;
    if ((hook == AppletHookType_OnFocusState || hook == AppletHookType_OnResume) && R_SUCCEEDED(timeInitialize()))
    {
        __libnx_init_time();
        timeExit();
    }
}
#endif

bool NxPlatform_Init(void)
{
#ifndef __SWITCH__
    const char *env;
#endif
    Uint32 subsystems = SDL_INIT_EVENTS;
#if !defined(NX_PHONE) || defined(NX_PHONE_HOST)
    char oldDir[512] = "";
#endif

#ifdef __SWITCH__
    /* Started by nxlink -s: stdout to its terminal. */
    if (__nxlink_host.s_addr != 0 && NxSockets_Take())
    {
        sNxlinkSocket = nxlinkStdio();
        if (sNxlinkSocket < 0)
            NxSockets_Give();
    }
    snprintf(sDataDir, sizeof(sDataDir), "sdmc:/switch/" NX_GAME_SLUG);
    snprintf(oldDir, sizeof(oldDir), "sdmc:/switch/" NX_OLD_DATA_SLUG);
    sRomfs = R_SUCCEEDED(romfsInit()); /* the files the NRO carries */
#elif defined(NX_PHONE) && !defined(NX_PHONE_HOST)
    (void)env;
    snprintf(sDataDir, sizeof(sDataDir), "%s", NxAndroid_DataDir());
#else
    env = getenv("PINBALL_DATA_DIR");
#ifdef _WIN32
    /* The player's roaming data. */
    if (env == NULL && getenv("APPDATA") != NULL)
    {
        char *c;

        snprintf(sDataDir, sizeof(sDataDir), "%s/" NX_GAME_SLUG, getenv("APPDATA"));
        snprintf(oldDir, sizeof(oldDir), "%s/" NX_OLD_DATA_SLUG, getenv("APPDATA"));
        for (c = sDataDir; *c != '\0'; c++)
            if (*c == '\\')
                *c = '/';
        for (c = oldDir; *c != '\0'; c++)
            if (*c == '\\')
                *c = '/';
    }
    else
#elif defined(NX_XDG_DATA)
    /* The packaged game (the AppImage, linux.mk): the player's data folder,
     * $XDG_DATA_HOME or ~/.local/share. The repository's own builds keep
     * theirs, so as not to touch that one. */
    const char *xdg = getenv("XDG_DATA_HOME"), *home = getenv("HOME");
    const struct passwd *user = home != NULL && home[0] == '/' ? NULL : getpwuid(getuid());

    if (user != NULL) /* no HOME: started with an empty environment */
        home = user->pw_dir;
    if (env == NULL && xdg != NULL && xdg[0] == '/')
    {
        snprintf(sDataDir, sizeof(sDataDir), "%s/" NX_GAME_SLUG, xdg);
        snprintf(oldDir, sizeof(oldDir), "%s/" NX_OLD_DATA_SLUG, xdg);
    }
    else if (env == NULL && home != NULL && home[0] == '/')
    {
        snprintf(sDataDir, sizeof(sDataDir), "%s/.local/share/" NX_GAME_SLUG, home);
        snprintf(oldDir, sizeof(oldDir), "%s/.local/share/" NX_OLD_DATA_SLUG, home);
    }
    else
#elif defined(NX_MACOS)
    /* The player's Application Support (no old folder: macOS had no build). */
    const char *home = getenv("HOME");
    const struct passwd *user = home != NULL && home[0] == '/' ? NULL : getpwuid(getuid());

    if (user != NULL) /* no HOME: started with an empty environment */
        home = user->pw_dir;
    if (env == NULL && home != NULL && home[0] == '/')
        snprintf(sDataDir, sizeof(sDataDir), "%s/Library/Application Support/" NX_GAME_SLUG, home);
    else
#endif
        snprintf(sDataDir, sizeof(sDataDir), "%s", env != NULL ? env : "switch_port/build/host_sd");
    /* The old folder, when the one above is given (the Linux launcher,
     * play_linux.sh, names both; tests copy from a folder of their own). */
    env = getenv("PINBALL_OLD_DATA_DIR");
    if (env != NULL)
        snprintf(oldDir, sizeof(oldDir), "%s", env);
    env = getenv("PINBALL_HEADLESS");
    sHeadless = env != NULL && env[0] == '1';
    env = getenv("PINBALL_KEYBOARD");
    sKeyboardLeads = env != NULL ? env[0] == '1' : !sHeadless;
    env = getenv("PINBALL_PAD");
    if (env != NULL)
        sLeadStyle = strcmp(env, "xbox") == 0  ? NX_PAD_XBOX
                     : strcmp(env, "ps3") == 0 ? NX_PAD_PS3
                     : strcmp(env, "ps4") == 0 ? NX_PAD_PS4
                     : strcmp(env, "ps5") == 0 ? NX_PAD_PS5
                                               : NX_PAD_NINTENDO;
    env = getenv("PINBALL_EXIT_FRAME");
    sExitFrame = env != NULL ? (uint32_t)strtoul(env, NULL, 10) : 0;
#endif
#ifndef NX_PHONE
    sCopyFailed = !CopyOldData(oldDir, sDataDir);
    if (sCopyFailed)
        snprintf(sDataDir, sizeof(sDataDir), "%s", oldDir);
#endif
    MakeDirs(sDataDir);
    sLog = OpenData("log.txt", "w");
    NxLog_Write(NX_LOG_INFO, NX_GAME_NAME " " NX_GAME_VERSION_TEXT ", data in %s", sDataDir);
#ifndef NX_PHONE
    if (sCopyNote[0] != '\0')
        NxLog_Write(sCopyFailed ? NX_LOG_ERROR : NX_LOG_INFO, "%s", sCopyNote);
#endif
#ifdef __SWITCH__
    {
        AppletType type = appletGetAppletType();
        gNxLowMemory = type != AppletType_Application && type != AppletType_SystemApplication;
        NxLog_Write(NX_LOG_INFO, "applet type %d%s", (int)type,
                    gNxLowMemory ? ": applet mode, little memory (open the port through a game, holding R, for all"
                                   " of it); 720p, no MSAA, no HQ art, no shadows"
                                 : "");
        appletHook(&sClockHook, OnApplet, NULL);
    }
#endif
    NxPlatform_LogMemory("start");
    NxSettings_Load();
#ifdef ONLINE
    OnlineHttp_Start();
#endif
#ifdef ROM_IMPORT
    NxUpdate_Start(sArgc, sArgv); /* (as given: started again, it reads args.txt itself) */
#endif
    ApplyArgs();
#ifdef ONLINE
    OnlineClient_Start(); /* (with save=0 it does nothing) */
#endif
#ifdef ROM_IMPORT
    if (sModelsUrl != NULL)
        NxModelsGet_SetUrl(NX_PACK_GAME, sModelsUrl);
    if (sModelsGbUrl != NULL)
        NxModelsGet_SetUrl(NX_PACK_GAMEBOY, sModelsGbUrl);
#endif

#ifndef __SWITCH__
    subsystems |= SDL_INIT_VIDEO; /* the GL window (the Switch's screen is deko3d's) */
#endif
    if (!sHeadless)
        subsystems |= SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER;
    /* Face buttons by position, not by their labels (PadKeys). */
    SDL_SetHint(SDL_HINT_GAMECONTROLLER_USE_BUTTON_LABELS, "0");
    /* Touch: fingers only, never as a mouse; with the touch controls on, a
     * PC's mouse is a finger (for trying them without a touch screen). */
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
    SDL_SetHint(SDL_HINT_MOUSE_TOUCH_EVENTS, gNxSettings.touch ? "1" : "0");
#ifdef NX_PHONE
    /* Turned either way (the picture follows), the Back key to the game,
     * and the game not left running while out of sight. */
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight Portrait");
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
    SDL_SetHint(SDL_HINT_ANDROID_BLOCK_ON_PAUSE, "1");
    SDL_SetHint(SDL_HINT_ANDROID_BLOCK_ON_PAUSE_PAUSEAUDIO, "1");
#endif
#ifdef _WIN32
    /* Sharp at any display scaling: the picture is drawn at the drawable's
     * pixels, and the mouse is placed by the window's size. */
    SDL_SetHint(SDL_HINT_WINDOWS_DPI_AWARENESS, "permonitorv2");
    SDL_SetHint(SDL_HINT_WINDOWS_DPI_SCALING, "1");
#endif
    if (SDL_Init(subsystems) != 0)
    {
        NxLog_Write(NX_LOG_ERROR, "SDL_Init: %s", SDL_GetError());
        return false;
    }
    if (!VideoInit())
    {
        NxLog_Write(NX_LOG_ERROR, "video: %s", SDL_GetError());
        return false;
    }
    if (!sHeadless)
        for (int i = 0; i < SDL_NumJoysticks(); i++)
            if (SDL_IsGameController(i))
                OpenPad(i);
    NxRumble_Init(sRumbleLog, sHeadless);
    LoadInputScript();
    LoadDumpList();
    StepInputScript();
    NxGameBoy_Init();
    if (sGameBoyRom != NULL)
        NxGameBoy_Import(sGameBoyRom);
#ifdef ROM_IMPORT
    if (LanguageUnasked() && !gNxLowMemory) /* (else RomScreen only says to close) */
        LanguageScreen();
    /* Before anything reads the game's data. */
    ModelsScreen(RomScreen());
    /* (Opened, if it is here; its table's picture is then made too, for who
     * has its ROM: the card in the field select.) */
    if (NxModelsGet_Ready(NX_PACK_GAMEBOY) && NxGameBoy_Have() && !sPicturesLeft)
        sPicturesLeft = NxRom_RemakePictures();
#else
    NxModels_Open();
    NxModels_OpenGameBoy();
#endif
    if (!RenderersInit())
        return false;
    if (!sHeadless)
        AudioInit();
    NxSfx_Load(); /* the frontend's sounds, mixed in NxAudio_Queue */
    NxMusic_Load(); /* the remastered songs, as well */
    if (sWav != NULL && (sHeadless || sPlayerScript))
        NxMusic_WaitForDecoder(); /* a recording to compare with another */
    return true;
}

#ifdef NX_PHONE
void NxPlatform_SystemLanguage(char *out, size_t size)
{
    NxAndroid_Language(out, size);
}
#endif

#ifdef NX_MACOS
/* The system's first preferred language (a program opened from Finder has no
 * LANG). */
void NxPlatform_SystemLanguage(char *out, size_t size)
{
    SDL_Locale *locales = SDL_GetPreferredLocales(); /* (ends with a NULL language) */
    const char *language = locales != NULL && locales[0].language != NULL ? locales[0].language : "";
    const char *country = locales != NULL && locales[0].language != NULL ? locales[0].country : NULL;

    snprintf(out, size, "%s%s%s", language, country != NULL ? "-" : "", country != NULL ? country : "");
    SDL_free(locales);
}
#endif

#ifdef __SWITCH__
void NxPlatform_SystemLanguage(char *out, size_t size)
{
    u64 code = 0; /* its letters, as they are in memory */

    if (R_SUCCEEDED(setInitialize()))
    {
        if (R_FAILED(setGetSystemLanguage(&code)))
            code = 0;
        setExit();
    }
    snprintf(out, size, "%.*s", (int)sizeof(code), (const char *)&code);
}
#endif

void NxPlatform_Shutdown(void)
{
#ifdef ONLINE
    bool __attribute__((unused)) stopped;
#endif

#ifdef ROM_IMPORT
    NxUpdate_Stop();
#endif
    NxMusic_Shutdown();
    NxRumble_Shutdown(sPads, (int)(sizeof(sPads) / sizeof(sPads[0])));
    FlushSave(true);
    NxProfile_Flush(true);
    NxSettings_Save();
#ifdef ONLINE
    OnlineClient_Stop();
    stopped = OnlineHttp_Stop(); /* (it may wait a little: what is to be kept is kept by now) */
#endif
    if (sWav != NULL)
    {
        /* RIFF header: 16-bit stereo PCM at AUDIO_RATE. */
        uint32_t h[11] = {0x46464952, 36 + sWavBytes, 0x45564157, 0x20746d66, 16, 0x00020001, AUDIO_RATE,
                          AUDIO_RATE * 4, 0x00100004, 0x61746164, sWavBytes};
        fseek(sWav, 0, SEEK_SET);
        fwrite(h, 4, 11, sWav);
        fclose(sWav);
        sWav = NULL;
    }
    if (sAudio != 0)
#ifdef __SWITCH__
        NxAudioSwitch_Close();
#else
        SDL_CloseAudioDevice(sAudio);
#endif
    NxModels_Close();
    if (sGfxReady) /* (what has not started has nothing to free) */
    {
        NxMenu_Shutdown();
        FeMenu_Shutdown();
        FeDraw_Shutdown();
        NxClassic_Shutdown();
        FeGameBoy_Shutdown();
        NxTable_Shutdown();
        NxGfx_DestroyTexture(&sOutTex);
        NxGfx_DestroyTexture(&sGbaTex);
        NxGfx_Shutdown();
    }
#ifndef __SWITCH__
    if (sGl != NULL)
        SDL_GL_DeleteContext(sGl);
#endif
    if (sWindow != NULL)
        SDL_DestroyWindow(sWindow);
    SDL_Quit();
    NxLog_Write(NX_LOG_INFO, "exit after %lu frames", (unsigned long)sFrameCount);
#ifdef __SWITCH__
    if (sRomfs)
        romfsExit();
#endif
#ifdef ROM_IMPORT
    NxUpdate_Finish(); /* the program's own files are closed */
#endif
    if (sLog != NULL)
        fclose(sLog);
    sLog = NULL;
#ifdef __SWITCH__
    if (sNxlinkSocket >= 0)
    {
        close(sNxlinkSocket);
        NxSockets_Give();
    }
#ifdef ONLINE
    /* A thread that does not end cannot be left in memory that the loader takes
     * back: the whole process ends here, with everything written and closed. */
    if (!stopped)
        svcExitProcess();
#endif
#endif
}
