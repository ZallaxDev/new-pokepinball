/*
 * Ed25519 (nx_ed25519.h), written from RFC 8032: a signature (R, S) of a
 * message by the key A is good when [S]B = R + [SHA-512(R, A, message)]A. The
 * field is five limbs of 51 bits; the curve's constants are worked out from
 * their definitions. scripts/check_update.sh compares it with OpenSSL.
 */
#include <string.h>

#include "nx_ed25519.h"

/* ── SHA-512 ──────────────────────────────────────────────────────────── */

typedef struct
{
    uint64_t h[8];
    uint8_t block[128];
    uint64_t size;
} Sha;

static uint64_t Ror(uint64_t v, int n)
{
    return v >> n | v << (64 - n);
}

static void ShaBlock(Sha *s)
{
    static const uint64_t k[80] = {
        0x428a2f98d728ae22, 0x7137449123ef65cd, 0xb5c0fbcfec4d3b2f, 0xe9b5dba58189dbbc, 0x3956c25bf348b538,
        0x59f111f1b605d019, 0x923f82a4af194f9b, 0xab1c5ed5da6d8118, 0xd807aa98a3030242, 0x12835b0145706fbe,
        0x243185be4ee4b28c, 0x550c7dc3d5ffb4e2, 0x72be5d74f27b896f, 0x80deb1fe3b1696b1, 0x9bdc06a725c71235,
        0xc19bf174cf692694, 0xe49b69c19ef14ad2, 0xefbe4786384f25e3, 0x0fc19dc68b8cd5b5, 0x240ca1cc77ac9c65,
        0x2de92c6f592b0275, 0x4a7484aa6ea6e483, 0x5cb0a9dcbd41fbd4, 0x76f988da831153b5, 0x983e5152ee66dfab,
        0xa831c66d2db43210, 0xb00327c898fb213f, 0xbf597fc7beef0ee4, 0xc6e00bf33da88fc2, 0xd5a79147930aa725,
        0x06ca6351e003826f, 0x142929670a0e6e70, 0x27b70a8546d22ffc, 0x2e1b21385c26c926, 0x4d2c6dfc5ac42aed,
        0x53380d139d95b3df, 0x650a73548baf63de, 0x766a0abb3c77b2a8, 0x81c2c92e47edaee6, 0x92722c851482353b,
        0xa2bfe8a14cf10364, 0xa81a664bbc423001, 0xc24b8b70d0f89791, 0xc76c51a30654be30, 0xd192e819d6ef5218,
        0xd69906245565a910, 0xf40e35855771202a, 0x106aa07032bbd1b8, 0x19a4c116b8d2d0c8, 0x1e376c085141ab53,
        0x2748774cdf8eeb99, 0x34b0bcb5e19b48a8, 0x391c0cb3c5c95a63, 0x4ed8aa4ae3418acb, 0x5b9cca4f7763e373,
        0x682e6ff3d6b2b8a3, 0x748f82ee5defb2fc, 0x78a5636f43172f60, 0x84c87814a1f0ab72, 0x8cc702081a6439ec,
        0x90befffa23631e28, 0xa4506cebde82bde9, 0xbef9a3f7b2c67915, 0xc67178f2e372532b, 0xca273eceea26619c,
        0xd186b8c721c0c207, 0xeada7dd6cde0eb1e, 0xf57d4f7fee6ed178, 0x06f067aa72176fba, 0x0a637dc5a2c898a6,
        0x113f9804bef90dae, 0x1b710b35131c471b, 0x28db77f523047d84, 0x32caab7b40c72493, 0x3c9ebe0a15c9bebc,
        0x431d67c49c100d4c, 0x4cc5d4becb3e42b6, 0x597f299cfc657e2a, 0x5fcb6fab3ad6faec, 0x6c44198c4a475817};
    uint64_t w[80], v[8];

    for (int i = 0; i < 16; i++)
    {
        w[i] = 0;
        for (int j = 0; j < 8; j++)
            w[i] = w[i] << 8 | s->block[8 * i + j];
    }
    for (int i = 16; i < 80; i++)
        w[i] = w[i - 16] + (Ror(w[i - 15], 1) ^ Ror(w[i - 15], 8) ^ w[i - 15] >> 7) + w[i - 7]
               + (Ror(w[i - 2], 19) ^ Ror(w[i - 2], 61) ^ w[i - 2] >> 6);
    memcpy(v, s->h, sizeof(v));
    for (int i = 0; i < 80; i++)
    {
        uint64_t a = v[7] + (Ror(v[4], 14) ^ Ror(v[4], 18) ^ Ror(v[4], 41)) + ((v[4] & v[5]) ^ (~v[4] & v[6])) + k[i] + w[i];
        uint64_t b = (Ror(v[0], 28) ^ Ror(v[0], 34) ^ Ror(v[0], 39)) + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));

        memmove(v + 1, v, 7 * sizeof(*v));
        v[4] += a;
        v[0] = a + b;
    }
    for (int i = 0; i < 8; i++)
        s->h[i] += v[i];
}

