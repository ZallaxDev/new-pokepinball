/* The evolution's item to collect, as a solid of our own that turns with the
 * game's frames. Each shape is a signed distance, in board pixels: X runs
 * right, Y up and Z out of the item's face. It is meshed once, when the board's
 * models are, so its edges are rounded and its light is smooth. */
enum { PICKUP_EX, PICKUP_LEAF, PICKUP_FIRE, PICKUP_LINK, PICKUP_MOON, PICKUP_WATER, PICKUP_BOLT, PICKUP_SUN,
       PICKUP_HEART, PICKUP_BLOCK, PICKUP_KINDS };
#define PICKUP_STEP .46f
enum { PICKUP_NX = 44, PICKUP_NY = 44, PICKUP_NZ = 28, PICKUP_VERTICES = 9000, PICKUP_TURN = 45, PICKUP_CYCLE = 75,
       PICKUP_OUT = 28, PICKUP_WHITE = 56, PICKUP_READY = 68 }; // gEvoItemAppearFrameThresholds up to frames 6, 25 and 29

static float PickupBox(float x, float y, float w, float h)
{
    x = fabsf(x) - w, y = fabsf(y) - h;
    return fminf(fmaxf(x, y), 0) + hypotf(fmaxf(x, 0), fmaxf(y, 0));
}

/* A flat shape given depth, its edges rounded by r. */
static float PickupSolid(float flat, float z, float half, float r)
{
    float a = flat + r, b = fabsf(z) - half + r;
    return fminf(fmaxf(a, b), 0) + hypotf(fmaxf(a, 0), fmaxf(b, 0)) - r;
}

static float PickupE(float x, float y)
{
    float d = PickupBox(x + 6.1f, y - 2.4f, 1.45f, 5.6f);
    d = fminf(d, PickupBox(x + 3.5f, y - 6.75f, 4.05f, 1.25f));
    d = fminf(d, PickupBox(x + 3.9f, y - 2.4f, 3.65f, 1.15f));
    return fminf(d, PickupBox(x + 3.5f, y + 1.95f, 4.05f, 1.25f));
}

static float PickupX(float x, float y)
{
    const float k = .70711f;
    x -= 3.7f, y += 3.9f;
    float u = k * (x + y), v = k * (y - x);
    return fminf(PickupBox(u, v, 5.5f, 1.35f), PickupBox(u, v, 1.35f, 5.5f));
}

static float PickupBlend(float a, float b, float k)
{
    float h = fmaxf(k - fabsf(a - b), 0) / k;
    return fminf(a, b) - h * h * k * .25f;
}

