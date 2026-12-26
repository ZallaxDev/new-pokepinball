/*
 * The game's data from the player's ROM: see nx_rom.h.
 *
 * game.pack: a Header, then the entries' bytes one after another.
 *   rom     the ROM's data: a count, {offset, size} each, then the bytes.
 *           All of it, used by this version or not, so that a later one does
 *           not have to ask for the ROM again.
 *   others  what is made from it once (NxRom_Add), as each reader wants it.
 * It is written as game.pack.tmp, checked, and only then given its name, so a
 * game.pack is always a whole one. The pictures are added later at its end,
 * and the header that counts them is written last: what is in the file after
 * the header's size is nothing yet. One of another ROM_ART_VERSION is made
 * again from its own rom entry; if there is no room for that beside it, its
 * pictures, which are made again too, go first (NxRom_Import).
 */
#include <errno.h>
#include <math.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <zlib.h>

#include "nx_platform.h"
#include "nx_rom.h"
#include "nx_sha1.h"
#include "nx_zip.h"
#include "fe_dex.h"
#include "nx_settings.h"
#include "nx_table.h"

#define PACK_FORMAT 1
/* ROM_ART_VERSION: a sum of all that decides what is made from the ROM and kept
 * in the pack (the Makefile's ROM_ART_SRCS). */
#include "rom_art_version.h"

#define PACK_ENTRIES 32
#define COPY_BLOCK (256 * 1024)
#define PICTURES_MB 53 /* what the pictures need, the Red and Blue tables' too, and a little more (check_room.sh) */
#define WORK (56.5f * 1024 * 1024) /* NxRom_Import's, in bytes written (NxRom_Write) */

typedef struct
{
    char name[24];
    uint64_t at, size;
    uint32_t crc, zero;
} Entry;

typedef struct
{
    char magic[8];
    uint32_t format, artVersion;
    uint32_t count, crc; /* crc: of this header, taken with 0 here */
    uint64_t size;       /* the whole file's */
    Entry entries[PACK_ENTRIES];
} Header;

static const char kMagic[] = "PINBALLR";

extern const NxRomRecipe gRomRecipe_data_rom_1, gRomRecipe_data_rom_2, gRomRecipe_data_sound_data,
    gRomRecipe_data_sound_data_2, gRomRecipe_src_data, gRomRecipe_src_m4a_tables;

/* In the ROM's order. */
static const NxRomRecipe *const kRecipes[] = {
    &gRomRecipe_data_rom_1,        &gRomRecipe_src_m4a_tables, &gRomRecipe_data_sound_data,
    &gRomRecipe_data_sound_data_2, &gRomRecipe_src_data,       &gRomRecipe_data_rom_2,
};
#define RECIPES (sizeof(kRecipes) / sizeof(kRecipes[0]))

static NxRomProblem sProblem;
static _Atomic bool sStop;
static _Atomic float sProgress;
static uint64_t sDone; /* of NxRom_Import's work: WORK */
static uint8_t *sRom;
static Header sPack; /* the one in use, or being written */
static bool sPacked; /* game.pack is there and good */
static FILE *sOut;   /* game.pack.tmp, being written; or game.pack, for the pictures */
static bool sOutFailed, sAdding;
static bool sAgain; /* made from the pack there is, which goes when the new one is whole */

