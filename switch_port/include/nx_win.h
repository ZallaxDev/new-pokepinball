/*
 * Windows (MinGW-w64), forced into the platform code by windows.mk: the few
 * POSIX calls it uses, as Windows has them. The program's manifest
 * (windows/pinballnx.manifest.in) makes the C library's file names UTF-8, as
 * SDL's are.
 */
#ifndef NX_WIN_H
#define NX_WIN_H
#ifdef _WIN32

#include <direct.h>
#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

/* One argument: Windows has no modes. */
#define mkdir(path, mode) _mkdir(path)
#define fsync(fd) _commit(fd)

/* Always replacing, as the platform code asks. (The C library keeps a copy.) */
static inline int NxWin_SetEnv(const char *name, const char *value)
{
    char line[1024];

    snprintf(line, sizeof(line), "%s=%s", name, value);
    return _putenv(line) == 0 ? 0 : -1;
}
#define setenv(name, value, replace) NxWin_SetEnv(name, value)

/* Windows' rename fails when the new name is taken; POSIX's replaces it, and
 * the saves rely on that. */
int NxWin_Rename(const char *from, const char *to);
#define rename(from, to) NxWin_Rename(from, to)

#endif
#endif
