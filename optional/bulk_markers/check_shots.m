/* Whether the map in the game's pictures moved as the matrices the marks were put by say: the live check of
   "bulk_markers shots <n> <folder>". The pictures looked at are the drawables before our pass (<number>-game.png: the
   game's pixels alone), so the marks cannot vouch for themselves. From one picture to the next, some hundred patches of
   the map are looked for round where the two matrices put them, turned and zoomed as they say; what is left over is how
   far the map was from its matrix. While the map speeds up, slows down or turns round, one picture's matrix is wrong
   for another picture: "one behind" and "one ahead" say how much of the step before, or of the next one, is in what is
   left over (0: each picture has its own matrix; 1: its neighbour's).
     check_shots <folder>      0: in step, 1: not, 2: too little movement to tell */
#import <AppKit/AppKit.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    SHOTS = 200,
    PATCH = 12,  /* half a patch's side, pixels */
    LOOK = 40,   /* how far round its place it is looked for */
    STEP = 90,   /* from one patch to the next */
    TELLING = 10 /* pairs that must tell a picture from the one before */
};

typedef struct {
    char name[32];
    double centre[2], per_unit, cos_r, sin_r, origin[2], s[2], mid[2];
    float *grey;
    int w, h;
} Shot;

static Shot shot[SHOTS];
static int shots;

static void to_world(const Shot *t, const double p[2], double at[2]) {
    const double x = ((p[0] - t->mid[0]) / t->s[0]) - t->origin[0];
    const double y = ((t->mid[1] - p[1]) / t->s[1]) - t->origin[1];
    at[0] = (((x * t->cos_r) + (y * t->sin_r)) / t->per_unit) + t->centre[0];
    at[1] = (((y * t->cos_r) - (x * t->sin_r)) / t->per_unit) + t->centre[1];
}

static void to_picture(const Shot *t, const double at[2], double p[2]) {
    const double x = (at[0] - t->centre[0]) * t->per_unit;
    const double y = (at[1] - t->centre[1]) * t->per_unit;
    p[0] = (((x * t->cos_r) - (y * t->sin_r) + t->origin[0]) * t->s[0]) + t->mid[0];
    p[1] = t->mid[1] - (((x * t->sin_r) + (y * t->cos_r) + t->origin[1]) * t->s[1]);
}

/* the picture's grey at a place (a pixel's middle is at its number and a half) */
static int grey_at(const Shot *t, double x, double y, float *v) {
    x -= 0.5;
    y -= 0.5;
    const int ix = (int)floor(x);
    const int iy = (int)floor(y);
    if (ix < 0 || iy < 0 || ix + 1 >= t->w || iy + 1 >= t->h) {
        return 0;
    }
    const float ax = (float)(x - ix);
    const float ay = (float)(y - iy);
    const float *g = t->grey + ((size_t)iy * (size_t)t->w) + ix;
    *v = (((g[0] * (1 - ax)) + (g[1] * ax)) * (1 - ay)) + (((g[t->w] * (1 - ax)) + (g[t->w + 1] * ax)) * ay);
    return 1;
}

enum {
    SIDE = (2 * PATCH) + 1,
    AREA = SIDE * SIDE
};

static const double ALL = AREA;

static double alike(const float *a, const Shot *b, int x, int y) { /* 1: the same but for light and contrast */
    double sa = 0;
    double sb = 0;
    double saa = 0;
    double sbb = 0;
    double sab = 0;
    int i = 0;
    for (int v = -PATCH; v <= PATCH; v++) {
        const float *row = b->grey + ((size_t)(y + v) * (size_t)b->w) + x - PATCH;
        for (int u = 0; u < SIDE; u++, i++) {
            const double p = (double)a[i];
            const double q = (double)row[u];
            sa += p;
            sb += q;
            saa += p * p;
            sbb += q * q;
            sab += p * q;
        }
    }
    const double va = saa - (sa * sa / ALL);
    const double vb = sbb - (sb * sb / ALL);
    return va > 20.0 * ALL && vb > 20.0 * ALL ? (sab - (sa * sb / ALL)) / sqrt(va * vb) : -1;
}

