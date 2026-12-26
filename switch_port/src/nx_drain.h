/* The drain of the two main tables, of the Game Boy's and of their bonus boards: past the flippers the floor stops at a
 * lip, and the sand goes on a step lower, darker, down under the cabinet's
 * front wall, whose top hides what goes that way. Only a picture: the game has
 * no more board there. With the original sprites the floor goes on whole. */
#define DRAIN_UP (GbBonusTable() ? 168.0f : 0) /* the bonus boards' flippers are that much higher */
#define DRAIN_APRON (408.0f - DRAIN_UP) /* from here to the lip the floor is a mesh of its own */
#define DRAIN_LIP (432.0f - DRAIN_UP)   /* where the floor ends */
#define DRAIN_END (449.5f - DRAIN_UP)   /* the front wall */
#define DRAIN_FAR (474.0f - DRAIN_UP)   /* under it, out of sight */
#define DRAIN_LEFT (GbBonusTable() ? 84.8f : 98.2f)
#define DRAIN_RIGHT (GbBonusTable() ? 154.7f : 141.8f)
#define DRAIN_STEP 2.4f
#define DRAIN_SLOPE .3f

/* The floor without that piece, its strip before the lip, and what is under it.
 * The strip is drawn without its depth: what climbs out leans back over it. */
static Mesh sFloorOpen, sDrainLip, sDrain;

static bool DrainOpen(void)
{
    return (sTable <= 1 || GbTable() || GbBonusTable()) && gNxSettings.pokemon3d && Uploaded(&sDrain);
}

/* The part of a polygon on one side of x or y = at (axis 0 or 1). */
static unsigned DrainClip(const Vertex *in, unsigned count, Vertex *out, unsigned axis, float at, float sign)
{
    unsigned kept = 0;

    for (unsigned i = 0; i < count; i++)
    {
        const Vertex *a = &in[i], *b = &in[(i + 1) % count];
        float da = sign * ((axis ? a->y : a->x) - at), db = sign * ((axis ? b->y : b->x) - at);
        if (da >= 0)
            out[kept++] = *a;
        if ((da > 0 && db < 0) || (da < 0 && db > 0))
        {
            float t = da / (da - db);
            Vertex v = *a;
            v.x += t * (b->x - a->x), v.y += t * (b->y - a->y), v.z += t * (b->z - a->z);
            v.u += t * (b->u - a->u), v.v += t * (b->v - a->v);
            out[kept++] = v;
        }
    }
    return kept;
}

static void DrainKeep(Mesh *mesh, const Vertex *polygon, unsigned count)
{
    unsigned first = mesh->vertexCount;

    if (count < 3)
        return;
    for (unsigned i = 0; i < count; i++)
        mesh->vertices[mesh->vertexCount++] = polygon[i];
    for (unsigned i = 2; i < count; i++)
        Tri(mesh, first, first + i - 1, first + i);
}

/* A piece of the lower sand: the floor's own art, darker. The art of its rows
 * under the front wall is repeated from the last one seen. */
static void DrainSand(const float p[4][3], const float shade[4])
{
    unsigned v[4];
#ifdef GBRED_PLAN_ROWS
    const float rows = GbTable() ? GBRED_PLAN_ROWS : sData->floorRows; /* (a bonus board's plan has as many) */
#else
    const float rows = sData->floorRows;
#endif

    for (unsigned i = 0; i < 4; i++)
    {
        Colour(262 * shade[i], 238 * shade[i], 226 * shade[i]);
        v[i] = Vert(&sDrain, p[i][0], p[i][1], p[i][2], p[i][0] / BOARD_WIDTH,
                    1 - fminf(p[i][1], 446 - DRAIN_UP) / rows, 0, 0, 1);
    }
    Tri(&sDrain, v[0], v[1], v[2]);
    Tri(&sDrain, v[0], v[2], v[3]);
}

