/*
 * Choosing the ROM in the system's own way (nx_platform.h's PickFile, fe_rom.c):
 *   Linux    the desktop's file dialog through the XDG portal (D-Bus, libdbus
 *            opened at run time: nothing more to link or carry), else zenity,
 *            else kdialog; with none, the game's own list
 *   Windows  the system's open dialog (GetOpenFileNameW: the modern one on
 *            Vista and later, as no hook is asked for)
 *   Switch   the SD card searched for the files, the likely folders first and
 *            for a few seconds at most; what is found is offered in the
 *            game's list (PickFound), else the list of folders
 *   Android  the system's list (android_port, FilePick.java)
 *   macOS    the system's open panel (macos_port, nx_macos.m: NSOpenPanel), a
 *            sheet of the window
 * Each but macOS's runs on a thread of its own while the game goes on drawing
 * (AppKit's panel is the main thread's, and stops nothing); the file goes to
 * the same import as one chosen in the game's list.
 *
 * PINBALL_PICKER (PC): list (the game's own), portal, zenity or kdialog (only
 * that one), auto (the default); on macOS, list or else the panel. Runs
 * without a window or driven by an input script take the list unless it is
 * set: a dialog would wait for no one.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <SDL.h>

#include "fe_text.h"
#include "nx_platform.h"
#ifdef NX_PHONE
#include "nx_android.h"
#endif
#ifdef NX_MACOS
#include "nx_macos.h"
#endif

#if defined(_WIN32)
#include <SDL_syswm.h>
#include <windows.h>
#include <commdlg.h>
#include <objbase.h>
#elif defined(__SWITCH__)
#include <dirent.h>
#include <sys/stat.h>
#elif !defined(NX_PHONE) && !defined(NX_MACOS)
#include <ctype.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <SDL_syswm.h>
extern char **environ;
#endif

/* The file asked for is the Game Boy tables' ROM, not the game's. */
static bool sGameBoy;

void NxPlatform_PickKind(bool gameBoy)
{
    sGameBoy = gameBoy;
}

#if !defined(NX_PHONE)

#if !defined(__SWITCH__) && !defined(NX_MACOS) /* (no types in macOS's) */
static const char *FilterName(void)
{
    return FeText(sGameBoy ? TX_GAMEBOY_FILTER : TX_PICK_FILTER_GBA);
}
#endif

enum
{
    IDLE,
    WINDOW,   /* a dialog is open */
    SEARCH,   /* the SD card is being searched */
    CHOSEN,   /* sPath */
    NOTHING,  /* closed without a file */
    NO_SYSTEM /* there is no dialog, or the search ended: the game's list */
};

static SDL_atomic_t sState, sCancel;
static SDL_Thread *sThread;
static bool sAgain; /* wanted again after a cancel the thread has acted on: a new one when it ends */
static char sFolderAgain[1024];
static char sPath[1024];
#ifndef __SWITCH__
static char sFolder[1024]; /* where the dialog begins */
#endif

/* ── Linux ────────────────────────────────────────────────────────────── */

#if !defined(_WIN32) && !defined(__SWITCH__) && !defined(NX_MACOS)

/* The window the dialog belongs to, as the portal names it ("": none known;
 * a Wayland window would need to be exported first). */
static char sParent[64];
static pid_t sChild; /* zenity's or kdialog's, while it is open */
static SDL_mutex *sChildLock;

/* libdbus, as much as is used. Its structures are only filled by it: room
 * enough for them is all that is needed here. */
typedef struct
{
    const char *name, *message;
    void *rest[4];
} DBusError;
typedef struct
{
    void *opaque[16];
} DBusIter;
typedef struct DBusConnection DBusConnection;
typedef struct DBusMessage DBusMessage;

static struct
{
    void (*error_init)(DBusError *);
    void (*error_free)(DBusError *);
    DBusConnection *(*bus_get_private)(int, DBusError *);
    void (*set_exit_on_disconnect)(DBusConnection *, uint32_t);
    void (*close)(DBusConnection *);
    void (*unref)(DBusConnection *);
    void (*add_match)(DBusConnection *, const char *, DBusError *);
    DBusMessage *(*new_method_call)(const char *, const char *, const char *, const char *);
    void (*message_unref)(DBusMessage *);
    DBusMessage *(*send_with_reply_and_block)(DBusConnection *, DBusMessage *, int, DBusError *);
    uint32_t (*send)(DBusConnection *, DBusMessage *, uint32_t *);
    void (*flush)(DBusConnection *);
    uint32_t (*read_write)(DBusConnection *, int);
    DBusMessage *(*pop_message)(DBusConnection *);
    uint32_t (*is_signal)(DBusMessage *, const char *, const char *);
    const char *(*get_path)(DBusMessage *);
    void (*iter_init_append)(DBusMessage *, DBusIter *);
    uint32_t (*append_basic)(DBusIter *, int, const void *);
    uint32_t (*open_container)(DBusIter *, int, const char *, DBusIter *);
    uint32_t (*close_container)(DBusIter *, DBusIter *);
    uint32_t (*iter_init)(DBusMessage *, DBusIter *);
    int (*arg_type)(DBusIter *);
    void (*get_basic)(DBusIter *, void *);
    uint32_t (*next)(DBusIter *);
    void (*recurse)(DBusIter *, DBusIter *);
} D;

