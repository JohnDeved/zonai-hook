/* What draw.m puts in the picture, read back: 2048 dots each to be told apart, a category's colour, the map's edges
   on the picture's, the minimap's circle, a cleared frame, the fade. With batch files: pictures of them.
     render_test <pictures' folder> [batch file ...] */
#include "../../src/sdk/chevron.h"
#include "bulk.h"

#import <AppKit/AppKit.h>

#include <math.h>
#include <pthread.h>
#include <stdlib.h>

const ZNHost *zn_host;
static int failures;
static BulkPick p;
static uint8_t *px_of; /* BGRA */
static int W, H;

static void check(const char *what, int ok) {
    failures += !ok;
    if (!ok) {
        printf("FAIL %s\n", what);
    }
}

static BulkView view_of(int view, int layer, float x, float z, float scale, float heading) {
    return (
        BulkView
    ){.view = view, .layer = layer, .centre = {x, 0 - z}, .scale = scale, .heading = heading, .alpha = 1};
}

/* a view of the batch into px_of, k pixels a UI unit; the tooltip at tip (NULL: none) */
static const float *tip;

static void draw(const BulkSnap *s, const BulkView *v, float k) {
    const float side = v->view == BULK_VIEW_MINI ? 249 : 0;
    W = (int)lroundf((side > 0 ? side : 1920) * k);
    H = (int)lroundf((side > 0 ? side : 1080) * k);
    MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                                 width:(NSUInteger)W
                                                                                height:(NSUInteger)H
                                                                             mipmapped:NO];
    d.usage = MTLTextureUsageRenderTarget;
    d.storageMode = MTLStorageModeShared;
    id<MTLTexture> t = [draw_device() newTextureWithDescriptor:d];
    bulk_pick(s, v, &p);
    id<MTLCommandBuffer> cb = draw_begin();
    draw_marks(cb, t, &p, v, k, tip);
    draw_end(cb, nil);
    [cb waitUntilCompleted];
    check("the GPU did it", cb.status == MTLCommandBufferStatusCompleted);
    px_of = realloc(px_of, (size_t)W * (size_t)H * 4);
    [t getBytes:px_of
        bytesPerRow:(NSUInteger)W * 4
         fromRegion:MTLRegionMake2D(0, 0, (NSUInteger)W, (NSUInteger)H)
        mipmapLevel:0];
}

static const uint8_t *pixel(float ui_x, float ui_y) { /* from the drawn part's middle */
    const float k = (float)H / (W == H ? 249 : 1080);
    const int x = (int)((float)W / 2 + (ui_x * k));
    const int y = (int)((float)H / 2 - (ui_y * k));
    return px_of
         + (4
            * ((size_t)(y < 0    ? 0
                        : y >= H ? H - 1
                                 : y)
                   * (size_t)W
               + (size_t)(x < 0    ? 0
                          : x >= W ? W - 1
                                   : x)));
}

/* the separate shapes in the picture */
static int islands(void) {
    int n = 0;
    int *todo = malloc(sizeof *todo * (size_t)W * (size_t)H);
    uint8_t *seen = calloc((size_t)W * (size_t)H, 1);
    for (int i = 0; i < W * H; i++) {
        if (seen[i] || px_of[(4 * i) + 3] < 128) {
            continue;
        }
        n++;
        int k = 0;
        todo[k++] = i;
        seen[i] = 1;
        while (k) {
            const int at = todo[--k];
            const int next[4] = {
                at % W ? at - 1 : at,
                at % W < W - 1 ? at + 1 : at,
                at >= W ? at - W : at,
                at < W * (H - 1) ? at + W : at
            };
            for (int j = 0; j < 4; j++) {
                if (!seen[next[j]] && px_of[(4 * next[j]) + 3] >= 128) {
                    seen[next[j]] = 1;
                    todo[k++] = next[j];
                }
            }
        }
    }
    free(todo);
    free(seen);
    return n;
}

