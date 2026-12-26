/*
 * The frontend's 3D models (fe_dex_model.h), read and unpacked by a thread of
 * their own (some 10 ms on the Switch, which no frame must wait for): the
 * Pokédex's, one species in memory at a time, and the boards' cards', a few
 * of them, each with the picture last drawn of it.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL.h>
#include <zlib.h>

#include "fe_dex_model.h"
#include "fe_gb.h"
#include "fe_menu.h"
#include "nx_models.h"
#include "nx_platform.h"
#include "nx_settings.h"

#define SAMPLES 4
#ifdef __SWITCH__
/* Cards render over the live 3D table: skip 4x MSAA and per-frame mipmaps on
 * Switch (matching the board's AA=0 default) so a swaying caught-Pokemon card
 * never drops frames. Pokedex keeps 4x MSAA. */
#define CARD_SAMPLES 0
#else
#define CARD_SAMPLES SAMPLES
#endif
#define PACKED (FE_DEX_COUNT + FE_GB_SPECIES_END - FE_GB_SPECIES) /* this game's, and the Game Boy's by National number */
#define PITCH 0.21f    /* looked at from a little above */
#define DISTANCE 7.0f  /* the eye, in model units (the model's size is 1) */
#define MARGIN 0.05f   /* of the picture, free around it */
#define OUTLINE 0.0085f /* model units, as 0.48 of a 50 pixel Pokémon */
/* The cards', as scripts/pose_card.py poses them. */
#define CARDS 8             /* kept: the evolution cards on screen, and a few more */
#define CARD_ASPECT 1.5f    /* the portraits' 48 x 32 */
#define CARD_DISTANCE 5.0f
#define CARD_OUTLINE 0.014f /* half heights of the picture */
#define CARD_FADE 8         /* frames for one just read to come out of the white */
#define CARD_IDLE 600       /* frames without any before they are freed */

typedef struct
{
    uint32_t vertices, indices, width, height;
    float tall, reach, tint[3];
} Header;

/* What follows it in a card's. */
typedef struct
{
    float yaw, pitch, roll, zoom, x, y, scale;
    uint32_t same; /* 1: the indices, 2: the picture are the standing model's */
} View;

/* As dex_models.py packs them. */
typedef struct
{
    int16_t p[3];
    uint16_t uv[2];
    int8_t n[3], pad;
} Packed;

typedef struct
{
    float p[3], uv[2], n[3];
} Vertex;

typedef struct
{
    float mvp[16], model[16], tint[4], eye[4], known[4];
} Uniforms;

static const NxGfxLayout kLayout = {3,
                                    {{0, 3, NXG_ATTR_FLOAT, 0, offsetof(Vertex, p)},
                                     {1, 2, NXG_ATTR_FLOAT, 0, offsetof(Vertex, uv)},
                                     {2, 3, NXG_ATTR_FLOAT, 0, offsetof(Vertex, n)}},
                                    {sizeof(Vertex), 0},
                                    {false, false}};

/* The entry dex of models.pack, and the Game Boy tables' own (dex-gb of
 * models-gb.pack), which may come while this is in use. */
static struct
{
    FILE *file; /* NULL: not there */
    long at;    /* where the entry starts */
    bool tried;
    unsigned generation; /* of the packs when it was looked for */
} sPacks[2];
static uint32_t sTable[2][PACKED][3]; /* standing, on the card: offset, packed bytes, whole bytes */

/* What the thread makes; only its own until done is set. */
static struct
{
    int species;
    bool card, good;
    uint32_t micros;
    Header head;
    View view;
    Vertex *vertices;
    uint32_t *indices;
    uint8_t *pixels;
} sJob;
static SDL_Thread *sThread;
static SDL_atomic_t sDone;

/* One in the GPU. */
typedef struct
{
    Header head;
    View view;
    NxGfxBuffer *vertices, *indices;
    NxGfxTexture *texture;
} Model;

static Model sModel;
static int sSpecies = -1;

