/* The first run's step for the player's ROM: see fe_rom.h. */
#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include <SDL.h>

#include "fe_rom.h"
#include "nx_gameboy.h"
#include "nx_platform.h"
#include "nx_rom.h"
#include "nx_settings.h"

typedef enum
{
    ASK,
    PICKING, /* the system's list is open */
    LIST,
    WORKING,
    READY,
    WRONG,
    PICTURES,
} Screen;

typedef struct
{
    char *name;
    bool folder;
    uint64_t size;
    char *path; /* found by the Switch's search: the whole of it, else NULL */
} Row;

enum
{
    READY_FRAMES = 50, /* shown for a moment before going on */
    ROOM_MB = 80,      /* what game.pack needs, the Red and Blue tables' pictures too, and a little more */
    ROWS_MAX = 2000,
    PICK_FRAMES = 45, /* before saying that it is waited for */
};

/* A ROM that is asked for: who takes it, and its own words. */
typedef struct
{
    bool (*import)(const char *path);
    float (*progress)(void);
    void (*askStop)(bool stop);
    const NxRomProblem *(*problem)(void);
    const char *extensions[4];
    uint32_t size;
    int room; /* ROOM_MB */
    int badge, step, stepName; /* step 0: not one of the first run's */
    int title, why, empty, tooLong; /* (the ones with a value in them are in DrawWrong) */
} Source;

#ifdef ROM_IMPORT
static const Source kGame = {
    NxRom_Import, NxRom_Progress, NxRom_AskStop, NxRom_Problem, {".gba", ".zip"}, NX_ROM_SIZE, ROOM_MB,
    TX_ROM_BADGE, 2, TX_ROM_STEP, TX_ROM_TITLE, TX_ROM_WHY, TX_ROM_EMPTY,
    TX_ROM_LONG_TEXT,
};
#define DEFAULT_SOURCE kGame
#else
#define DEFAULT_SOURCE kGameBoy
#endif
static const Source kGameBoy = {
    NxGameBoy_Import, NxGameBoy_Progress, NxGameBoy_AskStop, NxGameBoy_Problem, {".gbc", ".gb", ".zip"}, NX_GB_ROM_SIZE, 3,
    TX_GAMEBOY_BADGE, 0, TX_NONE, TX_GAMEBOY_TITLE, TX_GAMEBOY_WHY, TX_GAMEBOY_EMPTY,
    TX_GAMEBOY_LONG_TEXT,
};
#ifdef ROM_IMPORT
/* The same one, offered in the first run. */
static const Source kOffer = {
    NxGameBoy_Import, NxGameBoy_Progress, NxGameBoy_AskStop, NxGameBoy_Problem, {".gbc", ".gb", ".zip"}, NX_GB_ROM_SIZE, 3,
    TX_GAMEBOY_BADGE, 3, TX_GAMEBOY_STEP, TX_GAMEBOY_OFFER, TX_GAMEBOY_OFFER_WHY, TX_GAMEBOY_EMPTY,
    TX_GAMEBOY_LONG_TEXT,
};
#endif
static const Source *sSource = &DEFAULT_SOURCE;

static bool IsGameBoy(void)
{
    return sSource->import == NxGameBoy_Import;
}

/* The one that may be passed over. */
static bool Offered(void)
{
    return IsGameBoy() && sSource->step != 0;
}

static struct
{
    Screen screen;
    bool active;
    FeRomStart start;
    unsigned frames, readyFrames;
    float shown, turn; /* the bar, easing to what there is; the pokeball */
    float asking;      /* the dialog's entrance; 0: not there */
    bool ask;
    char path[1024], name[256]; /* the ROM; "" with FE_ROM_REMAKE */
    /* The import's thread. */
    SDL_Thread *thread;
    SDL_atomic_t ended;
    bool good;
    float pictures;
    /* The list: of a folder, folders first; or of the files the Switch found
     * (found), and a last row for the folders; or of Windows' drives (folder
     * ""). */
    char folder[1024];
    bool found;
    Row *rows;
    int count, selected, top;
    int visible, dragTop; /* how many are seen; top when the finger began */
    float rowStep;
    unsigned waited; /* PICKING, in frames */
} S;

/* ── The folders ──────────────────────────────────────────────────────── */

static void FreeRows(void)
{
    for (int i = 0; i < S.count; i++)
        free(S.rows[i].name), free(S.rows[i].path);
    free(S.rows);
    S.rows = NULL;
    S.count = S.selected = S.top = 0;
}

static int ByName(const void *a, const void *b)
{
    const Row *x = a, *y = b;

    return x->folder != y->folder ? (int)y->folder - (int)x->folder : strcasecmp(x->name, y->name);
}

static void Join(char *out, size_t size, const char *folder, const char *name)
{
    size_t n = strlen(folder);

    snprintf(out, size, "%s%s%s", folder, n > 0 && folder[n - 1] == '/' ? "" : "/", name);
}

