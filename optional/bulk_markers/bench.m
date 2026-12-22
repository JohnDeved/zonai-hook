/* What a frame of moving map costs, the way the loader draws marks now against this library's, off screen:
     today:  every dot a mark of a set: its place projected, the set copied (rt/marks_rt.m), a CAShapeLayer a dot by the
             loader's renderer (renderer/map.m, linked as it is), the tree drawn by Core Animation's own renderer
             (CARenderer: as the window server draws it, into a texture)
     bulk:   select.c and draw.m as they are, into a texture, then that texture laid over a picture of that size (the
             window server's part)
   Each frame a new view (a zoom from the whole map to the closest and back; a pan over the whole map with every dot in
   the picture), 60 a second as the game asks (so the GPU's clock is that of play, not of a race). cpu: this process's
   work a frame till the GPU has it; all: till the picture is finished. The SDK takes 64 marks and the loader 256
   today: "today" with more is what it would cost with those limits raised.
   ONLY_REAL=1: beside 64 pins of other mods, before, with and after the batch; and the batch files, each layer, both
   ways (today's draws 2048 at most and leaves the rest out), once round the map's edge too.
   Then the same with labels: the cursor led over the marks, the tooltip with it (ONLY_LABELS=1: that alone).
     bench <seconds a run> <pixels high> [batch file ...] */
#include "bulk.h"
#include "renderer/map.h"

#import <AppKit/AppKit.h>

#include <math.h>
#include <stdlib.h>
#include <unistd.h>

const ZNHost *zn_host;
static id<MTLDevice> gpu;
static id<MTLCommandQueue> queue; /* the window server's stand-in */
static id<MTLTexture> picture, ours;
static id<MTLRenderPipelineState> lay_over;
static float px;
static int frames_a_run;
static double hover_us; /* the last frame's search for the mark under the cursor */
static int tips, texts; /* frames with a tooltip, texts laid out */

typedef struct {
    double cpu, all, gpu;
} Cost;

static double ms(void) {
    return (double)zn_now_ns() / 1e6;
}

static BulkView view_at(const char *scene, int i, int n, int layer) {
    const float u = (float)i / (float)n;
    BulkView v = {.view = BULK_VIEW_FULL, .layer = layer, .scale = 0.045F, .alpha = 1};
    if (strcmp(scene, "zoom") == 0) {
        const float in = 0.5F - (0.5F * cosf(u * 2 * (float)M_PI));
        v.scale = 0.045F * powf(1 / 0.045F, in);
        v.centre[0] = 700 * in;
        v.centre[1] = 300 * in;
    } else {
        v.centre[0] = 900 * sinf(u * 6 * (float)M_PI);
        v.centre[1] = 200 * cosf(u * 4 * (float)M_PI);
    }
    if (strcmp(scene, "edge") == 0) { /* once round the map, its edge through the picture's middle, near and far */
        const float turn = u * 2 * (float)M_PI;
        const float to = fmaxf(fabsf(cosf(turn)), fabsf(sinf(turn)));
        v.scale = 0.15F + (0.13F * sinf(u * 8 * (float)M_PI));
        v.centre[0] = 6000 * cosf(turn) / to;
        v.centre[1] = 5000 * sinf(turn) / to;
    }
    if (strcmp(scene, "point") == 0) { /* the cursor across the marks, the map panned with it */
        v.pointing = 1;
        v.cursor[0] = 5000 * sinf(u * 10 * (float)M_PI);
        v.cursor[1] = 3000 * sinf(u * 14 * (float)M_PI);
    }
    return v;
}

/* ---- as the loader draws marks today ---- */
static CALayer *root;
static CARenderer *server;