static NxGfxTexture *sColour, *sDepth, *sPicture;

static struct
{
    bool on;
    int species;
    Model model;
    NxGfxTexture *picture;
    float yaw, silhouette, bright;                /* as they are now */
    float drawnYaw, drawnSilhouette, drawnBright; /* as the picture has them */
    bool whole, drawnWhole;                       /* FeCardModel_Whole() */
    int shown;                                    /* frames it has had a picture */
    unsigned used;
} sCards[CARDS];
/* The cards asked for since they were last drawn. */
static struct
{
    int species, width;
    bool live, whole;
    float yaw, silhouette, bright;
} sWants[CARDS];
static int sWantCount, sWantLast;
static unsigned sCardClock, sCardIdle;
static bool sCardBad[PACKED];
static NxGfxTexture *sCardColour, *sCardDepth;

/* One of the two, its species from `first` on. */
static bool OpenPack(int which, const char *name, uint32_t first, uint32_t wanted)
{
    char magic[4];
    uint32_t count;
    FILE *f = NxModels_OpenEntry(name);

    if (f != NULL
        && ((sPacks[which].at = ftell(f)) < 0 || fread(magic, 1, 4, f) != 4 || memcmp(magic, "NXD2", 4) != 0
            || fread(&count, 4, 1, f) != 1 || count != wanted
            || fread(sTable[0] + first, sizeof(sTable[0][0]), count, f) != count
            || fread(sTable[1] + first, sizeof(sTable[1][0]), count, f) != count))
    {
        fclose(f);
        f = NULL;
    }
    sPacks[which].file = f;
    sPacks[which].tried = true;
    return f != NULL;
}

static void OpenPacks(void)
{
    if (!sPacks[0].tried && !OpenPack(0, "dex", 0, FE_DEX_COUNT))
        NxLog_Write(NX_LOG_ERROR, "the Pokédex's models: not found or unreadable, the frontend shows pictures");
    if (sPacks[1].file == NULL && (!sPacks[1].tried || sPacks[1].generation != NxModels_Generation()))
    {
        sPacks[1].generation = NxModels_Generation();
        OpenPack(1, "dex-gb", FE_DEX_COUNT, PACKED - FE_DEX_COUNT);
    }
}

static bool InPack(int species, bool card)
{
    OpenPacks();
    return species >= 0 && species < PACKED && sPacks[species >= FE_DEX_COUNT].file != NULL && sTable[card][species][1] != 0;
}

/* Where a species' model is in the pack: one of the Game Boy's that is in this
 * game too has its one. */
static int Packing(int species)
{
    if (species < FE_GB_SPECIES || species >= FE_GB_SPECIES_END)
        return species < FE_DEX_COUNT ? species : -1;
    int here = NxFrontend_GbInRuby(species); /* (Its number is no use: this game's are Hoenn's.) */
    return here >= 0 ? here : FE_DEX_COUNT + species - FE_GB_SPECIES;
}

static void Free(Model *model)
{
    NxGfx_DestroyBuffer(&model->vertices);
    NxGfx_DestroyBuffer(&model->indices);
    NxGfx_DestroyTexture(&model->texture);
}

/* Where an unpacked model's parts are (NULL: in the standing model's). */
typedef struct
{
    const Packed *vertices;
    const uint16_t *indices, *pixels;
} Parts;

