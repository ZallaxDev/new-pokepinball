/*
 * The 3D Pokémon's files: see nx_models.h, and scripts/models_pack.py for how
 * they are written.
 */
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <SDL.h>
#include <zlib.h>

#include "fe_gb.h"
#include "nx_boss_models.h"
#include "nx_catch_models.h"
#include "nx_models.h"
#include "nx_models_get.h"
#include "nx_platform.h"
#include "nx_table_models.h"

#define PACK_FORMAT 1
#define MAX_ENTRIES 1024
/* Models in memory besides the one in use: the board's and one to come. */
#define CATCH_SLOTS 3
#define BOSS_SLOTS 8
#define SLOTS (CATCH_SLOTS + BOSS_SLOTS)

typedef struct
{
    char magic[8];
    uint32_t format, count, crc, zero;
    uint64_t size;
} Header;

typedef struct
{
    char name[32];
    uint32_t packed, size, crc, stride; /* 0: not compressed */
    uint64_t at;
} Entry;

/* The game's and the Game Boy tables' (nx_models_get.h): no name is in both. */
static struct
{
    Entry *entries; /* NULL: not open */
    unsigned count;
    bool spoilt; /* something in it did not read */
} sPacks[NX_PACKS];
static const char *const kFiles[NX_PACKS] = {"models.pack", "models-gb.pack"};
static unsigned sEntriesGen;

/* ── The file ─────────────────────────────────────────────────────────── */

static void FinishJob(bool wait);

void NxModels_Close(void)
{
    FinishJob(true); /* (it reads by an entry, and from romfs) */
    for (int i = 0; i < NX_PACKS; i++)
    {
        free(sPacks[i].entries);
        memset(&sPacks[i], 0, sizeof(sPacks[i]));
    }
    sEntriesGen++;
}

static FILE *OpenPack(NxModelsPack pack)
{
#ifdef ROM_IMPORT
    return NxModelsGet_OpenPack(pack);
#else
    return NxPlatform_OpenBundled(kFiles[pack]);
#endif
}

/* The pack's table, checked, in place of the one there was. */
static bool ReadTable(NxModelsPack pack)
{
    Header header;
    Entry *entries = NULL;
    FILE *f = OpenPack(pack);
    bool good;
    long size;

    if (f == NULL)
        return false;
    FinishJob(true); /* (of an entry of the table there was) */
    good = fread(&header, sizeof(header), 1, f) == 1 && memcmp(header.magic, "PINBALLM", 8) == 0
           && header.format == PACK_FORMAT && header.count <= MAX_ENTRIES
           && (entries = malloc((header.count + 1) * sizeof(*entries))) != NULL
           && fread(entries, sizeof(*entries), header.count, f) == header.count
           && crc32(0, (const Bytef *)entries, header.count * sizeof(*entries)) == header.crc
           && fseek(f, 0, SEEK_END) == 0 && (size = ftell(f)) >= 0 && (uint64_t)size == header.size;
    for (uint32_t i = 0; good && i < header.count; i++)
        good = entries[i].name[sizeof(entries[i].name) - 1] == 0 && entries[i].at <= header.size
               && entries[i].packed <= header.size - entries[i].at;
    fclose(f);
    if (!good)
    {
        NxLog_Write(NX_LOG_INFO, "%s: cut short, damaged or of another version", kFiles[pack]);
        free(entries);
        return false;
    }
    /* (The table it takes the place of is not freed: a model in memory may
     * still be of one of its entries. It is one that was found damaged.) */
    sPacks[pack].entries = entries;
    sPacks[pack].count = header.count;
    sPacks[pack].spoilt = false;
    sEntriesGen++;
    NxLog_Write(NX_LOG_INFO, "%s: %u entries, %lu KiB", kFiles[pack], header.count, (unsigned long)(header.size >> 10));
    return true;
}

bool NxModels_Open(void)
{
    NxModels_Close();
    return ReadTable(NX_PACK_GAME);
}

