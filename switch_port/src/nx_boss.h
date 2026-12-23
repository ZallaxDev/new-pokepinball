/* The bonus boards' Pokémon in 3D (included by nx_table.c, whose meshes,
 * textures and matrices it uses). Each has the mesh of every pose of its
 * sprite (include/nx_boss_models.h); what is shown goes from the one to the
 * next over the time the game gives the sprite's frame, turning as a whole
 * rather than mixing, and is never swapped. */

/* The loaded models: a board's, kept until another board's are needed. */
static NxGfxTexture *sBossTexture[NX_BOSS_COUNT];
static bool sBossMissing[NX_BOSS_COUNT];

/* A Pokémon on the board, by its slot of NxTableState.bosses. */
typedef struct
{
    float turn[3];           /* yaw, tilt, roll */
    float place[3];          /* slide, lift, ahead */
    float size, flat;
} BossStance;

static struct
{
    bool used, mirror;
    uint8_t boss, slot;
    unsigned tick, frame, previous;
    unsigned step, steps; /* ticks into the change of frame, and its length */
    Mesh mesh;            /* as shown: goes to the frame's transient memory */
    float (*from)[6];     /* positions and normals when the frame changed */
    BossStance fromStance, stance;
    float jump[3];        /* what its place moved by at that moment, undone along the way */
    float x, y, z;
    float tint[3], flash, wash, fade, drowned;
    float top;            /* highest point above its ground, unscaled */
} sBosses[NX_TABLE_MAX_BOSSES];

static const NxBossModel *BossModel(unsigned boss)
{
    const NxBossModel *m = boss < NX_BOSS_COUNT && !sBossMissing[boss] ? NxBossModelFor(boss) : NULL;
    if (boss < NX_BOSS_COUNT)
        sBossMissing[boss] = m == NULL;
    return m;
}

/* Whether a boss is drawn in 3D; asked by the bridge, which otherwise leaves
 * its sprite. */
bool NxTable_HasBoss(unsigned boss)
{
    return gNxSettings.pokemon3d && boss < NX_BOSS_COUNT && !sBossMissing[boss] && NxBossModel_Exists(boss);
}

/* Told by the bridge in every frame, as soon as the game knows. */
void NxTable_Expect(int species, unsigned boss)
{
    if (!gNxSettings.pokemon3d)
        return;
    if (boss < NX_BOSS_COUNT && !sBossMissing[boss])
        NxModels_ExpectBoss(boss);
    if (species >= 0)
        NxModels_ExpectCatch((unsigned)species);
}

static NxGfxTexture *BossTexture(unsigned boss)
{
    const NxBossModel *m = BossModel(boss);
    if (m != NULL && sBossTexture[boss] == NULL)
    {
        sBossTexture[boss] = ArtTexture(m->width, m->height, m->pixels, true, NXG_SAMPLE_MIPMAPS);
        sBossMissing[boss] = sBossTexture[boss] == NULL;
        NxLog_Write(NX_LOG_VIDEO, "boss model %u: %u vertices, %u poses, %ux%u texture%s", boss, m->vertexCount,
                    m->poseCount, m->width, m->height, sBossMissing[boss] ? ", not loaded" : "");
    }
    return sBossTexture[boss];
}

/* One of a table's, made before it is shown (NxTable_PrepareStep): its model
 * read now (if it is not yet) and its texture made, rather than in the frame
 * that first draws it. */
static void PrepareBoss(int table, unsigned i)
{
    unsigned boss;

    if (!gNxSettings.pokemon3d || table < 0 || table >= 8 || i >= sizeof kNxTableBosses[0])
        return;
    boss = kNxTableBosses[table][i];
    if (boss < NX_BOSS_COUNT && NxBossModel_Exists(boss))
        BossTexture(boss);
}

static void FreeBosses(void)
{
    for (unsigned i = 0; i < NX_TABLE_MAX_BOSSES; i++)
    {
        MeshFree(&sBosses[i].mesh);
        free(sBosses[i].from);
    }
    memset(sBosses, 0, sizeof(sBosses));
    for (unsigned i = 0; i < NX_BOSS_COUNT; i++)
        DeleteTexture(&sBossTexture[i]);
    memset(sBossMissing, 0, sizeof(sBossMissing));
}

