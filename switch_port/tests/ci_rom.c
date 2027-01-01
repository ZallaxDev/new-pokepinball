/* Real ROM-import and pack-load entry points, exclusively synthetic inputs.
 * Include the implementation to use its native pack header layout and CRC,
 * rather than duplicating the format. No cartridge data or recipes are linked. */
#include <assert.h>
#include "../src/nx_rom.c"

static const char *directory;
bool gNxLowMemory;
const NxRomRecipe gRomRecipe_data_rom_1 = {0};
const NxRomRecipe gRomRecipe_data_rom_2 = {0};
const NxRomRecipe gRomRecipe_data_sound_data = {0};
const NxRomRecipe gRomRecipe_data_sound_data_2 = {0};
const NxRomRecipe gRomRecipe_src_data = {0};
const NxRomRecipe gRomRecipe_src_m4a_tables = {0};

const char *NxPlatform_DataDir(void) { return directory; }
uint64_t NxPlatform_Micros(void) { return 0; }
void NxLog_Write(int channel, const char *fmt, ...) { (void)channel; (void)fmt; }
void NxPlatform_Fatal(const char *message) { fprintf(stderr, "%s\n", message); abort(); }
/* Rejection must happen before game data extraction. */
bool NxTable_Import(const uint8_t *rom) { (void)rom; abort(); }
bool FeDex_Import(const uint8_t *rom) { (void)rom; abort(); }

static void paths(char *pack, char *tmp)
{
    PackPath(pack, 640, "");
    PackPath(tmp, 640, ".tmp");
}

static void write_file(const char *path, const void *bytes, size_t count)
{
    FILE *f = fopen(path, "wb");
    assert(f);
    assert(fwrite(bytes, 1, count, f) == count);
    assert(fclose(f) == 0);
}

static void verify_file(const char *path, const char *bytes, size_t count)
{
    char actual[32];
    assert(count <= sizeof(actual));
    FILE *f = fopen(path, "rb");
    assert(f && fread(actual, 1, count, f) == count);
    assert(memcmp(actual, bytes, count) == 0 && fgetc(f) == EOF);
    fclose(f);
}

static void rejected(const char *path, NxRomError error, uint32_t size, const char *region)
{
    char pack[640], tmp[640];
    paths(pack, tmp);
    write_file(pack, "untouched", 9);
    write_file(tmp, "incomplete", 10);
    assert(!NxRom_Import(path));
    if (NxRom_Problem()->error != error)
        fprintf(stderr, "%s: error %d, wanted %d\n", path, NxRom_Problem()->error, error);
    assert(NxRom_Problem()->error == error);
    assert(NxRom_Problem()->size == size);
    if (region)
        assert(strcmp(NxRom_Problem()->region, region) == 0);
    assert(NxRom_Data() == NULL);
    assert(access(tmp, F_OK) != 0);
    verify_file(pack, "untouched", 9);
    assert(remove(pack) == 0);
}

static Header header(const void *data, size_t bytes)
{
    Header h = {0};
    memcpy(h.magic, kMagic, sizeof(h.magic));
    h.format = PACK_FORMAT;
    h.artVersion = 0; /* older synthetic pack: never try to load game assets */
    h.count = 1;
    h.size = sizeof(h) + bytes;
    strcpy(h.entries[0].name, "rom");
    h.entries[0].at = sizeof(h);
    h.entries[0].size = bytes;
    h.entries[0].crc = (uint32_t)crc32(0, data, bytes);
    h.crc = HeaderCrc(&h);
    return h;
}

static void pack_file(const char *path, Header h, const void *data, size_t bytes, bool reseal)
{
    if (reseal)
        h.crc = HeaderCrc(&h);
    FILE *f = fopen(path, "wb");
    assert(f);
    assert(fwrite(&h, sizeof(h), 1, f) == 1);
    assert(fwrite(data, 1, bytes, f) == bytes);
    assert(fclose(f) == 0);
}

static void expect_state(NxRomState expected)
{
    NxRomState actual = NxRom_LoadPack();
    if (actual != expected)
        fprintf(stderr, "pack state %d, wanted %d\n", actual, expected);
    assert(actual == expected);
    assert(NxRom_Data() == NULL);
}

