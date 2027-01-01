/*
 * The program replaced by its new version: see nx_update_install.h.
 *
 * PROGRAM is the file that is started. Beside it, only while there is
 * something to do:
 *
 *   Linux, Switch   PROGRAM.new       the new version, whole
 *                   PROGRAM.previous  the old one (NAME-previous.nro on the
 *                                     Switch: the homebrew menu lists it)
 *                   PROGRAM.update    the state
 *   Windows         update-new/       the files that change
 *                   update-old/       the ones they took the place of
 *                   update-state.txt  the state, and those files' names: "="
 *                                     before one that takes another's place,
 *                                     "+" before a new one
 *
 * The state is written before the first rename: "PHASE FROM TO", the
 * versions' codes; PHASE is "installing", or "failed" for the old version to
 * tell. An old version that finds "installing" puts back what was left half
 * way (a power cut, a new version that never started).
 */
#if defined(NX_XDG_DATA) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE /* posix_spawn_file_actions_addclosefrom_np */
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "nx_platform.h"
#include "nx_product.h"
#include "nx_update_install.h"

#if defined(NX_XDG_DATA) || defined(_WIN32) || defined(__SWITCH__)

#define ROOM 1100

static char sProgram[1024]; /* empty: this copy cannot be replaced */
static char sState[ROOM];
static bool sSwapped;
static bool sHalf; /* what was moved could not all be moved back: the state stays for the next start */

/* ── The state ────────────────────────────────────────────────────────── */

static bool CloseWell(FILE *f)
{
    bool good = fflush(f) == 0;

#ifndef __SWITCH__
    good = fsync(fileno(f)) == 0 && good;
#endif
    return fclose(f) == 0 && good;
}

static bool ReadState(char phase[16], int *from, int *to)
{
    FILE *f = fopen(sState, "r");
    bool good = f != NULL && fscanf(f, "%15s %d %d", phase, from, to) == 3;

    if (f != NULL)
        fclose(f);
    return good;
}

static bool WriteState(const char *phase, int from, int to, const char *names)
{
    FILE *f = fopen(sState, "w");

    if (f == NULL)
        return false;
    fprintf(f, "%s %d %d\n%s", phase, from, to, names);
    if (ferror(f) == 0)
        return CloseWell(f);
    fclose(f);
    return false;
}

static bool Exists(const char *path)
{
    struct stat st;

    return stat(path, &st) == 0;
}

/* ── One file: the AppImage, the NRO ──────────────────────────────────── */

#ifndef _WIN32

static char sNew[ROOM], sOld[ROOM];

static void Names(void)
{
    snprintf(sNew, sizeof(sNew), "%s.new", sProgram);
    snprintf(sState, sizeof(sState), "%s.update", sProgram);
#ifdef __SWITCH__
    snprintf(sOld, sizeof(sOld), "%.*s-previous.nro", (int)strlen(sProgram) - 4, sProgram);
#else
    snprintf(sOld, sizeof(sOld), "%s.previous", sProgram);
#endif
}

#ifdef __SWITCH__
#include <switch.h>

static void FindProgram(int argc, char **argv)
{
    size_t n = argc > 0 ? strlen(argv[0]) : 0;

    /* (From nxlink too: it leaves the NRO on the card. Loaded otherwise,
     * there is no file to put another in the place of.) */
    if (n > 10 && n < sizeof(sProgram) && strncmp(argv[0], "sdmc:/", 6) == 0 && strcasecmp(argv[0] + n - 4, ".nro") == 0
        && NxFetch_FileSize(argv[0]) > 0 && envHasNextLoad())
        strcpy(sProgram, argv[0]);
}
#else
static char **sArgv;

/* The AppImage this runs from: $APPIMAGE, if this program is really inside it
 * (another program's AppImage may have started this one). */
static void FindProgram(int argc, char **argv)
{
    const char *image = getenv("APPIMAGE"), *mounted = getenv("APPDIR");
    char self[1024], magic[3] = "";
    ssize_t n = readlink("/proc/self/exe", self, sizeof(self) - 1);
    size_t m = mounted != NULL ? strlen(mounted) : 0;
    FILE *f;

    (void)argc;
    sArgv = argv;
    if (image == NULL || image[0] != '/' || strlen(image) >= sizeof(sProgram) || m == 0 || n <= (ssize_t)m)
        return;
    self[n] = 0;
    if (strncmp(self, mounted, m) != 0 || self[m] != '/' || (f = fopen(image, "rb")) == NULL)
        return;
    if (fseek(f, 8, SEEK_SET) == 0 && fread(magic, 1, 3, f) == 3 && memcmp(magic, "AI\2", 3) == 0)
        strcpy(sProgram, image);
    fclose(f);
}
#endif

