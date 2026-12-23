/* Transient effects in board space. Keep the original groups and their
 * lifetimes. Pool the opaque shapes and the light into two draws. */
static void FxTint(unsigned rgb, float light)
{
    Colour((rgb >> 16) * light, ((rgb >> 8) & 255) * light, (rgb & 255) * light);
}

static void FxPitchCosSin(float *c, float *s)
{
    static float sPitch = -1.0f, sc, ss;
    if (sPitchDegrees != sPitch)
    {
        sPitch = sPitchDegrees;
        sc = cosf(CAMERA_PITCH);
        ss = sinf(CAMERA_PITCH);
    }
    *c = sc, *s = ss;
}

static void FxSpark(float x, float y, float z, float size, unsigned tint)
{
    float c, s;
    FxPitchCosSin(&c, &s);
    EffectStar(&sFxLight, x, y, z, size, c, s, tint, true);
}

/* A fork of lightning. The bends stay put for the duration of a sprite
 * pose. Project its width perpendicular to the bolt in the camera plane. */
static void FxBolt(float x, float y, float z, float dx, float dy, float dz, float size, float seed, unsigned tint)
{
    float c, s;
    FxPitchCosSin(&c, &s);
    float up = dz*s - dy*c;
    float scale = 1 / fmaxf(1, hypotf(dx, up));
    float vx = up*scale, vy = dx*c*scale, vz = -dx*s*scale;
    unsigned start = sFxLight.vertexCount;
    for (int j = 0; j <= 10; j++)
    {
        float t = j / 10.f;
        float bend = j == 0 || j == 10 ? 0 : sinf(j*2.7f + seed)*size*2.4f;
        for (int k = -2; k <= 2; k++)
        {
            float w = bend + k * size * (abs(k) == 2 ? 1.7f : .45f);
            FxTint(k == 0 ? 0xffffff : abs(k) == 1 ? tint : 0, 1);
            Vert(&sFxLight, x + dx*t + vx*w, y + dy*t + vy*w, z + dz*t + vz*w, 0, 0, 0, 0, 1);
        }
        if (j)
            for (int k = 0; k < 4; k++)
                EffectStrip(&sFxLight, start + 5*j - 5 + k, start + 5*j + k);
    }
}

static void PanelLightning(const NxTableActor *a)
{
    // The picture window is 48 by 32, starting at (96,300).
    float x = 120, y = 316;
    int frame = a->tilePose[0];
    float seed = gNxSettings.reduceMotion ? 0 : frame * 1.8f;
    if (a->kind == NX_FX_STRIKE)
    {
        float w = frame < 5 ? 2.2f : (8 - frame)*.45f;
        float reach = fminf(1, (frame + 1) / 2.f);
        FxBolt(136, 263, 65, -16*reach, 53*reach, -63*reach, w, seed, 0x186dff);
        if (!frame)
            return;
        FxBolt(128, 290, 33, -22, 8, -23, w*.53f, seed + 2, 0x496bff);
        FxBolt(124, 301, 19, 16, 11, -16, w*.42f, seed + 4, 0x18bfff);
        FxSpark(x, y, 4, 5*w, 0x419eff);
    }
    for (int i = 0; i < 4; i++)
    {
        float angle = seed*.25f + i*1.5708f;
        FxBolt(x, y, 3, 21*cosf(angle), 14*sinf(angle), 2 + i, .88f, seed + i, 0x376bff);
        FxSpark(x + 21*cosf(angle), y + 14*sinf(angle), 5 + i, 2.5f, 0x41dcff);
    }
}

static void PanelFlash(const NxTableActor *a)
{
    float t = a->tilePose[0] / 15.f;
    for (int i = 0; i < 6; i++)
    {
        float x = 104 + 16*(i%3), y = 308 + 16*(i/3);
        float z = 1 + t*(i%3 == 1 ? 6 : 3);
        float r = 7.9f - t;
        float face[4][3] = {{x-r,y-r,z}, {x+r,y-r,z}, {x+r,y+r,z}, {x-r,y+r,z}};
        FxTint(0xaccfff, .35f + .65f*t);
        Quad(&sFxLight, face, 0, 0, 1);
        FxSpark(x, y, z + 1, 2 + 8*t, 0x60ceff);
    }
}

static void PanelShard(const NxTableState *state, const NxTableActor *a)
{
    const NxTableSprite *part = &state->sprites[a->first];
    int w, h;
    SpriteBox(part, &w, &h);
    float t = a->tilePose[0] / 48.f;
    float x = a->x + part->x + w*.5f, y = a->y + part->y + h*.5f;
    float z = 8 + 24*sinf(t*3.14159f);
    float r = fminf(w, 16)*.47f*(1 - t*t);
    float angle = a->tilePose[1]*2.4f + (gNxSettings.reduceMotion ? 0 : t*8);
    float c = cosf(angle), s = sinf(angle);
    float pitch = 1.4f*angle, cp = cosf(pitch), sp = sinf(pitch);
    float v[8][3];
    for (int i = 0; i < 8; i++)
    {
        float u = (i%4 == 1 || i%4 == 2) ? r : -r;
        float b = (i&2) ? r : -r, d = (i&4) ? .18f*r : -.18f*r;
        float f = b*cp - d*sp;
        v[i][0] = x + u*c - f*s;
        v[i][1] = y + u*s + f*c;
        v[i][2] = z + b*sp + d*cp;
    }
    FxTint(0x88baff, 1);
    Quad(&sFxSolid, v, 0, 0, 1);
    FxTint(0xfffaff, .85f + .15f*cp);
    Quad(&sFxSolid, v + 4, 0, 0, 1);
    for (int i = 0; i < 4; i++)
    {
        int j = (i + 1)%4;
        FxTint(0x579aff, .72f + .24f*sinf(i + angle));
        unsigned base = sFxSolid.vertexCount;
        for (int k = 0; k < 4; k++)
        {
            float *p = v[(k == 1 || k == 2 ? j : i) + (k >= 2 ? 4 : 0)];
            Vert(&sFxSolid, p[0], p[1], p[2], 0, 0, 0, 0, 1);
        }
        Tri(&sFxSolid, base, base+1, base+2);
        Tri(&sFxSolid, base, base+2, base+3);
    }
    FxSpark(v[4][0], v[4][1], v[4][2], .67f*r, 0x58caff);
}

