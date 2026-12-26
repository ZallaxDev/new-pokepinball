/* The bonus boards' Pokémon, and the hatchlings of the main ones, in 3D, one model each with every pose of its
 * sprite. scripts/boss_models.py packs each from assets/boss/NAME.glb (the
 * hatchlings from assets/egg) and NAME.json into its own entry of models.pack; the renderer loads those of the
 * board in play and moves them between poses (src/nx_boss.h). */
#pragma once

#include <stdbool.h>
#include <stdint.h>

/* Entry boss/NAME of models.pack is NX_BOSS_NAME, its name in small letters. */
#define NX_BOSSES(X) \
    X(KECLEON) X(DUSKULL) X(DUSCLOPS) X(KYOGRE) X(GROUDON) X(RAYQUAZA) X(SPHEAL) X(SEALEO) X(WHISCASH) X(PELIPPER) \
    X(AERODACTYL) X(TOTODILE) /* Ruby egg delivery */ \
    X(VOLBEAT) X(ILLUMISE) /* travel painters */ \
    X(LATIOS) X(LATIAS) /* on the main boards: the ball saver's */ \
    X(PLUSLE) X(MINUN) /* Sapphire shop */ \
    /* and those hatched from the eggs, in the tracker's order */ \
    X(EGG_WURMPLE) X(EGG_LOTAD) X(EGG_SEEDOT) X(EGG_RALTS) X(EGG_SURSKIT) X(EGG_SHROOMISH) X(EGG_WHISMUR) \
    X(EGG_AZURILL) X(EGG_SKITTY) X(EGG_ZUBAT) X(EGG_ARON) X(EGG_PLUSLE) X(EGG_MINUN) X(EGG_ODDISH) X(EGG_GULPIN) \
    X(EGG_SPOINK) X(EGG_SANDSHREW) X(EGG_SPINDA) X(EGG_TRAPINCH) X(EGG_IGGLYBUFF) X(EGG_SHUPPET) X(EGG_CHIMECHO) \
    X(EGG_PICHU) X(EGG_WYNAUT) X(EGG_NATU) X(EGG_PHANPY) X(EGG_SNORUNT) X(EGG_SPHEAL) X(EGG_CORSOLA) \
    X(EGG_CHINCHOU) X(EGG_HORSEA) X(EGG_BAGON) \
    X(VOLTORB) X(DITTO) X(BELLSPROUT) X(STARYU) X(DIGLETT) /* the Game Boy's Red table */ \
    X(DUGTRIO) X(GASTLY) X(HAUNTER) X(GENGAR) X(MEWTWO) /* its bonus boards */ \
    X(SHELLDER) X(SLOWPOKE) X(CLOYSTER) X(POLIWAG) X(PSYDUCK) /* the Blue table */ \
    X(MEOWTH) X(SEEL) /* its bonus boards */
enum
{
#define X(name) NX_BOSS_##name,
    NX_BOSSES(X)
#undef X
    NX_BOSS_COUNT
};

/* What each table (the game's field: Ruby, Sapphire, Dusclops, Kecleon,
 * Kyogre, Groudon, Rayquaza, Spheal, then the Game Boy's Red and Blue and their
 * bonus boards: nx_red_table.h) may show, read before it does;
 * NX_BOSS_COUNT for none. Red and Blue have Ruby's Latios too, who brings the
 * saved ball back there: left out, their own five took its place among the
 * models kept, and it was read again in the frame of the first ball saved. */
