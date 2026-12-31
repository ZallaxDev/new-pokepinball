/*
 * The e-Reader menu's 3D (fe_ereader_model.h). Everything is a slab: an
 * outline with rounded corners, made thick, its edges rounded over. Drawn
 * with the Pokédex's model shader (fe_model.vert, fe_model.frag), each part
 * with its ink line, so that no new shader is needed.
 */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "fe_ereader_model.h"
#include "nx_platform.h"

#define PI 3.14159265f
#define UNIT 50.0f     /* millimetres to a unit of the shader's */
#define SAMPLES 4
#define INK .75f       /* millimetres */
#define FOV .5f        /* radians, up and down */
#define NARROW 1.45f   /* pictures narrower than this are seen from further away */
#define CORNER 10      /* points round a corner */
#define BEVEL 7        /* steps over an edge */
#define MAX_OUTLINE 170
#define MAX_PARTS 140
#define MAX_VERTICES 110000
#define MAX_INDICES 660000
#define CABLE 64       /* pieces along it */
#define CABLE_ROUND 10 /* points round it */
#define REACH 62.0f         /* how far the cable goes straight on from the reader, and from the other one */
#define FOLDING_REACH 150.0f
#define BOX_AT .46f         /* where on the cable its box and its clamp are */
#define CLAMP_AT .17f
#define FOLD .42f      /* how far the folding one's lid is short of flat, radians */

typedef struct
{
    float p[3], uv[2], n[3];
} Vertex;

typedef struct
{
    float mvp[16], model[16], tint[4], eye[4], known[4];
} Uniforms;

typedef struct
{
    float x, y, nx, ny;
} Edge;

typedef struct
{
    float x, y, r;
} Corner;

enum
{
    COL_SHELL,
    COL_SHELL_DARK,
    COL_BEZEL,
    COL_BUTTON,
    COL_PAD,
    COL_HOLE,
    COL_READER,
    COL_READER_UNDER,
    COL_LABEL,
    COL_MARK,
    COL_PLATE,
    COL_WHITE,
    COL_POWER,
    COL_SILVER,
    COL_SILVER_DARK,
    COL_GREY,
    COL_CABLE,
    COL_CLAMP,
    COL_PLUG,
    COL_PLUG_DARK,
    COL_FLOW,
    COL_CHEAT,
    COL_SMOKE,
    COL_SMOKE_DARK,
    COL_BOARD,
    COL_BOARD_CHIP,
    COL_BOARD_PAD,
    COL_SOCKET,
    COL_COUNT
};

static const uint8_t kColours[COL_COUNT][3] = {
    [COL_SHELL] = {96, 88, 186},       [COL_SHELL_DARK] = {74, 68, 140},  [COL_BEZEL] = {30, 30, 48},
    [COL_BUTTON] = {186, 184, 214},    [COL_PAD] = {150, 148, 184},       [COL_HOLE] = {38, 34, 78},
    [COL_READER] = {64, 59, 68},       [COL_READER_UNDER] = {158, 160, 170}, [COL_LABEL] = {20, 22, 30},
    [COL_MARK] = {70, 150, 226},       [COL_PLATE] = {22, 24, 34},
    [COL_WHITE] = {235, 235, 235},     [COL_POWER] = {120, 214, 96},
    [COL_SILVER] = {206, 186, 196},    [COL_SILVER_DARK] = {142, 126, 136},  [COL_GREY] = {168, 152, 162},
    [COL_CABLE] = {142, 130, 134},     [COL_CLAMP] = {118, 108, 112},     [COL_PLUG] = {92, 82, 172},
    [COL_PLUG_DARK] = {46, 40, 100},   [COL_FLOW] = {255, 206, 40},
    [COL_CHEAT] = {98, 40, 140},
    [COL_SMOKE] = {104, 102, 108},     [COL_SMOKE_DARK] = {58, 56, 62},    [COL_BOARD] = {54, 74, 66},
    [COL_BOARD_CHIP] = {44, 48, 52},   [COL_BOARD_PAD] = {76, 90, 84},
    [COL_SOCKET] = {206, 196, 184},
};

/* What a part is drawn as. */
enum
{
    KIND_SOLID,
    KIND_FLAT,  /* no ink line */
    KIND_GLOWS, /* its colour is its own, whatever the light */
    KIND_SCREEN,
    KIND_FOLDING_SCREEN,
    KIND_CARD,  /* (the same, with its ink line) */
    KIND_SLOT, /* the line along the slot, which lights up */
};

typedef struct
{
    unsigned first, count;
    int kind;
} Part;

static const NxGfxLayout kLayout = {3,
                                    {{0, 3, NXG_ATTR_FLOAT, 0, offsetof(Vertex, p)},
                                     {1, 2, NXG_ATTR_FLOAT, 0, offsetof(Vertex, uv)},
                                     {2, 3, NXG_ATTR_FLOAT, 0, offsetof(Vertex, n)}},
                                    {sizeof(Vertex), 0},
                                    {false, false}};

/* While the mesh is made. */
static struct
{
    Vertex *v;
    uint32_t *i;
    unsigned vertices, indices;
    float axes[3][3], from[3]; /* where the outline's x, its y and the thickness go */
} sMake;

static Part sParts[MAX_PARTS]; /* the machine's, the reader's first, then from sHandheldPart on the
                                * handheld's, from sFoldingPart on the folding one's, the cable's box, its
                                * clamp, the cheat cartridge's, and last the card */
static int sPartCount, sHandheldPart, sFoldingPart, sCheatPart, sBoxPart, sClampPart, sCardPart;
static NxGfxBuffer *sVertices, *sIndices, *sCableIndices;
static NxGfxTexture *sPalette, *sColour, *sDepth, *sPicture;
static bool sFailed;
static float sMachine[16], sFolding[16], sView[16], sAll[16]; /* of the last Draw */

/* ---------- matrices, column by column ---------- */

static void Multiply(float c[16], const float a[16], const float b[16])
{
    float out[16];

    for (int i = 0; i < 16; i++)
    {
        out[i] = 0;
        for (int k = 0; k < 4; k++)
            out[i] += a[i % 4 + 4 * k] * b[i / 4 * 4 + k];
    }
    memcpy(c, out, sizeof(out));
}

/* Turned over (roll), then up or down (pitch), then round (yaw). */
static void Place(float m[16], const FeErPose *pose)
{
    float cy = cosf(pose->yaw), sy = sinf(pose->yaw), cp = cosf(pose->pitch), sp = sinf(pose->pitch);
    float cr = cosf(pose->roll), sr = sinf(pose->roll);
    float yaw[16] = {cy, 0, -sy, 0, 0, 1, 0, 0, sy, 0, cy, 0, 0, 0, 0, 1};
    float pitch[16] = {1, 0, 0, 0, 0, cp, sp, 0, 0, -sp, cp, 0, 0, 0, 0, 1};
    float roll[16] = {cr, sr, 0, 0, -sr, cr, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

    Multiply(m, yaw, pitch);
    Multiply(m, m, roll);
    for (int k = 0; k < 3; k++)
        m[12 + k] = pose->at[k] / UNIT;
}

static void Normalize(float v[3])
{
    float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);

    for (int k = 0; k < 3; k++)
        v[k] /= l > 1e-6f ? l : 1;
}

