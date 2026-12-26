/* The saves' files: see nx_file.h. scripts/check_save.sh cuts them at each step. */
#include <errno.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

#include "nx_file.h"
#include "nx_platform.h"

static bool Whole(const char *path, size_t size)
{
    struct stat st;

    return stat(path, &st) == 0 && S_ISREG(st.st_mode) && (unsigned long long)st.st_size >= size;
}

/* Under its own name. In one step where the system has it (Windows too:
 * nx_win.h); the Switch's rename does not replace, so the old one goes first,
 * and until the new one has its name NxFile_Read finds it as the .tmp. */
static bool Rename(const char *tmp, const char *path)
{
#if defined(__SWITCH__) || defined(NX_FILE_AS_SWITCH)
    remove(path);
#endif
    return rename(tmp, path) == 0;
}

static bool ReadWhole(const char *path, void *data, size_t size)
{
    FILE *f = fopen(path, "rb");
    bool good;

    if (f == NULL)
        return false;
    good = fread(data, 1, size, f) == size;
    fclose(f);
    return good;
}

bool NxFile_Read(const char *path, void *data, size_t size)
{
    char tmp[1040];

    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    if (ReadWhole(path, data, size))
    {
        /* (A write that was cut: left there, it would come back if the
         * player took the save away to begin again.) */
        remove(tmp);
        return true;
    }
    if (!ReadWhole(tmp, data, size))
        return false;
    NxLog_Write(NX_LOG_INFO, "%s is missing or cut short: read from its .tmp", path);
    Rename(tmp, path);
    return true;
}

bool NxFile_Write(const char *path, const void *data, size_t size)
{
    char tmp[1040];
    FILE *f;
    bool good;
    int why;

    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    /* Never over the only good one there is. */
    if (!Whole(path, size) && Whole(tmp, size) && !Rename(tmp, path))
        return false;
    if ((f = fopen(tmp, "wb")) == NULL)
        return false;
    /* On the disk before it gets its name, or a power cut could leave the
     * name with nothing behind it. */
    good = fwrite(data, 1, size, f) == size && fflush(f) == 0 && fsync(fileno(f)) == 0;
    why = errno;
    if (fclose(f) != 0 && good)
        good = false, why = errno;
    if (!good)
    {
        remove(tmp);
        errno = why;
        return false;
    }
    return Rename(tmp, path);
}
