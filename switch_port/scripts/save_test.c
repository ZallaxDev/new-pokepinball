/*
 * The saves' files (src/nx_file.c) with the power cut at each step, and with
 * each step refused as a full disk does. For check_save.sh, which builds it
 * three times: as the PCs and Android replace a file, as the Switch does
 * (-DNX_FILE_AS_SWITCH: rename refuses a name that is taken) and as 1.0.0 did
 * (-DAS_1_0_0), which has to fail, or this would prove nothing.
 *
 * A cut: the process ends there, and what was written to a file and not
 * synced is lost, all of it or a half.
 *   save_test FOLDER
 */
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "nx_file.h"
#include "nx_platform.h"

enum { SIZE = 32768, OLD = 1, NEW = 2, NEWER = 3, NOTHING = 0, BROKEN = -1 };

static char sPath[512], sTmp[520], sKept[2][520];
static int sStep, sCutAt, sFailAt; /* counted from 1; 0: never */
static int sHalf;                  /* what a cut leaves of what was not synced */
static char sUnsynced[1040];
static int sWrong, sTried;

void NxLog_Write(int channel, const char *fmt, ...)
{
    (void)channel, (void)fmt;
}

/* ── The system's calls ─────────────────────────────────────────────────── */

FILE *__real_fopen(const char *path, const char *mode);
size_t __real_fwrite(const void *data, size_t size, size_t count, FILE *f);
int __real_fflush(FILE *f), __real_fsync(int fd), __real_fclose(FILE *f);
int __real_rename(const char *from, const char *to), __real_remove(const char *path);

static void Cut(void)
{
    struct stat st;

    if (sUnsynced[0] != 0 && stat(sUnsynced, &st) == 0 && truncate(sUnsynced, sHalf ? st.st_size / 2 : 0) != 0)
        _exit(99);
    _exit(77);
}

/* True: this step is refused. */
static bool Step(void)
{
    if (++sStep == sCutAt)
        Cut();
    errno = ENOSPC;
    return sStep == sFailAt;
}

FILE *__wrap_fopen(const char *path, const char *mode)
{
    FILE *f;

    if (mode[0] == 'r')
        return __real_fopen(path, mode);
    if (Step())
        return NULL;
    if ((f = __real_fopen(path, mode)) != NULL)
        snprintf(sUnsynced, sizeof(sUnsynced), "%s", path);
    return f;
}

size_t __wrap_fwrite(const void *data, size_t size, size_t count, FILE *f)
{
    if (Step())
        return __real_fwrite(data, size, count / 2, f);
    return __real_fwrite(data, size, count, f);
}

int __wrap_fflush(FILE *f)
{
    return Step() ? EOF : __real_fflush(f);
}

int __wrap_fsync(int fd)
{
    if (Step())
        return -1;
    sUnsynced[0] = 0;
    return __real_fsync(fd);
}

int __wrap_fclose(FILE *f)
{
    bool refused = Step();

    return __real_fclose(f) != 0 || refused ? EOF : 0;
}

int __wrap_rename(const char *from, const char *to)
{
#ifdef NX_FILE_AS_SWITCH
    struct stat st;

    if (stat(to, &st) == 0)
        return errno = EEXIST, -1;
#endif
    if (Step())
        return -1;
    if (!strcmp(sUnsynced, from))
        snprintf(sUnsynced, sizeof(sUnsynced), "%s", to);
    return __real_rename(from, to);
}

int __wrap_remove(const char *path)
{
    return Step() ? -1 : __real_remove(path);
}

/* ── What is tried ──────────────────────────────────────────────────────── */

#ifdef AS_1_0_0
static bool Write(const char *path, const void *data, size_t size)
{
    char tmp[1040];
    FILE *f;

    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    if ((f = fopen(tmp, "wb")) == NULL)
        return false;
    if (fwrite(data, 1, size, f) != size)
        return fclose(f), false;
    fclose(f);
    remove(path);
    rename(tmp, path);
    return true;
}

static bool Read(const char *path, void *data, size_t size)
{
    FILE *f = fopen(path, "rb");
    bool good = f != NULL && fread(data, 1, size, f) == size;

    if (f != NULL)
        fclose(f);
    return good;
}
#else
#define Write NxFile_Write
#define Read NxFile_Read
#endif

static void Fill(unsigned char *data, int which)
{
    for (int i = 0; i < SIZE; i++)
        data[i] = (unsigned char)(i * 7 + (i >> 8) + which * 61);
}

static void Put(const char *path, int which, int size)
{
    unsigned char data[SIZE];
    FILE *f;

    __real_remove(path);
    if (which == NOTHING)
        return;
    Fill(data, which);
    f = __real_fopen(path, "wb");
    if (f == NULL || __real_fwrite(data, 1, (size_t)size, f) != (size_t)size || __real_fclose(f) != 0)
        perror(path), exit(2);
}

static void Copy(const char *from, const char *to)
{
    static unsigned char data[SIZE + 1];
    FILE *f = __real_fopen(from, "rb");
    size_t size;

    __real_remove(to);
    if (f == NULL)
        return;
    size = fread(data, 1, sizeof(data), f);
    __real_fclose(f);
    if ((f = __real_fopen(to, "wb")) == NULL || __real_fwrite(data, 1, size, f) != size || __real_fclose(f) != 0)
        perror(to), exit(2);
}

static int Found(void)
{
    static unsigned char data[SIZE], wanted[SIZE];

    if (!Read(sPath, data, SIZE))
        return NOTHING;
    for (int which = OLD; which <= NEWER; which++)
    {
        Fill(wanted, which);
        if (!memcmp(data, wanted, SIZE))
            return which;
    }
    return BROKEN;
}