static void Cross(float c[3], const float a[3], const float b[3])
{
    c[0] = a[1] * b[2] - a[2] * b[1], c[1] = a[2] * b[0] - a[0] * b[2], c[2] = a[0] * b[1] - a[1] * b[0];
}

static void LookAt(float m[16], const float eye[3], const float look[3])
{
    float back[3], side[3], up[3] = {0, 1, 0};

    for (int k = 0; k < 3; k++)
        back[k] = eye[k] - look[k];
    Normalize(back);
    Cross(side, up, back);
    Normalize(side);
    Cross(up, back, side);
    for (int k = 0; k < 3; k++)
        m[k * 4] = side[k], m[k * 4 + 1] = up[k], m[k * 4 + 2] = back[k], m[k * 4 + 3] = 0;
    m[12] = m[13] = m[14] = 0, m[15] = 1;
    for (int k = 0; k < 3; k++)
        m[12] -= side[k] * eye[k], m[13] -= up[k] * eye[k], m[14] -= back[k] * eye[k];
}

/* ---------- the shapes ---------- */

/* The outline through corners (counter-clockwise), each rounded by its r,
 * moved to x, y and turned by turn. */
static int Outline(Edge *out, const Corner *corners, int count, float x, float y, float turn)
{
    float c = cosf(turn), s = sinf(turn);
    int n = 0;

    for (int i = 0; i < count; i++)
    {
        const Corner *a = &corners[(i + count - 1) % count], *b = &corners[i], *d = &corners[(i + 1) % count];
        float a0 = atan2f(b->y - a->y, b->x - a->x), a1 = atan2f(d->y - b->y, d->x - b->x), bend = a1 - a0;
        float side, reach, sx, sy;

        while (bend > PI)
            bend -= 2 * PI;
        while (bend < -PI)
            bend += 2 * PI;
        side = bend < 0 ? -1 : 1; /* -1: the corner goes in */
        reach = b->r * tanf(fabsf(bend) / 2);
        /* The arc's middle: r inwards of where the first side leaves off. */
        sx = b->x - cosf(a0) * reach - side * b->r * sinf(a0), sy = b->y - sinf(a0) * reach + side * b->r * cosf(a0);
        for (int k = 0; k < CORNER && n < MAX_OUTLINE; k++)
        {
            float at = a0 + bend * k / (CORNER - 1), nx = sinf(at), ny = -cosf(at);
            float px = sx + side * b->r * nx, py = sy + side * b->r * ny;

            out[n++] = (Edge){x + px * c - py * s, y + px * s + py * c, nx * c - ny * s, nx * s + ny * c};
        }
    }
    return n;
}

/* The outline on the right (side 1), or its mirror image on the left (-1). */
static int Mirrored(Edge *out, const Corner *corners, int count, int side)
{
    Corner c[8];

    for (int i = 0; i < count; i++)
        c[i] = corners[side > 0 ? i : count - 1 - i], c[i].x *= side;
    return Outline(out, c, count, 0, 0, 0);
}

static int Box(Edge *out, float x, float y, float w, float h, float r, float turn)
{
    const Corner c[4] = {{-w / 2, -h / 2, r}, {w / 2, -h / 2, r}, {w / 2, h / 2, r}, {-w / 2, h / 2, r}};

    return Outline(out, c, 4, x, y, turn);
}

static int Disc(Edge *out, float x, float y, float r)
{
    int n = 40;

    for (int i = 0; i < n; i++)
    {
        float a = 2 * PI * i / n;

        out[i] = (Edge){x + r * cosf(a), y + r * sinf(a), cosf(a), sinf(a)};
    }
    return n;
}

/* Maps a point of a part to its picture; NULL: the palette's colour. */
typedef void (*Mapping)(float x, float y, bool back, float uv[2]);

static void CardUv(float x, float y, bool back, float uv[2])
{
    float u = x / FE_ER_CARD_W + .5f;

    uv[0] = back ? 1 - u / 2 : u / 2;
    uv[1] = y / FE_ER_CARD_H + .5f;
}

static void ScreenUv(float x, float y, bool back, float uv[2])
{
    (void)back;
    uv[0] = x / 61.2f + .5f, uv[1] = (y - 7) / 40.8f + .5f;
}

static void LidUv(float x, float y, bool back, float uv[2])
{
    (void)back;
    uv[0] = x / 61.2f + .5f, uv[1] = (y - 43) / 40.8f + .5f;
}

/* The slabs from here on lie in the face's plane, tilted back by tilt round
 * a line at y, z. */
static void Lying(float tilt, float y, float z)
{
    float c = cosf(tilt), s = sinf(tilt);

    memcpy(sMake.axes, (float[3][3]){{1, 0, 0}, {0, c, -s}, {0, s, c}}, sizeof(sMake.axes));
    memcpy(sMake.from, (float[3]){0, y, z}, sizeof(sMake.from));
}

/* Or stand across: an outline of x and z, thick from -y to -y. */
static void Across(void)
{
    memcpy(sMake.axes, (float[3][3]){{1, 0, 0}, {0, 0, 1}, {0, -1, 0}}, sizeof(sMake.axes));
    memset(sMake.from, 0, sizeof(sMake.from));
}

/* Or along: an outline of y and z, thick in x. */
static void Along(void)
{
    memcpy(sMake.axes, (float[3][3]){{0, 1, 0}, {0, 0, 1}, {1, 0, 0}}, sizeof(sMake.axes));
    memset(sMake.from, 0, sizeof(sMake.from));
}

static uint32_t Point(float x, float y, float z, float nx, float ny, float nz, bool back, int colour, Mapping map)
{
    Vertex *v = &sMake.v[sMake.vertices];

    if (sMake.vertices >= MAX_VERTICES)
        return 0;
    *v = (Vertex){.uv = {(colour + .5f) / COL_COUNT, .5f}};
    for (int k = 0; k < 3; k++)
    {
        v->p[k] = (sMake.from[k] + sMake.axes[0][k] * x + sMake.axes[1][k] * y + sMake.axes[2][k] * z) / UNIT;
        v->n[k] = sMake.axes[0][k] * nx + sMake.axes[1][k] * ny + sMake.axes[2][k] * nz;
    }
    if (map != NULL)
        map(x, y, back, v->uv);
    return sMake.vertices++;
}

static void Triangle(uint32_t a, uint32_t b, uint32_t c)
{
    if (sMake.indices + 3 > MAX_INDICES)
        return;
    sMake.i[sMake.indices++] = a, sMake.i[sMake.indices++] = b, sMake.i[sMake.indices++] = c;
}