// Five latitude bands with a shaded base and a sunlit cap.
static void FxPuff(float x, float y, float z, float r, float height, unsigned tint)
{
    static float sLatCos[6], sLatSin[6], sLonCos[8], sLonSin[8];
    static bool sPuffReady;
    if (!sPuffReady)
    {
        for (int i = 0; i <= 5; i++)
            sLatCos[i] = cosf((i - 2.5f) * .628319f), sLatSin[i] = sinf((i - 2.5f) * .628319f);
        for (int j = 0; j < 8; j++)
            sLonCos[j] = cosf(j * .785398f), sLonSin[j] = sinf(j * .785398f);
        sPuffReady = true;
    }
    unsigned base = sFxSolid.vertexCount;
    for (int i = 0; i <= 5; i++)
    {
        float cl = sLatCos[i], sl = sLatSin[i];
        float zi = z + height * sl;
        for (int j = 0; j < 8; j++)
        {
            float u = cl * sLonCos[j], v = cl * sLonSin[j];
            FxTint(tint, .85f + .12f * sl - .07f * u - .04f * v);
            Vert(&sFxSolid, x + r * u, y + r * v, zi, 0, 0, 0, 0, 1);
            if (i)
            {
                unsigned k = base + (i - 1) * 8;
                unsigned p = k + j, q = k + ((j + 1) & 7);
                Tri(&sFxSolid, p, q, p + 8);
                Tri(&sFxSolid, q, q + 8, p + 8);
            }
        }
    }
}

static void RevealSmoke(const NxTableActor *a)
{
    static const int start[] = {0, 6, 10, 15, 20, 26, 33};
    if (a->tilePose[0] >= 7)
        return;
    float t = (start[a->tilePose[0]] + a->tilePose[1]) / 40.f;
    float radius = 11*fminf(.45f + 3*t, 1)*fminf(1, (1-t)*1.6f);
    for (int i = 0; i < 10; i++)
    {
        float theta = i*.628319f + .2f;
        float spread = 5 + 34*t;
        float x = 120 + spread*cosf(theta);
        float y = 316 + spread*.7f*sinf(theta);
        float z = 10 + 16*t + 3*sinf(i*4.3f);
        float r = radius*(.85f + .15f*cosf(i*2.7f));
        FxPuff(x, y, z, r, r, 0xf6f7ff);
        FxPuff(x + r*.68f, y, z + r*.54f, r*.64f, r*.64f, 0xfffaff);
        FxSpark(x + r*cosf(theta), y, z + r + 5*t, r*.5f, 0x7ceeff);
    }
}

static void ChargeAura(float x, float y, float z, float size, unsigned frame)
{
    float seed = gNxSettings.reduceMotion ? 0 : frame*.8f;
    for (int i = 0; i < 6; i++)
    {
        float theta = i*1.047198f + seed;
        float next = theta + 1.047198f;
        float u = 12*size*cosf(theta), v = 12*size*sinf(theta);
        float h = size*(12 + 6*sinf(2*theta));
        FxBolt(x + u, y + v, z + h, 12*size*cosf(next) - u, 12*size*sinf(next) - v,
               size*(12 + 6*sinf(2*next)) - h, .8f*size, seed + i, 0xffbc17);
        FxSpark(x + u, y + v, z + h, 3*size, 0xffcb43);
    }
    Colour(255, 255, 255);
}

static void KickbackBolt(const NxTableActor *a)
{
    float x = a->x + 16, y = a->y + 10;
    float seed = gNxSettings.reduceMotion ? 0 : a->tilePose[0]*2.2f;
    for (int i = -1; i <= 1; i++)
    {
        float w = i ? .9f : 1.65f;
        FxBolt(x + i*6, y, 14, -i*3, -54, 17, w, seed + i*2, 0xffae0b);
        for (int j = 0; j < 3; j++)
        {
            float t = fmodf(j*.33f + seed*.074f + i*.12f + 1, 1);
            FxSpark(x + i*10*cosf(t*6), y - t*54, 16 + t*17, 3.5f, 0xffc124);
        }
    }
    FxSpark(x, y - 54, 31, 7, 0xffd958);
}

static void GuardianSparks(const NxTableActor *a)
{
    if (a->tilePose[1] >= 14)
        return;
    bool plus = a->tilePose[0];
    float x = plus ? 51 : 84, y = plus ? 198 : 183;
    unsigned tint = plus ? 0xff4420 : 0x228aff;
    float t = a->tilePose[1] / 14.f;
    float seed = gNxSettings.reduceMotion ? 0 : floorf(t*7)*2;
    for (int i = -1; i <= 1; i += 2)
    {
        float dx = i*(6 + 4*t);
        FxBolt(x + 4*i, y, 32, dx, -4, 9, .88f, seed + i, tint);
        FxSpark(x + 4*i + dx, y - 4, 41, 4*(1-t), tint);
    }
}