bool NxInstall_Stage(NxFetch *f)
{
    FILE *in, *out;
    static char block[64 * 1024];
    struct stat st;
    NxSha256 sum;
    char hex[65];
    size_t n;
    bool good;

    remove(sNew);
    if (rename(f->path, sNew) != 0)
    {
        /* Another disk: copied, and its sum taken again on the way. */
        in = fopen(f->path, "rb"), out = in != NULL ? fopen(sNew, "wb") : NULL;
        good = out != NULL;
        NxSha256_Start(&sum);
        while (good && !NxFetch_Stopped(f) && (n = fread(block, 1, sizeof(block), in)) > 0)
        {
            NxSha256_Add(&sum, block, n);
            good = fwrite(block, 1, n, out) == n;
        }
        if (out != NULL)
            good = CloseWell(out) && good;
        if (in != NULL)
            fclose(in);
        NxSha256_Hex(&sum, hex);
        if (NxFetch_Stopped(f) || !good || strcmp(hex, f->sha256) != 0)
        {
            remove(sNew);
            if (!NxFetch_Stopped(f))
                SDL_AtomicSet(&f->error, NX_GET_DISK);
            return false;
        }
        remove(f->path);
    }
#ifndef __SWITCH__
    if (stat(sProgram, &st) != 0 || chmod(sNew, (st.st_mode & 0777) | 0100) != 0)
    {
        remove(sNew);
        SDL_AtomicSet(&f->error, NX_GET_DISK);
        return false;
    }
#else
    (void)st;
#endif
    return true;
}

#ifndef __SWITCH__
/* from's bytes in to, another file. */
static bool Copy(const char *from, const char *to)
{
    static char block[64 * 1024];
    FILE *in = fopen(from, "rb"), *out = in != NULL ? fopen(to, "wb") : NULL;
    bool good = out != NULL;
    size_t n;

    while (good && (n = fread(block, 1, sizeof(block), in)) > 0)
        good = fwrite(block, 1, n, out) == n;
    good = good && ferror(in) == 0;
    if (out != NULL)
        good = CloseWell(out) && good;
    if (in != NULL)
        fclose(in);
    return good;
}
#endif

static bool PutBack(void)
{
    if (!Exists(sOld))
        return Exists(sProgram);
#ifdef __SWITCH__
    remove(sProgram); /* (its rename does not replace) */
#endif
    return rename(sOld, sProgram) == 0;
}

static bool Replace(int from, int to)
{
    remove(sOld);
    if (!Exists(sNew) || !WriteState("installing", from, to, ""))
        return false;
#ifdef __SWITCH__
    if (rename(sProgram, sOld) != 0) /* (one does not go over another there) */
        return false;
#else
    /* With a second name for the old one (a copy, on a card or a stick that
     * has no such names), there is always a PROGRAM. */
    if (link(sProgram, sOld) != 0 && !(Copy(sProgram, sOld) && chmod(sOld, 0755) == 0))
    {
        remove(sOld);
        return false;
    }
#endif
    if (rename(sNew, sProgram) == 0)
        return true;
    sHalf = !PutBack();
    return false;
}

static bool Tidy(void)
{
    remove(sNew);
    remove(sOld);
    return true;
}

static bool Writable(void)
{
    FILE *f = fopen(sNew, "ab");

    if (f == NULL)
        return false;
    fclose(f);
    remove(sNew);
    return true;
}

#else /* ── The Windows folder ───────────────────────────────────────────── */

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <dirent.h>
#include <zlib.h>

#define EXE NX_GAME_SLUG ".exe" /* in the ZIP */
#define FILES 64
#define NAME 100

static char sFolder[1024]; /* with its last slash */

static const char *In(char out[ROOM], const char *folder, const char *name)
{
    snprintf(out, ROOM, "%s%s%s", sFolder, folder, name);
    return out;
}