/* The whole model from its packed bytes, checked (free it). */
static uint8_t *Unpack(int species, bool card, Header *head, View *view, Parts *parts)
{
    const uint32_t *at = sTable[card][species];
    size_t start = sizeof(Header) + (card ? sizeof(View) : 0);
    uint8_t *packed = malloc(at[1]), *whole = malloc(at[2]);
    uLongf size = at[2];
    FILE *file = sPacks[species >= FE_DEX_COUNT].file;
    long entry = sPacks[species >= FE_DEX_COUNT].at;
    bool good = packed != NULL && whole != NULL && fseek(file, entry + (long)at[0], SEEK_SET) == 0
                && fread(packed, 1, at[1], file) == at[1] && uncompress(whole, &size, packed, at[1]) == Z_OK
                && size == at[2] && size > start;

    if (good)
    {
        size_t vertices, indices, pixels;

        memcpy(head, whole, sizeof(*head));
        memset(view, 0, sizeof(*view));
        if (card)
            memcpy(view, whole + sizeof(*head), sizeof(*view));
        vertices = (size_t)head->vertices * sizeof(Packed);
        indices = view->same & 1 ? 0 : ((head->indices + 1) & ~1u) * (size_t)2;
        pixels = view->same & 2 ? 0 : (size_t)head->width * head->height * 2;
        good = start + vertices + indices + pixels == size;
        parts->vertices = (const Packed *)(whole + start);
        parts->indices = view->same & 1 ? NULL : (const uint16_t *)(whole + start + vertices);
        parts->pixels = view->same & 2 ? NULL : (const uint16_t *)(whole + start + vertices + indices);
    }
    free(packed);
    if (!good)
    {
        free(whole);
        return NULL;
    }
    return whole;
}

static void FreeJob(void)
{
    free(sJob.vertices);
    free(sJob.indices);
    free(sJob.pixels);
    memset(&sJob, 0, sizeof(sJob));
}

static int Work(void *unused)
{
    uint64_t start = NxPlatform_Micros();
    Header *head = &sJob.head;
    Parts parts;
    uint8_t *whole = Unpack(sJob.species, sJob.card, head, &sJob.view, &parts), *stands = NULL;

    (void)unused;
    if (whole != NULL && sJob.view.same != 0)
    {
        Header other;
        View none;
        Parts its;

        stands = Unpack(sJob.species, false, &other, &none, &its);
        if (stands == NULL || ((sJob.view.same & 1) && other.indices != head->indices)
            || ((sJob.view.same & 2) && (other.width != head->width || other.height != head->height)))
        {
            free(whole);
            whole = NULL;
        }
        else
        {
            parts.indices = sJob.view.same & 1 ? its.indices : parts.indices;
            parts.pixels = sJob.view.same & 2 ? its.pixels : parts.pixels;
        }
    }
    if (whole != NULL)
    {
        const Packed *packed = parts.vertices;
        const uint16_t *indices = parts.indices, *pixels = parts.pixels;
        float scale = (sJob.card ? sJob.view.scale : 1) / 32767.0f;
        uint32_t area = head->width * head->height;
        Vertex *v = sJob.vertices = malloc(head->vertices * sizeof(*v));
        uint32_t *wide = sJob.indices = malloc((size_t)head->indices * 4);
        uint8_t *rgba = sJob.pixels = malloc((size_t)area * 4);

        if (v != NULL && wide != NULL && rgba != NULL)
        {
            for (uint32_t i = 0; i < head->vertices; i++)
                for (int k = 0; k < 3; k++)
                {
                    v[i].p[k] = packed[i].p[k] * scale;
                    v[i].n[k] = packed[i].n[k] / 127.0f;
                    if (k < 2)
                        v[i].uv[k] = packed[i].uv[k] / 65535.0f;
                }
            for (uint32_t i = 0; i < head->indices; i++)
                wide[i] = indices[i] < head->vertices ? indices[i] : 0;
            for (uint32_t i = 0; i < area; i++)
            {
                unsigned r = pixels[i] >> 11, g = pixels[i] >> 5 & 63, b = pixels[i] & 31;

                rgba[i * 4 + 0] = (uint8_t)(r << 3 | r >> 2);
                rgba[i * 4 + 1] = (uint8_t)(g << 2 | g >> 4);
                rgba[i * 4 + 2] = (uint8_t)(b << 3 | b >> 2);
                rgba[i * 4 + 3] = 255;
            }
            sJob.good = true;
        }
        free(whole);
    }
    free(stands);
    sJob.micros = (uint32_t)(NxPlatform_Micros() - start);
    SDL_AtomicSet(&sDone, 1);
    return 0;
}

