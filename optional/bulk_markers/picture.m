/* The marks drawn into the game's own picture, in the very frame that shows the map so; nothing of ours is presented
   on its own, so nothing can trail. One picture, by thread:
   - the game's main thread ends its draw (nvnCommandBufferEndRecording on the framework's own command buffer, the last
     thing before the picture is handed over: main+0x2db598): the map's view is read with the matrix the map's icons
     were just drawn with, and kept (frames.c). The game's calc, which moves the map on, has not begun;
   - the game's thread that hands the picture over (nvnQueuePresentTexture; the main thread waits for it at its frame's
     end): the kept view goes under the number the port gives that picture;
   - the port's present thread copies a picture into the window's drawable and says so to its queue (signalDrawable:):
     before that goes on, one render pass of ours on the same drawable, committed to the same queue, with the marks by
     that picture's own view. Which picture: the port's counters (frames.c), checked afterwards against the times the
     port keeps by the same numbers.
   What a drawing needs that takes time (which marks, the counts' digits, the tooltip's text) is made on the library's
   own thread as the draw ends, some milliseconds before its picture is shown. If it is not ready then, the last ones
   made are drawn, by this picture's matrix all the same: never out of place, at most a mark at the edge a frame late.
   How it gets in, only while a batch is in: two entries of the port's NVN table (nvn_slot, which its own profiling
   swaps so too) and the queue class's signalDrawable:. No code is patched, no hook space used, nothing written in the
   game; picture_off puts all three back. */
#include "bulk.h"

#import <ImageIO/ImageIO.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include <math.h>
#import <objc/runtime.h>
#include <os/lock.h>
#include <pthread.h>
#include <stdlib.h>
#include <sys/stat.h>

/* (Metal 4: the port itself needs macOS 26, picture_init asks before anything here runs) */
#pragma clang diagnostic ignored "-Wunguarded-availability-new"

enum {
    NVN_NAMES = 523,         /* the names a Switch 1 game asks from (hle_nvn.c NVN_LOOKUP_N) */
    FRAMEWORK = 0x395ec38,   /* main+: a pointer to the pointer to the framework's graphics */
    FRAMEWORK_BUFFER = 0x40, /* in it: the frame's NVNcommandBuffer * @0x2db58c */
    MADE = 6,                /* drawings made ready, those the GPU is reading among them */
    FLIGHT = 6,              /* pictures of ours on the GPU: 3 at most, as the port's own */
    TRACED = 4096,
    CHECK_AFTER = 8, /* pictures later the port knows when one was shown */
    HDR_VALUES = 32, /* front_hdr_parameters': 13 */
    HDR_UI_WHITE = 2,
    WATCHED = 12, /* the game's icons compared each draw */
    STOOD_EACH = 8, /* draws: the map looked at again before the calc */
    SHOTS_MOST = 90,
    SHOT_W = 1280,
    SHOT_H = 720,
};

/* ---- the port, by its exports ---- */
typedef struct {
    _Atomic uint64_t calls;
    _Atomic(void *) fn;
} Slot; /* nvn_slot_t */

typedef struct { /* totk_sr_counters */
    uint64_t game_frames, generated, merged, translations, libraries, pipelines, create_ns, metal_bytes;
    int scene_w, scene_h;
    uint64_t spare[8]; /* (a later port's, if it appends) */
} PortCounts;

typedef uint64_t (*EndRecording)(void *buffer);
typedef void (*PresentTexture)(void *queue, void *window, int index);
typedef void (*Signal)(id self, SEL cmd, id<MTLDrawable> d);

static struct {
    Slot *end, *present;
    void (*counts)(PortCounts *);
    uint64_t (*shown)(void);
    double (*time_of)(uint64_t ticket);
    void *(*layer)(void);
    float (*aspect)(void);
    void (*hdr)(float *);
    float (*headroom)(void);
} port;

static uint64_t framework; /* the address of the framework's pointer */
static _Atomic(EndRecording) end_next;
static _Atomic(PresentTexture) present_next;
static _Atomic(Signal) signal_next;
static Method signalled;
static _Atomic int in_place;
static void (*tell_drawn)(void);
static os_unfair_lock place_lock = OS_UNFAIR_LOCK_INIT; /* picture_on, picture_off */

/* ---- our drawing: the drawing thread makes, the present thread draws ---- */
typedef struct {
    int ready, users; /* under made_lock */
    uint64_t seq, seq_last;
    uint32_t serial, family;
    int view, layer, n, digits, segments;
    float px, tip_size[2], tip_px;
    BulkHover hover;
    BulkView v;
    id<MTLBuffer> marks_in, digits_in, routes_in;
    id<MTLTexture> atlas, tip;
    id<MTLResidencySet> set;
} Made;

typedef struct {
    _Atomic int busy;
    id<MTL4CommandAllocator> allocator;
    id<MTL4CommandBuffer> buffer;
    id<MTLBuffer> in; /* the View, then the tooltip's */
} Flight;

enum {
    TIP_AT = 256 /* in a flight's buffer */
};

static id<MTLDevice> device;
static os_unfair_lock made_lock = OS_UNFAIR_LOCK_INIT;
static Made made[MADE];
static int newest = -1; /* under made_lock */
static Flight flight[FLIGHT];
static id<MTLResidencySet> flight_set;
static id<MTL4ArgumentTable> table_v, table_f;
enum {
    PIPES = 4 /* marks, digits, the tooltip, routes */
};
static id<MTLRenderPipelineState> pipes[2][PIPES]; /* display values, linear */
static _Atomic int built;                      /* 1 ready, -1 not to be had */
static _Atomic uint32_t px_bits;

/* ---- what happened, by picture ---- */
typedef struct {
    uint64_t ticket, seq, marks_seq;
    uint64_t drawn_ns, given_ns, shown_ns; /* the game's draw ended, its picture given, ours committed */
    double on_screen, port_says;           /* seconds: presentedTime by the drawable, by the port's number */
    float x, z, scale, apart, pin_off, ui[2];
    int view, marks, between, why; /* why: 0 drawn, else WHY_* */
} Trace;