/* The height of what is below the floor at a row, 0 on the floor. */
static float DrainGround(float y)
{
    return y < DRAIN_LIP ? 0 : -DRAIN_STEP - DRAIN_SLOPE * (y - DRAIN_LIP);
}

/* What holds up a ball in the gap: the floor's lip under it, then the sand. */
static bool DrainUnderBall(float x, float y, float *base)
{
    if (!DrainOpen() || y <= DRAIN_LIP || x <= DRAIN_LEFT || x >= DRAIN_RIGHT)
        return false;
    float past = y - DRAIN_LIP;
    *base = DrainGround(y);
    if (past < BALL_RADIUS)
        *base = fmaxf(*base, sqrtf(BALL_RADIUS * BALL_RADIUS - past * past) - BALL_RADIUS);
    return true;
}

static bool BuildDrain(void)
{
    if ((sTable > 1 && !GbTable() && !GbBonusTable()) || sTableModel == NULL)
        return true;
    unsigned tris = sFloorTops.indexCount / 3, cut = 0;
    for (unsigned t = 0; t < tris; t++)
        for (unsigned k = 0; k < 3; k++)
            if (sFloorTops.vertices[sFloorTops.indices[3 * t + k]].y > DRAIN_APRON)
            {
                cut++;
                break;
            }
    /* Four pieces of seven corners at most for each one cut. */
    if (!MeshAlloc(&sFloorOpen, tris * 3 + cut * 28, tris * 3 + cut * 60) 
        || !MeshAlloc(&sDrainLip, cut * 12, cut * 30) || !MeshAlloc(&sDrain, 48, 72))
        return false;
    for (unsigned t = 0; t < tris; t++)
    {
        Vertex rest[12], next[12], out[12];
        unsigned count = 3;
        for (unsigned k = 0; k < 3; k++)
            rest[k] = sFloorTops.vertices[sFloorTops.indices[3 * t + k]];
        const struct { unsigned axis; float at, sign; } sides[] = {
            {1, DRAIN_APRON, -1}, {1, DRAIN_END, 1}, {0, DRAIN_LEFT, -1}, {0, DRAIN_RIGHT, 1}};
        for (unsigned s = 0; s < 4 && count >= 3; s++)
        {
            /* What is out by this side stays; the rest goes on to the next. */
            unsigned kept = DrainClip(rest, count, out, sides[s].axis, sides[s].at, sides[s].sign);
            DrainKeep(&sFloorOpen, out, kept);
            count = DrainClip(rest, count, next, sides[s].axis, sides[s].at, -sides[s].sign);
            memcpy(rest, next, count * sizeof(rest[0]));
        }
        if (count >= 3)
            DrainKeep(&sDrainLip, out, DrainClip(rest, count, out, 1, DRAIN_LIP, -1));
    }

    const float l = DRAIN_LEFT, r = DRAIN_RIGHT, lip = DRAIN_LIP, end = DRAIN_END, far = DRAIN_FAR;
    const float step = DrainGround(lip), low = DrainGround(end), deep = DrainGround(far);
    DrainSand((const float[4][3]){{l, lip, 0}, {r, lip, 0}, {r, lip, step}, {l, lip, step}},
              (const float[4]){.40f, .40f, .30f, .30f});
    DrainSand((const float[4][3]){{l, lip, step}, {r, lip, step}, {r, end, low}, {l, end, low}},
              (const float[4]){.62f, .62f, .40f, .40f});
    DrainSand((const float[4][3]){{l, end, low}, {r, end, low}, {r, far, deep}, {l, far, deep}},
              (const float[4]){.40f, .40f, .1f, .1f});
    for (unsigned side = 0; side < 2; side++)
    {
        float x = side ? r : l;
        DrainSand((const float[4][3]){{x, lip, 0}, {x, lip, step}, {x, far, deep}, {x, far, 0}},
                  (const float[4]){.34f, .30f, .1f, .1f});
    }
    Colour(255, 255, 255);
    return true;
}

static const Mesh *FloorMesh(void)
{
    return DrainOpen() ? &sFloorOpen : &sFloorTops;
}