/* The thread's model to the GPU, in place of the one there. */
static bool Upload(Model *model)
{
    uint64_t start = NxPlatform_Micros();
    const Header *head = &sJob.head;

    Free(model);
    model->head = *head;
    model->view = sJob.view;
    if (!sJob.good && sJob.species >= FE_DEX_COUNT)
        NxModels_EntryDamaged("dex-gb"); /* (to be got again) */
    if (sJob.good)
    {
        model->vertices = NxGfx_CreateBuffer(sJob.vertices, head->vertices * sizeof(Vertex));
        model->indices = NxGfx_CreateBuffer(sJob.indices, (size_t)head->indices * 4);
        /* Few levels: past them the pictures side by side would mix. */
        model->texture = NxGfx_CreateTexture((int)head->width, (int)head->height, NXG_RGBA8, 4, 0, NXG_SAMPLE_MIPMAPS, 0);
        if (model->texture != NULL)
        {
            NxGfx_Upload(model->texture, 0, 0, 0, (int)head->width, (int)head->height, sJob.pixels, 0);
            NxGfx_GenerateMipmaps(model->texture);
        }
    }
    if (model->vertices == NULL || model->indices == NULL || model->texture == NULL)
    {
        NxLog_Write(NX_LOG_ERROR, "the Pokédex's models: species %d not loaded", sJob.species);
        Free(model);
        return false;
    }
    NxLog_Write(NX_LOG_VIDEO, "%s model %d: %u vertices, %u triangles, %ux%u, read in %u us, uploaded in %u us",
                sJob.card ? "card" : "dex", sJob.species, head->vertices, head->indices / 3, head->width, head->height, sJob.micros,
                (unsigned)(NxPlatform_Micros() - start));
    return true;
}

/* Sets the thread to read one (there must be none at it). */
static bool Read(int species, bool card)
{
    if (!InPack(species, card))
        return false;
    sJob.species = species;
    sJob.card = card;
    SDL_AtomicSet(&sDone, 0);
    sThread = SDL_CreateThread(Work, "dex model", NULL);
    /* Without a window (recorded frames) the model is there at a known frame. */
    while (sThread != NULL && NxPlatform_Headless() && !SDL_AtomicGet(&sDone))
        SDL_Delay(1);
    return sThread != NULL;
}

bool FeDexModel_Has(int species)
{
    return InPack(Packing(species), false);
}

FeDexModelState FeDexModel_Load(int species)
{
    species = Packing(species);
    if (species < 0)
        return FE_DEX_MODEL_NONE;
    if (species == sSpecies)
        return FE_DEX_MODEL_READY;
    if (sThread != NULL)
    {
        bool mine = sJob.species == species && !sJob.card, good = false;

        if (!SDL_AtomicGet(&sDone))
            return FE_DEX_MODEL_LOADING;
        SDL_WaitThread(sThread, NULL);
        sThread = NULL;
        if (mine)
        {
            good = Upload(&sModel);
            sSpecies = good ? species : -1;
        }
        FreeJob();
        if (mine)
            return good ? FE_DEX_MODEL_READY : FE_DEX_MODEL_NONE;
    }
    return Read(species, false) ? FE_DEX_MODEL_LOADING : FE_DEX_MODEL_NONE;
}

static bool Targets(int width, int height)
{
    if (sPicture != NULL && NxGfx_TextureWidth(sPicture) == width && NxGfx_TextureHeight(sPicture) == height)
        return true;
    NxGfx_DestroyTexture(&sColour);
    NxGfx_DestroyTexture(&sDepth);
    NxGfx_DestroyTexture(&sPicture);
    sColour = NxGfx_CreateTexture(width, height, NXG_RGBA8, 1, SAMPLES, NXG_SAMPLE_NEAREST, NXG_TEX_RENDER);
    sDepth = NxGfx_CreateTexture(width, height, NXG_DEPTH24, 1, SAMPLES, NXG_SAMPLE_NEAREST, NXG_TEX_RENDER);
    sPicture = NxGfx_CreateTexture(width, height, NXG_RGBA8, 1, 0, NXG_SAMPLE_LINEAR, NXG_TEX_RENDER);
    if (sColour != NULL && sDepth != NULL && sPicture != NULL)
        return true;
    NxLog_Write(NX_LOG_ERROR, "dex model: no %dx%d target", width, height);
    NxGfx_DestroyTexture(&sPicture);
    return false;
}