enum {
    WHY_DRAWN,
    WHY_NO_MAP,
    WHY_UNSEEN, /* no draw was seen for this picture */
    WHY_BATCH,  /* another batch by now, or none */
    WHY_UNMADE, /* no marks made yet for this map and layer */
    WHY_BUSY,
};

static os_unfair_lock trace_lock = OS_UNFAIR_LOCK_INIT;
static Trace trace[TRACED]; /* under trace_lock */
static _Atomic uint64_t traced;
static _Atomic uint64_t seqs, drawn_pictures, late_marks, unseen, unmade, busy_flights, same_time, other_time;
static _Atomic uint64_t moved_early, gpu_ns, gpu_n;
static _Atomic uint32_t apart_most, pins_most;
static _Atomic int pins_seen;
static BulkPin watched[WATCHED];
static _Atomic int watching;

static void most_of(_Atomic uint32_t *at, float v) {
    if (v > zn_bits_f32(atomic_load(at))) {
        atomic_store(at, zn_f32_bits(v));
    }
}

/* ---- the game's side ---- */
static uint64_t deref(uint64_t at) {
    return *(const uint64_t *)(uintptr_t)at;
}

static int frameworks(const void *buffer) {
    const uint64_t g = deref(framework);
    return g && deref(g + FRAMEWORK_BUFFER) == (uint64_t)(uintptr_t)buffer;
}

static float pins_off(const BulkView *v) {
    const BulkXf f = bulk_xf(v);
    float most = 0;
    int seen = 0;
    const int n = v->view != BULK_VIEW_NONE ? atomic_load(&watching) : 0;
    for (int i = 0; i < n; i++) {
        BulkPin p = watched[i];
        float ui[2];
        if (view_pin_again(&p)) {
            bulk_project(&f, p.x, p.z, ui);
            most = fmaxf(most, hypotf(ui[0] - p.ui[0], ui[1] - p.ui[1]));
            seen++;
        }
    }
    atomic_store(&pins_seen, seen);
    return most;
}

/* the game's draw has ended: main thread */
static void draw_ended(void) {
    BulkFrame f = {.seq = atomic_fetch_add(&seqs, 1) + 1, .serial = snap_serial(), .family = snap_family()};
    view_drawn(&f.v, snap_labelled(), &f.apart);
    if (atomic_load(&watching)) {
        f.pin_off = pins_off(&f.v);
        most_of(&pins_most, f.pin_off);
    }
    most_of(&apart_most, f.apart);
    f.drawn_ns = zn_now_ns();
    frames_drawn(&f);
    if (f.v.view != BULK_VIEW_NONE) {
        tell_drawn();
    }
}

static uint64_t end_recording(void *buffer) {
    const uint64_t handle = atomic_load(&end_next)(buffer);
    if (atomic_load(&in_place) && buffer && frameworks(buffer)) {
        draw_ended();
    }
    return handle;
}

static void present_texture(void *queue, void *window, int index) {
    if (atomic_load(&in_place)) { /* (the only thread that gives pictures: the next number is this one's) */
        PortCounts c = {0};
        port.counts(&c);
        (void)frames_given(c.game_frames + 1, zn_now_ns());
    }
    atomic_load(&present_next)(queue, window, index);
}

/* between the game's draw and its calc: the map must stand as it was drawn */
void picture_frame(void) {
    BulkFrame f;
    BulkView v;
    float apart = 0;
    if (atomic_load(&seqs) % STOOD_EACH == 0 && frames_last(&f) && f.v.view != BULK_VIEW_NONE) {
        view_drawn(&v, 0, &apart);
        if (v.view == f.v.view && !bulk_same_marks(&v, &f.v)) {
            atomic_fetch_add(&moved_early, 1);
        }
    }
    view_flags();
}

void picture_watch(const BulkPin *pins, int n) {
    atomic_store(&watching, 0); /* (the game's main thread, as draw_ended) */
    n = n < WATCHED ? n : WATCHED;
    if (n > 0) {
        memcpy(watched, pins, sizeof watched[0] * (size_t)n);
    }
    atomic_store(&pins_most, 0);
    atomic_store(&watching, n);
}

/* ---- made ready ---- */
static id<MTLRenderPipelineState> pass_pipe(id<MTLLibrary> lib, NSString *v, NSString *f, int hdr, NSError **e) {
    MTLRenderPipelineDescriptor *d = [MTLRenderPipelineDescriptor new];
    d.vertexFunction = [lib newFunctionWithName:v];
    d.fragmentFunction = [lib newFunctionWithName:f];
    MTLRenderPipelineColorAttachmentDescriptor *c = d.colorAttachments[0];
    c.pixelFormat = hdr ? MTLPixelFormatRGBA16Float : MTLPixelFormatBGRA8Unorm;
    c.blendingEnabled = YES; /* premultiplied; the picture's own alpha stays */
    c.sourceRGBBlendFactor = MTLBlendFactorOne;
    c.destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
    c.sourceAlphaBlendFactor = MTLBlendFactorZero;
    c.destinationAlphaBlendFactor = MTLBlendFactorOne;
    return d.vertexFunction && d.fragmentFunction ? [device newRenderPipelineStateWithDescriptor:d error:e] : nil;
}

static id<MTL4ArgumentTable> table_new(NSError **e) {
    MTL4ArgumentTableDescriptor *d = [MTL4ArgumentTableDescriptor new];
    d.maxBufferBindCount = 2;
    d.maxTextureBindCount = 1;
    return [device newArgumentTableWithDescriptor:d error:e];
}

static id<MTLResidencySet> set_new(NSError **e) {
    return [device newResidencySetWithDescriptor:[MTLResidencySetDescriptor new] error:e];
}