static void Names(void)
{
    In(sState, "", "update-state.txt");
}

static void FindProgram(int argc, char **argv)
{
    wchar_t wide[1024];
    DWORD n = GetModuleFileNameW(NULL, wide, 1024);
    char *slash;

    (void)argc, (void)argv;
    if (n == 0 || n >= 1024 || WideCharToMultiByte(CP_UTF8, 0, wide, -1, sProgram, sizeof(sProgram), NULL, NULL) == 0)
    {
        sProgram[0] = 0;
        return;
    }
    slash = strrchr(sProgram, '\\');
    if (slash == NULL || strlen(slash + 1) >= NAME)
        sProgram[0] = 0;
    else
        snprintf(sFolder, sizeof(sFolder), "%.*s", (int)(slash + 1 - sProgram), sProgram);
}

/* A file just written or closed may be held a moment (an antivirus). */
static bool Move(const char *from, const char *to)
{
    for (int i = 0; i < 30; i++)
    {
        if (rename(from, to) == 0)
            return true;
        if (!Exists(from))
            return false;
        SDL_Delay(100);
    }
    return false;
}

static bool Empty(const char *folder)
{
    char path[ROOM], file[ROOM];
    DIR *dir = opendir(In(path, "", folder));
    struct dirent *entry;
    char inside[NAME];
    bool all = true;

    if (dir == NULL)
        return true;
    snprintf(inside, sizeof(inside), "%s\\", folder);
    while ((entry = readdir(dir)) != NULL)
        if (strcmp(entry->d_name, ".") != 0 && strcmp(entry->d_name, "..") != 0)
            all = remove(In(file, inside, entry->d_name)) == 0 && all;
    closedir(dir);
    return rmdir(path) == 0 && all;
}

static bool Tidy(void)
{
    bool all = Empty("update-new");

    return Empty("update-old") && all;
}

static bool Writable(void)
{
    char path[ROOM];

    Tidy();
    if (mkdir(In(path, "", "update-new"), 0777) != 0)
        return false;
    rmdir(path);
    return true;
}

static uint32_t Le(const uint8_t *p, int bytes)
{
    uint32_t n = 0;

    while (bytes-- > 0)
        n = n << 8 | p[bytes];
    return n;
}

/* One of the ZIP's files (stored or deflated), its sum checked. */
static bool Extract(FILE *zip, const uint8_t entry[46], FILE *out)
{
    static uint8_t in[64 * 1024], data[64 * 1024];
    uint32_t method = Le(entry + 10, 2), crc = Le(entry + 16, 4), packed = Le(entry + 20, 4), size = Le(entry + 24, 4);
    uint32_t sum = (uint32_t)crc32(0, NULL, 0), written = 0;
    uint8_t local[30];
    z_stream z = {0};
    int result = Z_OK;

    if ((method != 0 && method != 8) || fseek(zip, (long)Le(entry + 42, 4), SEEK_SET) != 0
        || fread(local, 1, 30, zip) != 30 || Le(local, 4) != 0x04034b50
        || fseek(zip, (long)(Le(local + 26, 2) + Le(local + 28, 2)), SEEK_CUR) != 0
        || (method == 8 && inflateInit2(&z, -MAX_WBITS) != Z_OK))
        return false;
    while (packed > 0 && result == Z_OK)
    {
        size_t n = fread(in, 1, packed < sizeof(in) ? packed : sizeof(in), zip);

        if (n == 0)
            break;
        packed -= (uint32_t)n;
        z.next_in = in, z.avail_in = (uInt)n;
        do
        {
            size_t got = n;
            const uint8_t *from = in;

            if (method == 8)
            {
                z.next_out = data, z.avail_out = sizeof(data);
                result = inflate(&z, Z_NO_FLUSH);
                got = sizeof(data) - z.avail_out, from = data;
                if (result == Z_BUF_ERROR) /* (it only wants more) */
                    result = Z_OK;
            }
            sum = (uint32_t)crc32(sum, from, (uInt)got);
            written += (uint32_t)got;
            if (fwrite(from, 1, got, out) != got)
                result = Z_ERRNO;
        } while (method == 8 && result == Z_OK && z.avail_out == 0);
    }
    if (method == 8)
        inflateEnd(&z);
    return packed == 0 && result == (method == 8 ? Z_STREAM_END : Z_OK) && written == size && sum == crc;
}