static const uint8_t kNxTableBosses[15][6] = {
    {NX_BOSS_LATIOS, NX_BOSS_WHISCASH, NX_BOSS_AERODACTYL, NX_BOSS_TOTODILE, NX_BOSS_COUNT, NX_BOSS_COUNT},
    {NX_BOSS_LATIAS, NX_BOSS_PELIPPER, NX_BOSS_PLUSLE, NX_BOSS_MINUN, NX_BOSS_EGG_SHROOMISH, NX_BOSS_COUNT},
    {NX_BOSS_DUSKULL, NX_BOSS_DUSCLOPS, NX_BOSS_COUNT, NX_BOSS_COUNT, NX_BOSS_COUNT, NX_BOSS_COUNT},
    {NX_BOSS_KECLEON, NX_BOSS_COUNT, NX_BOSS_COUNT, NX_BOSS_COUNT, NX_BOSS_COUNT, NX_BOSS_COUNT},
    {NX_BOSS_KYOGRE, NX_BOSS_COUNT, NX_BOSS_COUNT, NX_BOSS_COUNT, NX_BOSS_COUNT, NX_BOSS_COUNT},
    {NX_BOSS_GROUDON, NX_BOSS_COUNT, NX_BOSS_COUNT, NX_BOSS_COUNT, NX_BOSS_COUNT, NX_BOSS_COUNT},
    {NX_BOSS_RAYQUAZA, NX_BOSS_COUNT, NX_BOSS_COUNT, NX_BOSS_COUNT, NX_BOSS_COUNT, NX_BOSS_COUNT},
    {NX_BOSS_SPHEAL, NX_BOSS_SEALEO, NX_BOSS_WHISCASH, NX_BOSS_PELIPPER, NX_BOSS_COUNT, NX_BOSS_COUNT},
    {NX_BOSS_VOLTORB, NX_BOSS_DITTO, NX_BOSS_BELLSPROUT, NX_BOSS_STARYU, NX_BOSS_DIGLETT, NX_BOSS_LATIOS},
    {NX_BOSS_SHELLDER, NX_BOSS_SLOWPOKE, NX_BOSS_CLOYSTER, NX_BOSS_POLIWAG, NX_BOSS_PSYDUCK, NX_BOSS_LATIOS},
    {NX_BOSS_DIGLETT, NX_BOSS_DUGTRIO, NX_BOSS_COUNT, NX_BOSS_COUNT, NX_BOSS_COUNT, NX_BOSS_COUNT},
    {NX_BOSS_GASTLY, NX_BOSS_HAUNTER, NX_BOSS_GENGAR, NX_BOSS_COUNT, NX_BOSS_COUNT, NX_BOSS_COUNT},
    {NX_BOSS_MEWTWO, NX_BOSS_COUNT, NX_BOSS_COUNT, NX_BOSS_COUNT, NX_BOSS_COUNT, NX_BOSS_COUNT},
    {NX_BOSS_MEOWTH, NX_BOSS_COUNT, NX_BOSS_COUNT, NX_BOSS_COUNT, NX_BOSS_COUNT, NX_BOSS_COUNT},
    {NX_BOSS_SEEL, NX_BOSS_COUNT, NX_BOSS_COUNT, NX_BOSS_COUNT, NX_BOSS_COUNT, NX_BOSS_COUNT},
};

#define NX_BOSS_UNIT 64 /* a board pixel in NxBossVertex.p */
#define NX_BOSS_NO_POSE 0xFFFF

typedef struct
{
    int16_t p[3]; /* 1/64 board pixels: x right, y up, z towards the player */
    int16_t pad;
    uint16_t uv[2];
    int8_t n[4];
} NxBossVertex;

/* One frame of the original animation: the pose it shows and how the whole
 * model stands in it. The turns are applied yaw (about the vertical), tilt
 * (leaning back), roll, about the model's origin on the ground. */
typedef struct
{
    uint16_t pose; /* NX_BOSS_NO_POSE: the model has none, the last one stays */
    uint16_t ease; /* ticks to get there, 0: as long as the frame lasts */
    float yaw, tilt, roll;
    float slide, lift, ahead; /* board pixels to the right, up, towards the player */
    float size, flat;         /* scale; height scale */
} NxBossFrame;

typedef struct
{
    uint16_t width, height; /* the RGB565 texture */
    const uint16_t *pixels;
    uint32_t vertexCount, indexCount, poseCount, frameCount;
    const NxBossVertex *vertices; /* poseCount * vertexCount */
    const uint32_t *indices;
    const NxBossFrame *frames;
    float anchor[2]; /* the origin on the ground, from the sprite's anchor */
    float middle;    /* height the roll turns about */
    float shadow[2]; /* contact shadow's half width and half depth */
    float tint[3];
} NxBossModel;

/* Whether there is one: if not, the sprite stays. It reads nothing. */
bool NxBossModel_Exists(unsigned boss);
/* The model, read if it is not in memory; good for the rest of the frame.
 * NULL if it cannot be. */
const NxBossModel *NxBossModelFor(unsigned boss);
