/* ROM-free regression tests of the actual portable production modules. */
#include <assert.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fe_smooth.h"
#include "nx_ed25519.h"
#include "nx_fold.h"
#include "nx_orient.h"
#include "nx_platform.h"
#include "nx_sha1.h"
#include "nx_sha256.h"

void NxLog_Write(int channel, const char *fmt, ...)
{
    (void)channel;
    (void)fmt;
}

static void hex(const char *s, uint8_t *out, size_t n)
{
    assert(strlen(s) == 2 * n);
    for (size_t i = 0; i < n; ++i)
    {
        unsigned v;
        assert(sscanf(s + 2 * i, "%2x", &v) == 1);
        out[i] = (uint8_t)v;
    }
}

static void hashes(void)
{
    uint8_t bytes[129];
    char sha1[41], sha256[65];
    NxSha256 s;

    for (unsigned i = 0; i < sizeof(bytes); ++i)
        bytes[i] = (uint8_t)i;
    /* SHA-1's production interface accepts block-aligned input. */
    NxSha1_Hex(bytes, 64, sha1, NULL);
    assert(strcmp(sha1, "c6138d514ffa2135bfce0ed0b8fac65669917ec7") == 0);
    NxSha256_Start(&s);
    NxSha256_Hex(&s, sha256);
    assert(strcmp(sha256, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855") == 0);
    NxSha256_Add(&s, "abc", 3);
    NxSha256_Hex(&s, sha256);
    assert(strcmp(sha256, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad") == 0);
    for (size_t split = 0; split <= sizeof(bytes); ++split)
    {
        NxSha256_Start(&s);
        NxSha256_Add(&s, bytes, split);
        NxSha256_Add(&s, bytes + split, sizeof(bytes) - split);
        NxSha256_Hex(&s, sha256);
        assert(strcmp(sha256, "5099c6a56203f9687f7d33f4bfdf576d31dc91f6b695ecea38b2770c87631135") == 0);
    }
    puts("SHA-1/SHA-256 known answers and streaming splits passed");
}

static void signatures(void)
{
    /* RFC 8032 section 7.1, test 1 (empty message), test 2 (one byte). */
    uint8_t sig[64], key[32], message = 0x72;
    hex("d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a", key, 32);
    hex("e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e06522490155"
        "5fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b", sig, 64);
    assert(NxEd25519_Good(sig, "", 0, key));
    assert(!NxEd25519_Good(sig, "x", 1, key));
    for (unsigned i = 0; i < sizeof(sig); ++i)
    {
        sig[i] ^= 1;
        assert(!NxEd25519_Good(sig, "", 0, key));
        sig[i] ^= 1;
    }
    memset(sig + 32, 0xff, 32); /* noncanonical scalar */
    assert(!NxEd25519_Good(sig, "", 0, key));
    hex("3d4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c", key, 32);
    hex("92a009a9f0d4cab8720e820b5f642540a2b27b5416503f8fb3762223ebdb69da"
        "085ac1e43e15996e458f3613d0f11d8c387b2eaeb4302aeeb00d291612bb0c00", sig, 64);
    assert(NxEd25519_Good(sig, &message, 1, key));
    message ^= 1;
    assert(!NxEd25519_Good(sig, &message, 1, key));
    puts("Ed25519 RFC vectors, modified signatures/messages and scalar rejection passed");
}

static int samples(NxOrient *o, uint64_t *t, float x, float y, float z, int count)
{
    int result = o->turn;
    for (int i = 0; i < count; ++i)
    {
        *t += 50000;
        result = NxOrient_Feed(o, x, y, z, *t);
    }
    return result;
}

static void display(void)
{
    NxOrient o;
    uint64_t t = 1;
    NxOrient_Reset(&o);
    assert(samples(&o, &t, 0, 1, 0, 20) == 0);
    assert(samples(&o, &t, -1, 0, 0, 5) == 0); /* not held long enough */
    assert(samples(&o, &t, -1, 0, 0, 20) == 1);
    assert(samples(&o, &t, 2, 0, 0, 20) == 1); /* shake */
    assert(samples(&o, &t, 0, 0, 1, 20) == 1); /* lying flat */
    assert(samples(&o, &t, 0, -1, 0, 20) == 1); /* upside down */
    assert(samples(&o, &t, 1, 0, 0, 20) == 3);
    assert(samples(&o, &t, 0, 1, 0, 20) == 0);

    NxFoldRect r, deck;
    float middle, half;
    NxFold_Set(false, 0, 0, 0, 0);
    NxFold_SetInsets(12, 16, 3, 4);
    NxFold_Frame(800, 1200, true);
    r = NxFold_Picture();
    assert(r.width == 800 && r.height == 1200 && !NxFold_Deck(NULL));
    NxFold_Set(true, 0, 580, 800, 40);
    NxFold_Frame(800, 1200, true);
    r = NxFold_Picture();
    assert(r.height == 580 && NxFold_Deck(&deck) && deck.y == 620 && deck.height == 580);
    assert(NxFold_PictureInsets().bottom == 0 && NxFold_PictureInsets().top == 12);
    NxFold_Frame(800, 1200, false);
    assert(!NxFold_Deck(NULL) && NxFold_PictureInsets().bottom == 16);
    NxFold_Set(true, 390, 0, 20, 1200);
    NxFold_Frame(800, 1200, true);
    assert(NxFold_Upright(&middle, &half) && middle == 400 && half == 10);
    NxFold_Set(true, 0, 10, 800, 5);
    NxFold_Frame(800, 1200, true);
    assert(!NxFold_Deck(NULL) && !NxFold_Upright(&middle, &half));
    puts("Orientation hysteresis, shake/flat rejection and fold/inset layout passed");
}

static void pixels(void)
{
    uint8_t solid[] = {4, 8, 12, 255}, transparent[] = {17, 18, 19, 0};
    uint8_t colors[256 * 4];
    uint32_t palette[256];
    int count;
    uint8_t *p;

    for (int factor = 1; factor <= 4; ++factor)
    {
        p = FeSmooth_Upscale(solid, 1, 1, factor, true, palette, &count);
        assert(p && count == 2 && palette[0] == 0);
        for (int i = 0; i < factor * factor; ++i)
            assert(p[i] == 1);
        free(p);
        p = FeSmooth_Upscale(transparent, 1, 1, factor, false, palette, &count);
        assert(p && count == 1);
        for (int i = 0; i < factor * factor; ++i)
            assert(p[i] == 0);
        free(p);
    }
    for (int i = 0; i < 256; ++i)
    {
        colors[4 * i] = (uint8_t)i;
        colors[4 * i + 1] = colors[4 * i + 2] = 0;
        colors[4 * i + 3] = 255;
    }
    /* Transparent plus 256 distinct opaque colors exceeds the palette. */
    assert(FeSmooth_Upscale(colors, 256, 1, 2, false, palette, &count) == NULL);
    puts("Pixel upscale dimensions, palette, transparency and capacity passed");
}

int main(void)
{
    hashes();
    signatures();
    display();
    pixels();
    return 0;
}
