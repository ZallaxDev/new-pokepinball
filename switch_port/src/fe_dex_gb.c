/*
 * The 151 of the Game Boy's Pokémon Pinball for the Pokédex (fe_dex_gb.h).
 *
 * Everything shown comes from the player's ROM when it is given: nothing of
 * it is in this file but where it is, named as pret/pokepinball does.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fe_dex.h"
#include "fe_dex_gb.h"
#include "nx_platform.h"

#define ROM_SIZE 0x100000
#define AT(bank, address) ((bank) * 0x4000 + ((address) & 0x3fff))
#define MON_DEX_NAMES AT(0x0a, 0x5892)      /* 10 letters and a 0 each */
#define MON_SPECIES AT(0x0a, 0x5f0f)        /* the category of each */
#define MON_SPECIES_NAMES AT(0x0a, 0x5fa6)  /* 11 letters of two bytes and a 0 each */
#define MON_ATTRIBUTES AT(0x0a, 0x685d)     /* number, height and weight, as text */
#define DESCRIPTIONS AT(0x0b, 0x4002)       /* pointers in its bank */
#define PIC_POINTERS AT(0x04, 0x6b50)       /* address and bank: the picture, then its shape */
#define PIC_MAP_POINTERS AT(0x04, 0x6d15)   /* the palette of each tile, 6 or 7 */
#define PIC_PALETTE_POINTERS AT(0x04, 0x6eda) /* those two */
#define CATEGORIES 97
#define ATTRIBUTES_SIZE 15
#define TILES 24 /* 6 x 4 */
#define TILES_SIZE (TILES * 16)

enum
{
    SEEN = 1 << 0,
    CAUGHT = 1 << 1,
};

typedef struct
{
    char number[4], name[16], category[16], text[192];
    uint8_t tiles[2][TILES_SIZE], map[TILES];
    uint16_t palettes[2][4];
} Mon;

static Mon *sMons;
static FeDexEntry sEntries[FE_DEX_GB_COUNT];
static uint8_t sFlags[FE_DEX_GB_COUNT];

static struct
{
    bool shown, reading;
    int selected, wait;
} sList;

/* ---------- the ROM ---------- */

/* Adds one of the ROM's letters as UTF-8. (As its font draws them: pokepinball's
 * charmap.asm has the two signs the other way round.) */
static void Add(char *out, size_t size, uint8_t c)
{
    static const struct
    {
        uint8_t code;
        const char *utf8;
    } kOwn[] = {{0x24, "♀"}, {0x40, "é"}, {0x5c, "♂"}, {0x60, "’"}};
    char plain[2] = {(char)c, 0};
    const char *s = plain;

    for (size_t i = 0; i < sizeof(kOwn) / sizeof(kOwn[0]); i++)
        if (c == kOwn[i].code)
            s = kOwn[i].utf8;
    if (strlen(out) + strlen(s) < size)
        strcat(out, s);
}

static bool Capital(char c) { return c >= 'A' && c <= 'Z'; }

/* A name in capitals as names are written: MR.MIME, Mr. Mime. */
static void Title(char *out, size_t size, const char *in)
{
    char before = ' ';

    out[0] = 0;
    for (; *in != 0; before = *in++)
    {
        if (before == '.' && *in != ' ')
            Add(out, size, ' '), before = ' ';
        Add(out, size, (uint8_t)(Capital(*in) && before != ' ' ? *in + 32 : *in));
    }
}

/* Letters up to a 0, at most count, without the spaces that fill them. */
static void Letters(char *out, size_t size, const uint8_t *in, int count)
{
    char raw[16] = "";
    int n = 0;

    while (n < count && n < (int)sizeof(raw) - 1 && in[n] != 0)
        raw[n] = (char)in[n], n++;
    while (n > 0 && raw[n - 1] == ' ')
        n--;
    raw[n] = 0;
    Title(out, size, raw);
}