static bool SameFiles(const char *a, const char *b)
{
    static char x[32 * 1024], y[32 * 1024];
    FILE *f = fopen(a, "rb"), *g = fopen(b, "rb");
    bool same = f != NULL && g != NULL;
    size_t n = 1;

    while (same && n > 0)
    {
        n = fread(x, 1, sizeof(x), f);
        same = fread(y, 1, sizeof(y), g) == n && memcmp(x, y, n) == 0;
    }
    if (f != NULL)
        fclose(f);
    if (g != NULL)
        fclose(g);
    return same;
}

/* The ZIP's one folder of files into update-new. */
static bool Unpack(NxFetch *f, FILE *zip)
{
    uint8_t end[22], entry[46];
    uint32_t count, at;
    bool program = false;

    /* (Ours has no comment: its end is where it should be.) */
    if (fseek(zip, -22, SEEK_END) != 0 || fread(end, 1, 22, zip) != 22 || Le(end, 4) != 0x06054b50)
        return false;
    count = Le(end + 10, 2), at = Le(end + 16, 4);
    if (count == 0 || count > FILES)
        return false;
    for (uint32_t i = 0; i < count; i++)
    {
        char name[NAME * 2], path[ROOM], there[ROOM];
        const char *file;
        uint32_t length;
        FILE *out;
        bool good;

        if (NxFetch_Stopped(f) || fseek(zip, (long)at, SEEK_SET) != 0 || fread(entry, 1, 46, zip) != 46
            || Le(entry, 4) != 0x02014b50 || (length = Le(entry + 28, 2)) >= sizeof(name)
            || fread(name, 1, length, zip) != length)
            return false;
        name[length] = 0;
        at += 46 + length + Le(entry + 30, 2) + Le(entry + 32, 2);
        file = strchr(name, '/');
        if (file == NULL || *++file == 0 || strlen(file) != strspn(file, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"
                                                                          "0123456789._-")
            || file[0] == '.' || strlen(file) >= NAME)
            return false;
        /* The program under the name it has here. */
        if (strcmp(file, EXE) == 0)
            program = true, file = sProgram + strlen(sFolder);
        out = fopen(In(path, "update-new\\", file), "wb");
        if (out == NULL)
        {
            SDL_AtomicSet(&f->error, NX_GET_DISK);
            return false;
        }
        good = Extract(zip, entry, out);
        if (ferror(out))
            SDL_AtomicSet(&f->error, NX_GET_DISK);
        if (!CloseWell(out))
            SDL_AtomicSet(&f->error, NX_GET_DISK), good = false;
        if (!good)
            return false;
        /* What does not change stays where it is. */
        if (SameFiles(path, In(there, "", file)))
            remove(path);
    }
    return program;
}

bool NxInstall_Stage(NxFetch *f)
{
    char path[ROOM];
    FILE *zip;
    bool good;

    Tidy();
    zip = fopen(f->path, "rb");
    good = zip != NULL && mkdir(In(path, "", "update-new"), 0777) == 0;
    if (!good)
        SDL_AtomicSet(&f->error, NX_GET_DISK);
    good = good && Unpack(f, zip);
    if (zip != NULL)
        fclose(zip);
    if (good)
        remove(f->path);
    else
    {
        Empty("update-new");
        if (!NxFetch_Stopped(f) && SDL_AtomicGet(&f->error) == NX_GET_NO_ERROR)
        {
            /* Its sum was right, so it is as it was made. */
            NxLog_Write(NX_LOG_ERROR, "update: the ZIP is not as it should be");
            SDL_AtomicSet(&f->error, NX_GET_WRONG);
        }
    }
    return good;
}

/* A file of the game's folder itself: the state is a text that anything may
 * have written, and a name with a way out of the folder moves nothing. The
 * program's own name is taken as it is, whatever the player called it. */
static bool OwnFile(const char *name)
{
    if (strcmp(name, sProgram + strlen(sFolder)) == 0)
        return name[0] != 0;
    return name[0] != 0 && name[0] != '.' && strpbrk(name, "/\\:") == NULL;
}

/* The names in the state, put back. It can be done again from wherever it was
 * left: only what update-old has goes back, and what is in its place is moved
 * out, not removed or written over (a library in use can only be moved). */