static Cost today(const BulkSnap *s, const BulkView *v) {
    static ZNShapeMark marks[BULK_FULL];
    static float xy[BULK_FULL * 2];
    const double start = ms();
    const BulkXf f = bulk_xf(v);
    int n = 0;
    for (int i = s->first[v->layer]; i < s->first[v->layer + 1] && n < BULK_FULL; i++) {
        float ui[2];
        bulk_project(&f, s->dot[i].x, s->dot[i].z, ui);
        if (fabsf(ui[0]) <= 960 && fabsf(ui[1]) <= 540) {
            memcpy(&xy[2 * n], ui, sizeof ui);
            marks[n] = (ZNShapeMark){
                .fill = s->dot[i].rgba,
                .line = 0x000000b0U,
                .size = 10,
                .first = (uint16_t)n,
                .count = 1
            };
            n++;
        }
    }
    ZNShapeMark *own = malloc(sizeof *own * (size_t)(n ? n : 1)); /* the runtime's copy */
    float *own_xy = malloc(sizeof *own_xy * 2 * (size_t)(n ? n : 1));
    memcpy(own, marks, sizeof *own * (size_t)n);
    memcpy(own_xy, xy, sizeof *own_xy * 2 * (size_t)n);
    const ZNMarkSet set = {.marks = own, .xy = own_xy, .n = n, .points = n, .alpha = 1};
    @autoreleasepool {
        [CATransaction begin];
        [CATransaction setDisableActions:YES];
        root.sublayers = @[ zn_map_builtin.draw(&set, root.bounds.size) ];
        [CATransaction commit];
        [CATransaction flush];
        [server beginFrameAtTime:CACurrentMediaTime() timeStamp:NULL];
        [server addUpdateRect:root.bounds];
        [server render];
        [server endFrame];
    }
    free(own);
    free(own_xy);
    const double given = ms();
    id<MTLCommandBuffer> after = [queue commandBuffer]; /* done once all before it is */
    [after commit];
    [after waitUntilCompleted];
    return (Cost){given - start, ms() - start, 0};
}

/* ---- this library's ---- */
static Cost bulk(const BulkSnap *s, const BulkView *v) {
    static BulkPick p;
    const double start = ms();
    bulk_pick(s, v, &p);
    static BulkHover h;
    static float size[2];
    float tip[2] = {0};
    const double before = ms();
    const int other = bulk_hover(&p, s->serial, v, 6, 4, &h);
    hover_us = (ms() - before) * 1e3;
    if (h.on) {
        if (other) { /* (bulk_markers.m's say_tip) */
            char text[32];
            snprintf(text, sizeof text, "\u00d7 %u", h.mark.count);
            draw_tip_text(h.mark.count > 1 ? text : snap_label(s, h.mark.label), px, size);
            texts++;
        }
        bulk_tip_place(v, &h, size, tip);
        tips++;
    }
    id<MTLCommandBuffer> cb = draw_begin();
    draw_marks(cb, ours, &p, v, px, h.on ? tip : NULL);
    draw_end(cb, nil);
    const double given = ms();
    [cb waitUntilScheduled];
    id<MTLCommandBuffer> over = [queue commandBuffer];
    MTLRenderPassDescriptor *pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = picture;
    pass.colorAttachments[0].loadAction = MTLLoadActionLoad;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    [cb waitUntilCompleted];
    id<MTLRenderCommandEncoder> e = [over renderCommandEncoderWithDescriptor:pass];
    [e setRenderPipelineState:lay_over];
    [e setFragmentTexture:ours atIndex:0];
    [e drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4];
    [e endEncoding];
    [over commit];
    [over waitUntilCompleted];
    const double done = ms();
    return (
        Cost
    ){given - start, done - start, ((cb.GPUEndTime - cb.GPUStartTime) + (over.GPUEndTime - over.GPUStartTime)) * 1e3};
}

/* ---- beside other mods' pins: 64, the SDK's most, drawn the loader's way in the same frame ---- */
static const BulkSnap *others;

static Cost others_alone(const BulkSnap *s, const BulkView *v) {
    (void)s;
    return today(others, v);
}

static Cost others_and_bulk(const BulkSnap *s, const BulkView *v) {
    const Cost a = today(others, v);
    const Cost b = bulk(s, v);
    return (Cost){a.cpu + b.cpu, a.all + b.all, b.gpu};
}

/* ---- a run ---- */
static int by_size(const void *a, const void *b) {
    const double x = *(const double *)a;
    const double y = *(const double *)b;
    return (x > y) - (x < y);
}