/* The outline from z0 to z1, its edges rounded by front and back: the faces
 * are fans from cx, cy, from where all of the outline must be in sight. */
static void Slab(int kind, int colour, const Edge *e, int n, float cx, float cy, float z0, float z1, float back, float front,
                 Mapping map)
{
    Part *part = &sParts[sPartCount];
    uint32_t rings[2 * (BEVEL + 1)];
    int count = 0;

    if (sPartCount >= MAX_PARTS)
        return;
    sPartCount++;
    part->kind = kind, part->first = sMake.indices;
    for (int half = 0; half < 2; half++)
        for (int k = 0; k <= BEVEL; k++)
        {
            float a = (half == 0 ? k - BEVEL : k) * PI / 2 / BEVEL, r = half == 0 ? back : front;
            float in = r * (1 - cosf(a)), z = half == 0 ? z0 + r + r * sinf(a) : z1 - r + r * sinf(a);

            rings[count++] = sMake.vertices;
            for (int i = 0; i < n; i++)
                Point(e[i].x - e[i].nx * in, e[i].y - e[i].ny * in, z, e[i].nx * cosf(a), e[i].ny * cosf(a), sinf(a), half == 0,
                      colour, map);
        }
    for (int k = 0; k + 1 < count; k++)
        for (int i = 0; i < n; i++)
        {
            int j = (i + 1) % n;

            Triangle(rings[k] + i, rings[k] + j, rings[k + 1] + j);
            Triangle(rings[k] + i, rings[k + 1] + j, rings[k + 1] + i);
        }
    for (int half = 0; half < 2; half++)
    {
        uint32_t middle = Point(cx, cy, half ? z1 : z0, 0, 0, half ? 1 : -1, half == 0, colour, map);
        uint32_t ring = rings[half ? count - 1 : 0];

        for (int i = 0; i < n; i++)
            Triangle(middle, ring + (half ? i : (i + 1) % n), ring + (half ? (i + 1) % n : i));
    }
    part->count = sMake.indices - part->first;
}

static void Handheld(void)
{
    static const Corner kBody[] = {{-16, -41, 140}, {16, -41, 140}, {52, -33, 130}, {73, -24, 11}, {66, 33, 9},
                                   {40, 41, 60},   {-40, 41, 60}, {-66, 33, 9},  {-73, -24, 11}, {-52, -33, 130}};
    static const Corner kBezel[] = {{-37, -26, 6}, {-13, -30, 40}, {13, -30, 40}, {37, -26, 6}, {35, 33.5f, 5}, {-35, 33.5f, 5}};
    static const Corner kPad[] = {{-3.4f, -9.7f, 1.2f}, {3.4f, -9.7f, 1.2f},  {3.4f, -3.4f, .6f}, {9.7f, -3.4f, 1.2f},
                                  {9.7f, 3.4f, 1.2f},   {3.4f, 3.4f, .6f},    {3.4f, 9.7f, 1.2f}, {-3.4f, 9.7f, 1.2f},
                                  {-3.4f, 3.4f, .6f},   {-9.7f, 3.4f, 1.2f},  {-9.7f, -3.4f, 1.2f}, {-3.4f, -3.4f, .6f}};
    /* The shoulder button and the grip below it, round the right side. */
    static const Corner kSide[] = {{58, 0, 2}, {71.8f, 0, 2}, {68.2f, 34.5f, 9}, {43, 42.6f, 3}, {43, 30, 2}};
    static const Corner kGrip[] = {{58, -25, 2}, {74.6f, -25, 10}, {72.2f, -1.5f, 2}, {58, -1.5f, 2}};
    Edge e[MAX_OUTLINE];
    int n;

    Lying(0, 0, 0);
    for (int side = -1; side <= 1; side += 2)
    {
        n = Mirrored(e, kSide, 5, side);
        Slab(KIND_SOLID, COL_BUTTON, e, n, side * 60.0f, 28, -8, 4, 2, 3, NULL);
        n = Mirrored(e, kGrip, 4, side);
        Slab(KIND_SOLID, COL_BUTTON, e, n, side * 66.0f, -12, -8, 4, 1, 2, NULL);
    }
    n = Outline(e, kBody, 10, 0, 0, 0);
    Slab(KIND_SOLID, COL_SHELL, e, n, 0, 0, -11, 9, 6, 3.5f, NULL);
    n = Outline(e, kBezel, 6, 0, 0, 0);
    Slab(KIND_SOLID, COL_BEZEL, e, n, 0, 0, 7, 9.8f, 1, .8f, NULL);
    n = Box(e, 0, 7, 61.2f, 40.8f, .6f, 0);
    Slab(KIND_SCREEN, COL_WHITE, e, n, 0, 7, 9, 10.1f, 0, .1f, ScreenUv);

    n = Outline(e, kPad, 12, -53.5f, 10, 0);
    Slab(KIND_SOLID, COL_PAD, e, n, -53.5f, 10, 8, 12.4f, .5f, 1.1f, NULL);
    for (int k = 0; k < 2; k++)
    {
        float x = k ? 46.0f : 58.5f, y = k ? 8.5f : 13.3f;

        n = Disc(e, x, y, 4.8f);
        Slab(KIND_SOLID, COL_BUTTON, e, n, x, y, 8, 12, .5f, 1.6f, NULL);
        /* Start and Select, each at the end of its word's hollow. */
        y = k ? -17.5f : -9.5f;
        n = Box(e, -50.5f, y + .8f, 15, 5.2f, 2.5f, -.12f);
        Slab(KIND_FLAT, COL_SHELL_DARK, e, n, -50.5f, y + .8f, 8, 9.15f, 0, .1f, NULL);
        n = Disc(e, -45.4f, y, 2.3f);
        Slab(KIND_SOLID, COL_PAD, e, n, -45.4f, y, 8, 10.6f, .4f, .8f, NULL);
    }
    for (int k = 0; k < 6; k++)
    {
        float x = 51, y = -20.5f + k * 2.9f;

        n = Box(e, x, y, 15, 1.2f, .59f, .1f);
        Slab(KIND_FLAT, COL_HOLE, e, n, x, y, 8, 9.15f, 0, .1f, NULL);
    }
    n = Disc(e, 44.5f, 28.5f, 1.6f);
    Slab(KIND_GLOWS, COL_POWER, e, n, 44.5f, 28.5f, 8, 9.7f, .1f, .5f, NULL);
}

/* The reader, as it stands out of the handheld's top: a long flat body that
 * widens into a T, a hump down its middle, and a dome that the slot cuts
 * across. The slot is as deep as the T is thick, and open at both ends. */