/* Windows' drives, as folders: "C:". */
static bool ReadDrives(const char *select)
{
    unsigned drives = NxPlatform_Drives();
    char name[4];

    if (drives == 0)
        return false;
    FreeRows();
    S.found = false;
    S.folder[0] = 0;
    S.rows = calloc(26, sizeof(Row));
    for (int i = 0; S.rows != NULL && i < 26; i++)
        if ((drives & (1u << i)) != 0)
        {
            snprintf(name, sizeof(name), "%c:", 'A' + i);
            S.rows[S.count].folder = true;
            S.rows[S.count].name = strdup(name);
            if (select != NULL && strncasecmp(select, name, 2) == 0)
                S.selected = S.count;
            S.count += S.rows[S.count].name != NULL;
        }
    return true;
}

/* The files the Switch's search found, and the folders after them; false:
 * none. */
static bool ReadFound(void)
{
    uint64_t size;
    const char *path;
    int count = 0;

    while (NxPlatform_PickFound(count, &size) != NULL)
        count++;
    if (count == 0)
        return false;
    FreeRows();
    S.found = true;
    S.rows = calloc((size_t)count + 1, sizeof(Row));
    for (int i = 0; S.rows != NULL && (path = NxPlatform_PickFound(i, &size)) != NULL && i < count; i++)
    {
        Row *row = &S.rows[S.count];
        const char *name = strrchr(path, '/');

        row->name = strdup(name != NULL ? name + 1 : path);
        row->path = strdup(path);
        row->size = size;
        if (row->name == NULL || row->path == NULL)
        {
            free(row->name), free(row->path);
            row->name = row->path = NULL;
            continue;
        }
        S.count++;
    }
    if (S.rows != NULL && (S.rows[S.count].name = strdup(FeText(TX_PICK_BROWSE))) != NULL)
        S.rows[S.count++].folder = true;
    return S.count > 0;
}

/* A ROM's file, by its name. */
static bool Wanted(const char *name)
{
    size_t n = strlen(name);

    for (int i = 0; sSource->extensions[i] != NULL; i++)
    {
        size_t e = strlen(sSource->extensions[i]);

        if (n >= e && strcasecmp(name + n - e, sSource->extensions[i]) == 0)
            return true;
    }
    return false;
}

/* The rows of a folder; false: it cannot be read (the one before stays). */
static bool ReadFolder(const char *folder, const char *select)
{
    char path[1400]; /* (more than it needs: the AppImage's compiler reckons with 1324) */
    DIR *dir;
    struct dirent *entry;

    if (folder[0] == 0) /* (Windows' drives) */
        return ReadDrives(select);
    if ((dir = opendir(folder)) == NULL)
        return false;
    S.found = false;
    if (folder != S.folder)
        snprintf(S.folder, sizeof(S.folder), "%s", folder);
    for (char *twice; (twice = strstr(S.folder, "//")) != NULL;)
        memmove(twice, twice + 1, strlen(twice));
    for (size_t n = strlen(S.folder); n > 1 && S.folder[n - 1] == '/' && S.folder[n - 2] != ':'; n--)
        S.folder[n - 1] = 0;
    FreeRows();
    S.rows = calloc(ROWS_MAX, sizeof(Row));
    while (S.rows != NULL && S.count < ROWS_MAX && (entry = readdir(dir)) != NULL)
    {
        struct stat st;
        Row *row = &S.rows[S.count];

        if (entry->d_name[0] == '.')
            continue;
        Join(path, sizeof(path), S.folder, entry->d_name);
        if (stat(path, &st) != 0)
            continue;
        row->folder = S_ISDIR(st.st_mode);
        if (!row->folder && !Wanted(entry->d_name))
            continue;
        row->size = (uint64_t)st.st_size;
        row->name = strdup(entry->d_name);
        S.count += row->name != NULL;
    }
    closedir(dir);
    qsort(S.rows, (size_t)S.count, sizeof(Row), ByName);
    for (int i = 0; select != NULL && i < S.count; i++)
        if (strcmp(S.rows[i].name, select) == 0)
            S.selected = i;
    return true;
}

/* The folder above, at the one left; false: there is none. */
static bool Up(void)
{
    char left[256], above[1024];
    char *slash;

    if (S.found)
        return false;
    snprintf(above, sizeof(above), "%s", S.folder);
    slash = strrchr(above, '/');
    if (slash != NULL && slash[1] == 0 && slash > above && slash[-1] == ':' && strchr(above, '/') == slash)
        return ReadDrives(above); /* from "C:/", Windows' drives (none elsewhere) */
    if (slash == NULL || slash[1] == 0) /* "/", or the SD card's "sdmc:/" */
        return false;
    snprintf(left, sizeof(left), "%.255s", slash + 1);
    slash[slash == above || slash[-1] == ':' ? 1 : 0] = 0;
    return ReadFolder(above, left);
}