static void
run(const char *name,
    const char *scene,
    const BulkSnap *s,
    int layer,
    Cost (*one)(const BulkSnap *, const BulkView *)) {
    const int n = frames_a_run;
    double *cpu = malloc(sizeof *cpu * (size_t)n);
    double *all = malloc(sizeof *all * (size_t)n);
    double *hover = malloc(sizeof *hover * (size_t)n);
    double gpu_sum = 0;
    tips = texts = 0;
    int late = 0;
    double next = ms();
    for (int i = -20; i < n; i++) { /* the first ones warm up */
        @autoreleasepool {
            const BulkView v = view_at(scene, i < 0 ? 0 : i, n, layer);
            const Cost c = one(s, &v);
            if (i >= 0) {
                cpu[i] = c.cpu;
                all[i] = c.all;
                hover[i] = hover_us;
                gpu_sum += c.gpu;
                late += c.all > 1000.0 / 60;
            }
        }
        next += 1000.0 / 60;
        const double rest = next - ms();
        if (rest > 0) {
            usleep((useconds_t)(rest * 1000));
        } else {
            next = ms();
        }
    }
    qsort(cpu, (size_t)n, sizeof *cpu, by_size);
    qsort(all, (size_t)n, sizeof *all, by_size);
    printf(
        "%-22s %-5s %6d | %7.3f %7.3f %7.3f | %7.3f %7.3f %7.3f %7.3f | ",
        name,
        scene,
        s->first[layer + 1] - s->first[layer],
        cpu[n / 2],
        cpu[n * 95 / 100],
        cpu[n * 99 / 100],
        all[n / 2],
        all[n * 95 / 100],
        all[n * 99 / 100],
        all[n - 1]
    );
    if (gpu_sum > 0) {
        printf("%6.3f | ", gpu_sum / n);
    } else {
        printf("     - | ");
    }
    printf("%5.1f%%\n", 100.0 * late / n);
    if (strcmp(scene, "point") == 0) {
        qsort(hover, (size_t)n, sizeof *hover, by_size);
        printf(
            "    the mark under the cursor: p50 %.1f us, p99 %.1f us; %d frames with a tooltip, %d texts laid out\n",
            hover[n / 2],
            hover[n * 99 / 100],
            tips,
            texts
        );
    }
    fflush(stdout);
    free(hover);
    free(cpu);
    free(all);
}

/* the picture's pixels that are not black, of a frame drawn on black: both ways must have painted */
static long painted(const BulkSnap *s, Cost (*one)(const BulkSnap *, const BulkView *)) {
    const BulkView v = view_at("pan", 0, 1, 1);
    const NSUInteger wide = picture.width;
    const NSUInteger high = picture.height;
    MTLRenderPassDescriptor *black = [MTLRenderPassDescriptor renderPassDescriptor];
    black.colorAttachments[0].texture = picture;
    black.colorAttachments[0].loadAction = MTLLoadActionClear;
    id<MTLCommandBuffer> cb = [queue commandBuffer];
    [[cb renderCommandEncoderWithDescriptor:black] endEncoding];
    [cb commit];
    (void)one(s, &v);
    id<MTLBuffer> out = [gpu newBufferWithLength:wide * high * 4 options:MTLResourceStorageModeShared];
    cb = [queue commandBuffer];
    id<MTLBlitCommandEncoder> e = [cb blitCommandEncoder];
    [e copyFromTexture:picture
                     sourceSlice:0
                     sourceLevel:0
                    sourceOrigin:MTLOriginMake(0, 0, 0)
                      sourceSize:MTLSizeMake(wide, high, 1)
                        toBuffer:out
               destinationOffset:0
          destinationBytesPerRow:wide * 4
        destinationBytesPerImage:wide * high * 4];
    [e endEncoding];
    [cb commit];
    [cb waitUntilCompleted];
    const uint8_t *b = out.contents;
    long n = 0;
    for (NSUInteger i = 0; i < wide * high; i++) {
        n += b[4 * i] > 60 || b[(4 * i) + 1] > 60 || b[(4 * i) + 2] > 60;
    }
    return n;
}