static void Reader(void)
{
    static const Corner kUnder[] = {{-30, 36, 2}, {30, 36, 2},  {30, 78, 6},    {35, 85, 6},    {47, 90, 3},  {47, 106, 3},
                                    {34, 112, 3}, {-34, 112, 3}, {-47, 106, 3}, {-47, 90, 3},   {-35, 85, 6}, {-30, 78, 6}};
    /* The T before the slot, and its other half behind it. */
    static const Corner kFront[] = {{-22, 62, 3},     {22, 62, 3},      {31.5f, 78, 5},   {36, 84.5f, 5},    {48.5f, 90, 2},   {49.5f, 94.6f, 1.5f},
                                    {46, 95.8f, 1},   {36, FE_ER_SLOT_Y - 1.1f, 3},       {-36, FE_ER_SLOT_Y - 1.1f, 3},
                                    {-46, 95.8f, 1},  {-49.5f, 94.6f, 1.5f}, {-48.5f, 90, 2}, {-36, 84.5f, 5}, {-31.5f, 78, 5}};
    static const Corner kBehind[] = {{-36, FE_ER_SLOT_Y + 1.1f, 3}, {36, FE_ER_SLOT_Y + 1.1f, 3}, {48, 104.6f, 1}, {48.5f, 108, 1.5f},
                                     {24, 110, 6}, {-24, 110, 6}, {-48.5f, 108, 1.5f}, {-48, 104.6f, 1}};
    static const Corner kLine[] = {{20, 98.9f, .1f}, {36, 98.9f, 3}, {46.4f, 95, .3f}, {46.8f, 96.2f, .3f}, {36.2f, 100.1f, 3}, {20, 100.1f, .1f}};
    static const Corner kDome[] = {{-23, -16, 1}, {23, -16, 1}, {23, 27, 22.9f}, {-23, 27, 22.9f}};
    static const Corner kDomeLine[] = {{-23.7f, -10, 1}, {23.7f, -10, 1}, {23.7f, 27.7f, 23.6f}, {-23.7f, 27.7f, 23.6f}};
    static const Corner kHump[] = {{43.5f, -5, 1}, {97, -5, 1}, {97, 23.5f, 3}, {63, 21, 9}, {54, 7, 6}, {43.5f, 6, 2}};
    static const Corner kArrow[] = {{0, -2.6f, .5f}, {3.4f, 2, .5f}, {-3.4f, 2, .5f}};
    Edge e[MAX_OUTLINE];
    int n;

    Lying(0, 0, 0);
    n = Outline(e, kUnder, 12, 0, 0, 0);
    Slab(KIND_SOLID, COL_READER_UNDER, e, n, 0, 80, -20, -9, 5, 1, NULL);
    Slab(KIND_SOLID, COL_READER, e, n, 0, 80, -12, -2.5f, 1, .5f, NULL);
    n = Box(e, 0, 58, 62, 46, 2.5f, 0);
    Slab(KIND_SOLID, COL_READER, e, n, 0, 58, -12, 3, 1, 2, NULL);
    n = Outline(e, kFront, 14, 0, 0, 0);
    Slab(KIND_SOLID, COL_READER, e, n, 0, 84, -10, 8, 1, 2, NULL);
    n = Outline(e, kBehind, 8, 0, 0, 0);
    Slab(KIND_SOLID, COL_READER, e, n, 0, 105, -10, 8, 1, 2, NULL);
    n = Box(e, 0, FE_ER_SLOT_Y, 90, 5, .5f, 0);
    Slab(KIND_FLAT, COL_PLATE, e, n, 0, FE_ER_SLOT_Y, -4, FE_ER_SLOT_Z, 0, 0, NULL);
    for (int side = -1; side <= 1; side += 2)
    {
        n = Mirrored(e, kLine, 6, side);
        Slab(KIND_SLOT, COL_WHITE, e, n, side * 34.0f, 99.4f, 2, 8.7f, .1f, .3f, NULL);
    }

    Across();
    n = Outline(e, kDome, 4, 0, 0, 0);
    Slab(KIND_SOLID, COL_READER, e, n, 0, 6, -99, -76, .3f, 19, NULL);
    Slab(KIND_SOLID, COL_READER, e, n, 0, 6, -117, -FE_ER_SLOT_Y - 1.1f, 14, .5f, NULL);
    n = Outline(e, kDomeLine, 4, 0, 0, 0);
    Slab(KIND_SLOT, COL_WHITE, e, n, 0, 6, -100.1f, -98.9f, .3f, .3f, NULL);

    Along();
    n = Outline(e, kHump, 6, 0, 0, 0);
    Slab(KIND_SOLID, COL_READER, e, n, 74, 3, -17.5f, 17.5f, 2.5f, 2.5f, NULL);

    /* The label, on the hump's slope: a mark and lines of our own. */
    Lying(-.0734f, 77, 22.03f);
    n = Box(e, 0, 0, 29, 20, 2.5f, 0);
    Slab(KIND_FLAT, COL_LABEL, e, n, 0, 0, -1, .5f, 0, .3f, NULL);
    n = Box(e, -7, 0, 9, 6.4f, 1, .12f);
    Slab(KIND_FLAT, COL_WHITE, e, n, -7, 0, 0, .8f, 0, .1f, NULL);
    n = Box(e, -7, .6f, 7, 3, .4f, .12f);
    Slab(KIND_FLAT, COL_MARK, e, n, -7, .6f, 0, 1.1f, 0, .1f, NULL);
    for (int k = 0; k < 3; k++)
    {
        n = Box(e, 5.5f - k, 2.6f - 2.6f * k, 11 - 2 * k, 1.2f, .5f, 0);
        Slab(KIND_FLAT, k == 1 ? COL_MARK : COL_WHITE, e, n, 5.5f - k, 2.6f - 2.6f * k, 0, .8f, 0, .1f, NULL);
    }
    /* The mark on the dome that points at the slot. */
    Lying(.42f, 107.5f, 26.0f);
    n = Outline(e, kArrow, 3, 0, 0, 0);
    Slab(KIND_FLAT, COL_LABEL, e, n, 0, 0, -2, .7f, 0, .2f, NULL);
    Lying(0, 0, 0);
}

/* The plug in the reader, and where the cable leaves it. */
static const float kPlug[3] = {-32, 125, -6}, kFoldingPlug[3] = {0, 20, -9};

/* A plug, and the ribs where the cable leaves it. */
static void Plug(int colour, float x, float y, float z)
{
    static const Corner kShape[] = {{-8.5f, -8, 1.5f}, {8.5f, -8, 1.5f}, {8.5f, 3, 3}, {4.5f, 8.5f, 2.5f}, {-4.5f, 8.5f, 2.5f}, {-8.5f, 3, 3}};
    Edge e[MAX_OUTLINE];
    int n;

    Lying(0, 0, 0);
    n = Outline(e, kShape, 6, x, y - 9, 0);
    Slab(KIND_SOLID, colour, e, n, x, y - 9, z - 5, z + 5, 1.5f, 1.5f, NULL);
    for (int k = 0; k < 3; k++)
    {
        n = Box(e, x, y + 1.2f + 3.6f * k, 7.4f - .7f * k, 2.6f, .8f, 0);
        Slab(KIND_SOLID, colour, e, n, x, y + 1.2f + 3.6f * k, z - 3.4f + .3f * k, z + 3.4f - .3f * k, .8f, .8f, NULL);
    }
}

