/* Windows only: what include/nx_win.h promises, and the system's language. */
#ifdef _WIN32

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "nx_platform.h"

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
    return MoveFileExA(from, to, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) ? 0 : -1;
}

#else
typedef int NxWinNothing; /* (an empty file is not ISO C) */
#endif