static BossStance FrameStance(const NxBossFrame *f, bool mirror)
{
    float way = mirror ? -1 : 1;
    return (BossStance){{way * f->yaw, f->tilt, way * f->roll}, {way * f->slide, f->lift, f->ahead}, f->size, f->flat};
}

/* Faces (texture coordinates) follow the frame at once; the rest is mixed. */
static void PoseBoss(unsigned i, const NxBossModel *m, unsigned pose, float t)
{
    /* The disc in older packs has no intermediate poses. With the tube,
     * follow the four stages of unwinding in either direction, using the
     * same clock as the sprite. A single linear blend folds the tip through
     * the middle of the spiral. */
    const NxBossVertex *key = NULL;
    unsigned src = sBosses[i].previous, dst = sBosses[i].frame;
    /* Both idle frames bob with a closed bill. Keep frame 1's lift and
     * easing, and leave the separate watch, grab and flight poses alone. */
    if (sBosses[i].boss == NX_BOSS_PELIPPER && dst == 1 && m->frames[0].pose < m->poseCount)
        pose = m->frames[0].pose;
    if (sBosses[i].boss == NX_BOSS_KECLEON && m->frameCount >= 71 && t < 1
        && ((src == 24 || src == 28) ? dst == src + 1 : (src == 25 || src == 29) && dst == src - 1))
    {
        int step = src < dst ? 1 : -1;
        int first = (src < 28 ? 63 : 67) + (step < 0 ? 3 : 0);
        int segment = (int)(5 * t);
        unsigned a = segment ? m->frames[first + (segment - 1) * step].pose : 0;
        unsigned b = segment < 4 ? m->frames[first + segment * step].pose : pose;
        if (a < m->poseCount && b < m->poseCount)
        {
            t = 5 * t - segment;
            if (segment)
                key = m->vertices + (size_t)a * m->vertexCount;
            pose = b;
        }
    }
    const NxBossVertex *v = m->vertices + (size_t)pose * m->vertexCount;
    Mesh *mesh = &sBosses[i].mesh;
    const float invUnit = 1.0f / (float)NX_BOSS_UNIT;
    const float inv127 = 1.0f / 127.0f;
    const float inv65535 = 1.0f / 65535.0f;
    float top = -1000.0f;

    if (t >= 1.0f)
    {
        for (unsigned k = 0; k < m->vertexCount; k++)
        {
            Vertex *o = &mesh->vertices[k];
            o->x = v[k].p[0] * invUnit;
            o->y = v[k].p[2] * invUnit;
            o->z = v[k].p[1] * invUnit;
            if (o->z > top)
                top = o->z;
            o->nx = v[k].n[0] * inv127;
            o->ny = v[k].n[2] * inv127;
            o->nz = v[k].n[1] * inv127;
            o->u = v[k].uv[0] * inv65535;
            o->v = v[k].uv[1] * inv65535;
        }
    }
    else if (key != NULL)
    {
        for (unsigned k = 0; k < m->vertexCount; k++)
        {
            Vertex *o = &mesh->vertices[k];
            float a0 = key[k].p[0] * invUnit, a1 = key[k].p[2] * invUnit, a2 = key[k].p[1] * invUnit;
            float a3 = key[k].n[0] * inv127, a4 = key[k].n[2] * inv127, a5 = key[k].n[1] * inv127;
            o->x = a0 + (v[k].p[0] * invUnit - a0) * t;
            o->y = a1 + (v[k].p[2] * invUnit - a1) * t;
            o->z = a2 + (v[k].p[1] * invUnit - a2) * t;
            if (o->z > top)
                top = o->z;
            o->nx = a3 + (v[k].n[0] * inv127 - a3) * t;
            o->ny = a4 + (v[k].n[2] * inv127 - a4) * t;
            o->nz = a5 + (v[k].n[1] * inv127 - a5) * t;
            o->u = v[k].uv[0] * inv65535;
            o->v = v[k].uv[1] * inv65535;
        }
    }
    else
    {
        for (unsigned k = 0; k < m->vertexCount; k++)
        {
            const float *a = sBosses[i].from[k];
            Vertex *o = &mesh->vertices[k];
            /* The model's y is up, the mesh's is down the board. */
            o->x = a[0] + (v[k].p[0] * invUnit - a[0]) * t;
            o->y = a[1] + (v[k].p[2] * invUnit - a[1]) * t;
            o->z = a[2] + (v[k].p[1] * invUnit - a[2]) * t;
            if (o->z > top)
                top = o->z;
            o->nx = a[3] + (v[k].n[0] * inv127 - a[3]) * t;
            o->ny = a[4] + (v[k].n[2] * inv127 - a[4]) * t;
            o->nz = a[5] + (v[k].n[1] * inv127 - a[5]) * t;
            o->u = v[k].uv[0] * inv65535;
            o->v = v[k].uv[1] * inv65535;
        }
    }
    sBosses[i].top = top;
}