static int build(void) {
    NSError *e = nil;
    device = picture_device();
    id<MTLLibrary> lib = [device newLibraryWithSource:draw_shaders() options:nil error:&e];
    NSString *const names[PIPES][2] =
        {{@"mark_v", @"mark_f"}, {@"digit_v", @"digit_f"}, {@"tip_v", @"tip_f"}, {@"route_v", @"route_f"}};
    int ok = lib != nil;
    for (int i = 0; i < 2 * PIPES && ok; i++) {
        pipes[i / PIPES][i % PIPES] = pass_pipe(lib, names[i % PIPES][0], names[i % PIPES][1], i / PIPES, &e);
        ok = pipes[i / PIPES][i % PIPES] != nil;
    }
    table_v = ok ? table_new(&e) : nil;
    table_f = ok ? table_new(&e) : nil;
    flight_set = ok ? set_new(&e) : nil;
    ok = table_v && table_f && flight_set;
    for (int i = 0; i < FLIGHT && ok; i++) {
        flight[i].allocator = [device newCommandAllocator];
        flight[i].buffer = [device newCommandBuffer];
        flight[i].in = [device newBufferWithLength:512 options:MTLResourceStorageModeShared];
        ok = flight[i].allocator && flight[i].buffer && flight[i].in;
        if (ok) {
            [flight_set addAllocation:flight[i].in];
        }
    }
    for (int i = 0; i < MADE && ok; i++) {
        made[i].marks_in = [device newBufferWithLength:sizeof(BulkMark) * BULK_FULL
                                               options:MTLResourceStorageModeShared];
        made[i].digits_in = [device newBufferWithLength:(NSUInteger)DRAW_DIGITS * DRAW_DIGIT
                                                options:MTLResourceStorageModeShared];
        made[i].routes_in = [device newBufferWithLength:sizeof(BulkSegment) * BULK_POINTS
                                                options:MTLResourceStorageModeShared];
        made[i].set = set_new(&e);
        ok = made[i].marks_in && made[i].digits_in && made[i].routes_in && made[i].set;
    }
    if (ok) {
        [flight_set commit];
        [flight_set requestResidency];
    } else {
        ZN_LOG("no drawing into the game's picture: %s", e ? e.localizedDescription.UTF8String : "no Metal 4 objects");
    }
    return ok;
}

id<MTLDevice> picture_device(void) {
    CAMetalLayer *l = port.layer ? (__bridge CAMetalLayer *)port.layer() : nil;
    return l.device;
}

/* the picture's place in a drawable of this size (the port's present_viewport), and in it the UI's 16:9 */
static MTLViewport ui_place(double w, double h) {
    const double ui = 16.0 / 9.0;
    const double a = port.aspect ? (double)port.aspect() : 0;
    const double want = a > 0 ? a : ui;
    MTLViewport v = {0, 0, w, h, 0, 1};
    if (fabs((w / h / want) - 1) >= 0.01) {
        const double pw = fmin(w, h * want);
        const double ph = pw / want;
        v = (MTLViewport){floor((w - pw) / 2), floor((h - ph) / 2), round(pw), round(ph), 0, 1};
    }
    if (want > ui * 1.01) {
        const double inner = v.height * ui;
        v.originX += (v.width - inner) / 2;
        v.width = inner;
    } else if (want < ui / 1.01) {
        const double inner = v.width / ui;
        v.originY += (v.height - inner) / 2;
        v.height = inner;
    }
    return v;
}

float picture_px(int view) {
    (void)view;
    const uint32_t bits = atomic_load(&px_bits);
    if (bits) {
        return zn_bits_f32(bits);
    }
    CAMetalLayer *l = port.layer ? (__bridge CAMetalLayer *)port.layer() : nil;
    const CGSize s = l ? l.drawableSize : CGSizeZero;
    return s.width > 0 && s.height > 0 ? (float)(ui_place(s.width, s.height).height / 1080) : 0;
}

int picture_same(const BulkFrame *f) {
    int same = 0;
    ZN_LOCKED(&made_lock) {
        Made *m = newest >= 0 ? &made[newest] : NULL;
        same = m && m->serial == f->serial && m->px == picture_px(f->v.view) && bulk_same_marks(&m->v, &f->v);
        if (same) {
            m->seq_last = f->seq;
        }
    }
    return same;
}

void picture_put(const BulkFrame *f, const BulkPick *p, const BulkHover *h, const float tip[2]) {
    if (!atomic_load(&built)) {
        atomic_store(&built, build() ? 1 : -1);
    }
    if (atomic_load(&built) < 0) {
        return;
    }
    Made *m = NULL;
    ZN_LOCKED(&made_lock) {
        for (int i = 1; i <= MADE && !m; i++) { /* the oldest nobody draws */
            Made *x = &made[(newest + i + MADE) % MADE];
            m = !x->users && x != (newest >= 0 ? &made[newest] : NULL) ? x : NULL;
        }
        if (m) {
            m->ready = 0;
        }
    }
    if (!m) {
        return; /* (all being drawn: the next draw's) */
    }
    const float px = picture_px(f->v.view);
    memcpy(m->marks_in.contents, p->mark, sizeof p->mark[0] * (size_t)p->n);
    memcpy(m->routes_in.contents, p->segment, sizeof p->segment[0] * (size_t)p->segments);
    m->segments = p->segments;
    m->digits = draw_digits(p, px, m->digits_in.contents);
    id<MTLTexture> atlas = draw_atlas();
    id<MTLTexture> text = h->on ? draw_tip(&m->tip_px) : nil;
    if (m->atlas != atlas || m->tip != text || !m->seq) {
        [m->set removeAllAllocations];
        [m->set addAllocation:m->marks_in];
        [m->set addAllocation:m->digits_in];
        [m->set addAllocation:m->routes_in];
        if (atlas) {
            [m->set addAllocation:atlas];
        }
        if (text) {
            [m->set addAllocation:text];
        }
        [m->set commit];
        m->atlas = atlas;
        m->tip = text;
    }
    m->n = p->n;
    m->hover = *h;
    m->tip_size[0] = tip[0];
    m->tip_size[1] = tip[1];
    m->serial = f->serial;
    m->family = f->family;
    m->view = f->v.view;
    m->layer = f->v.layer;
    m->v = f->v;
    m->px = px;
    m->seq = m->seq_last = f->seq;
    ZN_LOCKED(&made_lock) {
        m->ready = 1;
        newest = (int)(m - made);
    }
}