/* The game: it reads its save (`reads`; else it did before) and writes `which`,
 * that step refused and cut at that other. True: it got to the end. */
static bool Game(bool reads, int which, int failAt, int cutAt)
{
    int status;
    pid_t child;

    fflush(stdout);
    if ((child = fork()) == 0)
    {
        unsigned char data[SIZE];

        sStep = 0, sCutAt = cutAt, sFailAt = failAt, sUnsynced[0] = 0;
        if (reads)
            Found();
        Fill(data, which);
        _exit(Write(sPath, data, SIZE) ? 0 : 1);
    }
    if (child < 0 || waitpid(child, &status, 0) < 0 || !WIFEXITED(status) || (WEXITSTATUS(status) > 1 && WEXITSTATUS(status) != 77))
        fprintf(stderr, "the test itself failed\n"), exit(2);
    return WEXITSTATUS(status) != 77;
}

static void Wants(bool good, const char *what, int step, int second, int found)
{
    sTried++;
    if (good)
        return;
    if (sWrong++ < 8)
        printf("  WRONG: %s, step %d, then %d: %d is read\n", what, step, second, found);
}

/* From what is there now, whose save is `old`: cut at each step, twice. */
static void Cuts(const char *what, int old)
{
    char from[2][520];

    for (int i = 0; i < 2; i++)
    {
        snprintf(from[i], sizeof(from[i]), "%s.from%d", sPath, i);
        Copy(i ? sTmp : sPath, from[i]);
    }
    for (int step = 1, whole = 0; !whole; step++)
    {
        int first, again;

        Copy(from[0], sPath), Copy(from[1], sTmp);
        whole = Game(true, NEW, 0, step);
        Copy(sPath, sKept[0]), Copy(sTmp, sKept[1]);
        first = Found();
        Wants(whole ? first == NEW : first == old || first == NEW, what, step, 0, first);
        again = Found();
        Wants(again == first, what, step, -1, again);
        for (int second = 1, done = 0; !done; second++)
        {
            int found;

            Copy(sKept[0], sPath), Copy(sKept[1], sTmp);
            done = Game(true, NEWER, 0, second);
            found = Found();
            Wants(done ? found == NEWER : found == first || found == NEWER, what, step, second, found);
        }
    }
    for (int i = 0; i < 2; i++)
        __real_remove(from[i]), __real_remove(sKept[i]);
}

/* Each step refused: it says so, and what there was is there. */
static void Refusals(void)
{
    unsigned char data[SIZE];

    Fill(data, NEW);
    for (int step = 1;; step++)
    {
        bool good;
        int found, steps;

        Put(sPath, OLD, SIZE), Put(sTmp, NOTHING, 0);
        sStep = sCutAt = 0, sFailAt = step;
        good = Write(sPath, data, SIZE);
        steps = sStep, sFailAt = 0;
        found = Found();
        if (steps < step)
        {
            Wants(good && found == NEW, "nothing refused", step, 0, found);
            break;
        }
        Wants(found == (good ? NEW : OLD) || found == NEW, "refused", step, 0, found);
        Wants(good ? found == NEW : true, "refused, and not told", step, 0, found);
        /* And once there is room. */
        good = Write(sPath, data, SIZE);
        found = Found();
        Wants(good && found == NEW, "refused, and then not", step, 0, found);
    }
}

/* The Switch's rename refused once the old one is gone, and the game going on:
 * the .tmp is the only good one while it is tried again, each step of that
 * refused in turn, and cut. */
static void OnlyOne(int shortSize)
{
    for (int refused = 0; refused <= 12; refused++)
        for (int cut = 1, whole = 0; !whole; cut++)
        {
            int found;

            Put(sPath, shortSize ? OLD : NOTHING, shortSize), Put(sTmp, OLD, SIZE);
            whole = Game(false, NEW, refused, cut);
            found = Found();
            Wants(found == OLD || found == NEW, "the only good one", refused, cut, found);
        }
}

int main(int argc, char **argv)
{
    if (argc != 2)
        return 2;
    snprintf(sPath, sizeof(sPath), "%s/pokepinball.sav", argv[1]);
    snprintf(sTmp, sizeof(sTmp), "%s.tmp", sPath);
    for (int i = 0; i < 2; i++)
        snprintf(sKept[i], sizeof(sKept[i]), "%s.kept%d", sPath, i);
    for (sHalf = 0; sHalf < 2; sHalf++)
    {
        Put(sPath, NOTHING, 0), Put(sTmp, NOTHING, 0);
        Cuts("the first save", NOTHING);
        Put(sPath, OLD, SIZE), Put(sTmp, NOTHING, 0);
        Cuts("a save there is", OLD);
        Put(sPath, NOTHING, 0), Put(sTmp, OLD, SIZE);
        Cuts("only its .tmp", OLD);
        Put(sPath, OLD, SIZE / 2), Put(sTmp, OLD, SIZE);
        Cuts("a short one and its .tmp", OLD);
        Put(sPath, OLD, SIZE), Put(sTmp, NEWER, SIZE / 2);
        Cuts("a short .tmp", OLD);
        OnlyOne(0);
        OnlyOne(SIZE / 2);
    }
    Refusals();
    /* A .tmp left behind does not come back when the save is taken away. */
    Put(sPath, OLD, SIZE), Put(sTmp, NEWER, SIZE);
    Wants(Found() == OLD, "the save and a .tmp", 0, 0, 0);
    __real_remove(sPath);
    Wants(Found() == NOTHING, "the save taken away", 0, 0, 0);
    printf("%d tried, %d wrong\n", sTried, sWrong);
    return sWrong != 0;
}
