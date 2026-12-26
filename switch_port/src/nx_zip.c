/*
 * Minimal ZIP reader for importing a ROM from a .zip archive (Store and
 * Deflate via zlib). Reads the Central Directory so archives with data
 * descriptors (zeroed local header sizes) are handled cleanly.
 */
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#include "nx_zip.h"

#define ZIP_SIG_LOCAL 0x04034b50u
#define ZIP_SIG_CD    0x02014b50u
#define ZIP_SIG_EOCD  0x06054b50u

#define ZIP_MAX_TAIL  (22u + 65535u)
#define ZIP_MAX_CD    (16u << 20)
#define ZIP_IN_CHUNK  16384u

typedef struct
{
    bool valid;
    uint16_t flags;
    uint16_t method;
    uint32_t crc;
    uint32_t compSize;
    uint32_t uncompSize;
    uint32_t localOff;
} ZipEntry;

static uint16_t Le16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t Le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static char LowerAscii(char c)
{
    return (c >= 'A' && c <= 'Z') ? (char)(c + ('a' - 'A')) : c;
}

static bool EndsWithCI(const char *name, size_t nameLen, const char *ext)
{
    size_t extLen = strlen(ext);

    if (nameLen < extLen)
        return false;
    for (size_t i = 0; i < extLen; i++)
    {
        if (LowerAscii(name[nameLen - extLen + i]) != LowerAscii(ext[i]))
            return false;
    }
    return true;
}

static bool MatchesAnyExt(const char *name, size_t nameLen, const char *const *exts)
{
    if (exts == NULL)
        return false;
    for (size_t i = 0; exts[i] != NULL; i++)
    {
        if (EndsWithCI(name, nameLen, exts[i]))
            return true;
    }
    return false;
}

static bool StartsWith(const char *s, size_t len, const char *prefix)
{
    size_t pLen = strlen(prefix);

    return len >= pLen && memcmp(s, prefix, pLen) == 0;
}

/* Skips empty entries, directories, and macOS metadata files (__MACOSX/, ._*). */
static bool IsJunkEntry(const char *name, size_t len)
{
    size_t base = 0;

    if (len == 0 || name[len - 1] == '/')
        return true;
    if (StartsWith(name, len, "__MACOSX/"))
        return true;
    for (size_t i = 0; i < len; i++)
    {
        if (name[i] == '/' || name[i] == '\\')
            base = i + 1;
    }
    return (len - base >= 2 && name[base] == '.' && name[base + 1] == '_');
}

static NxZipResult ExtractStored(FILE *file, const ZipEntry *entry, uint8_t *out, size_t maxSize, size_t *outSize,
                                 bool *more)
{
    size_t toRead = (size_t)entry->compSize < maxSize ? (size_t)entry->compSize : maxSize;
    size_t got = 0;

    while (got < toRead)
    {
        size_t n = fread(out + got, 1, toRead - got, file);

        if (n == 0)
            return ferror(file) ? NX_ZIP_UNREAD : NX_ZIP_BAD;
        got += n;
    }
    if ((size_t)entry->compSize > maxSize || (size_t)entry->uncompSize > maxSize)
    {
        *outSize = got;
        *more = true;
        return NX_ZIP_OK;
    }
    if ((uint32_t)crc32(0u, out, (uInt)got) != entry->crc)
        return NX_ZIP_BAD;
    *outSize = got;
    *more = false;
    return NX_ZIP_OK;
}