/* ── The import ───────────────────────────────────────────────────────── */

static int Work(void *unused)
{
    (void)unused;
    S.good = sSource->import(S.path[0] != 0 ? S.path : NULL);
    SDL_AtomicSet(&S.ended, 1);
    return 0;
}

static void StartWork(void)
{
    S.screen = WORKING;
    S.ask = false, S.asking = 0;
    S.shown = 0;
    sSource->askStop(false);
    SDL_AtomicSet(&S.ended, 0);
    S.thread = SDL_CreateThreadWithStackSize(Work, "rom", 1024 * 1024, NULL);
    if (S.thread == NULL) /* (then the screen waits for it) */
        Work(NULL);
}

static void EndWork(void)
{
    if (S.thread != NULL)
        SDL_WaitThread(S.thread, NULL);
    S.thread = NULL;
    if (S.good || sSource->problem()->error < NX_ROM_SPACE) /* (else it is tried again) */
        NxPlatform_PickDone(S.path);
    if (S.good)
        S.screen = READY, S.readyFrames = 0;
    else if (sSource->problem()->error == NX_ROM_STOPPED)
        S.screen = ASK;
    else
    {
        S.screen = WRONG;
        NxLog_Write(NX_LOG_INFO, "%s: the ROM's problem %d is shown", IsGameBoy() ? "gameboy" : "first run", sSource->problem()->error);
    }
}

static FeStepResult Leave(FeStepResult how)
{
    if (S.thread != NULL)
    {
        sSource->askStop(true);
        SDL_WaitThread(S.thread, NULL);
        S.thread = NULL;
    }
    if (S.screen == PICKING)
        NxPlatform_PickCancel();
    NxPlatform_PickDone(S.path);
    FreeRows();
    S.active = false;
    return how;
}

/* ── The screen ───────────────────────────────────────────────────────── */

static void Open(FeRomStart start, const char *path, const char *first)
{
    FreeRows();
    memset(&S, 0, sizeof(S));
    S.active = true;
    S.start = start;
    snprintf(S.folder, sizeof(S.folder), "%s", first != NULL ? first : "");
    if (start == FE_ROM_PROBLEM)
        S.screen = WRONG;
    else if (start == FE_ROM_REMAKE)
        StartWork();
    else if (path != NULL)
        FeRom_Take(path, NULL);
}

void FeRom_Open(FeRomStart start, const char *path, const char *first)
{
    sSource = &DEFAULT_SOURCE;
    NxPlatform_PickKind(false);
    Open(start, path, first);
}

void FeRom_OpenGameBoy(bool offer, const char *first)
{
    sSource = &kGameBoy;
#ifdef ROM_IMPORT
    if (offer)
        sSource = &kOffer;
#else
    (void)offer;
#endif
    NxPlatform_PickKind(true);
    Open(FE_ROM_ASK, NULL, first);
}

void FeRom_Close(void)
{
    if (S.active)
        Leave(FE_STEP_QUIT);
}

bool FeRom_Active(void)
{
    return S.active;
}

bool FeRom_ForGameBoy(void)
{
    return S.active && S.screen != PICTURES && IsGameBoy();
}

bool FeRom_Working(void)
{
    return S.active && (S.screen == WORKING || S.screen == READY);
}

void FeRom_Take(const char *path, const char *name)
{
    if (!S.active || S.start == FE_ROM_PROBLEM || S.screen == WORKING || S.screen == READY || S.screen == PICTURES)
        return;
    if (path == NULL)
    {
        if (S.screen == PICKING)
            S.screen = ASK;
        return;
    }
    if (S.screen == PICKING && NxPlatform_PickShown() == NX_PICK_WINDOW)
        NxPlatform_PickCancel(); /* (dropped on the window while a dialog was open) */
    if (name == NULL)
        name = strrchr(path, '/') != NULL ? strrchr(path, '/') + 1 : path;
    snprintf(S.path, sizeof(S.path), "%s", path);
    snprintf(S.name, sizeof(S.name), "%.255s", name);
    StartWork();
}

/* The game's own list of folders. */
static void Browse(void)
{
    if (ReadFolder(S.folder, S.name) || ReadFolder(NxPlatform_DataDir(), NULL))
        S.screen = LIST;
    else
        S.screen = ASK;
}

static void Choose(void)
{
    if (NxPlatform_PickFile(S.folder))
        S.screen = PICKING, S.waited = 0;
    else
        Browse();
}