static bool LoadDBus(void)
{
    static int loaded; /* 1 yes, -1 no */
    void *lib;
    struct
    {
        void **to;
        const char *name;
    } const all[] = {
        {(void **)&D.error_init, "dbus_error_init"},
        {(void **)&D.error_free, "dbus_error_free"},
        {(void **)&D.bus_get_private, "dbus_bus_get_private"},
        {(void **)&D.set_exit_on_disconnect, "dbus_connection_set_exit_on_disconnect"},
        {(void **)&D.close, "dbus_connection_close"},
        {(void **)&D.unref, "dbus_connection_unref"},
        {(void **)&D.add_match, "dbus_bus_add_match"},
        {(void **)&D.new_method_call, "dbus_message_new_method_call"},
        {(void **)&D.message_unref, "dbus_message_unref"},
        {(void **)&D.send_with_reply_and_block, "dbus_connection_send_with_reply_and_block"},
        {(void **)&D.send, "dbus_connection_send"},
        {(void **)&D.flush, "dbus_connection_flush"},
        {(void **)&D.read_write, "dbus_connection_read_write"},
        {(void **)&D.pop_message, "dbus_connection_pop_message"},
        {(void **)&D.is_signal, "dbus_message_is_signal"},
        {(void **)&D.get_path, "dbus_message_get_path"},
        {(void **)&D.iter_init_append, "dbus_message_iter_init_append"},
        {(void **)&D.append_basic, "dbus_message_iter_append_basic"},
        {(void **)&D.open_container, "dbus_message_iter_open_container"},
        {(void **)&D.close_container, "dbus_message_iter_close_container"},
        {(void **)&D.iter_init, "dbus_message_iter_init"},
        {(void **)&D.arg_type, "dbus_message_iter_get_arg_type"},
        {(void **)&D.get_basic, "dbus_message_iter_get_basic"},
        {(void **)&D.next, "dbus_message_iter_next"},
        {(void **)&D.recurse, "dbus_message_iter_recurse"},
    };

    if (loaded != 0)
        return loaded > 0;
    loaded = -1;
    lib = dlopen("libdbus-1.so.3", RTLD_NOW | RTLD_LOCAL);
    if (lib == NULL)
        return false;
    for (size_t i = 0; i < sizeof(all) / sizeof(all[0]); i++)
        if ((*all[i].to = dlsym(lib, all[i].name)) == NULL)
            return false;
    loaded = 1;
    return true;
}

enum
{
    T_STRING = 's',
    T_PATH = 'o',
    T_BOOL = 'b',
    T_UINT = 'u',
    T_BYTE = 'y',
    T_ARRAY = 'a',
    T_VARIANT = 'v',
    T_STRUCT = 'r',
    T_ENTRY = 'e',
    BUS_SESSION = 0,
};

static void AppendString(DBusIter *to, const char *s)
{
    D.append_basic(to, T_STRING, &s);
}

/* One entry of an a{sv}: its key, and its variant opened in value. */
static void OpenEntry(DBusIter *dict, DBusIter *entry, DBusIter *value, const char *key, const char *type)
{
    D.open_container(dict, T_ENTRY, NULL, entry);
    AppendString(entry, key);
    D.open_container(entry, T_VARIANT, type, value);
}

static void CloseEntry(DBusIter *dict, DBusIter *entry, DBusIter *value)
{
    D.close_container(entry, value);
    D.close_container(dict, entry);
}

/* One filter of a(sa(us)): its name and its patterns (0: a glob). */
static void AppendFilter(DBusIter *filters, const char *name, const char *const *patterns, int count)
{
    DBusIter filter, list, item;
    uint32_t glob = 0;

    D.open_container(filters, T_STRUCT, NULL, &filter);
    AppendString(&filter, name);
    D.open_container(&filter, T_ARRAY, "(us)", &list);
    for (int i = 0; i < count; i++)
    {
        D.open_container(&list, T_STRUCT, NULL, &item);
        D.append_basic(&item, T_UINT, &glob);
        AppendString(&item, patterns[i]);
        D.close_container(&list, &item);
    }
    D.close_container(&filter, &list);
    D.close_container(filters, &filter);
}

/* A file:// address as a path; false: not a local file. */
static bool FromUri(const char *uri, char *out, size_t size)
{
    size_t n = 0;

    if (strncmp(uri, "file://", 7) != 0)
        return false;
    uri += 7;
    if (strncmp(uri, "localhost/", 10) == 0)
        uri += 9;
    for (; *uri != 0 && n + 1 < size; uri++)
    {
        unsigned hex;

        if (uri[0] == '%' && isxdigit((unsigned char)uri[1]) && isxdigit((unsigned char)uri[2]) &&
            sscanf(uri + 1, "%2x", &hex) == 1)
        {
            if (hex == 0)
                return false;
            out[n++] = (char)hex, uri += 2;
        }
        else
            out[n++] = *uri;
    }
    out[n] = 0;
    return n > 0 && out[0] == '/';
}

