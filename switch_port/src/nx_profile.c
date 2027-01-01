/* profile.dat: the collection's progress and what it unlocks (nx_profile.h). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef __SWITCH__
#include <unistd.h> /* fsync (Windows: nx_win.h) */
#endif

#include "nx_platform.h"
#include "nx_profile.h"
#include "nx_settings.h"
#include "village_option.h"

/* Littleroot is one of the backgrounds; a build made without its landscape
 * (nx_env.c) leaves it out rather than list one it cannot show. */
#if NX_HAS_VILLAGE
#define BACKGROUNDS NX_COLL_BG_COUNT
#else
#define BACKGROUNDS NX_COLL_BG_LITTLEROOT
#endif

/* ── The objectives: these figures are still to be tuned ──────────────── */

typedef struct
{
    int type;        /* NX_OBJ_* */
    uint64_t target; /* species, points; NX_BONUS_* for NX_OBJ_BONUS */
} Rule;

static const Rule kBackgrounds[NX_COLL_BG_COUNT] = {
    [NX_COLL_BG_BLACK] = {NX_OBJ_START, 0},
    [NX_COLL_BG_ARCADE] = {NX_OBJ_START, 0},
    [NX_COLL_BG_BEACH] = {NX_OBJ_START, 0},
    [NX_COLL_BG_NIGHT] = {NX_OBJ_SPECIES, 10},
    [NX_COLL_BG_NEON] = {NX_OBJ_SCORE, 50000000},
    [NX_COLL_BG_TRAINER] = {NX_OBJ_SPECIES, 50},
    [NX_COLL_BG_MANOR] = {NX_OBJ_BONUS, NX_BONUS_DUSCLOPS},
    [NX_COLL_BG_SAFARI] = {NX_OBJ_BONUS, NX_BONUS_KECLEON},
    [NX_COLL_BG_ICE] = {NX_OBJ_BONUS, NX_BONUS_SPHEAL},
    [NX_COLL_BG_TRENCH] = {NX_OBJ_BONUS, NX_BONUS_KYOGRE},
    [NX_COLL_BG_VOLCANO] = {NX_OBJ_BONUS, NX_BONUS_GROUDON},
    [NX_COLL_BG_SKY_PILLAR] = {NX_OBJ_BONUS, NX_BONUS_RAYQUAZA},
    [NX_COLL_BG_HALL_OF_FAME] = {NX_OBJ_SPECIES, 150},
    /* The last of all: the others' goals together (the hands' too, whose
     * highest bar is the Hall of Fame's). */
    [NX_COLL_BG_LITTLEROOT] = {NX_OBJ_OTHERS, 0},
};

/* One bar for all of them: different species caught. */
static const Rule kHands[NX_HAND_COUNT] = {
    [NX_HAND_TODAY] = {NX_OBJ_START, 0},
    [NX_HAND_GEN3] = {NX_OBJ_START, 0},
    [NX_HAND_GEN1] = {NX_OBJ_SPECIES, 10},
    [NX_HAND_GEN2] = {NX_OBJ_SPECIES, 25},
    [NX_HAND_GEN4] = {NX_OBJ_SPECIES, 50},
    [NX_HAND_GEN5] = {NX_OBJ_SPECIES, 80},
    [NX_HAND_GEN6] = {NX_OBJ_SPECIES, 115},
    [NX_HAND_GEN7] = {NX_OBJ_SPECIES, 150},
};

/* Spheal's board has no way to lose (its time always runs out into the
 * results): cleared with at least this many Spheal knocked into the net. */
static const unsigned kSphealToClear = 1;

_Static_assert((int)NX_COLL_BG_TRAINER == (int)NX_BG_TRAINER && (int)NX_COLL_BG_BLACK == (int)NX_BG_BLACK, "the options' backgrounds first");

/* ── The progress ─────────────────────────────────────────────────────── */

/* profile.dat: "PPRF", then little-endian u32s: version, payload size, its
 * CRC-32; then the payload. A later version only adds fields at the end of
 * it (another layout needs a migration here): an older build reads what it
 * knows of a newer file and never writes it. */
#define PROFILE_MAGIC "PPRF"
#define PROFILE_VERSION 1u
#define PROFILE_HEADER 16
#define PROFILE_PAYLOAD 100
#define FLAG_IMPORTED 1u
/* Unlocks are shown as games win them (fe_unlock.h). A profile from before
 * that had none shown: what it had already won is taken as announced, so
 * that the first game after it does not show all of it as just won. */
