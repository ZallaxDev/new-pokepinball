/*
 * Looks for the game in files that must not carry it (scripts/audit_rom.sh,
 * which says what it finds and what it cannot).
 *
 *   audit ROM [-s MADE | -o OURS]... FILE...      exit status 1 if there is something of it
 *
 * MADE: a file of what is made from the ROM, looked for as it is. OURS: what is
 * known to be ours; a piece that is there too is nobody else's.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum
{
    RUN = 24,     /* bytes of the game in a row that count as a piece */
    LONG_RUN = 48, /* and where they are near black and its dither (Dim) */
    DARK = 32,    /* Dim: every channel is under this */
    DITHER = 2,   /* and moves so many levels */
    STEP = 4,     /* where one may start: the game aligns its data */
    DISTINCT = 7, /* different bytes it needs, and different steps between */
    STEPS = 5,    /* them: a run of zeros or of even steps is nobody's */
    TABLE = 1 << 26,
    SHOWN = 12,
};

typedef struct
{
    const char *name;
    uint8_t *data;
    size_t size;
    bool ours;
} Source;

static Source *sSources;
static uint32_t sSourceCount;
/* Open addressing: source + 1 and offset of each run, by its bytes. */
static struct
{
    uint32_t source, at;
} *sTable;
static size_t sUsed;

static void *Need(void *p)
{
    if (p == NULL)
        fprintf(stderr, "audit: no memory\n"), exit(2);
    return p;
}

static uint8_t *Read(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    uint8_t *data;

    if (f == NULL || fseek(f, 0, SEEK_END) != 0)
        perror(path), exit(2);
    *size = (size_t)ftell(f);
    rewind(f);
    data = Need(malloc(*size + 1));
    if (fread(data, 1, *size, f) != *size)
        perror(path), exit(2);
    fclose(f);
    return data;
}

static void AddSource(const char *name, uint8_t *data, size_t size, bool ours)
{
    sSources = Need(realloc(sSources, (sSourceCount + 1) * sizeof(*sSources)));
    sSources[sSourceCount++] = (Source){name, data, size, ours};
}

/* Numbers of `size` bytes at even steps that change once at most (zeros and
 * then 1, 2, 3: a shade's ramp; a model's list of triangles has many such),
 * or counting by one or staying, but for a couple of jumps. */
static bool Counting(const uint8_t *p, int size)
{
    uint32_t last = 0, step = 0;
    int uneven = 0, jumps = 0;

    for (int i = 0; i < RUN / size; i++)
    {
        uint32_t v = p[i * size] | p[i * size + 1] << 8;

        if (size == 4)
            v |= (uint32_t)(p[i * size + 2] << 16) | (uint32_t)p[i * size + 3] << 24;
        if (i == 1)
            step = v - last;
        if (i > 0)
            uneven += v - last != step, jumps += v - last > 1;
        if (i > 0)
            step = v - last;
        last = v;
    }
    return uneven <= 1 || jumps <= 2;
}

static bool Plain(const uint8_t *p)
{
    uint64_t bytes[4] = {0}, steps[4] = {0};
    int distinct = 0, different = 0;

    for (int i = 0; i < RUN; i++)
    {
        uint8_t step = i > 0 ? p[i] - p[i - 1] : 0;

        bytes[p[i] >> 6] |= 1ull << (p[i] & 63);
        if (i > 0)
            steps[step >> 6] |= 1ull << (step & 63);
    }
    for (int i = 0; i < 4; i++)
        distinct += __builtin_popcountll(bytes[i]), different += __builtin_popcountll(steps[i]);
    return distinct < DISTINCT || different < STEPS || Counting(p, 2) || Counting(p, 4);
}

/* Opaque pixels of one near black, but for the dither of what the port draws
 * or the grain of its own art: two such areas have the same few colours, in an
 * order that is noise, and agree over some pixels by chance. */
