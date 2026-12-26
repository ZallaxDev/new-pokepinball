/*
 * The 151 Pokémon and the areas of the Game Boy's Pokémon Pinball, for Ruby and
 * Sapphire's engine (include/gb_table.h): their names, how they
 * evolve, their pictures and where each is, from the player's ROM, and which of
 * them have been caught, apart from this game's Pokédex.
 */
#include "global.h"
#include "main.h"
#include "agb_sram.h"
#include "functions.h"
#include "nx_platform.h"
#include "fe_gb.h"
#include "nx_gb_cries.h"
#include "nx_gb_mons.h"
#include "nx_gb_species.h"

#define EEVEE 132 // (its National number minus 1, as all of them here)

u8 gGbDex[SPECIES_NONE + 1];

static const u8 *sRom;
static struct PokemonSpecies sSpecies[GB_MONS], sEevee, sNobody;
static s16 sRuby[GB_MONS]; // the same Pokémon in this game's numbers, or SPECIES_NONE
static u8 sPortraits[GB_MONS][GB_PORTRAIT_SIZE], sAreas[GB_AREAS][GB_PORTRAIT_SIZE];
static u16 sPortraitPals[GB_MONS][16], sShadowPals[GB_MONS][16], sAreaPals[GB_AREAS][16];

// ── The collection ──────────────────────────────────────────────────────
// In a part of the save memory that the original leaves unused: its saved data
// ends at 0x544, its saved game at 0x1954, and the port's own byte is the last.

#define DEX_AT 0x7F00
#define SEEN 1
#define CAUGHT 2

struct SavedDex
{
    u8 mark[4];
    u8 flags[GB_MONS];
    u8 sum; // with the others, 0
};

static const u8 sMark[4] = {'G', 'B', 'D', '1'};

static u8 Sum(const struct SavedDex *dex)
{
    const u8 *b = (const u8 *)dex;
    u8 sum = 0;

    for (unsigned i = 0; i < sizeof(*dex); i++)
        sum += b[i];
    return sum;
}

void GbSpecies_ReadDex(u8 flags[GB_MONS])
{
    struct SavedDex dex;

    memcpy(&dex, &SRAM_[DEX_AT], sizeof(dex));
    if (memcmp(dex.mark, sMark, sizeof(sMark)) != 0 || Sum(&dex) != 0)
        memset(dex.flags, 0, sizeof(dex.flags));
    memcpy(flags, dex.flags, GB_MONS);
}

void GbSpecies_StartDex(u8 out[GB_MONS])
{
    GbSpecies_ReadDex(out);
    for (int i = 0; i < GB_MONS; i++)
        out[i] = out[i] & CAUGHT ? SPECIES_DEX_CAUGHT : out[i] & SEEN ? SPECIES_DEX_SEEN : SPECIES_DEX_UNSEEN;
}

void GbSpecies_SetDex(const u8 from[GB_MONS])
{
    struct SavedDex dex;

    memcpy(dex.mark, sMark, sizeof(sMark));
    for (int i = 0; i < GB_MONS; i++)
        dex.flags[i] = from[i] == SPECIES_DEX_CAUGHT ? SEEN | CAUGHT : from[i] != SPECIES_DEX_UNSEEN ? SEEN : 0;
    dex.sum = 0;
    dex.sum = -Sum(&dex);
    WriteAndVerifySramFast((const u8 *)&dex, &SRAM_[DEX_AT], sizeof(dex));
}

bool8 GbSpecies_SetDexFlag(s16 species, u8 flag)
{
    if (!gGbTable)
        return FALSE;
    // (One of the bonus boards', which are still this game's, is in no collection.)
    if (!ON_GB_BOARD || species < 0 || species >= GB_MONS || gGbDex[species] >= flag)
        return TRUE;
    gGbDex[species] = flag;
    GbSpecies_SetDex(gGbDex);
    return TRUE;
}

// ── The catalogue ───────────────────────────────────────────────────────

