/* The marks in the game's own picture: bulk_markers.dylib as built, between a stand-in for the game and one for the
   port that do what theirs do in the same order on the same threads (nvn_mtl.m, hle_nvn.c; main+0x2daa20):
   - the game's main thread draws a frame from the map panes' global matrices (a ground that is only noise fixed to the
     world, and icons of its own: green discs), ends its command buffer, lets the thread that hands pictures over go,
     runs the loader's frame handlers, then its calc, which moves the map while that thread is still at work;
   - pictures get their number; the present thread takes the newest at each turn, copies it into a real CAMetalLayer's
     drawable on a real Metal 4 queue, and says so to the queue. More pictures than turns: some are left out; some are
     never queued; with MetalFX's in between, twice as many are shown.
   Checked on the drawables themselves (the library's own shots of them, without our pass and with it): each ring's
   middle against the middle of the icon the game drew in the same picture, while the map is panned fast, turned round
   and zoomed; the same with the picture before (it must fail: the test can see a frame's lag). The words of main the
   library relies on are the game's own (main.patched.bin, only read).
     picture_test <bulk_markers.dylib> <a second copy> <folder> <main.patched.bin> */
#define main shapes_test_main
#define say  shapes_test_say
#include "../../tests/shapes_test.c" /* NOLINT(bugprone-suspicious-include): its map screen and its checks */
#undef main
#undef say
#include <zonai/bulk_markers.h>

#import <AppKit/AppKit.h>
#import <Metal/Metal.h>
#import <QuartzCore/QuartzCore.h>

#include <dlfcn.h>
#include <fcntl.h>
#include <mach/mach.h>
#include <mach/mach_vm.h>
#import <objc/runtime.h>
#include <pthread.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#pragma clang diagnostic ignored "-Wunguarded-availability-new"

enum {
    W = 1280,
    H = 720,
    QUEUED = 8,
    PINS = 24,
    NVN = 523,
    AT_UI_SCREENS = 0x3960158,
    AT_FRAMEWORK = 0x395ec38,
};

@interface TOTKInputView : NSView
@end
@implementation TOTKInputView
@end

/* ---- the game: the map's parts and their panes ---- */
typedef struct {
    _Alignas(16) uint8_t ground[0x27800], icons[0x1100];
    _Alignas(16) uint8_t place[3][0x100], icons_place[0x100], group[0x100], pin[PINS][0x100];
    uint64_t framework, graphics[0x20], own_buffer, other_buffer;
} Parts;

static Parts *parts;
static uint8_t *game_main;
static const float SCALES[4] = {0.045F, 0.1F, 0.3F, 0.7F};

static void matrix(uint8_t *pane, float k, float turn, const float at_[2]) {
    const float g[12] = {
        k * cosf(turn), -k * sinf(turn), 0, at_[0], k * sinf(turn), k * cosf(turn), 0, at_[1], 0, 0, 1, 0
    };
    set(pane, 0x70, g, sizeof g);
    w8(pane, PANE_FLAGS, PANE_VISIBLE | 0x80);
    w8(pane, 0x5a, 0xff);
}

static void moved(const uint8_t *from, float x, float y, float to[2]) {
    float g[12];
    memcpy(g, from + 0x70, sizeof g);
    to[0] = (g[0] * x) + (g[1] * y) + g[3];
    to[1] = (g[4] * x) + (g[5] * y) + g[7];
}

/* the screen's update, its parts', the layout's calculation */
static void calc_map(int mini, float x, float z, float scale, float heading) {
    const float centre[2] = {x, 0 - z};
    set(w->screen, MAP_SCREEN_CENTRE, centre, sizeof centre);
    wf(w->screen, MAP_SCREEN_SCALE, scale);
    wf(w->screen, MAP_SCREEN_HEADING, heading);
    const float k = scale * (mini ? 0.9F : 1);
    const float turn = -heading / 57.2957795F;
    uint8_t shared[0x100] = {0};
    const float origin[2] = {mini ? 765 : 0, mini ? -360 : 0};
    matrix(shared, k, turn, origin);
    float at_[2];
    moved(shared, centre[0] * -3, centre[1] * -3, at_);
    for (int i = 0; i < 3; i++) {
        matrix(parts->place[i], k, turn, at_);
    }
    matrix(parts->icons_place, k, turn, at_);
    matrix(parts->group, k, turn, at_);
    for (int i = 0; i < PINS; i++) {
        float pin[2];
        float to[2];
        memcpy(pin, parts->pin[i] + PANE_TRANSLATE, sizeof pin);
        moved(parts->icons_place, pin[0], pin[1], to);
        matrix(parts->pin[i], 1, 0, to);
    }
}

static void child_of(uint8_t *parent, uint8_t *child, uint8_t *before) {
    w64(before ? before + PANE_LINK + 8 : parent + PANE_CHILDREN + 8, 0, at(child + PANE_LINK));
    w64(child, PANE_LINK + 8, at(parent + PANE_CHILDREN));
}

static void parts_new(void) {
    memset(parts, 0, sizeof *parts);
    w64(w->screen, 0x208, at(parts->ground));
    w64(w->screen, 0x210, at(parts->icons));
    w64(parts->icons, 0x38, at(parts->icons_place));
    for (int i = 0; i < 3; i++) {
        w64(parts->ground, 0x27668 + (8 * (size_t)i), at(parts->place[i]));
    }
    child_of(parts->icons_place, parts->group, NULL);
    for (int i = 0; i < PINS; i++) {
        const float x = (float)((i % 6) - 3) * 370 + 90;
        const float z = (float)((i / 6) - 2) * 330 + 60;
        const float place[2] = {3 * x, -3 * z};
        set(parts->pin[i], PANE_TRANSLATE, place, sizeof place);
        child_of(parts->group, parts->pin[i], i ? parts->pin[i - 1] : NULL);
    }
    parts->framework = at(parts->graphics);
    parts->graphics[8] = at(&parts->own_buffer);
    w64(game_main, AT_FRAMEWORK, at(&parts->framework));
    w64(game_main, AT_UI_SCREENS, at(&w->ui_variable));
}

/* ---- the port ---- */
typedef struct {
    _Atomic uint64_t calls;
    void *_Atomic fn;
} Slot;

static Slot nvn_slot[NVN];
static const char *nvn_names[NVN];
static CAMetalLayer *layer;
static id<MTL4CommandQueue> queue;
static id<MTLTexture> ring[QUEUED];
static pthread_mutex_t pq = PTHREAD_MUTEX_INITIALIZER;
static uint64_t pq_in, pq_read, present_n, gen_shown, link_dropped; /* the port's names */
static double shown_at[256];
static _Atomic int hdr, interpolate, discard, display_slow, over;
static uint8_t *drawn_bits; /* the frame's picture, as the game's GPU work makes it */

static uint64_t end_recording(void *buffer) {
    return at(buffer) ^ 1;
}

__attribute__((no_sanitize("thread"))) static float linear(int v) {
    const float c = (float)v / 255;
    return c <= 0.04045F ? c / 12.92F : powf((c + 0.055F) / 1.055F, 2.4F);
}

__attribute__((no_sanitize("thread"))) static void upload(id<MTLTexture> t) {
    if (t.pixelFormat == MTLPixelFormatBGRA8Unorm) {
        [t replaceRegion:MTLRegionMake2D(0, 0, W, H) mipmapLevel:0 withBytes:drawn_bits bytesPerRow:W * 4];
        return;
    }
    static __fp16 wide[W * H * 4];
    float table[256];
    for (int i = 0; i < 256; i++) {
        table[i] = linear(i);
    }
    for (int i = 0; i < W * H; i++) {
        for (int c = 0; c < 3; c++) {
            wide[(4 * i) + c] = (__fp16)table[drawn_bits[(4 * i) + 2 - c]];
        }
        wide[(4 * i) + 3] = 1;
    }
    [t replaceRegion:MTLRegionMake2D(0, 0, W, H) mipmapLevel:0 withBytes:wide bytesPerRow:(NSUInteger)W * 8];
}