/* A limb from one point to another, thinner or thicker towards its end. */
static float PickupLimb(float x, float y, float z, const float a[3], const float b[3], float ra, float rb)
{
    float d[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, p[3] = {x - a[0], y - a[1], z - a[2]};
    float t = (p[0] * d[0] + p[1] * d[1] + p[2] * d[2]) / (d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    t = fminf(1, fmaxf(0, t));
    float ex = p[0] - t * d[0], ey = p[1] - t * d[1], ez = p[2] - t * d[2];
    return sqrtf(ex * ex + ey * ey + ez * ez) - (ra + (rb - ra) * t);
}

static float PickupPolygon(const float (*v)[2], int count, float x, float y)
{
    float best = 1e9f, sign = 1;
    for (int i = 0, j = count - 1; i < count; j = i++)
    {
        float ex = v[j][0] - v[i][0], ey = v[j][1] - v[i][1], wx = x - v[i][0], wy = y - v[i][1];
        float t = fminf(1, fmaxf(0, (wx * ex + wy * ey) / (ex * ex + ey * ey)));
        float bx = wx - t * ex, by = wy - t * ey;
        best = fminf(best, bx * bx + by * by);
        bool above = y >= v[i][1], below = y < v[j][1], left = ex * wy > ey * wx;
        if ((above && below && left) || (!above && !below && !left))
            sign = -sign;
    }
    return sign * sqrtf(best);
}

/* The leaf's own axes: along its rib and across it. */
static void PickupLeafAxes(float x, float y, float *along, float *across)
{
    const float c = .83f, s = .56f;
    *along = s * x + c * y, *across = c * x - s * y;
}

/* A round drop standing on its belly, its tip leaning aside. */
static float PickupDrop(float x, float y, float z, float r, float top, float lean)
{
    const float belly[3] = {0, 0, 0}, neck[3] = {lean * .35f, top * .55f, 0}, tip[3] = {lean, top, 0};
    float d = PickupBlend(PickupLimb(x, y, z, belly, neck, r, r * .42f), PickupLimb(x, y, z, neck, tip, r * .42f, .35f), 1.2f);
    return d;
}

static float PickupShape(unsigned kind, float x, float y, float z)
{
    static const float bolt[][2] = {{1.2f, 7.6f}, {-5.2f, -.9f}, {-1.3f, -.9f}, {-3.1f, -7.6f}, {5.4f, 1.7f}, {1.1f, 1.7f}, {4.6f, 7.6f}};
    switch (kind)
    {
    default:
        // The X stands before the E on both sides, as the sprite draws it.
        return fminf(PickupSolid(PickupE(x, y), z, 1.9f, .65f), PickupSolid(PickupX(x, y), z, 2.9f, .75f));
    case PICKUP_LEAF:
    {
        float u, v;
        PickupLeafAxes(x, y, &u, &v);
        z -= .06f * v * v + .025f * u * u - 1;
        // Two arcs that meet at the tips, and a stalk.
        float blade = hypotf(fabsf(v) + 5.6f, u - .6f) - 9.7f;
        float rib = .35f * fmaxf(0, 1 - fabsf(v) / .55f);
        float d = PickupSolid(blade, z, 1.05f - rib, .5f);
        const float a[3] = {-3.9f, -5.9f, 0}, b[3] = {-5, -8, 0};
        return .8f * fminf(d, PickupLimb(x, y, z, a, b, .75f, .65f));
    }
    case PICKUP_FIRE:
    {
        float d = PickupDrop(x, y + 3, z, 4.6f, 10.5f, 1.4f);
        for (int i = 0; i < 3; i++)
        {
            // Three lower tongues around the main one.
            float a = .6f + i * 2.0944f, c = cosf(a), s = sinf(a);
            d = PickupBlend(d, PickupDrop(x - 2.9f * c, y + 3.2f, z - 2.9f * s, 2.3f, 5.8f + .9f * i, 1.6f * c), .9f);
        }
        return .85f * d;
    }
    case PICKUP_LINK:
    {
        // Two plugs and the cable between them, an S that crosses once.
        static const float path[][3] = {{-3, -4.4f, 0}, {.6f, -4.9f, .6f}, {2.6f, -3, 1}, {1, -1, .7f}, {-1.6f, .8f, -.7f},
                                        {-2.8f, 2.9f, -1}, {-.6f, 4.9f, -.6f}, {3, 4.4f, 0}};
        float d = 1e9f;
        for (int i = 0; i < 7; i++)
            d = fminf(d, PickupLimb(x, y, z, path[i], path[i + 1], .85f, .85f));
        for (int i = -1; i <= 1; i += 2)
        {
            float u = i * x - 5.2f, v = i * y - 4.4f;
            d = fminf(d, PickupSolid(PickupBox(u, v, 2.7f, 2.6f), z, 2, .7f));
            d = fminf(d, PickupSolid(PickupBox(u - 3.4f, v, .9f, 1.7f), z, 1.2f, .3f));
        }
        return d;
    }
    case PICKUP_MOON:
        return PickupSolid(fmaxf(hypotf(x, y) - 7.4f, 5.7f - hypotf(x + 3.9f, y - 1.2f)), z, 2.3f, 1.3f);
    case PICKUP_WATER:
        return .9f * PickupDrop(x, y + 2.4f, z, 5, 10, 0);
    case PICKUP_BOLT:
        return PickupSolid(PickupPolygon(bolt, 7, x, y), z, 2, .55f);
    case PICKUP_SUN:
    {
        float d = sqrtf(x * x + y * y + 1.7f * z * z) - 4.3f, a = atan2f(y, x);
        a -= roundf(a / .785398f) * .785398f;
        float r = hypotf(x, y), u = r * cosf(a) - 6.9f, v = r * sinf(a);
        return .75f * fminf(d, sqrtf(.62f * u * u + v * v + z * z) - 1.35f);
    }
    case PICKUP_HEART:
    {
        // Two lobes and the point, fuller in the middle.
        float u = fabsf(x), v = y + .4f;
        const float lobe[3] = {3, 2.6f, 0}, point[3] = {0, -5.8f, 0};
        float d = PickupLimb(u, v, 1.35f * z, lobe, point, 4.3f, .9f);
        return .72f * d;
    }
    case PICKUP_BLOCK:
        return PickupSolid(PickupBox(x, y, 4.7f, 4.7f), z, 4.7f, .8f);
    }
}

static void PickupMix(float c[3], unsigned rgb, float share)
{
    share = fminf(1, fmaxf(0, share));
    c[0] += ((rgb >> 16) - c[0]) * share;
    c[1] += ((rgb >> 8 & 255) - c[1]) * share;
    c[2] += ((rgb & 255) - c[2]) * share;
}

static void PickupPaint(unsigned kind, float x, float y, float z, const float n[3], Vertex *v)
{
    float front = (fabsf(n[2]) - .45f) / .35f;
    float c[3] = {0, 0, 0};
    switch (kind)
    {
    default:
        PickupMix(c, 0xe2800c, 1);
        PickupMix(c, 0xffdc28, front);
        // The brown line that parts the two letters where they cross.
        if (fabsf(z) < 2.3f && PickupE(x, y) < .3f)
            PickupMix(c, 0x7e320a, 1 - (PickupX(x, y) - .55f) / .4f);
        break;
    case PICKUP_LEAF:
    {
        float along, across;
        PickupLeafAxes(x, y, &along, &across);
        PickupMix(c, 0x0f8a1c, 1);
        PickupMix(c, 0x35d32b, front);
        // The rib and its veins.
        float vein = fabsf(across) < .2f ? 0 : fabsf(fmodf(along + 20 - .8f * fabsf(across), 2.8f) - 1.4f);
        PickupMix(c, 0x0c7418, fmaxf(1 - (fabsf(across) - .3f) / .4f, .75f - vein / .5f) * front);
        break;
    }
    case PICKUP_FIRE:
    {
        // Yellow at the heart, orange, and red at the tips.
        float h = y + 1.1f * cosf(3 * atan2f(z, x) + .9f);
        PickupMix(c, 0xffd03c, 1);
        PickupMix(c, 0xff9a14, (h + 4.4f) / 1);
        PickupMix(c, 0xf2400e, (h + .6f) / 1);
        break;
    }
    case PICKUP_LINK:
    {
        bool plug = fabsf(x) > 2.4f && fabsf(y) > 1.7f && x * y > 0, tip = fabsf(x) > 7.9f;
        PickupMix(c, tip ? 0xd9dde8 : !plug ? 0xaeb4c4 : x > 0 ? 0x7a3cf0 : 0x858c9e, 1);
        break;
    }
    case PICKUP_MOON:
        PickupMix(c, 0xe89a10, 1);
        PickupMix(c, 0xffe832, front);
        break;
    case PICKUP_WATER:
        PickupMix(c, 0x5b86f2, 1);
        PickupMix(c, 0xa9c8ff, (y + 3) / 9);
        break;
    case PICKUP_BOLT:
        PickupMix(c, 0xf08a10, 1);
        PickupMix(c, 0xffe428, front);
        break;
    case PICKUP_SUN:
        PickupMix(c, hypotf(x, y) < 5 ? 0xffdc20 : 0xffa51c, 1);
        break;
    case PICKUP_HEART:
        PickupMix(c, 0xf5263c, 1);
        break;
    case PICKUP_BLOCK:
        PickupMix(c, 0x6f8cf8, 1);
        PickupMix(c, 0xa9baff, (n[1] - .5f) / .3f);
        break;
    }
    v->r = c[0], v->g = c[1], v->b = c[2];
    v->a = 0; // no texture (pokemon.frag)
}

/* Surface nets: a vertex in each cell that the surface crosses, slid onto it. */
static bool BuildPickup(unsigned kind)
{
    enum { ROW = PICKUP_NX, LAYER = PICKUP_NX * PICKUP_NY, COUNT = LAYER * PICKUP_NZ };
    Mesh *mesh = &sMonMeshes[MON_PICKUP + kind];
    float *d = malloc(COUNT * sizeof(*d));
    int *at = malloc(COUNT * sizeof(*at));
    bool good = d && at && MeshAlloc(mesh, PICKUP_VERTICES, PICKUP_VERTICES * 6);
    const float x0 = -(PICKUP_NX - 1) * .5f * PICKUP_STEP, y0 = -(PICKUP_NY - 1) * .5f * PICKUP_STEP;
    const float z0 = -(PICKUP_NZ - 1) * .5f * PICKUP_STEP;
    for (int i = 0; good && i < COUNT; i++)
    {
        float here = PickupShape(kind, x0 + PICKUP_STEP * (i % ROW), y0 + PICKUP_STEP * (i / ROW % PICKUP_NY),
                                 z0 + PICKUP_STEP * (i / LAYER));
        // Nothing of the surface is nearer than that: the same side as far along the row.
        int same = (int)(.95f * fabsf(here) / PICKUP_STEP);
        d[i] = here, at[i] = -1;
        for (; same > 0 && i % ROW + 1 < ROW; same--)
            d[++i] = here, at[i] = -1;
    }
    for (int i = 0; good && i < COUNT; i++)
    {
        int cx = i % ROW, cy = i / ROW % PICKUP_NY, cz = i / LAYER;
        if (cx + 1 == PICKUP_NX || cy + 1 == PICKUP_NY || cz + 1 == PICKUP_NZ)
            continue;
        static const int corner[8] = {0, 1, ROW, ROW + 1, LAYER, LAYER + 1, LAYER + ROW, LAYER + ROW + 1};
        unsigned inside = 0;
        for (int k = 0; k < 8; k++)
            inside += d[i + corner[k]] < 0;
        if (!inside || inside == 8)
            continue;
        if (mesh->vertexCount == mesh->vertexMax)
        {
            good = false;
            break;
        }
        float p[3] = {x0 + PICKUP_STEP * (cx + .5f), y0 + PICKUP_STEP * (cy + .5f), z0 + PICKUP_STEP * (cz + .5f)};
        float n[3] = {0, 0, 1};
        for (int pass = 0; pass < 2; pass++)
        {
            const float e = .12f;
            float here = PickupShape(kind, p[0], p[1], p[2]);
            n[0] = PickupShape(kind, p[0] + e, p[1], p[2]) - PickupShape(kind, p[0] - e, p[1], p[2]);
            n[1] = PickupShape(kind, p[0], p[1] + e, p[2]) - PickupShape(kind, p[0], p[1] - e, p[2]);
            n[2] = PickupShape(kind, p[0], p[1], p[2] + e) - PickupShape(kind, p[0], p[1], p[2] - e);
            float length = fmaxf(1e-6f, sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]));
            for (int k = 0; k < 3; k++)
            {
                n[k] /= length;
                p[k] -= n[k] * fminf(PICKUP_STEP, fmaxf(-PICKUP_STEP, here));
            }
        }
        // The model's Z is up, and its Y comes out of the face.
        at[i] = Vert(mesh, p[0], p[2], p[1], -1, 0, n[0], n[2], n[1]);
        PickupPaint(kind, p[0], p[1], p[2], n, &mesh->vertices[at[i]]);
        // The faces across the edges that end at this cell's first corner.
        static const int step[3] = {1, ROW, LAYER};
        const int cell[3] = {cx, cy, cz};
        for (int axis = 0; axis < 3; axis++)
        {
            int b = step[(axis + 1) % 3], c = step[(axis + 2) % 3];
            if (!cell[(axis + 1) % 3] || !cell[(axis + 2) % 3] || (d[i] < 0) == (d[i + step[axis]] < 0))
                continue;
            Tri(mesh, at[i], at[i - b], at[i - b - c]);
            Tri(mesh, at[i], at[i - b - c], at[i - c]);
        }
    }
    free(d);
    free(at);
    if (!good)
        return false;
    // Most need a third of the room.
    Vertex *vertices = realloc(mesh->vertices, mesh->vertexCount * sizeof(*vertices));
    uint32_t *indices = realloc(mesh->indices, mesh->indexCount * sizeof(*indices));
    mesh->vertices = vertices ? vertices : mesh->vertices;
    mesh->indices = indices ? indices : mesh->indices;
    mesh->vertexMax = mesh->vertexCount, mesh->indexMax = mesh->indexCount;
    Upload(mesh, false);
    return mesh->vbo && mesh->ibo;
}

