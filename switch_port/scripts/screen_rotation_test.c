/* Standalone host test; no ROM, SDL, models or display required. */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include "nx_screen_rotation.h"

static void Close(float actual, float expected)
{
    assert(fabsf(actual - expected) < 0.01f);
}

static void Check(int w, int h, float x, float y, float scale)
{
    /* Location of the logical top-left corner as a fraction of the
     * rotated rectangle, independent of the implementation's matrix. */
    const int topLeft[4][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
    const int topRight[4][2] = {{1, 0}, {1, 1}, {0, 1}, {0, 0}};
    const int bottomLeft[4][2] = {{0, 1}, {0, 0}, {1, 0}, {1, 1}};

    for (int turn = 0; turn < 4; ++turn)
    {
        int tw, th, rw, rh;
        float m[6], px, py;
        NxScreenRotation_Size(turn, w, h, &tw, &th);
        assert(tw == (turn % 2 ? h : w));
        assert(th == (turn % 2 ? w : h));
        NxScreenRotation_Size(turn, tw, th, &rw, &rh);
        assert(rw == w && rh == h);
        NxScreenRotation_Matrix(turn, w, h, x, y, scale, m);
        Close(m[4], x + topLeft[turn][0] * tw * scale);
        Close(m[5], y + topLeft[turn][1] * th * scale);
        Close(m[0] * w + m[4], x + topRight[turn][0] * tw * scale);
        Close(m[1] * w + m[5], y + topRight[turn][1] * th * scale);
        Close(m[2] * h + m[4], x + bottomLeft[turn][0] * tw * scale);
        Close(m[3] * h + m[5], y + bottomLeft[turn][1] * th * scale);
        for (int i = 0; i <= 10; ++i)
            for (int j = 0; j <= 10; ++j)
            {
                float a = w * i / 10.0f, b = h * j / 10.0f;
                float sx = m[0] * a + m[2] * b + m[4];
                float sy = m[1] * a + m[3] * b + m[5];
                assert(sx >= x - .01f && sx <= x + tw * scale + .01f);
                assert(sy >= y - .01f && sy <= y + th * scale + .01f);
                NxScreenRotation_ToPicture(turn, w, h, x, y, scale, sx, sy, &px, &py);
                Close(px, a);
                Close(py, b);
            }
    }
}

int main(void)
{
    Check(1920, 1080, 0, 0, 1);
    Check(1080, 1920, 0, 0, 1);
    Check(2560, 1440, 43.5f, 17.25f, .75f);
    Check(721, 1281, 22.5f, 31.5f, 1.5f);
    puts("Screen rotation dimensions, corners and input round trips passed.");
    return 0;
}