static NxZipResult ExtractDeflated(FILE *file, const ZipEntry *entry, uint8_t *out, size_t maxSize, size_t *outSize,
                                   bool *more)
{
    z_stream zs;
    uint8_t inBuf[ZIP_IN_CHUNK];
    uint32_t rem = entry->compSize;
    size_t written = 0;
    int ret;

    memset(&zs, 0, sizeof(zs));
    if (inflateInit2(&zs, -MAX_WBITS) != Z_OK)
        return NX_ZIP_UNREAD;

    for (;;)
    {
        if (zs.avail_in == 0 && rem > 0)
        {
            size_t want = rem < ZIP_IN_CHUNK ? (size_t)rem : (size_t)ZIP_IN_CHUNK;
            size_t got = fread(inBuf, 1, want, file);

            if (got == 0)
            {
                NxZipResult err = ferror(file) ? NX_ZIP_UNREAD : NX_ZIP_BAD;

                inflateEnd(&zs);
                return err;
            }
            rem -= (uint32_t)got;
            zs.next_in = inBuf;
            zs.avail_in = (uInt)got;
        }

        if (written < maxSize)
        {
            size_t space = maxSize - written;
            uInt avail = space > (size_t)0xFFFFFFFFu ? 0xFFFFFFFFu : (uInt)space;

            zs.next_out = out + written;
            zs.avail_out = avail;
            ret = inflate(&zs, Z_NO_FLUSH);
            written += (size_t)(avail - zs.avail_out);
        }
        else
        {
            uint8_t probe = 0;

            zs.next_out = &probe;
            zs.avail_out = 1u;
            ret = inflate(&zs, Z_NO_FLUSH);
            if (zs.avail_out == 0u)
            {
                inflateEnd(&zs);
                *outSize = maxSize;
                *more = true;
                return NX_ZIP_OK;
            }
        }

        if (ret == Z_STREAM_END)
            break;
        if (ret != Z_OK && ret != Z_BUF_ERROR)
        {
            inflateEnd(&zs);
            return NX_ZIP_BAD;
        }
        if (ret == Z_BUF_ERROR && zs.avail_in == 0 && rem == 0)
        {
            inflateEnd(&zs);
            return NX_ZIP_BAD;
        }
    }

    inflateEnd(&zs);
    if ((uint32_t)crc32(0u, out, (uInt)written) != entry->crc)
        return NX_ZIP_BAD;
    *outSize = written;
    *more = false;
    return NX_ZIP_OK;
}

