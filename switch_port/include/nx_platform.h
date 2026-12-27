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
/* Switch, Android, macOS: the system's language, as es-419 or pt-BR ("":
 * unknown). */
void NxPlatform_SystemLanguage(char *out, size_t size);

/* Folder for the save file, the log and the debug files (input_script.txt,
 * dump_frames.txt): sdmc:/switch/new-pokepinball on Switch, $PINBALL_DATA_DIR
 * (default switch_port/build/host_sd; the AppImage's, ~/.local/share/new-pokepinball)
 * on Linux, %APPDATA%/new-pokepinball on Windows, the app's own on Android. A new
 * folder that is missing starts as a copy of the old one, named "pokepinball"
 * (or $PINBALL_OLD_DATA_DIR's): nx_product.h. */
const char *NxPlatform_DataDir(void);

/* A file the build carries (the intro's and menus' pictures), opened for
 * reading: from the NRO's RomFS on Switch, the APK's assets on Android, next
 * to the executable elsewhere; failing that, from the data folder. NULL if
 * there is none. */
#include <stdio.h>
FILE *NxPlatform_OpenBundled(const char *name);
/* The same, but never from the data folder. */
FILE *NxPlatform_OpenCarried(const char *name);

/* A frame's sound of the Game Boy tables (16-bit stereo pairs; count 0:
 * silence), with the screens' own sounds and without the GBA game's song; and
 * the rate it is made at, for a frame of theirs to last one of these. */
void NxPlatform_QueueGameBoy(const int16_t *samples, int count);
unsigned NxPlatform_GameBoyRate(void);
unsigned NxPlatform_AudioRate(void); /* of the game's sound, before the output's */

/* The keys: the GBA's (KEYINPUT bit order) and the port's own above them. The
 * face buttons by their place, as Nintendo names them. */
enum
{
    NX_KEY_A = 1 << 0, /* the right one */
    NX_KEY_B = 1 << 1, /* the bottom one */
    NX_KEY_SELECT = 1 << 2,
    NX_KEY_START = 1 << 3,
    NX_KEY_RIGHT = 1 << 4,
    NX_KEY_LEFT = 1 << 5,
    NX_KEY_UP = 1 << 6,
    NX_KEY_DOWN = 1 << 7,
    NX_KEY_R = 1 << 8,
    NX_KEY_L = 1 << 9,
    NX_KEY_X = 1 << 10, /* the top one */
    NX_KEY_Y = 1 << 11, /* the left one */
    NX_KEY_ZL = 1 << 12,
    NX_KEY_ZR = 1 << 13,
    NX_KEY_STICK_LEFT = 1 << 14, /* the right stick, pushed left or right */
    NX_KEY_STICK_RIGHT = 1 << 15,
};

/* The keys (1 = pressed) for the frame about to run: the same however many
 * times they are asked for in it. */
uint16_t NxPlatform_Keys(void);
/* Those of them a finger's zones give (nx_touch.h). */
uint16_t NxPlatform_TouchKeys(void);
/* What the controllers' face buttons are from now on. The table's: by their
 * place, whatever the controller. The menus' (at first, and for whatever
 * asks something): A accepts and B goes back, the bottom and the right
 * buttons but on Nintendo's controllers. A button held whose meaning changes
 * is not given until it is let go. */
void NxPlatform_SetTableButtons(bool table);
/* Whose buttons has the controller that plays, for their names. */
enum
{
    NX_PAD_NINTENDO,
    NX_PAD_XBOX,
    NX_PAD_PS3,
    NX_PAD_PS4,
    NX_PAD_PS5,
};
int NxPlatform_PadStyle(void);
bool NxPlatform_PadAcceptsRight(void); /* the menus' A is the right button, not the bottom one */

/* The keyboard is what plays, not a controller (the buttons' names). */
bool NxPlatform_KeyboardLeads(void);
/* The name printed on the keyboard's key at the place of US QWERTY's letter
 * (an upper case A to Z): the layout's own (AZERTY's "A" for Q), else the
 * letter itself. */
const char *NxPlatform_KeyLabel(char letter); /* (one buffer for each letter) */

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
/* A stick pressed in, held: the right one 1, the left one -1 (a controller's
 * zoom on a table); 0 none, or both. */
int NxPlatform_SticksIn(void);
/* The first game's guide may show (fe_guide.c): not in the recorded games. */
bool NxPlatform_GuideAllowed(void);
/* The frame shown again with the game waiting (the guide holds it): its
 * sound silent, input read. false: the program is to end. */
bool NxPlatform_HoldFrame(const uint16_t *frame);
/* The keys held now are not given again until they are let go (after a
 * screen over the game that they were pressed on). */