/* The box in the cable's middle, and the clamp near one end; the cable runs
 * along y through the middle of both. */
static void CableBox(void)
{
    Edge e[MAX_OUTLINE];
    int n;

    Lying(0, 0, 0);
    n = Box(e, 0, 0, 30, 30, 6, 0);
    Slab(KIND_SOLID, COL_PLUG, e, n, 0, 0, -7, 7, 2.5f, 2.5f, NULL);
    n = Disc(e, 0, 0, 12.2f);
    Slab(KIND_FLAT, COL_PLUG_DARK, e, n, 0, 0, 6, 7.2f, 0, .1f, NULL);
    n = Disc(e, 0, 0, 11);
    Slab(KIND_FLAT, COL_PLUG, e, n, 0, 0, 6, 7.6f, 0, .4f, NULL);
}

static void Clamp(void)
{
    Edge e[MAX_OUTLINE];
    int n;

    Lying(0, 0, 0);
    n = Box(e, 0, 0, 11, 19, 2.5f, 0);
    Slab(KIND_SOLID, COL_CLAMP, e, n, 0, 0, -5.5f, 5.5f, 1.8f, 1.8f, NULL);
    for (int side = -1; side <= 1; side += 2)
    {
        n = Box(e, 2.2f, side * 5.0f, 3.6f, 3.4f, .5f, 0);
        Slab(KIND_FLAT, COL_BEZEL, e, n, 2.2f, side * 5.0f, 4, 5.7f, 0, .1f, NULL);
    }
}

/* The folding one, open: the half with the buttons in the plane of the face,
 * the lid with the screen tilted towards whoever holds it. */
static void Folding(void)
{
    static const Corner kPad[] = {{-3.2f, -9.2f, 1.2f}, {3.2f, -9.2f, 1.2f},  {3.2f, -3.2f, .6f}, {9.2f, -3.2f, 1.2f},
                                  {9.2f, 3.2f, 1.2f},   {3.2f, 3.2f, .6f},    {3.2f, 9.2f, 1.2f}, {-3.2f, 9.2f, 1.2f},
                                  {-3.2f, 3.2f, .6f},   {-9.2f, 3.2f, 1.2f},  {-9.2f, -3.2f, 1.2f}, {-3.2f, -3.2f, .6f}};
    Edge e[MAX_OUTLINE];
    int n;

    Lying(0, 0, 0);
    n = Box(e, 0, -43, 82, 78, 7, 0);
    Slab(KIND_SOLID, COL_SILVER, e, n, 0, -43, -13, 0, 3, 2, NULL);
    n = Disc(e, -23, -26, 12.5f);
    Slab(KIND_FLAT, COL_SILVER_DARK, e, n, -23, -26, -1, .15f, 0, .1f, NULL);
    n = Outline(e, kPad, 12, -23, -26, 0);
    Slab(KIND_SOLID, COL_GREY, e, n, -23, -26, -1, 2.4f, .5f, 1, NULL);
    for (int k = 0; k < 2; k++)
    {
        float x = k ? 17.0f : 30.0f, y = k ? -28.5f : -23.0f;

        n = Disc(e, x, y, 5);
        Slab(KIND_SOLID, COL_GREY, e, n, x, y, -1, 2, .5f, 1.2f, NULL);
        x = k ? 7.0f : -7.0f;
        n = Disc(e, x, -70, 3);
        Slab(KIND_SOLID, COL_GREY, e, n, x, -70, -1, 1.4f, .4f, .8f, NULL);
    }
    for (int k = 0; k < 9; k++)
    {
        float x = (k % 3 - 1) * 5.0f, y = -47 - k / 3 * 5.0f;

        n = Disc(e, x, y, 1.1f);
        Slab(KIND_FLAT, COL_BEZEL, e, n, x, y, -1, .15f, 0, .1f, NULL);
    }
    n = Disc(e, 36, -9, 1.5f);
    Slab(KIND_GLOWS, COL_POWER, e, n, 36, -9, -1, .7f, .1f, .5f, NULL);

    /* The hinge: the lid's part in the middle, the other half's beside it. */
    Along();
    n = Disc(e, 0, -4.5f, 5.5f);
    Slab(KIND_SOLID, COL_SILVER_DARK, e, n, 0, -4.5f, -25.5f, 25.5f, 1, 1, NULL);
    Slab(KIND_SOLID, COL_SILVER, e, n, 0, -4.5f, -41, -26.5f, 1, 1, NULL);
    Slab(KIND_SOLID, COL_SILVER, e, n, 0, -4.5f, 26.5f, 41, 1, 1, NULL);

    Lying(-FOLD, 0, -4.5f);
    n = Box(e, 0, 43, 82, 77, 7, 0);
    Slab(KIND_SOLID, COL_SILVER, e, n, 0, 43, -5, 4.5f, 3, 1.5f, NULL);
    n = Box(e, 0, 43, 71, 52, 4, 0);
    Slab(KIND_SOLID, COL_BEZEL, e, n, 0, 43, 3, 5, .5f, .4f, NULL);
    n = Box(e, 0, 43, 61.2f, 40.8f, .6f, 0);
    Slab(KIND_FOLDING_SCREEN, COL_WHITE, e, n, 0, 43, 4, 5.4f, 0, .1f, LidUv);
    for (int k = 0; k < 4; k++)
    {
        float x = k & 1 ? 35.5f : -35.5f, y = k & 2 ? 76 : 10;

        n = Disc(e, x, y, 1.9f);
        Slab(KIND_FLAT, COL_SILVER_DARK, e, n, x, y, 4, 4.9f, 0, .3f, NULL);
    }
    Plug(COL_CLAMP, kFoldingPlug[0], kFoldingPlug[1], kFoldingPlug[2]);
}

/* An oval, wide and high from its middle. */
static int Oval(Edge *out, float x, float y, float wide, float high)
{
    int n = 56;

    for (int i = 0; i < n; i++)
    {
        float a = 2 * PI * i / n, nx = cosf(a) / wide, ny = sinf(a) / high, l = sqrtf(nx * nx + ny * ny);

        out[i] = (Edge){x + wide * cosf(a), y + high * sinf(a), nx / l, ny / l};
    }
    return n;
}

/* The cheat cartridge, in the handheld's slot, between the kinds there were:
 * a dark, smoky case with an arched top, a screw in each corner
 * and a step down to its board, and on that an oval badge, whose rim is
 * its light, the white ribs of the socket for the game, and a socket for a
 * lead. The mark is our own: a star. */
