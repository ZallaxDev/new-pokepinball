/* The hands that pull the plunger: the usual one and seven more (part of
 * nx_table.c). All share the bones, the finger poses and the way they reach
 * and hold the knob; what changes is what they wear, made here out of the
 * same swept ovals, bands on the back of the hand and a few small pieces.
 * Each solid piece starts a part: DrawHand inks the parts one by one, so
 * that there is a line between two of them and not only around the whole.
 * Our own designs: no logo and no picture from elsewhere. */

/* Oval cross sections swept down a curved centre line. The Y axis
 * points towards the player, with the origin at the grip's centre. */
typedef struct
{
    float x, y, z, width, height;
} Section;

enum { HAND_PARTS = 80 };
static unsigned sDigitEnd[5];
static unsigned sHandPart[HAND_PARTS + 1], sHandParts;

static void Part(const Mesh *mesh)
{
    if (sHandParts < HAND_PARTS && (!sHandParts || sHandPart[sHandParts - 1] != mesh->indexCount))
        sHandPart[sHandParts++] = mesh->indexCount;
}

static void Sweep(Mesh *mesh, const Section *p, unsigned count, unsigned sides, unsigned rgb, bool finger)
{
    Colour(rgb >> 16, (rgb >> 8) & 255, rgb & 255);
    for (unsigned i = 0; i < count; i++)
    {
        const Section *a = &p[i ? i - 1 : i], *b = &p[i + 1 < count ? i + 1 : i];
        /* Fingers curl around the knob in YZ. The thumb and wrist
         * sweep across the grip in XY. */
        float dx = finger ? b->z - a->z : b->x - a->x, dy = b->y - a->y;
        float length = hypotf(dx, dy);
        dx /= length, dy /= length;
        float slope = (a->width - b->width) / length;
        float inv = 1 / sqrtf(1 + slope * slope);
        for (unsigned j = 0; j < sides; j++)
        {
            float angle = 2 * (float)M_PI * j / sides;
            float u = cosf(angle), v = sinf(angle);
            float nx = (dy * u + dx * slope) * inv, ny = (-dx * u + dy * slope) * inv;
            float x = dy * u * p[i].width, z = v * p[i].height;
            Vert(mesh, p[i].x + (finger ? z : x), p[i].y - dx * u * p[i].width, p[i].z + (finger ? x : z), 0, 0,
                 finger ? v * inv : nx, ny, finger ? nx : v * inv);
        }
        if (i)
            JoinRings(mesh, sides);
    }
}

#define COUNT(path) (sizeof(path) / sizeof((path)[0]))
#define SWEEP(mesh, path, sides, colour) Sweep(mesh, path, COUNT(path), sides, colour, false)

static const Section kHandPalm[] = {{1, -6, 12, 14, 3},  {1, -2, 13, 19, 5}, {1, 5, 11, 20, 8},
                                    {2, 12, 5, 20, 13}, {3, 21, 2, 16, 11}, {3, 28, 1, 14, 10}};
static const Section kHandThenar[] = {
    {0, 21, 1, 5, 5}, {-9, 15, 2, 9, 10}, {-16, 9, 3, 8, 9}, {-20, 3, 5, 7, 7}, {-20, 1, 5, 6, 6}};
static const Section kHandPanel[] = {
    {1, 1, 16, 9, 1}, {1, 5, 16, 14, 4}, {2, 13, 14, 13, 5}, {3, 20, 11, 9, 3}, {3, 22, 10, 6, 1}};
static const Section kForearm[] = {{3, 20, 1, 13.5f, 9.6f}, {3, 32, 0, 13, 9.6f}, {6, 60, -5, 15, 12}, {16, 142, -22, 20, 16}};
/* A sleeve that leaves a shirt's cuff out. */
static const Section kCoat[] = {{3.6f, 40, 0, 15, 11.4f}, {4, 42, 0, 18, 14}, {16, 142, -22, 23, 19}};
static const Section kSleeve[] = {{3, 34, 0, 14, 11}, {4, 44, 0, 17, 13}, {16, 142, -22, 23, 19}};

/* A path's oval at that y. */
static Section PathAt(const Section *p, unsigned count, float y)
{
    unsigned i = 0;
    while (i + 2 < count && y > p[i + 1].y)
        i++;
    float t = fminf(1, fmaxf(0, (y - p[i].y) / (p[i + 1].y - p[i].y)));
    return (Section){p[i].x + t * (p[i + 1].x - p[i].x), y, p[i].z + t * (p[i + 1].z - p[i].z),
                     p[i].width + t * (p[i + 1].width - p[i].width), p[i].height + t * (p[i + 1].height - p[i].height)};
}

static float PathTop(const Section *p, unsigned count, float x, float y)
{
    Section s = PathAt(p, count, y);
    float u = fminf(.97f, fabsf(x) / s.width);
    return s.z + s.height * sqrtf(1 - u * u);
}

/* A four-sided patch laid on top of a path: corners in (x from the path's
 * centre, y), in order around it. */