/* the marks made for this draw, or the nearest draw's of the same map */
static Made *made_for(const BulkFrame *f, uint64_t *of_draw, int *marks, int *pieces) {
    Made *best = NULL;
    uint64_t best_off = UINT64_MAX;
    ZN_LOCKED(&made_lock) {
        for (int i = 0; i < MADE; i++) {
            Made *m = &made[i];
            /* (of the same batch: with what the player just got, a picture or two longer, rather than none) */
            if (!m->ready || m->family != f->family || m->view != f->v.view || m->layer != f->v.layer) {
                continue;
            }
            const uint64_t off = f->seq < m->seq ? m->seq - f->seq : f->seq > m->seq_last ? f->seq - m->seq_last : 0;
            if (off < best_off) {
                best = m;
                best_off = off;
            }
        }
        if (best) {
            best->users++; /* (from here nobody makes it anew till made_done) */
            *of_draw = best->seq_last;
            *marks = best->n;
            *pieces = best->segments;
        }
    }
    if (best_off && best) {
        atomic_fetch_add(&late_marks, 1);
    }
    return best;
}

static void made_done(Made *m) {
    ZN_LOCKED(&made_lock) {
        m->users--;
    }
}

/* ---- pictures of pictures: the drawable before our pass and after it (picture_shots) ---- */
static os_unfair_lock shots_lock = OS_UNFAIR_LOCK_INIT;
static NSString *shots_folder; /* under shots_lock */
static FILE *shots_list;       /* a serial queue's */
static dispatch_queue_t shots_queue;
static _Atomic int shots_left, shots_open;

static float srgb(float v) {
    v = fminf(fmaxf(v, 0), 1);
    return v <= 0.0031308F ? v * 12.92F : (1.055F * powf(v, 1 / 2.4F)) - 0.055F;
}

static void shot_write(NSString *path, id<MTLBuffer> bits, size_t w, size_t h, int hdr) {
    uint8_t *out = malloc(w * h * 4);
    if (!out) {
        return;
    }
    if (hdr) {
        const __fp16 *in = bits.contents;
        for (size_t i = 0; i < w * h; i++) {
            for (int c = 0; c < 3; c++) {
                out[(4 * i) + (size_t)(2 - c)] = (uint8_t)lroundf(255 * srgb((float)in[(4 * i) + (size_t)c]));
            }
            out[(4 * i) + 3] = 255;
        }
    } else {
        memcpy(out, bits.contents, w * h * 4);
    }
    CGColorSpaceRef rgb = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef c = CGBitmapContextCreate(
        out,
        w,
        h,
        8,
        w * 4,
        rgb,
        (CGBitmapInfo)kCGImageAlphaNoneSkipFirst | (CGBitmapInfo)kCGBitmapByteOrder32Little
    );
    CGImageRef image = CGBitmapContextCreateImage(c);
    CGImageDestinationRef to = CGImageDestinationCreateWithURL(
        (__bridge CFURLRef)[NSURL fileURLWithPath:path],
        (__bridge CFStringRef)UTTypePNG.identifier,
        1,
        NULL
    );
    if (to && image) {
        CGImageDestinationAddImage(to, image, NULL);
        CGImageDestinationFinalize(to);
    }
    if (to) {
        CFRelease(to);
    }
    CGImageRelease(image);
    CGContextRelease(c);
    CGColorSpaceRelease(rgb);
    free(out);
}

typedef struct {
    int on, hdr;
    size_t x, y, w, h;
} Shot;

static void shot_copy(id<MTL4CommandBuffer> cb, id<MTLTexture> from, id<MTLBuffer> to, const Shot *s) {
    id<MTL4ComputeCommandEncoder> e = [cb computeCommandEncoder];
    [e barrierAfterQueueStages:MTLStageAll beforeStages:MTLStageAll visibilityOptions:MTL4VisibilityOptionDevice];
    const NSUInteger row = s->w * (s->hdr ? 8 : 4);
    [e copyFromTexture:from
                     sourceSlice:0
                     sourceLevel:0
                    sourceOrigin:MTLOriginMake(s->x, s->y, 0)
                      sourceSize:MTLSizeMake(s->w, s->h, 1)
                        toBuffer:to
               destinationOffset:0
          destinationBytesPerRow:row
        destinationBytesPerImage:row * s->h];
    [e endEncoding];
}

/* a line a picture: its number and what check_shots needs, UI to the shot's pixels too */
static void shot_line(const BulkFrame *f, uint64_t ticket, char which, const Shot *s, MTLViewport p) {
    const BulkXf x = bulk_xf(&f->v);
    const double sx = p.width / 1920;
    const double sy = p.height / 1080;
    fprintf(
        shots_list,
        "%08llu%c\t%llu\t%d\t%.9g\t%.9g\t%.9g\t%.9g\t%.9g\t%.9g\t%.9g\t%.9g\t%.9g\t%.9g\t%.9g\n",
        (unsigned long long)ticket,
        which,
        (unsigned long long)f->seq,
        f->v.view,
        (double)x.centre[0],
        (double)x.centre[1],
        (double)x.per_unit,
        (double)x.cos_r,
        (double)x.sin_r,
        (double)x.origin[0],
        (double)x.origin[1],
        sx,
        sy,
        p.originX + (p.width / 2) - (double)s->x,
        p.originY + (p.height / 2) - (double)s->y
    );
}

/* ---- the pass on the drawable: the port's present thread ---- */
typedef struct {
    BulkFrame f;
    uint64_t ticket;
    Made *made;
    MTLViewport place;
    int hdr, between, marks, pieces, moved; /* moved: the map is not as in the picture before */
    uint64_t marks_seq; /* the draw they were made for */
} Pass;

typedef struct { /* shaders.h's Tip */
    float mid[2], half[2], part[2];
} TipIn;

