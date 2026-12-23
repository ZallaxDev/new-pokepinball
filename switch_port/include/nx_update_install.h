/*
 * The program put in the place of the one running, for nx_update.c: the
 * AppImage, the Windows folder's files or the Switch's NRO. (Android's APK is
 * the system's to install: android_port.) Three steps: Stage writes the new
 * version whole beside the old one; Swap, with the game's files closed, is
 * renames alone; Launch starts it. The old version stays beside it until the
 * new one says that it runs (Confirm), and is put back if it does not.
 */
#ifndef NX_UPDATE_INSTALL_H
#define NX_UPDATE_INSTALL_H

#include <stdbool.h>

#include "nx_fetch.h"

typedef enum
{
    NX_INSTALL_NOTHING,
    NX_INSTALL_NEW,    /* this is the new version's first run: Confirm is waited for */
    NX_INSTALL_FAILED, /* it was tried, and this older version is back */
} NxInstallFound;

/* At the start: what an update before this run left, tidied up or put back.
 * code: this version's. */
NxInstallFound NxInstall_Start(int argc, char **argv, int code);
/* There is one file or folder that is this game, and it can be written. */
bool NxInstall_Able(void);
/* The package at f->path, already checked, beside the program (f->path is
 * used up). false: f->error says why, or it was stopped. On a thread. */
bool NxInstall_Stage(NxFetch *f);
/* false: everything is as it was. */
bool NxInstall_Swap(int from, int to);
/* Starts the program in its place, the last thing this one does; if it is the
 * new version and it ends badly before Confirm, the old one is put back and
 * started. */
void NxInstall_Launch(void);
/* The new version runs. false: something of the old one is still in use, ask
 * again later. */
bool NxInstall_Confirm(void);

#endif