static void KeepBossPose(unsigned i)
{
    const Mesh *mesh = &sBosses[i].mesh;
    for (unsigned k = 0; k < mesh->vertexCount; k++)
        memcpy(sBosses[i].from[k], (float[6]){mesh->vertices[k].x, mesh->vertices[k].y, mesh->vertices[k].z,
               mesh->vertices[k].nx, mesh->vertices[k].ny, mesh->vertices[k].nz}, sizeof(sBosses[i].from[k]));
}

static bool StartBoss(unsigned i, const NxBossModel *m, const NxTableBoss *boss)
{
    Mesh *mesh = &sBosses[i].mesh;
    if (mesh->vertexMax < m->vertexCount || mesh->indexMax < m->indexCount)
    {
        MeshFree(mesh);
        free(sBosses[i].from);
        sBosses[i].from = malloc(m->vertexCount * sizeof(*sBosses[i].from));
        if (!MeshAlloc(mesh, m->vertexCount, m->indexCount) || sBosses[i].from == NULL)
        {
            MeshFree(mesh);
            free(sBosses[i].from);
            sBosses[i].from = NULL;
            return false;
        }
    }
    mesh->vertexCount = 0;
    /* Textured actor: warm bounce light, as the wild encounters. */
    Colour(0, 0, 216);
    for (unsigned k = 0; k < m->vertexCount; k++)
        Vert(mesh, 0, 0, 0, 0, 0, 0, 0, 1);
    Colour(255, 255, 255);
    memcpy(mesh->indices, m->indices, m->indexCount * sizeof(*m->indices));
    mesh->indexCount = m->indexCount;
    NxGfx_DestroyBuffer(&mesh->vbo);
    NxGfx_DestroyBuffer(&mesh->ibo);
    mesh->ibo = NxGfx_CreateBuffer(mesh->indices, mesh->indexCount * sizeof(*m->indices));
    mesh->indexData = (NxGfxData){mesh->ibo, 0};
    sBosses[i].used = true;
    sBosses[i].boss = boss->boss;
    sBosses[i].slot = boss->slot;
    return true;
}

static float MixBoss(float a, float b, float t)
{
    return a + (b - a) * t;
}