static void OpenRow(void)
{
    char path[1400]; /* (more than it needs: the AppImage's compiler reckons with 1324) */
    const Row *row;

    if (S.selected >= S.count)
        return;
    row = &S.rows[S.selected];
    if (S.found)
    {
        if (row->path != NULL)
            FeRom_Take(row->path, NULL);
        else
            Browse();
        return;
    }
    if (S.folder[0] == 0)
        snprintf(path, sizeof(path), "%s/", row->name); /* a drive's root, "C:/" */
    else
        Join(path, sizeof(path), S.folder, row->name);
    if (!row->folder)
        FeRom_Take(path, NULL);
    else if (strlen(path) < sizeof(S.folder))
        ReadFolder(path, NULL);
}

void FeRom_Pick(int row)
{
    if (S.screen != LIST || row < 0 || row >= S.count)
        return;
    S.selected = row;
    OpenRow();
}

void FeRom_Drag(float distance, bool first)
{
    int last = S.count > S.visible ? S.count - S.visible : 0;

    if (S.screen != LIST || S.rowStep <= 0 || S.visible <= 0 || S.count == 0)
        return;
    if (first)
        S.dragTop = S.top;
    S.top = S.dragTop - (int)lroundf(distance / S.rowStep);
    S.top = S.top < 0 ? 0 : S.top > last ? last : S.top;
    S.selected = S.selected < S.top ? S.top : S.selected;
    S.selected = S.selected > S.top + S.visible - 1 ? S.top + S.visible - 1 : S.selected;
    S.selected = S.selected >= S.count ? S.count - 1 : S.selected;
}

/* The file chosen in the system's list, if it has come. */
static bool TakePicked(void)
{
    char path[1024], name[256];
    int picked = NxPlatform_Picked(path, sizeof(path), name, sizeof(name));

    if (picked == -2)
    {
        /* No dialog after all, or the search has ended: the game's list. */
        if (S.screen == PICKING && !ReadFound())
            Browse();
        else if (S.screen == PICKING)
            S.screen = LIST;
        return false;
    }
    if (picked != 0)
        FeRom_Take(picked > 0 ? path : NULL, name);
    return picked > 0;
}

FeStepResult FeRom_Update(uint16_t pressed)
{
    bool a = (pressed & (FE_STEP_A | FE_STEP_START)) != 0, b = (pressed & FE_STEP_B) != 0;
    int step = ((pressed & FE_STEP_DOWN) != 0) - ((pressed & FE_STEP_UP) != 0);

    if (IsGameBoy() && NxPlatform_Headless()) /* what it waits for takes time, not frames */
        SDL_Delay(15);
    switch (S.screen)
    {
    case ASK:
        /* (Android may have closed the game meanwhile, and opened it again.) */
        if (TakePicked())
            break;
        if (b)
            return Leave(FE_STEP_BACK);
        if (a)
            Choose();
        break;
    case PICKING:
        S.waited++;
        if (b)
        {
            NxPlatform_PickCancel();
            S.screen = ASK;
        }
        else
            TakePicked();
        break;
    case LIST:
        if (b && !Up() && (S.found || !ReadFound())) /* (from the folders, back to what was found) */
            S.screen = ASK;
        else if (a)
            OpenRow();
        else if (step != 0 && S.count > 0)
            S.selected = (S.selected + step + S.count) % S.count;
        break;
    case WORKING:
        if (SDL_AtomicGet(&S.ended) != 0)
            EndWork();
        else if (S.start == FE_ROM_REMAKE)
        {
            /* (The next start does it again: nothing to ask.) */
            if (b)
                return Leave(FE_STEP_QUIT);
        }
        else if (S.ask && a)
            sSource->askStop(true);
        else if (b)
            S.ask = !S.ask;
        break;
    case READY:
        if (++S.readyFrames >= READY_FRAMES)
            return Leave(FE_STEP_DONE);
        break;
    case WRONG:
        if (b && Offered()) /* (where it may be passed over) */
        {
            S.screen = ASK;
            break;
        }
        if (b || (a && sSource->problem()->error == NX_ROM_APPLET))
            return Leave(b && S.start <= FE_ROM_ASK_AGAIN && sSource->problem()->error != NX_ROM_APPLET ? FE_STEP_BACK
                                                                                                    : FE_STEP_QUIT);
        if (!a)
            break;
        if (S.start == FE_ROM_PROBLEM)
            return Leave(FE_STEP_DONE);
        if (sSource->problem()->error < NX_ROM_SPACE)
            Choose();
        else
            StartWork();
        break;
    case PICTURES:
        break;
    }
    return FE_STEP_GOING;
}

void FeRom_Pictures(float part)
{
    if (part >= 0 && S.screen != PICTURES)
    {
        memset(&S, 0, sizeof(S));
        S.screen = PICTURES;
    }
    S.active = part >= 0;
    S.pictures = part;
}

/* ── Drawing ──────────────────────────────────────────────────────────── */

static void Prompt(int button, const char *word)
{
    FeUi_Prompts(&button, &word, 1, 1);
}