/* The file of the portal's answer: its "uris" (as), the first. */
static int ReadResponse(DBusMessage *message)
{
    DBusIter args, results, entry, value, uris;
    uint32_t response = 2;
    const char *key, *uri;

    if (!D.iter_init(message, &args) || D.arg_type(&args) != T_UINT)
        return NO_SYSTEM;
    D.get_basic(&args, &response);
    if (response == 1)
        return NOTHING;
    if (response != 0 || !D.next(&args) || D.arg_type(&args) != T_ARRAY)
        return NO_SYSTEM; /* (2: it ended in another way, as without a dialog to show) */
    for (D.recurse(&args, &results); D.arg_type(&results) == T_ENTRY; D.next(&results))
    {
        D.recurse(&results, &entry);
        D.get_basic(&entry, &key);
        if (strcmp(key, "uris") != 0 || !D.next(&entry) || D.arg_type(&entry) != T_VARIANT)
            continue;
        D.recurse(&entry, &value);
        if (D.arg_type(&value) != T_ARRAY)
            continue;
        D.recurse(&value, &uris);
        if (D.arg_type(&uris) != T_STRING)
            continue;
        D.get_basic(&uris, &uri);
        if (FromUri(uri, sPath, sizeof(sPath)))
            return CHOSEN;
        NxLog_Write(NX_LOG_ERROR, "pick: the portal gave no local file (%.200s)", uri);
        return NOTHING;
    }
    return NOTHING;
}

/* The desktop's own dialog: org.freedesktop.portal.FileChooser.OpenFile, and
 * the Response its Request sends when it closes. */
static int Portal(void)
{
    DBusError error;
    DBusConnection *bus;
    DBusMessage *call, *reply;
    DBusIter args, options, entry, value, filters, bytes;
    char token[32], handle[256] = "";
    const char *gba[] = {"*.gba", "*.GBA", "*.zip", "*.ZIP"},
               *gbc[] = {"*.gbc", "*.GBC", "*.gb", "*.GB", "*.zip", "*.ZIP"}, *any[] = {"*"};
    uint32_t yes = 1;
    int result = NO_SYSTEM;

    if (!LoadDBus())
    {
        NxLog_Write(NX_LOG_INFO, "pick: no libdbus");
        return NO_SYSTEM;
    }
    D.error_init(&error);
    bus = D.bus_get_private(BUS_SESSION, &error);
    if (bus == NULL)
    {
        NxLog_Write(NX_LOG_INFO, "pick: no session bus (%s)", error.message != NULL ? error.message : "?");
        D.error_free(&error);
        return NO_SYSTEM;
    }
    D.set_exit_on_disconnect(bus, 0);
    /* Every Request's answer, before asking: it is told from others by its path. */
    D.add_match(bus, "type='signal',interface='org.freedesktop.portal.Request',member='Response'", &error);
    D.error_free(&error);
    D.error_init(&error);

    call = D.new_method_call("org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop",
                             "org.freedesktop.portal.FileChooser", "OpenFile");
    snprintf(token, sizeof(token), "pinball%u", (unsigned)SDL_GetTicks());
    D.iter_init_append(call, &args);
    AppendString(&args, sParent);
    AppendString(&args, FeText(TX_ROM_LIST));
    D.open_container(&args, T_ARRAY, "{sv}", &options);
    OpenEntry(&options, &entry, &value, "handle_token", "s");
    AppendString(&value, token);
    CloseEntry(&options, &entry, &value);
    OpenEntry(&options, &entry, &value, "modal", "b");
    D.append_basic(&value, T_BOOL, &yes);
    CloseEntry(&options, &entry, &value);
    OpenEntry(&options, &entry, &value, "filters", "a(sa(us))");
    D.open_container(&value, T_ARRAY, "(sa(us))", &filters);
    AppendFilter(&filters, FilterName(), sGameBoy ? gbc : gba, sGameBoy ? 6 : 4);
    AppendFilter(&filters, FeText(TX_PICK_FILTER_ALL), any, 1);
    D.close_container(&value, &filters);
    CloseEntry(&options, &entry, &value);
    if (sFolder[0] == '/')
    {
        /* (A byte string with its 0: portals of version 3 and later.) */
        OpenEntry(&options, &entry, &value, "current_folder", "ay");
        D.open_container(&value, T_ARRAY, "y", &bytes);
        for (const char *c = sFolder;; c++)
        {
            D.append_basic(&bytes, T_BYTE, c);
            if (*c == 0)
                break;
        }
        D.close_container(&value, &bytes);
        CloseEntry(&options, &entry, &value);
    }
    D.close_container(&args, &options);

    reply = D.send_with_reply_and_block(bus, call, 10000, &error);
    D.message_unref(call);
    if (reply == NULL)
        NxLog_Write(NX_LOG_INFO, "pick: no portal (%s)", error.message != NULL ? error.message : "?");
    else
    {
        const char *path;

        if (D.iter_init(reply, &args) && D.arg_type(&args) == T_PATH)
        {
            D.get_basic(&args, &path);
            snprintf(handle, sizeof(handle), "%s", path);
        }
        D.message_unref(reply);
    }
    D.error_free(&error);
    if (handle[0] != 0)
    {
        bool closed = false;

        NxLog_Write(NX_LOG_INFO, "pick: the portal's dialog is open");
        result = -1;
        while (result < 0 && D.read_write(bus, 100))
        {
            DBusMessage *message;

            while (result < 0 && (message = D.pop_message(bus)) != NULL)
            {
                const char *from = D.get_path(message);

                if (D.is_signal(message, "org.freedesktop.portal.Request", "Response") && from != NULL &&
                    strcmp(from, handle) == 0)
                    result = ReadResponse(message);
                D.message_unref(message);
            }
            if (result < 0 && SDL_AtomicGet(&sCancel) != 0 && !closed)
            {
                /* No longer wanted: the dialog is closed (its answer, if any, is not). */
                DBusMessage *close = D.new_method_call("org.freedesktop.portal.Desktop", handle,
                                                       "org.freedesktop.portal.Request", "Close");

                D.send(bus, close, NULL);
                D.flush(bus);
                D.message_unref(close);
                closed = true;
                result = NOTHING;
            }
        }
        if (result < 0)
            result = NO_SYSTEM; /* (the bus went away) */
    }
    D.close(bus);
    D.unref(bus);
    return result;
}

