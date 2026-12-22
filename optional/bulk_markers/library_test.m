/* bulk_markers.dylib as built, in a stand-in for the loader and the game: the map screen of tests/shapes_test.c in
   memory, the SDK's shapes (src/sdk/shapes.c) as another mod's pins, the loader's own marks (ui/marks.m, its runtime
   and renderer), an off-screen window (never shown) whose content is the class the game's is. Checked: nothing read
   or put in the window without a batch; a batch by one request; the layers' order, sizes, clicks let through; the
   tooltip of the mark under the map's cursor, by its settings, gone with panels, dialogs and the map; drawn when the
   view, the batch or the window changed and only then; the full map, the minimap, neither; a bad file; other mods' pins
   the same bytes before, during and after; swaps from another thread; unload, a second generation; nothing written in
   the game; nothing allocated by an unchanged frame. library_test <bulk_markers.dylib> <a second copy of it> <folder
   for files> */
#define main shapes_test_main
#define say  shapes_test_say
#include "../../tests/shapes_test.c" /* NOLINT(bugprone-suspicious-include): its map screen and its checks */
#undef main
#undef say
#define table  loader_table /* (names both have) */
#define frames loader_frames
#define keep   loader_keep
#include "loader/internal.h"
#undef table
#undef frames
#undef keep
#include "loader/ui/marks_rt.h"
#include "loader/ui/ui_int.h"
#include <zonai/bulk_markers.h>

#import <AppKit/AppKit.h>

#include <dlfcn.h>
#include <mach/mach_vm.h>
#include <pthread.h>

/* ---- the loader around its marks ---- */
char dir[1100];
static NSWindow *window;
static _Atomic uint64_t played;

@interface TOTKInputView : NSView
@end
@implementation TOTKInputView
@end

NSWindow *game_window(void) {
    return window;
}

const void *image_of(const void *fn) {
    return fn;
}

int image_in(const void *base) {
    return base != NULL;
}

uint64_t zn_frames(void) {
    return atomic_load(&played);
}

NSString *zn_string(const char *s) {
    return s ? @(s) : nil;
}

void zn_say(const char *fmt, ...) {
    (void)fmt;
}

void say(const char *fmt, ...) {
    (void)fmt;
}

/* ---- the host the library gets ---- */
typedef int (*Request)(const char *line, char *out, size_t n);
static void (*lib_frame)(void);
static Request lib_request;
static const ZNBulkMarkers *lib_surface;
static uint32_t lib_on = 1;

static void h_on_frame_(void (*fn)(void)) {
    lib_frame = fn;
}

static void h_on_request_(const char *word, Request fn) {
    check("its word", strcmp(word, "bulk_markers") == 0);
    lib_request = fn;
}

static uint32_t *h_sw_(const char *key) {
    (void)key;
    return &lib_on;
}

static int h_provide_(const char *name, int version, const void *fns, size_t size) {
    check("its surface", strcmp(name, "bulk_markers") == 0 && version == 1 && size == sizeof(ZNBulkMarkers));
    lib_surface = fns;
    return 1;
}

static const void *h_use_(const char *name, int version) {
    static SDK sdk;
    sdk.gd_get_bool = sdk_gd_get_bool;
    return strcmp(name, "sdk") == 0 && version == SDK_VERSION ? &sdk : NULL;
}

static double reach = 6;
static double hold = 4;

static const double *h_value_(const char *key, const char *title, double lo, double hi, double fallback) {
    check("a setting in its bounds", title && lo <= fallback && fallback <= hi);
    return strcmp(key, "bulk_markers.reach") == 0 ? &reach : &hold;
}

static int said_in; /* "map_overlays": the library is in, the owners may give theirs */

static void h_emit_(const char *name, const void *data, size_t n) {
    said_in += strcmp(name, "map_overlays") == 0 && !data && !n;
}