/* c = a b, column by column as GL keeps them. */
static void Multiply(float c[16], const float a[16], const float b[16])
{
    for (int i = 0; i < 16; i++)
    {
        c[i] = 0;
        for (int k = 0; k < 4; k++)
            c[i] += a[i % 4 + 4 * k] * b[i / 4 * 4 + k];
    }
}

/* The outline and the body over it, with what else u says. */
static void DrawModel(const Model *model, Uniforms *u, float outline)
{
    static const NxGfxState kBody = {NXG_BLEND_NONE, NXG_DEPTH_LEQUAL, NXG_CULL_NONE, 15, 0, 0};
    static const NxGfxState kOutline = {NXG_BLEND_NONE, NXG_DEPTH_TEST_ONLY, NXG_CULL_NONE, 15, 0, 0};

    NxGfx_SetProgram(NXG_PROG_FE_MODEL);
    NxGfx_BindTexture(0, model->texture);
    memcpy(u->tint, model->head.tint, sizeof(model->head.tint));
    for (int pass = 0; pass < 2; pass++)
    {
        NxGfxData stream = {model->vertices, 0};

        u->tint[3] = pass == 0 ? outline : 0;
        NxGfx_SetState(pass == 0 ? &kOutline : &kBody);
        NxGfx_SetUniforms(u, sizeof(*u));
        NxGfx_DrawIndexed(&kLayout, &stream, (NxGfxData){model->indices, 0}, 0, model->head.indices);
    }
}

void FeDexModel_Draw(int width, int height, float foot, float yaw, float silhouette, float bright)
{
    const Header *head = &sModel.head;
    float c = cosf(PITCH), s = sinf(PITCH), cy, sy, size, aspect = width / (float)height;
    Uniforms u = {.eye = {0, DISTANCE * s, DISTANCE * c, 0}, .known = {silhouette, bright, 0, 0}};

    if (sSpecies < 0 || width < 8 || height < 8 || !Targets(width, height))
        return;
    /* Half the picture's height is 1. What turns takes a cylinder, whose
     * near side the perspective makes a little larger. */
    {
        float near = DISTANCE / (DISTANCE - head->reach), above = 2 * (1 - foot - MARGIN), below = 2 * (foot - MARGIN / 2);

        size = above / ((head->tall * c + head->reach * s) * near);
        size = fminf(size, aspect * (1 - 2 * MARGIN) / (head->reach * near));
        size = fminf(size, below / (head->reach * s * near));
    }
    cy = cosf(yaw), sy = sinf(yaw);
    memcpy(u.model, (float[16]){cy, 0, -sy, 0, 0, 1, 0, 0, sy, 0, cy, 0, 0, 0, 0, 1}, sizeof(u.model));
    {
        /* View: turned down by PITCH about the feet, the eye DISTANCE away;
         * then the size on the picture, and a depth range of 0.5 .. 2 D. */
        float view[16] = {1, 0, 0, 0, 0, c, s, 0, 0, -s, c, 0, 0, 0, -DISTANCE, 1};
        float n = DISTANCE * .5f, f = DISTANCE * 2, k = size * DISTANCE, lift = 2 * foot - 1;
        float project[16] = {k / aspect, 0, 0, 0, 0, k, 0, 0, 0, -lift, -(f + n) / (f - n), -1,
                             0, 0, -2 * f * n / (f - n), 0};
        float both[16];

        Multiply(both, project, view);
        Multiply(u.mvp, both, u.model);
    }
    NxGfx_SetTarget(sColour, sDepth);
    NxGfx_ClearColour(0, 0, 0, 0);
    NxGfx_ClearDepth(1);
    DrawModel(&sModel, &u, OUTLINE);
    NxGfx_Discard(false, true);
    NxGfx_Resolve(sColour, sPicture);
}

