/* The player's small files, the saves: whole or not at all, whatever is cut
 * short (the power, the process) and with the disk full. Without the game's
 * headers. */
#ifndef NX_FILE_H
#define NX_FILE_H

#include <stdbool.h>
#include <stddef.h>

/* What was last written there: `path`, or its whole PATH.tmp when a cut left
 * `path` missing or short. False (and nothing useful in `data`) without either. */
bool NxFile_Read(const char *path, void *data, size_t size);
/* False, with errno, when it could not be: what was there before is there. (It
 * is to be tried again: a .tmp left beside a good `path` is not read.) */
bool NxFile_Write(const char *path, const void *data, size_t size);

#endif