static void pack_tests(void)
{
    char pack[640], tmp[640];
    paths(pack, tmp);
    /* One tiny synthetic range; no actual ROM bytes or game art. */
    const uint32_t payload[] = {1, 128, 4, 0x42a75311};
    Header good = header(payload, sizeof(payload));
    Header h;
    expect_state(NX_ROM_NEEDED);

    pack_file(pack, good, payload, sizeof(payload), true);
    expect_state(NX_ROM_AGAIN);
    assert(remove(pack) == 0);
    /* Complete .tmp from a dropped power/rename gets recovered. */
    pack_file(tmp, good, payload, sizeof(payload), true);
    expect_state(NX_ROM_AGAIN);
    assert(access(tmp, F_OK) != 0 && access(pack, F_OK) == 0);
    assert(remove(pack) == 0);
    /* A bad .tmp is instead discarded, not promoted. */
    pack_file(tmp, good, payload, sizeof(payload) - 1, true);
    expect_state(NX_ROM_NEEDED);
    assert(access(tmp, F_OK) != 0 && access(pack, F_OK) != 0);

    write_file(pack, "short", 5);
    expect_state(NX_ROM_DAMAGED);
    h = good; h.magic[0] ^= 1;
    pack_file(pack, h, payload, sizeof(payload), true);
    expect_state(NX_ROM_DAMAGED);
    h = good; h.format++;
    pack_file(pack, h, payload, sizeof(payload), true);
    expect_state(NX_ROM_DAMAGED);
    h = good; h.count = PACK_ENTRIES + 1;
    pack_file(pack, h, payload, sizeof(payload), true);
    expect_state(NX_ROM_DAMAGED);
    h = good; h.entries[0].at = UINT64_MAX;
    pack_file(pack, h, payload, sizeof(payload), true);
    expect_state(NX_ROM_DAMAGED);
    h = good; h.entries[0].size = UINT64_MAX;
    pack_file(pack, h, payload, sizeof(payload), true);
    expect_state(NX_ROM_DAMAGED);
    pack_file(pack, good, payload, sizeof(payload) - 1, true);
    expect_state(NX_ROM_DAMAGED);
    h = good; h.entries[0].crc ^= 1;
    pack_file(pack, h, payload, sizeof(payload), true);
    expect_state(NX_ROM_DAMAGED);
    h = good; h.crc ^= 1;
    pack_file(pack, h, payload, sizeof(payload), false);
    /* A torn header is deliberately recoverable if the ROM entry is intact. */
    expect_state(NX_ROM_AGAIN);
    h.entries[0].crc ^= 1;
    pack_file(pack, h, payload, sizeof(payload), false);
    expect_state(NX_ROM_DAMAGED);

    /* Correct outer CRC, invalid nested range table. */
    const uint32_t malformed[][4] = {
        {65, 128, 4, 0},          /* too many ranges */
        {2, 128, 4, 0},           /* truncated range metadata */
        {1, NX_ROM_SIZE, 4, 0},  /* destination outside ROM */
        {1, 128, 8, 0},           /* source data truncated */
        {1, 128, UINT32_MAX, 0},  /* size overflow */
    };
    for (size_t i = 0; i < sizeof(malformed) / sizeof(malformed[0]); i++)
    {
        pack_file(pack, header(malformed[i], sizeof(malformed[i])), malformed[i],
                  sizeof(malformed[i]), true);
        expect_state(NX_ROM_DAMAGED);
    }
    assert(remove(pack) == 0);
    gNxLowMemory = true;
    expect_state(NX_ROM_PROBLEM);
    assert(NxRom_Problem()->error == NX_ROM_APPLET);
    gNxLowMemory = false;
    puts("Pack validation and recovery passed");
}

int main(int argc, char **argv)
{
    assert(argc >= 3);
    directory = argv[1];
    if (strcmp(argv[2], "pack") == 0)
        pack_tests();
    else
    {
        assert(argc == 6 || argc == 7);
        rejected(argv[3], (NxRomError)atoi(argv[4]), (uint32_t)strtoul(argv[5], NULL, 10),
                 argc == 7 ? argv[6] : NULL);
    }
    return 0;
}