NxGfxTexture *FeDexModel_Picture(void)
{
    return sPicture;
}

/* ---------- the cards ---------- */

static void FreeCard(int k)
{
    Free(&sCards[k].model);
    NxGfx_DestroyTexture(&sCards[k].picture);
    memset(&sCards[k], 0, sizeof(sCards[k]));
}

static void FreeCards(void)
{
    for (int k = 0; k < CARDS; k++)
        FreeCard(k);
    NxGfx_DestroyTexture(&sCardColour);
    NxGfx_DestroyTexture(&sCardDepth);
    sWantCount = 0, sCardIdle = 0;
}

static int FindCard(int species)
{
    for (int k = 0; k < CARDS; k++)
        if (sCards[k].on && sCards[k].species == species)
            return k;
    return -1;
}

bool FeCardModel_Want(int species, int width, bool live, float yaw, float silhouette, float bright, NxGfxTexture **picture,
                      float *shown)
{
    int k, i;

    *picture = NULL, *shown = 0;
    sWantLast = CARDS;
    species = Packing(species);
    if (!InPack(species, true) || sCardBad[species])
        return false;
    for (i = 0; i < sWantCount && sWants[i].species != species; i++)
        ;
    if (i == CARDS)
        return false;
    if (i == sWantCount)
        memset(&sWants[sWantCount++], 0, sizeof(sWants[0]));
    sWants[i].species = species, sWantLast = i;
    sWants[i].silhouette = silhouette, sWants[i].bright = bright;
    if (width > sWants[i].width)
        sWants[i].width = width;
    if (live)
        sWants[i].live = true, sWants[i].yaw = yaw;
    k = FindCard(species);
    if (k >= 0 && sCards[k].picture != NULL && sCards[k].shown > 0)
        *picture = sCards[k].picture, *shown = fminf(sCards[k].shown / (float)CARD_FADE, 1);
    return true;
}

void FeCardModel_Whole(void)
{
    if (sWantLast < sWantCount)
        sWants[sWantLast].whole = true;
}