static void Patch(Mesh *mesh, const Section *p, unsigned count, const float c[4][2], float lift, unsigned rgb,
                  unsigned steps)
{
    unsigned first = mesh->vertexCount;
    Colour(rgb >> 16, (rgb >> 8) & 255, rgb & 255);
    for (unsigned i = 0; i <= steps; i++)
        for (unsigned j = 0; j <= steps; j++)
        {
            float u = (float)i / steps, v = (float)j / steps;
            float x = (1 - v) * ((1 - u) * c[0][0] + u * c[1][0]) + v * ((1 - u) * c[3][0] + u * c[2][0]);
            float y = (1 - v) * ((1 - u) * c[0][1] + u * c[1][1]) + v * ((1 - u) * c[3][1] + u * c[2][1]);
            float nx = PathTop(p, count, x - .5f, y) - PathTop(p, count, x + .5f, y);
            float ny = PathTop(p, count, x, y - .5f) - PathTop(p, count, x, y + .5f);
            float inv = 1 / sqrtf(nx * nx + ny * ny + 1);
            Vert(mesh, PathAt(p, count, y).x + x, y, PathTop(p, count, x, y) + lift, 0, 0, nx * inv, ny * inv, inv);
        }
    for (unsigned i = 0; i < steps; i++)
        for (unsigned j = 0; j < steps; j++)
        {
            unsigned a = first + i * (steps + 1) + j, b = a + steps + 1;
            Tri(mesh, a, b, a + 1);
            Tri(mesh, b, b + 1, a + 1);
        }
}

/* A band around a path from y0 to y1, standing out by that much, with its
 * edges rounded off. */
static void Band(Mesh *mesh, const Section *p, unsigned count, float y0, float y1, float out, unsigned rgb)
{
    float bevel = fminf(.9f, (y1 - y0) * .25f);
    Part(mesh);
    Section s[4] = {PathAt(p, count, y0), PathAt(p, count, y0 + bevel), PathAt(p, count, y1 - bevel), PathAt(p, count, y1)};
    for (unsigned i = 0; i < 4; i++)
    {
        float o = i == 0 || i == 3 ? out - bevel : out;
        s[i].width += o, s[i].height += o;
    }
    Sweep(mesh, s, 4, 20, rgb, false);
}

/* The same, knitted: ribs along the arm. */
static void Ribs(Mesh *mesh, const Section *p, unsigned count, float y0, float y1, float out, unsigned rgb)
{
    enum { SIDES = 44 };
    Part(mesh);
    Colour(rgb >> 16, (rgb >> 8) & 255, rgb & 255);
    for (unsigned i = 0; i < 4; i++)
    {
        static const float at[] = {0, .12f, .88f, 1}, swell[] = {-.9f, 0, 0, -.9f};
        Section s = PathAt(p, count, y0 + (y1 - y0) * at[i]);
        for (unsigned j = 0; j < SIDES; j++)
        {
            float a = 2 * (float)M_PI * j / SIDES, u = cosf(a), v = sinf(a);
            float o = out + swell[i] + (i == 0 || i == 3 ? 0 : j & 1 ? .55f : -.55f);
            /* Each rib's two sides face apart: the bands pick them out. */
            float turn = a + (j & 1 ? .8f : -.8f);
            Vert(mesh, s.x + (s.width + o) * u, s.y, s.z + (s.height + o) * v, 0, 0, cosf(turn), 0, sinf(turn));
        }
        if (i)
            JoinRings(mesh, SIDES);
    }
}

/* Bands of colour twist through the dome. */
static void PrismStone(Mesh *mesh, float x, float y, float z, float r)
{
    enum { SIDES = 24, RINGS = 13 };
    static const unsigned palette[] = {0xFF92BD, 0xA978DD, 0x59B7FF, 0x64F3DA, 0xC4F481, 0xFFEE7E, 0xFFA562, 0xFF7295};
    for (unsigned i = 0; i < RINGS; i++)
    {
        float a = (float)M_PI * i / (RINGS - 1), s = sinf(a), c = cosf(a);
        for (unsigned j = 0; j < SIDES; j++)
        {
            float b = 2 * (float)M_PI * j / SIDES + .22f * i;
            unsigned rgb = i == 0 ? 0xFFF9E6 : palette[j / 3];
            Colour(rgb >> 16, (rgb >> 8) & 255, rgb & 255);
            Vert(mesh, x + r * s * cosf(b), y + r * s * sinf(b), z + r * c, 0, 0, s * cosf(b), s * sinf(b), c);
        }
        if (i)
            JoinRings(mesh, SIDES);
    }
}

