/*
 * Minimal ZIP reader for importing a ROM packaged in a .zip archive
 * (Store and Deflate via zlib). Used by nx_rom.c and nx_gameboy.c.
 */
#ifndef NX_ZIP_H
#define NX_ZIP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

typedef enum
{
    NX_ZIP_OK,
    NX_ZIP_NOT_ZIP, /* does not begin with a ZIP local file header */
    NX_ZIP_BAD,     /* malformed, encrypted, unsupported, or CRC mismatch */
    NX_ZIP_NO_ROM,  /* valid ZIP, but no matching ROM entry found */
    NX_ZIP_UNREAD,  /* I/O or allocation failure while reading the archive */
} NxZipResult;

/*
 * Extracts the first matching ROM entry (or the sole real file, if the archive
 * contains only one non-junk file) from an already-open .zip file into out.
 * exts is a NULL-terminated list of lowercase extensions (e.g. ".gba", ".gbc").
 * Stops decompressing as soon as output would exceed maxSize, setting *more = true
 * so callers can reject oversized files without allocating extra memory.
 */
NxZipResult NxZip_ExtractRom(FILE *file, const char *const *exts, uint8_t *out, size_t maxSize, size_t *outSize,
                             bool *more);

#endif
