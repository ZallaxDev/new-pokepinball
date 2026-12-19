/* Pack hand-placed HQ floor details as sparse, premultiplied colour offsets.
 * Placement coordinates are twice the game's board coordinates. Source
 * centres refer to the 627x627 half-size view of terrain.png. */
#include <math.h>
#include <png.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

enum { GRASS, SAND };
typedef struct {
    int material, x, y, u, v, radius;
} Detail;

static const Detail ruby[] = {
    {GRASS, 140, 645, 179, 57, 17},
    {GRASS, 161, 655, 202, 178, 11},
    {GRASS, 350, 652, 456, 175, 18},
    {GRASS, 370, 641, 492, 155, 12},
    {GRASS, 159, 590, 89, 108, 13},
    {GRASS, 324, 601, 89, 108, 13},
    {GRASS, 201, 486, 264, 149, 14},
    {GRASS, 225, 481, 376, 64, 10},
    {GRASS, 241, 411, 315, 57, 16},
    {GRASS, 259, 416, 121, 42, 9},
    {SAND, 62, 464, 216, 251, 13},
    {SAND, 52, 445, 71, 228, 14},
    {SAND, 424, 462, 451, 265, 14},
    {SAND, 435, 443, 320, 276, 12},
    {SAND, 178, 332, 45, 245, 12},
    {SAND, 183, 360, 122, 258, 14},
    {SAND, 197, 777, 216, 251, 16},
    {SAND, 216, 795, 320, 276, 16},
    {SAND, 284, 784, 154, 302, 17},
    {SAND, 301, 772, 290, 232, 13},
    {SAND, 238, 832, 45, 245, 13},
    {SAND, 255, 811, 484, 236, 16},
    {SAND, 256, 714, 71, 228, 15},
};

/* Sapphire's amber infield and cream return lanes share the sand motifs.
 * Leave the central display, lamp rows and the moving gate clear. */
static const Detail sapphire[] = {
    {SAND, 226, 361, 154, 302, 14},
    {SAND, 216, 429, 71, 228, 15},
    {SAND, 241, 454, 216, 251, 16},
    {SAND, 134, 483, 451, 265, 13},
    {SAND, 155, 504, 320, 276, 12},
    {SAND, 51, 463, 45, 245, 12},
    {SAND, 425, 463, 154, 302, 13},
    {SAND, 383, 508, 122, 258, 12},
    {SAND, 153, 587, 290, 232, 15},
    {SAND, 141, 607, 216, 251, 12},
    {SAND, 323, 593, 451, 265, 14},
    {SAND, 154, 645, 484, 236, 19},
    {SAND, 174, 657, 45, 245, 13},
    {SAND, 327, 650, 71, 228, 18},
    {SAND, 350, 638, 154, 302, 12},
    {SAND, 210, 714, 290, 232, 13},
    {SAND, 265, 714, 451, 265, 12},
    {SAND, 198, 781, 45, 245, 15},
    {SAND, 224, 792, 320, 276, 16},
    {SAND, 285, 787, 216, 251, 15},
    {SAND, 248, 814, 71, 228, 18},
    {SAND, 222, 834, 154, 302, 13},
};

enum { SIZE = 1254, WIDTH = 512, HEIGHT = 1024 };
static unsigned char atlas[SIZE][SIZE][3];
static uint32_t pixels[HEIGHT][WIDTH];
/* Per pixel the patches' offsets (premultiplied) and coverage, summed: where
 * two overlap, neither cuts the other. */
static float sums[HEIGHT][WIDTH][4];

typedef struct {
    float value, weight;
} Sample;

static int by_value(const void *a, const void *b)
{
    float x = ((const Sample *)a)->value, y = ((const Sample *)b)->value;
    return (x > y) - (x < y);
}

/* The value half the weight lies below. */
static float median(Sample *samples, int n)
{
    float total = 0, below = 0;
    qsort(samples, n, sizeof *samples, by_value);
    for (int i = 0; i < n; ++i)
        total += samples[i].weight;
    for (int i = 0; i < n; ++i)
        if ((below += samples[i].weight) >= total / 2)
            return samples[i].value;
    return n ? samples[n - 1].value : 0;
}