static bool PutBack(void)
{
    FILE *f = fopen(sState, "r");
    char name[NAME + 4], here[ROOM], old[ROOM], new[ROOM];
    bool all = true;

    if (f == NULL)
        return false;
    if (fgets(here, sizeof(here), f) == NULL)
        here[0] = 0;
    while (fgets(name, sizeof(name), f) != NULL)
    {
        const char *file = name + 1;
        bool added = name[0] == '+';

        name[strcspn(name, "\r\n")] = 0;
        if ((!added && name[0] != '=') || !OwnFile(file))
            continue;
        In(here, "", file), In(old, "update-old\\", file), In(new, "update-new\\", file);
        if (added ? Exists(new) : !Exists(old))
            continue;
        if (Exists(here))
        {
            remove(new);
            if (!Move(here, new))
            {
                all = false;
                continue;
            }
        }
        if (!added)
            all = Move(old, here) && all;
    }
    fclose(f);
    return all;
}

static bool Replace(int from, int to)
{
    static char names[FILES * (NAME + 2) + 1];
    char path[ROOM], here[ROOM], old[ROOM];
    const char *exe = sProgram + strlen(sFolder);
    DIR *dir;
    struct dirent *entry;
    size_t n = 0;
    bool program = false;

    Empty("update-old");
    names[0] = 0;
    /* The libraries after the rest and the program last: until then it is the
     * old one that starts, and that one knows how to put the others back.
     * (Between a library's or the program's two renames there is none: it
     * cannot be helped, Windows does not replace what is running at once.) */
    for (int libraries = 0; libraries < 2; libraries++)
    {
        dir = opendir(In(path, "", "update-new"));
        if (dir == NULL)
            return false;
        while ((entry = readdir(dir)) != NULL)
        {
            size_t length = strlen(entry->d_name);

            if (strcmp(entry->d_name, exe) == 0)
                program = true;
            else if (entry->d_name[0] != '.' && n + length + NAME + 4 < sizeof(names)
                     && (length > 4 && strcasecmp(entry->d_name + length - 4, ".dll") == 0) == (libraries == 1))
                n += (size_t)snprintf(names + n, sizeof(names) - n, "%c%s\n",
                                      Exists(In(here, "", entry->d_name)) ? '=' : '+', entry->d_name);
        }
        closedir(dir);
    }
    if (program)
        snprintf(names + n, sizeof(names) - n, "=%s\n", exe);
    if (!program || mkdir(In(path, "", "update-old"), 0777) != 0 || !WriteState("installing", from, to, names))
        return false;
    for (char *name = strtok(names, "\n"); name != NULL; name = strtok(NULL, "\n"))
    {
        name++;
        In(here, "", name), In(old, "update-old\\", name), In(path, "update-new\\", name);
        if ((Exists(here) && !Move(here, old)) || !Move(path, here))
        {
            NxLog_Write(NX_LOG_ERROR, "update: %s cannot be replaced (Windows %lu)", name, (unsigned long)GetLastError());
            sHalf = !PutBack();
            return false;
        }
    }
    return true;
}

#endif

/* ── What they have in common ─────────────────────────────────────────── */

NxInstallFound NxInstall_Start(int argc, char **argv, int code)
{
    char phase[16];
    int from, to;

    FindProgram(argc, argv);
    if (sProgram[0] == 0)
        return NX_INSTALL_NOTHING;
    Names();
    if (!Exists(sState))
    {
        Tidy();
        return NX_INSTALL_NOTHING;
    }
    if (ReadState(phase, &from, &to))
    {
        if (strcmp(phase, "installing") == 0 && code == to)
            return NX_INSTALL_NEW;
        if (code == from)
        {
            NxLog_Write(NX_LOG_INFO, "update: version code %d did not take (%s); this one is back", to, phase);
#ifdef _WIN32
            if (strcmp(phase, "installing") == 0 && !PutBack())
            {
                NxLog_Write(NX_LOG_ERROR, "update: some files could not be put back");
                return NX_INSTALL_FAILED; /* (the state stays: again at the next start) */
            }
#endif
            remove(sState);
            Tidy();
            return NX_INSTALL_FAILED;
        }
    }
    /* A state that cannot be read, or another version put here by hand. */
    remove(sState);
    Tidy();
    return NX_INSTALL_NOTHING;
}