static void ShopBarrier(const NxTableActor *a)
{
    float seed = gNxSettings.reduceMotion ? 0 : a->tilePose[1]*2;
    for (int i = 0; i < 2; i++)
    {
        if (!(a->tilePose[0] & (1 << i)))
            continue;
        float z = i ? 14 : 10;
        unsigned tint = i ? 0x287eff : 0xff5322;
        FxBolt(58, 197, z, 24, -12, 2, 1, seed + i*2, tint);
        FxSpark(58, 197, z, 3.4f, tint);
        FxSpark(82, 185, z + 2, 3.4f, tint);
    }
}

// The wall of the flame leans and narrows around its hot core.
static void Flame(float x, float y, float z, float r, float h, float dx, float dy, float phase)
{
    static const unsigned heat[] = {0xda2412, 0xff7c08, 0xffde39, 0xff9a0a, 0xff3610};
    static const float width[] = {.66f, 1, .82f, .59f, 0};
    unsigned base = sFxSolid.vertexCount;
    for (int i = 0; i < 5; i++)
    {
        float t = i*.25f;
        for (int j = 0; j < 10; j++)
        {
            float angle = j*.628319f;
            float radius = r*width[i]*(1 + .14f*sinf(3*angle + phase + i));
            float rise = t + (i == 3 && (j&1) ? .18f : 0);
            FxTint(heat[i], .9f + .1f*cosf(angle*3 + phase));
            Vert(&sFxSolid, x + dx*t + radius*cosf(angle) + r*.23f*t*sinf(phase + 5*t),
                 y + dy*t + radius*sinf(angle), z + h*rise, 0, 0, 0, 0, 1);
            if (i)
            {
                unsigned p = base + (i-1)*10 + j, q = j == 9 ? p-9 : p+1;
                Tri(&sFxSolid, p, q, p+10);
                Tri(&sFxSolid, q, q+10, p+10);
            }
        }
    }
    for (int j = 0; j < 9; j++)
    {
        float t = fmodf(j*.37f + phase*.159155f, 1);
        float angle = j*2.4f + phase;
        FxSpark(x + t*dx + r*1.14f*cosf(angle), y + t*dy + r*1.14f*sinf(angle),
                z + t*h*1.14f, r*.38f*(1-t*.7f), 0xff6505);
    }
}

// Each cross section follows the same rising wave with a delay. A second
// wave pinches the edges so small tongues separate from the main column.
static void FireTongue(float x, float y, float z, float r, float h, float drift, float time, bool core)
{
    static float sCoreCos[14], sCoreSin[14], sSideCos[8], sSideSin[8];
    static bool sTongueReady;
    if (!sTongueReady)
    {
        for (int j = 0; j < 14; j++)
            sCoreCos[j] = cosf(j * 6.283185f / 14), sCoreSin[j] = sinf(j * 6.283185f / 14);
        for (int j = 0; j < 8; j++)
            sSideCos[j] = cosf(j * 6.283185f / 8), sSideSin[j] = sinf(j * 6.283185f / 8);
        sTongueReady = true;
    }
    const float *cs = core ? sCoreCos : sSideCos, *sn = core ? sCoreSin : sSideSin;
    int sides = core ? 14 : 8, slices = core ? 17 : 10;
    unsigned base = sFxSolid.vertexCount;
    for (int i = 0; i <= slices; i++)
    {
        float t = (float)i/slices;
        float wave = 10*t - time;
        float bend = sinf(wave) + .23f*sinf(wave*2 - 1);
        float centre = x + drift*t + r*t*(core ? .47f : .89f)*bend;
        float width = sqrtf(1-t)*(.93f + .2f*sinf(wave*1.5f));
        width *= 1 + .26f*sinf(3.14159f*t) - .56f*t*t;
        float hotBase = -.53f*t*t + .08f*sinf(2*wave);
        for (int j = 0; j < sides; j++)
        {
            float angle = j*6.283185f/sides;
            float u = cs[j], v = sn[j];
            float ripple = sinf(3*angle + wave) + .48f*cosf(5*angle - wave*1.5f);
            float radius = r*width*(1 + .16f*ripple);
            float hot = v + .15f*ripple + hotBase;
            if (core)
                FxTint(hot > .72f ? 0xfffc9a : hot > .48f ? 0xffde22 : hot > .2f ? 0xff7b02 : 0xf61c01, 1);
            else
                FxTint(hot > .64f ? 0xffd214 : hot > .24f ? 0xff6600 : 0xf52200, 1);
            Vert(&sFxSolid, centre + radius*u, y + radius*v, z + h*t, 0, 0, 0, 0, 1);
            if (i)
            {
                unsigned p = base + (i-1)*sides + j, q = j == sides-1 ? p-j : p+1;
                Tri(&sFxSolid, p, q, p+sides);
                Tri(&sFxSolid, q, q+sides, p+sides);
            }
        }
    }
}