/* A cut stone, flat facets: n sides around, table on top. */
static void Gem(Mesh *mesh, float x, float y, float z, float rx, float ry, float h, unsigned n, float turn,
                const unsigned rgb[3])
{
    Part(mesh);
    for (unsigned i = 0; i < n; i++)
    {
        float a = turn + 2 * (float)M_PI * i / n, b = turn + 2 * (float)M_PI * (i + 1) / n, m = (a + b) / 2;
        float p[4][3] = {{x + rx * cosf(a), y + ry * sinf(a), z},
                         {x + rx * cosf(b), y + ry * sinf(b), z},
                         {x + .55f * rx * cosf(b), y + .55f * ry * sinf(b), z + h},
                         {x + .55f * rx * cosf(a), y + .55f * ry * sinf(a), z + h}};
        unsigned c = rgb[i % 2];
        Colour(c >> 16, (c >> 8) & 255, c & 255);
        Quad(mesh, p, .75f * cosf(m), .75f * sinf(m), .66f);
        float t[4][3] = {{x, y, z + h}, {p[3][0], p[3][1], z + h}, {p[2][0], p[2][1], z + h}, {x, y, z + h}};
        Colour(rgb[2] >> 16, (rgb[2] >> 8) & 255, rgb[2] & 255);
        Quad(mesh, t, 0, 0, 1);
    }
}

static void Flat(Mesh *mesh, float x0, float y0, float x1, float y1, float z, unsigned rgb)
{
    float p[4][3] = {{x0, y0, z}, {x1, y0, z}, {x1, y1, z}, {x0, y1, z}};
    Colour(rgb >> 16, (rgb >> 8) & 255, rgb & 255);
    Quad(mesh, p, 0, 0, 1);
}

enum { COVER_BARE, COVER_FINGERLESS, COVER_FULL };

typedef struct
{
    unsigned cover;
    unsigned finger, thumb;             /* skin, or the glove's when it is whole */
    unsigned palm, thenar, knuckles[4]; /* index to little finger */
    unsigned trim;                      /* around the fingers' openings; 0, none */
} HandLook;

#define BARE(skin, thumb) {COVER_BARE, skin, thumb, skin, thumb, {skin, skin, skin, skin}, 0}
static const HandLook kHandLooks[NX_HAND_COUNT] = {
    [NX_HAND_TODAY] = {COVER_FINGERLESS, 0xF5A97B, 0xEE9E70, 0x192442, 0x243254, {0x263660, 0x263660, 0x263660, 0x263660}},
    [NX_HAND_GEN1] = BARE(0xF6B58C, 0xF0AC82),
    [NX_HAND_GEN2] = BARE(0xF9CDB0, 0xF4C3A4),
    [NX_HAND_GEN3] = {COVER_FINGERLESS, 0xF9CDB0, 0xF4C3A4, 0xEFAF62, 0xE8A657, {0xEFAF62, 0xEFAF62, 0xEFAF62, 0xEFAF62}, 0xD8923F},
    [NX_HAND_GEN4] = BARE(0xF9CDB0, 0xF4C3A4),
    [NX_HAND_GEN5] = BARE(0xF9CDB0, 0xF4C3A4),
    [NX_HAND_GEN6] = BARE(0xF9CDB0, 0xF4C3A4),
    [NX_HAND_GEN7] = BARE(0xF7C3A0, 0xF1B893),
};

#define PATCH(path, lift, colour, ...) \
    Patch(mesh, path, COUNT(path), (const float[4][2])__VA_ARGS__, lift, colour, 6)
#define STITCH(path, lift, colour, ...) \
    Patch(mesh, path, COUNT(path), (const float[4][2])__VA_ARGS__, lift, colour, 2)
#define BAND(path, y0, y1, out, colour) Band(mesh, path, COUNT(path), y0, y1, out, colour)
#define RIBS(path, y0, y1, out, colour) Ribs(mesh, path, COUNT(path), y0, y1, out, colour)

static void DressToday(Mesh *mesh)
{
    static const Section cuff[] = {{3, 24, 1, 15, 11}, {3, 26, 1, 17, 13}, {3, 35, 0, 17, 13}, {4, 37, 0, 15, 11}};
    static const Section stripe[] = {{3, 31, .5f, 17.4f, 13.4f}, {3, 34, .2f, 17.4f, 13.4f}};
    SWEEP(mesh, kSleeve, 12, 0x254493);
    Part(mesh);
    SWEEP(mesh, cuff, 16, 0xB51935);
    SWEEP(mesh, stripe, 16, 0xFFC64A);
    BAND(cuff, 26, 27.5f, .5f, 0xEA4851);
    Part(mesh);
    SWEEP(mesh, kHandPanel, 16, 0x344D86);
    for (int side = -1; side <= 1; side += 2)
        for (int i = 0; i < 4; i++)
        {
            float y = 5 + i * 3, x = side * (11 - .38f * (y - 5));
            STITCH(kHandPanel, .55f, 0x819ED6, {{x, y}, {x + .55f, y}, {x + .1f, y + 1.7f}, {x - .45f, y + 1.7f}});
        }
    /* Embroidered chevron follows the slope of the back of the glove. */
    Colour(255, 209, 71);
    for (int side = -1; side <= 1; side += 2)
    {
        float patch[4][3] = {{2, 8, 21.3f}, {2 + side * 9, 11, 19.9f}, {2 + side * 9, 15, 18.3f}, {2, 12, 20.5f}};
        Quad(mesh, patch, 0, .32f, .95f);
    }
}

