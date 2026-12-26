/* SHA-1, which the ROMs are known by (nx_rom.c, nx_gameboy.c). */
#ifndef NX_SHA1_H
#define NX_SHA1_H

#include <stddef.h>
#include <stdint.h>

/* Of data, size bytes (a multiple of 64, as a ROM's are), as 40 digits.
 * progress (or NULL): told now and then how much is done, 0..1. */
void NxSha1_Hex(const uint8_t *data, size_t size, char hex[41], void (*progress)(float part));

#endif