static uint64_t sym_all(const char *name) {
    return strcmp(name, "ui_screens") == 0 ? AT_UI : 0x180;
}

static void log_out(const char *fmt, ...) {
    va_list a;
    va_start(a, fmt);
    vprintf(fmt, a);
    va_end(a);
    puts("");
}

/* ---- time and the main queue ---- */
static void turn(void) {
    CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.002, true);
}

static char answer[4096];

static int ask(const char *line) {
    return lib_request(line, answer, sizeof answer);
}

static unsigned long long number_after(const char *word) {
    const char *at_word = strstr(answer, word);
    return at_word ? strtoull(at_word + strlen(word), NULL, 10) : ~0ULL;
}

static unsigned long long draws(void) {
    ask("bulk_markers status");
    return number_after("draws ");
}

/* frames as the game runs them, the main thread turning, until the library drew and rests */
static void play(int n) {
    for (int i = 0; i < n; i++) {
        atomic_fetch_add(&played, 1);
        shapes_frame();
        lib_frame();
        turn();
    }
}

/* the frames played till it is so (a sanitizer's build takes its time), 60 s by the clock at most: its first drawing
 * takes 16 there */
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

static int status_says(const char *text) {
    ask("bulk_markers status");
    return strstr(answer, text) != NULL;
}

static NSView *its_view(void) {
    for (NSView *v in window.contentView.subviews) {
        if ([NSStringFromClass(v.class) hasPrefix:@"ZNBulk"]) {
            return v;
        }
    }
    return nil;
}

static CALayer *its_layer(int i) {
    return its_view().layer.sublayers[(NSUInteger)i];
}

/* ---- files ---- */
static const char *folder;

static const char *file_of(const char *name, int n, int layer, int whole) {
    static char path[1200];
    snprintf(path, sizeof path, "%s/%s", folder, name);
    FILE *f = fopen(path, "w");
    fprintf(f, "zonai-markers\t1\ncategory\tff9b2fff\tErz\ncategory\t4fc3ffff\tPilz\n");
    for (int i = 0; i < n; i++) {
        fprintf(f, "%d\t%d\t%d\t%d\n", ((i % 60) - 30) * 180, ((i / 60) - 17) * 180 % 3900, layer, i % 2);
    }
    if (whole) {
        fprintf(f, "end\t%d\n", n);
    }
    fclose(f);
    return path;
}

static int load(const char *path) {
    char line[1300];
    snprintf(line, sizeof line, "bulk_markers load %s", path);
    return ask(line);
}

/* the other mods' pins: the SDK's table and the loader's sets of them */
static uint64_t pins(void) {
    uint64_t h = 1469598103934665603ULL;
    const uint8_t *b = (const uint8_t *)t;
    for (size_t i = 0; i < sizeof *t; i++) {
        h = (h ^ b[i]) * 1099511628211ULL;
    }
    const ZNMarksState *s = marks_state();
    for (int i = 0; i < s->owned_n; i++) {
        const uint8_t *m = (const uint8_t *)s->owned[i].marks;
        for (size_t k = 0; k < sizeof(ZNShapeMark) * (size_t)s->owned[i].n; k++) {
            h = (h ^ m[k]) * 1099511628211ULL;
        }
    }
    return h ^ (uint64_t)s->owned_n;
}

/* what is allocated on this thread while watched (Apple's malloc_logger) */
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

static void wf_view(float x, float z, float scale) {
    const float centre[2] = {x, 0 - z};
    set(w->screen, MAP_SCREEN_CENTRE, centre, sizeof centre);
    wf(w->screen, MAP_SCREEN_SCALE, scale);
}