static id<MTLTexture> ring_at(uint64_t ticket) {
    const MTLPixelFormat want = atomic_load(&hdr) ? MTLPixelFormatRGBA16Float : MTLPixelFormatBGRA8Unorm;
    id<MTLTexture> t = ring[ticket % QUEUED];
    if (t.pixelFormat != want) {
        MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:want
                                                                                     width:W
                                                                                    height:H
                                                                                 mipmapped:NO];
        d.storageMode = MTLStorageModeShared;
        d.usage = MTLTextureUsageShaderRead;
        ring[ticket % QUEUED] = t = [layer.device newTextureWithDescriptor:d];
    }
    return t;
}

static void queue_present(void *q, void *win, int index) {
    (void)q;
    (void)win;
    (void)index;
    if (atomic_exchange(&discard, 0)) {
        return; /* (mtl_present with g_present_discard) */
    }
    @autoreleasepool {
        upload(ring_at(__atomic_load_n(&pq_in, __ATOMIC_RELAXED) + 1));
    }
    pthread_mutex_lock(&pq);
    __atomic_fetch_add(&pq_in, 1, __ATOMIC_RELEASE);
    pthread_mutex_unlock(&pq);
}

typedef struct {
    uint64_t game_frames, generated, merged, rest[5];
    int scene[2];
} Counters;

static void sr_counters(Counters *c) {
    *c = (Counters){
        .game_frames = __atomic_load_n(&pq_in, __ATOMIC_RELAXED),
        .generated = __atomic_load_n(&gen_shown, __ATOMIC_RELAXED),
        .merged = __atomic_load_n(&link_dropped, __ATOMIC_RELAXED)
    };
}

static uint64_t present_count(void) {
    return present_n;
}

static double presented_time(uint64_t n) {
    return shown_at[n % 256];
}

static void *metal_layer(void) {
    return (__bridge void *)layer;
}

static float aspect_now(void) {
    return 0;
}

static void hdr_parameters(float *v) {
    for (int i = 0; i < 13; i++) {
        v[i] = 1;
    }
}

static float headroom(void) {
    return 2;
}

/* what the library adds, by the game's and the port's threads */
enum {
    COSTS = 20000
};
static uint64_t cost_end[COSTS], cost_frame[COSTS];
static _Atomic uint64_t cost_signal[COSTS];
static int ends, frames_;
static _Atomic int signals;

static void present_now(uint64_t ticket, int between) {
    static id<MTL4CommandAllocator> allocator[3];
    static id<MTL4CommandBuffer> buffer[3];
    static dispatch_semaphore_t free_[3];
    const int i = (int)(present_n % 3);
    present_n++;
    if (between) {
        __atomic_fetch_add(&gen_shown, 1, __ATOMIC_RELAXED);
    }
    if (!allocator[i]) {
        allocator[i] = [layer.device newCommandAllocator];
        buffer[i] = [layer.device newCommandBuffer];
        free_[i] = dispatch_semaphore_create(1);
    }
    const MTLPixelFormat want = atomic_load(&hdr) ? MTLPixelFormatRGBA16Float : MTLPixelFormatBGRA8Unorm;
    if (layer.pixelFormat != want) {
        layer.pixelFormat = want;
    }
    id<CAMetalDrawable> d = [layer nextDrawable];
    if (!d) {
        return;
    }
    dispatch_semaphore_t done = free_[i];
    dispatch_semaphore_wait(done, DISPATCH_TIME_FOREVER);
    [allocator[i] reset];
    [queue waitForDrawable:d];
    id<MTL4CommandBuffer> cb = buffer[i];
    [cb beginCommandBufferWithAllocator:allocator[i]];
    id<MTLResidencySet> set = [layer.device newResidencySetWithDescriptor:[MTLResidencySetDescriptor new] error:nil];
    id<MTLTexture> from = ring[ticket % QUEUED];
    [set addAllocation:from];
    [set commit];
    [cb useResidencySet:set];
    if (from.pixelFormat == d.texture.pixelFormat) {
        id<MTL4ComputeCommandEncoder> e = [cb computeCommandEncoder];
        [e copyFromTexture:from
                sourceSlice:0
                sourceLevel:0
               sourceOrigin:MTLOriginMake(0, 0, 0)
                 sourceSize:MTLSizeMake(W, H, 1)
                  toTexture:d.texture
           destinationSlice:0
           destinationLevel:0
          destinationOrigin:MTLOriginMake(0, 0, 0)];
        [e endEncoding];
    }
    [cb endCommandBuffer];
    MTL4CommitOptions *o = [MTL4CommitOptions new];
    [o addFeedbackHandler:^(id<MTL4CommitFeedback> f) {
        if (f.error) {
            printf("the port's copy: %s\n", f.error.localizedDescription.UTF8String);
        }
        (void)set;
        dispatch_semaphore_signal(done);
    }];
    const id<MTL4CommandBuffer> all[1] = {cb};
    [queue commit:all count:1 options:o];
    const uint64_t start = zn_now_ns();
    [queue signalDrawable:d];
    if (atomic_load(&signals) < COSTS) {
        atomic_store(&cost_signal[atomic_fetch_add(&signals, 1)], zn_now_ns() - start);
    }
    [d addPresentedHandler:^(id<MTLDrawable> x) {
        shown_at[ticket % 256] = between ? 0 : x.presentedTime;
    }];
    [d present];
}

static void *link_main(void *none) {
    (void)none;
    pthread_setname_np("present link");
    int between_shown = 0;
    while (!atomic_load(&over)) {
        usleep(atomic_load(&display_slow) ? 21000 : 7000 + arc4random_uniform(2500));
        pthread_mutex_lock(&pq);
        if (pq_read == pq_in) {
            pthread_mutex_unlock(&pq);
            continue;
        }
        const uint64_t first = pq_read + 1;
        const uint64_t ticket = pq_in;
        const int between = atomic_load(&interpolate) && !between_shown;
        between_shown = between;
        pq_read = between ? pq_in - 1 : pq_in;
        __atomic_fetch_add(&link_dropped, ticket - first, __ATOMIC_RELAXED);
        pthread_mutex_unlock(&pq);
        @autoreleasepool {
            present_now(ticket, between);
        }
    }
    return NULL;
}

/* ---- the game's picture, by its panes' matrices ---- */
#define PIXELS __attribute__((no_sanitize("thread"))) /* (a million a picture: nothing of the library's in them) */

PIXELS static uint32_t noise(int x, int y) {
    uint32_t h = ((uint32_t)x * 374761393U) + ((uint32_t)y * 668265263U);
    h = (h ^ (h >> 13)) * 1274126177U;
    return (h ^ (h >> 16)) & 255;
}

PIXELS static float ground_at(float x, float y) {
    const float fx = floorf(x);
    const float fy = floorf(y);
    const float ax = x - fx;
    const float ay = y - fy;
    const int ix = (int)fx;
    const int iy = (int)fy;
    const float top = ((float)noise(ix, iy) * (1 - ax)) + ((float)noise(ix + 1, iy) * ax);
    const float low = ((float)noise(ix, iy + 1) * (1 - ax)) + ((float)noise(ix + 1, iy + 1) * ax);
    return (top * (1 - ay)) + (low * ay);
}

static int is_mini;

PIXELS static void ground_row(void *matrix_, size_t row) {
    const float *g = matrix_;
    const float k2 = (g[0] * g[0]) + (g[4] * g[4]);
    const float cell = is_mini ? 60 : 120; /* the ground's noise, in a pane's units */
    uint8_t *p = drawn_bits + (row * W * 4);
    const float uy = (((float)H / 2) - ((float)row + 0.5F)) * 1.5F;
    for (int c = 0; c < W; c++, p += 4) {
        const float ux = (((float)c + 0.5F) - ((float)W / 2)) * 1.5F;
        const float dx = ux - g[3];
        const float dy = uy - g[7];
        const float x = ((g[0] * dx) + (g[4] * dy)) / k2;
        const float y = ((g[1] * dx) + (g[5] * dy)) / k2;
        const float v = 40 + (0.45F * ground_at(x / cell, y / cell));
        p[0] = (uint8_t)(v * 0.6F);
        p[1] = p[2] = (uint8_t)v;
        p[3] = 255;
    }
}