/* A block standing on the wrist: a convex outline, going around it, raised
 * from z to z + h with its top edge cut. */
static void Block(Mesh *mesh, const float (*o)[2], unsigned n, float z, float h, float cut, unsigned side, unsigned top)
{
    float cx = 0, cy = 0;
    Part(mesh);
    for (unsigned i = 0; i < n; i++)
        cx += o[i][0] / n, cy += o[i][1] / n;
    for (unsigned i = 0; i < n; i++)
    {
        const float *a = o[i], *b = o[(i + 1) % n];
        float nx = b[1] - a[1], ny = a[0] - b[0], l = hypotf(nx, ny);
        nx /= l, ny /= l;
        if (nx * (a[0] - cx) + ny * (a[1] - cy) < 0)
            nx = -nx, ny = -ny;
        float ka = 1 - cut / hypotf(a[0] - cx, a[1] - cy), kb = 1 - cut / hypotf(b[0] - cx, b[1] - cy);
        float ax = cx + (a[0] - cx) * ka, ay = cy + (a[1] - cy) * ka;
        float bx = cx + (b[0] - cx) * kb, by = cy + (b[1] - cy) * kb;
        float wall[4][3] = {{a[0], a[1], z}, {b[0], b[1], z}, {b[0], b[1], z + h - cut}, {a[0], a[1], z + h - cut}};
        float edge[4][3] = {{a[0], a[1], z + h - cut}, {b[0], b[1], z + h - cut}, {bx, by, z + h}, {ax, ay, z + h}};
        float face[4][3] = {{cx, cy, z + h}, {ax, ay, z + h}, {bx, by, z + h}, {cx, cy, z + h}};
        Colour(side >> 16, (side >> 8) & 255, side & 255);
        Quad(mesh, wall, nx, ny, 0);
        Quad(mesh, edge, nx * .7f, ny * .7f, .71f);
        Colour(top >> 16, (top >> 8) & 255, top & 255);
        Quad(mesh, face, 0, 0, 1);
    }
}

/* The same with a rounded outline. */
static void Button(Mesh *mesh, float x, float y, float rx, float ry, float z, float h, float cut, unsigned side,
                   unsigned top)
{
    float o[14][2];
    for (unsigned i = 0; i < 14; i++)
        o[i][0] = x + rx * cosf(2 * (float)M_PI * i / 14), o[i][1] = y + ry * sinf(2 * (float)M_PI * i / 14);
    Block(mesh, o, 14, z, h, cut, side, top);
}

/* A flat band of eight faces around the wrist. */
static void Facets(Mesh *mesh, const Section *p, unsigned count, float y0, float y1, float out, unsigned rgb)
{
    Section a = PathAt(p, count, y0), b = PathAt(p, count, y1);
    Part(mesh);
    Colour(rgb >> 16, (rgb >> 8) & 255, rgb & 255);
    for (unsigned i = 0; i < 8; i++)
    {
        float t0 = (float)M_PI * (i - .5f) / 4, t1 = (float)M_PI * (i + .5f) / 4, m = (float)M_PI * i / 4;
        float q[4][3] = {{a.x + (a.width + out) * cosf(t0), y0, a.z + (a.height + out) * sinf(t0)},
                         {a.x + (a.width + out) * cosf(t1), y0, a.z + (a.height + out) * sinf(t1)},
                         {b.x + (b.width + out) * cosf(t1), y1, b.z + (b.height + out) * sinf(t1)},
                         {b.x + (b.width + out) * cosf(t0), y1, b.z + (b.height + out) * sinf(t0)}};
        Quad(mesh, q, cosf(m), 0, sinf(m));
    }
}

#define OUTLINE(...) (const float[][2])__VA_ARGS__

/* 1: a bare arm and one plain, wide wristband. */
static void DressGen1(Mesh *mesh)
{
    Part(mesh);
    SWEEP(mesh, kForearm, 16, 0xF6B58C);
    RIBS(kForearm, 21, 36, 2.9f, 0x373946);
    BAND(kForearm, 20.6f, 22.4f, 3.3f, 0x232531);
    BAND(kForearm, 34.6f, 36.4f, 3.3f, 0x232531);
}

/* 2: a black cuff with a big rounded gadget over it: white hinges, a yellow
 * light, and a tube across its end; a red sleeve. */