static void one_batch(void) {
    world_new(MAP_VIEW_FULL, 0, 0, 0.045F, 0);
    lib_frame();
    reads = 0;
    play(20);
    check(
        "no batch, no pins: the game not read, nothing in the window",
        reads == 0 && !window.contentView.subviews.count
    );
    ask("bulk_markers status");
    check("said so", strstr(answer, "no markers") != NULL);
    for (int i = 0; i < 10; i++) {
        check("another mod's pin", sdk_map_icon_add("other", (float)i * 100, 50, 1, 0) != 0);
    }
    play(5);
    const uint64_t before = pins();
    check("the loader draws them", window.contentView.subviews.count == 1);
    check("a batch by one request", load(file_of("a.tsv", 2000, 1, 1)) && number_after("") == 2000);
    soon("all of it told", status_says("markers 2000: sky 0, surface 2000, depths 0"));
    const uint64_t asked = zn_now_ns();
    soon("drawn on the full map, each dot", status_says("drawn on the full map: 2000 in view, 2000 dots, 0 groups"));
    printf("the first drawing, its shaders built with it: %.0f ms\n", (double)(zn_now_ns() - asked) / 1e6);
    soon("in the window", its_view() && !its_layer(0).hidden);
    play(60); /* (drawn again once its layers are fitted) */
    puts(answer);
    NSView *v = its_view();
    NSArray<NSView *> *all = window.contentView.subviews;
    check("in the window, under the other mods' pins", v && all.count == 2 && all[0] == v);
    check("clicks go to the game", [window.contentView hitTest:NSMakePoint(400, 300)] == window.contentView);
    check("the full map's layer alone", !its_layer(0).hidden && its_layer(1).hidden);
    check("the picture's size", CGRectEqualToRect(its_layer(0).frame, CGRectMake(0, 30, 960, 540)));
    check("the pins as they were", pins() == before);
    const unsigned long long d = draws();
    play(1);
    watched = pthread_self();
    allocations = 0;
    malloc_logger = seen;
    for (int i = 0; i < 100; i++) {
        lib_frame();
    }
    malloc_logger = NULL;
    check("an unchanged frame allocates nothing", allocations == 0);
    play(20);
    check("nothing changed: not drawn again", draws() == d);
    wf_view(100, 0, 0.045F);
    soon("panned: drawn", draws() == d + 1);
    play(20);
    check("once", draws() == d + 1);
    (void)sdk_map_shape_clear("other");
    play(5);
    check("the other mod's pins cleared: ours stay", its_view() != nil && load(file_of("a.tsv", 2000, 1, 1)));
}

static void views_and_window(void) {
    play(10);
    wf(w->anim, MAP_ANIM_FRAME, 0.5F);
    soon(
        "the map closing: nothing drawn, both layers away",
        status_says("drawn on none: 0 in view") && its_layer(0).hidden && its_layer(1).hidden
    );
    wf(w->anim, MAP_ANIM_FRAME, MINIMAP_AT_REST);
    wf(w->screen, MAP_SCREEN_HEADING, 40);
    wf_view(0, 0, 0.1F);
    soon(
        "the minimap: its layer alone",
        status_says("drawn on the minimap") && its_layer(0).hidden && !its_layer(1).hidden
    );
    puts(answer);
    check("32 marks at most", number_after("in view, ") + number_after(" dots, ") <= 32);
    check("its square", fabs(its_layer(1).frame.size.width - 124.5) < 0.01);
    lib_on = 0;
    soon("switched off: nothing in the window", !its_view());
    lib_on = 1;
    soon("on again: there", its_view() && !its_layer(1).hidden);
    world_new(MAP_VIEW_FULL, 0, 0, 0.045F, 0);
    soon("the full map again", !its_layer(0).hidden);
    dialog = 1;
    soon("under a message dialog: away", its_layer(0).hidden);
    dialog = 0;
    w32(w->screen, MAP_SCREEN_LAYER, SDK_MAP_SKY);
    soon("another layer: none of these", status_says("full map: 0 in view"));
    w32(w->screen, MAP_SCREEN_LAYER, SDK_MAP_SURFACE);
    soon("its own: all", status_says("2000 dots"));
    play(20);
    const unsigned long long d = draws();
    [window setContentSize:NSMakeSize(1280, 720)];
    soon(
        "the window's size changed: fitted and drawn again",
        draws() > d && CGRectEqualToRect(its_layer(0).frame, CGRectMake(0, 0, 1280, 720))
    );
    check("in its pixels", ((CAMetalLayer *)its_layer(0)).drawableSize.width == 1280 * window.backingScaleFactor);
    [window setContentSize:NSMakeSize(960, 600)];
}