bool NxModels_OpenGameBoy(void)
{
    return NxModels_HasGameBoy() || ReadTable(NX_PACK_GAMEBOY);
}

bool NxModels_HasGameBoy(void)
{
    return sPacks[NX_PACK_GAMEBOY].entries != NULL && !sPacks[NX_PACK_GAMEBOY].spoilt;
}

unsigned NxModels_Generation(void)
{
    return sEntriesGen;
}

/* The one it is in; the game's for one that is nowhere. */
static NxModelsPack PackOf(const Entry *entry)
{
    const Entry *first = sPacks[NX_PACK_GAMEBOY].entries;

    return entry != NULL && first != NULL && entry >= first && entry < first + sPacks[NX_PACK_GAMEBOY].count
               ? NX_PACK_GAMEBOY : NX_PACK_GAME;
}

/* An entry that does not read: a file that was good no longer is. */
static void Damaged(const char *name, NxModelsPack pack)
{
    NxLog_Write(NX_LOG_ERROR, "%s: %s is not there or is damaged", kFiles[pack], name);
#ifdef ROM_IMPORT
    sPacks[pack].spoilt = true; /* (to be got again) */
    NxModelsGet_Distrust(pack);
#endif
}

static const Entry *Find(const char *name)
{
    for (int pack = 0; pack < NX_PACKS; pack++)
        for (unsigned i = 0; i < sPacks[pack].count; i++)
            if (strcmp(sPacks[pack].entries[i].name, name) == 0)
                return &sPacks[pack].entries[i];
    return NULL;
}

static FILE *OpenAt(const Entry *entry)
{
    FILE *f = entry != NULL ? OpenPack(PackOf(entry)) : NULL;

    if (f != NULL && fseek(f, (long)entry->at, SEEK_SET) != 0)
    {
        fclose(f);
        f = NULL;
    }
    return f;
}

void NxModels_EntryDamaged(const char *name)
{
    Damaged(name, PackOf(Find(name)));
}

FILE *NxModels_OpenEntry(const char *name)
{
    return OpenAt(Find(name));
}

/* The entry's bytes from the open file, which it closes. On any thread. */
static uint8_t *ReadEntry(const Entry *entry, FILE *f)
{
    uint8_t *packed = malloc((size_t)entry->packed + 1), *whole = malloc((size_t)entry->size + 1);
    bool good = packed != NULL && whole != NULL && fread(packed, 1, entry->packed, f) == entry->packed;

    fclose(f);
    if (good && entry->stride == 0)
    {
        uint8_t *swap = packed;

        good = entry->packed == entry->size;
        packed = whole, whole = swap;
    }
    else if (good)
    {
        uLongf size = entry->size;

        good = uncompress(whole, &size, packed, entry->packed) == Z_OK && size == entry->size;
        if (good && entry->stride > 1)
        {
            uint8_t *sorted = realloc(packed, (size_t)entry->size + 1);
            size_t from = 0;

            good = sorted != NULL;
            if (good)
            {
                packed = whole, whole = sorted;
                for (uint32_t k = 0; k < entry->stride; k++)
                    for (size_t i = k; i < entry->size; i += entry->stride)
                        whole[i] = packed[from++];
            }
        }
    }
    good = good && crc32(0, whole, entry->size) == entry->crc;
    free(packed);
    if (!good)
    {
        free(whole);
        return NULL;
    }
    return whole;
}

void *NxModels_Load(const char *name, size_t *size)
{
    const Entry *entry = Find(name);
    FILE *f = OpenAt(entry);
    void *data = f != NULL ? ReadEntry(entry, f) : NULL;

    if (data == NULL)
        Damaged(name, PackOf(entry));
    else if (size != NULL)
        *size = entry->size;
    return data;
}

/* ── The models in memory ─────────────────────────────────────────────── */