/* Advances boss i to the game's tick; false: nothing to draw. */
static bool MoveBoss(unsigned i, const NxBossModel *m, const NxTableBoss *boss, unsigned tick)
{
    const NxBossFrame *frame = &m->frames[boss->frame < m->frameCount ? boss->frame : 0];
    bool fresh = !sBosses[i].used || sBosses[i].boss != boss->boss || sBosses[i].slot != boss->slot
                 || tick - sBosses[i].tick > 8;
    unsigned ticks = fresh ? 0 : tick - sBosses[i].tick;
    if (fresh && (frame->pose == NX_BOSS_NO_POSE || !StartBoss(i, m, boss)))
        return sBosses[i].used = false;
    if (frame->pose == NX_BOSS_NO_POSE)
        frame = &m->frames[sBosses[i].frame];
    unsigned index = frame - m->frames;
    BossStance to = FrameStance(frame, boss->mirror);

    bool poseChanged = fresh;
    if (fresh)
    {
        sBosses[i].frame = index;
        sBosses[i].step = sBosses[i].steps = 1;
        sBosses[i].stance = sBosses[i].fromStance = to;
        memset(sBosses[i].jump, 0, sizeof(sBosses[i].jump));
        memset(sBosses[i].from, 0, m->vertexCount * sizeof(*sBosses[i].from));
        memcpy(sBosses[i].tint, boss->tint, sizeof(boss->tint));
        sBosses[i].flash = boss->flash, sBosses[i].wash = boss->wash, sBosses[i].fade = boss->fade;
        sBosses[i].drowned = boss->drowned;
    }
    else if (index != sBosses[i].frame || boss->mirror != sBosses[i].mirror)
    {
        poseChanged = true;
        KeepBossPose(i);
        sBosses[i].fromStance = sBosses[i].stance;
        /* The shortest way round. */
        for (int k = 0; k < 3; k++)
            sBosses[i].fromStance.turn[k] = to.turn[k] + remainderf(sBosses[i].stance.turn[k] - to.turn[k], 2 * (float)M_PI);
        unsigned steps = frame->ease ? frame->ease : boss->ticks < 4 ? 4 : boss->ticks > 16 ? 16 : boss->ticks;
        /* The game moves the sprite's anchor with some of its frames: the
         * change of place is spread over the change of pose too. */
        float jump[3] = {sBosses[i].x - boss->x, sBosses[i].y - boss->y, sBosses[i].z - boss->z};
        float left = 1 - sBosses[i].step / (float)sBosses[i].steps;
        for (int k = 0; k < 3; k++)
        {
            bool far = fabsf(jump[k]) > 6 && fabsf(jump[k]) < 60;
            sBosses[i].jump[k] = sBosses[i].jump[k] * left + (far ? jump[k] : 0);
        }
        sBosses[i].previous = sBosses[i].frame;
        sBosses[i].frame = index;
        sBosses[i].step = 0;
        sBosses[i].steps = steps;
    }
    sBosses[i].x = boss->x, sBosses[i].y = boss->y, sBosses[i].z = boss->z;
    sBosses[i].tick = tick;
    sBosses[i].mirror = boss->mirror;
    if (ticks || fresh)
    {
        bool wasDone = !poseChanged && sBosses[i].step >= sBosses[i].steps;
        Mesh *mesh = &sBosses[i].mesh;
        if (!wasDone)
        {
            sBosses[i].step = sBosses[i].step + ticks < sBosses[i].steps ? sBosses[i].step + ticks : sBosses[i].steps;
            float t = sBosses[i].step / (float)sBosses[i].steps;
            /* Between steady and eased: walks flow, stops are not abrupt. */
            t = .5f * t + .5f * t * t * (3 - 2 * t);
            PoseBoss(i, m, frame->pose, t);
            const BossStance *from = &sBosses[i].fromStance;
            for (int k = 0; k < 3; k++)
            {
                sBosses[i].stance.turn[k] = MixBoss(from->turn[k], to.turn[k], t);
                sBosses[i].stance.place[k] = MixBoss(from->place[k], to.place[k], t);
            }
            sBosses[i].stance.size = MixBoss(from->size, to.size, t);
            sBosses[i].stance.flat = MixBoss(from->flat, to.flat, t);
            mesh->uploadedVertices = mesh->vertexCount;
            mesh->uploadedIndices = mesh->indexCount;
            if (fresh && sBosses[i].step >= sBosses[i].steps)
            {
                NxGfx_DestroyBuffer(&mesh->vbo);
                mesh->vbo = NxGfx_CreateBuffer(mesh->vertices, mesh->vertexCount * sizeof(Vertex));
                mesh->vertexData = (NxGfxData){mesh->vbo, 0};
                mesh->dynamic = false;
            }
            else
            {
                mesh->dynamic = true;
                mesh->uploadedFrame = ~0u; /* upload again before the next draw */
            }
        }
        else if (mesh->dynamic)
        {
            /* Pose held across frames: promote vertices to a static VBO so steady
             * bosses upload 0 bytes per frame. */
            NxGfx_DestroyBuffer(&mesh->vbo);
            mesh->vbo = NxGfx_CreateBuffer(mesh->vertices, mesh->vertexCount * sizeof(Vertex));
            mesh->vertexData = (NxGfxData){mesh->vbo, 0};
            mesh->dynamic = false;
        }
        if (ticks)
        {
            float keep = ticks == 1 ? .55f : powf(.55f, ticks);
            float keepSlow = ticks == 1 ? .8f : powf(.8f, ticks);
            for (int k = 0; k < 3; k++)
                sBosses[i].tint[k] = MixBoss(boss->tint[k], sBosses[i].tint[k], keep);
            sBosses[i].flash = MixBoss(boss->flash, sBosses[i].flash, keep);
            sBosses[i].wash = MixBoss(boss->wash, sBosses[i].wash, keep);
            sBosses[i].fade = MixBoss(boss->fade, sBosses[i].fade, keepSlow);
            sBosses[i].drowned = MixBoss(boss->drowned, sBosses[i].drowned, keepSlow);
        }
    }
    return sBosses[i].fade > .02f;
}

