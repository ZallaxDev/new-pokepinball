/*
 * room.pack (nx_room.h): a board frame and table state, then the GBA memory
 * they point to (VRAM, palettes, OAM and the board rows streamed outside VRAM).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "nx_platform.h"
#include "nx_room.h"

#define ROOM_MAGIC "NRM1"
#define VRAM_BYTES 0x18000
#define ROW_BYTES (32 * 32)
#define ROWS 64

typedef struct
{
    char magic[4];
    uint32_t frameSize, stateSize, rows, plain; /* rows, plain: a bit per row present */
    uint32_t rowsHigh, plainHigh;
} Header;

typedef struct
{
    NxBoardFrame frame;
    NxTableState state;
    uint8_t vram[VRAM_BYTES];
    uint16_t palette[512], objPalette[256], oam[512];
    uint8_t rows[ROWS][ROW_BYTES], plain[ROWS][ROW_BYTES];
} Room;

static Room *sRoom;
static bool sTried;

static uint64_t Mask(const uint8_t *const *rows)
{
    uint64_t mask = 0;

    for (int i = 0; i < ROWS; i++)
        if (rows[i] != NULL)
            mask |= 1ull << i;
    return mask;
}

uint8_t *NxRoom_Pack(const NxBoardFrame *frame, const NxTableState *state, size_t *size)
{
    uint64_t rows = Mask(frame->rowTiles), plain = Mask(frame->plainRows);
    size_t n = sizeof(Header) + sizeof(*frame) + sizeof(*state) + VRAM_BYTES + (512 + 256 + 512) * 2
               + ((size_t)__builtin_popcountll(rows) + (size_t)__builtin_popcountll(plain)) * ROW_BYTES;
    Header h = {{'N', 'R', 'M', '1'}, sizeof(*frame), sizeof(*state), (uint32_t)rows, (uint32_t)plain,
                (uint32_t)(rows >> 32), (uint32_t)(plain >> 32)};
    NxBoardFrame copy = *frame;
    uint8_t *out = malloc(n), *p = out;

    if (out == NULL || frame->vram == NULL || frame->palette == NULL || frame->objPalette == NULL || frame->oam == NULL)
    {
        free(out);
        return NULL;
    }
    /* (Its pointers mean nothing elsewhere.) */
    copy.vram = NULL, copy.palette = copy.objPalette = copy.oam = NULL;
    memset(copy.rowTiles, 0, sizeof(copy.rowTiles));
    memset(copy.plainRows, 0, sizeof(copy.plainRows));
    copy.entered = false;
#define PUT(src, bytes) (memcpy(p, (src), (bytes)), p += (bytes))
    PUT(&h, sizeof(h));
    PUT(&copy, sizeof(copy));
    PUT(state, sizeof(*state));
    PUT(frame->vram, VRAM_BYTES);
    PUT(frame->palette, 512 * 2);
    PUT(frame->objPalette, 256 * 2);
    PUT(frame->oam, 512 * 2);
    for (int i = 0; i < ROWS; i++)
        if (frame->rowTiles[i] != NULL)
            PUT(frame->rowTiles[i], ROW_BYTES);
    for (int i = 0; i < ROWS; i++)
        if (frame->plainRows[i] != NULL)
            PUT(frame->plainRows[i], ROW_BYTES);
#undef PUT
    *size = n;
    return out;
}

static bool Read(FILE *f, void *to, size_t bytes)
{
    return fread(to, 1, bytes, f) == bytes;
}

bool NxRoom_Load(void)
{
    FILE *f;
    Header h;
    uint64_t rows, plain;
    bool good;

    if (sRoom != NULL || sTried)
        return sRoom != NULL;
    sTried = true;
    if ((f = NxPlatform_OpenBundled("room.pack")) == NULL)
    {
        NxLog_Write(NX_LOG_INFO, "room: no room.pack");
        return false;
    }
    sRoom = calloc(1, sizeof(*sRoom));
    good = sRoom != NULL && Read(f, &h, sizeof(h)) && memcmp(h.magic, ROOM_MAGIC, 4) == 0
           && h.frameSize == sizeof(NxBoardFrame) && h.stateSize == sizeof(NxTableState)
           && Read(f, &sRoom->frame, sizeof(sRoom->frame)) && Read(f, &sRoom->state, sizeof(sRoom->state))
           && Read(f, sRoom->vram, VRAM_BYTES) && Read(f, sRoom->palette, sizeof(sRoom->palette))
           && Read(f, sRoom->objPalette, sizeof(sRoom->objPalette)) && Read(f, sRoom->oam, sizeof(sRoom->oam));
    rows = good ? h.rows | (uint64_t)h.rowsHigh << 32 : 0;
    plain = good ? h.plain | (uint64_t)h.plainHigh << 32 : 0;
    for (int i = 0; good && i < ROWS; i++)
        sRoom->frame.rowTiles[i] = rows >> i & 1 ? (good = Read(f, sRoom->rows[i], ROW_BYTES), sRoom->rows[i]) : NULL;
    for (int i = 0; good && i < ROWS; i++)
        sRoom->frame.plainRows[i] = plain >> i & 1 ? (good = Read(f, sRoom->plain[i], ROW_BYTES), sRoom->plain[i]) : NULL;
    fclose(f);
    /* What indexes arrays: within them, or the file is not taken. */
    if (good)
    {
        const NxTableState *t = &sRoom->state;

        good = (t->table == 0 || t->table == 1) && t->actorCount <= NX_TABLE_MAX_ACTORS
               && t->spriteCount <= NX_TABLE_MAX_SPRITES && t->bossCount <= NX_TABLE_MAX_BOSSES;
        for (unsigned i = 0; good && i < t->actorCount; i++)
            good = (unsigned)t->actors[i].first + t->actors[i].count <= t->spriteCount;
        sRoom->state.nextTable = -1; /* a still moment: no board on its way */
        sRoom->state.backglass = NX_BACKGLASS_LOGO;
    }
    if (!good)
    {
        NxLog_Write(NX_LOG_ERROR, "room: room.pack is not this build's or is damaged");
        NxRoom_Free();
        return false;
    }
    sRoom->frame.vram = sRoom->vram;
    sRoom->frame.palette = sRoom->palette;
    sRoom->frame.objPalette = sRoom->objPalette;
    sRoom->frame.oam = sRoom->oam;
    sRoom->frame.entered = false;
    return true;
}

const NxBoardFrame *NxRoom_Frame(void)
{
    return sRoom != NULL ? &sRoom->frame : NULL;
}

NxTableState *NxRoom_State(void)
{
    return sRoom != NULL ? &sRoom->state : NULL;
}

void NxRoom_Free(void)
{
    free(sRoom);
    sRoom = NULL;
}