// This engine's evolutionMethod for each of the old game's ways (the item that
// is collected: 1 experience, 2 leaf, 3 fire, 4 link, 5 moon, 6 water, 7 thunder).
static const s8 sMethods[] = {
    [GB_EVOLVES_NOT] = 0, [GB_EVOLVES_EXPERIENCE] = 1, [GB_EVOLVES_LEAF] = 2, [GB_EVOLVES_FIRE] = 3,
    [GB_EVOLVES_LINK] = 4, [GB_EVOLVES_MOON] = 5, [GB_EVOLVES_WATER] = 6, [GB_EVOLVES_THUNDER] = 7,
};

static void Evolves(struct PokemonSpecies *s, int species, int way)
{
    int how, target = GbMons_Evolution(sRom, species + 1, way, &how);

    s->evolutionMethod = target != 0 ? sMethods[how] : 0;
    s->evolutionTarget = target != 0 ? target - 1 : SPECIES_NONE;
}

// Each time a game starts or is taken up again on one of these tables.
void GbSpecies_Load(const u8 *rom)
{
    if (sRom != rom)
    {
        sRom = rom;
        memset(&sNobody, 0, sizeof(sNobody));
        memset(sNobody.name, ' ', sizeof(sNobody.name));
        sNobody.evolutionTarget = SPECIES_NONE;
        for (int i = 0; i < GB_MONS; i++)
        {
            struct PokemonSpecies *s = &sSpecies[i];

            *s = sNobody;
            GbMons_Name(rom, i + 1, s->name);
            Evolves(s, i, 0);
            GbMons_Portrait(rom, i + 1, sPortraits[i], sPortraitPals[i], sShadowPals[i]);
        }
        // Its cry is in this game's data only if the Pokémon is in this game (0: none,
        // and GbSpecies_PlayCry).
        for (int i = 0; i < GB_MONS; i++)
            if (GbSpecies_InRuby(i) != SPECIES_NONE)
                sSpecies[i].speciesIdRS = i + 1;
        for (int i = 0; i < GB_AREAS; i++)
            GbMons_Area(rom, i, sAreas[i], sAreaPals[i]);
    }
    NxGbCries_Load(rom);
    memset(gGbDex, SPECIES_DEX_UNSEEN, sizeof(gGbDex));
    GbSpecies_StartDex(gGbDex);
}

// The cry of one that this game has none of, from the player's own ROM. (Not in
// the sandbox pass, as every other sound: nx_board_bridge.c.)
bool8 GbSpecies_PlayCry(u16 species)
{
    return !gPortSandbox && species < GB_MONS && NxGbCries_Play(sRom, species + 1);
}

// One of the old game's sounds, the same way.
void GbSpecies_PlaySound(int number)
{
    if (!gPortSandbox)
        NxGbCries_PlaySound(sRom, number);
}

// Eevee's three: the first that has not been caught, beginning with another
// after each catch. (Asked for again and again while it evolves: both things
// that it depends on change only when it has.)
static const struct PokemonSpecies *Eevee(void)
{
    int first = gCurrentPinballGame->caughtMonCount % 3;

    sEevee = sSpecies[EEVEE];
    for (int i = 0; i < 3; i++)
    {
        Evolves(&sEevee, EEVEE, (first + i) % 3);
        if (gGbDex[sEevee.evolutionTarget] < SPECIES_DEX_CAUGHT)
            return &sEevee;
    }
    Evolves(&sEevee, EEVEE, first);
    return &sEevee;
}

const struct PokemonSpecies *GbSpecies_Info(u16 species)
{
    return species == EEVEE ? Eevee() : species < GB_MONS ? &sSpecies[species] : &sNobody;
}

// (By this game's own data: the Pokédex asks with no table loaded.)
s16 GbSpecies_InRuby(int species)
{
    static bool8 sFound;

    if (!sFound)
    {
        for (int i = 0; i < GB_MONS; i++)
            sRuby[i] = SPECIES_NONE;
        for (int i = 0; i < SPECIES_NONE; i++)
        {
            int number = gSpeciesInfo[i].speciesIdRS;

            if (number >= 1 && number <= GB_MONS)
                sRuby[number - 1] = i;
        }
        sFound = TRUE;
    }
    return species >= 0 && species < GB_MONS ? sRuby[species] : SPECIES_NONE;
}