/* n dots over the whole map, every one in the picture while it is zoomed out and panned */
static BulkSnap *spread(int n, int names) { /* names: 0 no labels, else so many texts */
    static const uint32_t RGBA[] = {0xffd23cffU, 0x4fc3ffffU, 0xff5a5affU, 0x7dff6affU};
    char why[200];
    BulkLabels labels = {0};
    uint32_t seed = 11;
    BulkDot *d = malloc(sizeof *d * (size_t)n);
    uint8_t *layer = malloc((size_t)n);
    for (int i = 0; i < n; i++) {
        const uint32_t a = (seed = (seed * 1664525U) + 1013904223U) >> 8;
        const uint32_t b = (seed = (seed * 1664525U) + 1013904223U) >> 8;
        d[i] = (BulkDot){
            .x = ((float)a / 16777215.0F * 11800) - 5900,
            .z = ((float)b / 16777215.0F * 7400) - 3700,
            .rgba = RGBA[i % 4]
        };
        layer[i] = 1;
        char text[40];
        snprintf(text, sizeof text, names == 2 ? "%s" : "%s %d", i % 2 ? "Kochtopf" : "Pilz", i % (names ? names : 1));
        d[i].label = names ? labels_add(&labels, text, strlen(text)) : 0;
    }
    BulkSnap *s = snap_make(d, layer, n, labels.text, labels.bytes, why, sizeof why);
    labels_free(&labels);
    free(d);
    free(layer);
    return s;
}

static id<MTLTexture> texture(int wide, int high) {
    MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                                 width:(NSUInteger)wide
                                                                                height:(NSUInteger)high
                                                                             mipmapped:NO];
    d.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    d.storageMode = MTLStorageModePrivate;
    return [gpu newTextureWithDescriptor:d];
}

static int set_up(int high) {
    char why[300] = "";
    NSError *e = nil;
    const int wide = high * 16 / 9;
    gpu = MTLCreateSystemDefaultDevice();
    px = (float)high / 1080;
    if (!gpu || !draw_init(gpu, why, sizeof why)) {
        printf("%s\n", why);
        return 0;
    }
    queue = [gpu newCommandQueue];
    picture = texture(wide, high);
    ours = texture(wide, high);
    id<MTLLibrary> lib =
        [gpu newLibraryWithSource:@"#include <metal_stdlib>\nusing namespace metal;"
                                   "struct O { float4 at [[position]]; float2 uv; };"
                                   "vertex O v(uint i [[vertex_id]]) { float2 c = float2(i & 1, i >> 1);"
                                   "  return {float4(c * 2 - 1, 0, 1), float2(c.x, 1 - c.y)}; }"
                                   "fragment float4 f(O o [[stage_in]], texture2d<float> t [[texture(0)]]) {"
                                   "  return t.sample(sampler(filter::linear), o.uv); }"
                          options:nil
                            error:&e];
    MTLRenderPipelineDescriptor *d = [MTLRenderPipelineDescriptor new];
    d.vertexFunction = [lib newFunctionWithName:@"v"];
    d.fragmentFunction = [lib newFunctionWithName:@"f"];
    d.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
    d.colorAttachments[0].blendingEnabled = YES;
    d.colorAttachments[0].sourceRGBBlendFactor = MTLBlendFactorOne;
    d.colorAttachments[0].destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
    lay_over = [gpu newRenderPipelineStateWithDescriptor:d error:&e];
    root = [CALayer layer];
    root.bounds = CGRectMake(0, 0, wide, high);
    root.anchorPoint = CGPointZero;
    server = [CARenderer rendererWithMTLTexture:picture options:@{kCARendererMetalCommandQueue : queue}];
    server.layer = root;
    server.bounds = root.bounds;
    return lay_over && server;
}