PIXELS static void draw_game(void) {
    static float ground[12];
    const uint32_t l = *(const uint32_t *)(const void *)(w->screen + MAP_SCREEN_LAYER);
    memcpy(ground, parts->place[l] + 0x70, sizeof ground);
    float pin[PINS][2];
    for (int i = 0; i < PINS; i++) {
        float m[12];
        memcpy(m, parts->pin[i] + 0x70, sizeof m);
        pin[i][0] = m[3];
        pin[i][1] = m[7];
    }
    dispatch_apply_f(H, dispatch_get_global_queue(QOS_CLASS_USER_INTERACTIVE, 0), ground, ground_row);
    for (int i = 0; i < PINS; i++) {
        const float cx = (pin[i][0] / 1.5F) + ((float)W / 2);
        const float cy = ((float)H / 2) - (pin[i][1] / 1.5F);
        for (int y = (int)cy - 7; y <= (int)cy + 7; y++) {
            for (int x = (int)cx - 7; x <= (int)cx + 7; x++) {
                if (x < 0 || y < 0 || x >= W || y >= H) {
                    continue;
                }
                const float a = fminf(fmaxf(5.5F - hypotf((float)x + 0.5F - cx, (float)y + 0.5F - cy), 0), 1);
                uint8_t *p = drawn_bits + ((((size_t)y * W) + (size_t)x) * 4);
                p[0] = (uint8_t)((float)p[0] * (1 - a));
                p[1] = (uint8_t)(((float)p[1] * (1 - a)) + (255 * a));
                p[2] = (uint8_t)((float)p[2] * (1 - a));
            }
        }
    }
}

/* ---- the frame ---- */
static void (*lib_frame)(void);
static int (*lib_request)(const char *line, char *out, size_t n);
static const ZNBulkMarkers *lib_surface;
static uint32_t lib_on = 1;
static dispatch_semaphore_t give, given;
static _Atomic int early; /* the calc runs before the frame handlers: what the library must notice */
static float seconds, map_x, map_z, map_scale = 0.1F, map_heading;
static int mode; /* 0 at rest, 1 fast pan with turns, 2 and zoom, 3 the minimap */

static void *swap_main(void *none) {
    (void)none;
    for (;;) {
        dispatch_semaphore_wait(give, DISPATCH_TIME_FOREVER);
        if (atomic_load(&over)) {
            return NULL;
        }
        usleep(arc4random_uniform(2500)); /* nvnQueueSubmitCommands, its replay */
        ((void (*)(void *, void *, int))atomic_load(&nvn_slot[77].fn))(NULL, NULL, 0);
        dispatch_semaphore_signal(given);
    }
}

static void calc(float dt) {
    static float way = 1;
    seconds += dt;
    if (mode == 1 || mode == 2) { /* 1800 UI units a second at any zoom, turned round now and then */
        if (arc4random_uniform(18) == 0) {
            way = -way;
        }
        map_x += way * 1800 * dt / (3 * map_scale);
        map_z += way * 700 * dt / (3 * map_scale);
        if (fabsf(map_x) > 700) {
            way = map_x > 0 ? -1 : 1;
        }
        map_z = fmaxf(fminf(map_z, 500), -500);
    }
    if (mode == 2) {
        map_scale = 0.22F + (0.12F * sinf(seconds * 9));
    }
    if (mode == 3) {
        map_x += 90 * dt;
        map_heading = 170 * sinf(seconds * 3);
        map_scale = 0.14F;
    }
    calc_map(is_mini, map_x, map_z, map_scale, map_heading);
}

static uint64_t end_of(void *buffer) {
    const uint64_t start = zn_now_ns();
    const uint64_t handle = ((uint64_t (*)(void *))atomic_load(&nvn_slot[300].fn))(buffer);
    if (buffer == &parts->own_buffer && ends < COSTS) {
        cost_end[ends++] = zn_now_ns() - start;
    }
    return handle;
}

static int by_time(const void *a, const void *b) {
    const uint64_t x = *(const uint64_t *)a;
    const uint64_t y = *(const uint64_t *)b;
    return (x > y) - (x < y);
}

static void costs_now(const char *when) {
    static uint64_t signal_now[COSTS];
    for (int i = 0; i < COSTS; i++) {
        signal_now[i] = atomic_load(&cost_signal[i]);
    }
    uint64_t *const all[3] = {cost_end, cost_frame, signal_now};
    const int n[3] = {ends, frames_, signals};
    const char *const what[3] = {"the draw's end", "the frame's handler", "the present thread"};
    for (int i = 0; i < 3; i++) {
        qsort(all[i], (size_t)n[i], sizeof(uint64_t), by_time);
        printf(
            "%s, %s: p50 %.1f us, p99 %.1f us\n",
            when,
            what[i],
            (double)all[i][n[i] / 2] / 1e3,
            (double)all[i][n[i] * 99 / 100] / 1e3
        );
    }
    ends = frames_ = signals = 0;
}

static void play(int n) {
    for (int i = 0; i < n; i++) {
        @autoreleasepool {
            draw_game();
            check("other buffers' calls go through", end_of(&parts->other_buffer) == (at(&parts->other_buffer) ^ 1));
            check("and the frame's own", end_of(&parts->own_buffer) == (at(&parts->own_buffer) ^ 1));
            atomic_store(&discard, arc4random_uniform(40) == 0);
            dispatch_semaphore_signal(give);
            if (atomic_load(&early)) {
                calc(0.009F);
            }
            const uint64_t start = zn_now_ns();
            lib_frame();
            if (frames_ < COSTS) {
                cost_frame[frames_++] = zn_now_ns() - start;
            }
            if (!atomic_load(&early)) {
                calc(0.006F + (0.00001F * (float)arc4random_uniform(600)));
            }
            dispatch_semaphore_wait(given, DISPATCH_TIME_FOREVER);
            CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.001, true);
        }
    }
}

/* ---- the host ---- */
static char answer[4096];

static int ask(const char *line) {
    return lib_request(line, answer, sizeof answer);
}

static unsigned long long number_after(const char *word) {
    const char *p = strstr(answer, word);
    return p ? strtoull(p + strlen(word), NULL, 10) : ~0ULL;
}

static int says(const char *text) {
    ask("bulk_markers status");
    return strstr(answer, text) != NULL;
}

#define soon(what, cond)                               \
    do {                                               \
        const uint64_t till_ = zn_now_ns() + ZN_S(60); \
        int so_ = (cond) != 0;                         \
        while (!so_ && zn_now_ns() < till_) {          \
            play(1);                                   \
            so_ = (cond) != 0;                         \
        }                                              \
        check(what, so_);                              \
    } while (0)

static void h_on_frame_(void (*fn)(void)) {
    lib_frame = fn;
}

static void h_on_request_(const char *word, int (*fn)(const char *, char *, size_t)) {
    (void)word;
    lib_request = fn;
}

static uint32_t *h_sw_(const char *key) {
    (void)key;
    return &lib_on;
}

static int h_provide_(const char *name, int version, const void *fns, size_t size) {
    (void)name;
    (void)version;
    (void)size;
    lib_surface = fns;
    return 1;
}

static float link_y = 100; /* the player's height; a NaN: there is none */
static int link_asked;

static int link_pos(float *xyz) {
    link_asked++;
    xyz[0] = xyz[2] = 0;
    xyz[1] = link_y;
    return link_y == link_y;
}

/* the player's armor, as the game's data has it: read by any thread but the game's own and the present's */
enum { PLACES = 300 };
static _Atomic(const char *) pouch[PLACES];
static _Atomic int no_pouch, pouch_reads, wrong_thread;
static pthread_t main_thread, link_thread, swap_thread;

static int here(void) {
    const pthread_t me = pthread_self();
    const int wrong = pthread_equal(me, main_thread) || pthread_equal(me, link_thread) || pthread_equal(me, swap_thread);
    atomic_fetch_add(&wrong_thread, wrong);
    return !atomic_load(&no_pouch);
}

static int gd_size_(const char *path) {
    return here() && strcmp(path, "Pouch.Armor.Content") == 0 ? PLACES : 0;
}

static int gd_get_string_(const char *path, char *out) {
    int i = -1;
    int end = 0;
    out[0] = 0;
    if (!here() || sscanf(path, "Pouch.Armor.Content[%d].Name%n", &i, &end) != 1 || path[end] || i < 0 || i >= PLACES) {
        return 0;
    }
    atomic_fetch_add(&pouch_reads, 1);
    const char *id = atomic_load(&pouch[i]);
    snprintf(out, SDK_NAME, "%s", id ? id : "");
    return 1;
}