static void pack(const char *name, const Detail *details, size_t count)
{
    for (size_t i = 0; i < count; ++i) {
        Detail d = details[i];
        float ry = d.radius * (d.material == GRASS ? .77f : .74f);
        float gain = d.material == GRASS ? 1.1f : 1.45f;
        /* A round patch fading to nothing at its edge, its source's own
         * plain ground (each channel's median, weighted as the patch shows
         * it) taken off: it adds only its marks, no colour of its own (a
         * global mean left each patch a few levels off the floor, seen as
         * rectangles; the patch's own mean would lighten its ground around
         * dark marks). */
        static Sample samples[3][4 * 40 * 40];
        float ground[3];
        int n = 0;
        for (int pass = 0; pass < 2; ++pass) {
            for (int c = 0; pass == 1 && c < 3; ++c)
                ground[c] = median(samples[c], n);
            for (int y = -d.radius; y < d.radius; ++y)
                for (int x = -d.radius; x < d.radius; ++x) {
                    float dx = (x + .5f) / d.radius, dy = (y + .5f) / ry;
                    float t = (1 - sqrtf(dx * dx + dy * dy)) / .35f;
                    if (t <= 0)
                        continue;
                    float a = t >= 1 ? 1 : t * t * (3 - 2 * t);
                    int u = 2 * d.u + floorf(dx * 42), v = 2 * d.v + floorf(dy * 30);
                    if ((unsigned)u >= SIZE || (unsigned)v >= SIZE ||
                        (unsigned)(d.x + x) >= WIDTH || (unsigned)(d.y + y) >= HEIGHT)
                        abort();
                    if (pass == 0) {
                        for (int c = 0; c < 3; ++c)
                            samples[c][n] = (Sample){atlas[v][u][c], a};
                        n++;
                        continue;
                    }
                    float *sum = sums[d.y + y][d.x + x];
                    for (int c = 0; c < 3; ++c)
                        sum[c] += a * fminf(127, fmaxf(-128, (atlas[v][u][c] - ground[c]) * gain));
                    sum[3] += a;
                }
        }
    }
    /* As the shader takes them: colour - alpha * 128 is the offset (where
     * patches overlap past full cover, their weighted mean). */
    for (int y = 0; y < HEIGHT; ++y)
        for (int x = 0; x < WIDTH; ++x) {
            float *sum = sums[y][x];
            if (sum[3] <= 0)
                continue;
            float a = fminf(1, sum[3]);
            uint32_t alpha = (uint32_t)lroundf(a * 255);
            uint32_t pixel = alpha << 24;
            for (int c = 0; c < 3; ++c)
                pixel |= (uint32_t)lroundf(fminf(255, fmaxf(0, alpha * 128 / 255.f + sum[c] * (a / sum[3])))) << (8 * c);
            pixels[y][x] = pixel;
            sum[0] = sum[1] = sum[2] = sum[3] = 0;
        }
    printf("static const uint32_t %s[512 * 1024] = {\n", name);
    for (int y = 0; y < HEIGHT; ++y)
        for (int x = 0; x < WIDTH; ++x)
            if (pixels[y][x]) {
                printf("[%d] = ", y * WIDTH + x);
                do {
                    printf("0x%08x,", pixels[y][x]);
                    pixels[y][x++] = 0;
                } while (x < WIDTH && pixels[y][x]);
                puts("");
            }
    puts("};");
}

int main(int argc, char **argv)
{
    png_image image = {.version = PNG_IMAGE_VERSION};
    if (argc != 2 || !png_image_begin_read_from_file(&image, argv[1]))
        return 1;
    image.format = PNG_FORMAT_RGB;
    if (image.width != SIZE || image.height != SIZE || !png_image_finish_read(&image, NULL, atlas, 0, NULL))
        return 1;
    pack("kRubyDetails", ruby, sizeof ruby / sizeof *ruby);
    pack("kSapphireDetails", sapphire, sizeof sapphire / sizeof *sapphire);
    return 0;
}