static void FirePillar(const NxTableActor *a)
{
    int pose = a->tilePose[0];
    float scale = pose < 8 ? (pose + 1)/8.f : pose < 24 ? 1 - .2f*((pose-8)/4)
                  : fmaxf(0, (27-pose)*.12f);
    float x = a->x + 16, y = a->y + 56;
    float phase = (gNxSettings.reduceMotion ? 0 : a->tilePose[2]*.20944f) + x*.78f;
    float height = (62 + 5*sinf(phase))*scale;
    float r = 8 + scale*3.5f;
    FireTongue(x, y, 1, r, height, 0, phase, true);
    for (int i = 0; i < 4; i++)
    {
        float dir = i&1 ? 1 : -1;
        float wave = phase + 1.7f*i + .36f*sinf(phase*.5f);
        float h = height*(.48f + .21f*sinf(wave) + (i < 2 ? .16f : 0));
        FireTongue(x + dir*r*.67f, y + (i < 2 ? -2 : 5), 1, r*.46f, h, dir*2.4f, wave, false);
    }

    // A soft glow at the base, and embers that rise, drift and burn out.
    unsigned base = sFxLight.vertexCount;
    for (int i = 0; i <= 24; i++)
    {
        float theta = i*.261799f;
        for (int j = 0; j < 3; j++)
        {
            float d = r*(.65f + .65f*j);
            FxTint(j == 2 ? 0 : j ? 0xb52a00 : 0xffb016, .72f);
            Vert(&sFxLight, x + d*cosf(theta), y + d*sinf(theta), 2, 0, 0, 0, 0, 1);
        }
        if (i)
            for (int k = 0; k < 2; k++)
                EffectStrip(&sFxLight, base + i*3 - 3 + k, base + i*3 + k);
    }
    for (int j = 0; j < 16; j++)
    {
        float t = fmodf(j*.618f + phase*.07957747f, 1);
        float angle = j*2.4f + .6f*sinf(phase + j);
        float u = x + (r+3)*cosf(angle), v = y + (r+2)*sinf(angle);
        float z = 2 + height*t*1.15f;
        float size = (1-t)*1.6f + .4f;
        float lean = .7f*cosf(angle);
        float p[4][3] = {{u,v,z-size}, {u-size*.6f,v,z}, {u+lean,v,z+size*2}, {u+size*.6f,v,z}};
        FxTint(t < .65f ? 0xffbb0c : 0xff3800, 1);
        Quad(&sFxSolid, p, 0, 0, 1);
        FxSpark(u, v, z, size*1.8f, 0xff6505);
    }
    if (a->tilePose[1])
        FxSpark(x, y + r, height*.42f, 18, 0xffffb1);
}

static void Fireball(const NxTableActor *a)
{
    float life = fminf(1, a->tilePose[0]*.1f);
    float x = a->x + 12, y = a->y + 22;
    float phase = gNxSettings.reduceMotion ? 0 : a->tilePose[2]*.314159f;
    float dx = a->tilePose[1] == 0 ? 0 : a->tilePose[1] == 1 ? 10 : -10;
    if (a->tilePose[0] < 10)
    {
        // The last two poses move the sprite origin to fit the blast.
        bool caught = a->tilePose[1] == 3;
        x += caught ? -4 : dx*1.2f;
        y -= caught ? 14 : 24;
        float spread = 8 + 14*(1-life);
        for (int i = 0; i < 16; i++)
        {
            float angle = i*.392699f;
            float px = x + spread*cosf(angle), py = y + spread*sinf(angle);
            float h = 6 + (1-life)*(8 + 6*sinf(5*angle));
            FxPuff(px, py, h, 3*life, 5*life, 0xff7623);
            FxSpark(px, py, h + 4*life, 6*life, 0xffab0a);
        }
        return;
    }
    float z = 10 + fmaxf(0, a->tilePose[0] - 25.f)*1.6f;
    FxPuff(x, y, z, 10*life, 10*life, 0xff6706);
    Flame(x, y, z, 9*life, 13*life, dx*life, -23*life, phase);
    FxPuff(x, y + 4*life, z + 4*life, 7*life, 7*life, 0xffec50);
    FxSpark(x, y + 8*life, z + 9*life, 9*life, 0xffb028);
}

static void Ignition(const NxTableActor *a)
{
    float x = a->x + (a->tilePose[1] == 0 ? 20 : a->tilePose[1] == 1 ? 6 : 34);
    float t = 1 - a->tilePose[0]/8.f;
    float y = a->y + 42;
    for (int j = 0; j < 12; j++)
    {
        float angle = j*.523599f, r = 6 + 17*t;
        FxSpark(x + r*cosf(angle), y + 10*t, 26 + r*sinf(angle), 6*(1-t), 0xff7214);
    }
    FxSpark(x, y, 26, 22*(1-t), 0xff9030);
}

// Use the game's hit radius until the wave becomes purely visual.
static void Shockwave(const NxTableActor *a, float x, float y, unsigned tint)
{
    float t = a->tilePose[0];
    float r = sqrtf(a->tilePose[1] + 256*a->tilePose[2]) + fmaxf(0, t-30)*3;
    float light = fminf(1, (36-t)/6);
    unsigned base = sFxLight.vertexCount;
    for (int j = 0; j <= 64; j++)
    {
        float angle = j*.09817477f;
        float u = cosf(angle), v = sinf(angle);
        for (int k = 0; k < 5; k++)
        {
            float radius = fmaxf(0, r + (k-2)*3);
            float h = k == 2 ? 5 + 2*sinf(17*angle + t*.25f) : 1;
            FxTint(k == 2 ? 0xfffce1 : k == 0 || k == 4 ? 0 : tint, light);
            Vert(&sFxLight, x + radius*u, y + radius*v, h, 0, 0, 0, 0, 1);
        }
        if (j)
            for (int k = 0; k < 4; k++)
                EffectStrip(&sFxLight, base + 5*j - 5 + k, base + 5*j + k);
    }
    for (int j = 0; j < 24; j++)
    {
        float angle = j*.261799f;
        FxSpark(x + r*cosf(angle), y + r*sinf(angle), 7 + 4*sinf(j*3 + t*.3f), light*3, tint);
    }
}