static void (*on_load[2])(const char *name, const void *data, size_t n);

static void h_on_event_(const char *name, void (*fn)(const char *name, const void *data, size_t n)) {
    on_load[strcmp(name, "game_loaded") == 0] = fn;
}

static void tell(int loaded) {
    const int slot = 1;
    on_load[loaded](loaded ? "game_loaded" : "store_loaded", &slot, sizeof slot);
}

static const void *h_use_(const char *name, int version) {
    static SDK sdk;
    sdk.gd_size = gd_size_;
    sdk.gd_get_string = gd_get_string_;
    sdk.player_pos = link_pos;
    sdk.gd_get_bool = sdk_gd_get_bool;
    return strcmp(name, "sdk") == 0 && version == SDK_VERSION ? &sdk : NULL;
}

static const double *h_value_(const char *key, const char *title, double lo, double hi, double fallback) {
    static double reach = 6;
    static double hold = 4;
    (void)title;
    (void)lo;
    (void)hi;
    (void)fallback;
    return strcmp(key, "bulk_markers.reach") == 0 ? &reach : &hold;
}

static int said_in; /* "map_overlays": the library is in, the owners may give theirs */

static void h_emit_(const char *name, const void *data, size_t n) {
    said_in += strcmp(name, "map_overlays") == 0 && !data && !n;
}

static uint64_t sym_all(const char *name) {
    return strcmp(name, "ui_screens") == 0 ? AT_UI_SCREENS : 0x180;
}

static uint32_t broken_word; /* main+ of a word that is not the game's */

static uint32_t h_word_(uint64_t off) {
    uint32_t v = 0;
    memcpy(&v, game_main + off, sizeof v);
    return off == broken_word ? v + 1 : v;
}

static int h_read_(uint64_t a, void *out, size_t n) {
    mach_vm_size_t got = 0;
    return !mach_vm_read_overwrite(mach_task_self(), a, n, (mach_vm_address_t)(uintptr_t)out, &got) && got == n;
}

static void *h_upstream_(const char *name) {
    static const struct {
        const char *name;
        void *p;
    } all[] = {
        {"nvn_slot", (void *)nvn_slot},
        {"nvn_names", (void *)(uintptr_t)nvn_names},
        {"mtl_sr_counters", (void *)(uintptr_t)sr_counters},
        {"mtl_present_count", (void *)(uintptr_t)present_count},
        {"mtl_presented_time", (void *)(uintptr_t)presented_time},
        {"front_metal_layer", (void *)(uintptr_t)metal_layer},
        {"runtime_aspect_now", (void *)(uintptr_t)aspect_now},
        {"front_hdr_parameters", (void *)(uintptr_t)hdr_parameters},
        {"front_hdr_headroom", (void *)(uintptr_t)headroom},
    };
    for (size_t i = 0; i < sizeof all / sizeof all[0]; i++) {
        if (strcmp(all[i].name, name) == 0) {
            return all[i].p;
        }
    }
    return NULL;
}

static void log_out(const char *fmt, ...) {
    va_list a;
    va_start(a, fmt);
    vprintf(fmt, a);
    va_end(a);
    puts("");
}

/* ---- the shots measured ---- */
typedef struct {
    uint8_t *px; /* BGRA */
    int w, h;
} Image;

static Image image_of_file(NSString *path) {
    Image i = {0};
    NSImage *n = [[NSImage alloc] initWithContentsOfFile:path];
    CGImageRef c = [n CGImageForProposedRect:NULL context:nil hints:nil];
    if (c) {
        i.w = (int)CGImageGetWidth(c);
        i.h = (int)CGImageGetHeight(c);
        i.px = calloc((size_t)i.w * (size_t)i.h, 4);
        CGColorSpaceRef rgb = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
        CGContextRef to = CGBitmapContextCreate(
            i.px,
            (size_t)i.w,
            (size_t)i.h,
            8,
            (size_t)i.w * 4,
            rgb,
            (CGBitmapInfo)kCGImageAlphaNoneSkipFirst | (CGBitmapInfo)kCGBitmapByteOrder32Little
        );
        CGContextDrawImage(to, CGRectMake(0, 0, i.w, i.h), c);
        CGContextRelease(to);
        CGColorSpaceRelease(rgb);
    }
    return i;
}

PIXELS static float green(const uint8_t *p) {
    return fmaxf((float)p[1] - fmaxf(p[0], p[2]) - 60, 0);
}

/* (over an HDR picture an edge is laid in linear light: weighed so too, or a pixel half covered counts as most) */
PIXELS static float pink(const uint8_t *p) {
    if (atomic_load(&hdr)) {
        return fmaxf((fminf(linear(p[2]), linear(p[0])) - linear(p[1])) * 255, 0);
    }
    return fmaxf(fminf(p[2], p[0]) - (float)p[1] - 40, 0);
}

/* the weighted middle round (x, y) within r: the weight */
PIXELS static float middle(const Image *i, float x, float y, int r, float (*of)(const uint8_t *), float out[2]) {
    double sum = 0;
    double sx = 0;
    double sy = 0;
    for (int v = (int)y - r; v <= (int)y + r; v++) {
        for (int u = (int)x - r; u <= (int)x + r; u++) {
            if (u >= 0 && v >= 0 && u < i->w && v < i->h) {
                const double a = (double)of(i->px + ((((size_t)v * (size_t)i->w) + (size_t)u) * 4));
                sum += a;
                sx += a * (u + 0.5);
                sy += a * (v + 0.5);
            }
        }
    }
    out[0] = (float)(sx / fmax(sum, 1e-9));
    out[1] = (float)(sy / fmax(sum, 1e-9));
    return (float)sum;
}

typedef struct {
    int pictures, icons, missing;
    double sum, most, dx, dy;
} Off;

/* each icon of the game's in one picture against the ring in another */
PIXELS static void compare(const Image *game, const Image *marks, Off *off) {
    static uint8_t seen[W * H];
    memset(seen, 0, sizeof seen);
    off->pictures++;
    for (int y = 0; y < game->h; y++) {
        for (int x = 0; x < game->w; x++) {
            if (seen[(y * W) + x] || green(game->px + ((((size_t)y * (size_t)game->w) + (size_t)x) * 4)) < 100) {
                continue;
            }
            float icon[2];
            float around[2];
            (void)middle(game, (float)x, (float)y + 5, 9, green, icon);
            for (int v = (int)icon[1] - 9; v <= (int)icon[1] + 9; v++) {
                for (int u = (int)icon[0] - 9; u <= (int)icon[0] + 9; u++) {
                    if (u >= 0 && v >= 0 && u < W && v < H) {
                        seen[(v * W) + u] = 1;
                    }
                }
            }
            /* (whole rings only: by the edge a middle is not one) */
            const float mini[2] = {((icon[0] - ((float)W / 2)) * 1.5F) - 765, ((((float)H / 2) - icon[1]) * 1.5F) + 360};
            if (is_mini && hypotf(mini[0], mini[1]) > 124.5F - 21) {
                continue; /* (outside its circle, or cut by it) */
            }
            if (icon[0] < 22 || icon[1] < 22 || icon[0] > (float)game->w - 22 || icon[1] > (float)game->h - 22) {
                continue;
            }
            off->icons++;
            if (middle(marks, icon[0], icon[1], 20, pink, around) < 2000) {
                off->missing++;
                continue;
            }
            off->dx += (double)(around[0] - icon[0]);
            off->dy += (double)(around[1] - icon[1]);
            const double d = (double)hypotf(around[0] - icon[0], around[1] - icon[1]);
            off->sum += d;
            off->most = fmax(off->most, d);
        }
    }
}

static const char *folder;