static void ShaAdd(Sha *s, const void *data, size_t size)
{
    const uint8_t *p = data;

    for (size_t i = 0; i < size; i++)
    {
        s->block[s->size++ % 128] = p[i];
        if (s->size % 128 == 0)
            ShaBlock(s);
    }
}

static void ShaEnd(Sha *s, uint8_t out[64])
{
    uint64_t bits = s->size * 8;
    uint8_t length[16] = {0};

    for (int i = 0; i < 8; i++)
        length[15 - i] = (uint8_t)(bits >> 8 * i);
    ShaAdd(s, "\x80", 1);
    while (s->size % 128 != 112)
        ShaAdd(s, "", 1);
    ShaAdd(s, length, sizeof(length));
    for (int i = 0; i < 64; i++)
        out[i] = (uint8_t)(s->h[i / 8] >> (56 - 8 * (i % 8)));
}

/* ── The field: integers modulo 2^255 - 19 ────────────────────────────── */

typedef struct
{
    uint64_t v[5]; /* each under 2^52 between operations */
} Fe;

typedef unsigned __int128 Wide;

#define MASK ((1ull << 51) - 1)

static Fe Carry(Fe a)
{
    uint64_t c = 0;

    for (int i = 0; i < 5; i++)
    {
        a.v[i] += c;
        c = a.v[i] >> 51;
        a.v[i] &= MASK;
    }
    a.v[0] += c * 19;
    return a;
}

static Fe Small(uint64_t n)
{
    return (Fe){{n}};
}

static Fe Add(Fe a, Fe b)
{
    for (int i = 0; i < 5; i++)
        a.v[i] += b.v[i];
    return Carry(a);
}

static Fe Sub(Fe a, Fe b)
{
    /* (Four times the prime added first, for no limb to go under zero.) */
    for (int i = 0; i < 5; i++)
        a.v[i] += (i == 0 ? 4 * (MASK - 18) : 4 * MASK) - b.v[i];
    return Carry(a);
}

static Fe Mul(Fe a, Fe b)
{
    Wide t[5] = {0}, c = 0;
    Fe r;

    for (int i = 0; i < 5; i++)
        for (int j = 0; j < 5; j++)
            t[(i + j) % 5] += (Wide)a.v[i] * (i + j >= 5 ? 19 * b.v[j] : b.v[j]);
    for (int i = 0; i < 5; i++)
    {
        t[i] += c;
        r.v[i] = (uint64_t)t[i] & MASK;
        c = t[i] >> 51;
    }
    c = c * 19 + r.v[0];
    r.v[0] = (uint64_t)c & MASK;
    r.v[1] += (uint64_t)(c >> 51);
    return r;
}

/* a to the power 2^n - less, less under 256. */
static Fe Power(Fe a, int n, unsigned less)
{
    Fe r = Small(1);

    for (int i = n - 1; i >= 0; i--)
    {
        r = Mul(r, r);
        if (i >= 8 || ((256 - less) >> i & 1) != 0)
            r = Mul(r, a);
    }
    return r;
}

static Fe Inverse(Fe a)
{
    return Power(a, 255, 21);
}

static void ToBytes(uint8_t out[32], Fe a)
{
    uint64_t c = 19;

    a = Carry(Carry(a));
    /* Whether it is the prime or more: then once less. */
    for (int i = 0; i < 5; i++)
        c = (a.v[i] + c) >> 51;
    a.v[0] += 19 * c;
    a = Carry(a);
    a.v[0] &= MASK;
    memset(out, 0, 32);
    for (int i = 0; i < 255; i++)
        out[i / 8] |= (uint8_t)((a.v[i / 51] >> i % 51 & 1) << i % 8);
}

static Fe FromBytes(const uint8_t in[32])
{
    Fe r = {{0}};

    for (int i = 0; i < 255; i++)
        r.v[i / 51] |= (uint64_t)(in[i / 8] >> i % 8 & 1) << i % 51;
    return r;
}

static bool Same(Fe a, Fe b)
{
    uint8_t x[32], y[32];

    ToBytes(x, a), ToBytes(y, b);
    return memcmp(x, y, sizeof(x)) == 0;
}

/* ── The curve: -x^2 + y^2 = 1 + d x^2 y^2 ────────────────────────────── */

typedef struct
{
    Fe x, y, z, t; /* x/z, y/z, and t = xy/z */
} Point;

static Fe CurveD(void)
{
    return Mul(Sub(Small(0), Small(121665)), Inverse(Small(121666)));
}