/* The category: ten letters at most, so some of the game's are run together. */
static void Category(char *out, size_t size, const uint8_t *in)
{
    static const char *const kWhole[][2] = {
        {"Tinyturtle", "Tiny Turtle"}, {"Poisonmoth", "Poison Moth"}, {"Scratchcat", "Scratch Cat"},
        {"Hermitcrab", "Hermit Crab"}, {"Triplebird", "Triple Bird"}, {"Bonekeeper", "Bone Keeper"},
        {"Starshape", "Star Shape"},   {"Humanshape", "Human Shape"}, {"Stagbeetle", "Stag Beetle"},
        {"New Specie", "New Species"},
    };
    uint8_t letters[11];

    for (int i = 0; i < 11; i++)
        letters[i] = in[i * 2] == 0x82 ? (uint8_t)(in[i * 2 + 1] - 0x1f) : ' ';
    Letters(out, size, letters, 11);
    for (size_t i = 0; i < sizeof(kWhole) / sizeof(kWhole[0]); i++)
        if (strcmp(out, kWhole[i][0]) == 0)
            snprintf(out, size, "%s", kWhole[i][1]);
}

/* The entry as a paragraph: its lines joined (a word broken by a hyphen made
 * whole; 10000-volt keeps it) and its words in capitals as words are written. */
static void Prose(char *out, size_t size, const uint8_t *in, const uint8_t *end)
{
    uint8_t raw[256];
    int n = 0;

    for (; in < end && *in != 0 && n < (int)sizeof(raw) - 1; in++)
    {
        if (*in != 0x0d)
            raw[n++] = *in;
        else if (n > 1 && raw[n - 1] == '-')
            n -= raw[n - 2] < '0' || raw[n - 2] > '9';
        else if (n > 0 && raw[n - 1] != ' ')
            raw[n++] = ' ';
    }
    out[0] = 0;
    for (int i = 0, k; i < n; i = k)
    {
        static const char *const kKeep[] = {"DNA", "PSI", "KO"};
        bool keep;

        for (k = i; k < n && (Capital((char)raw[k]) || raw[k] == 0x40); k++)
            ;
        keep = k - i < 2;
        for (size_t w = 0; w < sizeof(kKeep) / sizeof(kKeep[0]); w++)
            keep |= (size_t)(k - i) == strlen(kKeep[w]) && memcmp(&raw[i], kKeep[w], strlen(kKeep[w])) == 0;
        if (k == i)
            k++;
        for (int j = i; j < k; j++)
            Add(out, size, (uint8_t)(!keep && j > i && raw[j] != 0x40 ? raw[j] + 32 : raw[j]));
    }
}

static int Digits(const uint8_t *in, int count)
{
    int value = 0;

    for (int i = 0; i < count; i++)
        if (in[i] >= '0' && in[i] <= '9')
            value = value * 10 + in[i] - '0';
    return value;
}

/* What an address and bank of a table points at, with size bytes there; NULL if it cannot be. */
static const uint8_t *Far(const uint8_t *rom, int table, int index, int size)
{
    const uint8_t *p = &rom[table + index * 3];
    int at = AT(p[2], p[0] | p[1] << 8);

    return at + size <= ROM_SIZE ? &rom[at] : NULL;
}

static bool Read(const uint8_t *rom, int index, Mon *mon, FeDexEntry *entry)
{
    const uint8_t *facts = &rom[MON_ATTRIBUTES + index * ATTRIBUTES_SIZE], *text, *pic, *map, *palettes;
    int category = rom[MON_SPECIES + index];

    if (Digits(facts, 3) != index + 1 || category >= CATEGORIES)
        return false;
    snprintf(mon->number, sizeof(mon->number), "%03d", index + 1);
    Letters(mon->name, sizeof(mon->name), &rom[MON_DEX_NAMES + index * 11], 10);
    Category(mon->category, sizeof(mon->category), &rom[MON_SPECIES_NAMES + category * 23]);
    text = &rom[DESCRIPTIONS + index * 2];
    Prose(mon->text, sizeof(mon->text), &rom[AT(0x0b, text[0] | text[1] << 8)], &rom[AT(0x0c, 0)]);
    /* Feet, a mark that has the ten of the inches or not, inches; pounds,
     * and a unit with a decimal point before the last figure or not. */
    *entry = (FeDexEntry){mon->name, mon->category, mon->number, Digits(facts + 4, 2),
                          (facts[6] == 0x70 ? 10 : 0) + Digits(facts + 7, 1),
                          Digits(facts + 9, 4) * (facts[14] == 0xfc ? 1 : 10), mon->text};

    pic = Far(rom, PIC_POINTERS, index, 2 * TILES_SIZE);
    map = Far(rom, PIC_MAP_POINTERS, index, TILES);
    palettes = Far(rom, PIC_PALETTE_POINTERS, index, 16);
    if (pic == NULL || map == NULL || palettes == NULL)
        return false;
    memcpy(mon->tiles, pic, sizeof(mon->tiles));
    memcpy(mon->map, map, sizeof(mon->map));
    for (int i = 0; i < 8; i++)
        mon->palettes[i / 4][i % 4] = (uint16_t)(palettes[i * 2] | palettes[i * 2 + 1] << 8);
    return true;
}

