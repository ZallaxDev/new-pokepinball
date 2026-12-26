/*
 * The power cut at one step of writing game.pack, for check_room.sh: loaded
 * before the C library (LD_PRELOAD), it counts what the game does to game.pack
 * and game.pack.tmp, and ends the process before step CUT_AT. What was written
 * to the .tmp and not synced is lost by half, and a header written over
 * game.pack's and not synced is the one before. CUT_LOG: a file for the steps'
 * names, one a line.
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define REAL(name) static __typeof__(name) *real; if (real == NULL) real = (__typeof__(name) *)dlsym(RTLD_NEXT, #name)

static FILE *sFile; /* the game has one of them open for writing at a time */
static int sFd = -1, sStep;
static char sUnsynced[1024];
static char sPack[1024], sBefore[1568]; /* game.pack, written over: its header on the disk */
static size_t sHad;

static int Ours(const char *path)
{
    const char *name = strrchr(path, '/');

    name = name != NULL ? name + 1 : path;
    return !strcmp(name, "game.pack") || !strcmp(name, "game.pack.tmp");
}

static size_t Header(const char *path)
{
    int fd = open(path, O_RDONLY);
    ssize_t n = fd >= 0 ? read(fd, sBefore, sizeof(sBefore)) : 0;

    if (fd >= 0)
        close(fd);
    return n > 0 ? (size_t)n : 0;
}

static void Step(const char *what, const char *on)
{
    const char *at = getenv("CUT_AT"), *log = getenv("CUT_LOG");
    struct stat st;

    sStep++;
    if (log != NULL)
    {
        FILE *(*start)(const char *, const char *) = (FILE * (*)(const char *, const char *)) dlsym(RTLD_NEXT, "fopen");
        int (*end)(FILE *) = (int (*)(FILE *))dlsym(RTLD_NEXT, "fclose");
        FILE *f = start(log, "a");

        if (f != NULL)
            fprintf(f, "%d %s %s\n", sStep, what, on), end(f);
    }
    if (at == NULL || sStep != atoi(at))
        return;
    if (sUnsynced[0] != 0 && stat(sUnsynced, &st) == 0 && truncate(sUnsynced, st.st_size / 2) != 0)
        _exit(99);
    if (sPack[0] != 0 && sHad != 0)
    {
        int fd = open(sPack, O_WRONLY);

        if (fd < 0 || pwrite(fd, sBefore, sHad, 0) != (ssize_t)sHad)
            _exit(99);
    }
    _exit(77);
}

FILE *fopen(const char *path, const char *mode)
{
    REAL(fopen);
    FILE *f;

    if (mode[0] == 'r' && strchr(mode, '+') == NULL)
        return real(path, mode);
    if (!Ours(path))
        return real(path, mode);
    Step("fopen", strstr(path, ".tmp") != NULL ? "tmp" : "pack");
    if ((f = real(path, mode)) == NULL)
        return NULL;
    sFile = f, sFd = fileno(f);
    snprintf(sUnsynced, sizeof(sUnsynced), "%s", mode[0] == 'w' ? path : "");
    snprintf(sPack, sizeof(sPack), "%s", mode[0] == 'w' ? "" : path);
    sHad = mode[0] == 'w' ? 0 : Header(path);
    return f;
}

size_t fwrite(const void *data, size_t size, size_t count, FILE *f)
{
    REAL(fwrite);

    if (sFile != NULL && f == sFile)
        Step("fwrite", "-");
    return real(data, size, count, f);
}

int fflush(FILE *f)
{
    REAL(fflush);

    if (sFile != NULL && f == sFile)
        Step("fflush", "-");
    return real(f);
}

int fsync(int fd)
{
    REAL(fsync);
    int result;

    if (fd != sFd || fd < 0)
        return real(fd);
    Step("fsync", "-");
    result = real(fd);
    sUnsynced[0] = 0;
    if (sPack[0] != 0)
        sHad = Header(sPack);
    return result;
}

int ftruncate(int fd, off_t size)
{
    REAL(ftruncate);

    if (fd == sFd && fd >= 0)
        Step("ftruncate", "-");
    return real(fd, size);
}

int fclose(FILE *f)
{
    REAL(fclose);

    if (sFile != NULL && f == sFile)
    {
        Step("fclose", "-");
        sFile = NULL, sFd = -1;
    }
    return real(f);
}

int rename(const char *from, const char *to)
{
    REAL(rename);

    if (Ours(from))
        Step("rename", "-");
    return real(from, to);
}

int remove(const char *path)
{
    REAL(remove);

    if (Ours(path))
        Step("remove", "-");
    return real(path);
}