static void FireTrap(const NxTableActor *a)
{
    float phase = gNxSettings.reduceMotion ? 0 : a->tilePose[0]*.20944f;
    float scale = a->tilePose[1]/6.f;
    for (int i = 0; i < 6; i++)
    {
        float angle = phase + i*1.047198f;
        float u = cosf(angle), v = sinf(angle);
        Flame(a->x + 8 + 9*u, a->y + 8 + 9*v, 2, 4*scale,
              (13 + 4*sinf(angle*3))*scale, -7*v, 7*u, phase+i);
    }
}

// Three curling ridges over a shallow blue basin. Keep the centre at the
// exact point used to draw a trapped ball into its orbit.
static void Whirlpool(const NxTableActor *a)
{
    float x = a->x + 16, y = a->y + 16;
    float phase = a->tilePose[0]*.10472f*(gNxSettings.reduceMotion ? 1 : 2);
    float scale = a->tilePose[1]/100.f;
    FxPuff(x, y, .5f, 16*scale, .5f, 0x073480);
    for (int j = 0; j < 3; j++)
    {
        unsigned base = sFxLight.vertexCount;
        for (int k = 0; k <= 32; k++)
        {
            float t = k/32.f, angle = phase + 2.094395f*j + 6*t;
            float u = cosf(angle), v = sinf(angle);
            float r = (2 + 17*t)*scale;
            float h = scale*(1 + 4*t + sinf(3*angle));
            for (int side = -1; side <= 1; side++)
            {
                FxTint(side ? 0x005cab : 0x87faff, (1 - t*t*t)*scale);
                float radius = r + side*scale*(1 + 2*t);
                Vert(&sFxLight, x + u*radius, y + v*radius, 1 + (side ? .4f : 1)*h, 0, 0, 0, 0, 1);
            }
            if (k)
            {
                EffectStrip(&sFxLight, base + k*3 - 3, base + k*3);
                EffectStrip(&sFxLight, base + k*3 - 2, base + k*3 + 1);
            }
        }
        for (int k = 0; k < 4; k++)
        {
            float angle = phase + j*2.094395f + k*.15f;
            float r = scale*(19 - k);
            FxPuff(x + r*cosf(angle), y + r*sinf(angle), 3 + scale*k, scale*(1.4f - k*.2f),
                   1.4f*scale, 0xadffff);
        }
    }
}

static void Surfacing(const NxTableActor *a)
{
    float x = a->x + 12, y = a->y + 8;
    int tick = a->tilePose[0];
    // Six splash poses, six blank poses and a dark swell just before breach.
    if (tick >= 73)
    {
        float r = 9 + (tick - 73)*.7f;
        FxPuff(x, y, .8f, r, 1, 0x103793);
        for (int i = 0; i < 10; i++)
            FxSpark(x + r*cosf(i*.628319f), y + r*sinf(i*.628319f), 2, 1.7f, 0x50caff);
    }
    else if (tick <= 36)
        for (int i = 0; i < 8; i++)
        {
            float t = (tick - i*3)/15.f;
            if (t <= 0 || t >= 1)
                continue;
            float dx = cosf(i*2.4f), dy = sinf(i*2.4f);
            float h = 2 + 33*t*(1-t);
            FxPuff(x + dx*10, y + dy*7, h, 2, 2.6f, 0x69caff);
            FxSpark(x + dx*10 - .6f, y + dy*7, h + 2, 2, 0xbfefff);
        }
}

static void BreachFoam(const NxTableActor *a)
{
    float t = a->tilePose[0]/88.f, x = a->x + 48;
    float y = a->y + 28 + 39*t;
    float lift = sinf(t*3.141593f);
    float r = 11 + 29*lift;
    unsigned base = sFxLight.vertexCount;
    for (int j = 0; j <= 48; j++)
    {
        float theta = j*.1308997f, u = cosf(theta), v = sinf(theta);
        float h = lift*(7 + 4*cosf(13*theta) + 2*sinf(9*theta + t*8));
        for (int k = 0; k < 3; k++)
        {
            float radius = r + (k-1)*6;
            FxTint(k == 1 ? 0xafffff : 0x003784, lift);
            Vert(&sFxLight, x + radius*u, y + radius*v*.68f, k == 1 ? 2 + h : 1, 0, 0, 0, 0, 1);
        }
        if (j)
            for (int k = 0; k < 2; k++)
                EffectStrip(&sFxLight, base + j*3 - 3 + k, base + j*3 + k);
    }
    for (int i = 0; i < 36; i++)
    {
        float theta = i*2.4f, wave = fmodf(t*2 + .37f*i, 1);
        float dx = cosf(theta), dy = sinf(theta)*.68f;
        float reach = r + 16*wave;
        float h = 2 + wave*(1-wave)*lift*(62 + 33*sinf(i));
        float size = lift*(2.5f - wave);
        FxPuff(x + reach*dx, y + reach*dy, h, size, size*1.6f, 0x92eaff);
        FxSpark(x + reach*dx, y + reach*dy, h + size, size*1.7f, 0x9feeff);
    }
}