static void inputs(const Pass *p, Flight *fl, int *tip) {
    const float px = (float)(p->place.height / 1080);
    BulkViewIn in = draw_view_in(&p->f.v, px, 1);
    in.linear = p->hdr ? 1 : 0;
    in.white = 1;
    if (p->hdr && port.hdr && port.headroom) {
        float values[HDR_VALUES] = {0};
        port.hdr(values);
        in.white = fminf(fmaxf(values[HDR_UI_WHITE], 0.25F), fmaxf(port.headroom(), 1));
    }
    memcpy(fl->in.contents, &in, sizeof in);
    const Made *m = p->made;
    *tip = m->hover.on && m->tip && p->f.v.view == BULK_VIEW_FULL && p->f.v.pointing;
    if (*tip) { /* its box by this picture's view, as the marks */
        const BulkXf f = bulk_xf(&p->f.v);
        BulkHover h = m->hover;
        float mid[2];
        bulk_project(&f, h.mark.x, h.mark.z, h.ui);
        bulk_tip_place(&p->f.v, &h, m->tip_size, mid);
        const TipIn t = {
            .mid = {mid[0], mid[1]},
            .half = {m->tip_size[0] / 2, m->tip_size[1] / 2},
            .part = {
                m->tip_size[0] * m->tip_px / (float)m->tip.width,
                m->tip_size[1] * m->tip_px / (float)m->tip.height
            }
        };
        memcpy((uint8_t *)fl->in.contents + TIP_AT, &t, sizeof t);
    }
}

static void marks_pass(id<MTL4CommandBuffer> cb, id<MTLTexture> target, const Pass *p, Flight *fl) {
    int tip = 0;
    inputs(p, fl, &tip);
    const Made *m = p->made;
    MTL4RenderPassDescriptor *d = [MTL4RenderPassDescriptor new];
    d.colorAttachments[0].texture = target;
    d.colorAttachments[0].loadAction = MTLLoadActionLoad;
    d.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTL4RenderCommandEncoder> e = [cb renderCommandEncoderWithDescriptor:d];
    /* after the port's copy of the game's picture into it */
    [e barrierAfterQueueStages:MTLStageAll beforeStages:MTLStageAll visibilityOptions:MTL4VisibilityOptionDevice];
    [e setViewport:p->place];
    const double w = (double)target.width;
    const double h = (double)target.height;
    const double x0 = fmax(p->place.originX, 0);
    const double y0 = fmax(p->place.originY, 0);
    [e setScissorRect:(MTLScissorRect){
                          (NSUInteger)x0,
                          (NSUInteger)y0,
                          (NSUInteger)(fmin(ceil(p->place.originX + p->place.width), w) - floor(x0)),
                          (NSUInteger)(fmin(ceil(p->place.originY + p->place.height), h) - floor(y0))
                      }];
    [e setArgumentTable:table_v atStages:MTLRenderStageVertex];
    [e setArgumentTable:table_f atStages:MTLRenderStageFragment];
    [table_v setAddress:fl->in.gpuAddress atIndex:0];
    [table_f setAddress:fl->in.gpuAddress atIndex:0];
    if (m->segments) { /* (under the marks) */
        [table_v setAddress:m->routes_in.gpuAddress atIndex:1];
        [e setRenderPipelineState:pipes[p->hdr][3]];
        [e drawPrimitives:MTLPrimitiveTypeTriangleStrip
              vertexStart:0
              vertexCount:4
            instanceCount:(NSUInteger)m->segments];
    }
    if (m->n) {
        [table_v setAddress:m->marks_in.gpuAddress atIndex:1];
        [e setRenderPipelineState:pipes[p->hdr][0]];
        [e drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4 instanceCount:(NSUInteger)m->n];
    }
    if (m->digits) {
        [table_v setAddress:m->digits_in.gpuAddress atIndex:1];
        [table_f setTexture:m->atlas.gpuResourceID atIndex:0];
        [e setRenderPipelineState:pipes[p->hdr][1]];
        [e drawPrimitives:MTLPrimitiveTypeTriangleStrip
              vertexStart:0
              vertexCount:4
            instanceCount:(NSUInteger)m->digits];
    }
    if (tip) {
        [table_v setAddress:fl->in.gpuAddress + TIP_AT atIndex:1];
        [table_f setAddress:fl->in.gpuAddress + TIP_AT atIndex:1];
        [table_f setTexture:m->tip.gpuResourceID atIndex:0];
        [e setRenderPipelineState:pipes[p->hdr][2]];
        [e drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4];
    }
    [e endEncoding];
}

/* (one alone at once; several only of a map that moves: asked for first, then panned) */
static Shot shot_of(id<MTLTexture> t, int hdr, int moved) {
    const int left = atomic_load(&shots_left);
    Shot s = {.on = left > 0 && (moved || (left == 1 && atomic_load(&shots_open) == 1)), .hdr = hdr};
    if (s.on) {
        s.on = atomic_fetch_sub(&shots_left, 1) > 0;
        s.w = t.width < SHOT_W ? t.width : SHOT_W;
        s.h = t.height < SHOT_H ? t.height : SHOT_H;
        s.x = (t.width - s.w) / 2;
        s.y = (t.height - s.h) / 2;
    }
    return s;
}

static void shot_keep(id<MTLBuffer> before, id<MTLBuffer> after, const Shot *s, const Pass *p) {
    const Shot shot = *s;
    const BulkFrame f = p->f;
    const uint64_t ticket = p->ticket;
    const MTLViewport place = p->place;
    const char which = p->between ? 'a' : 'b'; /* (one MetalFX made goes before the game's own of that number) */
    dispatch_async(shots_queue, ^{
        NSString *folder = nil;
        ZN_LOCKED(&shots_lock) {
            folder = shots_folder;
        }
        NSString *name = [NSString stringWithFormat:@"%@/%08llu%c", folder, (unsigned long long)ticket, which];
        shot_write([name stringByAppendingString:@"-game.png"], before, shot.w, shot.h, shot.hdr);
        shot_write([name stringByAppendingString:@"-marks.png"], after, shot.w, shot.h, shot.hdr);
        if (shots_list) {
            shot_line(&f, ticket, which, &shot, place);
        }
        if (atomic_fetch_sub(&shots_open, 1) == 1 && shots_list) {
            fclose(shots_list);
            shots_list = NULL;
        }
    });
}