static FeStepCard Card(float land, float port, float below)
{
    return S.screen == PICTURES
               ? FeStep_Card(FeText(TX_MODELS_BADGE), 4, FeText(TX_MODELS_STEP), land, port, below)
               : FeStep_Card(FeText(sSource->badge), sSource->step, sSource->step == 0 ? "" : FeText(sSource->stepName), land, port,
                             below);
}

static void DrawAsk(void)
{
    bool again = S.start == FE_ROM_ASK_AGAIN, drop = NxPlatform_TakesDrops();
    bool touch = FeUi_ByTouch(); /* (both answers are on the card then) */
    FeStepCard c = touch ? Card(780, 1110, 40) : Card(780, 1000, 0);
    float y = FeStep_Head(&c, again ? FE_HEAD_WARNING : FE_HEAD_GAME, 0, 0);

    FeStep_Line(FeText(again ? TX_ROM_AGAIN : sSource->title), c.cx, y, 50, FE_FONT_BLACK, FE_NAVY, c.cw - 100);
    FeUi_Lines(FeText(again ? TX_ROM_AGAIN_TEXT : sSource->why), c.cx, y + (gFeUi.land ? 64 : 76), c.cw - 160, 34,
               FE_STEP_GREY, gFeUi.land ? 3 : 5, 1);
    if (touch)
    {
        const char *once = FeText(S.screen == PICKING && NxPlatform_PickShown() == NX_PICK_WINDOW ? TX_PICK_WINDOW : TX_ROM_ONCE);

        y = FeStep_Answers(&c, FeText(TX_ROM_CHOOSE), FeText(Offered() ? TX_GAMEBOY_SKIP : TX_HINT_BACK));
        if (Offered())
            return;
        FeUi_Lines(once, c.cx, y - (gFeUi.land ? 40 : 74), c.cw - 100, 26, FE_STEP_PALE, gFeUi.land ? 1 : 2, 1);
        if (drop)
            FeStep_Line(FeText(TX_ROM_DROP), c.cx, c.bottom + 34, 26, FE_FONT_BOLD, FE_STEP_PALE, c.cw - 80);
        return;
    }
    FeStep_Button(FeText(TX_ROM_CHOOSE), c.cx, c.bottom - (gFeUi.land ? Offered() ? 192 : 184 : 230), c.cw - 80);
    if (Offered())
    {
        FeStep_Other(FeText(TX_GAMEBOY_SKIP), c.cx, c.bottom - (gFeUi.land ? 70 : 104), c.cw - 80);
        return;
    }
    FeUi_Lines(FeText(S.screen == PICKING && NxPlatform_PickShown() == NX_PICK_WINDOW ? TX_PICK_WINDOW : TX_ROM_ONCE), c.cx, c.bottom - (gFeUi.land ? drop ? 70 : 32 : drop ? 112 : 84), c.cw - 100, 26,
               FE_STEP_PALE, gFeUi.land ? 1 : 2, 1);
    if (drop)
        FeStep_Line(FeText(TX_ROM_DROP), c.cx, c.bottom - 32, 26, FE_FONT_BOLD, FE_STEP_PALE, c.cw - 80);
    Prompt(FE_BTN_B, FeText(TX_HINT_BACK));
}

static void FolderIcon(float x, float y, float s)
{
    FeCol c = FE_HEX(0xf2b632, 1);

    FeUi_Box(FeUi_T(x - s * .24f, y - s * .24f), s * .52f, s * .3f, s * .08f, c, c, c, 0, 1);
    FeUi_Box(FeUi_T(x, y + s * .06f), s, s * .64f, s * .08f, c, c, c, 0, 1);
}

static void FileIcon(float x, float y, float s, FeCol c)
{
    float l = x - s * .34f, r = x + s * .34f, t = y - s * .45f, b = y + s * .45f, cut = s * .26f;

    FeUi_Rect(l, t + cut, r - l, b - t - cut, c);
    FeUi_Rect(l, t, r - l - cut, cut, c);
    FeUi_V(r - cut, t, FeUi_Mix(c, FE_WHITE, .45f)), FeUi_V(r, t + cut, FeUi_Mix(c, FE_WHITE, .45f)),
        FeUi_V(r - cut, t + cut, FeUi_Mix(c, FE_WHITE, .45f));
    FeUi_Flush(FE_ID, 1);
}

/* A name from x, smaller and then cut if it is longer than the room. */
static void Name(const char *name, float x, float y, float size, int font, FeCol c, float room)
{
    char cut[1100];
    float wide = FeUi_TextWidth(name, size, font);
    size_t n;

    if (wide > room)
        size = fmaxf(size * .75f, size * room / wide);
    n = (size_t)snprintf(cut, sizeof(cut), "%.1023s", name);
    if (n > 1023)
        n = 1023;
    while (n > 0 && FeUi_TextWidth(cut, size, font) > room)
    {
        do
            n--;
        while (n > 0 && (name[n] & 0xC0) == 0x80);
        snprintf(cut + n, sizeof(cut) - n, "…");
    }
    FeUi_Text(cut, FE_ID, x, y, size, font, c, 0, 1);
}