bool FeDexGb_SetRom(const uint8_t *rom, size_t size)
{
    bool good = rom != NULL && size == ROM_SIZE;

    free(sMons);
    sMons = good ? calloc(FE_DEX_GB_COUNT, sizeof(*sMons)) : NULL;
    good = sMons != NULL;
    for (int i = 0; good && i < FE_DEX_GB_COUNT; i++)
        good = Read(rom, i, &sMons[i], &sEntries[i]);
    if (good)
        return true;
    free(sMons);
    sMons = NULL;
    memset(&sList, 0, sizeof(sList));
    return false;
}

void FeDexGb_SetFlags(const uint8_t *flags)
{
    if (flags != NULL)
        memcpy(sFlags, flags, sizeof(sFlags));
    else
        memset(sFlags, 0, sizeof(sFlags));
    if (sList.selected >= FeDexGb_Count())
        sList.selected = FeDexGb_Count() - 1;
    if (!(sFlags[sList.selected] & CAUGHT))
        sList.reading = false;
}

/* PINBALL_GB_DEX and PINBALL_GB_DEX_FLAGS. */
static void Try(void)
{
    const char *path = getenv("PINBALL_GB_DEX"), *known = getenv("PINBALL_GB_DEX_FLAGS");
    uint8_t *rom, flags[FE_DEX_GB_COUNT];
    FILE *file;

    if (path == NULL || sMons != NULL)
        return;
    rom = malloc(ROM_SIZE + 1);
    file = fopen(path, "rb");
    if (rom == NULL || file == NULL || !FeDexGb_SetRom(rom, fread(rom, 1, ROM_SIZE + 1, file)))
        NxLog_Write(NX_LOG_ERROR, "PINBALL_GB_DEX: %s is not the Game Boy's Pokémon Pinball", path);
    if (file != NULL)
        fclose(file);
    free(rom);
    if (known == NULL)
        return;
    file = NULL;
    for (int i = 0; i < FE_DEX_GB_COUNT; i++)
        flags[i] = strcmp(known, "all") == 0 ? SEEN | CAUGHT : strcmp(known, "some") != 0 ? 0 : (i * 7) % 5 < 2 ? SEEN | CAUGHT : (i * 7) % 5 == 2 ? SEEN : 0;
    if (strcmp(known, "all") != 0 && strcmp(known, "some") != 0 && strcmp(known, "none") != 0
        && ((file = fopen(known, "rb")) == NULL || fread(flags, 1, sizeof(flags), file) != sizeof(flags)))
        NxLog_Write(NX_LOG_ERROR, "PINBALL_GB_DEX_FLAGS: %s has not 151 bytes", known);
    if (file != NULL)
        fclose(file);
    FeDexGb_SetFlags(flags);
}

/* ---------- for the screen ---------- */

bool FeDexGb_Available(void)
{
    static bool sTried;

    if (!sTried)
        sTried = true, Try();
    return sMons != NULL;
}

int FeDexGb_Count(void)
{
    return sFlags[FE_DEX_GB_COUNT - 1] != 0 ? FE_DEX_GB_COUNT : FE_DEX_GB_COUNT - 1;
}

