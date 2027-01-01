/* Bounded sanitizer fuzz targets for the actual archive and manifest parsers.
 * All seeds are synthetic. The manifest target compiles the existing no-key
 * configuration so mutations reach parsing after the normal signature gate.
 * Signed verification itself is independently exercised by ci_io.py. */
#define _GNU_SOURCE
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(CI_FUZZ_ZIP)
#include "nx_zip.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    if (size == 0 || size > 65536)
        return 0;
    uint8_t guarded[1026];
    size_t n = 0, cap = (size_t)data[size - 1] * 4;
    bool more = false;
    const char *exts[] = {".gba", ".gbc", NULL};
    FILE *f = fmemopen((void *)data, size, "rb");
    if (f == NULL)
        return 0;
    memset(guarded, 0xa5, sizeof(guarded));
    NxZipResult result = NxZip_ExtractRom(f, exts, guarded + 1, cap, &n, &more);
    fclose(f);
    assert(guarded[0] == 0xa5);
    for (size_t i = cap + 1; i < sizeof(guarded); ++i)
        assert(guarded[i] == 0xa5);
    if (result == NX_ZIP_OK)
        assert(n <= cap);
    return 0;
}
#elif defined(CI_FUZZ_MANIFEST)
#include "../src/nx_update.c"

/* The linker may retain callbacks referenced by the unused HTTP sink
 * under sanitizers. The target must never leave the parser boundary. */
void NxLog_Write(int channel, const char *fmt, ...)
{
    (void)channel;
    (void)fmt;
    abort();
}
bool NxFetch_Stopped(NxFetch *f) { (void)f; abort(); }
bool NxFetch_Run(NxFetch *f) { (void)f; abort(); }
void NxFetch_Rest(NxFetch *f) { (void)f; abort(); }
int64_t NxFetch_FileSize(const char *path) { (void)path; abort(); }
bool NxFetch_Sum(NxFetch *f, FILE *file, NxSha256 *sha) { (void)f; (void)file; (void)sha; abort(); }
int NxHttp_Get(const char *url, int64_t from, bool test, const NxHttpSink *sink)
{
    (void)url; (void)from; (void)test; (void)sink; abort();
}
NxInstallFound NxInstall_Start(int argc, char **argv, int code) { (void)argc; (void)argv; (void)code; abort(); }
bool NxInstall_Able(void) { abort(); }
bool NxInstall_Stage(NxFetch *f) { (void)f; abort(); }
bool NxInstall_Swap(int from, int to) { (void)from; (void)to; abort(); }
bool NxInstall_Confirm(void) { abort(); }
void NxInstall_Launch(void) { abort(); }
const char *NxPlatform_DataDir(void) { abort(); }
bool NxPlatform_Headless(void) { abort(); }
NxSettings gNxSettings;
SDL_Thread *SDL_CreateThread(int (*work)(void *), const char *name, void *data)
{
    (void)work; (void)name; (void)data; abort();
}
void SDL_WaitThread(SDL_Thread *thread, int *status) { (void)thread; (void)status; abort(); }
int SDL_OpenURL(const char *url) { (void)url; abort(); }

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    if (size >= MOST)
        return 0;
    /* Read() mutates its NUL-terminated input. */
    char text[MOST];
    Release release;
    const char *why;
    memcpy(text, data, size);
    text[size] = '\0';
    if (Read(text, size, &release, &why))
    {
        assert(release.code > 0);
        assert(release.version[0] && release.tag[0]);
        assert(release.size >= 0 && release.size < 0x7fffffff);
        assert(memchr(release.version, 0, sizeof(release.version)));
        assert(memchr(release.tag, 0, sizeof(release.tag)));
        if (release.size != 0)
            assert(strlen(release.sha256) == 64 && release.name[0]);
    }
    return 0;
}
#else
#error choose one fuzz target
#endif

#ifdef CI_FUZZ_STANDALONE
/* A reproducible corpus mutation smoke test for systems without libFuzzer.
 * The hosted job uses Clang's coverage-guided fuzzer instead. */
static uint32_t rng = 0xa9ef3149u;
static uint32_t random_word(void)
{
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return rng;
}
int main(int argc, char **argv)
{
    unsigned long cases = 0;
    static uint8_t seed[65536], input[65536];
    for (int i = 1; i < argc; ++i)
    {
        FILE *f = fopen(argv[i], "rb");
        assert(f);
        size_t size = fread(seed, 1, sizeof(seed), f);
        fclose(f);
        LLVMFuzzerTestOneInput(seed, size);
        ++cases;
        for (unsigned j = 0; j < 2000; ++j)
        {
            size_t n = size;
            memcpy(input, seed, n);
            for (unsigned k = 0; k < 1 + j % 8 && n; ++k)
                input[random_word() % n] ^= (uint8_t)random_word();
            if (j % 4 == 0 && n)
                n = random_word() % n;
            if (j % 7 == 0 && n < sizeof(input))
                input[n++] = (uint8_t)random_word();
            LLVMFuzzerTestOneInput(input, n);
            ++cases;
        }
    }
    printf("%lu deterministic seed/mutation cases passed\n", cases);
    return 0;
}
#endif