static void CheatCartridge(void)
{
    static const Corner kBoard[] = {{-29, 17, 1}, {29, 17, 1}, {29, 62, 1}, {-29, 62, 1}};
    static const Corner kStep[] = {{-33, 53, 2}, {33, 53, 2}, {33, 64, 1}, {-33, 64, 1}};
    static const Corner kCase[] = {{-39, 58, 2.5f}, {39, 58, 2.5f}, {39.5f, 97.5f, 4}, {18, 102.5f, 60}, {-18, 102.5f, 60}, {-39.5f, 97.5f, 4}};
    Edge e[MAX_OUTLINE];
    int n;

    Lying(0, 9, 0);
    /* The board, down into the handheld, in the smoky plastic: all of it in
     * colours seen through that, no edges, and the plastic's shine across. */
    n = Outline(e, kBoard, 4, 0, 0, 0);
    Slab(KIND_SOLID, COL_SMOKE_DARK, e, n, 0, 42, -8, 4, 1.5f, 1.5f, NULL);
    n = Box(e, 0, 42, 51, 26, 1.5f, 0);
    Slab(KIND_FLAT, COL_BOARD, e, n, 0, 42, 3, 4.2f, 0, .1f, NULL);
    for (int side = -1; side <= 1; side += 2)
    {
        n = Box(e, side * 11.5f, 45, 13, 10, .8f, 0);
        Slab(KIND_FLAT, COL_BOARD_CHIP, e, n, side * 11.5f, 45, 3, 4.4f, 0, .1f, NULL);
        n = Disc(e, side * 22.2f, 46, 1.6f);
        Slab(KIND_FLAT, COL_BOARD_PAD, e, n, side * 22.2f, 46, 3, 4.4f, 0, .1f, NULL);
    }
    for (int k = 0; k < 2; k++)
    {
        const Corner shine[] = {{-19.0f + 9 * k, 30, .2f}, {-13.0f + 5 * k, 30, .2f}, {-1.0f + 5 * k, 54, .2f}, {-7.0f + 9 * k, 54, .2f}};

        n = Outline(e, shine, 4, 0, 0, 0);
        Slab(KIND_FLAT, COL_BOARD_PAD, e, n, -10 + 7.0f * k, 42, 3, 4.7f, 0, .1f, NULL);
    }
    n = Outline(e, kStep, 4, 0, 0, 0);
    Slab(KIND_SOLID, COL_SMOKE_DARK, e, n, 0, 58, -10, 6, 2, 1.5f, NULL);
    /* The case. */
    n = Outline(e, kCase, 6, 0, 0, 0);
    Slab(KIND_SOLID, COL_SMOKE, e, n, 0, 79, -12, 9, 4, 3.5f, NULL);
    for (int side = -1; side <= 1; side += 2)
    {
        n = Disc(e, side * 32.8f, 93, 2.5f);
        Slab(KIND_FLAT, COL_SMOKE_DARK, e, n, side * 32.8f, 93, 8, 9.4f, 0, .2f, NULL);
        n = Disc(e, side * 32.8f, 93, 1.4f);
        Slab(KIND_FLAT, COL_SOCKET, e, n, side * 32.8f, 93, 8, 9.8f, 0, .3f, NULL);
    }
    /* The ribs of the socket for the game. */
    n = Box(e, 0, 66.5f, 60, 9.6f, 1.5f, 0);
    Slab(KIND_FLAT, COL_SMOKE_DARK, e, n, 0, 66.5f, 7, 9.3f, 0, .2f, NULL);
    for (int i = 0; i < 16; i++)
    {
        const float x = -27.8f + i * 55.6f / 15;

        n = Box(e, x, 66.5f, 1.9f, 7.6f, .8f, 0);
        Slab(KIND_FLAT, COL_WHITE, e, n, x, 66.5f, 8, 9.9f, 0, .5f, NULL);
    }
    /* The lead's socket, and the grip's lines. */
    n = Box(e, -32.6f, 81, 10, 11, 1.5f, 0);
    Slab(KIND_SOLID, COL_SOCKET, e, n, -32.6f, 81, 5, 10, .5f, 1, NULL);
    for (int k = 0; k < 3; k++)
    {
        n = Box(e, -32.6f, 77.6f + 3.4f * k, 6.4f, 1.1f, .5f, 0);
        Slab(KIND_FLAT, COL_SMOKE_DARK, e, n, -32.6f, 77.6f + 3.4f * k, 9, 10.3f, 0, .2f, NULL);
        n = Box(e, 32.6f, 77.6f + 3.4f * k, 8, 1.4f, .6f, 0);
        Slab(KIND_FLAT, COL_SMOKE_DARK, e, n, 32.6f, 77.6f + 3.4f * k, 8, 9.6f, 0, .2f, NULL);
    }
    /* The badge. */
    n = Oval(e, 0, 86.5f, 24, 13);
    Slab(KIND_SOLID, COL_BEZEL, e, n, 0, 86.5f, 6, 12, .5f, 1.8f, NULL);
    n = Oval(e, 0, 86.9f, 21.8f, 11.1f);
    Slab(KIND_SLOT, COL_WHITE, e, n, 0, 86.9f, 10, 12.5f, 0, .4f, NULL);
    n = Oval(e, 0, 86.9f, 20.2f, 9.7f);
    Slab(KIND_FLAT, COL_CHEAT, e, n, 0, 86.9f, 11, 13.6f, 0, 1, NULL);
    {
        Corner star[10];

        for (int i = 0; i < 10; i++)
        {
            float a = PI / 2 + PI * i / 5, r = i & 1 ? 3.6f : 8.2f;

            star[i] = (Corner){r * cosf(a), r * sinf(a), .2f};
        }
        n = Outline(e, star, 10, 0, 86.5f, 0);
        Slab(KIND_FLAT, COL_FLOW, e, n, 0, 86.5f, 12, 14.4f, 0, .4f, NULL);
    }
    for (int side = -1; side <= 1; side += 2)
        for (int k = 0; k < 2; k++)
        {
            const float x = side * (12.6f - .8f * k), y = 88.9f - 4 * k;

            n = Box(e, x, y, 6.5f - 1.6f * k, 1.6f, .7f, 0);
            Slab(KIND_FLAT, COL_WHITE, e, n, x, y, 12, 14.2f, 0, .2f, NULL);
        }
}

static NxGfxBuffer *CableIndices(void)
{
    uint32_t i[CABLE * CABLE_ROUND * 6];
    int n = 0;

    for (uint32_t k = 0; k < CABLE; k++)
        for (uint32_t r = 0; r < CABLE_ROUND; r++)
        {
            uint32_t a = k * CABLE_ROUND + r, b = k * CABLE_ROUND + (r + 1) % CABLE_ROUND;

            i[n++] = a, i[n++] = b, i[n++] = b + CABLE_ROUND, i[n++] = a, i[n++] = b + CABLE_ROUND, i[n++] = a + CABLE_ROUND;
        }
    return NxGfx_CreateBuffer(i, sizeof(i));
}

