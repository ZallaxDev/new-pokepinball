/* Exercise the real ZIP importer with synthetic bytes, never a cartridge. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nx_zip.h"

int main(int argc, char **argv)
{
    uint8_t guarded[258];
    size_t n = 999, cap;
    bool more = false;
    FILE *f;
    const char *exts[] = {".gba", ".gbc", NULL};
    assert(argc == 6);
    f = fopen(argv[1], "rb");
    assert(f);
    cap = (size_t)strtoul(argv[3], NULL, 10);
    assert(cap <= 256);
    memset(guarded, 0xa5, sizeof(guarded));
    NxZipResult result = NxZip_ExtractRom(f, exts, guarded + 1, cap, &n, &more);
    fclose(f);
    if ((int)result != atoi(argv[2]))
        fprintf(stderr, "%s: got status %d, expected %s\n", argv[1], result, argv[2]);
    assert((int)result == atoi(argv[2]));
    assert(guarded[0] == 0xa5);
    for (size_t i = cap + 1; i < sizeof(guarded); ++i)
        assert(guarded[i] == 0xa5);
    if (result == NX_ZIP_OK)
    {
        assert(n == (size_t)strtoul(argv[4], NULL, 10));
        assert(more == (atoi(argv[5]) != 0));
        for (size_t i = 0; i < n; ++i)
            assert(guarded[i + 1] == (uint8_t)i);
    }
    return 0;
}