static void DrawCard(int k, int width, int height)
{
    const Header *head = &sCards[k].model.head;
    /* From the front and a little above, with some of the card free around it. */
    View whole = {.yaw = -.35f, .pitch = .12f, .zoom = fminf(1.72f / head->tall, 1.6f * CARD_ASPECT / (2 * head->reach))};
    const View *view = sCards[k].whole ? &whole : &sCards[k].model.view;
    float cy = cosf(view->yaw + sCards[k].yaw), sy = sinf(view->yaw + sCards[k].yaw), cp = cosf(view->pitch);
    float sp = sinf(view->pitch), cr = cosf(view->roll), sr = sinf(view->roll);
    Uniforms u = {.eye = {0, 0, CARD_DISTANCE, 0}, .known = {sCards[k].silhouette, sCards[k].bright, 0, 0}};
    NxGfxTexture *picture = sCards[k].picture;

    if (sCardDepth == NULL || NxGfx_TextureWidth(sCardDepth) != width || NxGfx_TextureHeight(sCardDepth) != height)
    {
        NxGfx_DestroyTexture(&sCardColour);
        NxGfx_DestroyTexture(&sCardDepth);
        if (CARD_SAMPLES > 0)
            sCardColour = NxGfx_CreateTexture(width, height, NXG_RGBA8, 1, CARD_SAMPLES, NXG_SAMPLE_NEAREST,
                                              NXG_TEX_RENDER | NXG_TEX_COMPRESSED);
        sCardDepth = NxGfx_CreateTexture(width, height, NXG_DEPTH24, 1, CARD_SAMPLES, NXG_SAMPLE_NEAREST,
                                         NXG_TEX_RENDER | NXG_TEX_COMPRESSED);
    }
    if (picture == NULL || NxGfx_TextureWidth(picture) != width || NxGfx_TextureHeight(picture) != height)
    {
        NxGfx_DestroyTexture(&sCards[k].picture);
#ifdef __SWITCH__
        sCards[k].picture = picture =
            NxGfx_CreateTexture(width, height, NXG_RGBA8, 1, 0, NXG_SAMPLE_LINEAR, NXG_TEX_RENDER | NXG_TEX_COMPRESSED);
#else
        /* With its levels: the cards grow out of nothing and shrink away. */
        sCards[k].picture = picture =
            NxGfx_CreateTexture(width, height, NXG_RGBA8, 4, 0, NXG_SAMPLE_MIPMAPS, NXG_TEX_RENDER | NXG_TEX_COMPRESSED);
#endif
    }
    if ((CARD_SAMPLES > 0 && sCardColour == NULL) || sCardDepth == NULL || picture == NULL)
    {
        NxLog_Write(NX_LOG_ERROR, "card model: no %dx%d target", width, height);
        NxGfx_DestroyTexture(&sCardColour);
        NxGfx_DestroyTexture(&sCardDepth);
        sCardBad[sCards[k].species] = true;
        return;
    }
    {
        /* Turned about its middle: yaw, then down towards the viewer, then
         * over; seen from CARD_DISTANCE, zoom and x, y in half heights. */
        float turn[16] = {cr * cy - sr * sp * sy, sr * cy + cr * sp * sy, -cp * sy, 0,
                          -sr * cp, cr * cp, sp, 0,
                          cr * sy + sr * sp * cy, sr * sy - cr * sp * cy, cp * cy, 0, 0, 0, 0, 1};
        float drop[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, -sCards[k].model.head.tall / 2, 0, 1};
        float n = CARD_DISTANCE - 3, f = CARD_DISTANCE + 3, z = view->zoom * CARD_DISTANCE;
        float project[16] = {z / CARD_ASPECT, 0, 0, 0, 0, z, 0, 0, -view->x / CARD_ASPECT, -view->y, -(f + n) / (f - n), -1,
                             view->x / CARD_ASPECT * CARD_DISTANCE, view->y * CARD_DISTANCE,
                             CARD_DISTANCE * (f + n) / (f - n) - 2 * f * n / (f - n), CARD_DISTANCE};

        Multiply(u.model, turn, drop);
        Multiply(u.mvp, project, u.model);
    }
    NxGfx_SetTarget(CARD_SAMPLES > 0 ? sCardColour : picture, sCardDepth);
    NxGfx_ClearColour(1, 1, 1, 1);
    NxGfx_ClearDepth(1);
    DrawModel(&sCards[k].model, &u, CARD_OUTLINE / view->zoom);
    NxGfx_Discard(false, true);
    if (CARD_SAMPLES > 0)
        NxGfx_Resolve(sCardColour, picture);
#ifndef __SWITCH__
    NxGfx_GenerateMipmaps(picture);
#endif
    sCards[k].drawnYaw = sCards[k].yaw, sCards[k].drawnSilhouette = sCards[k].silhouette, sCards[k].drawnBright = sCards[k].bright;
    sCards[k].drawnWhole = sCards[k].whole;
}

/* The one read, if it is a card's, in place of the one longest unasked for.
 * Returns the uploaded slot index, or -1 if none was uploaded this frame. */
static int TakeCard(void)
{
    int slot = 0, species = sJob.species, uploaded = -1;
    bool card = sJob.card;

    if (!SDL_AtomicGet(&sDone))
        return -1;
    SDL_WaitThread(sThread, NULL);
    sThread = NULL;
    for (int k = 1; k < CARDS; k++)
        if (sCards[k].used < sCards[slot].used)
            slot = k;
    if (card)
    {
        FreeCard(slot);
        if (Upload(&sCards[slot].model))
            sCards[slot].on = true, sCards[slot].species = species, sCards[slot].used = sCardClock, uploaded = slot;
        else
            sCardBad[species] = true;
    }
    FreeJob();
    return uploaded;
}