/* the next n pictures of a way of moving: rings on the icons in each; and against the picture shown before */
static void measured(const char *name, int n, int least_icons) {
    NSString *where = [NSString stringWithFormat:@"%s/%s", folder, name];
    [NSFileManager.defaultManager removeItemAtPath:where error:nil];
    [NSFileManager.defaultManager createDirectoryAtPath:where
                            withIntermediateDirectories:YES
                                             attributes:nil
                                                  error:nil];
    char line[1400];
    snprintf(line, sizeof line, "bulk_markers shots %d %s", n, where.UTF8String);
    check("shots asked for", ask(line));
    NSArray<NSString *> *files = nil;
    for (int i = 0; i < 3000 && files.count < (NSUInteger)n * 2; i++) {
        play(1);
        files = [[NSFileManager.defaultManager contentsOfDirectoryAtPath:where error:nil]
            filteredArrayUsingPredicate:[NSPredicate predicateWithFormat:@"self endswith '.png'"]];
    }
    usleep(300000);
    files = [files sortedArrayUsingSelector:@selector(compare:)]; /* 00000012-game.png, 00000012-marks.png */
    check("every picture", files.count == (NSUInteger)n * 2);
    Off same = {0};
    Off before = {0};
    Image was = {0};
    for (NSUInteger i = 0; i + 1 < files.count; i += 2) {
        @autoreleasepool {
            Image game = image_of_file([where stringByAppendingPathComponent:files[i]]);
            Image marks = image_of_file([where stringByAppendingPathComponent:files[i + 1]]);
            check("the picture's size", game.w == W && marks.h == H);
            compare(&game, &marks, &same);
            if (was.px) {
                compare(&game, &was, &before);
            }
            free(was.px);
            free(game.px);
            was = marks;
        }
    }
    free(was.px);
    const double mean = same.sum / fmax(same.icons - same.missing, 1);
    printf(
        "%s: %d icons in %d pictures, ring off icon %.3f px in the middle (%.3f, %.3f), %.3f at most, %d without; "
        "by the picture before: %.1f in the middle, %.1f at most, %d without\n",
        name,
        same.icons,
        same.pictures,
        mean,
        same.dx / fmax(same.icons - same.missing, 1),
        same.dy / fmax(same.icons - same.missing, 1),
        same.most,
        same.missing,
        before.sum / fmax(before.icons - before.missing, 1),
        before.most,
        before.missing
    );
    check("icons to look at", same.icons >= least_icons);
    check("each has its ring", same.missing == 0);
    check("on it, within half a pixel, in every picture", same.most <= 0.5);
    check("a frame's lag would be seen", before.most > 3 || before.missing > 0);
    if (strncmp(name, "pan", 3) != 0) { /* (those two are check_shots' too; some 100 MB each) */
        [NSFileManager.defaultManager removeItemAtPath:where error:nil];
    }
}

PIXELS static float blue(const uint8_t *p) {
    return fmaxf((float)p[0] - (float)p[2] - 60, 0);
}

/* a route 165 m south of each row of the game's icons: in every picture as far under each icon as the zoom says */
static void route_in_step(int n) {
    NSString *where = [NSString stringWithFormat:@"%s/route", folder];
    [NSFileManager.defaultManager removeItemAtPath:where error:nil];
    char line[1400];
    snprintf(line, sizeof line, "bulk_markers shots %d %s", n, where.UTF8String);
    check("shots asked for", ask(line));
    NSArray<NSString *> *files = nil;
    for (int i = 0; i < 3000 && files.count < (NSUInteger)n * 2; i++) {
        play(1);
        files = [[NSFileManager.defaultManager contentsOfDirectoryAtPath:where error:nil]
            filteredArrayUsingPredicate:[NSPredicate predicateWithFormat:@"self endswith '.png'"]];
    }
    usleep(300000);
    files = [files sortedArrayUsingSelector:@selector(compare:)];
    const float under = 165 * 3 * map_scale / 1.5F;
    double most = 0;
    double sum = 0;
    int looked = 0;
    int missing = 0;
    for (NSUInteger i = 0; i + 1 < files.count; i += 2) {
        @autoreleasepool {
            Image game = image_of_file([where stringByAppendingPathComponent:files[i]]);
            Image marks = image_of_file([where stringByAppendingPathComponent:files[i + 1]]);
            for (int y = 30; y < H - 60; y++) {
                for (int x = 30; x < W - 30; x++) {
                    const uint8_t *q = game.px + ((((size_t)y * W) + (size_t)x) * 4);
                    if (green(q) < 100 || green(q - 4) >= 100 || green(q - (4 * W)) >= 100) {
                        continue; /* (its first pixel) */
                    }
                    float icon[2];
                    float laid[2];
                    (void)middle(&game, (float)x, (float)y + 5, 9, green, icon);
                    if (hypotf((float)x - icon[0], (float)y - icon[1]) > 7 || icon[1] < (float)y + 3) {
                        continue;
                    }
                    if (middle(&marks, icon[0], icon[1] + under, 9, blue, laid) < 1000) {
                        missing++;
                    } else {
                        const double d = (double)fabsf(laid[1] - icon[1] - under);
                        most = fmax(most, d);
                        sum += d;
                        looked++;
                    }
                }
            }
            free(game.px);
            free(marks.px);
        }
    }
    printf("a route under the icons: %d looked at, off %.3f px in the middle, %.3f at most, %d without\n", looked,
           sum / fmax(looked, 1), most, missing);
    check("the route in step with the map", looked > 200 && !missing && most <= 0.5);
    [NSFileManager.defaultManager removeItemAtPath:where error:nil];
}

static int batch_of_heights(void) {
    ZNBulkPlace place[3 + 80];
    for (int i = 0; i < 83; i++) {
        place[i] = (ZNBulkPlace){.x = (float)(i - 1) * 200, .y = i == 0 ? 40 : 160, .z = -500, .layer = 1};
        if (i == 2) {
            place[i].y = NAN;
        }
        if (i > 2) { /* a heap of them, all above */
            place[i] = (ZNBulkPlace){.x = 300 + (float)(i % 9), .y = 200 + (float)i, .z = 300 + (float)(i / 9), .layer = 1};
        }
        place[i].label = i < 3 ? "Truhe" : NULL;
    }
    static float solid[4][2][2];
    ZNBulkRoute way[5];
    for (int i = 0; i < 4; i++) {
        solid[i][0][0] = -4000;
        solid[i][1][0] = 4000;
        solid[i][0][1] = solid[i][1][1] = (float)(i - 2) * 330 + 60 + 165;
        way[i] = (ZNBulkRoute){.xz = solid[i][0], .points = 2, .layer = 1, .color = 1, .width = 5};
    }
    static const float bent[4][2] = {{-900, -700}, {-300, 600}, {200, -600}, {1000, 700}};
    way[4] = (ZNBulkRoute){.xz = bent[0], .points = 4, .layer = 2, .color = 0, .width = 4, .dashed = 1};
    static const uint32_t colors[2] = {0xffd23cffU, 0x2080ffffU};
    const ZNBulkBatch all = {place, 83, way, 5, colors, 2};
    return lib_surface->replace_all(&all);
}

static unsigned long long unseen(void) {
    ask("bulk_markers status");
    return number_after("draw was not seen ");
}

static int original(void) {
    Method m = class_getInstanceMethod(object_getClass(queue), @selector(signalDrawable:));
    Dl_info i = {0};
    const int metal = dladdr((void *)(uintptr_t)method_getImplementation(m), &i) && !strstr(i.dli_fname, "bulk");
    return metal && atomic_load(&nvn_slot[300].fn) == (void *)(uintptr_t)end_recording
        && atomic_load(&nvn_slot[77].fn) == (void *)(uintptr_t)queue_present;
}

static NSView *its_view(void) {
    for (NSView *v in layer.delegate ? ((NSView *)layer.delegate).subviews : @[]) {
        if ([NSStringFromClass(v.class) hasPrefix:@"ZNBulk"]) {
            return v;
        }
    }
    return nil;
}

static void map_is(int mini) {
    is_mini = mini;
    mode = 0;
    map_heading = 0;
    wf(w->anim, MAP_ANIM_FRAME, mini ? MINIMAP_AT_REST : 0);
    calc(0);
}

static void *open_lib(const char *path, const ZNHost *h) {
    void *d = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (!d) {
        puts(dlerror());
        exit(1);
    }
    int n = 0;
    const ZNMod *m = ((const ZNMod *(*)(int *))dlsym(d, "zn_module"))(&n);
    check("one mod, installed", n == 1 && m->install(h));
    return d;
}