// Wind ribbons widen as they rise from the collision centre.
static void Tornado(const NxTableActor *a, bool lift)
{
    float x = a->x + 16, y = a->y + 32;
    float scale = a->tilePose[1]*.01f;
    float phase = a->tilePose[0]*.10472f*(gNxSettings.reduceMotion ? 1 : 3);
    float height = lift ? 42 + (1-scale)*64 : 44*scale;
    for (int j = 0; j < 3; j++)
    {
        unsigned base = sFxLight.vertexCount;
        for (int k = 0; k <= 64; k++)
        {
            float t = k/64.f;
            float theta = j*2.094395f + 13*t - phase;
            float radius = scale*(6 + 10*t + 1.5f*sinf(theta*3 + phase));
            float u = x + radius*cosf(theta) + t*4*sinf(phase + t*4);
            float v = y + radius*sinf(theta);
            for (int side = -1; side <= 1; side++)
            {
                float light = side ? .06f : .45f + .3f*sinf(theta);
                FxTint(0xacfaff, light*scale);
                Vert(&sFxLight, u, v, 2 + height*t + side*3*scale, 0, 0, 0, 0, 1);
            }
            if (k)
                for (int side = 0; side < 2; side++)
                    EffectStrip(&sFxLight, base + k*3 - 3 + side, base + k*3 + side);
        }
    }
    for (int j = 0; j < 14; j++)
    {
        float t = fmodf(j*.618f + phase*.159155f, 1);
        float angle = j*2.4f + phase;
        float r = scale*(9 + 12*t);
        FxSpark(x + r*cosf(angle), y + r*sinf(angle), 2 + height*t, scale*2.4f, 0x96edff);
    }
}


static void StormCharge(const NxTableActor *a)
{
    if (!a->tilePose[0])
        return;
    float h = 60 - a->tilePose[1], r = 34 - h*.22f;
    for (int j = 0; j < 8; j++)
    {
        float theta = j*.785398f, next = theta + .785398f;
        float dx = r*cosf(theta), dy = r*sinf(theta);
        FxBolt(a->x + 32 + dx, a->y + 44 + dy, 4 + h, r*cosf(next)-dx, r*sinf(next)-dy,
               0, .85f, j + h*.3f, 0xffc80a);
    }
}

static void StormWarning(const NxTableActor *a)
{
    if (!a->tilePose[0])
        return;
    float x = a->x + a->tilePose[1] - 9, y = a->y + 76;
    float phase = gNxSettings.reduceMotion ? 0 : a->tilePose[2];
    FxBolt(x, y, 2, 1, -30, 123, 1.4f, phase, 0xffce04);
    FxSpark(x, y, 3, 8, 0xffb808);
}

static void StormStrike(const NxTableActor *a)
{
    int tick = a->tilePose[0];
    if (!tick || tick > 8)
        return;
    float x = a->x + 13, y = a->tilePose[1] + 256*a->tilePose[2];
    float seed = gNxSettings.reduceMotion ? 0 : tick*2;
    float reach = fminf(1, tick/3.f);
    float w = tick < 3 ? 1.5f : tick <= 4 ? 3.6f : 2;
    FxBolt(x, y - 38, 158, 0, 38*reach, -156*reach, w, seed, 0xffb600);
    if (tick >= 3)
    {
        FxSpark(x, y, 4, 17, 0xffc813);
        for (int i = 0; i < 7; i++)
        {
            float angle = i*.897598f, r = tick*2.6f;
            float dx = r*cosf(angle), dy = r*sinf(angle);
            FxBolt(x, y, 3, dx, dy, 3, .85f, seed+i, 0xff9a0a);
            FxSpark(x+dx, y+dy, 7, 3, 0xffe512);
        }
    }
}

static void ShockTrap(const NxTableActor *a)
{
    float seed = gNxSettings.reduceMotion ? 0 : a->tilePose[0]*.1904f;
    float radius = 9 + a->tilePose[1];
    for (int j = 0; j < 5; j++)
    {
        float angle = seed + j*1.256637f;
        float dx = radius*cosf(angle), dy = radius*sinf(angle);
        FxBolt(a->x + 8 + dx, a->y + 8 + dy, 3, -dx, -dy, 16, 1, angle, 0xffc521);
        FxSpark(a->x + 8 + dx, a->y + 8 + dy, 4, 3, 0xffaf12);
    }
}

static void FlybyWind(const NxTableState *state, const NxTableActor *a)
{
    float direction = a->tilePose[0] ? -1 : 1;
    for (int i = 0; i < a->count; i++)
    {
        const NxTableSprite *s = &state->sprites[a->first + i];
        int w, h;
        SpriteBox(s, &w, &h);
        float x = a->x + s->x + w*.5f, y = a->y + s->y + h*.5f;
        float z = 14 + (i%4)*4;
        unsigned base = sFxLight.vertexCount;
        for (int j = 0; j <= 6; j++)
        {
            float t = j/6.f;
            float width = sinf(t*3.141593f)*fminf(3, h*.18f);
            for (int k = -1; k <= 1; k++)
            {
                FxTint(k ? 0x10385d : 0xbfeeff, t);
                Vert(&sFxLight, x + direction*(t-.5f)*(w+20), y + width*k, z + width*(1-k),
                     0, 0, 0, 0, 1);
            }
            if (j)
                for (int k = 0; k < 2; k++)
                    EffectStrip(&sFxLight, base + j*3 - 3 + k, base + j*3 + k);
        }
    }
}