static void refused_and_cleared(void) {
    const int had = lib_surface->count();
    check("half a file: refused, why", !load(file_of("half.tsv", 100, 1, 0)) && strstr(answer, "not whole"));
    check("a path not whole: refused", !ask("bulk_markers load here.tsv"));
    check("the batch before stays", lib_surface->count() == had && had == 2000);
    const ZNBulkMarker two[2] = {{0, 0, 1, 0, NULL}, {100, 0, 1, 1, "Pilz"}};
    const uint32_t colors[1] = {0xff0000ffU};
    check(
        "by the surface, a colour that is none: refused, the batch stays",
        !lib_surface->replace(two, 2, colors, 1) && lib_surface->count() == 2000
    );
    check("one marker in place of all", lib_surface->replace(two, 1, colors, 1) == 1 && lib_surface->count() == 1);
    const ZNBulkMarker bad = {0, 0, 1, 0, "\xff"};
    check(
        "a label that is none: refused, the batch stays",
        !lib_surface->replace(&bad, 1, colors, 1) && lib_surface->count() == 1
    );
    for (int i = 0; i < 5; i++) {
        sdk_map_icon_add("other", (float)i, 0, 1, 0);
    }
    play(20);
    const uint64_t before = pins();
    check("cleared, how many", ask("bulk_markers clear") && number_after("") == 1);
    soon("out of the window", !its_view());
    check("the other mods' pins the same bytes, still drawn", pins() == before && marks_state()->owned_n == 1);
    reads = 0;
    lib_frame();
    check("then the game is not read for it", reads == 0);
}

/* what the library adds to the game's main thread a frame, the game's memory read as the loader reads it (h_read) */
static int read_as_loader(uint64_t a, void *out, size_t n) {
    mach_vm_size_t got = 0;
    return !mach_vm_read_overwrite(mach_task_self(), a, n, (mach_vm_address_t)(uintptr_t)out, &got) && got == n;
}

static int by_time(const void *a, const void *b) {
    const uint64_t x = *(const uint64_t *)a;
    const uint64_t y = *(const uint64_t *)b;
    return (x > y) - (x < y);
}

static void frame_cost(const char *when) {
    static uint64_t took[2][2000];
    ZNHost *h = (ZNHost *)(uintptr_t)zn_host;
    h->read = read_as_loader;
    for (int moving = 0; moving < 2; moving++) {
        for (int i = 0; i < 2000; i++) {
            wf_view(moving ? (float)i : 0, 0, 0.045F);
            const uint64_t start = zn_now_ns();
            lib_frame();
            took[moving][i] = zn_now_ns() - start;
            if (i % 8 == 0) {
                turn();
            }
        }
        qsort(took[moving], 2000, sizeof took[0][0], by_time);
        printf(
            "the game's thread, %s, a frame, map %s: p50 %.2f us, p99 %.2f us\n",
            when,
            moving ? "moving" : "at rest",
            (double)took[moving][1000] / 1e3,
            (double)took[moving][1980] / 1e3
        );
    }
    h->read = read_world;
    wf_view(0, 0, 0.045F);
}

static void cursor_at(float x, float z) {
    const float at_[2] = {x, 0 - z};
    set(w->screen, MAP_SCREEN_CURSOR, at_, sizeof at_);
}