static void DrawList(void)
{
    FeStepCard c = Card(FeUi_ByTouch() ? 720 : 760, 1180, FeUi_ByTouch() ? 32 + FeUi_AnswersH(2) + 32 : 0);
    const float h = gFeUi.land ? 74 : 88, step = h + 8, w = c.cw - 100, left = c.cx - w / 2;
    float y = c.top + (gFeUi.land ? 62 : 84), first;
    int shown;

    FeUi_TextFit(FeText(TX_ROM_LIST), FE_ID, left + 10, y, 42, FE_FONT_BLACK, FE_NAVY, 0, 1, w - 20);
    y += gFeUi.land ? 66 : 78;
    FeUi_Box(FeUi_T(c.cx, y), w, 58, 18, FE_HEX(0xe9f0fb, 1), FE_HEX(0xe9f0fb, 1), FE_WHITE, 0, 1);
    {
        /* Its end, which is what tells it from the others. */
        const char *folder = S.found ? FeText(TX_PICK_FOUND) : S.folder[0] == 0 ? FeText(TX_PICK_DRIVES) : S.folder;

        while (strchr(folder + 1, '/') != NULL && FeUi_TextWidth(folder, 28, FE_FONT_BLACK) > w - 56)
            folder = strchr(folder + 1, '/');
        Name(folder, left + 28, y, 28, FE_FONT_BLACK, FE_STEP_GREY, w - 56);
    }
    y += gFeUi.land ? 84 : 100;
    shown = (int)((c.bottom - 16 - (y - h / 2)) / step);
    S.visible = shown, S.rowStep = step;
    S.top = S.top > S.selected ? S.selected : S.top < S.selected - shown + 1 ? S.selected - shown + 1 : S.top;
    first = y - h / 2;
    if (S.count == 0)
        FeUi_Lines(FeText(sSource->empty), c.cx, c.cy + 40, w - 100, 34, FE_STEP_PALE, 3, 1);
    for (int i = S.top; i < S.count && i < S.top + shown; i++, y += step)
    {
        const Row *row = &S.rows[i];
        bool on = i == S.selected;
        float cx = c.cx - 14, rw = w - 28, right = cx + rw / 2 - 36, x = cx - rw / 2 + 40;
        char size[24];

        if (on)
            FeUi_Selected(FeUi_T(cx, y), rw, h, h / 2, 1);
        else
            FeUi_Box(FeUi_T(cx, y), rw, h, h / 2, FE_WHITE, FE_WHITE, FE_HEX(0xd5dff0, 1), 3, 1);
        if (row->folder)
            FolderIcon(x + 22, y, 44);
        else if (row->path != NULL)
        {
            /* Found by the search: where, under its name. */
            char where[1024];
            const char *at = strchr(row->path, '/') != NULL ? strchr(row->path, '/') : row->path;

            FileIcon(x + 22, y, 44, on ? FE_WHITE : FE_STEP_PALE);
            FeStep_Megabytes(size, row->size);
            FeUi_Text(size, FE_ID, right, y, 26, FE_FONT_BOLD, on ? FE_HEX(0xdbe8ff, 1) : FE_STEP_PALE, 1, 1);
            right -= FeUi_TextWidth(size, 26, FE_FONT_BOLD) + 24;
            snprintf(where, sizeof(where), "%.*s", (int)(strrchr(row->path, '/') - at), at);
            Name(row->name, x + 64, y - h * .17f, 29, FE_FONT_BLACK, on ? FE_WHITE : FE_NAVY, right - x - 64);
            Name(where[0] != 0 ? where : "/", x + 64, y + h * .24f, 21, FE_FONT_BOLD,
                 on ? FE_HEX(0xdbe8ff, 1) : FE_STEP_PALE, right - x - 64);
            FeUi_Hit(FE_HIT_ROW, i, cx, y, rw, step);
            continue;
        }
        else
        {
            FileIcon(x + 22, y, 44, on ? FE_WHITE : FE_STEP_PALE);
            FeStep_Megabytes(size, row->size);
            FeUi_Text(size, FE_ID, right, y, 26, FE_FONT_BOLD, on ? FE_HEX(0xdbe8ff, 1) : FE_STEP_PALE, 1, 1);
            right -= FeUi_TextWidth(size, 26, FE_FONT_BOLD) + 24;
        }
        Name(row->name, x + 64, y, 31, FE_FONT_BLACK, on ? FE_WHITE : FE_NAVY, right - x - 64);
        FeUi_Hit(FE_HIT_ROW, i, cx, y, rw, step);
    }
    if (S.count > shown)
    {
        float x = c.cx + w / 2 - 4, all = shown * step - 8, top = first;
        float part = all * shown / S.count, at = top + (all - part) * S.top / (S.count - shown);

        FeUi_Box(FeUi_T(x, top + all / 2), 10, all, 5, FE_HEX(0xdde5f2, 1), FE_HEX(0xdde5f2, 1), FE_WHITE, 0, 1);
        FeUi_Box(FeUi_T(x, at + part / 2), 10, part, 5, FE_BLUE_TOP, FE_BLUE_TOP, FE_WHITE, 0, 1);
    }
    {
        const int buttons[] = {FE_BTN_UPDOWN, FE_BTN_B, FE_BTN_A};
        const char *words[] = {FeText(TX_HINT_CHOOSE),
                               FeText(S.found || S.folder[0] == 0 ? TX_HINT_BACK : TX_ROM_ABOVE), FeText(TX_HINT_OPEN)};

        if (FeUi_ByTouch())
            FeStep_Foot(S.count > 0 ? words[2] : NULL, words[1]);
        else if (S.count > 0)
            FeUi_Prompts(buttons, words, 3, 1);
        else
            Prompt(FE_BTN_B, words[1]);
    }
}

