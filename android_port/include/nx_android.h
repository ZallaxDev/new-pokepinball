#ifndef NX_ANDROID_H
#define NX_ANDROID_H
/*
 * Android services for the shared platform code (switch_port/src/
 * nx_platform.c, under __ANDROID__): android_port/src/android_platform.c.
 * Platform side only: no game headers.
 */
#include <stdbool.h>
#include <stdio.h>

/* The folder for the save, settings, log and debug files: the app's own
 * folder on shared storage (Android/data/<package>/files, reachable with
 * adb), or its internal one if that is missing. */
const char *NxAndroid_DataDir(void);

/* A file packed in the APK's assets, as a stdio stream (read and seek). */
FILE *NxAndroid_OpenAsset(const char *name);

/* The device's first preferred language, as es or pt-BR ("": unknown). */
void NxAndroid_Language(char *out, size_t size);

/* The screen's density in pixels per inch (for touch sizes). */
float NxAndroid_PixelsPerInch(void);

/* How many controllers are connected: gamepads and joysticks, not keyboards
 * (whose arrow keys Android reports as a D-pad, so SDL may open them as
 * controllers too). */
int NxAndroid_Controllers(void);

/* A file chosen by the player in the system's list (nx_platform.h's PickFile,
 * Picked and PickDone). */
bool NxAndroid_PickFile(void);
int NxAndroid_Picked(char *path, size_t pathSize, char *name, size_t nameSize);
void NxAndroid_PickCancel(void);
bool NxAndroid_IsPicked(const char *path);

/* A new version's APK (nx_update.c) handed to the system's installer, which
 * asks the player and closes the game; the answer: 0 none yet, below 0 it was
 * not installed (UpdateInstall.java). */
bool NxAndroid_Install(const char *path, const char *sha256);
int NxAndroid_InstallAnswer(void);

/* The phone's own vibrator (nx_rumble.c, Rumble.java): what it can do (0
 * none, 1 on and off only, 2 with its strength, 3 knocks of the vibrator's
 * own at a strength); a knock of ms milliseconds where its length can be
 * chosen, at strength 1-255 (level 1-3 where the strength cannot be set);
 * the game's motor stopped (a knock of the vibrator's own plays out); a
 * stop, at once. */
int NxAndroid_RumbleKind(void);
void NxAndroid_RumbleStart(int ms, int strength, int level);
void NxAndroid_RumbleEnd(void);
void NxAndroid_RumbleStop(void);

#endif