/* Where a place of the flat board has something tall over it, the item stands
 * aside of the game's place, in board pixels: over the floor the ball comes by,
 * and well inside the nine pixels in which the ball takes it, since the ball
 * comes from any side. The third is how
 * much higher it floats, where what hides it is wider than that. */
static const signed char kPickupAside[2][8][3] = {
    [0][1] = {5, -1, 4},  // behind the cave: right of the egg
    [1][2] = {-5, 4, -3}, // before the rock with the sign, by the lane's arrow
    [1][5] = {0, -2, 7},  // among the Shroomish: over their heads
};
enum { PICKUP_HEIGHT = 9 };
static const float kPickupRoll[PICKUP_KINDS] = {[PICKUP_BOLT] = .10f, [PICKUP_SUN] = .20f, [PICKUP_HEART] = .14f, [PICKUP_BLOCK] = .12f};

/* The item's place, the height of its middle, and that of the ground below it. */
static float PickupPlace(const NxTableState *state, const NxTableActor *a, float *x, float *y, float *ground)
{
    // (The Game Boy's tables have places of their own, and one floor.)
    static const signed char none[3];
    const signed char *aside = GbTable() ? none : kPickupAside[sTable == 1][a->tilePose[0] >> 4];
    float corner = a->tilePose[1] ? 0 : 16;
    *x = a->x + corner + aside[0], *y = a->y + corner + aside[1];
    *ground = BallGround(state, *x, y, !GbTable() && a->tilePose[0] >> 4 > 5 ? 2 : 0);
    return *ground + PICKUP_HEIGHT + aside[2];
}

