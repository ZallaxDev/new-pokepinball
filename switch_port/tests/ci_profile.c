/* Execute the production profile serializer in a fresh process per case. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "nx_profile.h"
#include "nx_platform.h"

static const char *directory;
static bool enabled = true;
const char *NxPlatform_DataDir(void) { return directory; }
bool NxSave_Enabled(void) { return enabled; }
void NxLog_Write(int channel, const char *fmt, ...) { (void)channel; (void)fmt; }

/* A local profile write should be deferred while a ball is in play. */
static void profile_bytes(uint8_t out[116])
{
    char path[700];

    snprintf(path, sizeof(path), "%s/profile.dat", directory);
    FILE *f = fopen(path, "rb");
    assert(f && fread(out, 1, 116, f) == 116 && fgetc(f) == EOF);
    fclose(f);
}

static void create(void)
{
    NxProfileImport previous = {.best = {12000000, 3000000}};
    previous.caught[0] = 1;
    assert(!NxProfile_Load());
    NxProfile_Import(&previous);
    assert(NxProfile_Caught(0) && NxProfile_Species() == 1);
    assert(NxProfile_BestScore(0) == 12000000);
    assert(!NxProfile_Unlocked(NX_COLL_BACKGROUND, NX_COLL_BG_NIGHT));
    uint8_t before[116], after[116];
    profile_bytes(before);
    NxProfile_Playing(true);
    for (int i = 1; i < 10; ++i)
        NxProfile_AddSpecies(i);
    NxProfile_AddSpecies(1); /* duplicate */
    NxProfile_AddSpecies(-1);
    NxProfile_AddSpecies(256);
    assert(NxProfile_Species() == 10);
    NxProfile_Score(1, 55000000);
    NxProfile_Score(1, 100);
    NxProfile_ClearBonus(NX_BONUS_DUSCLOPS);
    NxProfile_GameOver(false);
    assert(NxProfile_Unlocked(NX_COLL_BACKGROUND, NX_COLL_BG_NIGHT));
    assert(NxProfile_Unlocked(NX_COLL_BACKGROUND, NX_COLL_BG_NEON));
    assert(NxProfile_Unlocked(NX_COLL_BACKGROUND, NX_COLL_BG_MANOR));
    int kind, item, announcements = 0;
    while (NxProfile_TakeUnlock(&kind, &item))
        ++announcements;
    assert(announcements > 0);
    assert(!NxProfile_TakeUnlock(&kind, &item));
    NxProfile_Flush(false);
    profile_bytes(after);
    assert(memcmp(before, after, sizeof(before)) == 0);
    NxProfile_Flush(true);
    profile_bytes(after);
    assert(memcmp(before, after, sizeof(before)) != 0);
}

static void read(void)
{
    int kind, item;
    assert(NxProfile_Load());
    assert(NxProfile_Species() == 10 && NxProfile_Caught(9));
    assert(NxProfile_BestScore(-1) == 55000000);
    assert(NxProfile_BestScore(0) == 12000000);
    assert(NxProfile_BonusCleared(NX_BONUS_DUSCLOPS));
    assert(!NxProfile_TakeUnlock(&kind, &item));
}

int main(int argc, char **argv)
{
    assert(argc == 3);
    directory = argv[2];
    if (strcmp(argv[1], "create") == 0)
        create();
    else if (strcmp(argv[1], "read") == 0)
        read();
    else if (strcmp(argv[1], "all-unlocks") == 0)
    {
        read();
        for (int species = 0; species < 150; ++species)
            NxProfile_AddSpecies(species);
        for (int bonus = 0; bonus < NX_BONUS_COUNT; ++bonus)
            NxProfile_ClearBonus(bonus);
        NxProfile_SphealResults(1, 2);
        for (int kind = 0; kind < NX_COLL_KIND_COUNT; ++kind)
            for (int item = 0; item < NxProfile_Items(kind); ++item)
            {
                assert(NxProfile_Unlocked(kind, item));
                NxObjective o = NxProfile_Objective(kind, item);
                assert(o.progress == o.target);
            }
        assert(!NxProfile_Unlocked(-1, 0) && !NxProfile_Unlocked(NX_COLL_BACKGROUND, 999));
        NxProfile_Flush(true);
    }
    else if (strcmp(argv[1], "readonly") == 0 || strcmp(argv[1], "newer") == 0)
    {
        if (strcmp(argv[1], "readonly") == 0)
            NxProfile_ReadOnly();
        read();
        NxProfile_AddSpecies(11);
        NxProfile_Score(0, 99000000);
        NxProfile_Flush(true);
    }
    else if (strcmp(argv[1], "disabled") == 0)
    {
        enabled = false;
        assert(NxProfile_Load() && NxProfile_Species() == 0);
        NxProfile_AddSpecies(1);
        NxProfile_Flush(true);
    }
    else
        assert(!"unknown profile test");
    return 0;
}
