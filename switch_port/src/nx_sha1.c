/* SHA-1: see nx_sha1.h. */
#include <stdio.h>

#include "nx_sha1.h"

static uint32_t Rol(uint32_t v, int n)
{
    return v << n | v >> (32 - n);
}

static void Sha1Block(uint32_t h[5], const uint8_t *p)
{
    uint32_t w[80], a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];

    for (int i = 0; i < 16; i++)
        w[i] = (uint32_t)p[i * 4] << 24 | p[i * 4 + 1] << 16 | p[i * 4 + 2] << 8 | p[i * 4 + 3];
    for (int i = 16; i < 80; i++)
        w[i] = Rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    for (int i = 0; i < 80; i++)
    {
        uint32_t f = i < 20   ? ((b & c) | (~b & d)) + 0x5A827999
                     : i < 40 ? (b ^ c ^ d) + 0x6ED9EBA1
                     : i < 60 ? ((b & c) | (b & d) | (c & d)) + 0x8F1BBCDC
                              : (b ^ c ^ d) + 0xCA62C1D6;
        uint32_t t = Rol(a, 5) + f + e + w[i];

        e = d, d = c, c = Rol(b, 30), b = a, a = t;
    }
    h[0] += a, h[1] += b, h[2] += c, h[3] += d, h[4] += e;
}

void NxSha1_Hex(const uint8_t *data, size_t size, char hex[41], void (*progress)(float part))
{
    uint32_t h[5] = {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0};
    uint8_t last[64] = {0x80};

    for (size_t i = 0; i < size; i += 64)
    {
        Sha1Block(h, data + i);
        if (progress != NULL && i % (256 * 1024) == 0)
            progress((float)i / size);
    }
    for (int i = 0; i < 8; i++)
        last[56 + i] = (uint8_t)((uint64_t)size * 8 >> (56 - 8 * i));
    Sha1Block(h, last);
    for (int i = 0; i < 5; i++)
        snprintf(hex + i * 8, 9, "%08x", (unsigned)h[i]);
}