static void labelled(void) {
    char path[1200];
    snprintf(path, sizeof path, "%s/labels.tsv", folder);
    FILE *f = fopen(path, "w");
    fprintf(
        f,
        "zonai-markers\t1\ncategory\tff9b2fff\tx\n0\t0\t1\t0\tKochtopf\n1000\t0\t1\t0\tPilz\n-1000\t0\t1\t0\nend\t3\n"
    );
    fclose(f);
    world_new(MAP_VIEW_FULL, 0, 0, 0.1F, 0);
    cursor_at(500, 0);
    check("labels in", load(path));
    soon("no mark under the cursor: none", status_says("3 in view") && status_says("tooltip: none"));
    play(20);
    const unsigned long long d = draws();
    for (int i = 0; i < 40; i++) { /* over the bare map */
        cursor_at(400 + (float)i, 300);
        play(1);
    }
    play(10);
    check("the cursor alone over the bare map: nothing drawn again", draws() == d);
    cursor_at(3, 2);
    soon("on the pot: its label", status_says("tooltip: Kochtopf"));
    cursor_at(1002, 0);
    soon("on the other: its", status_says("tooltip: Pilz"));
    cursor_at(-1000, 0);
    soon("on one without a label: none", status_says("tooltip: none"));
    cursor_at(1060, 0); /* 18 UI units away: past 6.5 + 6 */
    play(20);
    check("out of reach: none", status_says("tooltip: none"));
    reach = 20;
    cursor_at(1061, 0);
    soon("a longer reach set: its label", status_says("tooltip: Pilz"));
    reach = 6;
    cursor_at(0, 0);
    soon("the pot again", status_says("tooltip: Kochtopf"));
    w8(w->layouts[0], MAP_LAYOUT_STATE, 2);
    soon("the stamp box up: no tooltip, the dots stay", status_says("tooltip: none") && status_says("3 dots"));
    w8(w->layouts[0], MAP_LAYOUT_STATE, 0);
    soon("down: again", status_says("tooltip: Kochtopf"));
    dialog = 1;
    soon("a dialog: none", status_says("tooltip: none"));
    dialog = 0;
    soon("gone: again", status_says("tooltip: Kochtopf"));
    wf(w->anim, MAP_ANIM_FRAME, 0.5F);
    soon("the map closing: none", status_says("tooltip: none"));
    wf(w->anim, MAP_ANIM_FRAME, MINIMAP_AT_REST);
    soon("the minimap: the dots, no tooltip", status_says("drawn on the minimap") && status_says("tooltip: none"));
    wf(w->anim, MAP_ANIM_FRAME, 0);
    soon("the full map: again", status_says("tooltip: Kochtopf"));
    play(20);
    puts(answer);
    watched = pthread_self();
    allocations = 0;
    malloc_logger = seen;
    for (int i = 0; i < 100; i++) {
        lib_frame();
    }
    malloc_logger = NULL;
    check("pointing, unchanged: the frame allocates nothing", allocations == 0);
    check("cleared: the label too", ask("bulk_markers clear"));
    soon("none", status_says("no markers") && !its_view());
}

static atomic_int busy;

static void *swapper(void *file) {
    char out[4096];
    char line[1300];
    snprintf(line, sizeof line, "bulk_markers load %s", (const char *)file);
    for (int i = 0; i < 150; i++) {
        lib_request(i % 9 == 8 ? "bulk_markers clear" : line, out, sizeof out);
    }
    lib_request(line, out, sizeof out);
    atomic_store(&busy, 0);
    return NULL;
}

static void swaps(void) {
    pthread_t thread;
    atomic_store(&busy, 1);
    const char *file = strdup(file_of("big.tsv", 6700, 1, 1));
    const uint64_t before = pins();
    pthread_create(&thread, NULL, swapper, (void *)(uintptr_t)file);
    for (int i = 0; atomic_load(&busy); i++) {
        wf_view(sinf((float)i / 9) * 900, 0, 0.05F + (0.04F * sinf((float)i / 7)));
        play(1);
    }
    pthread_join(thread, NULL);
    wf_view(0, 0, 0.045F);
    soon("150 swaps while the map moves: the last batch whole", status_says("markers 6700:"));
    soon("grouped above 2048, counted", status_says("6700 in view") && number_after(" dots, ") > 0);
    puts(answer);
    check("the pins the same bytes", pins() == before);
}