static void BallUpgrade(const NxTableState *state, const NxTableActor *a)
{
    float p[3], base;
    int tick = a->tilePose[0];
    if (tick >= 59 || tick < 14 || !BallPosition(state, p, &base))
        return;
    float x = p[0] - state->shakeX, y = p[1] - state->shakeY;
    float t = (59 - tick)/45.f;
    float phase = gNxSettings.reduceMotion ? 0 : t*6.283185f;
    float r = 9 + fabsf(t - .67f)*15;
    for (int j = 0; j < 12; j++)
    {
        float angle = j*.523599f + phase;
        float z = p[2] + 6*sinf(angle*2 + phase) + 7*t;
        FxSpark(x + r*cosf(angle), y + r*sinf(angle), z,
                5*sinf(t*3.141593f), j&1 ? 0xffc12e : 0x54eaff);
    }
    FxSpark(x, y, p[2]+10, 17*fmaxf(0, 1 - abs(28-tick)*.18f), 0xffd847);
}

static void Punch(const NxTableActor *a)
{
    float t = 1 - a->tilePose[0]/6.f;
    float x = a->x + 5, y = a->y + 6;
    FxSpark(x, y, 15, 23*(1-t), 0xffab10);
    for (int i = 0; i < 10; i++)
    {
        float angle = i*.628319f, dx = cosf(angle), dy = sinf(angle);
        float r = 6 + (i&1 ? 20 : 13)*t;
        float h = 12 + t*8*cosf(angle*3);
        float w = 3*(1-t);
        float p[4][3] = {{x+r*dx,y+r*dy,h}, {x+r*.7f*dx-dy*w,y+r*.7f*dy+dx*w,h},
                         {x+r*.4f*dx,y+r*.4f*dy,h-2}, {x+r*.7f*dx+dy*w,y+r*.7f*dy-dx*w,h}};
        FxTint(i&1 ? 0xff5504 : 0xffdf24, 1);
        Quad(&sFxSolid, p, 0, 0, 1);
        FxSpark(x+r*dx, y+r*dy, h, w*1.6f, 0xffab19);
    }
}

static void HatchSpark(const NxTableActor *a)
{
    float t = (a->tilePose[0]+1)/7.f;
    // sapphire.incubator has eight lamps on the lid, plus inlet and exit.
    int lamp = a->tilePose[1];
    float theta = (1-lamp)*.785398f;
    float x = lamp == 0 ? 241 : lamp == 12 ? 170 : 209 + 37*cosf(theta);
    float y = lamp == 0 ? 127 : lamp == 12 ? 59 : INCUBATOR_Y + 37*sinf(theta);
    float z = lamp == 0 ? 60 : lamp == 12 ? 79 : INCUBATOR_TOP + 1;
    FxSpark(x, y, z, 10*sinf(t*3.141593f), 0xffcf2b);
    for (int j = 0; j < 5; j++)
    {
        float theta = j*1.256637f;
        FxSpark(x + t*10*cosf(theta), y + t*10*sinf(theta), z + 10*t, 4*(1-t), 0x76ffff);
    }
}

static void DashDust(const NxTableState *state, const NxTableActor *a)
{
    // One large piece and an optional narrow extension per shadow.
    for (int i = 0; i < a->count; i++)
    {
        const NxTableSprite *part = &state->sprites[a->first + i];
        int w, h;
        SpriteBox(part, &w, &h);
        if (w == 16 && h == 16)
            FxPuff(a->x + part->x + 8, a->y + part->y + 8, 6, 5, 4, 0xd4b2ff);
        if (w != 32)
            continue;
        float x = a->x + part->x + 16, y = a->y + part->y + 22;
        float age = fminf(1, .12f*a->tilePose[0] + i*.04f);
        for (int j = 0; j < 5; j++)
        {
            float u = x + j*4 - 7, v = y + 3*sinf(j*3.8f);
            float r = (7 + 2*cosf(j*4))*(1 - age*.66f);
            float z = 7 + 7*age + 4*cosf(j*2.7f);
            FxPuff(u, v, z, r, r*.84f, j&1 ? 0x9762da : 0xc98fff);
            FxSpark(u, v, z + r, 2, 0xd683ff);
        }
    }
}

static void WishStars(const NxTableState *state, const NxTableActor *a)
{
    for (int j = 0; j < a->count; j++)
    {
        const NxTableSprite *s = &state->sprites[a->first+j];
        // Repeated entries share a position until the next star appears.
        if (j && s->x == s[-1].x && s->y == s[-1].y)
            continue;
        float x = a->x + s->x + 4, y = a->y + (uint8_t)s->y + 4;
        float angle = gNxSettings.reduceMotion ? 0 : a->tilePose[0]*.10472f;
        int pose = (s->attr2 & 1023) - 0x291;
        if (pose < 0 || pose > 3)
            continue;
        float size = 1.8f + pose*.62f;
        float z = 14 + 4*sinf(angle+j);
        unsigned base = sFxSolid.vertexCount;
        FxTint(0xfffbc3, 1);
        Vert(&sFxSolid, x, y+1, z+1, 0, 0, 0, 0, 1);
        for (int i = 0; i < 10; i++)
        {
            float theta = angle + i*.628319f, r = i&1 ? size*.46f : size;
            FxTint(i&1 ? 0xff9218 : 0xffe834, 1);
            Vert(&sFxSolid, x + r*cosf(theta), y + r*sinf(theta)*.74f, z - r*sinf(theta)*.67f,
                 0, 0, 0, 0, 1);
            Tri(&sFxSolid, base, base+1+i, base+1+(i+1)%10);
        }
        FxSpark(x, y+2, z+2, size*1.08f, 0xffbc28);
    }
}

