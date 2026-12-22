/* blip_height.dylib as built, through the parts it meets in the running game: the loader's own marks shell and runtime
   (marks.m, marks_rt.m: the sources of the loader that is in), a renderer image and an sdk.dylib given by path (copies
   of the ones that are in: their natives' order is compared with the one the library was built on), and a map screen of
   its own (tests/shapes_test.c's). It draws what the library hands over with that renderer into pictures.
     blip_height_test <blip_height.dylib> <map.dylib> <sdk.dylib> <pictures' folder> */
#define main shapes_test_main
#define say shapes_test_say
#include "../../tests/shapes_test.c" /* NOLINT(bugprone-suspicious-include): its map screen and its checks */
#undef main
#undef say
#include "loader/ui/marks_rt.h"

#import <AppKit/AppKit.h>
#include <dlfcn.h>

/* marks.m's: the loader's entries, and what it asks of the loader's other files */
void h_marks(const char *owner, const ZNMarkSet *set);
void marks_drop_stale(void);
extern char dir[1100];
char dir[1100];
NSWindow *game_window(void);
NSWindow *game_window(void) { return nil; }
const void *image_of(const void *fn);
const void *image_of(const void *fn) {
    Dl_info i;
    return dladdr(fn, &i) ? i.dli_fbase : NULL;
}
static const void *gone;
int image_in(const void *base);
int image_in(const void *base) { return base != gone; }
uint64_t zn_frames(void);
uint64_t zn_frames(void) { return 0; }
NSString *zn_string(const char *s);
NSString *zn_string(const char *s) { return s ? [NSString stringWithUTF8String:s] : nil; }
void say(const char *fmt, ...);
void say(const char *fmt, ...) { (void)fmt; }
void zn_say(const char *fmt, ...);
void zn_say(const char *fmt, ...) { (void)fmt; }
static char said[8][256];
static int nsaid;
static void logger(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(said[nsaid++ % 8], sizeof said[0], fmt, ap);
    va_end(ap);
    printf("  log: %s\n", said[(nsaid - 1) % 8]);
}

/* ---- the host as the library meets it ---- */
static void (*frame_fn)(void);
static void on_frame(void (*fn)(void)) { frame_fn = fn; }
static uint32_t the_switch = 1;
static uint32_t *sw(const char *key) { return strcmp(key, "blip_height") == 0 ? &the_switch : NULL; }
static uint64_t (*natives[256])(void);
static uint64_t surface_out(void) { return 0; }
static const void *use(const char *name, int version) { (void)version; return strcmp(name, "sdk") == 0 ? natives : NULL; }
static uint64_t sym_here(const char *name) { return strcmp(name, "res_handle_data_type") == 0 ? 0x180 : sym(name); }

static int hooks; /* anything that would touch the game's code */
static int no_hook(uint64_t a, void (*fn)(ZNContext *)) { (void)a; (void)fn; hooks++; return 0; }
static void no_patch(uint64_t a, const void *b, size_t n) { (void)a; (void)b; (void)n; hooks++; }
static void *no_replace(uint64_t a, const void *b) { (void)a; (void)b; hooks++; return NULL; }
static int no_write(uint64_t a, const void *b, size_t n) { (void)a; (void)b; (void)n; hooks++; return 0; }
static uint64_t no_space(size_t n) { (void)n; hooks++; return 0; }

static void drain(void) {
    __block BOOL done = NO;
    dispatch_async(dispatch_get_main_queue(), ^{ done = YES; });
    while (!done) {
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.01, true);
    }
}

static void run_frames(int n) {
    for (int i = 0; i < n; i++) {
        frame_fn();
    }
    drain();
}

static const ZNMarksSlot *shown(void) {
    return marks_state()->owned_n ? &marks_state()->owned[0] : NULL;
}

static int count_marks(int polygons) {
    const ZNMarksSlot *o = shown();
    int n = 0;
    for (int i = 0; o && i < o->n; i++) {
        n += (o->marks[i].count > 1) == polygons;
    }
    return n;
}

/* ---- the pictures ---- */
static const ZNMapRenderer *renderer;