#define FLAG_SHOWS_UNLOCKS 2u
/* The same for Littleroot, a later item: a profile that had won it before
 * a build showed it takes it as announced. */
#define FLAG_KNOWS_LITTLEROOT 4u

typedef struct
{
    uint8_t caught[32];
    uint64_t best[2];
    uint32_t clears[NX_BONUS_COUNT];
    uint32_t sphealBest, sphealBalls; /* most knocked into the net in one visit */
    uint32_t games[2];                /* new mode, classic */
    uint32_t announced[NX_COLL_KIND_COUNT];
    uint32_t flags;
} Profile;

static Profile sProfile;
static bool sLoaded;
static bool sOff;      /* save=0: neither read nor written */
static bool sReadOnly; /* a newer build's file, or a run that does not count */
static bool sDirty;    /* written at the next Flush */
static bool sScore;    /* a new best score: at the next forced Flush */
static bool sPlaying;  /* a ball in play: written at the next forced Flush */

_Static_assert((int)NX_COLL_BG_LITTLEROOT == (int)NX_BG_LITTLEROOT && (int)NX_COLL_BG_COUNT == (int)NX_BG_COUNT,
               "a collection entry per background, in the options' order");
_Static_assert(NX_COLL_BG_COUNT <= 32 && NX_HAND_COUNT <= 32, "announced: a bit per item");

static uint32_t Crc32(const uint8_t *p, size_t n)
{
    uint32_t crc = 0xFFFFFFFFu;

    while (n--)
    {
        crc ^= *p++;
        for (int k = 0; k < 8; k++)
            crc = crc >> 1 ^ (0xEDB88320u & -(crc & 1));
    }
    return ~crc;
}

static void Put(uint8_t **p, uint64_t value, int bytes)
{
    for (int i = 0; i < bytes; i++)
        *(*p)++ = (uint8_t)(value >> 8 * i);
}

static uint64_t Get(const uint8_t **p, int bytes)
{
    uint64_t value = 0;

    for (int i = 0; i < bytes; i++)
        value |= (uint64_t)*(*p)++ << 8 * i;
    return value;
}

static void Encode(uint8_t out[PROFILE_PAYLOAD])
{
    uint8_t *p = out + 32;

    memcpy(out, sProfile.caught, 32);
    for (int i = 0; i < 2; i++)
        Put(&p, sProfile.best[i], 8);
    for (int i = 0; i < NX_BONUS_COUNT; i++)
        Put(&p, sProfile.clears[i], 4);
    Put(&p, sProfile.sphealBest, 4);
    Put(&p, sProfile.sphealBalls, 4);
    for (int i = 0; i < 2; i++)
        Put(&p, sProfile.games[i], 4);
    for (int i = 0; i < NX_COLL_KIND_COUNT; i++)
        Put(&p, sProfile.announced[i], 4);
    Put(&p, sProfile.flags, 4);
}

static void Decode(const uint8_t in[PROFILE_PAYLOAD])
{
    const uint8_t *p = in + 32;

    memcpy(sProfile.caught, in, 32);
    for (int i = 0; i < 2; i++)
        sProfile.best[i] = Get(&p, 8);
    for (int i = 0; i < NX_BONUS_COUNT; i++)
        sProfile.clears[i] = (uint32_t)Get(&p, 4);
    sProfile.sphealBest = (uint32_t)Get(&p, 4);
    sProfile.sphealBalls = (uint32_t)Get(&p, 4);
    for (int i = 0; i < 2; i++)
        sProfile.games[i] = (uint32_t)Get(&p, 4);
    for (int i = 0; i < NX_COLL_KIND_COUNT; i++)
        sProfile.announced[i] = (uint32_t)Get(&p, 4);
    sProfile.flags = (uint32_t)Get(&p, 4);
}

static void DataPath(char *out, size_t size, const char *name)
{
    snprintf(out, size, "%s/%s", NxPlatform_DataDir(), name);
}