typedef struct
{
    const Entry *entry; /* NULL: free */
    uint8_t *data;
    bool bad;
    unsigned used;
    union
    {
        NxCatchModel catchMon;
        NxBossModel boss;
    } model;
} Slot;

static Slot sSlots[SLOTS];
static unsigned sClock;
static const Slot *sCatchInUse;
/* What the thread is at: its slot's own until done is set. */
static struct
{
    Slot *slot;
    SDL_Thread *thread;
    FILE *file;
    uint8_t *data;
    SDL_atomic_t done;
} sJob;

static int Work(void *unused)
{
    (void)unused;
    sJob.data = ReadEntry(sJob.slot->entry, sJob.file);
    SDL_AtomicSet(&sJob.done, 1);
    return 0;
}

/* The parts of an entry one after another; NULL once they do not fit. */
typedef struct
{
    const uint8_t *data;
    size_t at, size;
} Parts;

static const void *Part(Parts *parts, size_t count, size_t size)
{
    const void *part = parts->data + parts->at;

    if (parts->at > parts->size || count > (parts->size - parts->at) / size)
    {
        parts->at = parts->size + 1;
        return NULL;
    }
    parts->at += count * size;
    return part;
}

static bool Indices(const uint32_t *indices, uint32_t count, uint32_t vertices)
{
    for (uint32_t i = 0; indices != NULL && i < count; i++)
        if (indices[i] >= vertices)
            return false;
    return indices != NULL;
}

static bool FillCatch(NxCatchModel *model, const uint8_t *data, size_t size)
{
    Parts parts = {data, 0, size};
    const uint32_t *n = Part(&parts, 5, 4);
    const float *f = Part(&parts, 7, 4);

    if (n == NULL || f == NULL)
        return false;
    *model = (NxCatchModel){.species = (uint16_t)n[0], .width = (uint16_t)n[1], .height = (uint16_t)n[2],
                            .vertexCount = n[3], .indexCount = n[4], .foot = f[0],
                            .tint = {f[1], f[2], f[3]}, .dimTint = {f[4], f[5], f[6]}};
    model->vertices = Part(&parts, (size_t)3 * n[3], sizeof(*model->vertices));
    model->indices = Part(&parts, n[4], 4);
    model->pixels = Part(&parts, (size_t)n[1] * n[2], 2);
    return parts.at == size && Indices(model->indices, n[4], n[3]);
}

_Static_assert(sizeof(NxBossVertex) == 16 && sizeof(NxBossFrame) == 36, "as boss_models.py packs them");

static bool FillBoss(NxBossModel *model, const uint8_t *data, size_t size)
{
    Parts parts = {data, 0, size};
    const uint32_t *n = Part(&parts, 6, 4);
    const float *f = Part(&parts, 8, 4);

    if (n == NULL || f == NULL)
        return false;
    *model = (NxBossModel){.width = (uint16_t)n[0], .height = (uint16_t)n[1], .vertexCount = n[2], .indexCount = n[3],
                           .poseCount = n[4], .frameCount = n[5], .anchor = {f[0], f[1]}, .middle = f[2],
                           .shadow = {f[3], f[4]}, .tint = {f[5], f[6], f[7]}};
    model->vertices = Part(&parts, (size_t)n[4] * n[2], sizeof(*model->vertices));
    model->frames = Part(&parts, n[5], sizeof(*model->frames));
    model->indices = Part(&parts, n[3], 4);
    model->pixels = Part(&parts, (size_t)n[0] * n[1], 2);
    if (parts.at != size || n[5] == 0)
        return false;
    for (uint32_t i = 0; i < n[5]; i++)
        if (model->frames[i].pose != NX_BOSS_NO_POSE && model->frames[i].pose >= n[4])
            return false;
    return Indices(model->indices, n[3], n[2]);
}