static double top_of(double l, double m, double r) { /* of a parabola through three */
    const double d = l - (2 * m) + r;
    return d < 0 ? 0.5 * (l - r) / d : 0;
}

/* the patch of b round pixel (x, y), as a has it where the matrices say: how far off it is found: 1, or 0 */
static int patch_off(const Shot *a, const Shot *b, int x, int y, double off[2]) {
    float was[AREA];
    static double score[(2 * LOOK) + 1][(2 * LOOK) + 1];
    int i = 0;
    for (int v = -PATCH; v <= PATCH; v++) {
        for (int u = -PATCH; u <= PATCH; u++, i++) {
            const double p[2] = {x + u + 0.5, y + v + 0.5};
            double at[2];
            double q[2];
            to_world(b, p, at);
            to_picture(a, at, q);
            if (!grey_at(a, q[0], q[1], &was[i])) {
                return 0;
            }
        }
    }
    int bx = 0;
    int by = 0;
    double best = -2;
    for (int dy = -LOOK; dy <= LOOK; dy++) {
        for (int dx = -LOOK; dx <= LOOK; dx++) {
            const double s = alike(was, b, x + dx, y + dy);
            score[dy + LOOK][dx + LOOK] = s;
            if (s > best) {
                best = s;
                bx = dx;
                by = dy;
            }
        }
    }
    if (best < 0.85 || abs(bx) == LOOK || abs(by) == LOOK) {
        return 0; /* not found, or something else than the map there */
    }
    const double *m = &score[by + LOOK][bx + LOOK];
    off[0] = bx + top_of(m[-1], m[0], m[1]);
    off[1] = by + top_of(score[by + LOOK - 1][bx + LOOK], m[0], score[by + LOOK + 1][bx + LOOK]);
    return 1;
}

static int by_value(const void *a, const void *b) {
    const double x = *(const double *)a;
    const double y = *(const double *)b;
    return (x > y) - (x < y);
}

static double middle_of(double *v, int n) {
    qsort(v, (size_t)n, sizeof *v, by_value);
    return n ? v[n / 2] : (double)NAN;
}

/* the middle of what is left over between two pictures: how many patches told */
static int pair_off(const Shot *a, const Shot *b, double off[2]) {
    static double x[4096];
    static double y[4096];
    int n = 0;
    for (int v = PATCH + LOOK; v < b->h - PATCH - LOOK; v += STEP) {
        for (int u = PATCH + LOOK; u < b->w - PATCH - LOOK && n < 4096; u += STEP) {
            double o[2];
            if (patch_off(a, b, u, v, o)) {
                x[n] = o[0];
                y[n++] = o[1];
            }
        }
    }
    off[0] = middle_of(x, n);
    off[1] = middle_of(y, n);
    return n;
}

static int read_shots(const char *folder) {
    char path[1200];
    char line[1024];
    snprintf(path, sizeof path, "%s/shots.tsv", folder);
    FILE *f = fopen(path, "r");
    if (!f || !fgets(line, sizeof line, f)) {
        return 0;
    }
    while (shots < SHOTS && fgets(line, sizeof line, f)) {
        Shot *t = &shot[shots];
        int view = 0;
        if (sscanf(
                line,
                "%31s %*s %d %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf",
                t->name,
                &view,
                &t->centre[0],
                &t->centre[1],
                &t->per_unit,
                &t->cos_r,
                &t->sin_r,
                &t->origin[0],
                &t->origin[1],
                &t->s[0],
                &t->s[1],
                &t->mid[0],
                &t->mid[1]
            ) != 13
            || view != 1) {
            continue; /* (the minimap is not in the picture's middle) */
        }
        snprintf(path, sizeof path, "%s/%s-game.png", folder, t->name);
        NSString *name = [NSFileManager.defaultManager stringWithFileSystemRepresentation:path length:strlen(path)];
        NSData *file = [NSData dataWithContentsOfFile:name];
        CGImageRef c = file ? [NSBitmapImageRep imageRepWithData:file].CGImage : NULL;
        if (!c) {
            continue;
        }
        t->w = (int)CGImageGetWidth(c);
        t->h = (int)CGImageGetHeight(c);
        uint8_t *px = calloc((size_t)t->w * (size_t)t->h, 1);
        CGColorSpaceRef grey = CGColorSpaceCreateDeviceGray();
        CGContextRef to = CGBitmapContextCreate(
            px,
            (size_t)t->w,
            (size_t)t->h,
            8,
            (size_t)t->w,
            grey,
            (CGBitmapInfo)kCGImageAlphaNone
        );
        CGContextDrawImage(to, CGRectMake(0, 0, t->w, t->h), c);
        CGContextRelease(to);
        CGColorSpaceRelease(grey);
        t->grey = malloc(sizeof(float) * (size_t)t->w * (size_t)t->h);
        for (int i = 0; i < t->w * t->h; i++) {
            t->grey[i] = px[i];
        }
        free(px);
        shots++;
    }
    fclose(f);
    return shots;
}