static Mat4 TurnAbout(int axis, float angle)
{
    Mat4 m = Scaling(1, 1, 1);
    int a = (axis + 1) % 3, b = (axis + 2) % 3;
    m.m[4 * a + a] = m.m[4 * b + b] = cosf(angle);
    m.m[4 * a + b] = sinf(angle);
    m.m[4 * b + a] = -m.m[4 * a + b];
    return m;
}

#ifdef SAPPHIRE_MODEL_MACHINE
static float SapphireHeight(float x, float y, unsigned layer);
#endif

/* A hatchling's ground point p, from its place on the GBA's screen: on the
 * nest of Ruby's cave or in Sapphire's machine, where the egg was, down the
 * machine's tube, or into the ball; its size. */
static float PlaceHatchling(const NxTableState *state, const NxTableBoss *boss, float caveFoot, float p[3])
{
    float size = 1;
    if (boss->support == NX_SUPPORT_EGG && sTableModel && sTable == 1)
    {
        // Emerge between the shells, then descend through the same disc.
        // Keep the hops low enough to stay below the backglass.
        p[2] *= p[2] > 0 ? .3f : 1;
        p[1] = INCUBATOR_Y + state->shakeY;
        p[2] += INCUBATOR_TOP;
    }
    else if (boss->support == NX_SUPPORT_EGG && sTableModel && caveFoot >= 0)
    {
        /* Up the cave's picture (PlaceHatchPart), behind the shells' rims. */
        float angle = (90 - DEFAULT_PITCH) * (float)M_PI / 180, c = cosf(angle), s = sinf(angle);
        float up = caveFoot + state->shakeY - p[1], depth = 6;
        p[1] += boss->raised * (caveFoot + state->shakeY - s * up + c * depth - p[1]);
        p[2] += boss->raised * (c * up + s * depth);
    }
#ifdef SAPPHIRE_MODEL_MACHINE
    else if (boss->support == NX_SUPPORT_RAMP && sTableModel && sTable == 1)
    {
        /* Squeezed while in the tube, or the widest show through its walls. */
        float out = fminf(fmaxf((boss->y - 109) / 18, 0), 1);
        size = .58f + .42f * out * out * (3 - 2 * out);
        p[2] += SapphireHeight(p[0], p[1], 2);
    }
#endif
    float t = boss->taken, ball[3], base;
    if (t <= 0)
        return size;
    BallPosition(state, ball, &base); // also when only its open sprite shows
    t = t * t * (3 - 2 * t);
    for (int k = 0; k < 3; k++)
        p[k] += (ball[k] - p[k]) * t;
    return fmaxf(.01f, 1 - t);
}