static bool Make(void)
{
    uint8_t palette[COL_COUNT][4];
    Edge e[MAX_OUTLINE];
    int n;

    if (sVertices != NULL)
        return true;
    if (sFailed)
        return false;
    memset(&sMake, 0, sizeof(sMake));
    sMake.v = malloc(MAX_VERTICES * sizeof(*sMake.v));
    sMake.i = malloc(MAX_INDICES * sizeof(*sMake.i));
    if (sMake.v != NULL && sMake.i != NULL)
    {
        sPartCount = 0;
        Reader();
        Plug(COL_PLUG, kPlug[0], kPlug[1], kPlug[2]);
        sHandheldPart = sPartCount;
        Handheld();
        sFoldingPart = sPartCount;
        Folding();
        sBoxPart = sPartCount;
        CableBox();
        sClampPart = sPartCount;
        Clamp();
        sCheatPart = sPartCount;
        CheatCartridge();
        Lying(0, 0, 0);
        sCardPart = sPartCount;
        n = Box(e, 0, 0, FE_ER_CARD_W, FE_ER_CARD_H, 3.5f, 0);
        Slab(KIND_CARD, COL_WHITE, e, n, 0, 0, -.45f, .45f, .2f, .2f, CardUv);
        for (int i = 0; i < COL_COUNT; i++)
            memcpy(palette[i], kColours[i], 3), palette[i][3] = 255;
        sVertices = NxGfx_CreateBuffer(sMake.v, sMake.vertices * sizeof(*sMake.v));
        sIndices = NxGfx_CreateBuffer(sMake.i, sMake.indices * sizeof(*sMake.i));
        sCableIndices = CableIndices();
        sPalette = NxGfx_CreateTexture(COL_COUNT, 1, NXG_RGBA8, 1, 0, NXG_SAMPLE_NEAREST, 0);
        if (sPalette != NULL)
            NxGfx_Upload(sPalette, 0, 0, 0, COL_COUNT, 1, palette, 0);
        NxLog_Write(NX_LOG_VIDEO, "e-Reader model: %d parts, %u vertices, %u triangles", sPartCount, sMake.vertices,
                    sMake.indices / 3);
    }
    free(sMake.v), free(sMake.i);
    if (sVertices == NULL || sIndices == NULL || sCableIndices == NULL || sPalette == NULL)
    {
        NxLog_Write(NX_LOG_ERROR, "e-Reader model: not made");
        FeEreaderModel_Shutdown();
        sFailed = true;
        return false;
    }
    return true;
}

/* ---------- drawing ---------- */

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
    NxLog_Write(NX_LOG_ERROR, "e-Reader model: no %dx%d target", width, height);
    NxGfx_DestroyTexture(&sPicture);
    return false;
}

/* What gives its own light has to look the same whichever way it is turned.
 * The shader lights by uModel and uEye (uMvp alone places): for these, a
 * front turned to its key light and an eye off to the side, where neither
 * its rim nor its highlight shows. */
static void OwnLight(Uniforms *u)
{
    static const float key[3] = {-.423f, .868f, .265f};
    float side[3], up[3], y[3] = {0, 1, 0};

    Cross(side, y, key);
    Normalize(side);
    Cross(up, key, side);
    memset(u->model, 0, sizeof(u->model));
    for (int k = 0; k < 3; k++)
        u->model[k] = side[k], u->model[4 + k] = up[k], u->model[8 + k] = key[k], u->eye[k] = 1e4f * (.6f * key[k] + .8f * side[k]);
    u->model[15] = 1;
}

/* A point of a machine's, and which way is up there, in the world. */
static void Outwards(const float m[16], const float p[3], float at[3], float up[3])
{
    for (int k = 0; k < 3; k++)
        at[k] = (m[k] * p[0] + m[4 + k] * p[1] + m[8 + k] * p[2]) / UNIT + m[12 + k], up[k] = m[4 + k];
}

/* The cable hangs between the two plugs, wherever they are: a curve that
 * leaves each straight on, here its four points. */
static void Hang(float c[4][3])
{
    float up[2][3];

    Outwards(sMachine, kPlug, c[0], up[0]);
    Outwards(sFolding, kFoldingPlug, c[3], up[1]);
    for (int k = 0; k < 3; k++)
        c[1][k] = c[0][k] + up[0][k] * REACH / UNIT, c[2][k] = c[3][k] + up[1][k] * FOLDING_REACH / UNIT;
}

/* There, t of the way from the reader: where it is, and as a matrix with y
 * along it and z to the front. */
static void AlongCable(const float c[4][3], float t, float m[16])
{
    float s = 1 - t, side[3], along[3], up[3], front[3] = {0, 0, 1};

    for (int k = 0; k < 3; k++)
    {
        along[k] = s * s * (c[1][k] - c[0][k]) + 2 * s * t * (c[2][k] - c[1][k]) + t * t * (c[3][k] - c[2][k]);
        m[12 + k] = s * s * s * c[0][k] + 3 * s * s * t * c[1][k] + 3 * s * t * t * c[2][k] + t * t * t * c[3][k];
    }
    Normalize(along);
    Cross(side, along, front);
    Normalize(side);
    Cross(up, side, along);
    for (int k = 0; k < 3; k++)
        m[k] = side[k], m[4 + k] = along[k], m[8 + k] = up[k];
    m[3] = m[7] = m[11] = 0, m[15] = 1;
}

/* What runs along it is a bulge of light. */
static void DrawCable(const Uniforms *base, const float hang[4][3], const FeErScene *scene)
{
    static const NxGfxState kBody = {NXG_BLEND_NONE, NXG_DEPTH_LEQUAL, NXG_CULL_NONE, 15, 0, 0};
    static const NxGfxState kOutline = {NXG_BLEND_NONE, NXG_DEPTH_TEST_ONLY, NXG_CULL_NONE, 15, 0, 0};
    Vertex v[(CABLE + 1) * CABLE_ROUND];
    NxGfxData stream;
    Uniforms u = *base;

    for (int i = 0; i <= CABLE; i++)
    {
        float t = i / (float)CABLE, m[16], r = 2.1f, light, far;

        AlongCable(hang, t, m);
        /* Three of them, one after the other. */
        far = (t - scene->flowAt) * 3, far = (far - roundf(far)) / 3 * 12;
        light = scene->flow * expf(-far * far * 2.2f);
        r += 2.3f * light;
        for (int n = 0; n < CABLE_ROUND; n++)
        {
            float turn = 2 * PI * n / CABLE_ROUND, x = cosf(turn), y = sinf(turn);
            Vertex *p = &v[i * CABLE_ROUND + n];

            p->uv[0] = ((light > .3f ? COL_FLOW : COL_CABLE) + .5f) / COL_COUNT, p->uv[1] = .5f;
            for (int k = 0; k < 3; k++)
            {
                p->n[k] = m[k] * x + m[8 + k] * y;
                p->p[k] = m[12 + k] + p->n[k] * r / UNIT;
            }
        }
    }
    stream = NxGfx_Transient(v, sizeof(v), NULL);
    memset(u.model, 0, sizeof(u.model));
    u.model[0] = u.model[5] = u.model[10] = u.model[15] = 1;
    memcpy(u.mvp, sAll, sizeof(u.mvp));
    u.tint[0] = u.tint[1] = u.tint[2] = 1;
    NxGfx_BindTexture(0, sPalette);
    for (int pass = 0; pass < 2; pass++)
    {
        u.tint[3] = pass == 0 ? INK / UNIT : 0;
        NxGfx_SetState(pass == 0 ? &kOutline : &kBody);
        NxGfx_SetUniforms(&u, sizeof(u));
        NxGfx_DrawIndexed(&kLayout, &stream, (NxGfxData){sCableIndices, 0}, 0, CABLE * CABLE_ROUND * 6);
    }
}