/* 1 read, 0 none, -1 not a profile of ours (damaged). */
static int ReadFile(const char *name)
{
    char path[640];
    uint8_t *buf;
    const uint8_t *p;
    uint32_t version, size, crc;
    long length;
    bool good;
    FILE *file;

    DataPath(path, sizeof(path), name);
    if ((file = fopen(path, "rb")) == NULL)
        return 0;
    /* Whole, however much a later version holds. */
    good = fseek(file, 0, SEEK_END) == 0 && (length = ftell(file)) >= PROFILE_HEADER + PROFILE_PAYLOAD
        && length < (1 << 24) && fseek(file, 0, SEEK_SET) == 0 && (buf = malloc((size_t)length)) != NULL;
    if (good && fread(buf, 1, (size_t)length, file) != (size_t)length)
        free(buf), good = false;
    fclose(file);
    if (!good)
        return -1;
    p = buf + 4;
    version = (uint32_t)Get(&p, 4), size = (uint32_t)Get(&p, 4), crc = (uint32_t)Get(&p, 4);
    good = memcmp(buf, PROFILE_MAGIC, 4) == 0 && version != 0 && size >= PROFILE_PAYLOAD
        && size == (uint32_t)(length - PROFILE_HEADER) && Crc32(buf + PROFILE_HEADER, size) == crc;
    if (good)
        Decode(buf + PROFILE_HEADER);
    free(buf);
    if (!good)
        return -1;
    if (version > PROFILE_VERSION)
    {
        sReadOnly = true;
        NxLog_Write(NX_LOG_INFO, "%s is version %u, from a newer build: read, not written", name, (unsigned)version);
    }
    return 1;
}

static void Write(void)
{
    char path[640], tmp[660];
    uint8_t buf[PROFILE_HEADER + PROFILE_PAYLOAD], *p = buf + 4;
    bool ok;
    FILE *file;

    memcpy(buf, PROFILE_MAGIC, 4);
    Encode(buf + PROFILE_HEADER);
    Put(&p, PROFILE_VERSION, 4);
    Put(&p, PROFILE_PAYLOAD, 4);
    Put(&p, Crc32(buf + PROFILE_HEADER, PROFILE_PAYLOAD), 4);
    DataPath(path, sizeof(path), "profile.dat");
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    if ((file = fopen(tmp, "wb")) == NULL)
    {
        NxLog_Write(NX_LOG_ERROR, "cannot write profile.dat");
        return;
    }
    ok = fwrite(buf, 1, sizeof(buf), file) == sizeof(buf) && fflush(file) == 0;
#ifndef __SWITCH__
    ok = ok && fsync(fileno(file)) == 0;
#endif
    ok = fclose(file) == 0 && ok;
    if (!ok)
    {
        NxLog_Write(NX_LOG_ERROR, "short write on profile.dat: the last one is kept");
        remove(tmp);
        return;
    }
    /* Over the old one at once where the system can (Windows too: nx_win.h);
     * else (the Switch) it goes first, and a lone profile.dat.tmp is read. */
    if (rename(tmp, path) != 0)
    {
        remove(path);
        rename(tmp, path);
    }
    sDirty = sScore = false;
}

static const Rule *RuleOf(int kind, int item);
static bool Unlocked(const Rule *rule);

/* The other items of that kind unlocked (none of them asks for the same). */
static int OthersUnlocked(int kind, int item)
{
    int count = 0;

    for (int i = 0; i < NxProfile_Items(kind); i++)
    {
        const Rule *other = RuleOf(kind, i);

        if (i != item && other != NULL && other->type != NX_OBJ_OTHERS)
            count += Unlocked(other);
    }
    return count;
}

static bool Unlocked(const Rule *rule)
{
    if (rule == NULL)
        return false;
    switch (rule->type)
    {
    case NX_OBJ_START:
        return true;
    case NX_OBJ_SPECIES:
        return (uint64_t)NxProfile_Species() >= rule->target;
    case NX_OBJ_SCORE:
        return NxProfile_BestScore(-1) >= rule->target;
    case NX_OBJ_BONUS:
        return NxProfile_BonusCleared((int)rule->target);
    case NX_OBJ_OTHERS:
    {
        /* Compare identities, not the relative addresses of different arrays. */
        for (int kind = 0; kind < NX_COLL_KIND_COUNT; kind++)
            for (int item = 0; item < NxProfile_Items(kind); item++)
                if (RuleOf(kind, item) == rule)
                    return OthersUnlocked(kind, item) == NxProfile_Items(kind) - 1;
        return false;
    }
    }
    return false;
}

static const Rule *RuleOf(int kind, int item)
{
    if (item < 0 || item >= NxProfile_Items(kind))
        return NULL;
    return kind == NX_COLL_BACKGROUND ? &kBackgrounds[item] : &kHands[item];
}