static void DrawWork(void)
{
    bool ready = S.screen == READY, pictures = S.screen == PICTURES;
    FeStepCard c = Card(720, 900, 0);
    float part = ready ? 1 : pictures ? S.pictures : S.screen == PICKING ? 0 : sSource->progress(), y;

    S.shown = ready || pictures || part < S.shown ? part : FeUi_Approach(S.shown, part, .12f);
    if (!gNxSettings.reduceMotion)
        S.turn += gFeUi.dt * 2.4f;
    y = FeStep_Head(&c, ready ? FE_HEAD_DONE : FE_HEAD_BALL, ready ? 0 : S.shown, S.turn);
    FeStep_Line(FeText(ready                                                                 ? TX_ROM_READY
                       : pictures                                                            ? TX_ROM_LAST
                       : S.screen == PICKING && NxPlatform_PickShown() == NX_PICK_SEARCH ? TX_PICK_SEARCHING
                       : S.shown < NX_ROM_CHECKED && S.start != FE_ROM_REMAKE
                           ? TX_ROM_CHECKING
                           : TX_ROM_PREPARING),
                c.cx, y, 50, FE_FONT_BLACK, FE_NAVY, c.cw - 100);
    FeStep_Bar(&c, y + (gFeUi.land ? 96 : 112), S.shown,
               FeText(ready ? TX_ROM_READY_TEXT : pictures ? TX_ROM_LAST_TEXT : TX_ROM_MOMENT), ready);
    if (ready)
        return;
    if (FeUi_ByTouch())
        FeStep_Answers(&c, NULL, FeText(pictures || S.start == FE_ROM_REMAKE ? TX_HINT_QUIT : TX_HINT_CANCEL));
    else
        Prompt(FE_BTN_B, FeText(pictures || S.start == FE_ROM_REMAKE ? TX_HINT_QUIT : TX_HINT_CANCEL));
    S.asking = !S.ask ? 0 : gNxSettings.reduceMotion ? 1 : fminf(1, S.asking + gFeUi.dt / .2f);
    FeUi_Dialog(FeText(TX_ROM_STOP), FeText(TX_ROM_STOP_TEXT), FeText(TX_ROM_STOP_YES), FeText(TX_ROM_STOP_NO), true,
                S.asking);
}