static bool Dim(const uint8_t *p)
{
    for (int i = 3; i < RUN; i += 4)
        if (p[i] != 255)
            return false;
    for (int c = 0; c < 3; c++)
    {
        int low = p[c], high = p[c];

        for (int i = c + 4; i < RUN; i += 4)
            low = p[i] < low ? p[i] : low, high = p[i] > high ? p[i] : high;
        if (high - low > DITHER || high >= DARK)
            return false;
    }
    return true;
}

/* How many bytes from `p` on, of the `left` there are, have to be the same. */
static size_t Run(const uint8_t *p, size_t left)
{
    size_t run = Dim(p) ? LONG_RUN : RUN;

    return run <= left ? run : 0;
}

static size_t Slot(const uint8_t *p, size_t run)
{
    uint64_t v[LONG_RUN / 8], h = 0;

    memcpy(v, p, run);
    for (size_t i = 0; i < run / 8; i++)
        h = (h ^ v[i]) * 0x9E3779B97F4A7C15ull, h ^= h >> 32;
    return (size_t)h & (TABLE - 1);
}

static void Index(uint32_t source)
{
    const Source *s = &sSources[source];

    for (size_t at = 0; at + RUN <= s->size; at += s->ours ? 2 : STEP)
    {
        size_t slot, run = Run(s->data + at, s->size - at);
        bool known = false;

        if (run == 0 || Plain(s->data + at))
            continue;
        for (slot = Slot(s->data + at, run); sTable[slot].source != 0 && !known; slot = (slot + 1) & (TABLE - 1))
        {
            const Source *other = &sSources[sTable[slot].source - 1];

            known = sTable[slot].at + run <= other->size && memcmp(other->data + sTable[slot].at, s->data + at, run) == 0;
        }
        if (known)
            continue;
        if (++sUsed > TABLE / 2)
            fprintf(stderr, "audit: too many pieces\n"), exit(2);
        sTable[slot].source = source + 1, sTable[slot].at = (uint32_t)at;
    }
}

/* What reads as the BIOS's LZ77 at `at`, unpacked; NULL if it does not. */
static uint8_t *Unpack(const uint8_t *rom, size_t romSize, size_t at, size_t *size)
{
    size_t want = rom[at + 1] | rom[at + 2] << 8 | (size_t)rom[at + 3] << 16, got = 0, p = at + 4;
    uint8_t *out;

    if (want < 64 || want > 0x20000 || want % 4 != 0)
        return NULL;
    out = Need(malloc(want));
    while (got < want && p < romSize)
    {
        uint8_t flags = rom[p++];

        for (int bit = 0; bit < 8 && got < want; bit++, flags <<= 1)
        {
            if (p + 2 > romSize)
                goto bad;
            if (flags & 0x80)
            {
                size_t n = (rom[p] >> 4) + 3, back = ((rom[p] & 15) << 8 | rom[p + 1]) + 1;

                p += 2;
                if (back > got)
                    goto bad;
                for (; n > 0 && got < want; n--, got++)
                    out[got] = out[got - back];
            }
            else
                out[got++] = rom[p++];
        }
    }
    if (got == want)
        return *size = want, out;
bad:
    free(out);
    return NULL;
}