/* Everything unlocked now is taken as given (the profile's first day). */
static void AnnounceAll(void)
{
    for (int kind = 0; kind < NX_COLL_KIND_COUNT; kind++)
        for (int item = 0; item < NxProfile_Items(kind); item++)
            if (Unlocked(RuleOf(kind, item)))
                sProfile.announced[kind] |= 1u << item;
}

bool NxProfile_Load(void)
{
    char from[640], to[640];
    const char *name = "profile.dat";
    int read;

    if (sLoaded)
        return true;
    if (!NxSave_Enabled())
    {
        sLoaded = sOff = true;
        AnnounceAll();
        return true;
    }
    if ((read = ReadFile(name)) == 0 && (read = ReadFile(name = "profile.dat.tmp")) == 1)
    {
        /* Written, the old one gone, not yet in its place. */
        DataPath(from, sizeof(from), "profile.dat.tmp");
        DataPath(to, sizeof(to), "profile.dat");
        if (!sReadOnly)
            rename(from, to);
    }
    if (read < 0)
    {
        memset(&sProfile, 0, sizeof(sProfile));
        DataPath(from, sizeof(from), name);
        DataPath(to, sizeof(to), "profile.dat.bad");
        /* (A half-written .tmp is nothing to keep.) */
        if (!sReadOnly && !strcmp(name, "profile.dat"))
            remove(to), rename(from, to);
        else if (!sReadOnly)
            remove(from);
        NxLog_Write(NX_LOG_ERROR, sReadOnly ? "%s is damaged: left as it is (this run does not count)"
                                            : "%s is damaged: %s, made again from the save", name,
                                              strcmp(name, "profile.dat") ? "deleted" : "kept as profile.dat.bad");
    }
    if (read == 1)
    {
        sLoaded = true;
        if (!(sProfile.flags & FLAG_SHOWS_UNLOCKS))
        {
            AnnounceAll();
            sProfile.flags |= FLAG_SHOWS_UNLOCKS | (BACKGROUNDS > NX_COLL_BG_LITTLEROOT ? FLAG_KNOWS_LITTLEROOT : 0);
            sDirty = true;
        }
        if (BACKGROUNDS > NX_COLL_BG_LITTLEROOT && !(sProfile.flags & FLAG_KNOWS_LITTLEROOT))
        {
            if (Unlocked(&kBackgrounds[NX_COLL_BG_LITTLEROOT]))
                sProfile.announced[NX_COLL_BACKGROUND] |= 1u << NX_COLL_BG_LITTLEROOT;
            sProfile.flags |= FLAG_KNOWS_LITTLEROOT;
            sDirty = true;
        }
        NxLog_Write(NX_LOG_INFO, "profile: %d species, best %llu", NxProfile_Species(),
                    (unsigned long long)NxProfile_BestScore(-1));
    }
    return sLoaded;
}

void NxProfile_Playing(bool playing)
{
    sPlaying = playing;
}

void NxProfile_ReadOnly(void)
{
    sReadOnly = true;
}

void NxProfile_Import(const NxProfileImport *save)
{
    if (sLoaded)
        return;
    memset(&sProfile, 0, sizeof(sProfile));
    memcpy(sProfile.caught, save->caught, sizeof(sProfile.caught));
    sProfile.best[0] = save->best[0];
    sProfile.best[1] = save->best[1];
    sProfile.flags = FLAG_IMPORTED | FLAG_SHOWS_UNLOCKS | (BACKGROUNDS > NX_COLL_BG_LITTLEROOT ? FLAG_KNOWS_LITTLEROOT : 0);
    AnnounceAll();
    sLoaded = true;
    NxLog_Write(NX_LOG_INFO, "profile made from the save: %d species, best %llu / %llu", NxProfile_Species(),
                (unsigned long long)save->best[0], (unsigned long long)save->best[1]);
    sDirty = true;
    NxProfile_Flush(true);
}

void NxProfile_Flush(bool force)
{
    if (!sLoaded || sOff || sReadOnly || !(force ? sDirty || sScore : sDirty && !sPlaying))
        return;
    Write();
}

/* ── Kept up by the bridge ────────────────────────────────────────────── */

void NxProfile_AddSpecies(int species)
{
    if (!sLoaded || species < 0 || species >= 256 || NxProfile_Caught(species))
        return;
    sProfile.caught[species >> 3] |= 1u << (species & 7);
    sDirty = true;
    NxLog_Write(NX_LOG_INFO, "profile: species %d caught, %d now", species, NxProfile_Species());
}