static const char *batch(const char *name, int n, const char *label) {
    static char path[1200];
    snprintf(path, sizeof path, "%s/%s", folder, name);
    FILE *f = fopen(path, "w");
    fprintf(f, "zonai-markers\t1\ncategory\tff9b2fff\tErz\ncategory\t4fc3ffff\tPilz\n");
    for (int i = 0; i < n; i++) {
        fprintf(
            f,
            "%d\t%d\t1\t%d\t%s\n",
            ((i % 90) - 45) * 90 + (i % 7),
            ((i / 90) - (n / 180)) * 90 % 3900 + (i % 5),
            i % 2,
            label
        );
    }
    fprintf(f, "end\t%d\n", n);
    fclose(f);
    return path;
}

static int load(const char *path) {
    char line[1400];
    snprintf(line, sizeof line, "bulk_markers load %s", path);
    return ask(line);
}

static void one_picture(const char *name) { /* kept, to look at */
    char line[1400];
    NSString *where = [NSString stringWithFormat:@"%s/%s", folder, name];
    [NSFileManager.defaultManager removeItemAtPath:where error:nil];
    [NSFileManager.defaultManager createDirectoryAtPath:where
                            withIntermediateDirectories:YES
                                             attributes:nil
                                                  error:nil];
    snprintf(line, sizeof line, "bulk_markers shots 1 %s", where.UTF8String);
    check("a shot", ask(line));
    play(30);
}

/* a batch of 60 plain marks and four that name armor, the last two things at one giver */
static const char *batch_of_armor(void) {
    static char path[1200];
    snprintf(path, sizeof path, "%s/armor.tsv", folder);
    FILE *f = fopen(path, "w");
    fprintf(f, "zonai-markers\t2\ncategory\t28e5deff\tArmor chest\ncategory\tffa44aff\tArmor reward\n");
    for (int i = 0; i < 60; i++) {
        fprintf(f, "%d\t%d\t%d\t1\t0\n", ((i % 10) - 5) * 120 + 60, 50 + i, ((i / 10) - 3) * 120 + 60);
    }
    fprintf(f, "0\t240\t0\t1\t0\tEmber Trousers (900 Rupees)\n"
               "item\tEmber Trousers (900 Rupees)\tArmor_1061_Lower\tArmor_1062_Lower\n"
               "300\t20\t0\t1\t0\tZora Helm\nitem\tZora Helm\tArmor_006_Head\n"
               "-300\t20\t0\t1\t1\tFroggy Leggings / Froggy Hood\n"
               "item\tFroggy Leggings\tArmor_1046_Lower\nitem\tFroggy Hood\tArmor_1046_Head\n");
    fprintf(f, "end\t63\n");
    fclose(f);
    return path;
}

/* as a request comes: on the socket's thread */
static int load_beside(const char *path) {
    __block int ok = 0;
    dispatch_group_t g = dispatch_group_create();
    dispatch_group_async(g, dispatch_get_global_queue(0, 0), ^{
        ok = load(path);
    });
    dispatch_group_wait(g, DISPATCH_TIME_FOREVER);
    return ok;
}

/* the pictures of the last frames by the library's own record: the marks each had, never one without, never a number
   but these two, the first and then the second */
static void marks_went(const char *what, int from, int to, int pictures_) {
    char line[1400];
    char path[1300];
    snprintf(path, sizeof path, "%s/went.tsv", folder);
    snprintf(line, sizeof line, "bulk_markers trace %s", path);
    check("the pictures' record", ask(line));
    static int marks[4096];
    static int bad[4096];
    char last_why[32] = "-";
    int n = 0;
    FILE *f = fopen(path, "r");
    char row[600];
    (void)!fgets(row, sizeof row, f);
    while (fgets(row, sizeof row, f) && n < 4096) {
        char why[32] = "";
        if (sscanf(row, "%*u %*d %*u %*u %31s %*d %d", why, &marks[n]) == 2) {
            bad[n] = strcmp(why, "drawn") != 0;
            if (bad[n]) {
                snprintf(last_why, sizeof last_why, "%s", why);
            }
            n++;
        }
    }
    fclose(f);
    int wrong = 0;
    int turns = 0;
    const int first = n > pictures_ ? n - pictures_ : 0;
    for (int i = first; i < n; i++) {
        wrong += bad[i] || (marks[i] != from && marks[i] != to);
        turns += i > first && marks[i] != marks[i - 1];
    }
    if (wrong || turns != (from != to)) {
        printf("%s: %d of %d pictures not %d or %d marks, %d changes; without marks last: %s\n", what, wrong, n - first, from, to, turns, last_why);
        for (int i = first; i < n; i++) {
            printf("%d%s ", marks[i], bad[i] ? "!" : "");
        }
        puts("");
    }
    check(what, !wrong && turns == (from != to) && n - first == pictures_);
}

/* one more or one less in the pouch while the map moves: how soon it shows, and no picture between without marks */
static void changes(const char *what, int place, const char *id, const char *now, int from, int to) {
    play(60);
    const uint64_t start = zn_now_ns();
    atomic_store(&pouch[place], id);
    int frames = 0;
    while (!says(now) && zn_now_ns() - start < ZN_S(20)) {
        play(1);
        frames++;
    }
    const double took = (double)(zn_now_ns() - start) / 1e9;
    check(what, says(now));
    play(25);
    printf("%s: %.2f s, %d frames\n", what, took, frames);
    marks_went(what, from, to, 40);
}

static void armor(void) {
    char now[200];
#define HIDDEN(n) (snprintf(now, sizeof now, "%d of 63 markers hidden", n), now)
    link_y = 100;
    map_x = map_z = 0;
    map_scale = 0.1F;
    map_is(0);
    const float cursor[2] = {-300, 0};
    set(w->screen, MAP_SCREEN_CURSOR, cursor, sizeof cursor);
    atomic_store(&pouch[3], "Armor_001_Upper");
    check("armor", load_beside(batch_of_armor()) && number_after("") == 63);
    soon("none of it had: all shown", says("1 pieces in the inventory, 0 of the batch's 4") && says("63 in view"));
    changes("one got: its marker gone", 5, "Armor_1062_Lower", HIDDEN(1), 63, 62);
    check("the count is the batch's", lib_surface->count() == 63);
    soon("both are named", says("tooltip: Froggy Leggings / Froggy Hood"));
    changes("one of two at a giver: the marker stays", 299, "Armor_1046_Lower", "2 of the batch's 4", 62, 62);
    soon("the other is named", says("tooltip: Froggy Hood") && says(HIDDEN(1)));
    one_picture("armor-one-of-two");
    changes("both: gone", 7, "Armor_1046_Head", HIDDEN(2), 62, 61);
    soon("its label with it", says("tooltip: none"));
    changes("sold: back", 7, NULL, HIDDEN(1), 61, 62);
    soon("with that one's label", says("tooltip: Froggy Hood"));
    atomic_store(&pouch[5], NULL); /* sorted: away from one place, in another a little later */
    usleep(120000);
    atomic_store(&pouch[9], "Armor_1061_Lower");
    play(100);
    check("sorted: as it was", says(HIDDEN(1)));

    tell(0);
    atomic_store(&pouch[9], NULL);
    soon("a save loads: every marker", says("a save is loading, all 63 markers shown") && says("63 in view"));
    play(60);
    check("till it is in", says("a save is loading"));
    atomic_store(&pouch[1], "Armor_006_Head");
    tell(1);
    soon("then what that one has", says(HIDDEN(1)) && says("62 in view"));

    atomic_store(&no_pouch, 1);
    soon("no inventory to be read: every marker", says("no inventory to be read, all 63 markers shown") && says("63 in view"));
    soon("their heights as ever", says("heights known: 63; the player's 100.0"));
    atomic_store(&no_pouch, 0);
    soon("there again", says(HIDDEN(1)));

    map_scale = 0.14F;
    map_is(1);
    soon("on the minimap too", says("drawn on the minimap"));
    const int read_before = atomic_load(&pouch_reads);
    check("the same batch again: without it from the first picture", load_beside(batch_of_armor()) && says(HIDDEN(1)));
    check("(read then)", atomic_load(&pouch_reads) > read_before);
    map_is(0);

    /* another batch: the inventory is left alone */
    check("pots", load(batch("pots.tsv", 300, "Kochtopf")));
    play(20);
    const int still = atomic_load(&pouch_reads);
    play(100);
    check("a batch that names nothing: nothing read, nothing said", atomic_load(&pouch_reads) == still && !says("armor:"));
    check("never read by the game's thread, the queue's or the display's", atomic_load(&wrong_thread) == 0);
    check("armor in at the end", load_beside(batch_of_armor()));
    play(10);
    check("cleared", ask("bulk_markers clear") && number_after("") == 63);
    const int after = atomic_load(&pouch_reads);
    play(100);
    check("then nothing is read", atomic_load(&pouch_reads) == after && !says("armor:"));
}