static void Sources(const char *path, char **made, int madeCount)
{
    size_t size, count;
    uint8_t *rom = Read(path, &size);
    uint32_t *wide;

    /* First what is ours, so that the same piece elsewhere is not taken in. */
    for (int i = 0; i < madeCount; i++)
    {
        uint8_t *data = Read(made[i * 2], &count);

        AddSource(made[i * 2], data, count, made[i * 2 - 1][1] == 'o');
    }
    for (uint32_t i = 0, next = 0; i < sSourceCount; i++)
        if (sSources[i].ours)
        {
            Source s = sSources[i];

            sSources[i] = sSources[next], sSources[next++] = s;
        }
    AddSource("ROM", rom, size, false);
    for (size_t at = 0; at + 8 < size; at += 4)
    {
        uint8_t *data;

        if (rom[at] == 0x10 && (data = Unpack(rom, size, at, &count)) != NULL)
            AddSource("unpacked", data, count, false);
    }
    /* Halfwords as GBA colours, in the two forms the port gives them. */
    for (int form = 0; form < 2; form++)
    {
        wide = Need(malloc(size * 2));
        for (size_t i = 0; i < size / 2; i++)
        {
            uint32_t c = rom[i * 2] | rom[i * 2 + 1] << 8, r = c & 31, g = c >> 5 & 31, b = c >> 10 & 31;

            if (c >= 0x8000)
                wide[i] = 0;
            else if (form == 0)
                wide[i] = 0xFF000000u | (b << 3 | b >> 2) << 16 | (g << 3 | g >> 2) << 8 | (r << 3 | r >> 2);
            else
                ((uint16_t *)wide)[i] = (uint16_t)(r << 11 | (g << 1 | g >> 4) << 5 | b);
        }
        AddSource(form == 0 ? "colours" : "RGB565", (uint8_t *)wide, form == 0 ? size * 2 : size, false);
    }
    sTable = Need(calloc(TABLE, sizeof(*sTable)));
    for (uint32_t i = 0; i < sSourceCount; i++)
        Index(i);
    printf("%zu different pieces of the game to look for\n", sUsed);
}

typedef struct
{
    size_t at, size, origin;
    const char *source;
} Found;

static int Longer(const void *a, const void *b)
{
    const Found *x = a, *y = b;

    return (x->size < y->size) - (x->size > y->size);
}

static size_t Search(const char *path)
{
    Found *found = NULL;
    size_t size, count = 0, total = 0;
    uint8_t *data = Read(path, &size);

    for (size_t at = 0; at + RUN <= size; at++)
    {
        Found best = {.at = at};
        size_t run = Run(data + at, size - at);

        if (run == 0)
            continue;
        for (size_t slot = Slot(data + at, run); sTable[slot].source != 0; slot = (slot + 1) & (TABLE - 1))
        {
            const Source *s = &sSources[sTable[slot].source - 1];
            size_t n = 0, origin = sTable[slot].at;

            if (s->ours)
                continue;
            while (at + n < size && origin + n < s->size && data[at + n] == s->data[origin + n])
                n++;
            if (n >= run && n > best.size)
                best.size = n, best.origin = origin, best.source = s->name;
        }
        if (best.size == 0)
            continue;
        if (count % 1024 == 0)
            found = Need(realloc(found, (count + 1024) * sizeof(*found)));
        found[count++] = best;
        total += best.size;
        at += best.size - 1;
    }
    printf("%-9s %s: %zu bytes, %zu pieces, %zu bytes in them\n", count > 0 ? "GAME DATA" : "clean", path, size, count,
           total);
    if (count > 0)
        qsort(found, count, sizeof(*found), Longer);
    for (size_t i = 0; i < count && i < SHOWN; i++)
    {
        printf("    %#zx: %zu bytes of %s %#zx:", found[i].at, found[i].size, found[i].source, found[i].origin);
        for (int k = 0; k < RUN; k++)
            printf(" %02x", data[found[i].at + k]);
        printf("\n");
    }
    free(found);
    free(data);
    return count;
}

int main(int argc, char **argv)
{
    size_t pieces = 0;
    int first = 2;

    while (first + 1 < argc && (strcmp(argv[first], "-s") == 0 || strcmp(argv[first], "-o") == 0))
        first += 2;
    if (argc <= first)
        return fprintf(stderr, "usage: %s ROM [-s MADE | -o OURS]... FILE...\n", argv[0]), 2;
    Sources(argv[1], argv + 3, (first - 2) / 2);
    for (int i = first; i < argc; i++)
        pieces += Search(argv[i]);
    return pieces > 0;
}