static Flight *flight_free(void) {
    for (int i = 0; i < FLIGHT; i++) {
        int none = 0;
        if (atomic_compare_exchange_strong(&flight[i].busy, &none, 1)) {
            return &flight[i];
        }
    }
    return NULL;
}

static int pass_on(id<MTL4CommandQueue> queue, id<MTLTexture> target, Pass *p) {
    Flight *fl = flight_free();
    if (!fl) {
        atomic_fetch_add(&busy_flights, 1);
        return 0;
    }
    Shot shot = shot_of(target, p->hdr, p->moved);
    id<MTLBuffer> before = nil;
    id<MTLBuffer> after = nil;
    id<MTLResidencySet> shot_set = nil;
    if (shot.on) {
        const NSUInteger bytes = shot.w * shot.h * (shot.hdr ? 8 : 4);
        before = [device newBufferWithLength:bytes options:MTLResourceStorageModeShared];
        after = [device newBufferWithLength:bytes options:MTLResourceStorageModeShared];
        shot_set = set_new(NULL);
        shot.on = before && after && shot_set;
        if (shot.on) {
            [shot_set addAllocation:before];
            [shot_set addAllocation:after];
            [shot_set commit];
        } else {
            atomic_fetch_sub(&shots_open, 1);
        }
    }
    [fl->allocator reset];
    id<MTL4CommandBuffer> cb = fl->buffer;
    [cb beginCommandBufferWithAllocator:fl->allocator];
    cb.label = @"zonai bulk markers";
    [cb useResidencySet:flight_set];
    [cb useResidencySet:p->made->set];
    if (shot.on) {
        [cb useResidencySet:shot_set];
        shot_copy(cb, target, before, &shot);
    }
    marks_pass(cb, target, p, fl);
    if (shot.on) {
        shot_copy(cb, target, after, &shot);
    }
    [cb endCommandBuffer];
    MTL4CommitOptions *o = [MTL4CommitOptions new];
    Made *m = p->made;
    const Pass pass = *p;
    [o addFeedbackHandler:^(id<MTL4CommitFeedback> feedback) {
        if (feedback.error) {
            ZN_LOG("the GPU on our pass: %s", feedback.error.localizedDescription.UTF8String);
        }
        const double took = feedback.GPUEndTime - feedback.GPUStartTime;
        atomic_fetch_add(&gpu_ns, (uint64_t)(fmax(took, 0) * 1e9));
        atomic_fetch_add(&gpu_n, 1);
        if (shot.on) {
            (void)shot_set;
            shot_keep(before, after, &shot, &pass);
        }
        made_done(m);
        atomic_store(&fl->busy, 0);
    }];
    const id<MTL4CommandBuffer> buffers[1] = {cb};
    [queue commit:buffers count:1 options:o];
    return 1;
}

/* some pictures later: was it shown when the port says that number was */
static void check_time(uint64_t at) {
    if (at <= CHECK_AFTER) {
        return;
    }
    Trace *t = &trace[(at - 1 - CHECK_AFTER) % TRACED];
    ZN_LOCKED(&trace_lock) {
        t->port_says = t->between ? 0 : port.time_of(t->ticket);
        if (t->on_screen > 0 && t->port_says > 0) {
            atomic_fetch_add(fabs(t->on_screen - t->port_says) < 1e-6 ? &same_time : &other_time, 1);
        }
    }
}

static void traced_as(const Pass *p, id<CAMetalDrawable> d, int between, int why) {
    const uint64_t at = atomic_load(&traced);
    Trace *kept = &trace[at % TRACED];
    const BulkXf f = bulk_xf(&p->f.v);
    Trace t = {
        .ticket = p->ticket,
        .seq = p->f.seq,
        .marks_seq = p->marks_seq,
        .drawn_ns = p->f.drawn_ns,
        .given_ns = p->f.given_ns,
        .shown_ns = zn_now_ns(),
        .x = p->f.v.centre[0],
        .z = 0.0F - p->f.v.centre[1],
        .scale = p->f.v.scale,
        .apart = p->f.apart,
        .pin_off = p->f.pin_off,
        .view = p->f.v.view,
        .marks = p->marks,
        .between = between,
        .why = why
    };
    if (t.view != BULK_VIEW_NONE) {
        bulk_project(&f, 0, 0, t.ui); /* where the world's middle is in this picture */
    }
    ZN_LOCKED(&trace_lock) {
        *kept = t;
    }
    const uint64_t ticket = p->ticket;
    [d addPresentedHandler:^(id<MTLDrawable> shown) {
        const double time = shown.presentedTime;
        ZN_LOCKED(&trace_lock) {
            if (kept->ticket == ticket && kept->between == between) {
                kept->on_screen = time;
            }
        }
    }];
    atomic_store(&traced, at + 1);
    check_time(at + 1);
}

static _Atomic int counted; /* before is of the picture before this one */

static void compose(id<MTL4CommandQueue> queue, id<CAMetalDrawable> d) {
    static BulkCounts before;
    static BulkView was;
    PortCounts c = {0};
    port.counts(&c);
    const BulkCounts now = {port.shown(), c.generated, c.merged};
    int between = 0;
    Pass p = {.ticket = frames_ticket(&now, atomic_load(&counted) ? &before : &now, &between)};
    p.between = between;
    before = now;
    atomic_store(&counted, 1);
    int why = WHY_DRAWN;
    if (!frames_of(p.ticket, &p.f)) {
        why = WHY_UNSEEN;
        atomic_fetch_add(&unseen, 1);
    } else if (p.f.v.view == BULK_VIEW_NONE) {
        why = WHY_NO_MAP;
    } else if (!p.f.family || p.f.family != snap_family()) {
        why = WHY_BATCH;
    } else if (atomic_load(&built) != 1 || !(p.made = made_for(&p.f, &p.marks_seq, &p.marks, &p.pieces))) {
        why = WHY_UNMADE;
        atomic_fetch_add(&unmade, 1);
    }
    p.moved = !bulk_same_marks(&p.f.v, &was);
    was = p.f.v;
    id<MTLTexture> target = d.texture;
    p.hdr = target.pixelFormat == MTLPixelFormatRGBA16Float;
    p.place = ui_place((double)target.width, (double)target.height);
    atomic_store(&px_bits, zn_f32_bits((float)(p.place.height / 1080)));
    const int any = p.marks || p.pieces;
    if (p.made && any && !pass_on(queue, target, &p)) {
        why = WHY_BUSY;
        made_done(p.made);
    } else if (p.made && !any) {
        made_done(p.made);
    } else if (p.made) { /* (p.made is the GPU's from here) */
        atomic_fetch_add(&drawn_pictures, 1);
    }
    traced_as(&p, d, between, why);
}