bool NxInstall_Able(void)
{
    /* (With a state still there, the old files may be the only ones.) */
    return sProgram[0] != 0 && !Exists(sState) && Writable();
}

bool NxInstall_Swap(int from, int to)
{
    sSwapped = Replace(from, to);
    if (!sSwapped && !sHalf)
        WriteState("failed", from, to, ""); /* for the old version, started again, to say */
    NxLog_Write(sSwapped ? NX_LOG_INFO : NX_LOG_ERROR, "update: version code %d %s", to,
                sSwapped ? "is in its place" : "could not be put in its place");
    return sSwapped;
}

bool NxInstall_Confirm(void)
{
    if (Exists(sState))
        NxLog_Write(NX_LOG_INFO, "update: this version runs; the one before is taken away");
    remove(sState);
    return Tidy();
}

/* ── Starting it ──────────────────────────────────────────────────────── */

#ifdef __SWITCH__

void NxInstall_Launch(void)
{
    char argument[ROOM + 2];

    /* The loader starts it when this one ends. Nothing can watch it: the old
     * one is in the homebrew menu until it runs. */
    snprintf(argument, sizeof(argument), "\"%s\"", sProgram);
    envSetNextLoad(sProgram, argument);
}

#else

/* The new version ended badly: the old one again, told why. */
static bool GoBack(void)
{
    char phase[16];
    int from, to;

    if (!ReadState(phase, &from, &to) || !PutBack())
        return false;
    fprintf(stderr, "update: version code %d did not start; version code %d is put back\n", to, from);
    WriteState("failed", from, to, "");
    return true;
}

#ifdef _WIN32

static HANDLE Spawn(void)
{
    static wchar_t program[1024], line[8192];
    STARTUPINFOW start = {.cb = sizeof(start)};
    PROCESS_INFORMATION process;

    MultiByteToWideChar(CP_UTF8, 0, sProgram, -1, program, 1024);
    wcsncpy(line, GetCommandLineW(), sizeof(line) / sizeof(line[0]) - 1);
    if (!CreateProcessW(program, line, NULL, NULL, FALSE, 0, NULL, NULL, &start, &process))
        return NULL;
    CloseHandle(process.hThread);
    return process.hProcess;
}

void NxInstall_Launch(void)
{
    HANDLE game = Spawn();
    DWORD status = 1;

    if (!sSwapped)
        return;
    while (game != NULL && Exists(sState))
        if (WaitForSingleObject(game, 100) == WAIT_OBJECT_0)
        {
            GetExitCodeProcess(game, &status);
            CloseHandle(game);
            game = NULL;
        }
    /* (Closed well by the player before it was seen to run: it does.) */
    if (game == NULL && status != 0 && Exists(sState) && GoBack())
        Spawn();
}

#else

#include <spawn.h>
#include <sys/wait.h>

extern char **environ;

void NxInstall_Launch(void)
{
    posix_spawn_file_actions_t files;
    pid_t game;
    int status = 0;
    bool started, ended = false;

    if (!sSwapped)
    {
        execv(sProgram, sArgv);
        return;
    }
    posix_spawn_file_actions_init(&files);
    posix_spawn_file_actions_addclosefrom_np(&files, 3);
    started = posix_spawn(&game, sProgram, &files, NULL, sArgv, environ) == 0;
    while (started && !ended && Exists(sState))
    {
        ended = waitpid(game, &status, WNOHANG) == game;
        usleep(100 * 1000);
    }
    /* (Closed well by the player before it was seen to run: it does.) */
    if ((!started || (ended && status != 0)) && Exists(sState) && GoBack())
        execv(sProgram, sArgv);
}

#endif
#endif

#elif !defined(NX_MACOS) /* repository build, Android, iOS; macOS uses nx_update_install_macos.m */

NxInstallFound NxInstall_Start(int argc, char **argv, int code)
{
    (void)argc, (void)argv, (void)code;
    return NX_INSTALL_NOTHING;
}

bool NxInstall_Able(void)
{
    return false;
}

bool NxInstall_Stage(NxFetch *f)
{
    (void)f;
    return false;
}

bool NxInstall_Swap(int from, int to)
{
    (void)from, (void)to;
    return false;
}

void NxInstall_Launch(void)
{
}

bool NxInstall_Confirm(void)
{
    return true;
}

#endif