/* Called once per frame, before the actors' quads. */
static void PlaceBosses(const NxTableState *state, float caveFoot)
{
    bool seen[NX_TABLE_MAX_BOSSES] = {false};

    for (unsigned b = 0; b < state->bossCount; b++)
    {
        const NxTableBoss *boss = &state->bosses[b];
        const NxBossModel *m = BossModel(boss->boss);
        unsigned i = NX_TABLE_MAX_BOSSES;
        if (m == NULL || sMonCount >= MON_LIMIT || BossTexture(boss->boss) == NULL)
            continue;
        for (unsigned k = 0; k < NX_TABLE_MAX_BOSSES && i == NX_TABLE_MAX_BOSSES; k++)
            if (sBosses[k].used && sBosses[k].boss == boss->boss && sBosses[k].slot == boss->slot)
                i = k;
        for (unsigned k = 0; k < NX_TABLE_MAX_BOSSES && i == NX_TABLE_MAX_BOSSES; k++)
            if (!sBosses[k].used)
                i = k;
        if (i == NX_TABLE_MAX_BOSSES)
            continue;
        seen[i] = true;
        if (!MoveBoss(i, m, boss, state->bossTick))
            continue;
        const BossStance *s = &sBosses[i].stance;
        float left = 1 - sBosses[i].step / (float)sBosses[i].steps;
        left = left * left * (3 - 2 * left);
        float x = boss->x + m->anchor[0] + s->place[0] + sBosses[i].jump[0] * left + state->shakeX;
        float y = boss->y + m->anchor[1] + s->place[2] + sBosses[i].jump[1] * left + state->shakeY;
        float z = boss->z + s->place[1] + sBosses[i].jump[2] * left + .5f;
        float size = s->size * boss->size, at[3] = {x, y, z};
        size *= PlaceHatchling(state, boss, caveFoot, at);
        x = at[0], y = at[1], z = at[2];
        /* Mesh axes: x right, y down the board, z up. */
        Mat4 model = Translation(x, y, z), part = Scaling(size, size, size);
        model = Multiply(&model, &part);
        if (boss->yaw)
            part = TurnAbout(2, boss->yaw), model = Multiply(&model, &part);
        if (boss->tumble || s->turn[2])
        {
            part = Translation(0, 0, m->middle), model = Multiply(&model, &part);
            if (boss->tumble)
                part = TurnAbout(0, boss->tumble), model = Multiply(&model, &part);
            if (s->turn[2])
                part = TurnAbout(1, -s->turn[2]), model = Multiply(&model, &part);
            part = Translation(0, 0, -m->middle), model = Multiply(&model, &part);
        }
        if (s->turn[1])
            part = TurnAbout(0, s->turn[1]), model = Multiply(&model, &part);
        float flat = s->flat * boss->flat;
        if (flat != 1.0f)
            part = Scaling(1, 1, flat), model = Multiply(&model, &part);
        if (s->turn[0])
            part = TurnAbout(2, -s->turn[0]), model = Multiply(&model, &part);
        if (boss->support == NX_SUPPORT_BASKET)
        {
            Mat4 rock = BasketRock(state);
            model.m[12] -= state->shakeX;
            model = Multiply(&rock, &model);
            model.m[12] += state->shakeX;
        }
        sMons[sMonCount].model = model;
        sMons[sMonCount].pose = MON_MESH_COUNT + i;
        /* Under the water there is nothing to shade it. */
        sMons[sMonCount].footZ = boss->noShadow || boss->support || boss->taken > 0 || z + sBosses[i].top * size < 2 ? -1000 : boss->ground;
        sMons[sMonCount].fade = sBosses[i].fade;
        sMons[sMonCount].beamTick = 0;
        sMons[sMonCount++].emission = 0;
    }
    for (unsigned i = 0; i < NX_TABLE_MAX_BOSSES; i++)
        if (!seen[i])
            sBosses[i].used = false;
}