static int (*stop_lib)(void);
static atomic_int stopped;

static void *stopper(void *none) {
    (void)none;
    int ok = 0;
    for (int i = 0; i < 50 && !ok; i++) { /* the loader's unload */
        ok = stop_lib();
        if (!ok) {
            usleep(20000);
        }
    }
    atomic_store(&stopped, ok ? 1 : 2);
    return NULL;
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

int main(int argc, char **argv) {
    @autoreleasepool {
        if (argc != 4) {
            return 2;
        }
        [NSApplication sharedApplication];
        folder = argv[3];
        window = [[NSWindow alloc] initWithContentRect:NSMakeRect(-8000, -8000, 960, 600)
                                             styleMask:NSWindowStyleMaskBorderless
                                               backing:NSBackingStoreBuffered
                                                 defer:NO];
        window.releasedWhenClosed = NO;
        window.contentView = [[TOTKInputView alloc] initWithFrame:NSMakeRect(0, 0, 960, 600)];
        window.contentView.wantsLayer = YES;
        w = calloc(1, sizeof *w);
        static ZNHost h;
        h = (ZNHost){
            .size = sizeof h,
            .abi = ZN_ABI,
            .shapes_test_main = w->shapes_test_main,
            .read = read_world,
            .sym = sym_all,
            .log = log_out,
            .keep = keep,
            .shape_marks = h_marks,
            .marks = h_blips,
            .on_frame = h_on_frame_,
            .on_request = h_on_request_,
            .emit = h_emit_,
            .sw = h_sw_,
            .value = h_value_,
            .provide = h_provide_,
            .use = h_use_
        };
        zn_host = &h;
        map_init(&h);
        shapes_init(&h);
        void *first = open_lib(argv[1], &h);
        frame_cost("no batch yet");
        check("said once that it is in", said_in == 1);
        one_batch();
        views_and_window();
        refused_and_cleared();
        World *was = malloc(sizeof *w);
        labelled();
        swaps();
        memcpy(was, w, sizeof *w);
        frame_cost("6700 markers in");
        check("cleared", ask("bulk_markers clear"));
        soon("out of the window before the next measure", !its_view());
        frame_cost("cleared");
        check("in again", load(file_of("big.tsv", 6700, 1, 1)));
        soon("drawn again", status_says("6700 in view"));
        memcpy(was, w, sizeof *w);
        play(30);
        check("nothing written in the game", memcmp(was, w, sizeof *w) == 0);

        ((void (*)(void))dlsym(first, "zn_save"))(); /* loaded again */
        void *second = open_lib(argv[2], &h);
        soon(
            "the next generation starts without a batch, the old one's layers gone",
            !its_view() && !lib_surface->count()
        );
        check("and works", load(file_of("a.tsv", 300, 1, 1)));
        soon("drawn by it", status_says("300 dots, 0 groups") && its_view());
        stop_lib = (int (*)(void))dlsym(second, "zn_stop");
        const uint64_t before = pins();
        pthread_t thread;
        pthread_create(&thread, NULL, stopper, NULL);
        while (!atomic_load(&stopped)) {
            play(1);
        }
        pthread_join(thread, NULL);
        check("unloaded: landed in time, out of the window", atomic_load(&stopped) == 1 && !its_view());
        check("the other mods' pins the same bytes", pins() == before && marks_state()->owned_n == 1);
        printf("bulk_markers library: %s\n", failures ? "FAILED" : "ok");
        return failures != 0;
    }
}