/* For the player, and (in full) for the log. The first one counts. */
static bool Fail(NxRomError error, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static bool Fail(NxRomError error, const char *fmt, ...)
{
    char text[400];
    va_list args;

    if (sProblem.error != NX_ROM_FINE)
        return false;
    sProblem.error = error;
    /* (Beside the pack there is fits all but the pictures: NxRom_Import.) */
    sProblem.room = error == NX_ROM_SPACE && (sAdding || sAgain) ? PICTURES_MB : 0;
    va_start(args, fmt);
    vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    NxLog_Write(error == NX_ROM_STOPPED ? NX_LOG_INFO : NX_LOG_ERROR, "rom: %s", text);
    return false;
}

const NxRomProblem *NxRom_Problem(void)
{
    return &sProblem;
}

float NxRom_Progress(void)
{
    return sProgress;
}

void NxRom_AskStop(bool stop)
{
    sStop = stop;
}

static bool Stopped(void)
{
    if (sStop)
        Fail(NX_ROM_STOPPED, "stopped by the player");
    return sStop;
}

static void PackPath(char *path, size_t size, const char *suffix)
{
    snprintf(path, size, "%s/game.pack%s", NxPlatform_DataDir(), suffix);
}

/* ── The ROM ──────────────────────────────────────────────────────────── */

static void Hashed(float part)
{
    sProgress = NX_ROM_CHECKED * (.3f + .7f * part);
}

/* The player's file into sRom, if it is the game this was made from. */
static bool ReadRom(const char *path)
{
    static const char kSha1[] = "9fec81ce2c5df589e0371a0bf2f92a5fe8db730b";
    char inData[1024], hex[41];
    FILE *f = fopen(path, "rb");
    size_t got;
    bool more;

    if (f == NULL)
    {
        snprintf(inData, sizeof(inData), "%s/%s", NxPlatform_DataDir(), path);
        f = fopen(inData, "rb");
    }
    if (f == NULL)
        return Fail(NX_ROM_UNOPENED, "the ROM could not be opened (%s): %s", strerror(errno), path);
    got = fread(sRom, 1, NX_ROM_SIZE, f);
    more = got == NX_ROM_SIZE && fgetc(f) != EOF;
    if (ferror(f))
    {
        fclose(f);
        return Fail(NX_ROM_UNREAD, "the ROM could not be read to its end: %s", path);
    }
    if (got >= 4 && memcmp(sRom, "PK\3\4", 4) == 0)
    {
        static const char *const kExts[] = {".gba", NULL};
        NxZipResult zr = NxZip_ExtractRom(f, kExts, sRom, NX_ROM_SIZE, &got, &more);

        fclose(f);
        if (zr == NX_ZIP_UNREAD)
            return Fail(NX_ROM_UNREAD, "the ROM archive could not be read: %s", path);
        if (zr == NX_ZIP_NO_ROM)
            return Fail(NX_ROM_NOT_GAME, "no .gba file found inside this .zip archive");
        if (zr != NX_ZIP_OK)
            return Fail(NX_ROM_ZIP, "this .zip file could not be extracted: take the .gba file out of it");
    }
    else
    {
        fclose(f);
        if (got >= 4 && (memcmp(sRom, "7z\xBC\xAF", 4) == 0 || memcmp(sRom, "Rar!", 4) == 0))
            return Fail(NX_ROM_ZIP, "this file is compressed: take the .gba file out of it");
    }
    /* The GBA's header: the title at A0h, the game's code at ACh. */
    if (got < 0xC0 || memcmp(sRom + 0xA0, "POKEPIN R/S\0", 12) != 0)
        return Fail(NX_ROM_NOT_GAME, "this file is not Pokemon Pinball: Ruby & Sapphire");
    if (memcmp(sRom + 0xAC, "BPPE", 4) != 0)
    {
        for (int i = 0; i < 4; i++)
            sProblem.region[i] = sRom[0xAC + i] > ' ' && sRom[0xAC + i] < 127 ? (char)sRom[0xAC + i] : '?';
        return Fail(NX_ROM_REGION, "this is the game's version for another region (%.4s): the American one (BPPE) is needed",
                    sProblem.region);
    }
    sProblem.size = (uint32_t)got;
    if (got < NX_ROM_SIZE)
        return Fail(NX_ROM_CUT, "the ROM is cut short: %lu bytes of %lu", (unsigned long)got, (unsigned long)NX_ROM_SIZE);
    if (more)
        return Fail(NX_ROM_LONG, "the ROM is longer than the original: this one has been changed");
    NxSha1_Hex(sRom, NX_ROM_SIZE, hex, Hashed);
    if (strcmp(hex, kSha1) != 0)
        return Fail(NX_ROM_CHANGED, "the ROM is not an exact copy of the original: it is damaged or has been changed (SHA-1 %s)", hex);
    /* Only what game.pack keeps, so that nothing made from the ROM now can
     * depend on what will not be there when it is made again. */
    {
        uint32_t at = 0;

        for (unsigned i = 0; i < RECIPES; i++)
        {
            memset(sRom + at, 0, kRecipes[i]->rom - at);
            at = kRecipes[i]->rom + kRecipes[i]->size;
        }
        memset(sRom + at, 0, NX_ROM_SIZE - at);
    }
    return true;
}

static void FillGame(void)
{
    for (unsigned r = 0; r < RECIPES; r++)
        for (uint32_t p = 0; p < kRecipes[r]->parts; p++)
        {
            const NxRomPart *part = &kRecipes[r]->part[p];

            for (uint32_t i = 0; i < part->count; i++)
                memcpy(part->data + part->runs[i].at, sRom + part->runs[i].rom, part->runs[i].size);
        }
}

/* ── Reading game.pack ────────────────────────────────────────────────── */

static uint32_t HeaderCrc(const Header *header)
{
    Header copy = *header;

    copy.crc = 0;
    return (uint32_t)crc32(0, (const Bytef *)&copy, sizeof(copy));
}

static bool CheckEntry(FILE *f, const Entry *entry);

/* A header cut half way as it was written over (the pictures' does it, on a
 * disk that writes less than all of it at once): the ROM's entry, its first, is
 * the same in the old one and the new one, and has its own sum. With it alone,
 * as another version's, all is made again and the ROM is not asked for. */
static bool OnlyRom(FILE *f)
{
    static const char kRom[sizeof(sPack.entries[0].name)] = "rom";
    const Entry *rom = &sPack.entries[0];

    if (memcmp(rom->name, kRom, sizeof(kRom)) != 0 || rom->at != sizeof(sPack) || rom->size > 2 * NX_ROM_SIZE || !CheckEntry(f, rom))
        return false;
    NxLog_Write(NX_LOG_INFO, "rom: game.pack's header was cut half way: the ROM's data in it is good");
    sPack.artVersion = 0;
    sPack.count = 1;
    sPack.size = rom->at + rom->size;
    return true;
}

/* The file's header into sPack, if it is a whole pack of this format. */
static bool ReadHeader(FILE *f)
{
    long size;

    if (fread(&sPack, sizeof(sPack), 1, f) != 1 || memcmp(sPack.magic, kMagic, sizeof(sPack.magic)) != 0
        || sPack.format != PACK_FORMAT || (sPack.crc != HeaderCrc(&sPack) && !OnlyRom(f)) || sPack.count > PACK_ENTRIES
        || fseek(f, 0, SEEK_END) != 0 || (size = ftell(f)) < 0 || (uint64_t)size < sPack.size)
        return false;
    for (uint32_t i = 0; i < sPack.count; i++)
        if (sPack.entries[i].at > sPack.size || sPack.entries[i].size > sPack.size - sPack.entries[i].at)
            return false;
    return true;
}

static const Entry *Find(const char *name)
{
    for (uint32_t i = 0; i < sPack.count; i++)
        if (strncmp(sPack.entries[i].name, name, sizeof(sPack.entries[i].name)) == 0)
            return &sPack.entries[i];
    return NULL;
}

FILE *NxRom_Open(const char *name)
{
    const Entry *entry = sPacked ? Find(name) : NULL;
    char path[640];
    FILE *f;

    if (entry == NULL)
        return NULL;
    PackPath(path, sizeof(path), "");
    f = fopen(path, "rb");
    if (f != NULL && fseek(f, (long)entry->at, SEEK_SET) != 0)
    {
        fclose(f);
        f = NULL;
    }
    return f;
}

/* An entry's bytes against its checksum, without keeping them. */
static bool CheckEntry(FILE *f, const Entry *entry)
{
    uint8_t *block = malloc(COPY_BLOCK);
    uint32_t crc = 0;
    bool good = block != NULL && entry != NULL && fseek(f, (long)entry->at, SEEK_SET) == 0;

    for (uint64_t left = good ? entry->size : 0; good && left > 0;)
    {
        size_t n = left < COPY_BLOCK ? (size_t)left : COPY_BLOCK;

        good = fread(block, 1, n, f) == n;
        crc = (uint32_t)crc32(crc, block, (uInt)n);
        left -= n;
    }
    free(block);
    return good && crc == entry->crc;
}

/* A whole pack: its header into sPack, and every entry right. */
static bool CheckPack(const char *path)
{
    FILE *f = fopen(path, "rb");
    bool good = f != NULL && ReadHeader(f);

    for (uint32_t i = 0; good && i < sPack.count; i++)
        good = CheckEntry(f, &sPack.entries[i]);
    if (f != NULL)
        fclose(f);
    return good;
}

/* Why the last NxRom_Load gave nothing, when it was not that the pack is bad. */
static NxRomError sLoadProblem;

static const char *LoadProblem(void)
{
    return sLoadProblem == NX_ROM_PACK ? "game.pack could not be opened" : "not enough memory for the game's data";
}

void *NxRom_Load(const char *name, size_t *size)
{
    const Entry *entry = Find(name);
    FILE *f = NULL;
    uint8_t *data = NULL;
    long written = -1;

    sLoadProblem = NX_ROM_FINE;
    if (sOut != NULL)
        written = ftell(sOut);
    /* While importing, what is already written: from the same file, as the
     * Switch does not open one for reading that is open for writing. */
    if (entry == NULL)
        NxLog_Write(NX_LOG_ERROR, "rom: game.pack has no %s", name);
    else if (sOut == NULL && (f = NxRom_Open(name)) == NULL)
        sLoadProblem = NX_ROM_PACK;
    else if ((data = malloc(entry->size)) == NULL)
        sLoadProblem = NX_ROM_MEMORY;
    else if (sOut != NULL && fseek(sOut, (long)entry->at, SEEK_SET) == 0)
        f = sOut;
    if (data != NULL
        && (f == NULL || fread(data, 1, entry->size, f) != entry->size
            || crc32(0, data, (uInt)entry->size) != entry->crc))
    {
        NxLog_Write(NX_LOG_ERROR, "rom: game.pack's %s is damaged", name);
        free(data);
        data = NULL;
    }
    if (f != NULL && f != sOut)
        fclose(f);
    /* (Not its end: an older pack's may go further.) */
    if (sOut != NULL && (written < 0 || fseek(sOut, written, SEEK_SET) != 0))
        sOutFailed = true;
    if (data != NULL)
        *size = entry->size;
    return data;
}

void NxRom_LoadFailed(void)
{
    char path[640];
    FILE *f;

    if (sLoadProblem != NX_ROM_FINE)
        NxPlatform_Fatal(LoadProblem());
    PackPath(path, sizeof(path), "");
    if (sOut != NULL) /* (the Switch opens it for writing only once) */
        fclose(sOut);
    sOut = NULL;
    if (sPacked && (f = fopen(path, "r+b")) != NULL)
    {
        sPack.artVersion = 0;
        sPack.crc = HeaderCrc(&sPack);
        fwrite(&sPack, sizeof(sPack), 1, f);
        fclose(f);
    }
    NxPlatform_Fatal("the game's data (game.pack) was damaged. Start the game again: it will be mended, or the ROM "
                     "asked for");
}

/* sRom from the pack's rom entry. */
static bool UnpackRom(void)
{
    size_t size, at;
    uint8_t *data = NxRom_Load("rom", &size);
    uint32_t count, range[2];
    bool good = data != NULL && size >= 4;

    if (good)
    {
        memcpy(&count, data, 4);
        good = count <= 64 && size >= 4 + (size_t)count * 8;
        at = 4 + (size_t)count * 8;
        for (uint32_t i = 0; good && i < count; i++)
        {
            memcpy(range, data + 4 + i * 8, 8);
            good = range[0] <= NX_ROM_SIZE && range[1] <= NX_ROM_SIZE - range[0] && range[1] <= size - at;
            if (good)
                memcpy(sRom + range[0], data + at, range[1]);
            at += range[1];
        }
    }
    free(data);
    return good;
}

/* ── Writing it ───────────────────────────────────────────────────────── */

const uint8_t *NxRom_Data(void)
{
    return sRom;
}

static bool WriteOut(const void *data, size_t size)
{
    if (!sOutFailed && Stopped())
        sOutFailed = true;
    if (!sOutFailed && fwrite(data, 1, size, sOut) != size)
    {
        sOutFailed = true;
        Fail(NX_ROM_SPACE, "the game's data could not be saved in %s: %s", NxPlatform_DataDir(), strerror(errno));
    }
    return !sOutFailed;
}

static bool StartPack(void)
{
    char path[640];

    PackPath(path, sizeof(path), ".tmp");
    memset(&sPack, 0, sizeof(sPack));
    sOutFailed = false;
    sOut = fopen(path, "w+b");
    if (sOut == NULL)
        return Fail(errno == ENOSPC ? NX_ROM_SPACE : NX_ROM_FOLDER, "%s could not be written: %s", path, strerror(errno));
    /* (Zeros for now: a file left here half written has no header.) */
    sPack.size = sizeof(sPack);
    return WriteOut(&(Header){0}, sizeof(Header));
}

bool NxRom_Begin(const char *name)
{
    Entry *entry = &sPack.entries[sPack.count];

    if (sOut == NULL || sPack.count == PACK_ENTRIES)
        return false;
    memset(entry, 0, sizeof(*entry));
    snprintf(entry->name, sizeof(entry->name), "%s", name);
    entry->at = sPack.size;
    return !sOutFailed;
}

bool NxRom_Write(const void *data, size_t size)
{
    Entry *entry = &sPack.entries[sPack.count];

    if (!WriteOut(data, size))
        return false;
    entry->crc = (uint32_t)crc32(entry->crc, data, (uInt)size);
    entry->size += size;
    /* (The tables' take as long to make as eight times their bytes.) */
    sDone += strcmp(entry->name, "tables") == 0 ? size * 8 : size;
    if (!sAdding)
        sProgress = fminf(1, NX_ROM_CHECKED + (1 - NX_ROM_CHECKED) * ((float)sDone / WORK));
    return true;
}

bool NxRom_End(void)
{
    const Entry *entry = &sPack.entries[sPack.count++];

    NxLog_Write(NX_LOG_INFO, "rom: %s, %lu KiB", entry->name, (unsigned long)(entry->size >> 10));
    sPack.size += entry->size;
    return !sOutFailed;
}

bool NxRom_Add(const char *name, const void *data, size_t size)
{
    return NxRom_Begin(name) && NxRom_Write(data, size) && NxRom_End();
}

static bool AddRom(void)
{
    uint32_t count = RECIPES;

    if (!NxRom_Begin("rom") || !NxRom_Write(&count, 4))
        return false;
    for (unsigned i = 0; i < RECIPES; i++)
        if (!NxRom_Write((uint32_t[2]){kRecipes[i]->rom, kRecipes[i]->size}, 8))
            return false;
    for (unsigned i = 0; i < RECIPES; i++)
        if (!NxRom_Write(sRom + kRecipes[i]->rom, kRecipes[i]->size))
            return false;
    return NxRom_End();
}

static void DropRom(void)
{
    free(sRom);
    sRom = NULL;
}

/* (room.pack: a moment of the Ruby board for the collection, nx_room.h.) */
static const char *const kPictures[] = {"intro.pack", "boards.pack", "room.pack"};

/* sPack cut from the first of them there: all are made again. */
static void ForgetPictures(void)
{
    for (int i = 0; i < 3; i++)
    {
        const Entry *entry = Find(kPictures[i]);

        if (entry != NULL)
        {
            sPack.size = entry->at;
            sPack.count = (uint32_t)(entry - sPack.entries);
            return;
        }
    }
}

/* game.pack without what its header does not count, and without its pictures
 * too if `pictures`. It needs no room, and cut at any moment it is still a good
 * pack: the header that does not count them is on the disk before they go.
 * Returns the bytes freed. */
static uint64_t Trim(bool pictures)
{
    char path[640];
    FILE *f;
    long size;
    uint64_t before;
    bool good;

    PackPath(path, sizeof(path), "");
    if ((f = fopen(path, "r+b")) == NULL)
        return 0;
    good = ReadHeader(f) && fseek(f, 0, SEEK_END) == 0 && (size = ftell(f)) > 0;
    before = sPack.size;
    if (good && pictures)
        ForgetPictures();
    if (good && sPack.size != before)
    {
        sPack.crc = HeaderCrc(&sPack);
        /* (Its first bytes alone, the entries as they are: they go to the disk at once or not at all.) */
        good = fseek(f, 0, SEEK_SET) == 0 && fwrite(&sPack, offsetof(Header, entries), 1, f) == 1 && fflush(f) == 0 && fsync(fileno(f)) == 0;
    }
    good = good && (uint64_t)size > sPack.size && ftruncate(fileno(f), (off_t)sPack.size) == 0;
    fclose(f);
    return good ? (uint64_t)size - sPack.size : 0;
}

/* An import that did not go well: nothing of it left. */
static bool Abandon(void)
{
    char temporary[640];

    if (sOut != NULL)
        fclose(sOut);
    sOut = NULL;
    if (sAdding)
        Trim(false); /* the pictures half written */
    else
    {
        PackPath(temporary, sizeof(temporary), ".tmp");
        remove(temporary);
    }
    sAdding = false;
    DropRom();
    return Fail(NX_ROM_FAILED, "the ROM could not be imported: not enough memory?");
}

/* What the player's file system has been given, on the disk. */
static bool Flushed(void)
{
    return fflush(sOut) == 0 && fsync(fileno(sOut)) == 0;
}

static void CloseHeader(void)
{
    memcpy(sPack.magic, kMagic, sizeof(sPack.magic));
    sPack.format = PACK_FORMAT;
    sPack.artVersion = ROM_ART_VERSION;
    sPack.crc = HeaderCrc(&sPack);
}

static bool sRemake; /* the pictures there are, whatever they are like: NxRom_RemakePictures */

bool NxRom_Finish(void)
{
    char temporary[640], path[640];
    bool good = !sOutFailed;

    if (sOut == NULL)
        return false;
    PackPath(temporary, sizeof(temporary), ".tmp");
    PackPath(path, sizeof(path), "");
    CloseHeader();
    /* On the disk before it gets its name (or, the pictures, before the header
     * that says they are there), or a power cut could leave the name with
     * nothing behind it. */
    if (sAdding)
    {
        good = good && Flushed();
        for (uint32_t i = 0; good && i < sPack.count; i++)
            good = CheckEntry(sOut, &sPack.entries[i]);
    }
    good = good && fseek(sOut, 0, SEEK_SET) == 0 && WriteOut(&sPack, sizeof(sPack)) && Flushed();
    good = fclose(sOut) == 0 && good;
    sOut = NULL;
    good = good && (sAdding || CheckPack(temporary));
    if (!good)
    {
        Fail(NX_ROM_SPACE, "the game's data could not be saved in %s: is the disk full?", NxPlatform_DataDir());
        return Abandon();
    }
    if (sAdding)
        sRemake = false;
    else
    {
#ifdef __SWITCH__
        remove(path); /* its rename does not replace */
#endif
        if (rename(temporary, path) != 0)
        {
            /* (Whole under its other name: LoadPack finds it there.) */
            Fail(NX_ROM_FOLDER, "%s could not be written: %s", path, strerror(errno));
            DropRom();
            return false;
        }
    }
    sAdding = false;
    DropRom();
    sPacked = true;
    NxLog_Write(NX_LOG_INFO, "rom: imported, %s is ready (%lu KiB)", path, (unsigned long)(sPack.size >> 10));
    return true;
}

/* ── Starting ─────────────────────────────────────────────────────────── */

static bool NewRom(void)
{
    DropRom();
    sRom = calloc(1, NX_ROM_SIZE);
    return sRom != NULL || Fail(NX_ROM_MEMORY, "not enough memory");
}

/* sPack and sRom from the game.pack there is. */
static bool Unpack(void)
{
    char path[640];
    FILE *f;

    PackPath(path, sizeof(path), "");
    f = fopen(path, "rb");
    sPacked = f != NULL && ReadHeader(f);
    if (f != NULL)
        fclose(f);
    if (!sPacked || UnpackRom())
        return sPacked;
    sPacked = false;
    return sLoadProblem != NX_ROM_FINE ? Fail(sLoadProblem, "%s", LoadProblem()) : false;
}

/* The pictures come last and nothing else needs them: without them if one is
 * missing or damaged. (Their readers take them in pieces and check nothing.) */
static bool KeepPictures(void)
{
    char path[640];
    FILE *f;
    bool good;

    PackPath(path, sizeof(path), "");
    f = fopen(path, "rb");
    good = f != NULL && !sRemake;
    for (int i = 0; good && i < 3; i++)
        good = CheckEntry(f, Find(kPictures[i]));
    if (f != NULL)
        fclose(f);
    if (!good)
        ForgetPictures();
    return good;
}

/* Opened from the Switch's album: not enough memory, for the pictures that are
 * made and kept, nor to play with all of the effects. */
static bool WholeMemory(void)
{
    return !gNxLowMemory
        || Fail(NX_ROM_APPLET, "opened from the album, without all of the console's memory: open the homebrew menu "
                               "through a game (holding R)");
}

static NxRomState LoadPack(void)
{
    char path[640], temporary[640];
    FILE *f;
    bool found;
    int refused;
    NxRomState state;
    uint64_t start = NxPlatform_Micros();

    sProblem = (NxRomProblem){0};
    if (!NewRom())
        return NX_ROM_PROBLEM;
    PackPath(path, sizeof(path), "");
    PackPath(temporary, sizeof(temporary), ".tmp");
    f = fopen(path, "rb");
    refused = f == NULL ? errno : 0;
    /* Whole but for its name: cut between the remove and the rename that the
     * Switch needs (NxRom_Finish). */
    if (f == NULL && refused == ENOENT && CheckPack(temporary) && rename(temporary, path) == 0)
        f = fopen(path, "rb");
    else if (f == NULL && refused != ENOENT)
    {
        Fail(NX_ROM_PACK, "%s could not be opened: %s", path, strerror(refused));
        DropRom();
        return NX_ROM_PROBLEM;
    }
    if (remove(temporary) == 0)
        NxLog_Write(NX_LOG_INFO, "rom: an import was cut short, its file is removed");
    found = f != NULL;
    if (found)
        fclose(f);
    if (!Unpack())
    {
        DropRom();
        if (sProblem.error != NX_ROM_FINE)
            return NX_ROM_PROBLEM;
        if (found)
            NxLog_Write(NX_LOG_INFO, "rom: game.pack is damaged or of another format: the ROM is needed again");
        return found ? NX_ROM_DAMAGED : NX_ROM_NEEDED;
    }
    if (sPack.artVersion != ROM_ART_VERSION)
    {
        NxLog_Write(NX_LOG_INFO, "rom: game.pack is another version's or its art is damaged: the art is made again");
        state = NX_ROM_AGAIN;
    }
    else
    {
        bool made = Find("boards.pack") != NULL;

        state = KeepPictures() ? NX_ROM_READY : NX_ROM_PICTURES;
        if (state == NX_ROM_PICTURES)
            NxLog_Write(NX_LOG_INFO, "rom: game.pack has %s", made ? "a damaged picture: they are made again" : "no pictures yet");
        FillGame();
        NxLog_Write(NX_LOG_INFO, "rom: the game's data from %s, %.0f ms", path, (NxPlatform_Micros() - start) / 1e3);
    }
    DropRom();
    return state;
}

NxRomState NxRom_LoadPack(void)
{
    /* At every start, before anything is read or asked. */
    sProblem = (NxRomProblem){0};
    return WholeMemory() ? LoadPack() : NX_ROM_PROBLEM;
}

static bool Import(const char *romPath)
{
    sProblem = (NxRomProblem){0};
    sProgress = 0;
    sDone = 0;
    if (!WholeMemory() || !NewRom() || !(romPath != NULL ? ReadRom(romPath) : Unpack()) || Stopped())
        return Abandon();
    sPacked = false;
    sProgress = NX_ROM_CHECKED;
    NxLog_Write(NX_LOG_INFO, "rom: the ROM is good, importing it");
    FillGame();
    if (!StartPack() || !AddRom() || !NxTable_Import(sRom) || !FeDex_Import(sRom) || Stopped())
        return Abandon();
    if (!NxRom_Finish())
        return false;
    sProgress = 1;
    return true;
}

bool NxRom_Import(const char *romPath)
{
    uint64_t freed;
    bool good;

    sAgain = romPath == NULL;
    good = Import(romPath);
    /* A full disk, and the game that was updated could not be played. */
    if (!good && sAgain && sProblem.error == NX_ROM_SPACE && (freed = Trim(true)) > 0)
    {
        NxLog_Write(NX_LOG_INFO, "rom: the old pictures make room, %lu KiB, and it is tried again", (unsigned long)(freed >> 10));
        good = Import(NULL);
    }
    sAgain = false;
    return good;
}

/* Whether there is room for the Game Boy tables' pictures: the new ones are written over
 * those there are, which are not lost for a full disk. */
static bool Room(void)
{
    static const uint8_t kNothing[1 << 16];
    char path[640];
    FILE *f;
    bool good;

    PackPath(path, sizeof(path), ".room");
    f = fopen(path, "wb");
    good = f != NULL;
    for (int i = 0; good && i < 160; i++) /* 10 MB; the Red and Blue tables' two have 8.8 */
        good = fwrite(kNothing, 1, sizeof(kNothing), f) == sizeof(kNothing);
    if (f != NULL)
        good = fclose(f) == 0 && good;
    remove(path);
    return good;
}

bool NxRom_RemakePictures(void)
{
    /* The Red table's is the boards' first (bridge/nx_rom_record.c). */
    char head[8 + 32] = "";
    FILE *f = NxRom_Open("boards.pack");

    if (f == NULL)
        return false;
    sRemake = fread(head, 1, sizeof(head), f) != sizeof(head) || strncmp(head + 8, "board_red", 32) != 0;
    fclose(f);
    if (sRemake && !Room())
    {
        NxLog_Write(NX_LOG_INFO, "rom: no room for the Red table's picture: left for another day");
        sRemake = false;
    }
    if (sRemake)
        NxLog_Write(NX_LOG_INFO, "rom: the Red table's picture can be made now: the pictures are made again");
    return sRemake;
}

bool NxRom_AddPictures(void)
{
    char path[640];

    sProblem = (NxRomProblem){0};
    sStop = false;
    sAdding = true;
    if (!WholeMemory() || !NewRom() || !Unpack())
        return Abandon();
    KeepPictures();
    PackPath(path, sizeof(path), "");
    sOutFailed = false;
    sOut = fopen(path, "r+b");
    if (sOut == NULL || fseek(sOut, (long)sPack.size, SEEK_SET) != 0)
    {
        Fail(NX_ROM_FOLDER, "%s could not be written: %s", path, strerror(errno));
        return Abandon();
    }
    return true;
}

void NxRom_DropPictures(void)
{
    Abandon();
}
