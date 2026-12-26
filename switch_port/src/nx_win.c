/* Windows only: what include/nx_win.h promises, and the system's language. */
#ifdef _WIN32

#define WIN32_LEAN_AND_MEAN
#include <errno.h>
#include <stdbool.h>
#include <windows.h>

#include "nx_platform.h"

/* Laptops with two graphics cards: their drivers look for these names in the
 * program and give it the fast one. Without them OpenGL gets the processor's
 * own. What the user chooses in Windows' settings goes first. */
__declspec(dllexport) extern const DWORD NvOptimusEnablement;
__declspec(dllexport) extern const int AmdPowerXpressRequestHighPerformance;
const DWORD NvOptimusEnablement = 1;
const int AmdPowerXpressRequestHighPerformance = 1;

/* The language Windows itself is shown in, as "es-ES" (no LANG on
 * Windows); the region's when that cannot be read. */
void NxPlatform_SystemLanguage(char *out, size_t size)
{
    wchar_t names[256], name[LOCALE_NAME_MAX_LENGTH];
    ULONG count = 0, length = 256;
    const wchar_t *first = NULL;

    if (size == 0)
        return;
    out[0] = 0;
    /* A list of names, each ended by a zero; the first is the one in use. */
    if (GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, names, &length) && count > 0 && names[0] != 0)
        first = names;
    else if (GetUserDefaultLocaleName(name, LOCALE_NAME_MAX_LENGTH) > 0)
        first = name;
    if (first != NULL)
        WideCharToMultiByte(CP_UTF8, 0, first, -1, out, (int)size, NULL, NULL);
    out[size - 1] = 0;
}

int NxWin_Rename(const char *from, const char *to)
{
    /* Names in UTF-8 (the manifest's code page): the A functions take them. */
    for (int i = 0; !MoveFileExA(from, to, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH); i++)
    {
        DWORD why = GetLastError();
        bool held = why == ERROR_SHARING_VIOLATION || why == ERROR_LOCK_VIOLATION || why == ERROR_ACCESS_DENIED;

        /* (An antivirus or a copy to the cloud holds the old one for a moment;
         * the save that is written on leaving has no other try.) */
        if (!held || i == 5)
        {
            errno = held ? EACCES : why == ERROR_FILE_NOT_FOUND || why == ERROR_PATH_NOT_FOUND ? ENOENT
                  : why == ERROR_DISK_FULL ? ENOSPC : EIO;
            return -1;
        }
        Sleep(20);
    }
    return 0;
}

#else
typedef int NxWinNothing; /* (an empty file is not ISO C) */
#endif