static void DressGen2(Mesh *mesh)
{
    static const Section tube[] = {{-8, 19, 20, 0, 0}, {-7.8f, 19, 20, 4.6f, 4.6f}, {10.5f, 19, 20, 4.6f, 4.6f}, {11, 19, 20, 0, 0}};
    static const Section collar[] = {{-9.6f, 19, 20, 0, 0}, {-9.5f, 19, 20, 4, 4}, {-7.6f, 19, 20, 4, 4}, {-7.5f, 19, 20, 0, 0}};
    static const Section tip[] = {{-13, 19, 20, 0, 0}, {-12.6f, 19, 20, 1.6f, 1.6f}, {-9.6f, 19, 20, 2.8f, 2.8f}, {-9.5f, 19, 20, 0, 0}};
    static const Section label[] = {{-1.6f, 19, 20, 4.8f, 4.8f}, {4, 19, 20, 4.8f, 4.8f}};
    Part(mesh);
    SWEEP(mesh, kCoat, 16, 0xC8402F);
    BAND(kForearm, 20.5f, 44, 2.6f, 0x33353D);
    Block(mesh, OUTLINE({{-7, 22.5f}, {-1, 21}, {7, 21}, {13, 22.5f}, {14.2f, 28}, {14.2f, 39}, {11.5f, 45.5f}, {6.5f, 48.4f},
                         {-.5f, 48.4f}, {-5.5f, 45.5f}, {-8.2f, 39}, {-8.2f, 28}}), 12, 8, 10, 1.6f, 0x4A57AE, 0x5D6CC8);
    Flat(mesh, -8, 30, 14, 31.4f, 18.2f, 0x242A55);
    /* Recessed indicator and the grille below the hinge. */
    Button(mesh, 3, 40, 6, 2.9f, 17.7f, .9f, .4f, 0x8798EC, 0x232750);
    Button(mesh, 3, 40, 4.7f, 1.85f, 18.5f, .65f, .32f, 0xE58730, 0xFFD43F);
    Flat(mesh, .4f, 39, 4, 39.6f, 19.25f, 0xFFF9BD);
    for (int i = -2; i <= 2; i++)
        Flat(mesh, 2.5f + 2 * i, 33, 3.5f + 2 * i, 36 - .45f * abs(i), 18.15f, 0x292B61);
    Button(mesh, -7.4f, 30.6f, 4.2f, 4.2f, 10, 9.8f, 1.2f, 0xD8DDEB, 0xF8F9FD);
    Button(mesh, 13.4f, 30.6f, 4.2f, 4.2f, 10, 9.8f, 1.2f, 0xD8DDEB, 0xF8F9FD);
    Part(mesh);
    for (int i = -1; i <= 1; i += 2)
    {
        float x = 3 + i * 10.4f;
        Button(mesh, x, 30.6f, 2.35f, 2.35f, 19.7f, .55f, .25f, 0xA5AFD1, 0xBECBED);
        Flat(mesh, x - 1.45f, 30.3f, x + 1.45f, 30.9f, 20.4f, 0x67789C);
    }
    Part(mesh);
    SWEEP(mesh, tip, 12, 0xF29A3E);
    Part(mesh);
    SWEEP(mesh, collar, 14, 0xF8F9FD);
    Part(mesh);
    SWEEP(mesh, tube, 14, 0x4A57AE);
    SWEEP(mesh, label, 14, 0x2A2C38);
    Flat(mesh, -.2f, 17.4f, 2.6f, 20.6f, 25.1f, 0xF7D24A);
}

/* 3: a tan glove without fingers, a blue guard down its back, a rolled cuff;
 * black sleeve, red further up. */
static void DressGen3(Mesh *mesh)
{
    static const Section guard[] = {{2, -1.5f, 16.5f, 9, .6f}, {2, 0, 17, 13, 3.2f}, {2, 5, 16.6f, 15.5f, 4.6f},
                                    {2, 13, 13.6f, 15, 5}, {2, 21, 10.6f, 12, 4.4f}, {2, 28, 10, 9.5f, 4}, {2, 29.6f, 10, 6, 1}};
    Part(mesh);
    SWEEP(mesh, kSleeve, 16, 0x2B2D35);
    BAND(kSleeve, 74, 142, 1, 0xD23B4F);
    BAND(kForearm, 34, 38.5f, 3, 0x2B2D35);
    BAND(kForearm, 23, 35, 3.4f, 0xEFAF62);
    Part(mesh);
    BAND(kForearm, 32, 34.5f, 3.9f, 0xBE7133);
    Part(mesh);
    SWEEP(mesh, guard, 20, 0x184D79);
    /* A raised leather panel with a welt and two rows of stitches. */
    PATCH(guard, .60f, 0x348FC3, {{-10, 1}, {10, 1}, {13, 6}, {-13, 6}});
    PATCH(guard, .60f, 0x348FC3, {{-13, 6}, {13, 6}, {7, 27}, {-7, 27}});
    for (int side = -1; side <= 1; side += 2)
        for (int i = 0; i < 6; i++)
        {
            float y = 6 + 3.2f * i, x = side * (11 - .28f * (y - 6));
            STITCH(guard, .96f, 0x98D7EC,
                  {{x, y}, {x + side * .6f, y}, {x, y + 2}, {x - side * .6f, y + 2}});
        }
}

