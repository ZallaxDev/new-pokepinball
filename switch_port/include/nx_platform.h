#ifndef NX_PLATFORM_H
#define NX_PLATFORM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * Platform side of the Switch port (and of its Linux test build, which runs
 * the same code on a desktop). Nothing here includes game headers: the game
 * reaches it through bridge/nx_game_bridge.c, which includes only this file.
 */

#define NX_GBA_WIDTH 240
#define NX_GBA_HEIGHT 160
#define NX_SRAM_SIZE 0x8000
/* Pixels per row of the frame the GBA renderer draws (FRAME_STRIDE). */
#define NX_FRAME_STRIDE 256

enum
{
    NX_LOG_INFO,
    NX_LOG_ERROR,
    NX_LOG_GAME,
    NX_LOG_VIDEO,
    NX_LOG_AUDIO,
};

void NxLog_Write(int channel, const char *fmt, ...) __attribute__((format(printf, 2, 3)));

/* The command line (nxlink passes one on Switch), given before Init:
 *   exit=N        quit after N frames (as PINBALL_EXIT_FRAME)
 *   script=FILE   input script from FILE in the data folder instead of
 *                 input_script.txt
 *   KEY=VALUE     a setting for this run only (settings.txt keys), e.g.
 *                 antialias=0; settings are then not saved
 * Netloaded with nxlink -s, the log also goes to nxlink's terminal. */
void NxPlatform_SetArgs(int argc, char **argv);
bool NxPlatform_Init(void);
/* The process's memory in the log (Switch only), tagged with when. */
void NxPlatform_LogMemory(const char *when);
void NxPlatform_Shutdown(void);
void NxPlatform_Fatal(const char *message) __attribute__((noreturn));
/* Switch, Android: the system's language, as es-419 or pt-BR ("": unknown). */
void NxPlatform_SystemLanguage(char *out, size_t size);

/* Folder for the save file, the log and the debug files (input_script.txt,
 * dump_frames.txt): sdmc:/switch/pokepinball on Switch, $PINBALL_DATA_DIR
 * (default switch_port/build/host_sd; the AppImage's, ~/.local/share/pokepinball)
 * on Linux, %APPDATA%/pokepinball on Windows. */
const char *NxPlatform_DataDir(void);

/* A file the build carries (the intro's and menus' pictures), opened for
 * reading: from the NRO's RomFS on Switch, the APK's assets on Android, next
 * to the executable elsewhere; failing that, from the data folder. NULL if
 * there is none. */
#include <stdio.h>
FILE *NxPlatform_OpenBundled(const char *name);
/* The same, but never from the data folder. */
FILE *NxPlatform_OpenCarried(const char *name);

/* GBA keys (KEYINPUT bit order, 1 = pressed) for the frame about to run;
 * bits 10 and 11 are the controller's X and Y (top and left face buttons). */
uint16_t NxPlatform_Keys(void);

/* The keyboard is what plays, not a controller (the buttons' names). */
bool NxPlatform_KeyboardLeads(void);

/* What the keys drive now, told by the bridge each frame (the touch
 * controls follow it, nx_touch.c): a screen of menus (the intro, the title,
 * the Pokédex...), a board in play, or a board paused. */
enum
{
    NX_INPUT_SCREEN,
    NX_INPUT_BOARD,
    NX_INPUT_PAUSED,
};
void NxPlatform_SetInputContext(int context);
int NxPlatform_InputContext(void);

/* The controllers' right stick up or down, -1 (up) .. 1, past a dead zone;
 * 0 without one (its left and right are keys: NX_KEY_STICK_*). */
float NxPlatform_RightStickY(void);

/* Rumble (nx_rumble.c): the game's motor, on or off for this frame, told
 * every frame a board runs (Platform_Rumble); a frame it is not told, it
 * stops. It reaches the controllers only with the setting on. The test is
 * the options' when it is turned on: a short one, as the original's. */
void NxPlatform_Rumble(bool on);
void NxPlatform_RumbleTest(void);

/* PC: the screen's display modes, largest first (names "1920x1080"), for the
 * options' resolution; false past the last. */
bool NxPlatform_DisplayMode(int index, int *width, int *height);

/*
 * End of one game frame: present the picture (RGBA5551, NX_FRAME_STRIDE x
 * 160), keep the save file current and service the system. Returns false
 * when the application must quit.
 */
bool NxPlatform_EndFrame(const uint16_t *frame);

#ifdef ROM_IMPORT
/* The game played by itself and unseen, with no sound, save or player, for
 * an import to take pictures from it (bridge/nx_rom_record.c): script's keys
 * (an input script's lines), from frame 0 to last. With a picture (width x
 * height RGBA, rows from the bottom) the table is drawn at that size and
 * the last frame is left there. Stop: whether it got to the last frame. */
void NxPlatform_RecordStart(const char *script, uint32_t last, int width, int height, uint32_t *picture);
bool NxPlatform_RecordStop(void);
bool NxPlatform_RecordQuit(void); /* the player closed the game meanwhile */
/* game.pack has none: NxGame_Run makes them before the game. */
bool NxPlatform_PicturesLeft(void);
/* How much of all the pictures a recording is (0..1), for what is shown. */
void NxPlatform_RecordPart(float from, float to);
/* They did not go well (NxRom_Problem): whether the player wants to try again. */
bool NxPlatform_RecordProblem(void);
void NxPlatform_RecordsEnd(void); /* the game's own frames are shown again */

/* Choosing the ROM (fe_rom.c). PickFile opens the system's own list of files;
 * false: it has none, or not for us. Picked: 1 chosen (its path, and the name
 * the player knows it by), -1 nothing after all, 0 not yet. PickDone: that
 * path is no longer needed (Android: it is a copy). */
bool NxPlatform_PickFile(void);
int NxPlatform_Picked(char *path, size_t pathSize, char *name, size_t nameSize);
void NxPlatform_PickDone(const char *path);
void NxPlatform_PickCancel(void); /* no longer wanted, if it comes */
/* A file can be dropped on the window. */
bool NxPlatform_TakesDrops(void);
#endif

/* The player's input script (script=, input_script.txt) drives this run. */
bool NxPlatform_Scripted(void);
/* Frames presented so far (the input script and frame dumps count these). */
uint32_t NxPlatform_FrameCount(void);
/* The frame about to be shown is in the list of frames to dump (the GBA
 * picture is written too: it must be drawn even where it is not shown). */
bool NxPlatform_FrameDumpDue(void);
/* PINBALL_HEADLESS=1 (Linux): no window, frames recorded to be compared. */
bool NxPlatform_Headless(void);
/* Time stamps for profiling, in microseconds. */
uint64_t NxPlatform_Micros(void);

/* Battery-backed SRAM: loaded at start-up, written back when it changes. */
void NxSave_Load(uint8_t *sram, uint32_t size);
void NxSave_MarkDirty(void);
bool NxSave_Enabled(void); /* false: save=0, nothing read or written */

/* Audio: interleaved stereo frames in fixed point (1 << 23 is full scale). */
void NxAudio_Queue(const int32_t *samples, int frames);
/* audiolog=1: the sound driver's events are logged (Platform_AudioEvent). */
bool NxPlatform_AudioLog(void);

#endif