void NxPlatform_MaskHeldKeys(void);
/* Only these, of those held now. */
void NxPlatform_MaskKeys(uint16_t keys);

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
/* The board of the last recording that kept a picture, as room.pack
 * (nx_room.h; malloc'd, the caller's; NULL: none). */
uint8_t *NxPlatform_RecordedRoom(size_t *size);
bool NxPlatform_RecordQuit(void); /* the player closed the game meanwhile */
/* game.pack has none: NxGame_Run makes them before the game. */
bool NxPlatform_PicturesLeft(void);
/* How much of all the pictures a recording is (0..1), for what is shown. */
void NxPlatform_RecordPart(float from, float to);
/* They did not go well (NxRom_Problem): whether the player wants to try again. */
bool NxPlatform_RecordProblem(void);
void NxPlatform_RecordsEnd(void); /* the game's own frames are shown again */
#endif

/* Choosing the ROM (fe_rom.c, nx_pick.c). PickFile opens the system's own
 * dialog, or starts the Switch's search of its card; folder: where to begin,
 * if it can be said. false: there is none, or not for us. Picked: 1 chosen
 * (its path, and the name the player knows it by), -1 nothing after all, -2
 * the game's own list is wanted (with PickFound's files, if any), 0 not yet.
 * PickDone: that path is no longer needed (Android: it is a copy). */
/* Which ROM: the game's, or the Game Boy tables'. */
void NxPlatform_PickKind(bool gameBoy);
bool NxPlatform_PickFile(const char *folder);
int NxPlatform_Picked(char *path, size_t pathSize, char *name, size_t nameSize);
void NxPlatform_PickDone(const char *path);
void NxPlatform_PickCancel(void); /* no longer wanted, if it comes */
typedef enum
{
    NX_PICK_NONE,
    NX_PICK_WINDOW, /* a dialog of the system's is open over the game */
    NX_PICK_SEARCH, /* the card is being searched */
} NxPickShown;
NxPickShown NxPlatform_PickShown(void);
/* The Switch: the files its search found, the likeliest first; NULL past
 * the last. */
const char *NxPlatform_PickFound(int index, uint64_t *size);
/* Windows: the drive letters there are (bit 0 A:, 1 B:...); 0 elsewhere. */
unsigned NxPlatform_Drives(void);
/* The data folder as the player finds it, to copy a file there by hand; NULL:
 * they cannot. */
const char *NxPlatform_CopyFolder(void);
/* The device does not go to sleep by itself meanwhile (a download). */
void NxPlatform_StayAwake(bool on);
/* A file can be dropped on the window. */
bool NxPlatform_TakesDrops(void);
/* Where the game's own list of folders starts. */
const char *NxPlatform_FirstFolder(void);

/* The player's input script (script=, input_script.txt) drives this run. */
bool NxPlatform_Scripted(void);
#ifndef __SWITCH__
/* The game's window, for what the system shows over it. */
struct SDL_Window;
struct SDL_Window *NxPlatform_SdlWindow(void);
#endif
/* Frames presented so far (the input script and frame dumps count these). */
uint32_t NxPlatform_FrameCount(void);
/* The frame about to be shown is in the list of frames to dump (the GBA
 * picture is written too: it must be drawn even where it is not shown). */
bool NxPlatform_FrameDumpDue(void);
/* PINBALL_HEADLESS=1 (Linux): no window, frames recorded to be compared. */
bool NxPlatform_Headless(void);
/* Time stamps for profiling, in microseconds. */
uint64_t NxPlatform_Micros(void);
/* trace=1: frame times in the log. Each frame over 18 ms, and every frame for
 * the next 'frames' after NxPlatform_TraceWindow (a board entered), gets a
 * line with where its time went: the sections named with NxPlatform_Trace,
 * each the time since 'start'. NxPlatform_Trace returns the time now (the
 * next section's start); it costs nothing more than that when off. */
uint64_t NxPlatform_Trace(const char *section, uint64_t start);
void NxPlatform_TraceWindow(unsigned frames);

/* Battery-backed SRAM: loaded at start-up, written back when it changes. */
void NxSave_Load(uint8_t *sram, uint32_t size);
void NxSave_MarkDirty(void);
bool NxSave_Enabled(void); /* false: save=0, nothing read or written */

/* Audio: interleaved stereo frames in fixed point (1 << 23 is full scale). */
void NxAudio_Queue(const int32_t *samples, int frames);
/* audiolog=1: the sound driver's events are logged (Platform_AudioEvent). */
bool NxPlatform_AudioLog(void);

#endif