/* Over the floor or the ramp where the ball takes it, at the height of the ball. */
static void PlacePickup(const NxTableState *state, const NxTableActor *a)
{
    unsigned kind = a->tilePose[0] & 15;
    if (sMonCount >= MON_LIMIT || kind >= PICKUP_KINDS)
        return;
    bool spawn = a->tilePose[1], still = gNxSettings.reduceMotion;
    float x, y, ground, z = PickupPlace(state, a, &x, &y, &ground);
    // The game's frames: a whole turn in 45 ticks and 30 facing the player.
    float t = fminf(1, a->tilePose[2] / (float)PICKUP_TURN), beat = 2 * (float)M_PI * a->tilePose[2] / PICKUP_CYCLE;
    float size = 1, tall = 1, turn = still ? 0 : 2 * (float)M_PI * t, bob = still ? 0 : .8f * sinf(beat), flash = 0;
    if (spawn)
    {
        // It comes out of the ring of light, turning faster, and turns white
        // near the end, from where it takes its colours.
        float tick = a->tilePose[1] - 1, left = fmaxf(0, PICKUP_READY - tick);
        size = fminf(1, fmaxf(0, (tick - PICKUP_OUT) / 12));
        if (size <= 0)
            return;
        if (!still)
            turn -= left * .24f;
        flash = .88f * fminf(1, fmaxf(0, (tick - PICKUP_WHITE + 4) / 4)) * fminf(1, left / (PICKUP_READY - PICKUP_WHITE));
    }
    // The flame flickers and the drop wobbles, as their sprites do.
    if (!still && (kind == PICKUP_FIRE || kind == PICKUP_WATER))
        tall = 1 + (kind == PICKUP_FIRE ? .10f : .08f) * sinf(3 * beat);
    // It leans back towards the camera, less than a picture would, so that its
    // top shows, and rests a little aside, so that its edge does.
    // The block shows a corner and more of its top, as its sprite.
    bool block = kind == PICKUP_BLOCK;
    turn += block ? .65f : .30f;
    float lean = (float)M_PI / 2 - CAMERA_PITCH - (block ? .55f : .24f), c = cosf(lean), s = sinf(lean);
    Mat4 base = Translation(x + state->shakeX, y + state->shakeY, z + bob);
    base.m[5] = c, base.m[6] = s;
    base.m[9] = -s, base.m[10] = c;
    Mat4 spin = RotationZ(turn), scale = Scaling(size / sqrtf(tall), size / sqrtf(tall), size * tall);
    spin = Multiply(&spin, &scale);
    if (kPickupRoll[kind] != 0)
    {
        // Off the axis it turns on, so that it tumbles.
        Mat4 roll = Identity();
        roll.m[0] = roll.m[10] = cosf(kPickupRoll[kind]);
        roll.m[2] = -sinf(kPickupRoll[kind]);
        roll.m[8] = -roll.m[2];
        spin = Multiply(&spin, &roll);
    }
    sMons[sMonCount].model = Multiply(&base, &spin);
    sMons[sMonCount].pose = MON_PICKUP + kind;
    sMons[sMonCount].fade = 1;
    sMons[sMonCount].footZ = ground;
    sMons[sMonCount++].emission = flash; // towards white
}