static void DrawPart(const Part *part, const Uniforms *base, NxGfxTexture *texture, const FeErScene *scene)
{
    static const NxGfxState kBody = {NXG_BLEND_NONE, NXG_DEPTH_LEQUAL, NXG_CULL_NONE, 15, 0, 0};
    static const NxGfxState kOutline = {NXG_BLEND_NONE, NXG_DEPTH_TEST_ONLY, NXG_CULL_NONE, 15, 0, 0};
    static const float kReading[3] = {1.0f, .30f, .22f}, kGood[3] = {.35f, 1.0f, .45f}, kDark[3] = {.07f, .08f, .13f};
    NxGfxData stream = {sVertices, 0};
    Uniforms u = *base;
    bool ink = part->kind == KIND_SOLID || part->kind == KIND_CARD;

    u.tint[0] = u.tint[1] = u.tint[2] = 1;
    u.known[2] = texture != sPalette; /* a picture: shown as it is */
    if (part->kind >= KIND_GLOWS)
    {
        OwnLight(&u);
        /* (The shader's light is warm: white stays white.) */
        u.tint[0] = .92f, u.tint[1] = .97f, u.tint[2] = 1.05f;
    }
    if (part->kind == KIND_SLOT)
    {
        float on = scene->slot;

        for (int k = 0; k < 3; k++)
            u.tint[k] = kDark[k] + (kReading[k] + (kGood[k] - kReading[k]) * scene->good - kDark[k]) * on;
        u.known[1] = 1 + .35f * on;
    }
    NxGfx_BindTexture(0, texture);
    for (int pass = ink ? 0 : 1; pass < 2; pass++)
    {
        u.tint[3] = pass == 0 ? INK / UNIT : 0;
        NxGfx_SetState(pass == 0 ? &kOutline : &kBody);
        NxGfx_SetUniforms(&u, sizeof(u));
        NxGfx_DrawIndexed(&kLayout, &stream, (NxGfxData){sIndices, 0}, part->first, part->count);
    }
}

/* A narrow picture is looked at from further away, for all of it to fit. */
static float Away(int width, int height)
{
    float aspect = width / (float)height;

    return aspect < NARROW ? NARROW / aspect : 1;
}

void FeEreaderModel_Draw(int width, int height, const FeErScene *scene)
{
    float aspect = width / (float)height, n = .5f, f = 60, k = 1 / tanf(FOV / 2), look[3], eye[3], place[16];
    float project[16] = {k / aspect, 0, 0, 0, 0, k, 0, 0, 0, 0, -(f + n) / (f - n), -1, 0, 0, -2 * f * n / (f - n), 0};
    float away = Away(width, height), hang[4][3];
    Uniforms u = {.known = {0, 1, 0, 0}};

    if (width < 8 || height < 8 || !Make() || !Targets(width, height))
        return;
    for (int i = 0; i < 3; i++)
    {
        look[i] = scene->look[i] / UNIT;
        eye[i] = look[i] + (scene->eye[i] / UNIT - look[i]) * away;
        u.eye[i] = eye[i];
    }
    LookAt(sView, eye, look);
    Multiply(sAll, project, sView);
    Place(sMachine, &scene->machine);
    Place(sFolding, &scene->folding);

    NxGfx_SetTarget(sColour, sDepth);
    NxGfx_ClearColour(0, 0, 0, 0);
    NxGfx_ClearDepth(1);
    NxGfx_SetProgram(NXG_PROG_FE_MODEL);
    Hang(hang);
    if (!scene->cheats)
        DrawCable(&u, hang, scene);
    for (int i = 0; i < sCardPart; i++)
    {
        const int kind = sParts[i].kind;
        const bool handheld = i >= sHandheldPart && i < sFoldingPart;

        if (!handheld && scene->cheats != (i >= sCheatPart))
            continue;
        if (i == 0 || i == sHandheldPart || i == sCheatPart || i == sFoldingPart || i == sBoxPart || i == sClampPart)
        {
            if (i == sBoxPart || i == sClampPart)
                AlongCable(hang, i == sBoxPart ? BOX_AT : CLAMP_AT, u.model);
            else
                memcpy(u.model, i == sFoldingPart ? sFolding : sMachine, sizeof(u.model));
            Multiply(u.mvp, sAll, u.model);
        }
        DrawPart(&sParts[i], &u, kind == KIND_SCREEN ? scene->screen : kind == KIND_FOLDING_SCREEN ? scene->foldingScreen : sPalette, scene);
    }
    if (scene->face != NULL)
    {
        if (scene->over)
            NxGfx_ClearDepth(1);
        Place(place, &scene->card);
        Multiply(u.model, sMachine, place);
        Multiply(u.mvp, sAll, u.model);
        DrawPart(&sParts[sCardPart], &u, scene->face, scene);
    }
    NxGfx_Discard(false, true);
    NxGfx_Resolve(sColour, sPicture);
}

NxGfxTexture *FeEreaderModel_Picture(void)
{
    return sPicture;
}

static float Clip(const float point[3], float out[2])
{
    float m[16], c[4];

    Multiply(m, sAll, sMachine);
    for (int i = 0; i < 4; i++)
        c[i] = (m[i] * point[0] + m[4 + i] * point[1] + m[8 + i] * point[2]) / UNIT + m[12 + i];
    out[0] = .5f + .5f * c[0] / c[3], out[1] = .5f - .5f * c[1] / c[3];
    return c[3];
}

void FeEreaderModel_Project(const float point[3], float out[2])
{
    Clip(point, out);
}

float FeEreaderModel_Scale(const float point[3])
{
    float at[2];

    return .5f / tanf(FOV / 2) / (Clip(point, at) * UNIT);
}

float FeEreaderModel_Distance(int width, int height, float scale)
{
    return .5f / tanf(FOV / 2) / scale / Away(width, height);
}

void FeEreaderModel_Shutdown(void)
{
    NxGfx_DestroyBuffer(&sVertices);
    NxGfx_DestroyBuffer(&sIndices);
    NxGfx_DestroyBuffer(&sCableIndices);
    NxGfx_DestroyTexture(&sPalette);
    NxGfx_DestroyTexture(&sColour);
    NxGfx_DestroyTexture(&sDepth);
    NxGfx_DestroyTexture(&sPicture);
    sFailed = false;
}
