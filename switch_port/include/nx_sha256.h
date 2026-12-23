/* SHA-256, of what is downloaded (nx_fetch.c). */
#ifndef NX_SHA256_H
#define NX_SHA256_H

#include <stddef.h>
#include <stdint.h>

typedef struct
{
    uint32_t h[8];
    uint8_t block[64];
    uint64_t size; /* of what has been added */
} NxSha256;

void NxSha256_Start(NxSha256 *s);
void NxSha256_Add(NxSha256 *s, const void *data, size_t size);
/* Of all added so far (more can be added after), as 64 digits. */
void NxSha256_Hex(const NxSha256 *s, char hex[65]);

#endif