/* program on the PATH, or NULL. */
static const char *Find(const char *program, char *out, size_t size)
{
    const char *path = getenv("PATH");

    while (path != NULL && *path != 0)
    {
        const char *end = strchr(path, ':');
        size_t n = end != NULL ? (size_t)(end - path) : strlen(path);

        if (n > 0 && (size_t)snprintf(out, size, "%.*s/%s", (int)n, path, program) < size && access(out, X_OK) == 0)
            return out;
        path = end != NULL ? end + 1 : NULL;
    }
    return NULL;
}

/* zenity or kdialog: the path it writes, when it ends with 0 (1: closed). */
static int Run(const char *program, char *const argv[])
{
    char where[1024], got[sizeof(sPath)];
    int out[2], status = 0;
    size_t n = 0;
    ssize_t read_now;
    pid_t pid = 0;

    if (Find(program, where, sizeof(where)) == NULL || pipe(out) != 0)
        return NO_SYSTEM;
    /* (Nor do the game's other files go to the child: its own end, dup2'd, does.) */
    fcntl(out[0], F_SETFD, FD_CLOEXEC);
    fcntl(out[1], F_SETFD, FD_CLOEXEC);
    SDL_LockMutex(sChildLock);
    if (SDL_AtomicGet(&sCancel) == 0 && (pid = fork()) == 0)
    {
        /* (Only what is safe between fork and exec.) SDL's threads block the
         * signals that end a program, and the child would keep that: it
         * could not be closed. It ends with this thread, if the game does. */
        const int ignored[] = {SIGPIPE, SIGINT, SIGQUIT, SIGTERM, SIGHUP};
        struct sigaction plain;
        sigset_t none;

        memset(&plain, 0, sizeof(plain));
        plain.sa_handler = SIG_DFL;
        for (size_t i = 0; i < sizeof(ignored) / sizeof(*ignored); i++)
            sigaction(ignored[i], &plain, NULL);
        sigemptyset(&none);
        sigprocmask(SIG_SETMASK, &none, NULL);
        prctl(PR_SET_PDEATHSIG, SIGTERM);
        dup2(out[1], 1);
        close(out[0]), close(out[1]);
        execve(where, argv, environ);
        _exit(127);
    }
    if (pid < 0)
        pid = 0;
    sChild = pid;
    SDL_UnlockMutex(sChildLock);
    close(out[1]);
    if (pid == 0)
    {
        close(out[0]);
        return SDL_AtomicGet(&sCancel) != 0 ? NOTHING : NO_SYSTEM;
    }
    NxLog_Write(NX_LOG_INFO, "pick: %s is open", program);
    while ((read_now = read(out[0], got + n, sizeof(got) - 1 - n)) > 0 || (read_now < 0 && errno == EINTR))
        n += read_now > 0 ? (size_t)read_now : 0;
    close(out[0]);
    {
        /* Its number is no longer killed once it is not its own: forgotten
         * before it is let go. */
        siginfo_t ended;

        while (waitid(P_PID, (id_t)pid, &ended, WEXITED | WNOWAIT) < 0 && errno == EINTR)
        {
        }
    }
    SDL_LockMutex(sChildLock);
    sChild = 0;
    SDL_UnlockMutex(sChildLock);
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR)
    {
    }
    got[n] = 0;
    while (n > 0 && (got[n - 1] == '\n' || got[n - 1] == '\r'))
        got[--n] = 0;
    if (SDL_AtomicGet(&sCancel) != 0)
        return NOTHING;
    if (!WIFEXITED(status))
        return NO_SYSTEM;
    if (WEXITSTATUS(status) == 1)
        return NOTHING;
    if (WEXITSTATUS(status) != 0 || got[0] != '/')
    {
        NxLog_Write(NX_LOG_INFO, "pick: %s ended with %d", program, WEXITSTATUS(status));
        return NO_SYSTEM;
    }
    snprintf(sPath, sizeof(sPath), "%s", got);
    return CHOSEN;
}