/* where the matrices say the map's place in b's middle came from */
static void step_of(const Shot *a, const Shot *b, double step[2]) {
    const double p[2] = {b->w / 2.0, b->h / 2.0};
    double at[2];
    double q[2];
    to_world(b, p, at);
    to_picture(a, at, q);
    step[0] = p[0] - q[0];
    step[1] = p[1] - q[1];
}

int main(int argc, char **argv) {
    @autoreleasepool {
        if (argc != 2 || read_shots(argv[1]) < 3) {
            puts("check_shots <folder of bulk_markers shots: three pictures of the full map or more>");
            return 2;
        }
        static double left[SHOTS];
        static double step[SHOTS][2];
        static double off[SHOTS][2];
        static int found[SHOTS];
        double most = 0;
        double fastest = 0;
        int told = 0;
        for (int i = 1; i < shots; i++) {
            step_of(&shot[i - 1], &shot[i], step[i]);
            const int n = pair_off(&shot[i - 1], &shot[i], off[i]);
            printf("%s: the map moved %7.2f %7.2f px by the matrices, ", shot[i].name, step[i][0], step[i][1]);
            if (n < 8) {
                printf("not found in the picture (%d patches)\n", n);
                continue;
            }
            printf("%5.2f %5.2f more in the picture (%d patches)\n", off[i][0], off[i][1], n);
            found[i] = 1;
            left[told] = hypot(off[i][0], off[i][1]);
            most = fmax(most, left[told++]);
            fastest = fmax(fastest, hypot(step[i][0], step[i][1]));
        }
        double of[2] = {0};
        int telling = 0;
        for (int side = 0; side < 2; side++) { /* the step before, the next one */
            double with = 0;
            double all = 0;
            for (int i = 2; i + 1 < shots; i++) {
                const double *o = step[side ? i + 1 : i - 1];
                const double d[2] = {o[0] - step[i][0], o[1] - step[i][1]};
                if (found[i] && hypot(d[0], d[1]) >= 2) {
                    with += (off[i][0] * d[0]) + (off[i][1] * d[1]);
                    all += (d[0] * d[0]) + (d[1] * d[1]);
                    telling += !side;
                }
            }
            of[side] = all > 0 ? with / all : 0;
        }
        const double middle = middle_of(left, told);
        printf(
            "%d steps, the fastest %.1f px; the map off its matrix: %.2f px in the middle, %.2f at most\n"
            "%d steps unlike the one before (2 px or more): the picture one behind %.3f, one ahead %.3f (0: in step, 1: so)\n",
            told,
            fastest,
            middle,
            most,
            telling,
            of[0],
            of[1]
        );
        if (telling < TELLING) {
            puts("too little change of speed to tell: pan fast and turn round while it takes them");
            return 2;
        }
        const int ok = told > shots / 2 && middle <= 0.5 && fabs(of[0]) < 0.1 && fabs(of[1]) < 0.1;
        puts(ok ? "IN STEP: each picture shows the map by the matrix its marks were put by" : "NOT IN STEP");
        return !ok;
    }
}