static void Fill(Slot *slot, uint8_t *data)
{
    bool good = data != NULL
                && (slot < sSlots + CATCH_SLOTS ? FillCatch(&slot->model.catchMon, data, slot->entry->size)
                                                : FillBoss(&slot->model.boss, data, slot->entry->size));

    if (!good)
    {
        Damaged(slot->entry->name, PackOf(slot->entry));
        free(data);
        data = NULL;
    }
    slot->data = data;
    slot->bad = !good;
}

/* The thread's work taken, if it has finished or `wait`. */
static void FinishJob(bool wait)
{
    if (sJob.thread == NULL || (!wait && !SDL_AtomicGet(&sJob.done)))
        return;
    SDL_WaitThread(sJob.thread, NULL);
    sJob.thread = NULL;
    Fill(sJob.slot, sJob.data);
}

/* The entry's slot: the one that has it, or the one longest unused, emptied.
 * NULL only for `soon`, when the thread is busy. */
static Slot *SlotFor(const Entry *entry, bool boss, bool soon)
{
    Slot *first = sSlots + (boss ? CATCH_SLOTS : 0), *end = first + (boss ? BOSS_SLOTS : CATCH_SLOTS), *oldest = NULL;

    FinishJob(false);
    for (Slot *slot = first; slot < end; slot++)
        if (slot->entry == entry)
        {
            slot->used = ++sClock;
            return slot;
        }
    if (soon && sJob.thread != NULL)
        return NULL;
    for (Slot *slot = first; slot < end; slot++)
        if (slot != sCatchInUse && !(sJob.thread != NULL && slot == sJob.slot)
            && (oldest == NULL || slot->entry == NULL || (oldest->entry != NULL && slot->used < oldest->used)))
            oldest = slot;
    free(oldest->data);
    memset(oldest, 0, sizeof(*oldest));
    oldest->entry = entry;
    oldest->used = ++sClock;
    return oldest;
}

static const Slot *Need(const Entry *entry, bool boss)
{
    Slot *slot;
    uint64_t start;

    if (entry == NULL)
        return NULL;
    slot = SlotFor(entry, boss, false);
    if (slot->data != NULL || slot->bad)
        return slot->data != NULL ? slot : NULL;
    start = NxPlatform_Micros();
    if (sJob.thread != NULL && sJob.slot == slot)
        FinishJob(true);
    else
    {
        FILE *f = OpenAt(entry);

        Fill(slot, f != NULL ? ReadEntry(entry, f) : NULL);
    }
    NxLog_Write(NX_LOG_VIDEO, "model %s waited for: %u us", entry->name, (unsigned)(NxPlatform_Micros() - start));
    return slot->data != NULL ? slot : NULL;
}

static void Expect(const Entry *entry, bool boss)
{
    Slot *slot = entry != NULL ? SlotFor(entry, boss, true) : NULL;

    if (slot == NULL || slot->data != NULL || slot->bad || sJob.thread != NULL)
        return;
    sJob.slot = slot;
    sJob.file = OpenAt(entry);
    if (sJob.file == NULL)
        return;
    SDL_AtomicSet(&sJob.done, 0);
    sJob.thread = SDL_CreateThread(Work, "models", NULL);
    if (sJob.thread == NULL)
        fclose(sJob.file);
}

static const Entry *CatchEntry(unsigned species)
{
    static const Entry *sFound[FE_GB_SPECIES_END];
    static uint8_t sKnown[FE_GB_SPECIES_END];
    static unsigned sOfGen = ~0u;
    char name[32];

    if (sOfGen != sEntriesGen)
    {
        memset(sKnown, 0, sizeof(sKnown));
        sOfGen = sEntriesGen;
    }
    if (species < FE_GB_SPECIES_END)
    {
        if (!sKnown[species])
        {
            snprintf(name, sizeof(name), "catch/%u", species);
            sFound[species] = Find(name);
            sKnown[species] = 1;
        }
        return sFound[species];
    }
    snprintf(name, sizeof(name), "catch/%u", species);
    return Find(name);
}