/* owners' overlays beside the search's batch: in and out while the map is shown, no picture without the others' */
static int overlay_beside(const char *owner, const char *text) { /* (as a script's thread gives it) */
    __block int ok = 0;
    dispatch_group_t g = dispatch_group_create();
    dispatch_group_async(g, dispatch_get_global_queue(0, 0), ^{
        ok = text ? lib_surface->overlay_set(owner, text) : lib_surface->overlay_clear(owner);
    });
    dispatch_group_wait(g, DISPATCH_TIME_FOREVER);
    return ok;
}

/* played till so many more pictures had marks (a sanitizer's build shows fewer a frame) */
static void pictures_of(int n) {
    ask("bulk_markers status");
    const unsigned long long till = number_after("own picture: ") + (unsigned long long)n;
    for (int i = 0; i < 4000; i++) {
        play(1);
        ask("bulk_markers status");
        if (number_after("own picture: ") >= till) {
            return;
        }
    }
    check("pictures with marks go on", 0);
}

static void overlays(void) {
    static const char DRAGON[] =
        "zonai-markers\t2\ncategory\tff5a36ff\tA\n-600\t900\t-300\t1\t0\tDinraal - Enter Depths\n600\t-20\t300\t1\t0\tExit\n"
        "route\t1\t0\t4\tsolid\t-600\t-300\t0\t200\t600\t300\nroute\t2\t0\t4\tsolid\t-600\t-300\t600\t300\nend\t2\t2\n";
    static const char CAMP[] = "zonai-markers\t2\ncategory\tffffffff\tA\n30\t-\t-60\t1\t0\tCamp\nend\t1\n";
    int markers = 0;
    int routes = 0;
    int hidden = 0;
    char why[256];
    check("armor", load_beside(batch_of_armor()));
    soon("drawn", says("drawn on the full map"));
    pictures_of(45);
    const int shown = says("1 of 63 markers hidden") ? 62 : 63;
    check("a script's beside it", overlay_beside("dragon_routes", DRAGON));
    pictures_of(10);
    marks_went("an owner's in: the others' stay in every picture", shown, shown + 2, 40);
    soon("its line drawn", says("dragon_routes's own: 2 markers, 2 routes") && says("2 pieces"));
    one_picture("overlay");
    pictures_of(45);
    check("another's", overlay_beside("camp", CAMP));
    pictures_of(10);
    marks_went("a second owner's in", shown + 2, shown + 3, 40);
    check("refused: what it had stays, and why", !overlay_beside("camp", "zonai-markers\t2\nend\t3\n")
          && lib_surface->overlay_state("camp", &markers, &routes, &hidden, why) && markers == 1 && why[0]);
    pictures_of(45);
    check("the first out", overlay_beside("dragon_routes", NULL) && !overlay_beside("dragon_routes", NULL));
    pictures_of(10);
    marks_went("an owner's out: the others' stay", shown + 3, shown + 1, 40);
    pictures_of(45);
    check("the search's cleared", ask("bulk_markers clear") && number_after("") == 63);
    pictures_of(10);
    marks_went("the search's out: the owner's stays", shown + 1, 1, 40);
    map_scale = 0.14F;
    map_is(1);
    soon("on the minimap", says("drawn on the minimap: 1 in view"));
    map_is(0);
    map_scale = 0.1F;
    calc(0);
    check("the last out", overlay_beside("camp", NULL));
    play(3);
    check("nothing in the port's way", original());
}