/* The gold stars the sprite's frames have about the item: three, each with its
 * own frames, and the ring of light that closes in as the item appears. */
static void PickupLights(const NxTableState *state, const NxTableActor *a)
{
    static const struct { signed char x, y; unsigned char first, last; } glint[] = {{7, 8, 0, 3}, {-9, 1, 2, 5}, {9, -4, 7, 10}};
    bool spawn = a->tilePose[1];
    float x, y, ground, c, s, z = PickupPlace(state, a, &x, &y, &ground);
    FxPitchCosSin(&c, &s);
    if (!spawn && !gNxSettings.reduceMotion)
        for (int j = 0; j < 3; j++)
        {
            float first = 3 * glint[j].first, length = 3 * (glint[j].last + 1) - first;
            float t = (a->tilePose[2] - first) / length;
            if (t < 0 || t >= 1)
                continue;
            float up = glint[j].y, near = 5;
            FxSpark(x + glint[j].x, y - c * up + s * near, z + s * up + c * near, 6.5f * sinf(t * (float)M_PI), 0xffb020);
        }
    if (spawn)
        for (int j = 0; j < 8; j++)
        {
            float t = fminf(1, (a->tilePose[1] - 1) / (float)PICKUP_READY), angle = j * .785398f + (gNxSettings.reduceMotion ? 0 : t * 5);
            float radius = 19 - t * 7;
            FxSpark(x + radius * cosf(angle), y + radius * sinf(angle), z + 6 * sinf(2 * angle), 5 * sinf(t * (float)M_PI),
                    0xffc326);
        }
}

static void DrawBoardEffects(const NxTableState *state)
{
    for (unsigned i = 0; i < state->actorCount; i++)
    {
        const NxTableActor *a = &state->actors[i];
        if (!BoardEffect(a))
            continue;
        switch (a->kind)
        {
        case NX_FX_FLASH:
            PanelFlash(a);
            break;
        case NX_FX_SHARD:
            PanelShard(state, a);
            break;
        case NX_FX_SMOKE:
            RevealSmoke(a);
            break;
        case NX_ACTOR_GATE:
            ShopBarrier(a);
            break;
        case NX_FX_KICK:
            KickbackBolt(a);
            break;
        case NX_FX_GUARDIAN:
            GuardianSparks(a);
            break;
        case NX_FX_PILLAR:
            FirePillar(a);
            break;
        case NX_FX_FIREBALL:
            Fireball(a);
            break;
        case NX_FX_IGNITION:
            Ignition(a);
            break;
        case NX_FX_BREACH:
            BreachFoam(a);
            break;
        case NX_FX_SURF:
            Shockwave(a, 119, 127, 0x008aff);
            break;
        case NX_FX_SHOCK:
            Shockwave(a, 119, 147, 0xff5708);
            break;
        case NX_FX_TRAP:
            FireTrap(a);
            break;
        case NX_FX_WHIRLPOOL:
            Whirlpool(a);
            break;
        case NX_FX_BUBBLES:
            Surfacing(a);
            break;
        case NX_FX_TORNADO:
            Tornado(a, false);
            break;
        case NX_FX_LIFT:
            Tornado(a, true);
            break;
        case NX_FX_CHARGE:
            StormCharge(a);
            break;
        case NX_FX_WARNING:
            StormWarning(a);
            break;
        case NX_FX_THUNDER:
            StormStrike(a);
            break;
        case NX_FX_SHOCK_TRAP:
            ShockTrap(a);
            break;
        case NX_FX_GUST:
            FlybyWind(state, a);
            break;
        case NX_FX_UPGRADE:
            BallUpgrade(state, a);
            break;
        case NX_FX_PUNCH:
            Punch(a);
            break;
        case NX_FX_HATCH_SPARK:
            HatchSpark(a);
            break;
        case NX_FX_DASH:
            DashDust(state, a);
            break;
        case NX_FX_STARS:
            WishStars(state, a);
            break;
        case NX_FX_PICKUP:
            PickupLights(state, a);
            break;
        case NX_FX_STRIKE:
        case NX_FX_PANEL_ARCS:
            PanelLightning(a);
            break;
        }
    }
    if (!sFxLight.indexCount && !sFxSolid.indexCount)
        return;
    Colour(255, 255, 255);
    Mat4 origin = Translation(state->shakeX, state->shakeY, 0);
    Model(&origin);
    Textured(sWhite);
    SetLight(false);
    Material(1, 1, 1, 1);
    if (sFxSolid.indexCount)
    {
        Upload(&sFxSolid, true);
        DrawMesh(&sFxSolid);
    }
    if (sFxLight.indexCount)
    {
        Upload(&sFxLight, true);
        sState.depth = NXG_DEPTH_TEST_ONLY;
        sState.blend = NXG_BLEND_ADD_ALPHA;
        Material(1, 1, 1.16f, .84f);
        DrawMesh(&sFxLight);
        sState.blend = NXG_BLEND_ALPHA;
        sState.depth = NXG_DEPTH_LEQUAL;
        Material(1, 1, 1, 1);
    }
    SetLight(true);
}
