/*
 * The game's own updates (ROM_DATA=import, the build that players get): it
 * looks at the public repository's latest release, says that there is a newer
 * version and, where the system lets it, brings it and puts it in its own
 * place (nx_update_install.h). The screen is fe_update.c.
 *
 * What it believes is update.txt, a file of the release that
 * scripts/update_manifest.py makes and signs:
 *
 *   new-pokepinball update 1
 *   version 1.1.0
 *   code 2
 *   tag v1.1.0
 *   linux 41234567 SHA256 new-pokepinball-linux-x86_64.AppImage
 *   (windows, android, switch and macos, the same)
 *   signature ED25519
 *
 * The signature, of all that comes before its line, is checked with
 * product.mk's GAME_UPDATE_KEY. A build without a key ("none") only opens the
 * release's page. No release, no network or an answer that is not this to
 * the letter: only the log says it, unless the player asked.
 *
 * macOS installs its signed DMG on supported writable local APFS volumes;
 * otherwise it opens the release page. iOS always opens the page; update.txt
 * has no line for iOS.
 */
#ifndef NX_UPDATE_H
#define NX_UPDATE_H

#include <stdbool.h>
#include <stdint.h>

#ifdef ROM_IMPORT

#include "nx_fetch.h"

typedef enum
{
    NX_UPDATE_IDLE,    /* not looked yet */
    NX_UPDATE_LOOKING,
    NX_UPDATE_NONE,    /* this is the latest */
    NX_UPDATE_UNKNOWN, /* it could not be asked */
    NX_UPDATE_FOUND,   /* a newer one; error: why the last try did not end */
    NX_UPDATE_COMING,  /* NxUpdateStatus.get says what it is at */
    NX_UPDATE_READY,   /* here, whole and checked: NxUpdate_Install */
    NX_UPDATE_ASKED,   /* Android's installer has it (its question may be lost: it can be asked again) */
    NX_UPDATE_ENDING,  /* beside the program: the game ends to put it in its place */
} NxUpdateState;

typedef enum
{
    NX_UPDATE_BY_ITSELF,
    NX_UPDATE_BY_SYSTEM, /* Android asks the player, and closes the game */
    NX_UPDATE_BY_HAND,   /* from the release's page */
} NxUpdateHow;

typedef struct
{
    NxUpdateState state;
    NxUpdateHow how;
    NxGetState get;
    NxGetError error;
    bool refused;        /* Android did not install it */
    const char *version; /* the newer one's, from FOUND on */
    int code;
    uint64_t have, total;
} NxUpdateStatus;

/* As the program starts, once the log is open. */
void NxUpdate_Start(int argc, char **argv);
/* Each frame shown. game: one of the game's own; mayLook: this run may look by
 * itself. */
void NxUpdate_Frame(bool game, bool mayLook);
/* A test's update.txt (argument update_url=; the packages beside it). */
void NxUpdate_SetUrl(const char *url);

NxUpdateStatus NxUpdate_Status(void);
/* The newer version found, for a corner of the title; NULL: none. */
const char *NxUpdate_Newer(void);
/* An update was tried and this version was put back (once: told, it is
 * forgotten). */
bool NxUpdate_WentBack(void);
void NxUpdate_Look(void);
void NxUpdate_Download(void);
void NxUpdate_AskStop(void); /* what has come is kept */
/* READY: the game ends (NxUpdate_Ending) and starts again as the new version;
 * on Android, the system's installer. */
void NxUpdate_Install(void);
bool NxUpdate_Ending(void);
/* The release's page, and its opening (false: there is no browser). */
const char *NxUpdate_Page(void);
bool NxUpdate_OpenPage(void);

/* As the program ends: first of all, with its files closed, and last. */
void NxUpdate_Stop(void);
void NxUpdate_Finish(void);
void NxUpdate_Relaunch(void);

#else

static inline const char *NxUpdate_Newer(void) { return 0; }

#endif
#endif