static void picture(const char *path, CGSize size, CGRect part, CGFloat zoom) {
    const ZNMarksSlot *o = shown();
    const size_t wide = (size_t)(part.size.width * zoom);
    const size_t high = (size_t)(part.size.height * zoom);
    CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef c = CGBitmapContextCreate(NULL, wide, high, 8, 0, space, (uint32_t)kCGImageAlphaPremultipliedLast);
    CGContextSetRGBFillColor(c, 0.32, 0.38, 0.28, 1);
    CGContextFillRect(c, CGRectMake(0, 0, (CGFloat)wide, (CGFloat)high));
    CGContextScaleCTM(c, zoom, zoom);
    CGContextTranslateCTM(c, -part.origin.x, -part.origin.y);
    const CGFloat s = size.height / 1080;
    const CGFloat r = 124.5 * s;
    if (o && o->clip[2] > 0) { /* the minimap's disc, for the eye */
        CGContextSetRGBFillColor(c, 0.55, 0.60, 0.45, 1);
        CGContextFillEllipseInRect(c, CGRectMake((size.width / 2) + (765 * s) - r, (size.height / 2) - (360 * s) - r, r * 2, r * 2));
    }
    if (o) {
        ZNMarkSet set = {o->marks, o->xy, o->n, o->points, {0}, o->alpha};
        memcpy(set.clip, o->clip, sizeof set.clip);
        CALayer *root = [CALayer layer];
        root.frame = CGRectMake(0, 0, size.width, size.height);
        [root addSublayer:renderer->draw(&set, size)];
        [root renderInContext:c];
    }
    CGImageRef image = CGBitmapContextCreateImage(c);
    NSURL *url = [NSURL fileURLWithPath:[NSString stringWithUTF8String:path]];
    NSBitmapImageRep *rep = [[NSBitmapImageRep alloc] initWithCGImage:image];
    check("the picture written", [[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToURL:url atomically:YES]);
    CGImageRelease(image);
    CGContextRelease(c);
    CGColorSpaceRelease(space);
}

/* ---- the SDK that is in: its natives in the order the library was built on ---- */
static int (*sdk_natives)(const char *, char *, size_t);
static void take_request(const char *word, int (*fn)(const char *, char *, size_t)) {
    if (strcmp(word, "natives") == 0) {
        sdk_natives = fn;
    }
}
static int provide(const char *n, int v, const void *fns, size_t bytes) { (void)n; (void)v; (void)fns; (void)bytes; return 1; }
static void data_path(const char *f, char *out, size_t n) { snprintf(out, n, "./offline/%s", f); }
static int path_none(int r, const char *f, char *out, size_t n) { (void)r; data_path(f, out, n); return 0; }
static void *keep_big(const char *key, size_t size, int *fresh) { (void)key; *fresh = 1; return calloc(1, size); }
static void *keep_any(const char *key, size_t size) { (void)key; return calloc(1, size); }
static uint64_t sym_none(const char *n) { (void)n; return 0; }
static void quiet(const char *fmt, ...) { (void)fmt; }
static void request_frame(void (*fn)(void)) { (void)fn; }

static const char *const NATIVES_HERE[] = {
#define NATIVE(area, name, ret, params, sig, doc) #area "." #name,
#include <zonai/natives.def>
#undef NATIVE
};

static void sdk_order(const char *path) {
    static ZNHost h;
    h = (ZNHost){.size = sizeof h, .abi = ZN_ABI, .sym = sym_none, .on_request = take_request, .log = quiet,
        .on_frame = request_frame, .path = path_none, .data_path = data_path, .keep = keep_any, .keep_fresh = keep_big,
        .provide = provide, .use = use};
    void *d = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    check("the SDK that is in opens", d != NULL);
    int n = 0;
    const ZNMod *m = d ? ((const ZNMod *(*)(int *))dlsym(d, "zn_module"))(&n) : NULL;
    for (int i = 0; i < n; i++) {
        if (strcmp(m[i].key, "sdk") == 0) {
            (void)m[i].install(&h);
        }
    }
    static char text[1 << 18];
    check("its natives listed", sdk_natives && sdk_natives("natives", text, sizeof text));
    int at = 0;
    int same = 1;
    for (char *line = strtok(text, "\n"); line; line = strtok(NULL, "\n")) {
        const size_t len = strcspn(line, " (");
        if (memchr(line, '.', len) && at < (int)(sizeof NATIVES_HERE / sizeof NATIVES_HERE[0])) {
            const int ok = strlen(NATIVES_HERE[at]) == len && strncmp(line, NATIVES_HERE[at], len) == 0;
            if (!ok && same) {
                printf("  native %d: the SDK has %.*s, here %s\n", at, (int)len, line, NATIVES_HERE[at]);
            }
            same = same && ok;
            at++;
        }
    }
    printf("  %d natives in it, %zu here\n", at, sizeof NATIVES_HERE / sizeof NATIVES_HERE[0]);
    check("in the library's order, each one it has", same && at >= 100);
}

int main(int argc, char **argv) {
    @autoreleasepool {
        if (argc != 5) {
            return 2;
        }
        static ZNHost h;
        w = calloc(1, sizeof *w);
        h = (ZNHost){.size = sizeof h, .abi = ZN_ABI, .shapes_test_main = w->shapes_test_main /* main, renamed above */, .read = read_world, .sym = sym_here, .log = logger,
            .keep = keep, .shape_marks = h_marks, .on_frame = on_frame, .sw = sw, .use = use, .hook = no_hook,
            .patch = no_patch, .replace = no_replace, .write = no_write, .space = no_space};
        zn_host = &h;
        for (size_t i = 0; i < 256; i++) {
            natives[i] = surface_out;
        }
        SDK *s = (SDK *)(void *)natives;
        s->gd_get_bool = sdk_gd_get_bool;
        s->player_pos = sdk_player_pos;

        void *map_image = dlopen(argv[2], RTLD_NOW | RTLD_LOCAL);
        renderer = map_image ? dlsym(map_image, "zn_map_renderer") : NULL;
        check("the renderer that is in: its ABI", renderer && renderer->abi == ZN_MAP_ABI && renderer->revision == 3
              && renderer->set_bytes == sizeof(ZNMarkSet) && renderer->mark_bytes == sizeof(ZNShapeMark));

        void *image = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
        check("the library opens, the loader's ABI", image && *(const int *)dlsym(image, "zn_abi") == ZN_ABI);
        int n = 0;
        const ZNMod *m = ((const ZNMod *(*)(int *))dlsym(image, "zn_module"))(&n);
        world_new(MAP_VIEW_MINI, 100, 200, 0.28F, 30);
        player_at[0] = 100;
        player_at[1] = 50;
        player_at[2] = 200;
        player_there = 0;
        check("one mod, in", n == 1 && m->install(&h) && frame_fn);
        run_frames(100);
        check("no player yet: nothing placed, nothing drawn", !shown());
        player_there = 1;
        run_frames(100);
        check("the minimap: four dots, three chevrons", count_marks(0) == 4 && count_marks(1) == 3);
        const CGSize size = {1920, 1080};
        const CGRect mini = {{1590, 45}, {270, 270}};
        char file[1200];
        snprintf(file, sizeof file, "%s/minimap.png", argv[4]);
        picture(file, size, mini, 3);
        player_at[1] = 62; /* the player climbs to the yellow one */
        run_frames(8);
        check("12 m up: yellow plain, pink and blue down", count_marks(1) == 3);
        snprintf(file, sizeof file, "%s/minimap-climbed.png", argv[4]);
        picture(file, size, mini, 3);
        player_at[1] = 50;
        wf(w->anim, MAP_ANIM_FRAME, 0.0F); /* the full map opens */
        wf(w->screen, MAP_SCREEN_SCALE, 1.0F);
        run_frames(8);
        check("the full map: the three near, two chevrons", count_marks(0) == 3 && count_marks(1) == 2 && shown()->clip[2] == 0);
        snprintf(file, sizeof file, "%s/full-map.png", argv[4]);
        picture(file, size, CGRectMake(760, 440, 400, 300), 3);
        snprintf(file, sizeof file, "%s/full-map-small-window.png", argv[4]);
        picture(file, CGSizeMake(1280, 720), CGRectMake(507, 293, 266, 200), 4);
        the_switch = 0;
        run_frames(4);
        check("switched off in the panel: all gone", !shown());
        the_switch = 1;
        wf(w->screen, MAP_SCREEN_SCALE, 0.28F);
        wf(w->anim, MAP_ANIM_FRAME, MINIMAP_AT_REST);
        run_frames(100);
        check("on again: back", count_marks(0) == 4 && count_marks(1) == 3);
        check("unload: its landing", ((int (*)(void))dlsym(image, "zn_stop"))() == 1);
        gone = image_of(dlsym(image, "zn_abi"));
        marks_drop_stale(); /* the loader's own at the commit */
        drain();
        check("after unload: no marks of it", marks_state()->owned_n == 0);
        check("nothing hooked, patched, replaced or written", hooks == 0);
        sdk_order(argv[3]);
        printf(failures ? "blip_height: %d FAILED\n" : "blip_height: ok\n", failures);
        return failures != 0;
    }
}