static int Area(int area)
{
    return area >= 0 && area < GB_AREAS ? area : GB_PALLET_TOWN;
}

u16 GbSpecies_Wild(int area, int rare, int slot)
{
    return GbMons_Wild(sRom, gGbTable == GB_TABLE_BLUE, Area(area), rare)[slot] - 1;
}

// ── Mew ─────────────────────────────────────────────────────────────────
// The old game's rule: one time in 16, at Indigo Plateau with the rare list
// and once Mewtwo has been beaten twice. It cannot be caught: only one blow in
// 256 counts (its counter goes round), and it is down as caught when its time
// runs out.

#define MEW (151 - 1)
#define MEWTWO_WINS_FOR_MEW 2

// Random() alone starts the same every time that the program does: with the
// frames counted, as the engine's own for the species. Its last bits go round
// after a few calls and the two counters go on together, so not by those bits.
static u32 Luck(void)
{
    return (Random() + gMain.systemFrameCount + gMain.fieldFrameCount) * 2654435761u >> 20;
}

// StartCatchEmMode: any of the place's 16 entries, one that has just come or
// does not evolve as well. They are of the rare list with the three arrows;
// the slot's catch, one time in two.
#define WILD_ENTRIES 16
void GbSpecies_PickWild(void)
{
    struct PinballGame *g = gCurrentPinballGame;
    bool8 rare = gGbState.slotCatch != 0 ? gGbState.slotCatch == 2 : g->catchModeArrows == 3;
    int entry = Luck() % WILD_ENTRIES;

    gGbState.slotCatch = 0;
    if (rare && g->area == GB_INDIGO_PLATEAU && gGbState.mewtwoWins == MEWTWO_WINS_FOR_MEW && entry == WILD_ENTRIES - 1)
    {
        gGbState.mewtwoWins = 0;
        gGbState.mewHits = 0;
        g->currentSpecies = MEW;
        NxLog_Write(NX_LOG_INFO, "gb: Mew comes");
    }
    else
        g->currentSpecies = GbSpecies_Wild(g->area, rare, entry);
    g->lastCatchSpecies = g->currentSpecies;
}

void GbSpecies_SlotCatch(void)
{
    if (ON_GB_BOARD)
        gGbState.slotCatch = 1 + (Luck() >> 5 & 1);
}

bool8 GbSpecies_HitCounts(void)
{
    return !ON_GB_BOARD || gCurrentPinballGame->currentSpecies != MEW || ++gGbState.mewHits == 0;
}

void GbSpecies_TimeOut(void)
{
    if (ON_GB_BOARD && gCurrentPinballGame->currentSpecies == MEW)
        SaveFile_SetPokedexFlags(MEW, SPECIES_DEX_CAUGHT);
}

// The old game's birds and Mewtwo pay as this game's rare ones.
bool8 GbSpecies_IsRare(u16 species)
{
    return ON_GB_BOARD && ((species >= 144 - 1 && species <= 146 - 1) || species == 150 - 1);
}

const u8 *GbSpecies_PortraitGfx(u16 species) { return sPortraits[species]; }
const u16 *GbSpecies_PortraitPal(u16 species) { return sPortraitPals[species]; }
const u16 *GbSpecies_ShadowPal(u16 species) { return sShadowPals[species]; }
const u8 *GbSpecies_AreaGfx(int area) { return sAreas[Area(area)]; }
const u16 *GbSpecies_AreaPal(int area) { return sAreaPals[Area(area)]; }

void GbSpecies_LoadCatchSprite(u16 species, u8 tiles[3][GB_CATCH_SIZE], u16 palettes[3][16])
{
    // (Those that only come from an evolution are never met, and have none.)
    if (species >= GB_MONS || !GbMons_Moving(sRom, species + 1, tiles, palettes[0]))
        memset(tiles, 0, 3 * GB_CATCH_SIZE), memset(palettes[0], 0, sizeof(palettes[0]));
    memcpy(palettes[1], palettes[0], sizeof(palettes[0]));
    memcpy(palettes[2], palettes[0], sizeof(palettes[0]));
}