static const Entry *BossEntry(unsigned boss)
{
#define X(name) #name,
    static const char *const kNames[] = {NX_BOSSES(X)};
#undef X
    /* (Asked several times in every frame.) */
    static const Entry *sFound[NX_BOSS_COUNT];
    static unsigned sOfGen = ~0u;

    if (sOfGen != sEntriesGen)
    {
        for (unsigned i = 0; i < NX_BOSS_COUNT; i++)
        {
            char name[32];
            size_t n = (size_t)snprintf(name, sizeof(name), "boss/%s", kNames[i]);

            for (size_t k = 0; k < n; k++)
                name[k] = (char)tolower((unsigned char)name[k]);
            sFound[i] = Find(name);
        }
        sOfGen = sEntriesGen;
    }
    return boss < NX_BOSS_COUNT ? sFound[boss] : NULL;
}

bool NxBossModel_Exists(unsigned boss)
{
    return BossEntry(boss) != NULL;
}

const NxBossModel *NxBossModelFor(unsigned boss)
{
    const Slot *slot = Need(BossEntry(boss), true);

    return slot != NULL ? &slot->model.boss : NULL;
}

const NxCatchModel *NxCatchModelFor(unsigned species)
{
    sCatchInUse = NULL;
    sCatchInUse = Need(CatchEntry(species), false);
    return sCatchInUse != NULL ? &sCatchInUse->model.catchMon : NULL;
}

void NxModels_ExpectCatch(unsigned species)
{
    Expect(CatchEntry(species), false);
}

void NxModels_ExpectBoss(unsigned boss)
{
    Expect(BossEntry(boss), true);
}

/* ── The main boards' ─────────────────────────────────────────────────── */

bool NxSetModel_Load(unsigned kind, NxSetModel *model)
{
    static const char *const kNames[NX_SET_COUNT] = {
        "pond", "lotad", "gulpin", "sharpedo", "chikorita", "makuhita", "nuzleaf", "pikachu", "pichu", "spoink",
        "cyndaquil", "zigzagoon", "torchic", "treecko", "wailmer", "poochyena", "silcoon", "cascoon"};
    char name[32];
    size_t size = 0;
    Parts parts;
    const uint32_t *n;

    snprintf(name, sizeof(name), "table/%s", kNames[kind]);
#ifdef __SWITCH__
    /* The densest, with a share of their triangles. */
    {
        char lite[40];

        snprintf(lite, sizeof(lite), "%s.lite", name);
        if (Find(lite) != NULL)
            snprintf(name, sizeof(name), "table/%s.lite", kNames[kind]);
    }
#endif
    memset(model, 0, sizeof(*model));
    model->data = NxModels_Load(name, &size);
    if (model->data == NULL)
        return false;
    parts = (Parts){model->data, 0, size};
    n = Part(&parts, 10, 4);
    if (n != NULL)
    {
        model->vertexCount = n[0], model->poseCount = n[1], model->indexCount = n[2];
        model->weightCount = n[3], model->weightRows = n[4];
        memcpy(model->marks, n + 5, sizeof(model->marks));
        model->vertices = Part(&parts, (size_t)n[1] * n[0], sizeof(*model->vertices));
        model->weights = Part(&parts, (size_t)n[3] * n[4], 4);
        model->indices = Part(&parts, n[2], 4);
    }
    if (n == NULL || parts.at != size || !Indices(model->indices, n[2], n[0]))
    {
        Damaged(name, NX_PACK_GAME);
        NxSetModel_Free(model);
        return false;
    }
    return true;
}

void NxSetModel_Free(NxSetModel *model)
{
    free(model->data);
    memset(model, 0, sizeof(*model));
}

uint16_t *NxSetModels_Sheet(unsigned height)
{
    size_t size = 0;
    uint16_t *sheet = NxModels_Load("table/sheet", &size);

    if (sheet != NULL && size != (size_t)height * 1024 * 2)
    {
        free(sheet);
        sheet = NULL;
    }
    return sheet;
}