/* 4: a bare arm and a chunky blue watch, its screen green. */
static void DressGen4(Mesh *mesh)
{
    Part(mesh);
    SWEEP(mesh, kForearm, 16, 0xF9CDB0);
    BAND(kForearm, 24, 36, 1.8f, 0x35639A);
    Block(mesh, OUTLINE({{-8, 20}, {14, 20}, {16, 22}, {16, 33}, {13, 39.5f}, {9, 41.5f}, {-3, 41.5f}, {-7, 39.5f}, {-10, 33},
                         {-10, 22}}), 10, 7, 10, 1.6f, 0x35639A, 0x4379B5);
    Block(mesh, OUTLINE({{-8, 22}, {9, 22}, {9, 34}, {-8, 34}}), 4, 16, 1.6f, .5f, 0x22303F, 0x22303F);
    /* A sample LCD face painted on the glass. */
    Flat(mesh, -6.9f, 23, 7.9f, 33, 17.8f, 0x589D76);
    Flat(mesh, -6.5f, 23.6f, 7.9f, 33, 17.9f, 0x99E697);
    float shine[4][3] = {{1, 23.6f, 18}, {4, 23.6f, 18}, {-2, 33, 18}, {-5, 33, 18}};
    Colour(0xBE, 0xF5, 0xA9);
    Quad(mesh, shine, 0, 0, 1);
    /* Seven-segment numerals, flat so there is no ink between pixels. */
    static const unsigned digits[] = {0x06, 0x5B, 0x4F, 0x66};
    static const float segments[][4] = {
        {0, 0, 2.6f, .8f}, {1.8f, 0, 2.6f, 3.4f}, {1.8f, 3.4f, 2.6f, 6.8f},
        {0, 6, 2.6f, 6.8f}, {0, 3.4f, .8f, 6.8f}, {0, 0, .8f, 3.4f}, {0, 3, 2.6f, 3.8f}};
    for (unsigned i = 0; i < COUNT(digits); i++)
        for (unsigned j = 0; j < COUNT(segments); j++)
            if (digits[i] & (1u << j))
            {
                float x = -6.8f + i * 3.25f + (i >= 2 ? 1.65f : 0);
                const float *d = segments[j];
                Flat(mesh, x + d[0], 24.9f + d[1], x + d[2], 24.9f + d[3], 18.15f, 0x164537);
            }
    Flat(mesh, .1f, 26.4f, 1, 27.4f, 18.15f, 0x164537);
    Flat(mesh, .1f, 29.2f, 1, 30.2f, 18.15f, 0x164537);
    Block(mesh, OUTLINE({{10.4f, 22.6f}, {14, 22.6f}, {14, 33}, {10.4f, 33}}), 4, 16, 2, .5f, 0xB93A48, 0xE4525F);
    for (int i = 0; i < 3; i++)
        Flat(mesh, 11.1f, 26 + 1.6f * i, 13.3f, 26.65f + 1.6f * i, 18.2f, 0x9E293A);
    Button(mesh, 3, 37.4f, 4.3f, 3.4f, 16.7f, .65f, .3f, 0x87B2DF, 0x192E53);
    Button(mesh, 3, 37.4f, 3.4f, 2.6f, 17.3f, 1.3f, .5f, 0xC45C86, 0xF08CB0);
}

/* 5: a bare hand, a long dark ribbed cuff and a loose light jacket. */
static void DressGen5(Mesh *mesh)
{
    static const Section jacket[] = {{4, 40, 0, 13, 10}, {4, 41, 0, 18, 14.6f}, {5, 45, -1, 22.5f, 18.6f}, {7, 58, -3, 25, 21}, {16, 142, -22, 28, 24}};
    RIBS(kForearm, 20.5f, 43, 3.8f, 0x304D88);
    BAND(kForearm, 20.5f, 22.4f, 3.9f, 0x192F5B);
    BAND(kForearm, 23.2f, 24.5f, 4.3f, 0x719ACB);
    BAND(kForearm, 38, 42, 4.4f, 0x21395E);
    Part(mesh);
    SWEEP(mesh, jacket, 18, 0x55A6DA);
    BAND(jacket, 44, 46, .7f, 0x80C6EC);
    for (int side = -1; side <= 1; side += 2)
        PATCH(jacket, .4f, 0x337FBE, {{side * 8, 46}, {side * 13, 46}, {side * 17, 72}, {side * 16, 72}});
}

/* 6: a bare hand and a heavy black bangle, open around the wrist, with a
 * round stone; a blue sleeve with a white stripe. */