int main(int argc, char **argv) {
    @autoreleasepool {
        if (argc != 5) {
            return 2;
        }
        [NSApplication sharedApplication];
        folder = argv[3];
        const int fd = open(argv[4], O_RDONLY);
        struct stat st = {0};
        if (fd < 0 || fstat(fd, &st)) {
            printf("no main at %s: not checked\n", argv[4]);
            return 3;
        }
        game_main = mmap(NULL, (size_t)st.st_size, PROT_READ | PROT_WRITE, MAP_PRIVATE, fd, 0); /* a copy of ours */
        NSWindow *window = [[NSWindow alloc] initWithContentRect:NSMakeRect(-8000, -8000, W, H)
                                                       styleMask:NSWindowStyleMaskBorderless
                                                         backing:NSBackingStoreBuffered
                                                           defer:NO];
        window.releasedWhenClosed = NO;
        TOTKInputView *content = [[TOTKInputView alloc] initWithFrame:NSMakeRect(0, 0, W, H)];
        layer = [CAMetalLayer layer];
        layer.device = MTLCreateSystemDefaultDevice();
        layer.pixelFormat = MTLPixelFormatBGRA8Unorm;
        layer.framebufferOnly = NO;
        layer.drawableSize = CGSizeMake(W, H);
        content.wantsLayer = YES;
        content.layer = layer;
        window.contentView = content;
        layer.delegate = (id<CALayerDelegate>)content;
        MTL4CommandQueueDescriptor *q4d = [MTL4CommandQueueDescriptor new]; /* (as the port makes its own) */
        dispatch_queue_t feedback = dispatch_queue_create("feedback", DISPATCH_QUEUE_SERIAL);
        (void)CFBridgingRetain(feedback); /* (the descriptor lets go of one it never took) */
        q4d.feedbackQueue = feedback;
        queue = [layer.device newMTL4CommandQueueWithDescriptor:q4d error:nil];
        if (!queue) {
            puts("no Metal 4: not checked");
            return 3;
        }
        if (layer.residencySet) {
            [queue addResidencySet:layer.residencySet];
        }
        drawn_bits = calloc(W * H, 4);
        for (int i = 0; i < NVN; i++) {
            nvn_names[i] = "nvnSomething";
        }
        nvn_names[77] = "nvnQueuePresentTexture";
        nvn_names[300] = "nvnCommandBufferEndRecording";
        atomic_store(&nvn_slot[77].fn, (void *)(uintptr_t)queue_present);
        atomic_store(&nvn_slot[300].fn, (void *)(uintptr_t)end_recording);
        w = calloc(1, sizeof *w);
        parts = calloc(1, sizeof *parts);
        world_new(MAP_VIEW_FULL, 0, 0, SCALES[1], 0);
        parts_new();
        calc(0);
        static ZNHost h;
        h = (ZNHost){
            .size = sizeof h,
            .abi = ZN_ABI,
            .shapes_test_main = game_main,
            .word = h_word_,
            .read = h_read_,
            .sym = sym_all,
            .log = log_out,
            .keep = keep,
            .shape_marks = marks_here,
            .on_frame = h_on_frame_,
            .on_request = h_on_request_,
            .emit = h_emit_,
            .on_event = h_on_event_,
            .sw = h_sw_,
            .value = h_value_,
            .provide = h_provide_,
            .use = h_use_,
            .upstream = h_upstream_
        };
        zn_host = &h;
        give = dispatch_semaphore_create(0);
        given = dispatch_semaphore_create(0);
        pthread_t swap;
        pthread_t link;
        pthread_create(&swap, NULL, swap_main, NULL);
        pthread_create(&link, NULL, link_main, NULL);
        main_thread = pthread_self();
        link_thread = link;
        swap_thread = swap;

        void *first = open_lib(argv[1], &h);
        play(200);
        costs_now("no batch");
        check("loaded: nothing is in the port's way", original());
        /* (the request waits for a frame: asked on a thread of its own, as the socket's) */
        __block int rings = 0;
        dispatch_group_t asked = dispatch_group_create();
        dispatch_group_async(asked, dispatch_get_global_queue(0, 0), ^{
            rings = ask("bulk_markers pins");
        });
        while (dispatch_group_wait(asked, DISPATCH_TIME_NOW)) {
            play(1);
        }
        puts(answer);
        check("a ring for each icon of the game's", rings && lib_surface->count() == PINS);
        soon("pictures with marks", says("in the game's own picture") && number_after("own picture: ") > 20);
        const unsigned long long first_unseen = unseen();
        mode = 1;
        measured("pan", 60, 300);
        mode = 2;
        measured("pan-and-zoom", 60, 150);
        atomic_store(&display_slow, 1);
        measured("display-slower", 30, 60);
        atomic_store(&display_slow, 0);
        atomic_store(&interpolate, 1);
        play(20);
        measured("with-pictures-between", 40, 60);
        atomic_store(&interpolate, 0);
        play(20);
        atomic_store(&hdr, 1);
        play(20);
        measured("hdr", 30, 60);
        atomic_store(&hdr, 0);
        play(20);
        map_scale = 0.14F;
        map_x = map_z = 0;
        map_is(1);
        mode = 3;
        measured("minimap", 60, 50);
        ask("bulk_markers status");
        puts(answer);
        check("the map never moved before the calc", number_after("frame's calc: ") == 0);
        check("no number other than the port's", number_after("the same, ") == 0);
        check("every draw seen", unseen() == first_unseen);
        atomic_store(&early, 1);
        play(200);
        ask("bulk_markers status");
        check("were it to, it is told", number_after("frame's calc: ") > 0);
        atomic_store(&early, 0);
        char line[1400];
        snprintf(line, sizeof line, "bulk_markers trace %s/trace.tsv", folder);
        check("the pictures' record", ask(line));

        map_x = map_z = 0;
        map_scale = SCALES[1];
        map_is(0);
        w32(w->screen, MAP_SCREEN_LAYER, SDK_MAP_DEPTHS);
        soon("another layer: none of these", says("full map: 0 in view"));
        w32(w->screen, MAP_SCREEN_LAYER, SDK_MAP_SURFACE);
        dialog = 1;
        soon("a dialog", says("in view"));
        play(5);
        dialog = 0;

        /* heights and routes */
        check("a batch with heights and routes", batch_of_heights() == 1 && lib_surface->count() == 83);
        map_scale = 0.1F;
        calc(0);
        soon("told: known, above, below", says("heights known: 82; the player's 100.0, 81 marks above it, 1 below"));
        soon("the routes of this layer", says("routes 5 of 12 places, 4 pieces"));
        puts(answer);
        one_picture("heights");
        link_y = 158; /* he climbs, the map at rest: the one beside him level, the rest as they were */
        soon("said while the map stands still", says("the player's 158.0, 80 marks above it, 1 below"));
        link_y = 500;
        soon("over all of them", says("0 marks above it, 82 below"));
        link_y = NAN;
        soon("no player: plain marks", says("the player's not known: plain marks"));
        link_y = 100;
        const int asked_before = link_asked;
        play(40);
        check("his height asked every fourth frame", link_asked - asked_before <= 11 && link_asked > asked_before);
        mode = 1;
        map_x = map_z = 0;
        route_in_step(40);
        map_is(0);
        map_x = map_z = 0;
        w32(w->screen, MAP_SCREEN_LAYER, SDK_MAP_DEPTHS);
        calc(0);
        soon("a route alone on its layer", says("0 in view") && says("3 pieces"));
        one_picture("route-alone");
        w32(w->screen, MAP_SCREEN_LAYER, SDK_MAP_SURFACE);
        char bad_path[1200];
        snprintf(bad_path, sizeof bad_path, "%s/tall.tsv", folder);
        FILE *tall = fopen(bad_path, "w");
        fprintf(tall, "zonai-markers\t2\ncategory\tffd23cff\tTruhe\n0\t40\t0\t1\t0\tTruhe\n90\t-\t0\t1\t0\n"
                      "route\t1\t0\t4\tdashed\t0\t0\t100\t100\nend\t2\t1\n");
        fclose(tall);
        check("a file of form 2", load(bad_path) && strstr(answer, "2 markers and 1 routes in"));
        soon("its chest under him", says("heights known: 1; the player's 100.0, 0 marks above it, 1 below"));
        check("no colours: refused, the batch stays", !lib_surface->replace_all(&(ZNBulkBatch){.nplaces = 1}));

        armor();
        overlays();
        check("ore", load(batch("ore.tsv", 6700, "Erz")) && number_after("") == 6700);
        const int asked_then = link_asked;
        play(20);
        check("form 1 as before: no heights, the player not asked", !says("heights known") && link_asked <= asked_then + 1);
        play(30);
        mode = 2;
        ends = frames_ = signals = 0;
        play(400);
        costs_now("6700 markers, the map moving");
        map_is(0);
        map_x = map_z = 0;
        map_scale = SCALES[0];
        calc(0);
        soon("all counted", says("markers 6700:") && says("6700 in view") && number_after("6700 in view, ") <= 2048);
        one_picture("ore");
        puts(answer);
        const float cursor[2] = {3, 0 - 2};
        check("pots", load(batch("pots.tsv", 1500, "Kochtopf")));
        set(w->screen, MAP_SCREEN_CURSOR, cursor, sizeof cursor);
        const float near_[2] = {0, 0};
        set(w->screen, MAP_SCREEN_CURSOR, near_, sizeof near_);
        map_scale = 0.12F;
        calc(0);
        soon("each a dot", says("0 groups"));
        for (int i = 0; i < 90 && !says("tooltip: Kochtopf"); i++) { /* the cursor led over the dots */
            const float led[2] = {(float)i, 0 - (float)(i / 3)};
            set(w->screen, MAP_SCREEN_CURSOR, led, sizeof led);
            play(4);
        }
        check("the label under the cursor", says("tooltip: Kochtopf"));
        one_picture("tooltip");
        map_scale = 0.14F;
        map_is(1);
        soon("32 marks at most on the minimap", says("drawn on the minimap") && number_after("in view, ") <= 32);
        one_picture("minimap-marks");
        map_is(0);

        dispatch_group_async(asked, dispatch_get_global_queue(0, 0), ^{
            (void)ask("bulk_markers pins");
        });
        while (dispatch_group_wait(asked, DISPATCH_TIME_NOW)) {
            play(1);
        }
        World *was = malloc(sizeof *w);
        Parts *parts_were = malloc(sizeof *parts);
        memcpy(was, w, sizeof *w);
        memcpy(parts_were, parts, sizeof *parts);
        play(40);
        check(
            "nothing written in the game, its icons among it",
            memcmp(was, w, sizeof *w) == 0 && memcmp(parts_were, parts, sizeof *parts) == 0
        );

        check("cleared", ask("bulk_markers clear"));
        play(3);
        check("without a batch nothing is in the port's way", original());
        check("in", load(batch("pots.tsv", 1500, "Kochtopf")));
        play(5);
        check("in place", !original());
        check("the overlay asked for", ask("bulk_markers path overlay"));
        soon("the old way: its view there, the port left alone", its_view() && original() && says("it trails"));
        check("back", ask("bulk_markers path picture"));
        soon("the new way: the view gone", !its_view() && !original() && says("in the game's own picture"));
        lib_on = 0;
        play(3);
        check("switched off: out", original());
        lib_on = 1;
        play(10);

        ((void (*)(void))dlsym(first, "zn_save"))(); /* loaded again */
        check("the first one out before the next is in", original());
        void *next = open_lib(argv[2], &h);
        check("the next takes a batch", load(batch("pots.tsv", 1500, "Kochtopf")));
        soon("and draws it so", says("in the game's own picture") && number_after("own picture: ") > 5);
        check("unloaded while the inventory is read", load_beside(batch_of_armor()));
        play(10);
        int (*stop)(void) = (int (*)(void))dlsym(next, "zn_stop");
        int landed = 0;
        for (int i = 0; i < 50 && !landed; i++) {
            landed = stop();
            play(1);
        }
        check("unloaded: landed, the port's own again", landed && original());
        const int read_last = atomic_load(&pouch_reads);
        usleep(500000);
        check("and nothing read any more", atomic_load(&pouch_reads) == read_last);
        play(20);

        broken_word = 0x2db58c; /* another build's code */
        void *other = open_lib(argv[1], &h);
        (void)other;
        check("a batch in a main that is not known", load(batch("pots.tsv", 1500, "Kochtopf")));
        soon("the overlay, and said so", says("not the one known") && original());

        atomic_store(&over, 1);
        dispatch_semaphore_signal(give);
        pthread_join(swap, NULL);
        pthread_join(link, NULL);
        printf("the marks in the game's own picture: %s\n", failures ? "FAILED" : "ok");
        return failures != 0;
    }
}