static int Zenity(void)
{
    char title[300], gba[200], any[200], folder[1100];
    char *argv[] = {"zenity", "--file-selection", title, gba, any, folder, NULL};

    snprintf(title, sizeof(title), "--title=%s", FeText(TX_ROM_LIST));
    snprintf(gba, sizeof(gba), "--file-filter=%s | %s", FilterName(),
             sGameBoy ? "*.gbc *.GBC *.gb *.GB *.zip *.ZIP" : "*.gba *.GBA *.zip *.ZIP");
    snprintf(any, sizeof(any), "--file-filter=%s | *", FeText(TX_PICK_FILTER_ALL));
    snprintf(folder, sizeof(folder), "--filename=%s/", sFolder);
    if (sFolder[0] != '/')
        argv[5] = NULL;
    return Run("zenity", argv);
}

static int Kdialog(void)
{
    char filter[200], folder[1100];
    char *argv[] = {"kdialog", "--title", (char *)FeText(TX_ROM_LIST), "--getopenfilename", folder, filter, NULL};

    snprintf(filter, sizeof(filter), "%s|%s",
             sGameBoy ? "*.gbc *.GBC *.gb *.GB *.zip *.ZIP" : "*.gba *.GBA *.zip *.ZIP", FilterName());
    snprintf(folder, sizeof(folder), "%s", sFolder[0] == '/' ? sFolder : ".");
    return Run("kdialog", argv);
}

static int Pick(void *unused)
{
    const char *only = getenv("PINBALL_PICKER");
    int result = NO_SYSTEM;

    (void)unused;
    if (only == NULL || strcmp(only, "auto") == 0)
        only = "";
    if (only[0] == 0 || strcmp(only, "portal") == 0)
        result = Portal();
    if (result == NO_SYSTEM && (only[0] == 0 || strcmp(only, "zenity") == 0))
        result = Zenity();
    if (result == NO_SYSTEM && (only[0] == 0 || strcmp(only, "kdialog") == 0))
        result = Kdialog();
    if (result == NO_SYSTEM)
        NxLog_Write(NX_LOG_INFO, "pick: no dialog of the system, the game's list");
    SDL_AtomicSet(&sState, result);
    return 0;
}

static bool StartPick(const char *folder)
{
    SDL_SysWMinfo info;
    struct SDL_Window *window = NxPlatform_SdlWindow();

    snprintf(sFolder, sizeof(sFolder), "%s", folder != NULL ? folder : "");
    sParent[0] = 0;
    SDL_VERSION(&info.version);
    if (window != NULL && SDL_GetWindowWMInfo(window, &info) && info.subsystem == SDL_SYSWM_X11)
        snprintf(sParent, sizeof(sParent), "x11:%lx", (unsigned long)info.info.x11.window);
    if (sChildLock == NULL && (sChildLock = SDL_CreateMutex()) == NULL)
        return false;
    SDL_AtomicSet(&sState, WINDOW);
    return (sThread = SDL_CreateThread(Pick, "pick", NULL)) != NULL;
}

static void StopPick(void)
{
    SDL_LockMutex(sChildLock);
    if (sChild > 0)
        kill(sChild, SIGTERM);
    SDL_UnlockMutex(sChildLock);
}

/* ── macOS ────────────────────────────────────────────────────────────── */

#elif defined(NX_MACOS)

/* The panel closed (on the main thread, as the events are read). */
static void Chosen(const char *path)
{
    if (path != NULL)
        snprintf(sPath, sizeof(sPath), "%s", path);
    SDL_AtomicSet(&sState, path != NULL ? CHOSEN : NOTHING);
}

/* No thread: sThread stays NULL. */
static bool StartPick(const char *folder)
{
    snprintf(sFolder, sizeof(sFolder), "%s", folder != NULL ? folder : "");
    SDL_AtomicSet(&sState, WINDOW);
    NxMacos_PickFile(NxPlatform_SdlWindow(), FeText(TX_ROM_LIST), FeText(TX_HINT_CHOOSE), sFolder, Chosen);
    return true;
}

static void StopPick(void)
{
    NxMacos_PickCancel();
}

/* ── Windows ──────────────────────────────────────────────────────────── */

#elif defined(_WIN32)

static HWND sOwner;