static Point Sum(const Point *p, const Point *q, Fe d2)
{
    Fe a = Mul(Sub(p->y, p->x), Sub(q->y, q->x)), b = Mul(Add(p->y, p->x), Add(q->y, q->x));
    Fe c = Mul(Mul(p->t, d2), q->t), d = Mul(Add(p->z, p->z), q->z);
    Fe e = Sub(b, a), f = Sub(d, c), g = Add(d, c), h = Add(b, a);

    return (Point){Mul(e, f), Mul(g, h), Mul(f, g), Mul(e, h)};
}

/* The point its 32 bytes stand for: y, and x's lowest bit in the last one. */
static bool Unpack(Point *p, const uint8_t in[32], Fe d)
{
    uint8_t again[32], sign = in[31] >> 7;
    Fe y = FromBytes(in), y2 = Mul(y, y), u = Sub(y2, Small(1)), v = Add(Mul(d, y2), Small(1));
    Fe v3 = Mul(Mul(v, v), v), x = Mul(Mul(u, v3), Power(Mul(Mul(u, Mul(v3, v3)), v), 252, 3)), check = Mul(v, Mul(x, x));

    /* (Only written its one way: y under the prime.) */
    ToBytes(again, y);
    again[31] |= (uint8_t)(sign << 7);
    if (memcmp(again, in, 32) != 0)
        return false;
    if (!Same(check, u))
    {
        if (!Same(check, Sub(Small(0), u)))
            return false;
        x = Mul(x, Power(Small(2), 253, 5)); /* the root of -1 */
    }
    ToBytes(again, x);
    if ((again[0] & 1) != sign)
    {
        if (Same(x, Small(0)))
            return false;
        x = Sub(Small(0), x);
    }
    *p = (Point){x, y, Small(1), Mul(x, y)};
    return true;
}

/* ── The scalars: integers modulo the base point's order ──────────────── */

/* 2^252 + 27742317777372353535851937790883648493, the lowest limb first. */
static const uint64_t kOrder[4] = {0x5812631a5cf5d3ed, 0x14def9dea2f79cd6, 0, 0x1000000000000000};

static bool UnderOrder(const uint64_t a[4])
{
    for (int i = 3; i >= 0; i--)
        if (a[i] != kOrder[i])
            return a[i] < kOrder[i];
    return false;
}

static void Reduce(uint64_t r[4], const uint8_t in[64])
{
    memset(r, 0, 32);
    for (int bit = 511; bit >= 0; bit--)
    {
        for (int i = 3; i > 0; i--)
            r[i] = r[i] << 1 | r[i - 1] >> 63;
        r[0] = r[0] << 1 | (in[bit / 8] >> bit % 8 & 1);
        if (!UnderOrder(r))
        {
            uint64_t borrow = 0;

            for (int i = 0; i < 4; i++)
            {
                Wide n = (Wide)r[i] - kOrder[i] - borrow;

                r[i] = (uint64_t)n;
                borrow = (uint64_t)(n >> 64) & 1;
            }
        }
    }
}

bool NxEd25519_Good(const uint8_t signature[64], const void *message, size_t size, const uint8_t key[32])
{
    Sha sha = {.h = {0x6a09e667f3bcc908, 0xbb67ae8584caa73b, 0x3c6ef372fe94f82b, 0xa54ff53a5f1d36f1, 0x510e527fade682d1,
                     0x9b05688c2b3e6c1f, 0x1f83d9abfb41bd6b, 0x5be0cd19137e2179}};
    uint8_t hash[64], base[32], got[32], x[32];
    uint64_t s[4] = {0}, k[4];
    Fe d = CurveD(), d2 = Add(d, d), z;
    Point a, b, q = {Small(0), Small(1), Small(1), Small(0)};

    for (int i = 0; i < 32; i++)
        s[i / 8] |= (uint64_t)signature[32 + i] << 8 * (i % 8);
    /* The base point: y is 4/5, x even. */
    ToBytes(base, Mul(Small(4), Inverse(Small(5))));
    if (!UnderOrder(s) || !Unpack(&a, key, d) || !Unpack(&b, base, d))
        return false;
    a.x = Sub(Small(0), a.x), a.t = Sub(Small(0), a.t);
    ShaAdd(&sha, signature, 32);
    ShaAdd(&sha, key, 32);
    ShaAdd(&sha, message, size);
    ShaEnd(&sha, hash);
    Reduce(k, hash);
    /* [s]B - [k]A, which has to be R. */
    for (int bit = 252; bit >= 0; bit--)
    {
        q = Sum(&q, &q, d2);
        if ((s[bit / 64] >> bit % 64 & 1) != 0)
            q = Sum(&q, &b, d2);
        if ((k[bit / 64] >> bit % 64 & 1) != 0)
            q = Sum(&q, &a, d2);
    }
    z = Inverse(q.z);
    ToBytes(got, Mul(q.y, z));
    ToBytes(x, Mul(q.x, z));
    got[31] |= (uint8_t)(x[0] << 7);
    return memcmp(got, signature, 32) == 0;
}