NxZipResult NxZip_ExtractRom(FILE *file, const char *const *exts, uint8_t *out, size_t maxSize, size_t *outSize,
                             bool *more)
{
    uint8_t magic[4];
    long fileSizeLong;
    uint64_t fileSize;
    size_t tailSize;
    uint8_t *tail = NULL;
    uint8_t *cd = NULL;
    size_t eocdPos = 0;
    bool foundEocd = false;
    uint16_t diskNum, cdDisk, entryCount;
    uint32_t cdSize, cdOff;
    ZipEntry chosen = {0}, fallback = {0};
    size_t fileCount = 0;
    uint8_t lh[30];
    uint64_t dataOff;
    NxZipResult res = NX_ZIP_BAD;

    *outSize = 0;
    *more = false;
    if (file == NULL || out == NULL)
        return NX_ZIP_UNREAD;

    if (fseek(file, 0, SEEK_SET) != 0)
        return NX_ZIP_UNREAD;
    if (fread(magic, 1, sizeof(magic), file) != sizeof(magic))
        return ferror(file) ? NX_ZIP_UNREAD : NX_ZIP_NOT_ZIP;
    if (Le32(magic) != ZIP_SIG_LOCAL)
        return NX_ZIP_NOT_ZIP;

    if (fseek(file, 0, SEEK_END) != 0)
        return NX_ZIP_UNREAD;
    fileSizeLong = ftell(file);
    if (fileSizeLong < 0)
        return NX_ZIP_UNREAD;
    fileSize = (uint64_t)fileSizeLong;
    if (fileSize < 22u)
        return NX_ZIP_BAD;

    tailSize = fileSize < (uint64_t)ZIP_MAX_TAIL ? (size_t)fileSize : (size_t)ZIP_MAX_TAIL;
    tail = malloc(tailSize);
    if (tail == NULL)
        return NX_ZIP_UNREAD;
    if (fseek(file, (long)(fileSize - (uint64_t)tailSize), SEEK_SET) != 0 || fread(tail, 1, tailSize, file) != tailSize)
    {
        res = NX_ZIP_UNREAD;
        goto done;
    }

    for (size_t i = tailSize - 22u;; i--)
    {
        if (Le32(tail + i) == ZIP_SIG_EOCD)
        {
            uint16_t commentLen = Le16(tail + i + 20u);

            if (i + 22u + (size_t)commentLen == tailSize)
            {
                eocdPos = i;
                foundEocd = true;
                break;
            }
        }
        if (i == 0)
            break;
    }
    if (!foundEocd)
        goto done;

    diskNum = Le16(tail + eocdPos + 4u);
    cdDisk = Le16(tail + eocdPos + 6u);
    entryCount = Le16(tail + eocdPos + 10u);
    cdSize = Le32(tail + eocdPos + 12u);
    cdOff = Le32(tail + eocdPos + 16u);
    if (diskNum != 0u || cdDisk != 0u)
        goto done;
    if (entryCount == 0xFFFFu || cdSize == 0xFFFFFFFFu || cdOff == 0xFFFFFFFFu)
        goto done;
    if (cdSize == 0u || cdSize > ZIP_MAX_CD || (uint64_t)cdOff + (uint64_t)cdSize > fileSize)
        goto done;

    cd = malloc((size_t)cdSize);
    if (cd == NULL)
    {
        res = NX_ZIP_UNREAD;
        goto done;
    }
    if (fseek(file, (long)cdOff, SEEK_SET) != 0 || fread(cd, 1, (size_t)cdSize, file) != (size_t)cdSize)
    {
        res = NX_ZIP_UNREAD;
        goto done;
    }

    {
        size_t pos = 0;

        for (uint16_t i = 0; i < entryCount; i++)
        {
            uint16_t nameLen, extraLen, commentLen;
            const char *name;
            ZipEntry e;

            if (pos + 46u > (size_t)cdSize || Le32(cd + pos) != ZIP_SIG_CD)
                goto done;
            nameLen = Le16(cd + pos + 28u);
            extraLen = Le16(cd + pos + 30u);
            commentLen = Le16(cd + pos + 32u);
            if (pos + 46u + (size_t)nameLen + (size_t)extraLen + (size_t)commentLen > (size_t)cdSize)
                goto done;

            name = (const char *)(cd + pos + 46u);
            memset(&e, 0, sizeof(e));
            e.valid = true;
            e.flags = Le16(cd + pos + 8u);
            e.method = Le16(cd + pos + 10u);
            e.crc = Le32(cd + pos + 16u);
            e.compSize = Le32(cd + pos + 20u);
            e.uncompSize = Le32(cd + pos + 24u);
            e.localOff = Le32(cd + pos + 42u);

            if (!IsJunkEntry(name, (size_t)nameLen))
            {
                if (!fallback.valid)
                    fallback = e;
                fileCount++;
                if (!chosen.valid && MatchesAnyExt(name, (size_t)nameLen, exts))
                    chosen = e;
            }
            pos += 46u + (size_t)nameLen + (size_t)extraLen + (size_t)commentLen;
        }
    }

    if (!chosen.valid)
    {
        if (fileCount == 1u && fallback.valid)
            chosen = fallback;
        else
        {
            res = NX_ZIP_NO_ROM;
            goto done;
        }
    }

    if ((chosen.flags & 1u) != 0u || (chosen.method != 0u && chosen.method != 8u))
        goto done;
    if ((uint64_t)chosen.localOff + 30u > fileSize)
        goto done;
    if (fseek(file, (long)chosen.localOff, SEEK_SET) != 0 || fread(lh, 1, sizeof(lh), file) != sizeof(lh))
    {
        res = NX_ZIP_UNREAD;
        goto done;
    }
    if (Le32(lh) != ZIP_SIG_LOCAL)
        goto done;

    dataOff = (uint64_t)chosen.localOff + 30u + (uint64_t)Le16(lh + 26u) + (uint64_t)Le16(lh + 28u);
    if (dataOff + (uint64_t)chosen.compSize > fileSize)
        goto done;
    if (fseek(file, (long)dataOff, SEEK_SET) != 0)
    {
        res = NX_ZIP_UNREAD;
        goto done;
    }

    res = chosen.method == 0u ? ExtractStored(file, &chosen, out, maxSize, outSize, more)
                              : ExtractDeflated(file, &chosen, out, maxSize, outSize, more);

done:
    free(cd);
    free(tail);
    return res;
}
