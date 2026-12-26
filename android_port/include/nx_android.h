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

/* Android's vibrators (nx_rumble.c, Rumble.java): what the device's own can
 * do (0 none, 1 on and off only, 2 with its strength, 3 knocks of the
 * vibrator's own at a strength, 4 clicks of the maker's own); where the
 * connected controllers' rumble goes, looked at again, and what they are; a
 * knock there of ms milliseconds where its length can be chosen, at strength
 * 1-255 (level 1-3 where the strength cannot be set); the game's motor
 * stopped (a knock may play out); a stop, at once. */
#define NX_RUMBLE_DEVICE 1
#define NX_RUMBLE_PADS 2
int NxAndroid_RumbleKind(void);
int NxAndroid_RumbleRoute(char *pads, size_t size);
void NxAndroid_RumbleDevice(char *name, size_t size);
void NxAndroid_RumbleStart(int where, int ms, int strength, int level);
void NxAndroid_RumbleEnd(void);
void NxAndroid_RumbleStop(void);

#endif