void FeCardModel_Prepare(void)
{
    int uploaded = -1;

    if (sWantCount == 0)
    {
        if (sCardIdle < CARD_IDLE && ++sCardIdle == CARD_IDLE)
            FreeCards(), sCardIdle = CARD_IDLE;
        return;
    }
    sCardIdle = 0, sCardClock++;
    for (int i = 0; i < sWantCount; i++)
    {
        int k = FindCard(sWants[i].species);

        if (k >= 0)
            sCards[k].used = sCardClock;
    }
    if (sThread != NULL)
        uploaded = TakeCard();
    if (sThread == NULL)
    {
        /* Next, the one that moves; then the last asked for, the nearest. */
        int next = -1;

        for (int i = 0; i < sWantCount; i++)
            if (!sCardBad[sWants[i].species] && FindCard(sWants[i].species) < 0 && (next < 0 || !sWants[next].live))
                next = i;
        if (next >= 0 && !Read(sWants[next].species, true))
            sCardBad[sWants[next].species] = true;
    }
    for (int i = 0; i < sWantCount; i++)
    {
        int k = FindCard(sWants[i].species), width = sWants[i].width < 16 ? 16 : sWants[i].width, height = (width * 2 + 1) / 3;

        if (k < 0)
            continue;
        /* Spread a fresh model upload and its first render across two frames
         * (headless runs draw immediately so recorded frames stay aligned). */
        if (k == uploaded && !NxPlatform_Headless())
            continue;
        /* It turns to where it is wanted, not at once. */
        sCards[k].yaw += (sWants[i].yaw - sCards[k].yaw) * .15f;
        if (fabsf(sCards[k].yaw - sWants[i].yaw) < .0005f)
            sCards[k].yaw = sWants[i].yaw;
        sCards[k].silhouette = sWants[i].silhouette, sCards[k].bright = sWants[i].bright, sCards[k].whole = sWants[i].whole;
        bool needDraw = sCards[k].picture == NULL || NxGfx_TextureWidth(sCards[k].picture) != width
                        || sCards[k].silhouette != sCards[k].drawnSilhouette || sCards[k].bright != sCards[k].drawnBright
                        || sCards[k].whole != sCards[k].drawnWhole;
        bool yawMoved = sCards[k].yaw != sCards[k].drawnYaw;
#ifdef __SWITCH__
        /* On Switch handheld, redraw a live swaying card at 30 Hz once shown
         * (staggered by slot so two animating cards do not share a frame). */
        if (!needDraw && yawMoved && !gNxBigScreen && sCards[k].shown > 0 && ((sCardClock + k) & 1) != 0)
            yawMoved = false;
#endif
        if (needDraw || yawMoved)
            DrawCard(k, width, height);
        sCards[k].shown++;
    }
    sWantCount = 0;
}

void FeDexModel_LetGo(void)
{
    if (sThread != NULL)
        SDL_WaitThread(sThread, NULL);
    sThread = NULL;
    FreeJob();
    if (sPacks[1].file != NULL)
        fclose(sPacks[1].file);
    memset(&sPacks[1], 0, sizeof(sPacks[1]));
    memset(sCardBad + FE_DEX_COUNT, 0, sizeof(sCardBad) - FE_DEX_COUNT * sizeof(sCardBad[0]));
}

void FeDexModel_Shutdown(void)
{
    if (sThread != NULL)
        SDL_WaitThread(sThread, NULL);
    sThread = NULL;
    FreeJob();
    FreeCards();
    Free(&sModel);
    sSpecies = -1;
    NxGfx_DestroyTexture(&sColour);
    NxGfx_DestroyTexture(&sDepth);
    NxGfx_DestroyTexture(&sPicture);
    for (int i = 0; i < 2; i++)
        if (sPacks[i].file != NULL)
            fclose(sPacks[i].file);
    memset(sPacks, 0, sizeof(sPacks));
}