static void DrawWrong(void)
{
    const NxRomProblem *problem = sSource->problem();
    bool file = problem->error < NX_ROM_SPACE, applet = problem->error == NX_ROM_APPLET;
    FeStepCard c = FeUi_ByTouch() ? Card(780, 1110, 40) : Card(720, 900, 0);
    float y = FeStep_Head(&c, file ? FE_HEAD_ERROR : FE_HEAD_WARNING, 0, 0);
    const char *title, *where = NULL;
    char text[512], have[24], total[24], path[600];

    switch (problem->error)
    {
    case NX_ROM_NOT_GAME:
        title = FeText(TX_ROM_NOT_GAME);
        if (IsGameBoy())
            FeTextf(TX_GAMEBOY_NOT_GAME_TEXT, text, sizeof(text), S.name);
        else
            FeTextf(TX_ROM_NOT_GAME_TEXT, text, sizeof(text), S.name);
        break;
    case NX_ROM_REGION:
        title = FeText(TX_ROM_REGION);
        if (IsGameBoy())
            FeTextf(TX_GAMEBOY_REGION_TEXT, text, sizeof(text), problem->region);
        else
            FeTextf(TX_ROM_REGION_TEXT, text, sizeof(text), problem->region);
        break;
    case NX_ROM_CUT:
        title = FeText(TX_ROM_CUT);
        FeTextf(TX_ROM_CUT_TEXT, text, sizeof(text), FeStep_Megabytes(have, problem->size), FeStep_Megabytes(total, sSource->size));
        break;
    case NX_ROM_LONG:
        title = FeText(TX_ROM_LONG);
        snprintf(text, sizeof(text), "%s", FeText(sSource->tooLong));
        break;
    case NX_ROM_CHANGED:
        title = FeText(TX_ROM_CHANGED);
        snprintf(text, sizeof(text), "%s", FeText(TX_ROM_CHANGED_TEXT));
        break;
    case NX_ROM_ZIP:
        title = FeText(TX_ROM_ZIP);
        if (IsGameBoy())
            FeTextf(TX_GAMEBOY_ZIP_TEXT, text, sizeof(text), S.name);
        else
            FeTextf(TX_ROM_ZIP_TEXT, text, sizeof(text), S.name);
        break;
    case NX_ROM_UNOPENED:
        title = FeText(TX_ROM_UNOPENED);
        snprintf(text, sizeof(text), "%s", FeText(TX_ROM_UNOPENED_TEXT));
        break;
    case NX_ROM_UNREAD:
        title = FeText(TX_ROM_UNREAD);
        snprintf(text, sizeof(text), "%s", FeText(TX_ROM_UNREAD_TEXT));
        break;
    case NX_ROM_SPACE:
        title = FeText(TX_ROM_SPACE);
        FeTextf(TX_ROM_SPACE_TEXT, text, sizeof(text), FeStep_Megabytes(total, (uint64_t)(problem->room != 0 ? problem->room : sSource->room) * 1000000));
        break;
    case NX_ROM_FOLDER:
        title = FeText(TX_ROM_FOLDER);
        snprintf(text, sizeof(text), "%s", FeText(TX_ROM_FOLDER_TEXT));
        where = NxPlatform_DataDir();
        break;
    case NX_ROM_MEMORY:
        title = FeText(TX_ROM_MEMORY);
        snprintf(text, sizeof(text), "%s", FeText(TX_ROM_MEMORY_TEXT));
        break;
    case NX_ROM_APPLET:
        title = FeText(TX_ROM_APPLET);
        snprintf(text, sizeof(text), "%s", FeText(TX_ROM_APPLET_TEXT));
        break;
    case NX_ROM_PACK:
        title = FeText(TX_ROM_PACK);
        snprintf(text, sizeof(text), "%s", FeText(TX_ROM_PACK_TEXT));
        snprintf(path, sizeof(path), "%s/game.pack", NxPlatform_DataDir());
        where = path;
        break;
    default:
        title = FeText(TX_ROM_FAILED);
        snprintf(text, sizeof(text), "%s", FeText(TX_ROM_FAILED_TEXT));
        break;
    }
    FeStep_Line(title, c.cx, y, 50, FE_FONT_BLACK, file ? FE_RED : FE_NAVY, c.cw - 100);
    y = FeUi_Lines(text, c.cx, y + (gFeUi.land ? 64 : 80), c.cw - 160, 34, FE_STEP_GREY, gFeUi.land ? 4 : 7, 1);
    if (where != NULL)
        FeStep_Line(where, c.cx, y, 30, FE_FONT_BLACK, FE_NAVY, c.cw - 100);
    if (FeUi_ByTouch())
    {
        FeStep_Answers(&c, FeText(applet ? TX_ROM_CLOSE : file ? TX_ROM_ANOTHER : TX_ROM_TRY_AGAIN),
                       applet ? NULL : FeText(S.start <= FE_ROM_ASK_AGAIN ? TX_HINT_BACK : TX_HINT_QUIT));
        return;
    }
    FeStep_Button(FeText(applet ? TX_ROM_CLOSE : file ? TX_ROM_ANOTHER : TX_ROM_TRY_AGAIN), c.cx,
                  c.bottom - (gFeUi.land ? 96 : 150), c.cw - 100);
    if (!applet)
        Prompt(FE_BTN_B, FeText(S.start <= FE_ROM_ASK_AGAIN ? TX_HINT_BACK : TX_HINT_QUIT));
}

static void Draw(void)
{
    switch (S.screen)
    {
    case ASK:
        DrawAsk();
        break;
    case PICKING:
        /* (It may come from the network. A dialog of the PC's is over this.) */
        if (NxPlatform_PickShown() == NX_PICK_WINDOW)
            S.waited = 0;
        if (S.waited < PICK_FRAMES && NxPlatform_PickShown() != NX_PICK_SEARCH)
            DrawAsk();
        else
            DrawWork();
        break;
    case LIST:
        DrawList();
        break;
    case WRONG:
        DrawWrong();
        break;
    default:
        DrawWork();
        break;
    }
}

void FeRom_Draw(NxGfxTexture *out, int width, int height)
{
    FeStep_Frame(out, width, height, S.frames++, Draw);
}