static int Pick(void *unused)
{
    /* Filters: name, pattern, ..., each ended by a 0, and one more at the end. */
    wchar_t filter[512], folder[1024], file[1024] = L"", title[256];
    size_t n = 0;
    OPENFILENAMEW dialog;
    int result = NO_SYSTEM;
    const char *const parts[] = {FilterName(), sGameBoy ? "*.gbc;*.gb;*.zip" : "*.gba;*.zip",
                                 FeText(TX_PICK_FILTER_ALL), "*.*"};

    (void)unused;
    for (int i = 0; i < 4; i++)
    {
        int got = MultiByteToWideChar(CP_UTF8, 0, parts[i], -1, filter + n, (int)(sizeof(filter) / sizeof(*filter) - n - 1));

        if (got <= 0)
            break;
        n += (size_t)got;
    }
    filter[n] = 0;
    if (MultiByteToWideChar(CP_UTF8, 0, FeText(TX_ROM_LIST), -1, title, 256) <= 0)
        title[0] = 0;
    if (MultiByteToWideChar(CP_UTF8, 0, sFolder, -1, folder, 1024) <= 0)
        folder[0] = 0;
    for (wchar_t *c = folder; *c != 0; c++)
        if (*c == L'/')
            *c = L'\\';
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    memset(&dialog, 0, sizeof(dialog));
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = sOwner;
    dialog.lpstrFilter = filter;
    dialog.nFilterIndex = 1;
    dialog.lpstrFile = file;
    dialog.nMaxFile = sizeof(file) / sizeof(*file);
    dialog.lpstrInitialDir = folder[0] != 0 ? folder : NULL;
    dialog.lpstrTitle = title[0] != 0 ? title : NULL;
    dialog.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_HIDEREADONLY;
    NxLog_Write(NX_LOG_INFO, "pick: the system's dialog is open");
    if (GetOpenFileNameW(&dialog))
    {
        if (WideCharToMultiByte(CP_UTF8, 0, file, -1, sPath, sizeof(sPath), NULL, NULL) > 0)
        {
            /* Forward slashes, as the rest of the program writes them. */
            for (char *c = sPath; *c != 0; c++)
                if (*c == '\\')
                    *c = '/';
            result = CHOSEN;
        }
    }
    else if (CommDlgExtendedError() == 0)
        result = NOTHING;
    else
        NxLog_Write(NX_LOG_ERROR, "pick: the system's dialog failed (%lu)", (unsigned long)CommDlgExtendedError());
    CoUninitialize();
    SDL_AtomicSet(&sState, result);
    return 0;
}

static bool StartPick(const char *folder)
{
    SDL_SysWMinfo info;
    struct SDL_Window *window = NxPlatform_SdlWindow();

    snprintf(sFolder, sizeof(sFolder), "%s", folder != NULL ? folder : "");
    SDL_VERSION(&info.version);
    sOwner = window != NULL && SDL_GetWindowWMInfo(window, &info) && info.subsystem == SDL_SYSWM_WINDOWS
                 ? info.info.win.window
                 : NULL;
    SDL_AtomicSet(&sState, WINDOW);
    return (sThread = SDL_CreateThread(Pick, "pick", NULL)) != NULL;
}

/* (The dialog is modal to the game's window, which takes nothing meanwhile:
 * an answer that comes after all is not taken.) */
static void StopPick(void)
{
}

/* ── The Switch ───────────────────────────────────────────────────────── */

#else

enum
{
    FOUND_MAX = 100,
    ZIPS_MAX = 40, /* of them: a folder of other machines' ROMs leaves room for the rest */
    DEPTH_MAX = 6,
    SEARCH_MS = 4000,
};

typedef struct
{
    char *path;
    uint64_t size;
    int rank; /* 0 this game, American; 1 this game; 2 another file */
} Found;

static Found sFound[FOUND_MAX];
static int sFoundCount, sZips;
static uint32_t sSearchEnd;

static void FreeFound(void)
{
    for (int i = 0; i < sFoundCount; i++)
        free(sFound[i].path);
    sFoundCount = sZips = 0;
}

static int Rank(const char *path, uint64_t size)
{
    unsigned char header[0x143];
    FILE *file;
    size_t got;

    if (size < sizeof(header) || size > 64u << 20 || (file = fopen(path, "rb")) == NULL)
        return 2;
    got = fread(header, 1, sizeof(header), file);
    fclose(file);
    /* (Its code: BPP and the region, E the American one; VPH the Game Boy's.) */
    if (got == sizeof(header) && sGameBoy)
        return memcmp(header + 0x13F, "VPH", 3) != 0 ? 2 : header[0x142] == 'E' ? 0 : 1;
    if (got != sizeof(header) || memcmp(header + 0xAC, "BPP", 3) != 0)
        return 2;
    return header[0xAF] == 'E' ? 0 : 1;
}

static bool IsZip(const char *path)
{
    const char *dot = strrchr(path, '.');

    return dot != NULL && strcasecmp(dot, ".zip") == 0;
}