uint8_t FeDexGb_Flags(int index)
{
    return index >= 0 && index < FE_DEX_GB_COUNT ? sFlags[index] : 0;
}

const FeDexEntry *FeDexGb_Entry(int index)
{
    static const FeDexEntry kNone = {"", "", "", 0, 0, 0, ""};

    return sMons != NULL && index >= 0 && index < FE_DEX_GB_COUNT ? &sEntries[index] : &kNone;
}

void FeDexGb_Portrait(int index, bool shape, uint8_t rgba[48 * 32 * 4])
{
    const Mon *mon = &sMons[index];

    for (int y = 0; y < 32; y++)
        for (int x = 0; x < 48; x++)
        {
            /* (The game's own black frame, a pixel wide, left out.) */
            int px = x < 1 ? 1 : x > 46 ? 46 : x, py = y < 1 ? 1 : y > 30 ? 30 : y;
            int tile = py / 8 * 6 + px / 8, bit = 7 - px % 8;
            const uint8_t *row = &mon->tiles[shape][tile * 16 + py % 8 * 2];
            int c = (row[0] >> bit & 1) | (row[1] >> bit & 1) << 1;
            uint16_t v = shape ? 0 : mon->palettes[mon->map[tile] & 1][c];
            uint8_t *p = &rgba[(y * 48 + x) * 4];

            p[0] = (uint8_t)((v & 31) * 255 / 31);
            p[1] = (uint8_t)((v >> 5 & 31) * 255 / 31);
            p[2] = (uint8_t)((v >> 10 & 31) * 255 / 31);
            p[3] = !shape || c == 3 ? 255 : 0;
        }
}

/* ---------- the list ---------- */

bool FeDexGb_Shown(void)
{
    return sList.shown;
}

void FeDexGb_Show(bool shown)
{
    sList.shown = shown && FeDexGb_Available();
    sList.reading = false;
}

void FeDexGb_Open(void)
{
    sList.reading = false;
    sList.selected = sList.wait = 0;
}

int FeDexGb_Selected(void)
{
    return sList.selected;
}

bool FeDexGb_Reading(void)
{
    return sList.reading;
}

bool FeDexGb_Select(int index)
{
    if (sList.reading || index < 0 || index >= FeDexGb_Count() || index == sList.selected)
        return false;
    sList.selected = index;
    return true;
}

int FeDexGb_Keys(uint16_t pressed, uint16_t held)
{
    const uint16_t pad = NX_KEY_UP | NX_KEY_DOWN | NX_KEY_LEFT | NX_KEY_RIGHT;
    int count = FeDexGb_Count(), to = sList.selected;
    uint16_t way = (pressed | held) & pad;

    if (sList.wait > 0)
        sList.wait--;
    if (sList.reading)
    {
        if (!(pressed & (NX_KEY_A | NX_KEY_B)))
            return FE_DEX_GB_NOTHING;
        sList.reading = false;
        return FE_DEX_GB_CLOSED;
    }
    if (pressed & NX_KEY_B)
        return FE_DEX_GB_LEAVE;
    if (pressed & NX_KEY_A)
    {
        sList.reading = sFlags[sList.selected] & CAUGHT;
        return sList.reading ? FE_DEX_GB_OPENED : FE_DEX_GB_REFUSED;
    }
    if (way == 0 || (!(pressed & pad) && sList.wait > 0))
        return FE_DEX_GB_NOTHING;
    /* One, or five; past the ends only with a new press, as src/pokedex.c. */
    sList.wait = 9;
    if (way & NX_KEY_UP)
        to = to > 0 ? to - 1 : pressed & NX_KEY_UP ? count - 1 : to;
    else if (way & NX_KEY_DOWN)
        to = to < count - 1 ? to + 1 : pressed & NX_KEY_DOWN ? 0 : to;
    else if (way & NX_KEY_LEFT)
        to = to > 5 ? to - 5 : 0;
    else
        to = to < count - 6 ? to + 5 : count - 1;
    return FeDexGb_Select(to) ? FE_DEX_GB_MOVED : FE_DEX_GB_NOTHING;
}