static void DressGen6(Mesh *mesh)
{
    static const Section arm[] = {{3, 20, 1, 13.5f, 9.6f}, {3, 30, 0, 13, 9.6f}};
    static const Section bangle[] = {{3, 20.8f, 1, 15, 11.4f}, {3, 21, 1, 18.5f, 15}, {3, 23, 1, 21, 17.4f}, {3, 29, .6f, 21.6f, 18},
                                     {3, 33.5f, .4f, 19.6f, 16}, {3, 34, .4f, 14, 10}};
    Part(mesh);
    SWEEP(mesh, arm, 16, 0xF9CDB0);
    Part(mesh);
    SWEEP(mesh, kSleeve, 16, 0x3D62C8);
    PATCH(kSleeve, .5f, 0xF4F6FB, {{2, 34}, {7, 34}, {8, 44}, {2.4f, 44}});
    PATCH(kSleeve, .5f, 0xF4F6FB, {{2.4f, 44}, {8, 44}, {10.5f, 140}, {4, 140}});
    Part(mesh);
    SWEEP(mesh, bangle, 24, 0x2A2C34);
    PATCH(bangle, .4f, 0x646B7C, {{-17, 24.4f}, {-5, 24.4f}, {-5.6f, 26.2f}, {-17, 26.6f}});
    PATCH(bangle, .4f, 0x646B7C, {{5, 24.4f}, {17, 24.4f}, {17, 26.6f}, {5.6f, 26.2f}});
    Button(mesh, 3, 26.8f, 7.4f, 7.4f, 14, 5.6f, 1, 0x141622, 0x424758);
    Button(mesh, 3, 26.8f, 5.8f, 5.8f, 19.4f, .8f, .42f, 0x878EA1, 0x131320);
    Part(mesh);
    PrismStone(mesh, 3, 26.8f, 19, 4.95f);
    Button(mesh, 1.4f, 24.9f, 1.2f, .72f, 22.4f, 1.1f, .2f, 0xE2FCFF, 0xFFFFFF);
}

/* 7: a bare arm and an angular white bracelet, a yellow crystal on it; a
 * striped short sleeve. */
static void DressGen7(Mesh *mesh)
{
    static const unsigned crystal[3] = {0xFFDD36, 0xEC8806, 0xFFF495};
    Part(mesh);
    SWEEP(mesh, kForearm, 16, 0xF7C3A0);
    BAND(kForearm, 84, 142, 6, 0x3E82CF);
    BAND(kForearm, 92, 101, 6.6f, 0xF4F6FB);
    BAND(kForearm, 112, 122, 6.6f, 0xF4F6FB);
    Facets(mesh, kForearm, COUNT(kForearm), 22.5f, 35.5f, 3, 0xDDE1E8);
    /* Its points, under the plate. */
    Block(mesh, OUTLINE({{-10, 21}, {-15.5f, 17.4f}, {-13.5f, 27}}), 3, 9, 6, .6f, 0xB4BAC6, 0xD2D7E0);
    Block(mesh, OUTLINE({{15, 36}, {21, 39.6f}, {19, 29}}), 3, 9, 6, .6f, 0xB4BAC6, 0xD2D7E0);
    Block(mesh, OUTLINE({{-8, 19.6f}, {5, 18.4f}, {16, 21}, {18.6f, 28}, {15, 36.6f}, {2, 38.4f}, {-9, 36}, {-12.6f, 28}}), 8, 7, 9.6f,
          2.4f, 0xC3C9D4, 0xF6F8FC);
    /* Dark sockets flank the stepped crystal setting. */
    Colour(0x25, 0x2A, 0x3D);
    for (int side = -1; side <= 1; side += 2)
    {
        float x = 3 + side * 11;
        float socket[4][3] = {{x, 23, 16.8f}, {x + 2.4f, 28, 16.8f}, {x, 33, 16.8f}, {x - 2.4f, 28, 16.8f}};
        Quad(mesh, socket, 0, 0, 1);
    }
    Block(mesh, OUTLINE({{3, 18.8f}, {12, 28.4f}, {3, 38}, {-6, 28.4f}}), 4, 15.6f, 2.2f, .9f, 0x727E92, 0x202335);
    Gem(mesh, 3, 28.4f, 17.8f, 6.9f, 8, 2.8f, 4, 0, crystal);
    float core[4][3] = {{3, 24.6f, 20.8f}, {4.7f, 28.4f, 20.8f}, {3, 32.2f, 20.8f}, {1.3f, 28.4f, 20.8f}};
    Colour(0xFF, 0xBC, 0x14);
    Quad(mesh, core, 0, 0, 1);
}

static void (*const kDress[NX_HAND_COUNT])(Mesh *) = {
    [NX_HAND_TODAY] = DressToday, [NX_HAND_GEN1] = DressGen1, [NX_HAND_GEN2] = DressGen2, [NX_HAND_GEN3] = DressGen3,
    [NX_HAND_GEN4] = DressGen4,   [NX_HAND_GEN5] = DressGen5, [NX_HAND_GEN6] = DressGen6, [NX_HAND_GEN7] = DressGen7,
};