static void signal_drawable(id self, SEL cmd, id<MTLDrawable> d) {
    if (atomic_load(&in_place) && [d conformsToProtocol:@protocol(CAMetalDrawable)]) {
        @autoreleasepool {
            id<CAMetalDrawable> window = (id<CAMetalDrawable>)d;
            if (window.layer == (__bridge CAMetalLayer *)port.layer()) {
                compose((id<MTL4CommandQueue>)self, window);
            }
        }
    }
    atomic_load(&signal_next)(self, cmd, d);
}

/* ---- in and out ---- */
static void *export(const ZNHost *h, const char *name) {
    void *p = h->upstream(name);
    if (!p) {
        ZN_LOG("the port has no %s", name);
    }
    return p;
}

static Slot *slot_of(const ZNHost *h, const char *name) {
    Slot *slots = export(h, "nvn_slot");
    const char *const *names = export(h, "nvn_names");
    for (int i = 0; slots && names && i < NVN_NAMES; i++) {
        if (names[i] && strcmp(names[i], name) == 0) {
            return &slots[i];
        }
    }
    return NULL;
}

/* the framework ends its draw as known: its buffer at +0x40 of what main+0x395ec38 leads to */
static int framework_known(const ZNHost *h) {
    static const struct {
        uint32_t off, word;
    } known[] = {
        {0x2db448, 0xf001b418}, /* adrp x24, main+0x395e000 */
        {0x2db450, 0xf9461f18}, /* ldr x24, [x24, #0xc38] */
        {0x2db588, 0xf001b488}, /* adrp x8, main+0x396e000 */
        {0x2db58c, 0xf9402320}, /* ldr x0, [x25, #0x40] */
        {0x2db590, 0xf940b108}, /* ldr x8, [x8, #0x160]: nvnCommandBufferEndRecording */
        {0x2db598, 0xd63f0100}, /* blr x8 */
    };
    for (size_t i = 0; i < sizeof known / sizeof known[0]; i++) {
        if (h->word(known[i].off) != known[i].word) {
            ZN_LOG("main+%#x is not 1.4.3's own: the end of its draw is not known", known[i].off);
            return 0;
        }
    }
    uint64_t p = 0;
    return h->read((uint64_t)(uintptr_t)h->main + FRAMEWORK, &framework, sizeof framework) && framework
        && h->read(framework, &p, sizeof p);
}

int picture_init(const ZNHost *h) {
    if (!ZN_HAS(h, upstream) || !h->upstream || !h->word || !h->main) {
        return 0;
    }
    if (@available(macOS 26.0, *)) {
        port.end = slot_of(h, "nvnCommandBufferEndRecording");
        port.present = slot_of(h, "nvnQueuePresentTexture");
        port.counts = (void (*)(PortCounts *))export(h, "mtl_sr_counters");
        port.shown = (uint64_t (*)(void))export(h, "mtl_present_count");
        port.time_of = (double (*)(uint64_t))export(h, "mtl_presented_time");
        port.layer = (void *(*)(void))export(h, "front_metal_layer");
        port.aspect = (float (*)(void))h->upstream("runtime_aspect_now");
        port.hdr = (void (*)(float *))h->upstream("front_hdr_parameters");
        port.headroom = (float (*)(void))h->upstream("front_hdr_headroom");
        shots_queue = dispatch_queue_create("zonai.bulk_markers.shots", DISPATCH_QUEUE_SERIAL);
        return port.end && port.present && port.counts && port.shown && port.time_of && port.layer && shots_queue
            && view_matrices() && framework_known(h);
    }
    return 0;
}

static int slot_take(Slot *s, void *ours, _Atomic(void *) *next) {
    void *was = atomic_load(&s->fn);
    while (was != ours) {
        atomic_store(next, was);
        if (atomic_compare_exchange_strong(&s->fn, &was, ours)) {
            return 1;
        }
    }
    return 1;
}

/* (another's over ours: ours stays under it and only passes on) */
static void slot_back(Slot *s, void *ours, _Atomic(void *) *next) {
    void *mine = ours;
    (void)atomic_compare_exchange_strong(&s->fn, &mine, atomic_load(next));
}

#define NEXT(p) ((_Atomic(void *) *)(void *)&(p))

int picture_on(void (*drawn)(void)) {
    if (atomic_load(&in_place)) {
        return 1;
    }
    id<MTLDevice> d = picture_device();
    id<MTL4CommandQueue> queue = d && atomic_load(&built) >= 0 ? [d newMTL4CommandQueue] : nil;
    if (!queue) {
        return 0; /* no window yet, or no Metal 4 */
    }
    ZN_LOCKED(&place_lock) {
        signalled = class_getInstanceMethod(object_getClass(queue), @selector(signalDrawable:)); /* the port's class */
        if (signalled) {
            frames_clear();
            atomic_store(&counted, 0);
            tell_drawn = drawn;
            const IMP was = method_getImplementation(signalled);
            if (was != (IMP)signal_drawable) {
                atomic_store(&signal_next, (Signal)was);
                method_setImplementation(signalled, (IMP)signal_drawable);
            }
            (void)slot_take(port.end, (void *)(uintptr_t)end_recording, NEXT(end_next));
            (void)slot_take(port.present, (void *)(uintptr_t)present_texture, NEXT(present_next));
            atomic_store(&in_place, 1);
        }
    }
    if (atomic_load(&in_place)) {
        ZN_LOG("the marks go into the game's own picture");
    }
    return atomic_load(&in_place);
}