static bool Wanted(const char *name)
{
    const char *dot = strrchr(name, '.');

    if (dot == NULL || dot == name)
        return false;
    if (IsZip(name))
        return sZips < ZIPS_MAX;
    return sGameBoy ? strcasecmp(dot, ".gbc") == 0 || strcasecmp(dot, ".gb") == 0 : strcasecmp(dot, ".gba") == 0;
}

static bool OutOfTime(void)
{
    return SDL_AtomicGet(&sCancel) != 0 || SDL_TICKS_PASSED(SDL_GetTicks(), sSearchEnd) || sFoundCount >= FOUND_MAX;
}

/* skip: folders of the card's root not to go into (searched already, or the
 * system's own), NULL-ended. */
static void Search(const char *folder, int depth, const char *const *skip)
{
    DIR *dir;
    struct dirent *entry;

    if (depth > DEPTH_MAX || OutOfTime() || (dir = opendir(folder)) == NULL)
        return;
    while (!OutOfTime() && (entry = readdir(dir)) != NULL)
    {
        char path[1024];
        struct stat st;
        bool skipped = false;

        if (entry->d_name[0] == '.')
            continue;
        for (int i = 0; skip != NULL && skip[i] != NULL; i++)
            skipped |= strcasecmp(entry->d_name, skip[i]) == 0;
        if (skipped || (size_t)snprintf(path, sizeof(path), "%s%s%s", folder,
                                        folder[strlen(folder) - 1] == '/' ? "" : "/", entry->d_name) >= sizeof(path))
            continue;
        /* (d_type spares a stat for each folder, where the card's driver gives it.) */
        if (entry->d_type == DT_DIR)
            Search(path, depth + 1, NULL);
        else if (Wanted(entry->d_name) && stat(path, &st) == 0 && S_ISREG(st.st_mode))
        {
            char *copy = strdup(path);

            if (copy == NULL)
                break;
            sFound[sFoundCount].path = copy;
            sFound[sFoundCount].size = (uint64_t)st.st_size;
            /* (A ZIP is not opened: many of them would use up the search's time.) */
            sFound[sFoundCount].rank = IsZip(path) ? 2 : Rank(path, (uint64_t)st.st_size);
            sZips += IsZip(path);
            sFoundCount++;
        }
        else if (entry->d_type == DT_UNKNOWN && stat(path, &st) == 0 && S_ISDIR(st.st_mode))
            Search(path, depth + 1, NULL);
    }
    closedir(dir);
}

static int ByRank(const void *a, const void *b)
{
    const Found *x = a, *y = b;
    const char *xn = strrchr(x->path, '/'), *yn = strrchr(y->path, '/');

    int byName = strcasecmp(xn != NULL ? xn + 1 : x->path, yn != NULL ? yn + 1 : y->path);

    /* (The whole path last, so that one seen twice ends up beside itself.) */
    return x->rank != y->rank ? x->rank - y->rank : byName != 0 ? byName : strcmp(x->path, y->path);
}

static int Pick(void *unused)
{
    /* Where ROMs are kept, first; then the rest of the card, but the
     * system's folders (Nintendo's is large, and of no use here). */
    static const char *const likely[] = {"roms", "gba", "gbc", "gb", "retroarch", "emulators", "mgba", "switch", NULL};
    static const char *const skip[] = {"roms",     "gba",        "gbc",        "gb",           "retroarch",
                                       "emulators", "mgba",      "switch",     "Nintendo",   "atmosphere", "bootloader",   "emuMMC",
                                       "emummc",   "config",     "sxos",       "System Volume Information", NULL};
    uint32_t start = SDL_GetTicks();
    char folder[64];

    (void)unused;
    sSearchEnd = start + SEARCH_MS;
    FreeFound();
    Search(NxPlatform_DataDir(), DEPTH_MAX, NULL); /* (its own folder: no deeper) */
    for (int i = 0; likely[i] != NULL; i++)
    {
        snprintf(folder, sizeof(folder), "sdmc:/%s", likely[i]);
        Search(folder, 1, NULL);
    }
    Search("sdmc:/", 0, skip);
    /* (The data folder is under switch/, and may have been seen twice.) */
    qsort(sFound, (size_t)sFoundCount, sizeof(Found), ByRank);
    for (int i = 1; i < sFoundCount; i++)
        if (strcmp(sFound[i].path, sFound[i - 1].path) == 0)
        {
            free(sFound[i].path);
            memmove(&sFound[i], &sFound[i + 1], (size_t)(sFoundCount - i - 1) * sizeof(Found));
            sFoundCount--, i--;
        }
    NxLog_Write(NX_LOG_INFO, "pick: %d ROMs found on the card in %u ms%s", sFoundCount,
                (unsigned)(SDL_GetTicks() - start), SDL_TICKS_PASSED(SDL_GetTicks(), sSearchEnd) ? " (time was up)" : "");
    SDL_AtomicSet(&sState, SDL_AtomicGet(&sCancel) != 0 ? NOTHING : NO_SYSTEM);
    return 0;
}