static void save(const char *folder, const char *name, int on_map) {
    CGColorSpaceRef rgb = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef c = CGBitmapContextCreate(
        NULL,
        (size_t)W,
        (size_t)H,
        8,
        (size_t)W * 4,
        rgb,
        (CGBitmapInfo)kCGImageAlphaPremultipliedLast
    );
    CGContextRef from = CGBitmapContextCreate(
        px_of,
        (size_t)W,
        (size_t)H,
        8,
        (size_t)W * 4,
        rgb,
        (CGBitmapInfo)kCGImageAlphaPremultipliedFirst | (CGBitmapInfo)kCGBitmapByteOrder32Little
    );
    CGImageRef i = CGBitmapContextCreateImage(from);
    if (on_map) { /* about the game's map's brown, no picture of it */
        CGContextSetRGBFillColor(c, 0.33, 0.29, 0.2, 1);
        CGContextFillRect(c, CGRectMake(0, 0, W, H));
    }
    CGContextDrawImage(c, CGRectMake(0, 0, W, H), i);
    CGImageRef out = CGBitmapContextCreateImage(c);
    NSBitmapImageRep *rep = [[NSBitmapImageRep alloc] initWithCGImage:out];
    NSString *path = [NSString stringWithFormat:@"%s/%s.png", folder, name];
    [[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:path atomically:YES];
    CGImageRelease(out);
    CGImageRelease(i);
    CGContextRelease(from);
    CGContextRelease(c);
    CGColorSpaceRelease(rgb);
}

static BulkSnap *made(const BulkDot *d, int n, int layer) {
    char why[200];
    uint8_t *layers = malloc((size_t)n);
    memset(layers, layer, (size_t)n);
    BulkSnap *s = snap_make(d, layers, n, NULL, 0, why, sizeof why);
    free(layers);
    return s;
}

static void apart(const char *folder) {
    static BulkDot d[BULK_FULL];
    static const uint32_t RGBA[] = {0xffd23cffU, 0x4fc3ffffU, 0xff5a5affU, 0x7dff6affU};
    for (int i = 0; i < BULK_FULL; i++) { /* 64 x 32, 16 UI units apart at the least zoom */
        d[i] = (BulkDot){
            .x = ((float)(i % 64) - 31.5F) * 118.6F,
            .z = ((float)(i / 64) - 15.5F) * 118.6F,
            .rgba = RGBA[i % 4]
        };
    }
    BulkSnap *s = made(d, BULK_FULL, 1);
    const BulkView v = view_of(BULK_VIEW_FULL, 1, 0, 0, 0.045F, 0);
    static const float SIZES[] = {2.0F / 3, 1, 4.0F / 3, 2}; /* 720p, 1080p, 1440p, 4K */
    for (int i = 0; i < 4; i++) {
        draw(s, &v, SIZES[i]);
        const int n = islands();
        check("2048 dots in the picture, each apart, from 720p to 4K", n == BULK_FULL);
        printf("%d x %d: %d separate dots\n", W, H, n);
    }
    int right = 0;
    const BulkXf f = bulk_xf(&v);
    for (int i = 0; i < BULK_FULL; i++) {
        float ui[2];
        bulk_project(&f, d[i].x, d[i].z, ui);
        const uint8_t *q = pixel(ui[0], ui[1]);
        right += q[2] == (d[i].rgba >> 24) && q[1] == ((d[i].rgba >> 16) & 255) && q[0] == ((d[i].rgba >> 8) & 255)
              && q[3] == 255;
    }
    check("each its category's colour at its place", right == BULK_FULL);
    save(folder, "2048-apart", 1);
    BulkView half = v;
    half.alpha = 0.5F;
    draw(s, &half, 1);
    check("the map's fade", abs(pixel(0.0675F * 118.6F, 0.0675F * 118.6F)[3] - 128) <= 1);
    snap_release(s);
}

static void edges(void) {
    const BulkDot d[] = {{.x = -6000, .z = -5000, .rgba = 0xffffffffU}, {.x = 6000, .z = 5000, .rgba = 0xffffffffU}};
    for (int layer = 0; layer < BULK_LAYERS; layer++) {
        BulkSnap *s = made(d, 2, layer);
        for (int i = 0; i < 2; i++) {
            const float side = i ? 1 : -1; /* the map's corner in the picture's corner */
            const BulkView v =
                view_of(BULK_VIEW_FULL, layer, side * (6000 - (960 / 0.84F)), side * (5000 - (540 / 0.84F)), 0.28F, 0);
            draw(s, &v, 1);
            check(
                "the map's corner: drawn in the picture's corner, on each layer",
                pixel(side * 958, side * -538)[3] == 255 && pixel(0 - side * 958, side * 538)[3] == 0
            );
        }
        snap_release(s);
    }
}

static void circle(const char *folder) {
    static BulkDot d[4000];
    for (int i = 0; i < 4000; i++) {
        d[i] = (BulkDot){.x = ((float)(i % 80) - 39.5F) * 12, .z = ((float)(i / 80) - 24.5F) * 19, .rgba = 0xff9b2fffU};
    }
    BulkSnap *s = made(d, 4000, 1);
    BulkView v = view_of(BULK_VIEW_MINI, 1, 0, 0, 0.28F, 33);
    draw(s, &v, 2);
    int out = 0;
    for (int y = 0; y < H; y++) {
        for (int x = 0; x < W; x++) {
            const float r = hypotf((float)x + 0.5F - ((float)W / 2), (float)y + 0.5F - ((float)H / 2)) / 2;
            out += r > 125.5F && px_of[(4 * ((y * W) + x)) + 3] != 0;
        }
    }
    check("nothing out of the minimap's circle", out == 0);
    check("32 marks at most, as many dots as the circle holds", p.n <= BULK_MINI && abs(p.visible - 374) < 20);
    printf("minimap: %d dots in view, %d marks, %d of them groups\n", p.visible, p.n, p.groups);
    save(folder, "minimap-groups", 1);
    v.layer = 0;
    draw(s, &v, 2);
    check("nothing to draw: all see-through", islands() == 0);
    snap_release(s);
}

/* ---- heights ---- */
/* how much of a pixel the chevron's own corners cover, looked at in 16 x 16 places (ui: from the dot's middle) */
static float covered(float x, float y, int way, float k) {
    int in = 0;
    for (int s = 0; s < 256; s++) {
        const float px = x + (((float)(s % 16) + 0.5F) / 16 - 0.5F) / k;
        const float py = (y + (((float)(s / 16) + 0.5F) / 16 - 0.5F) / k) * (float)way;
        int inside = 0;
        for (int i = 0, j = ZN_CHEVRON_POINTS - 1; i < ZN_CHEVRON_POINTS; j = i++) {
            const float *a = ZN_CHEVRON[i];
            const float *b = ZN_CHEVRON[j];
            if ((a[1] > py) != (b[1] > py) && px < ((b[0] - a[0]) * (py - a[1]) / (b[1] - a[1])) + a[0]) {
                inside = !inside;
            }
        }
        in += inside;
    }
    return (float)in / 256;
}

static void chevrons(const char *folder) {
    static const float K[] = {1, 4.0F / 3, 2, 3};
    static const float Y[2] = {80, 120};
    static const uint32_t FILL[2] = {0xffd23cffU, 0x1f3fbfffU}; /* a light dot, a dark one */
    BulkDot d[2];
    for (int i = 0; i < 2; i++) {
        d[i] = (BulkDot){.x = (float)i * 100 - 50, .rgba = FILL[i], .y = Y[i], .tall = 1};
    }
    BulkSnap *s = made(d, 2, 1);
    for (int view = BULK_VIEW_FULL; view <= BULK_VIEW_MINI; view++) {
        for (int k = 0; k < 4; k++) {
            BulkView v = view_of(view, 1, 0, 0, 0.2F, 0);
            v.player_known = 1;
            v.player_y = 100;
            draw(s, &v, K[k]);
            const BulkXf f = bulk_xf(&v);
            double off = 0;
            double all = 0;
            for (int i = 0; i < 2; i++) {
                float at[2];
                bulk_project(&f, d[i].x, 0, at);
                at[0] -= f.mid[0];
                at[1] -= f.mid[1];
                const int cx = (int)((float)W / 2 + (at[0] * K[k]));
                const int cy = (int)((float)H / 2 - (at[1] * K[k]));
                for (int y = cy - (int)(7 * K[k]); y <= cy + (int)(7 * K[k]); y++) {
                    for (int x = cx - (int)(7 * K[k]); x <= cx + (int)(7 * K[k]); x++) {
                        const float ux = (((float)x + 0.5F - ((float)W / 2)) / K[k]) - at[0];
                        const float uy = ((((float)H / 2) - ((float)y + 0.5F)) / K[k]) - at[1];
                        if (hypotf(ux, uy) > 5.9F) {
                            continue; /* (its ring) */
                        }
                        const float want = covered(ux, uy, i ? 1 : -1, K[k]);
                        const uint8_t *q = px_of + (4 * (((size_t)y * (size_t)W) + (size_t)x));
                        const float base = (float)((FILL[i] >> 16) & 255); /* its green: to black, to white */
                        const float got = i ? ((float)q[1] - base) / (255 - base) : 1 - ((float)q[1] / base);
                        off += (double)fabsf(got - want);
                        all += (double)want;
                    }
                }
            }
            check("the chevron's own shape, down on the light dot in black, up on the dark one in white", off / all < 0.12);
        }
    }
    snap_release(s);

    /* a picture of each case: below, above, level, not known, groups below, above, both; and at the edges */
    static BulkDot many[300];
    int n = 0;
    for (int i = 0; i < 4; i++) {
        many[n++] = (BulkDot){
            .x = (float)i * 45 - 70,
            .z = 60,
            .rgba = i % 2 ? 0x4fc3ffffU : 0xffd23cffU,
            .y = i == 0 ? 80 : i == 1 ? 120 : 101,
            .tall = i != 3
        };
    }
    for (int h = 0; h < 3; h++) {
        for (int i = 0; i < 60; i++) {
            many[n++] = (BulkDot){
                .x = ((float)h * 128) - 64 + ((float)(i % 8) * 3),
                .z = -64 + ((float)(i / 8) * 3),
                .rgba = 0xff9b2fffU,
                .y = h == 0 ? 60 : h == 1 ? 140 : (float)(i % 2) * 200,
                .tall = 1
            };
        }
    }
    s = made(many, n, 1);
    BulkView v = view_of(BULK_VIEW_MINI, 1, 0, 0, 0.2F, 0);
    v.player_known = 1;
    v.player_y = 100;
    draw(s, &v, 3);
    check("dots with a chevron and without, and groups", p.n == 7 && p.up == 2 && p.down == 2);
    save(folder, "heights-minimap", 1);
    int out = 0;
    for (int y = 0; y < H; y++) {
        for (int x = 0; x < W; x++) {
            const float r = hypotf((float)x + 0.5F - ((float)W / 2), (float)y + 0.5F - ((float)H / 2)) / 3;
            out += r > 125.5F && px_of[(4 * ((y * W) + x)) + 3] != 0;
        }
    }
    check("chevrons cut by the minimap's circle", out == 0);
    snap_release(s);
}

/* ---- routes ---- */
static BulkSnap *way(const float (*at)[2], int n, float width, int dashed) {
    static BulkPoint pt[4096];
    char why[200];
    for (int i = 0; i < n; i++) {
        pt[i] = (BulkPoint){.x = at[i][0], .z = at[i][1]};
    }
    const BulkRoute r = {.count = n, .layer = 1, .rgba = 0x4fc3ffffU, .width = width, .dashed = dashed};
    BulkSnap *s = snap_make_any(NULL, NULL, 0, NULL, 0, &r, 1, pt, why, sizeof why);
    check(why, s != NULL);
    return s;
}

static void lines(const char *folder) {
    static float at[2000][2];
    /* a zigzag with sharp corners, half faded: were a joint laid twice it would be darker there */
    for (int i = 0; i < 9; i++) {
        at[i][0] = (float)i * 60 - 240;
        at[i][1] = i % 2 ? 90 : -90;
    }
    BulkSnap *s = way(at, 9, 14, 0);
    BulkView v = view_of(BULK_VIEW_FULL, 1, 0, 0, 0.6F, 0);
    v.alpha = 0.5F;
    draw(s, &v, 1);
    int most = 0;
    int filled = 0;
    for (int i = 0; i < W * H; i++) {
        most = px_of[(4 * i) + 3] > most ? px_of[(4 * i) + 3] : most;
        filled += px_of[(4 * i) + 3] > 100;
    }
    for (int i = 0; i < W * H && most > 129; i++) {
        if (px_of[(4 * i) + 3] > 129) {
            printf("  laid twice: %d %d, %d\n", i % W, i / W, px_of[(4 * i) + 3]);
        }
    }
    check("no joint laid twice", most <= 129);
    const float length = 8 * hypotf(60, 180) * 1.8F;
    check("as wide as asked, its dark rim with it", fabsf(((float)filled / length) - 16.4F) < 1.2F);
    check("open: its ends not joined, its corners not filled", pixel(0, 0)[3] == 0 || islands() == 1);
    const BulkXf f = bulk_xf(&v);
    float ui[2];
    bulk_project(&f, 0, -90, ui); /* between the first place and the last, straight across: nothing */
    check("not closed", pixel(ui[0], ui[1] + 20)[3] == 0);
    v.alpha = 1;
    draw(s, &v, 1.5F);
    save(folder, "route-solid", 1);
    snap_release(s);

    /* dashes: apart from each other, 0.6 of the way laid, the same after a pan, over a route of many short pieces */
    for (int i = 0; i < 2000; i++) {
        at[i][0] = (float)i - 1000;
        at[i][1] = 100 * sinf((float)i / 160);
    }
    s = way(at, 2000, 6, 1);
    v = view_of(BULK_VIEW_FULL, 1, 0, 0, 0.3F, 0);
    draw(s, &v, 2);
    const int dashes = islands();
    float whole_way = 0;
    for (int i = 1; i < 2000; i++) {
        whole_way += hypotf(at[i][0] - at[i - 1][0], at[i][1] - at[i - 1][1]);
    }
    check("each dash apart, by its power of two (32 m here)", abs(dashes - (int)ceilf(whole_way / 32)) <= 1);
    save(folder, "route-dashed", 1);
    int laid = 0;
    int asked = 0;
    float along = 0;
    const BulkXf g = bulk_xf(&v);
    for (int i = 1; i < 2000; i++) {
        along += hypotf(at[i][0] - at[i - 1][0], at[i][1] - at[i - 1][1]);
        const float phase = fmodf(along, 32) / 32;
        if (fabsf(phase - 0.6F) < 0.08F || phase < 0.08F || phase > 0.92F) {
            continue; /* (a dash's end) */
        }
        bulk_project(&g, at[i][0], at[i][1], ui);
        laid += (pixel(ui[0], ui[1])[3] > 200) == (phase < 0.6F);
        asked++;
    }
    check("a dash where the way is in one, a gap where not", asked > 1000 && laid >= asked - 2);
    printf("a dashed route: %d dashes, %d of %d places as they should be\n", dashes, laid, asked);
    v = view_of(BULK_VIEW_MINI, 1, 300, 0, 0.3F, 40);
    draw(s, &v, 3);
    int out = 0;
    for (int y = 0; y < H; y++) {
        for (int x = 0; x < W; x++) {
            const float r = hypotf((float)x + 0.5F - ((float)W / 2), (float)y + 0.5F - ((float)H / 2)) / 3;
            out += r > 125.5F && px_of[(4 * ((y * W) + x)) + 3] != 0;
        }
    }
    check("a route cut by the minimap's circle, and there", out == 0 && islands() > 2);
    save(folder, "route-minimap", 1);
    snap_release(s);
}

/* the tooltip in the map's corners: its box drawn where bulk_tip_place says, whole, its letters in it */
static void tooltips(const char *folder) {
    static const char *const TEXTS[] = {
        "Kochtopf",
        "Pilz",
        "\u00d7 123",
        "Heißer Pilz 🍄",
        "Ein sehr langer Name, der nicht in einen Kasten passt und deshalb mit Punkten endet, wie es sich gehört"
    };
    const BulkDot d[] = {
        {.x = -5990, .z = -4990, .rgba = 0xffd23cffU},
        {.x = 5990, .z = -4990, .rgba = 0xffd23cffU},
        {.x = -5990, .z = 4990, .rgba = 0xffd23cffU},
        {.x = 5990, .z = 4990, .rgba = 0xffd23cffU},
        {.x = 0, .z = 0, .rgba = 0xffd23cffU}
    };
    BulkSnap *s = made(d, 5, 1);
    for (int i = 0; i < 5; i++) {
        const float scale = 0.28F;
        const float hold_x = d[i].x == 0 ? 0 : copysignf(6000 - (960 / scale / 3), d[i].x);
        const float hold_z = d[i].z == 0 ? 0 : copysignf(5000 - (540 / scale / 3), d[i].z);
        const BulkView v = view_of(BULK_VIEW_FULL, 1, hold_x, hold_z, scale, 0);
        BulkHover h = {.on = 1, .mark = {.x = d[i].x, .z = d[i].z, .radius = 6.5F, .count = 1}};
        const BulkXf f = bulk_xf(&v);
        float size[2];
        float mid[2];
        bulk_project(&f, d[i].x, d[i].z, h.ui);
        draw_tip_text(TEXTS[i], 1.5F, size);
        bulk_tip_place(&v, &h, size, mid);
        tip = mid;
        draw(s, &v, 1.5F);
        tip = NULL;
        int lit = 0;
        int stray = 0;
        for (int y = 0; y < H; y++) {
            for (int x = 0; x < W; x++) {
                const uint8_t *q = px_of + (4 * ((size_t)y * (size_t)W + (size_t)x));
                const float ux = (((float)x + 0.5F) / 1.5F) - 960;
                const float uy = 540 - (((float)y + 0.5F) / 1.5F);
                const int in = fabsf(ux - mid[0]) <= (size[0] / 2) + 1 && fabsf(uy - mid[1]) <= (size[1] / 2) + 1;
                const int on_dot = hypotf(ux - h.ui[0], uy - h.ui[1]) < 8;
                lit += in && q[0] > 200 && q[1] > 200 && q[2] > 200;
                stray += !in && !on_dot && q[3] != 0;
            }
        }
        check("a tooltip: letters in its box", lit > 60);
        check("nothing out of it but the mark", stray == 0);
        check("a long name cut to the box", size[0] <= 484.5F && (i < 4 || size[0] > 400));
        check("its side by the text", i || (size[0] > 80 && size[0] < 140));
        char name[32];
        snprintf(name, sizeof name, "tooltip-%d", i);
        save(folder, name, 1);
    }
    snap_release(s);
}

/* what picking, the search under the cursor and the box's place allocate, over many views (Apple's malloc_logger) */
extern void (*malloc_logger)(uint32_t type, uintptr_t a, uintptr_t b, uintptr_t c, uintptr_t result, uint32_t skip);
static pthread_t watched;
static int allocations;

static void seen(uint32_t type, uintptr_t a, uintptr_t b, uintptr_t c, uintptr_t result, uint32_t skip) {
    (void)a;
    (void)b;
    (void)c;
    (void)result;
    (void)skip;
    allocations += (type & 2) && pthread_equal(pthread_self(), watched);
}

static void nothing_allocated(void) {
    static BulkDot d[7000];
    for (int i = 0; i < 7000; i++) {
        d[i] = (BulkDot){
            .x = (float)((i * 7919) % 11800) - 5900,
            .z = (float)((i * 6011) % 7400) - 3700,
            .rgba = 0xffU,
            .label = 1
        };
    }
    BulkSnap *s = made(d, 7000, 1);
    for (int i = 0; i < 7000; i++) {
        s->dot[i].label = 1; /* (any: no text is asked for) */
    }
    BulkHover h = {0};
    int groups = 0;
    int tips = 0;
    watched = pthread_self();
    malloc_logger = seen;
    void *volatile one = malloc(16); /* (not to be left out by the compiler) */
    free(one);
    const int counted = allocations;
    for (int i = 0; i < 2000; i++) {
        BulkView v = view_of(
            i % 5 ? BULK_VIEW_FULL : BULK_VIEW_MINI,
            1,
            (float)(i % 900),
            0,
            0.045F + ((float)(i % 50) * 0.002F),
            0
        );
        const float size[2] = {90, 32};
        float mid[2];
        v.pointing = 1;
        v.cursor[0] = (float)i;
        bulk_pick(s, &v, &p);
        (void)bulk_hover(&p, s->serial, &v, 6, 4, &h);
        bulk_tip_place(&v, &h, size, mid);
        groups += p.groups;
        tips += h.on;
    }
    malloc_logger = NULL;
    check("the counter counts", counted == 1);
    check(
        "2000 views picked, grouped and pointed at: nothing allocated",
        allocations == counted && groups > 1000 && tips > 100
    );
    snap_release(s);
}

int main(int argc, char **argv) {
    @autoreleasepool {
        char why[300] = "";
        if (argc < 2 || !draw_init(MTLCreateSystemDefaultDevice(), why, sizeof why)) {
            printf("no drawing: %s\n", why);
            return 1;
        }
        apart(argv[1]);
        edges();
        circle(argv[1]);
        chevrons(argv[1]);
        lines(argv[1]);
        tooltips(argv[1]);
        nothing_allocated();
        for (int i = 2; i < argc; i++) {
            BulkSnap *s = snap_load(argv[i], why, sizeof why);
            if (!s) {
                printf("%s\n", why);
                return 1;
            }
            NSString *name = [@(argv[i]) lastPathComponent].stringByDeletingPathExtension;
            for (int layer = 0; layer < BULK_LAYERS; layer++) {
                const BulkView v = view_of(BULK_VIEW_FULL, layer, 0, 0, 0.045F, 0);
                draw(s, &v, 1.5F);
                printf(
                    "%s layer %d: %d in view, %d dots, %d groups\n",
                    name.UTF8String,
                    layer,
                    p.visible,
                    p.n - p.groups,
                    p.groups
                );
                save(argv[1], [name stringByAppendingFormat:@"-%d", layer].UTF8String, 1);
                for (int k = 0; k < p.n && layer == 1; k += p.n - 1) { /* the first mark's tooltip, the last's */
                    BulkHover h = {0};
                    BulkView at = v;
                    float size[2];
                    float mid[2];
                    char text[BULK_LABEL + 1];
                    at.pointing = 1;
                    at.cursor[0] = p.mark[k].x;
                    at.cursor[1] = 0 - p.mark[k].z;
                    if (!bulk_hover(&p, s->serial, &at, 6, 4, &h)) {
                        break;
                    }
                    snprintf(text, sizeof text, "\u00d7 %u", h.mark.count);
                    draw_tip_text(h.mark.count > 1 ? text : snap_label(s, h.mark.label), 1.5F, size);
                    bulk_tip_place(&at, &h, size, mid);
                    tip = mid;
                    draw(s, &v, 1.5F);
                    tip = NULL;
                    save(argv[1], [name stringByAppendingFormat:@"-%d-tooltip-%d", layer, k > 0].UTF8String, 1);
                }
            }
            snap_release(s);
        }
        printf("bulk pictures: %s\n", failures ? "FAILED" : "ok");
        return failures != 0;
    }
}