void picture_off(void) {
    ZN_LOCKED(&place_lock) {
        if (atomic_exchange(&in_place, 0)) {
            slot_back(port.end, (void *)(uintptr_t)end_recording, NEXT(end_next));
            slot_back(port.present, (void *)(uintptr_t)present_texture, NEXT(present_next));
            if (method_getImplementation(signalled) == (IMP)signal_drawable) {
                method_setImplementation(signalled, (IMP)atomic_load(&signal_next));
            }
            atomic_store(&watching, 0);
            frames_clear();
        }
    }
}

int picture_idle(void) {
    int busy = atomic_load(&in_place);
    for (int i = 0; i < FLIGHT; i++) {
        busy |= atomic_load(&flight[i].busy);
    }
    return !busy;
}

/* ---- what is told ---- */
int picture_status(char *out, size_t n) {
    const uint64_t passes = atomic_load(&gpu_n);
    return snprintf(
        out,
        n,
        "in the game's own picture: %llu pictures with marks, by their own draw's matrix\n"
        "their numbers against the port's times: %llu the same, %llu other\n"
        "pictures whose draw was not seen %llu, marks not made yet %llu, made for a neighbouring draw %llu, "
        "no room on the GPU %llu\n"
        "the map moved between its draw and the frame's calc: %llu\n"
        "the ground's matrix off the icons': %.4f at most; %d of the game's icons off ours: %.4f at most (UI units)\n"
        "GPU a pass: %.3f ms",
        (unsigned long long)atomic_load(&drawn_pictures),
        (unsigned long long)atomic_load(&same_time),
        (unsigned long long)atomic_load(&other_time),
        (unsigned long long)atomic_load(&unseen),
        (unsigned long long)atomic_load(&unmade),
        (unsigned long long)atomic_load(&late_marks),
        (unsigned long long)atomic_load(&busy_flights),
        (unsigned long long)atomic_load(&moved_early),
        (double)zn_bits_f32(atomic_load(&apart_most)),
        atomic_load(&pins_seen),
        (double)zn_bits_f32(atomic_load(&pins_most)),
        passes ? (double)atomic_load(&gpu_ns) / (double)passes / 1e6 : 0
    );
}

/* the last pictures, a line each */
int picture_trace(const char *path, char *out, size_t n) {
    static const char *const WHY[] = {"drawn", "no-map", "draw-unseen", "other-batch", "marks-unmade", "gpu-busy"};
    FILE *f = fopen(path, "w");
    if (!f) {
        snprintf(out, n, "%s: not to be written", path);
        return 0;
    }
    const uint64_t to = atomic_load(&traced);
    const uint64_t from = to > TRACED - 2 ? to - (TRACED - 2) : 0; /* (the oldest are being written over) */
    fprintf(
        f,
        "picture\tbetween\tdraw\tmarks_of_draw\twhat\tview\tmarks\tdrawn_ms\tgiven_ms\tcomposed_ms\ton_screen_s\t"
        "port_on_screen_s\tcentre_x\tcentre_z\tzoom\torigin_ui_x\torigin_ui_y\tground_off\tpins_off\n"
    );
    for (uint64_t i = from; i < to; i++) {
        Trace copy;
        const Trace *t = &copy;
        ZN_LOCKED(&trace_lock) {
            copy = trace[i % TRACED];
        }
        fprintf(
            f,
            "%llu\t%d\t%llu\t%llu\t%s\t%d\t%d\t%.3f\t%.3f\t%.3f\t%.6f\t%.6f\t%.4f\t%.4f\t%.6f\t%.3f\t%.3f\t%.4f\t%.4f\n",
            (unsigned long long)t->ticket,
            t->between,
            (unsigned long long)t->seq,
            (unsigned long long)t->marks_seq,
            WHY[t->why],
            t->view,
            t->marks,
            (double)t->drawn_ns / 1e6,
            (double)t->given_ns / 1e6,
            (double)t->shown_ns / 1e6,
            t->on_screen,
            t->port_says,
            (double)t->x,
            (double)t->z,
            (double)t->scale,
            (double)t->ui[0],
            (double)t->ui[1],
            (double)t->apart,
            (double)t->pin_off
        );
    }
    fclose(f);
    snprintf(out, n, "%llu pictures in %s", (unsigned long long)(to - from), path);
    return 1;
}

int picture_shots(int frames, const char *folder, char *out, size_t n) {
    if (frames < 1 || frames > SHOTS_MOST) {
        snprintf(out, n, "1 to %d pictures", SHOTS_MOST);
        return 0;
    }
    /* (asked for and none taken yet: the new ones instead) */
    const int open = atomic_load(&shots_open) > 0 && atomic_load(&shots_left) != atomic_load(&shots_open);
    if (!atomic_load(&in_place) || open) {
        snprintf(out, n, atomic_load(&in_place) ? "the last ones are still being written" : "no marks in the picture");
        return 0;
    }
    char path[1200];
    (void)mkdir(folder, 0755);
    snprintf(path, sizeof path, "%s/shots.tsv", folder);
    FILE *f = fopen(path, "w");
    if (!f) {
        snprintf(out, n, "%s: not to be written", path);
        return 0;
    }
    fprintf(f, "picture\tdraw\tview\tcentre_x\tcentre_y\tper_unit\tcos\tsin\torigin_x\torigin_y\tsx\tsy\tmid_x\tmid_y\n");
    atomic_store(&shots_left, 0);
    dispatch_sync(shots_queue, ^{
        if (shots_list) {
            fclose(shots_list);
        }
        shots_list = f;
    });
    NSString *where = @(folder);
    ZN_LOCKED(&shots_lock) {
        shots_folder = where;
    }
    atomic_store(&shots_open, frames);
    atomic_store(&shots_left, frames);
    snprintf(
        out,
        n,
        "the next %d pictures with marks%s: into %s, each without the marks and with them",
        frames,
        frames > 1 ? " while the map moves" : "",
        folder
    );
    return 1;
}