int main(int argc, char **argv) {
    @autoreleasepool {
        if (argc < 3 || !set_up(atoi(argv[2]))) {
            return 2;
        }
        frames_a_run = (int)(atof(argv[1]) * 60);
        printf(
            "%s, %d x %s, %d frames a run at 60 a second, ms\n",
            gpu.name.UTF8String,
            atoi(argv[2]) * 16 / 9,
            argv[2],
            frames_a_run
        );
        printf(
            "%-22s %-5s %6s | %7s %7s %7s | %7s %7s %7s %7s | %6s | over 16.7\n",
            "",
            "",
            "dots",
            "cpu p50",
            "p95",
            "p99",
            "all p50",
            "p95",
            "p99",
            "most",
            "gpu"
        );
        if (getenv("ONLY_REAL")) {
            BulkSnap *pins = spread(64, 0);
            BulkSnap *most = spread(BULK_FULL, 0);
            static const char *const MOVES[] = {"zoom", "pan", "edge"};
            others = pins;
            for (int k = 0; k < 3; k++) {
                run("64 pins, before", MOVES[k], most, 1, others_alone);
                run("64 pins + bulk", MOVES[k], most, 1, others_and_bulk);
                run("64 pins, bulk cleared", MOVES[k], most, 1, others_alone);
            }
            snap_release(pins);
            snap_release(most);
            for (int i = 3; i < argc; i++) {
                char why[300] = "";
                BulkSnap *s = snap_load(argv[i], why, sizeof why);
                if (!s) {
                    printf("%s\n", why);
                    return 1;
                }
                const char *file = strrchr(argv[i], '/') + 1;
                for (int k = 0; k < 3; k++) {
                    for (int layer = 0; layer < BULK_LAYERS; layer++) {
                        static const char *const LAYERS[] = {"sky", "surface", "depths"};
                        char name[64];
                        snprintf(name, sizeof name, "today %.3s %s", file, LAYERS[layer]);
                        run(name, MOVES[k], s, layer, today);
                        snprintf(name, sizeof name, "bulk  %.3s %s", file, LAYERS[layer]);
                        run(name, MOVES[k], s, layer, bulk);
                    }
                }
                snap_release(s);
            }
            return 0;
        }
        BulkSnap *some = spread(BULK_FULL, 0);
        const long a = painted(some, today);
        const long b = painted(some, bulk);
        printf("2048 dots, pixels painted: today %ld, bulk %ld\n", a, b);
        snap_release(some);
        if (a < 1000 || b < 1000) {
            return 1;
        }
        static const int NAMES[] = {0, 2, BULK_FULL}; /* what labels and the tooltip add, at 2048 */
        for (int i = 0; i < 3; i++) {
            BulkSnap *named = spread(BULK_FULL, NAMES[i]);
            run(i == 0 ? "bulk, no labels" : i == 1 ? "bulk, 2 labels" : "bulk, 2048 labels", "point", named, 1, bulk);
            snap_release(named);
        }
        if (getenv("ONLY_LABELS")) {
            return 0;
        }
        static const char *const SCENES[] = {"zoom", "pan"};
        for (int k = 0; k < 2; k++) {
            static const int DOTS[] = {0, 64, 256, 1024, 2048};
            for (size_t i = 1; i < sizeof DOTS / sizeof DOTS[0]; i++) {
                BulkSnap *s = spread(DOTS[i], 0);
                run(DOTS[i] <= 64    ? "today"
                    : DOTS[i] <= 256 ? "today (loader's most)"
                                     : "today, limits raised",
                    SCENES[k],
                    s,
                    1,
                    today);
                snap_release(s);
            }
            for (size_t i = 1; i < sizeof DOTS / sizeof DOTS[0]; i++) {
                BulkSnap *s = spread(DOTS[i], 0);
                run("bulk", SCENES[k], s, 1, bulk);
                snap_release(s);
            }
            BulkSnap *many = spread(100000, 0);
            run("bulk, grouped", SCENES[k], many, 1, bulk);
            snap_release(many);
        }
        for (int i = 3; i < argc; i++) {
            char why[300];
            BulkSnap *s = snap_load(argv[i], why, sizeof why);
            for (int k = 0; s && k < 2; k++) {
                for (int layer = 0; layer < BULK_LAYERS; layer++) {
                    char name[64];
                    snprintf(
                        name,
                        sizeof name,
                        "bulk %s, layer %d",
                        [@(argv[i]) lastPathComponent].stringByDeletingPathExtension.UTF8String,
                        layer
                    );
                    if (s->first[layer + 1] - s->first[layer] > 100) {
                        run(name, SCENES[k], s, layer, bulk);
                    }
                }
            }
            snap_release(s);
        }
        return 0;
    }
}