// ── For the frontend's screens ──────────────────────────────────────────

int NxFrontend_GbInRuby(int species)
{
    s16 ruby = GbSpecies_InRuby(species - FE_GB_SPECIES);

    return ruby < SPECIES_NONE ? ruby : -1;
}

const char *NxFrontend_GbName(int species)
{
    static char name[16];
    int i = species - FE_GB_SPECIES, n = 0;

    // (Those that the engine's capitals cannot write; as the Pokédex has them, fe_dex_gb.c.)
    if (i == 29 - 1)
        return "Nidoran♀";
    if (i == 32 - 1)
        return "Nidoran♂";
    if (i == 83 - 1)
        return "Farfetch’d";
    if (i == 122 - 1)
        return "Mr. Mime";
    if (i < 0 || i >= GB_MONS)
        return "";
    for (int c = 0; c < 10; c++)
        name[n++] = c == 0 || sSpecies[i].name[c - 1] == ' ' ? sSpecies[i].name[c] : sSpecies[i].name[c] | ' ';
    while (n > 0 && name[n - 1] == ' ')
        n--;
    name[n] = 0;
    return name;
}

// ── The areas' order ────────────────────────────────────────────────────
// The old game's (engine/pinball_game/map_move.asm): a game starts in one of the
// first seven, the travels go to two more of them and then to two of the last
// four, never twice to the same, and the fifth to Indigo Plateau; and it starts
// again. This game's own is that each travel has two to choose from, one by
// each side, and shows them.

#define FIRST_SET 7
#define SECOND_SET 8 // (after Indigo Plateau, ROULETTE_LAST_SLOT)
#define SECOND_COUNT 4

static const u8 sRoulette[2][SECOND_SET + SECOND_COUNT] = {
    { // Red's
        GB_PALLET_TOWN, GB_VIRIDIAN_FOREST, GB_PEWTER_CITY, GB_CERULEAN_CITY, GB_VERMILION_SEASIDE, GB_ROCK_MOUNTAIN, GB_LAVENDER_TOWN,
        GB_INDIGO_PLATEAU,
        GB_CYCLING_ROAD, GB_SAFARI_ZONE, GB_SEAFOAM_ISLANDS, GB_CINNABAR_ISLAND,
    },
    { // Blue's
        GB_VIRIDIAN_CITY, GB_VIRIDIAN_FOREST, GB_MT_MOON, GB_CERULEAN_CITY, GB_VERMILION_STREETS, GB_ROCK_MOUNTAIN, GB_CELADON_CITY,
        GB_INDIGO_PLATEAU,
        GB_FUCHSIA_CITY, GB_SAFARI_ZONE, GB_SAFFRON_CITY, GB_CINNABAR_ISLAND,
    },
};

s16 GbSpecies_RouletteArea(int slot)
{
    return sRoulette[gGbTable == GB_TABLE_BLUE][slot >= 0 && slot < SECOND_SET + SECOND_COUNT ? slot : 0];
}

// The two for the next travel, once one has been to an area: far is the second
// of the two that it had to choose from, and areaVisitCount counts this area.
void GbSpecies_NextAreas(int far)
{
    struct PinballGame *g = gCurrentPinballGame;
    int set = 0, count = FIRST_SET, from = far;

    if (g->areaVisitCount == 3)
        set = SECOND_SET, count = SECOND_COUNT, from = Luck() % SECOND_COUNT;
    else if (g->areaVisitCount == 4)
        set = SECOND_SET, count = SECOND_COUNT, from = far % SECOND_COUNT; // (SECOND_SET is a multiple of it)
    else if (g->areaVisitCount >= 5) // (Indigo Plateau is next: for after it)
        from = Luck() % FIRST_SET;
    g->areaRouletteNextSlot = set + (from + 1) % count;
    g->areaRouletteFarSlot = set + (from + 2) % count;
}