static bool StartPick(const char *folder)
{
    (void)folder;
    SDL_AtomicSet(&sState, SEARCH);
    return (sThread = SDL_CreateThreadWithStackSize(Pick, "pick", 256 * 1024, NULL)) != NULL;
}

static void StopPick(void)
{
}

#endif

/* ── What they share ──────────────────────────────────────────────────── */

static bool SystemWanted(void)
{
#ifdef __SWITCH__
    return true;
#else
    const char *only = getenv("PINBALL_PICKER");

    if (only != NULL && strcmp(only, "list") == 0)
        return false;
    return only != NULL || (!NxPlatform_Headless() && !NxPlatform_Scripted());
#endif
}

bool NxPlatform_PickFile(const char *folder)
{
    int state = SDL_AtomicGet(&sState);

    if (state == WINDOW || state == SEARCH)
    {
        /* Still open from before. Not cancelled: nothing to do. Windows' dialog
         * cannot be closed from here, and is wanted again as it is; the
         * others may have ended already (closed, killed, stopped): a new one
         * when that has. */
        if (SDL_AtomicGet(&sCancel) == 0)
            return true;
#ifdef _WIN32
        SDL_AtomicSet(&sCancel, 0);
#else
        sAgain = true;
        snprintf(sFolderAgain, sizeof(sFolderAgain), "%s", folder != NULL ? folder : "");
#endif
        return true;
    }
    if (sThread != NULL)
        SDL_WaitThread(sThread, NULL);
    sThread = NULL;
    SDL_AtomicSet(&sState, IDLE);
    SDL_AtomicSet(&sCancel, 0);
    if (!SystemWanted())
        return false;
    if (!StartPick(folder))
    {
        SDL_AtomicSet(&sState, IDLE);
        return false;
    }
    return true;
}

int NxPlatform_Picked(char *path, size_t pathSize, char *name, size_t nameSize)
{
    int state = SDL_AtomicGet(&sState);

    if (state == IDLE || state == WINDOW || state == SEARCH)
        return 0;
    if (sThread != NULL)
        SDL_WaitThread(sThread, NULL);
    sThread = NULL;
    SDL_AtomicSet(&sState, IDLE);
    if (sAgain)
    {
        char folder[sizeof(sFolderAgain)];

        sAgain = false;
        snprintf(folder, sizeof(folder), "%s", sFolderAgain);
        return NxPlatform_PickFile(folder) ? 0 : -2;
    }
    if (SDL_AtomicGet(&sCancel) != 0)
        return 0; /* (not wanted: as if it had not come) */
    if (state == NO_SYSTEM)
        return -2;
    if (state != CHOSEN)
        return -1;
    snprintf(path, pathSize, "%s", sPath);
    snprintf(name, nameSize, "%s", strrchr(sPath, '/') != NULL ? strrchr(sPath, '/') + 1 : sPath);
    return 1;
}

void NxPlatform_PickDone(const char *path)
{
    (void)path;
}

void NxPlatform_PickCancel(void)
{
    sAgain = false;
    SDL_AtomicSet(&sCancel, 1);
    StopPick();
}

NxPickShown NxPlatform_PickShown(void)
{
    int state = SDL_AtomicGet(&sState);

    return SDL_AtomicGet(&sCancel) != 0 ? NX_PICK_NONE
           : state == WINDOW            ? NX_PICK_WINDOW
           : state == SEARCH            ? NX_PICK_SEARCH
                                        : NX_PICK_NONE;
}

const char *NxPlatform_PickFound(int index, uint64_t *size)
{
#ifdef __SWITCH__
    int state = SDL_AtomicGet(&sState);

    if (state == WINDOW || state == SEARCH || index < 0 || index >= sFoundCount)
        return NULL;
    *size = sFound[index].size;
    return sFound[index].path;
#else
    (void)index, (void)size;
    return NULL;
#endif
}

unsigned NxPlatform_Drives(void)
{
#ifdef _WIN32
    return (unsigned)GetLogicalDrives();
#else
    return 0;
#endif
}

/* ── Android: the system's list (android_port) ────────────────────────── */

#else

bool NxPlatform_PickFile(const char *folder)
{
    (void)folder;
    return NxAndroid_PickFile();
}

int NxPlatform_Picked(char *path, size_t pathSize, char *name, size_t nameSize)
{
    return NxAndroid_Picked(path, pathSize, name, nameSize);
}

void NxPlatform_PickDone(const char *path)
{
    if (NxAndroid_IsPicked(path))
        remove(path);
}

void NxPlatform_PickCancel(void)
{
    NxAndroid_PickCancel();
}

NxPickShown NxPlatform_PickShown(void)
{
    return NX_PICK_NONE;
}

const char *NxPlatform_PickFound(int index, uint64_t *size)
{
    (void)index, (void)size;
    return NULL;
}

unsigned NxPlatform_Drives(void)
{
    return 0;
}

#endif