/* The hand without its moving fingers, and the fingers in each pose. */
static bool BuildHand(unsigned item, Mesh *hand, Mesh fingers[GRIP_STEPS + 1])
{
    const HandLook *look = &kHandLooks[item];
    /* A whole glove's fingers are thicker than the skin; a bare hand's
     * knuckles are not. */
    float thick = look->cover == COVER_FULL ? .6f : 0, pad = look->cover == COVER_BARE ? -.4f : 0;

    if (!MeshAlloc(hand, 6144, 24576))
        return false;
    sHandParts = 0;
    sColour[3] = 0; /* the actors' shader: painted by vertex, no texture */
    Part(hand);
    SWEEP(hand, kHandPalm, 16, look->palm);
    SWEEP(hand, kHandThenar, 12, look->thenar);
    /* Precompute the grip once. Each joint turns progressively around
     * the knob so the fingertips travel in arcs instead of cutting through it. */
    for (unsigned pose = 0; pose <= GRIP_STEPS; pose++)
    {
        Mesh *mesh = &fingers[pose];
        if (!MeshAlloc(mesh, 560, 3072))
            return sColour[3] = 255, false;
        float close = (float)pose / GRIP_STEPS, open = 1 - close;
        Section thumb[] = {{-19, 5, 5, 5, 5},
                           {-21, 1, 5, 6, 6},
                           {-22 - 4 * open, -5, 4, 5, 5},
                           {-21 - 10 * open, -10 + 2 * open, 2, 4.7f, 4.7f},
                           {-19 - 15 * open, -13 + 4 * open, 1, 3.5f, 3.5f},
                           {-17 - 19 * open, -15 + 5 * open, 1, 0, 0}};
        for (unsigned i = 0; i < 5; i++)
            thumb[i].width += thick, thumb[i].height += thick;
        SWEEP(mesh, thumb, 10, look->thumb);
        sDigitEnd[0] = mesh->indexCount;
        /* Base x, height, radius, length scale, lateral spread and closed offset.
         * Leave clearance for the shaft between the middle and ring fingers. */
        static const float digits[][6] = {{-13, 11, 4.6f, .94f, -7, -2},
                                          {-3, 13, 4.8f, 1, -2, -3},
                                          {7, 12, 4.5f, .97f, 4, 6},
                                          {16, 9, 3.9f, .78f, 9, 5}};
        for (unsigned i = 0; i < 4; i++)
        {
            float x = digits[i][0], h = digits[i][1], r = digits[i][2], length = digits[i][3];
            float spread = digits[i][4] * open + digits[i][5] * close;
            float g = r + pad;
            Section glove[] = {{x * .8f, 10, 9, 5, 5},
                               {x, 4, h - 1, g + 1, g + .6f},
                               {x, -2, h + 1, g + 1, g + .7f},
                               {x, -8, h + 1, g + .6f, g + .6f},
                               {x, -9, h + 1, g, g}};
            if (!pose && look->cover != COVER_BARE)
                Sweep(hand, glove, 5, 10, look->knuckles[i], true);
            if (!pose && look->trim)
            {
                Section edge[] = {{x, -6.4f, h + 1, g + .7f, g + .7f},
                                  {x, -6.9f, h + 1, g + 1.2f, g + 1.2f},
                                  {x, -8.8f, h + 1, g + 1.1f, g + 1.1f},
                                  {x, -9.3f, h + 1, g, g}};
                Sweep(hand, edge, 4, 10, look->trim, true);
            }
            /* Continue bare digits into the palm in one surface. An inked
             * seam belongs only at the edge of a fingerless glove. */
            Section digit[12] = {{x * .72f, 11, 8, 4, 4},
                                 {x * .94f, 4, h - 1, g + 1, g + .9f},
                                 {x, -1, h + 1, g + 1.1f, g + .9f},
                                 {x, -6, h + 1, r + thick, r + thick}};
            static const float joints[][3] = {{5, .14f, 1},     {5, .42f, .94f},    {4, .88f, .98f},  {5, 1.43f, .86f},
                                              {5, 1.65f, .85f}, {4, 2.14f, .8f}, {3, 2.52f, .69f}, {2, 2.7f, 0}};
            float y = -6, z = h + 1;
            for (unsigned j = 0; j < 8; j++)
            {
                float angle = joints[j][1] * close + (.08f + .025f * j + .015f * i * j) * open;
                float step = joints[j][0] * length;
                y -= step * cosf(angle);
                z -= step * sinf(angle);
                float radius = r * joints[j][2] + (j < 7 ? thick : 0);
                digit[j + 4] = (Section){x + spread * fminf(1, j * (.14f + .11f * close)), y, z, radius, radius};
            }
            unsigned start = look->cover == COVER_BARE ? 0 : 3;
            Sweep(mesh, digit + start, COUNT(digit) - start, 10, look->finger, true);
            sDigitEnd[i + 1] = mesh->indexCount;
        }
        Upload(mesh, false);
    }
    Part(hand);
    kDress[item](hand);
    sHandPart[sHandParts] = hand->indexCount;
    sColour[3] = 255;
    Colour(255, 255, 255);
    Upload(hand, false);
    return true;
}
#undef BARE
#undef OUTLINE
#undef STITCH
#undef PATCH
#undef BAND
#undef RIBS