void NxProfile_Score(int field, uint64_t score)
{
    if (!sLoaded || field < 0 || field > 1 || score <= sProfile.best[field])
        return;
    sProfile.best[field] = score;
    sScore = true;
}

void NxProfile_ClearBonus(int bonus)
{
    if (!sLoaded || bonus < 0 || bonus >= NX_BONUS_COUNT)
        return;
    sProfile.clears[bonus]++;
    sDirty = true;
    NxLog_Write(NX_LOG_INFO, "profile: bonus board %d cleared (%u times)", bonus, (unsigned)sProfile.clears[bonus]);
}

void NxProfile_SphealResults(unsigned spheal, unsigned balls)
{
    if (!sLoaded)
        return;
    sProfile.clears[NX_BONUS_SPHEAL]++;
    if (spheal > sProfile.sphealBest || (spheal == sProfile.sphealBest && balls > sProfile.sphealBalls))
        sProfile.sphealBest = spheal, sProfile.sphealBalls = balls;
    sDirty = true;
    NxLog_Write(NX_LOG_INFO, "profile: Spheal's results, %u Spheal and %u balls (best %u)", spheal, balls,
                (unsigned)sProfile.sphealBest);
}

void NxProfile_GameOver(bool classic)
{
    if (!sLoaded)
        return;
    sProfile.games[classic]++;
    sDirty = true;
    NxLog_Write(NX_LOG_INFO, "profile: a %s game counted, best %llu", classic ? "classic" : "new",
                (unsigned long long)NxProfile_BestScore(-1));
}

/* ── Questions ────────────────────────────────────────────────────────── */

int NxProfile_Species(void)
{
    int count = 0;

    for (int i = 0; i < 32; i++)
        for (uint8_t bits = sProfile.caught[i]; bits; bits &= bits - 1)
            count++;
    return count;
}

bool NxProfile_Caught(int species)
{
    return species >= 0 && species < 256 && (sProfile.caught[species >> 3] >> (species & 7) & 1);
}

uint64_t NxProfile_BestScore(int field)
{
    if (field == 0 || field == 1)
        return sProfile.best[field];
    return sProfile.best[0] > sProfile.best[1] ? sProfile.best[0] : sProfile.best[1];
}

bool NxProfile_BonusCleared(int bonus)
{
    if (bonus == NX_BONUS_SPHEAL)
        return sProfile.sphealBest >= kSphealToClear;
    return bonus >= 0 && bonus < NX_BONUS_COUNT && sProfile.clears[bonus] > 0;
}

int NxProfile_Items(int kind)
{
    return kind == NX_COLL_BACKGROUND ? BACKGROUNDS : kind == NX_COLL_HAND ? NX_HAND_COUNT : 0;
}

bool NxProfile_Unlocked(int kind, int item)
{
    const Rule *rule = RuleOf(kind, item);

    return rule != NULL && Unlocked(rule);
}

NxObjective NxProfile_Objective(int kind, int item)
{
    const Rule *rule = RuleOf(kind, item);
    NxObjective objective = {NX_OBJ_START, -1, 1, 1};

    if (rule == NULL)
        return objective;
    objective.type = rule->type;
    switch (rule->type)
    {
    case NX_OBJ_SPECIES:
        objective.target = rule->target;
        objective.progress = (uint64_t)NxProfile_Species();
        break;
    case NX_OBJ_SCORE:
        objective.target = rule->target;
        objective.progress = NxProfile_BestScore(-1);
        break;
    case NX_OBJ_BONUS:
        objective.bonus = (int)rule->target;
        objective.target = 1;
        objective.progress = NxProfile_BonusCleared(objective.bonus);
        break;
    case NX_OBJ_OTHERS:
        objective.target = (uint64_t)(NxProfile_Items(kind) - 1);
        objective.progress = (uint64_t)OthersUnlocked(kind, item);
        break;
    }
    if (objective.progress > objective.target)
        objective.progress = objective.target;
    return objective;
}

bool NxProfile_TakeUnlock(int *kind, int *item)
{
    for (int k = 0; k < NX_COLL_KIND_COUNT; k++)
        for (int i = 0; i < NxProfile_Items(k); i++)
            if (!(sProfile.announced[k] >> i & 1) && Unlocked(RuleOf(k, i)))
            {
                sProfile.announced[k] |= 1u << i;
                sDirty = true;
                *kind = k, *item = i;
                return true;
            }
    return false;
}
