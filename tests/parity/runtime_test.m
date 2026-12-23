/* The scripts' runtime against the public contract, without the game: scripts.dylib and bulk_markers.dylib as built, in
   a stand-in for the loader (its surfaces swapped in place, its events on the emitting thread, its frames).
   1. every native of natives.def called from JavaScript: each argument must reach C as given, each out and result must
      come back in its own type; every event of events.def taken by game.on with its data; the global game object's
      shape written to <folder>/shape.json (check.ts compares it with the typings and the headers).
   2. the loader's gameplay functions from a script: another mod's switch, who has the input, the button prompts (asked on
      a thread of their own), marks over the picture: several scripts' as one set, refusals, whose go with what.
   3. a script's own switches told as they change, turned through the loader's own store (switch_store.m): the start, the
      panel's and tools/zn's way, Scripts above them, from inside a call, an install, one refused, an unload.
   4. a script's values told as they change, and its timers: run when due, no JavaScript in between (scripts/timers.ts).
   5. examples/scripts/dragon_routes.ts and missing_armor.ts as they are, beside another owner's markers and the search's armor batch: what it
      hands to the renderer's interface (checked by check.ts against the prepared data when there is some), its switch,
      the renderer out and in again, a script deleted, everything unloaded: its own markers go, nobody else's; and armor
      had from the start, acquired, sold.
     runtime_test <scripts.dylib> <bulk_markers.dylib> <folder> <repository> <world data> [<the examples as
     plain JavaScript>] */
#include "lib/natives_call.h"
#include "switch_store.h"
#include "sdk/sdk_int.h"
#include <zonai/bulk_markers.h>
#include <zonai/sdk.h>

#import <Foundation/Foundation.h>
#include <dlfcn.h>
#include <pthread.h>
#include <unistd.h>

static int failures, checks;

static void check(const char *what, int ok) {
    checks++;
    if (!ok) {
        failures++;
        printf("FAIL %s\n", what);
    }
}

/* ---- the SDK's table: each native a stand-in that notes its arguments and fills its outs by its signature ---- */
typedef struct {
    const char *area, *name, *sig;
} Entry;

static const Entry NATIVES[] = {
#define NATIVE(area, name, ret, params, sig, doc) {#area, #name, sig},
#include <zonai/natives.def>
#undef NATIVE
};

enum {
    NNATIVES = sizeof NATIVES / sizeof NATIVES[0],
};

static NSString *seen_args; /* the last native's, as JSON would say them (the scripts wait for each call) */
static int seen_calls;

static uint64_t noted(int which, const uint64_t *x, const double *d) {
    NSMutableArray *args = [NSMutableArray array];
    int xi = 0;
    int di = 0;
    int out = 0;
    for (const char *p = strchr(NATIVES[which].sig, ':') + 1; *p; p++) {
        if (*p == '{') {
            [args addObject:@((int)x[xi++])];
            p = strchr(p, '}');
            continue;
        }
        float f = 0;
        memcpy(&f, &d[di < 4 ? di : 3], sizeof f);
        void *o = (void *)(uintptr_t)x[xi < 6 ? xi : 5];
        const float vec[3] = {1.5F + (float)out, 2.5F, 3.5F};
        switch (*p) {
            case 'i': [args addObject:@((int)x[xi++])]; break;
            case 'p':
            case 'u': [args addObject:@(x[xi++])]; break;
            case 's': [args addObject:@((const char *)(uintptr_t)x[xi++])]; break;
            case 'v': {
                const float *v = (const float *)(uintptr_t)x[xi++];
                [args addObject:@[ @(v[0]), @(v[1]), @(v[2]) ]];
                break;
            }
            case 'f': [args addObject:@(f)]; di++; break;
            case 'd': [args addObject:@(d[di++])]; break;
            case 'I': *(int *)o = 40 + out++; xi++; break;
            case 'U': *(uint64_t *)o = (1ULL << 40) + (uint64_t)out++; xi++; break;
            case 'F': *(float *)o = 1.25F + (float)out++; xi++; break;
            case 'D': *(double *)o = 2.125 + out++; xi++; break;
            case 'V': memcpy(o, vec, sizeof vec); out++; xi++; break;
            default: snprintf(o, 16, "text%d", out++); xi++; break; /* S, L, T */
        }
    }
    @synchronized(NSNull.null) {
        seen_args = [[NSString alloc]
            initWithData:[NSJSONSerialization dataWithJSONObject:args options:NSJSONWritingWithoutEscapingSlashes error:nil]
                encoding:NSUTF8StringEncoding];
        seen_calls++;
    }
    return NATIVES[which].sig[0] == 'p' ? 0x7700000000ULL + (uint64_t)which : 7;
}

#define NATIVE(area, name, ret, params, sig, doc) N_##area##_##name,
enum {
#include <zonai/natives.def>
};
#undef NATIVE
#define NATIVE(area, name, ret, params, sig, doc)                                                                    \
    static uint64_t stub_##area##_##name(                                                                            \
        uint64_t a, uint64_t b, uint64_t c, uint64_t e, uint64_t f, uint64_t g, double p, double q, double r, double s \
    ) {                                                                                                              \
        const uint64_t x[6] = {a, b, c, e, f, g};                                                                    \
        const double d[4] = {p, q, r, s};                                                                            \
        return noted(N_##area##_##name, x, d);                                                                       \
    }
#include <zonai/natives.def>
#undef NATIVE
static void *const STUBS[] = {
#define NATIVE(area, name, ret, params, sig, doc) (void *)stub_##area##_##name,
#include <zonai/natives.def>
#undef NATIVE
};

/* ---- the stand-in loader ---- */
enum {
    LIBS = 8,
    HANDLERS = 64,
    ENTRIES = 256,
    QUEUED = 256,
};

typedef void (*EventFn)(const char *name, const void *data, size_t n);

typedef struct {
    void *image;
    int in;
    void (*frame[4])(void);
    int frames;
    struct {
        const char *name;
        EventFn fn;
    } on[HANDLERS];
    int events;
    int (*request)(const char *line, char *out, size_t n);
    const char *surface;
    const void *table;
    size_t entries;
} Lib;

static Lib lib[LIBS];
static Lib *installing;
static const char *folder;
static ZNHost host;
const ZNHost *zn_host = &host;

typedef struct {
    char name[32];
    void *e[ENTRIES];
} Surface;

static Surface surface[8];
static int surfaces;

static uint64_t nobody(void) {
    return 0;
}

static void fill(Surface *s) {
    for (int i = 0; i < ENTRIES; i++) {
        s->e[i] = (void *)(uintptr_t)nobody;
    }
    for (int l = 0; l < LIBS; l++) {
        if (lib[l].in && lib[l].surface && strcmp(lib[l].surface, s->name) == 0) {
            memcpy(s->e, lib[l].table, lib[l].entries * sizeof(void *));
        }
    }
}

static const void *h_use_(const char *name, int version) {
    (void)version;
    for (int i = 0; i < surfaces; i++) {
        if (strcmp(surface[i].name, name) == 0) {
            return surface[i].e;
        }
    }
    snprintf(surface[surfaces].name, sizeof surface[0].name, "%s", name);
    fill(&surface[surfaces]);
    return surface[surfaces++].e;
}

static int h_provide_(const char *name, int version, const void *table, size_t size) {
    (void)version;
    installing->surface = name;
    installing->table = table;
    installing->entries = size / sizeof(void *);
    return 1;
}

static void h_on_frame_(void (*fn)(void)) {
    installing->frame[installing->frames++] = fn;
}

static void h_on_event_(const char *name, EventFn fn) {
    installing->on[installing->events].name = strdup(name);
    installing->on[installing->events++].fn = fn;
}

static void h_on_request_(const char *word, int (*fn)(const char *, char *, size_t)) {
    (void)word;
    installing->request = fn;
}

/* what the scripts tell the test (game.emit): kept by name, the last */
static NSMutableDictionary<NSString *, id> *told;

static void h_emit_(const char *name, const void *data, size_t n) {
    if (strcmp(name, "test_turn") == 0) { /* "<key> <0|1>": turned at once, while the script's call runs */
        char key[64];
        int on = 0;
        check("a switch to turn", sscanf(data, "%63s %d", key, &on) == 2);
        store_turn(key, on);
        return;
    }
    if (strncmp(name, "test_", 5) == 0) {
        NSData *json = [NSData dataWithBytes:data length:n ? n - 1 : 0];
        id value = [NSJSONSerialization JSONObjectWithData:json options:NSJSONReadingFragmentsAllowed error:nil];
        @synchronized(told) {
            told[@(name)] = value ? value : @"";
        }
        return;
    }
    for (int l = 0; l < LIBS; l++) {
        for (int k = 0; lib[l].in && k < lib[l].events; k++) {
            if (strcmp(lib[l].on[k].name, name) == 0) {
                lib[l].on[k].fn(name, data, n);
            }
        }
    }
}

static struct {
    void (*fn)(void *);
    void *arg;
} queued[QUEUED];
static int nqueued;
static pthread_mutex_t queue_lock = PTHREAD_MUTEX_INITIALIZER;

static int h_on_game_thread_(void (*fn)(void *), void *arg) {
    pthread_mutex_lock(&queue_lock);
    const int ok = nqueued < QUEUED;
    if (ok) {
        queued[nqueued].fn = fn;
        queued[nqueued++].arg = arg;
    }
    pthread_mutex_unlock(&queue_lock);
    return ok;
}

static void h_data_path_(const char *file, char *out, size_t n) {
    snprintf(out, n, "%s/data/%s", folder, file);
}

static int h_path_(int root, const char *file, char *out, size_t n) {
    (void)root;
    h_data_path_(file, out, n);
    return 1;
}

/* the switches: the loader's own store (switch_store.m); a library's add_switch ones under Scripts, once it is in */
static const char *own_switches[16];
static int nown_switches;

static uint32_t *h_sw_(const char *key) {
    return store_slot(key);
}

static uint32_t *h_add_switch_(const char *key, const char *title) {
    (void)title;
    own_switches[nown_switches++] = strdup(key);
    return store_slot(key);
}

/* h->delay, one at a time: due when the test says so, dropped with its library (as timers.m does at the commit) */
static struct {
    void (*fn)(void *);
    void *arg;
    int id;
} delayed;

static int h_delay_(uint64_t ns, int where, void (*fn)(void *), void *arg) {
    (void)ns;
    check("the game's main thread", where == ZN_ON_GAME);
    delayed.fn = fn;
    delayed.arg = arg;
    return ++delayed.id;
}

static int h_cancel_delay_(int id) {
    const int was = delayed.fn && delayed.id == id;
    delayed.fn = was ? NULL : delayed.fn;
    return was;
}

static double *value_of(const char *key) {
    static struct {
        char key[64];
        double v;
    } all[16];
    int i = 0;
    while (all[i].key[0] && strcmp(all[i].key, key) != 0) {
        i++;
    }
    snprintf(all[i].key, sizeof all[i].key, "%s", key);
    return &all[i].v;
}

static const double *h_value_(const char *key, const char *title, double lo, double hi, double fallback) {
    (void)title;
    (void)lo;
    (void)hi;
    *value_of(key) = fallback;
    return value_of(key);
}

static void *h_keep_(const char *key, size_t size) {
    static struct {
        const char *key;
        void *mem;
    } kept[16];
    int i = 0;
    while (kept[i].key && strcmp(kept[i].key, key) != 0) {
        i++;
    }
    if (!kept[i].key) {
        kept[i].key = strdup(key);
        kept[i].mem = calloc(1, size);
    }
    return kept[i].mem;
}

static uint64_t h_sym_(const char *name) {
    (void)name;
    return 0x180;
}

static int bad_notes;

static void h_note_(const char *text, int bad) {
    bad_notes += bad;
    printf("note%s: %s\n", bad ? " (bad)" : "", text);
}

static void h_log_(const char *fmt, ...) {
    va_list a;
    va_start(a, fmt);
    vprintf(fmt, a);
    va_end(a);
    puts("");
}

static int posted; /* "again scripts" */

static void h_post_(const char *line) {
    posted += strcmp(line, "again scripts") == 0;
}

/* ---- the loader's gameplay functions, for scripts/gameplay.ts ---- */
static _Atomic int input_active = 1;
static int (*prompt)(int device, unsigned codepoint);
static void (*command)(const char *line);

static int h_game_input_(void) {
    return atomic_load(&input_active);
}

static void h_on_prompt_(int (*fn)(int, unsigned)) {
    prompt = fn;
}

static void h_on_command_(void (*fn)(const char *)) {
    command = fn;
}

static int h_glyph_default_(unsigned codepoint) {
    return codepoint != 0xe0e1; /* (one the player's layout moved) */
}

/* the last set of marks the scripts library handed over, copied as the loader does */
static ZNShapeMark over[300];
static float over_xy[9000][2];
static int over_n, over_points, over_sets;
static float over_alpha;

static void h_shape_marks_(const char *owner, const ZNMarkSet *set) {
    check("marks under the library's own name", strcmp(owner, "scripts") == 0);
    over_sets++;
    over_n = set ? set->n : 0;
    over_points = set ? set->points : 0;
    if (set) {
        memcpy(over, set->marks, sizeof *over * (size_t)set->n);
        memcpy(over_xy, set->xy, sizeof *over_xy * (size_t)set->points);
        over_alpha = set->alpha;
        check("the whole picture, not cut", set->clip[2] == 0);
    }
}

static void host_make(void) {
    void **p = (void **)(void *)&host;
    for (size_t i = 0; i < sizeof host / sizeof *p; i++) {
        p[i] = (void *)(uintptr_t)nobody; /* (what this test has no part for answers 0) */
    }
    host.size = sizeof host;
    host.abi = ZN_ABI;
    static uint8_t main_[0x1000];
    host.main = main_;
    host.use = h_use_;
    host.provide = h_provide_;
    host.on_frame = h_on_frame_;
    host.on_event = h_on_event_;
    host.on_request = h_on_request_;
    host.emit = h_emit_;
    host.on_game_thread = h_on_game_thread_;
    host.data_path = h_data_path_;
    host.path = h_path_;
    host.sw = h_sw_;
    host.add_switch = h_add_switch_;
    host.delay = h_delay_;
    host.cancel_delay = h_cancel_delay_;
    host.value = h_value_;
    host.keep = h_keep_;
    host.sym = h_sym_;
    host.note = h_note_;
    host.log = h_log_;
    host.post = h_post_;
    host.game_input = h_game_input_;
    host.on_prompt = h_on_prompt_;
    host.on_command = h_on_command_;
    host.glyph_default = h_glyph_default_;
    host.shape_marks = h_shape_marks_;
}

static const Lib *running; /* whose frame handler runs now */

static void frames(int n) {
    for (int i = 0; i < n; i++) {
        @autoreleasepool {
            for (int l = 0; l < LIBS; l++) {
                running = &lib[l];
                for (int k = 0; lib[l].in && k < lib[l].frames; k++) {
                    lib[l].frame[k]();
                }
            }
            running = NULL;
            for (;;) {
                pthread_mutex_lock(&queue_lock);
                const int any = nqueued > 0;
                void (*fn)(void *) = queued[0].fn;
                void *arg = queued[0].arg;
                if (any) {
                    memmove(&queued[0], &queued[1], sizeof queued[0] * (size_t)--nqueued);
                }
                pthread_mutex_unlock(&queue_lock);
                if (!any) {
                    break;
                }
                fn(arg);
            }
        }
    }
}

static Lib *load(int slot, const char *path) {
    static int generation; /* (a file of its own each, as the loader's: its variables new) */
    NSString *copy = [NSString stringWithFormat:@"%s/gen%d.dylib", folder, ++generation];
    [NSFileManager.defaultManager copyItemAtPath:@(path) toPath:copy error:nil];
    Lib *l = &lib[slot];
    *l = (Lib){.image = dlopen(copy.UTF8String, RTLD_NOW | RTLD_LOCAL)};
    if (!l->image) {
        puts(dlerror());
        exit(1);
    }
    int n = 0;
    const ZNMod *m = ((const ZNMod *(*)(int *))dlsym(l->image, "zn_module"))(&n);
    installing = l;
    nown_switches = 0;
    check("installed", n == 1 && m->install(&host));
    store_commit(own_switches, nown_switches, "scripts");
    l->in = 1;
    for (int i = 0; i < surfaces; i++) {
        fill(&surface[i]);
    }
    return l;
}

/* the loader's unload: zn_stop till it says 1, then gone */
static void unload(Lib *l) {
    int (*stop)(void) = (int (*)(void))dlsym(l->image, "zn_stop");
    int done = !stop;
    for (int i = 0; i < 50 && !done; i++) {
        done = stop();
        frames(1);
    }
    check("landed", done);
    l->in = 0;
    for (int i = 0; i < surfaces; i++) {
        fill(&surface[i]);
    }
}

/* the loader's reload: the running one's last word, the next one installed, then swapped */
static Lib *again(Lib *old, int slot, const char *path) {
    void (*save)(void) = (void (*)(void))dlsym(old->image, "zn_save");
    if (save) {
        save();
    }
    Lib *l = load(slot, path);
    old->in = 0;
    delayed.fn = NULL;
    for (int i = 0; i < surfaces; i++) {
        fill(&surface[i]);
    }
    return l;
}

/* ---- files ---- */
static void put(NSString *name, NSString *text) {
    NSString *path = [NSString stringWithFormat:@"%s/data/scripts/%@", folder, name];
    [NSFileManager.defaultManager createDirectoryAtPath:path.stringByDeletingLastPathComponent
                            withIntermediateDirectories:YES
                                             attributes:nil
                                                  error:nil];
    [text writeToFile:path atomically:YES encoding:NSUTF8StringEncoding error:nil];
}

static NSString *text_of(NSString *path) {
    return [NSString stringWithContentsOfFile:path encoding:NSUTF8StringEncoding error:nil];
}

static id told_of(NSString *name) {
    @synchronized(told) {
        return told[name];
    }
}

/* ---- 1: the natives and events ---- */
static NSString *json_of(id object) {
    NSData *d = [NSJSONSerialization dataWithJSONObject:object options:NSJSONWritingFragmentsAllowed error:nil];
    return [[NSString alloc] initWithData:d encoding:NSUTF8StringEncoding];
}

static uint64_t seen_now(char *out, size_t n) { /* called by the script (its "mem.u8" of address 1): what C saw */
    @synchronized(NSNull.null) {
        snprintf(out, n, "%s", seen_args.UTF8String);
    }
    return 1;
}

/* what C saw last, for the script to compare: the store's getter says it for the mod "seen" */
static uint64_t store_get(uint64_t mod, uint64_t key, uint64_t out, uint64_t e, uint64_t f, uint64_t g, double p) {
    if (strcmp((const char *)(uintptr_t)mod, "seen") == 0) {
        return seen_now((char *)(uintptr_t)out, SDK_LINE);
    }
    return stub_store_get(mod, key, out, e, f, g, p, 0, 0, 0);
}

static const char *repository;

static NSString *own_script(NSString *name) {
    return text_of([NSString stringWithFormat:@"%s/tests/parity/scripts/%@", repository, name]);
}

static void natives_and_events(const char *scripts) {
    static void *table[NNATIVES];
    memcpy(table, STUBS, sizeof table);
    table[N_store_get] = (void *)(uintptr_t)store_get;
    lib[0] = (Lib){.in = 1, .surface = "sdk", .table = table, .entries = NNATIVES};
    NSMutableArray *list = [NSMutableArray array];
    for (int i = 0; i < NNATIVES; i++) {
        [list addObject:@{@"area" : @(NATIVES[i].area), @"name" : @(NATIVES[i].name), @"sig" : @(NATIVES[i].sig)}];
    }
    NSArray *events = @[
#define EVENT(name, c_data, ts_handler, thread, what) @ #name,
#include <zonai/events.def>
#undef EVENT
    ];
    put(@"lib/contract.js",
        [NSString stringWithFormat:@"export const natives = %@\nexport const events = %@\n", json_of(list), json_of(events)]);
    put(@"natives.ts", own_script(@"natives.ts"));
    Lib *s = load(1, scripts);
    frames(3);
    NSDictionary *natives = told_of(@"test_natives");
    for (NSString *bad in natives[@"bad"]) {
        printf("  %s\n", bad.UTF8String);
    }
    printf("natives called from JavaScript: %d of %d\n", [natives[@"checked"] intValue], NNATIVES);
    check("every native: its arguments, outs and result", [natives[@"checked"] intValue] == NNATIVES
                                                              && [natives[@"bad"] count] == 0);
    id shape = told_of(@"test_shape");
    check("the game object's shape", [shape isKindOfClass:NSDictionary.class]);
    [json_of(shape ? shape : @{}) writeToFile:[NSString stringWithFormat:@"%s/shape.json", folder]
                                   atomically:YES
                                     encoding:NSUTF8StringEncoding
                                        error:nil];
    static const struct {
        const char *name, *c_data;
    } EVENTS[] = {
#define EVENT(name, c_data, ts_handler, thread, what) {#name, c_data},
#include <zonai/events.def>
#undef EVENT
    };
    for (size_t i = 0; i < sizeof EVENTS / sizeof EVENTS[0]; i++) {
        const int slot = 3;
        const char *json = "{\"index\": 4}";
        const char *text = "save:/option.sav";
        if (strstr(EVENTS[i].c_data, "(int)")) {
            host.emit(EVENTS[i].name, &slot, sizeof slot);
        } else if (strncmp(EVENTS[i].c_data, "JSON", 4) == 0) {
            host.emit(EVENTS[i].name, json, strlen(json) + 1);
        } else if (strcmp(EVENTS[i].c_data, "none") == 0) {
            host.emit(EVENTS[i].name, NULL, 0);
        } else {
            host.emit(EVENTS[i].name, text, strlen(text) + 1);
        }
    }
    frames(2);
    NSDictionary *heard = told_of(@"test_events");
    for (size_t i = 0; i < sizeof EVENTS / sizeof EVENTS[0]; i++) {
        NSArray *a = heard[@(EVENTS[i].name)];
        id want = strstr(EVENTS[i].c_data, "(int)")             ? @[ @3 ]
                : strncmp(EVENTS[i].c_data, "JSON", 4) == 0     ? @[ @{@"index" : @4} ]
                : strcmp(EVENTS[i].c_data, "none") == 0         ? @[ @"" ]
                                                                : @[ @"save:/option.sav" ];
        check(EVENTS[i].name, [a isEqual:want]);
    }
    unload(s);
    [NSFileManager.defaultManager removeItemAtPath:[NSString stringWithFormat:@"%s/data/scripts/natives.ts", folder]
                                             error:nil];
}

/* a marker of its own behind quest.tracked, quest.track and quest.clear, by their contract in natives.def */
static char marker[SDK_NAME] = "none";

static int fake_tracked(char *id, char *shown, char *title, char *objective) {
    id[0] = shown[0] = title[0] = objective[0] = 0;
    if (strcmp(marker, "none") == 0) {
        return 0;
    }
    snprintf(id, SDK_NAME, "%s", marker);
    return 1;
}

static int fake_track(const char *id, const char *expected) {
    if (strcmp(expected, marker) != 0 || (strcmp(id, "MinusYiga") != 0 && strcmp(id, "HotSpringEgg") != 0)) {
        return 0;
    }
    snprintf(marker, sizeof marker, "%s", id);
    return 1;
}

static int fake_clear(const char *expected) {
    if (strcmp(expected, marker) != 0) {
        return 0;
    }
    snprintf(marker, sizeof marker, "none");
    return 1;
}

static void quest_marker(const char *scripts) {
    static void *table[NNATIVES];
    memcpy(table, STUBS, sizeof table);
    table[N_quest_tracked] = (void *)(uintptr_t)fake_tracked;
    table[N_quest_track] = (void *)(uintptr_t)fake_track;
    table[N_quest_clear] = (void *)(uintptr_t)fake_clear;
    lib[0] = (Lib){.in = 1, .surface = "sdk", .table = table, .entries = NNATIVES};
    put(@"quests.ts", own_script(@"quests.ts"));
    Lib *s = load(1, scripts);
    frames(3);
    NSDictionary *t = told_of(@"test_quests");
    NSArray *want = @[
        @{@"asked" : @"MinusYiga for none", @"took" : @1, @"now" : @"MinusYiga"},
        @{@"asked" : @"HotSpringEgg for MinusYiga", @"took" : @1, @"now" : @"HotSpringEgg"},
        @{@"asked" : @"MinusYiga for none", @"took" : @0, @"now" : @"HotSpringEgg"},
        @{@"asked" : @"Nobody for HotSpringEgg", @"took" : @0, @"now" : @"HotSpringEgg"},
    ];
    check("game.quest.track: both IDs in their places, its answer as it is", [t[@"said"] isEqual:want]);
    check("game.quest.clear beside it", [t[@"cleared"] isEqual:@1] && [t[@"now"] isEqual:@"none"]);
    check("without the marker it saw: refused", [t[@"without"] isEqual:@0]);
    check("outside a handler: thrown", [t[@"early"] containsString:@"quest.track"]);
    unload(s);
    [NSFileManager.defaultManager removeItemAtPath:[NSString stringWithFormat:@"%s/data/scripts/quests.ts", folder]
                                             error:nil];
}

static void till_loaded_again(Lib **scripts, int slot, const char *path) {
    posted = 0;
    for (int i = 0; i < 200 && !posted; i++) {
        frames(1);
    }
    check("a change in the scripts' folder is seen", posted == 1);
    *scripts = again(*scripts, slot, path);
    frames(5);
}

/* ---- 2: the loader's gameplay functions (scripts/gameplay.ts) ---- */
static id step(const char *name) {
    char line[64];
    snprintf(line, sizeof line, "gameplay %s", name);
    command(line);
    frames(2);
    NSDictionary *t = told_of(@"test_gameplay");
    check(name, [t[@"step"] isEqual:@(name)]);
    return t[@"said"];
}

/* upstream draws a prompt on a thread of its own */
static int prompt_drawn(int device, unsigned codepoint) {
    __block int answer = -2;
    dispatch_group_t g = dispatch_group_create();
    dispatch_group_async(g, dispatch_get_global_queue(0, 0), ^{
        answer = prompt(device, codepoint);
    });
    check("a prompt is answered", dispatch_group_wait(g, dispatch_time(DISPATCH_TIME_NOW, 10 * (int64_t)NSEC_PER_SEC)) == 0);
    return answer;
}

static int all_empty(NSArray<NSString *> *said) {
    for (NSString *s in said) {
        if (s.length) {
            return 0;
        }
    }
    return 1;
}

static void marks_checked(Lib *l) {
    check("no marks but the other script's", over_n == 1 && over_xy[0][0] == 500);
    (void)step("marks");
    check("all scripts' as one set, by script and key", over_n == 4 && over_points == 7 && over_alpha == 1);
    const ZNShapeMark *box = &over[0];
    const ZNShapeMark *dot = &over[2];
    check("a polygon with the defaults", box->count == 4 && box->first == 0 && box->fill == 0xff4fd8ffU
                                             && !(box->line & 0xffU) && box->size == 3);
    check("its corners", over_xy[0][0] == -10 && over_xy[2][1] == 10);
    check("a dot with the defaults", over[1].count == 1 && over[1].first == 4 && over[1].size == 16);
    check("a dot's place, size and colours, faded by the alpha",
          dot->count == 1 && over_xy[dot->first][0] == 100 && over_xy[dot->first][1] == -50 && dot->size == 20
              && dot->fill == 0x11223340U && dot->line == 0x44556680U);
    check("the other's last, its place its own", over[3].first == 6 && over_xy[6][1] == 500);

    NSDictionary *wrong = step("wrong");
    NSArray<NSString *> *said = wrong[@"said"];
    for (NSString *why in said) {
        printf("  refused: %s\n", why.UTF8String);
    }
    check("each wrong one refused with its reason", said.count == 8 && ![said containsObject:@""]);
    check("an alpha past 1, more than fit with the other script's", [wrong[@"alpha"] length] && [wrong[@"full"] length]);
    check("what was there stays", over_n == 4 && dot->fill == 0x11223340U);
    (void)step("replace");
    check("a key's replaced, no other's", over_n == 4 && over_xy[over[2].first][0] == 7 && over_xy[over[3].first][0] == 500);
    (void)step("key");
    check("a key's cleared, no other's", over_n == 3 && over[0].count == 4 && over_xy[over[2].first][0] == 500);
    (void)step("empty");
    check("set to none", over_n == 1);
    (void)step("marks");
    (void)step("clear");
    check("all of the script's cleared, the other's stay", over_n == 1 && over_xy[0][0] == 500);

    (void)step("marks");
    store_turn("scripts", 0);
    frames(2);
    check("the Scripts switch off: none in the picture", over_n == 0);
    check("and no prompt asked of them", prompt_drawn(3, 0xe0e0) == -1);
    store_turn("scripts", 1);
    frames(2);
    check("on: back as they were", over_n == 4 && over_points == 7);
    const int sets = over_sets;
    frames(20);
    check("handed over only when they change", over_sets == sets);
    (void)l;
}

static void gameplay(const char *scripts_lib) {
    put(@"gameplay.ts", own_script(@"gameplay.ts"));
    put(@"marks_other.ts", own_script(@"marks_other.ts"));
    store_turn("freecam", 1);
    Lib *l = load(6, scripts_lib);
    frames(3);
    NSDictionary *said = step("say");
    check("another mod's switch read, the input the game's", [said[@"flying"] boolValue] && [said[@"active"] boolValue]);
    NSDictionary *switches = said[@"switches"];
    check("asked for again: the same", all_empty(@[ switches[@"again"] ]));
    for (NSString *why in switches[@"bad"]) {
        check("a key that is none: refused", why.length > 0);
    }
    NSArray<NSString *> *many = switches[@"many"];
    check("16 at most: the loader has 64 places for all mods",
          all_empty([many subarrayWithRange:NSMakeRange(0, 15)]) && many[15].length > 0);
    store_turn("freecam", 0);
    atomic_store(&input_active, 0);
    said = step("say");
    check("live: the switch off, the panel open", ![said[@"flying"] boolValue] && ![said[@"active"] boolValue]);
    check("only read", *store_slot("freecam") == 0);
    atomic_store(&input_active, 1);

    check("a prompt a script keeps: the font's own", prompt_drawn(3, 0xe0e0) == 0);
    check("one its layout moved: drawn", prompt_drawn(3, 0xe0e1) == -1);
    check("another controller's: drawn", prompt_drawn(1, 0xe0e0) == -1);
    NSArray<NSDictionary *> *drawn = step("say")[@"drawn"];
    check("what it was told", drawn.count == 3 && [drawn[0][@"codepoint"] isEqual:@0xe0e0] && [drawn[0][@"playstation"] boolValue]
                                  && ![drawn[0][@"moved"] boolValue] && [drawn[1][@"moved"] boolValue]
                                  && [drawn[2][@"device"] isEqual:@1] && ![drawn[2][@"playstation"] boolValue]);
    NSDictionary *late = step("late");
    check("both at the top level only", [late[@"modSwitch"] length] && [late[@"onDraw"] length]);

    marks_checked(l);
    [NSFileManager.defaultManager removeItemAtPath:[NSString stringWithFormat:@"%s/data/scripts/gameplay.ts", folder]
                                             error:nil];
    till_loaded_again(&l, 7, scripts_lib);
    check("the script deleted: its marks gone, the other's given again", over_n == 1 && over_xy[0][0] == 500);
    check("no script takes prompts: drawn as they are", prompt_drawn(3, 0xe0e0) == -1);
    unload(l);
    check("the scripts out: no marks", over_n == 0);
    [NSFileManager.defaultManager removeItemAtPath:[NSString stringWithFormat:@"%s/data/scripts/marks_other.ts", folder]
                                             error:nil];
}

/* ---- 3: a script's own switches told as they change (scripts/switches.ts) ---- */
static int heard; /* how much of what the script said was looked at */

static NSString *speaker = @"test_switches"; /* the script's list */

/* what the script said since the last look: exactly these, " | " between them */
static void hears(const char *what, const char *want) {
    NSArray<NSString *> *said = told_of(speaker)[@"said"];
    said = said ? said : @[];
    const NSUInteger from = MIN((NSUInteger)heard, said.count);
    NSString *new = [[said subarrayWithRange:NSMakeRange(from, said.count - from)] componentsJoinedByString:@" | "];
    heard = (int)said.count;
    if (![new isEqualToString:@(want)]) {
        printf("said: %s\nnot:  %s\n", new.UTF8String, want);
        check(what, 0);
        return;
    }
    check(what, 1);
}

#define MAIN_ON  "main true boolean true called | second true"
#define MAIN_OFF "main false boolean false called | second false"

static void turned(void) {
    const int bad = bad_notes;
    store_turn("switches.on", 0);
    hears("not on the thread that turns it", "");
    frames(1);
    hears("off: each function once, the game in reach, one that fails none of the others' matter", MAIN_OFF);
    check("the one that fails: a red note", bad_notes == bad + 1);
    check("kept as any other", strstr(store_saved(), "switches.on") != NULL);
    frames(20);
    store_turn("switches.on", 0);
    frames(2);
    hears("off as it was: nothing", "");
    store_turn("switches.on", 1);
    store_turn("switches.on", 0);
    frames(2);
    hears("on and off again between two frames: nothing", "");
    store_turn("switches.on", 1);
    frames(20);
    hears("on: once", MAIN_ON);
    store_turn("switches.silent", 0);
    store_turn("freecam", 1);
    store_turn("freecam", 0);
    frames(2);
    hears("another switch: nothing", "");

    store_turn("switches.other", 0);
    frames(1);
    hears("turned back from inside: not told there", "other false | other: after");
    frames(1);
    hears("but at the next frame", "other true");
    frames(5);
    hears("and that is all", "");
}

static void under_scripts(void) {
    store_turn("scripts", 0);
    frames(5);
    hears("Scripts off: each told, once", MAIN_OFF " | other false | other: after");
    store_turn("switches.on", 0);
    frames(2);
    hears("one turned off under it: off as it was", "");
    store_turn("scripts", 1);
    frames(5);
    hears("Scripts on: only the one that is on", "other true");
    store_turn("switches.on", 1);
    frames(2);
    hears("and the other when it is", MAIN_ON);
    store_turn("sdk", 0);
    frames(2);
    hears("the SDK off, no script runs: told as well", MAIN_OFF " | other false | other: after");
    store_turn("sdk", 1);
    frames(2);
    hears("and on", MAIN_ON " | other true");
}

static Lib *installed_again(Lib *l, const char *scripts_lib) {
    /* an install that is refused: the running scripts were stopped, and stay */
    ((void (*)(void))dlsym(l->image, "zn_save"))();
    hears("before an install: stop", "stop false");
    store_turn("switches.on", 0);
    frames(3);
    hears("stopped: nothing after it", "");
    check("a timer in case they stay", delayed.fn != NULL);
    void (*due)(void *) = delayed.fn;
    delayed.fn = NULL;
    due(delayed.arg);
    frames(3);
    hears("they stay: told how it stands", MAIN_OFF " | other true");

    /* one that goes on */
    store_turn("switches.other", 0);
    frames(1);
    heard = (int)[told_of(@"test_switches")[@"said"] count];
    frames(1);
    hears("(turned back by itself)", "other true");
    void (*frame)(void) = l->frame[0];
    l = again(l, 7, scripts_lib);
    hears("the old one's last word", "stop false");
    heard = 0;
    frames(3);
    hears("the new one's: ready, then how each stands", "ready | " MAIN_OFF " | other true");
    store_turn("switches.on", 1);
    @autoreleasepool {
        frame(); /* (the old one's frame, were it to run once more) */
    }
    hears("the old one says nothing", "");
    frames(1);
    hears("the new one is told", MAIN_ON);
    return l;
}

static void switch_events(const char *scripts_lib) {
    NSString *file = [NSString stringWithFormat:@"%s/data/scripts/switches.ts", folder];
    put(@"switches.ts", own_script(@"switches.ts"));
    store_turn("scripts", 0);
    Lib *l = load(6, scripts_lib);
    frames(5);
    hears("Scripts off as they go in: nothing runs", "");
    store_turn("scripts", 1);
    frames(5);
    hears("they start: ready, then how each stands", "ready | " MAIN_ON " | other true");
    NSDictionary *refused = told_of(@"test_refused");
    check("only a function, only at the top level", [refused[@"what"] length] && [refused[@"late"] length]);
    turned();
    under_scripts();
    l = installed_again(l, scripts_lib);

    unload(l);
    store_turn("switches.on", 0);
    @autoreleasepool {
        l->frame[0]();
    }
    hears("unloaded: stop, and no more", "stop true");
    store_turn("switches.on", 1);
    [NSFileManager.defaultManager removeItemAtPath:file error:nil];
}

/* ---- 4: its values told as they change, its timers (scripts/timers.ts) ---- */
#define SIZE(n) "size " n " number " n " called | second " n

static int clock_asked(void) {
    command("timers asked");
    frames(1);
    return [told_of(@"test_asked")[@"asked"] intValue];
}

static void values_told(void) {
    const int bad = bad_notes;
    *value_of("timers.size") = 30;
    hears("a value set: not on the thread that sets it", "");
    frames(1);
    hears("each function once, at the next frame", SIZE("30"));
    check("the one that fails: a red note", bad_notes == bad + 1);
    *value_of("timers.size") = 40;
    *value_of("timers.size") = 30;
    *value_of("timers.silent") = 1;
    frames(5);
    hears("there and back between two frames, one only read: nothing", "");
    store_turn("scripts", 0);
    frames(2);
    hears("Scripts off: the switch alone", "switch false");
    *value_of("timers.other") = 1;
    frames(5);
    hears("a value set then: not told", "");
    store_turn("scripts", 1);
    frames(5);
    hears("on: the switch, then what changed", "switch true | other 1");
}

static void timers_run(void) {
    const int asked = clock_asked();
    frames(200);
    check("a timer that waits: no JavaScript for it in 200 frames", clock_asked() == asked);
    const int bad = bad_notes;
    command("timers set");
    frames(5);
    hears("not due yet", "");
    usleep(150000);
    frames(3);
    hears("due: in order, one that fails none of the others' matter", "100, fails | 100");
    check("a red note for it", bad_notes == bad + 1);
    usleep(2000000);
    frames(3);
    hears("the later one, and none that was taken back", "2000");
    command("timers one");
    frames(1);
    store_turn("scripts", 0);
    frames(1);
    usleep(60000);
    frames(5);
    hears("Scripts off: it waits", "switch false");
    store_turn("scripts", 1);
    frames(1);
    hears("on: at the first frame, after its switch is told", "switch true | one");
}

static void values_and_timers(const char *scripts_lib) {
    speaker = @"test_timers";
    heard = 0;
    put(@"timers.ts", own_script(@"timers.ts"));
    Lib *l = load(6, scripts_lib);
    frames(5);
    hears("they start: ready, the switch, how each value stands", "ready | switch true | " SIZE("20") " | other 0");
    NSDictionary *refused = told_of(@"test_refused");
    check("a function only, at the top level only", [refused[@"what"] length] && [refused[@"late"] length]);
    values_told();
    timers_run();

    /* an install that is refused: told again; then an unload */
    ((void (*)(void))dlsym(l->image, "zn_save"))();
    *value_of("timers.size") = 50;
    frames(3);
    hears("stopped: nothing after it", "stop false");
    void (*due)(void *) = delayed.fn;
    delayed.fn = NULL;
    due(delayed.arg);
    frames(3);
    hears("they stay: told how all stand", "switch true | " SIZE("50") " | other 1");
    unload(l);
    *value_of("timers.size") = 60;
    @autoreleasepool {
        l->frame[0]();
    }
    hears("unloaded: stop, and no more", "stop true");
    [NSFileManager.defaultManager removeItemAtPath:[NSString stringWithFormat:@"%s/data/scripts/timers.ts", folder]
                                             error:nil];
}

/* ---- 5: the examples, over the renderer's own library ---- */
static NSMutableArray<NSDictionary *> *handed; /* what reached the renderer's interface: {fn, owner, text} */
static const ZNBulkMarkers *real; /* the library's own functions, behind the spies */

static int spy_set(const char *owner, const char *text) {
    const int ok = real->overlay_set(owner, text);
    @synchronized(handed) {
        [handed addObject:@{@"fn" : @"set", @"owner" : @(owner), @"text" : @(text), @"ok" : @(ok)}];
    }
    return ok;
}

static int spy_clear(const char *owner) {
    @synchronized(handed) {
        [handed addObject:@{@"fn" : @"clear", @"owner" : @(owner)}];
    }
    return real->overlay_clear(owner);
}

static int calls_of(const char *fn, const char *owner) {
    int n = 0;
    @synchronized(handed) {
        for (NSDictionary *h in handed) {
            n += [h[@"fn"] isEqual:@(fn)] && [h[@"owner"] isEqual:@(owner)];
        }
    }
    return n;
}

static NSString *last_text(const char *owner) {
    @synchronized(handed) {
        for (NSDictionary *h in handed.reverseObjectEnumerator) {
            if ([h[@"fn"] isEqual:@"set"] && [h[@"owner"] isEqual:@(owner)]) {
                return h[@"text"];
            }
        }
    }
    return nil;
}

static int fake_size(const char *path) {
    return strcmp(path, "Pouch.Armor.Content") == 0 ? 300 : 0;
}

static _Atomic(const char *) worn[3]; /* three of the pouch's places */

static int fake_string(const char *path, char *out) {
    const char *id = strcmp(path, "Pouch.Armor.Content[2].Name") == 0     ? atomic_load(&worn[0])
                   : strcmp(path, "Pouch.Armor.Content[299].Name") == 0 ? atomic_load(&worn[1])
                   : strcmp(path, "Pouch.Armor.Content[7].Name") == 0   ? atomic_load(&worn[2])
                                                                          : NULL;
    snprintf(out, SDK_NAME, "%s", id ? id : "");
    return 1;
}

static _Atomic int in_world;

/* how often the armor's example asked for the player or a quest's step (the renderer asks for the player too: in its own
   frame, on its own thread) */
static _Atomic int looked;

static void count_look(void) {
    atomic_fetch_add(&looked, pthread_main_np() && !(running && running->surface));
}

static int fake_pos(float *xyz) {
    count_look();
    xyz[0] = xyz[1] = xyz[2] = 0;
    return atomic_load(&in_world);
}

static _Atomic(const char *) quest_step; /* the riddle's, NULL: not to be read */
static const char *riddle;               /* a quest with a chest of armor whose giver's place is known */

static int fake_enum(const char *path, char *out) {
    count_look();
    const char *step = strncmp(path, "Step_", 5) == 0 && strcmp(path + 5, riddle) == 0 ? atomic_load(&quest_step) : NULL;
    snprintf(out, SDK_NAME, "%s", step ? step : "");
    return step != NULL;
}

static int armor_finds; /* finds.txt's */
static int armor_open;  /* those for sale and always there */
static NSDictionary<NSString *, NSString *> *item_names; /* the game's English ones (data/game/items.txt) */

static int fake_text(const char *file, const char *label, char *out) {
    NSString *name = strcmp(file, "ActorMsg/PouchContent") == 0 ? item_names[@(label)] : nil;
    snprintf(out, SDK_TEXT, "%s", name ? name.UTF8String : "");
    return name != nil;
}

static int fake_none(void) {
    return 0;
}

static ZNBulkMarkers spied;

static Lib *renderer(int slot, const char *path, Lib *old) {
    Lib *l = old ? again(old, slot, path) : load(slot, path);
    real = l->table;
    spied = *real;
    spied.overlay_set = spy_set;
    spied.overlay_clear = spy_clear;
    l->table = &spied;
    for (int i = 0; i < surfaces; i++) {
        fill(&surface[i]);
    }
    return l;
}

typedef struct {
    int in, markers, routes, hidden;
    char why[SDK_LINE];
} State;

static State state_of(const char *owner) {
    State s = {0};
    s.in = sdk_map_overlay_state(owner, &s.markers, &s.routes, &s.hidden, s.why);
    return s;
}

static int says(const Lib *l, const char *text) {
    char out[4096] = "";
    l->request("bulk_markers status", out, sizeof out);
    const int ok = strstr(out, text) != NULL;
    if (!ok) {
        printf("status, without \"%s\":\n%s\n", text, out);
    }
    return ok;
}


/* the examples as authored, or as the plain JavaScript made of them (EXAMPLES) */
static NSString *examples, *extension;

static NSString *example_text(NSString *name) {
    return text_of([NSString stringWithFormat:@"%@/%@.%@", examples, name, extension]);
}

static void put_example(NSString *name) {
    put([NSString stringWithFormat:@"%@.%@", name, extension], example_text(name));
}

/* 200 frames, then what is due after a second: the example asks for the player or a quest at most so often */
static void idle(const char *when, int most) {
    atomic_store(&looked, 0);
    frames(200);
    usleep(1050000);
    frames(3);
    const int n = atomic_load(&looked);
    if (n > most) {
        printf("missing_armor: %s: %d questions\n", when, n);
    }
    check("nothing asked in between", n <= most);
}

/* missing_armor.ts: two pieces had from the start, one of them upgraded twice; one acquired; one sold */
static void armor_example(Lib **scripts, const char *scripts_lib, const Lib *bulk) {
    atomic_store(&worn[0], "Armor_006_Head"); /* the Zora Helm as found */
    atomic_store(&worn[1], "Armor_1063_Lower"); /* the Ember Trousers, upgraded twice */
    put_example(@"missing_armor");
    NSString *list = example_text(@"lib/armor_access");
    NSRange none = [list rangeOfString:@" = {}" options:NSBackwardsSearch];
    check("the list by hand comes empty", none.length && [list substringFromIndex:none.location].length < 9);
    if (none.length) {
        put([@"lib/armor_access." stringByAppendingString:extension],
            [list stringByReplacingCharactersInRange:none
                                          withString:@" = {\n"
                                                      "  Armor_900_Upper: { is: 'free', basis: 'made up' },\n"
                                                      "  'Armor_900_Lower@-1926,-578': { is: 'puzzle', basis: 'made up' },\n"
                                                      "  Armor_702_Head: { is: 'free', basis: 'the files prove it is not' },\n"
                                                      "}"]);
    }
    atomic_store(&looked, 0);
    till_loaded_again(scripts, 6, scripts_lib);
    check("no save in yet: nothing put on the map", !state_of("missing_armor").markers);
    const int asked = atomic_load(&looked);
    frames(200);
    printf("missing_armor: the player looked for %d times, then %d in 200 frames\n", asked, atomic_load(&looked) - asked);
    check("the player looked for as it starts (told of its switch, of the value), then not each frame",
          asked > 0 && asked <= 3 && atomic_load(&looked) - asked <= 1);
    const int slot = 0;
    atomic_store(&in_world, 1);
    host.emit("game_loaded", &slot, sizeof slot);
    frames(3);
    State all = state_of("missing_armor"); /* (no reading in between: what was had is left out from the first picture) */
    printf("missing_armor: %d places, %d of them had already\n", all.markers, all.hidden);
    check("every place of the map files, what is had left out at once", all.markers == armor_finds && all.hidden == 2);
    [last_text("missing_armor") writeToFile:[NSString stringWithFormat:@"%s/missing_armor.tsv", folder]
                                 atomically:YES
                                   encoding:NSUTF8StringEncoding
                                      error:nil];
    char now[80];
    const int others = 2 + 1; /* the other script's, and what is left of the search's two */
    snprintf(now, sizeof now, "markers %d:", others + all.markers - 2);
    check("drawn with the others'", says(bulk, now));
    atomic_store(&worn[2], "Armor_014_Head"); /* one got */
    usleep(450000);
    check("acquired: its own marker goes within half a second", state_of("missing_armor").hidden == 3);
    snprintf(now, sizeof now, "markers %d:", others + all.markers - 3);
    check("and no other", says(bulk, now));
    atomic_store(&worn[2], NULL);
    usleep(700000);
    check("sold: back", state_of("missing_armor").hidden == 2);
    check("nothing else touched", state_of("other.camp").markers == 2 && state_of("other.camp").hidden == 0);
    store_turn("missing_armor.on", 0);
    frames(2);
    check("its switch: only its own", !state_of("missing_armor").markers && state_of("other.camp").markers == 2
                                          && real->count() == 2);
    store_turn("missing_armor.on", 1);
    frames(2);
    check("and back", state_of("missing_armor").markers == all.markers);
    store_turn("scripts", 0);
    frames(2);
    check("Scripts off: gone too", !state_of("missing_armor").markers);
    store_turn("scripts", 1);
    frames(2);
    check("Scripts on: back", state_of("missing_armor").markers == all.markers);
    idle("every place shown", 0);
    atomic_store(&worn[0], "Armor_006_Head");
    usleep(700000);
}

/* the scripts' folder changed: they are installed again. The armor's example with its switch off, then on with no save
   in and none told of */
static void armor_again(Lib **scripts, const char *scripts_lib) {
    const int all = state_of("missing_armor").markers;
    store_turn("missing_armor.on", 0);
    frames(2);
    put(@"other.ts", [own_script(@"other.ts") stringByAppendingString:@"\n"]);
    till_loaded_again(scripts, 7, scripts_lib);
    check("installed again, switched off: nothing", !state_of("missing_armor").markers);
    idle("switched off", 0);
    store_turn("missing_armor.on", 1);
    frames(2);
    check("switched on: all of it", state_of("missing_armor").markers == all);
    atomic_store(&in_world, 0);
    put(@"other.ts", [own_script(@"other.ts") stringByAppendingString:@"\n\n"]);
    till_loaded_again(scripts, 6, scripts_lib);
    check("installed again, no player: nothing yet", !state_of("missing_armor").markers);
    atomic_store(&in_world, 1);
    usleep(1050000);
    frames(3);
    check("the player there, no load told: within a second", state_of("missing_armor").markers == all);
    idle("shown", 0);
}

static int count_in(NSString *text, NSString *what) {
    return (int)[text componentsSeparatedByString:what].count - 1;
}

/* the marker's lines of the example's last overlay that say what, played till the example has looked at the quests */
static NSString *spoiler_free(void) {
    usleep(1050000);
    frames(3);
    return last_text("missing_armor");
}

/* spoiler-free: a free find stays, a puzzle's, a quest's and what is not known go, a quest's start stands in for it */
static void spoilers(void) {
    char who[SDK_NAME];
    float at[3];
    int layer = 0;
    check("a quest whose giver's place is known", sdk_quest_start(riddle, who, at, &layer) == 1);
    NSString *start = [NSString stringWithFormat:@"%.3f\t%.3f\t%.3f\t%d\t", (double)at[0], (double)at[1], (double)at[2], layer];
    NSString *all = last_text("missing_armor");
    const int made = strcmp(riddle, "Made_Riddle") == 0; /* (the made-up places: two classed by the test's own list) */
    check("off: every place, no quest start", count_in(all, @"\nitem\t") == armor_finds && !count_in(all, @"Quest start"));
    if (made) {
        check("among them the ones that will go", count_in(all, @"\n600.000\t40.000\t600.000\t") == 1
                                                      && count_in(all, @"Armor_900_Lower") > 0);
    }

    atomic_store(&quest_step, NULL);
    *value_of("missing_armor.spoiler_free") = 1;
    frames(1);
    NSString *t = last_text("missing_armor");
    const int free_ = armor_open + made; /* for sale and always there, and the one the list has as free */
    check("on: only what is proven free", state_of("missing_armor").markers == free_);
    check("the quest's step not to be read: no start, nothing in its place", !count_in(t, @"Quest start"));
    if (made) {
        check("the list's: the free one there, the puzzle's and the unknown not",
              count_in(t, @"Armor_900_Upper\t") + count_in(t, @"Armor_900_Upper\n") > 0
                  && !count_in(t, @"Armor_900_Lower") && !count_in(t, @"Armor_901_Head"));
        check("no gated one, none of a quest without a known giver", !count_in(t, @"Armor_702") && !count_in(t, @"Armor_701"));
    }

    for (int i = 0; i < 2; i++) { /* not accepted */
        atomic_store(&quest_step, i ? "Ready" : "NotReady");
        t = spoiler_free();
        check("not accepted: one start, however many pieces", count_in(t, @"Quest start") == 1
                                                                  && state_of("missing_armor").markers == free_ + 1);
        check("where the giver stands", count_in(t, start) == 1);
    }
    idle("spoiler-free: the one quest, once a second", 2); /* (a look due as it begins, and one after a second) */
    store_turn("missing_armor.on", 0);
    frames(2);
    check("switched off: nothing left", !state_of("missing_armor").markers);
    idle("spoiler-free, switched off", 0);
    store_turn("missing_armor.on", 1);
    frames(2);
    check("on: spoiler-free from its first picture", [last_text("missing_armor") isEqualToString:t]);
    store_turn("scripts", 0);
    frames(2);
    check("Scripts off: nothing left", !state_of("missing_armor").markers);
    idle("Scripts off", 0);
    store_turn("scripts", 1);
    frames(2);
    check("Scripts on: the same", [last_text("missing_armor") isEqualToString:t]);
    atomic_store(&quest_step, "Step01"); /* another save, the quest begun in it */
    const int slot = 1;
    host.emit("game_loaded", &slot, sizeof slot);
    frames(2);
    check("a save loaded: its quests at once", !count_in(last_text("missing_armor"), @"Quest start"));
    atomic_store(&quest_step, "Ready");
    host.emit("game_loaded", &slot, sizeof slot);
    frames(2);
    check("and back", [last_text("missing_armor") isEqualToString:t]);
    NSString *line = nil;
    for (NSString *row in [t componentsSeparatedByString:@"\n"]) {
        line = [row hasSuffix:@"\tQuest start"] ? row : line;
    }
    check("its label says nothing else", line && [line componentsSeparatedByString:@"\t"].count == 6);
    if (made) {
        check("the reward's place and name nowhere", !count_in(t, @"\n600.000\t40.000\t600.000\t")
                                                         && !count_in(t, @"\n640.000\t41.000\t610.000\t"));
        atomic_store(&worn[2], "Armor_710_Head"); /* one of its two pieces, upgraded */
        usleep(500000);
        const int hidden = state_of("missing_armor").hidden;
        atomic_store(&worn[1], "Armor_700_Upper"); /* and the other */
        usleep(500000);
        check("the start stays till all its pieces are had", state_of("missing_armor").hidden == hidden + 1);
        atomic_store(&worn[2], NULL);
        atomic_store(&worn[1], NULL);
        usleep(700000);
    }

    atomic_store(&quest_step, "Step01");
    t = spoiler_free();
    check("accepted: the start goes, the reward stays hidden", !count_in(t, @"Quest start")
                                                                   && state_of("missing_armor").markers == free_);
    atomic_store(&quest_step, "Complete");
    t = spoiler_free();
    check("complete: the same", !count_in(t, @"Quest start") && state_of("missing_armor").markers == free_);
    check("nobody else's changed", state_of("other.camp").markers == 2 && real->count() == 2);
    *value_of("missing_armor.spoiler_free") = 0;
    frames(1);
    t = last_text("missing_armor");
    check("off again: as before", [t isEqualToString:all]);
}

/* ---- 6: dragon_positions.ts: the game data's dragons, a look a second ---- */
static struct {
    _Atomic int minute, step; /* the in-game clock; how far they have flown */
    _Atomic int gone;         /* 1: no such game data */
    _Atomic int asked;
} dragon;

static int fake_vec3(const char *path, float *xyz) {
    static const char *const PATHS[] = {"Dragon_Fire_Pos", "Dragon_Ice_Pos", "Dragon_Electric_Pos"};
    atomic_fetch_add(&dragon.asked, 1);
    for (int i = 0; i < 3 && !atomic_load(&dragon.gone); i++) {
        if (strcmp(path, PATHS[i]) == 0) {
            xyz[0] = (float)(1000 * (i + 1) + atomic_load(&dragon.step));
            xyz[1] = i == 2 ? -400 : 300;
            xyz[2] = -500;
            return 1;
        }
    }
    return 0;
}

static ZNNode *clock_begin(const char *name) {
    return strstr(name, "GetCurrentTime") ? (ZNNode *)&dragon : NULL;
}

static int clock_params(const char *name, ZNNodeParam *out, int most) {
    if (!strstr(name, "GetCurrentTime") || most < 2) {
        return -1;
    }
    out[0] = (ZNNodeParam){.name = "Hour", .type = ZN_NODE_INT, .dir = ZN_NODE_OUT};
    out[1] = (ZNNodeParam){.name = "Minute", .type = ZN_NODE_INT, .dir = ZN_NODE_OUT};
    return 2;
}

static int clock_run(ZNNode *k, uint64_t owner) {
    (void)k;
    (void)owner;
    return 1;
}

static int clock_int(const ZNNode *k, const char *param, int *v) {
    (void)k;
    const int now = atomic_load(&dragon.minute);
    *v = strcmp(param, "Hour") == 0 ? now / 60 : now % 60;
    return 1;
}

static void clock_end(ZNNode *k) {
    (void)k;
}

/* a look later, minutes on and metres flown */
static State dragons_after(int minutes, int metres) {
    atomic_fetch_add(&dragon.minute, minutes);
    atomic_fetch_add(&dragon.step, metres);
    usleep(1050000);
    frames(3);
    return state_of("dragon_positions");
}

static void dragons_asked_for(void) {
    *value_of("dragon_positions.show") = 1;
    frames(2);
    check("asked for: three markers", state_of("dragon_positions").markers == 3);
    NSString *t = last_text("dragon_positions");
    check("Naydra on the surface where the game data has it", count_in(t, @"\n2005.000\t300.000\t-500.000\t1\t") == 1);
    check("Farosh in the Depths", count_in(t, @"\n3005.000\t-400.000\t-500.000\t2\t") == 1);
    check("each by its name", count_in(t, @"Dinraal") == 1 && count_in(t, @"Naydra") == 1 && count_in(t, @"Farosh") == 1);
    check("a second on: still three", dragons_after(1, 5).markers == 3);
    check("and moved", count_in(last_text("dragon_positions"), @"\n2010.000\t") == 1);
    check("old: gone", dragons_after(10, 0).markers == 0);
    check("moving again: back", dragons_after(1, 5).markers == 3);
    atomic_store(&dragon.gone, 1);
    check("no such game data: gone, no error", dragons_after(1, 5).markers == 0 && !bad_notes);
    atomic_store(&dragon.gone, 0);
    check("there again: back", dragons_after(1, 5).markers == 3);
}

/* the ways to turn it off, each: nothing on the map, nothing asked */
static void dragons_off(void) {
    static const char *const WAYS[] = {"dragon_positions.on", "scripts"};
    for (int i = 0; i < 3; i++) {
        double *show = value_of("dragon_positions.show");
        i < 2 ? store_turn(WAYS[i], 0) : (void)(*show = 0);
        frames(3);
        check("off: gone from the map", !state_of("dragon_positions").markers);
        const int asked = atomic_load(&dragon.asked);
        check("off: still gone, the game not asked", !dragons_after(1, 5).markers && atomic_load(&dragon.asked) == asked);
        i < 2 ? store_turn(WAYS[i], 1) : (void)(*show = 1);
        frames(3);
        check("on: back", state_of("dragon_positions").markers == 3);
    }
}

static void dragon_positions(Lib **scripts, const char *scripts_lib) {
    static void *nodes[sizeof(ZNNodes) / sizeof(void *)];
    ZNNodes clock = {.begin = clock_begin, .run = clock_run, .get_int = clock_int, .end = clock_end, .params = clock_params};
    for (size_t i = 0; i < sizeof nodes / sizeof *nodes; i++) {
        void *e = ((void **)&clock)[i];
        nodes[i] = e ? e : (void *)(uintptr_t)nobody;
    }
    lib[1] = (Lib){.in = 1, .surface = "nodes", .table = nodes, .entries = sizeof nodes / sizeof *nodes};
    ((void **)(uintptr_t)lib[0].table)[N_gd_get_vec3] = (void *)(uintptr_t)fake_vec3;
    bad_notes = 0;
    put_example(@"lib/dragons");
    put_example(@"dragon_positions");
    till_loaded_again(scripts, 5, scripts_lib);
    check("installed, not asked for: nothing on the map, the game not asked",
          !dragons_after(1, 5).markers && !atomic_load(&dragon.asked) && !calls_of("set", "dragon_positions"));
    dragons_asked_for();
    dragons_off();
    check("nobody else's touched", state_of("other.camp").markers == 2 && real->count() == 2 && !bad_notes);
}

static void example(const char *scripts_lib, const char *bulk_lib, const char *world) {
    static void *table[NNATIVES];
    memcpy(table, STUBS, sizeof table);
    char file[1300];
    snprintf(file, sizeof file, "%s/rails.txt", world);
    printf("%d rails", rails_load(file));
    snprintf(file, sizeof file, "%s/places.txt", world);
    printf(", %d places", places_load(file));
    snprintf(file, sizeof file, "%s/finds.txt", world);
    printf(", %d finds\n", finds_load(file));
    for (NSString *row in [text_of(@(file)) componentsSeparatedByString:@"\n"]) {
        armor_finds += [row hasPrefix:@"I Armor_"];
        armor_open += [row hasPrefix:@"I Armor_"] && [row hasSuffix:@" open -"];
    }
    char who[SDK_NAME];
    float at[3];
    int layer = 0;
    riddle = sdk_quest_start("Made_Riddle", who, at, &layer) ? "Made_Riddle" : "TreasureOfLambda";
    overlays_init(&host);
    table[N_map_overlay_set] = (void *)(uintptr_t)sdk_map_overlay_set;
    table[N_map_overlay_clear] = (void *)(uintptr_t)sdk_map_overlay_clear;
    table[N_map_overlay_state] = (void *)(uintptr_t)sdk_map_overlay_state;
    table[N_rail_find] = (void *)(uintptr_t)sdk_rail_find;
    table[N_rail_points] = (void *)(uintptr_t)sdk_rail_points;
    table[N_place_near] = (void *)(uintptr_t)sdk_place_near;
    table[N_place_find] = (void *)(uintptr_t)sdk_place_find;
    table[N_gd_size] = (void *)(uintptr_t)fake_size;
    table[N_gd_get_string] = (void *)(uintptr_t)fake_string;
    table[N_gd_get_bool] = (void *)(uintptr_t)fake_none;
    table[N_player_pos] = (void *)(uintptr_t)fake_pos;
    table[N_msg_text] = (void *)(uintptr_t)fake_text;
    table[N_item_places] = (void *)(uintptr_t)sdk_item_places;
    table[N_item_ranks] = (void *)(uintptr_t)sdk_item_ranks;
    table[N_quest_start] = (void *)(uintptr_t)sdk_quest_start;
    table[N_gd_get_enum] = (void *)(uintptr_t)fake_enum;
    lib[0].table = table;
    handed = [NSMutableArray array];
    NSMutableDictionary *names = [NSMutableDictionary dictionary];
    for (NSString *row in [text_of([NSString stringWithFormat:@"%s/data/game/items.txt", repository])
             componentsSeparatedByString:@"\n"]) {
        NSArray<NSString *> *w = [row componentsSeparatedByString:@" "];
        if (w.count > 3) {
            names[[w[0] stringByAppendingString:@"_Name"]] =
                [[w subarrayWithRange:NSMakeRange(3, w.count - 3)] componentsJoinedByString:@" "];
        }
    }
    item_names = names;
    put_example(@"dragon_routes");
    put_example(@"lib/rails");
    put(@"other.ts", own_script(@"other.ts"));
    put(@"wrong.ts", own_script(@"wrong.ts"));

    /* the scripts first: the renderer is not in yet, nothing is lost by it */
    bad_notes = 0;
    Lib *scripts = load(2, scripts_lib);
    frames(5);
    check("no renderer: handed on, not drawn, no error", !state_of("dragon_routes").in && !bad_notes);
    Lib *bulk = renderer(3, bulk_lib, NULL);
    check("a batch of the search's", real->clear() == 0);
    frames(5);
    State dragons = state_of("dragon_routes");
    printf("dragon_routes: %d markers, %d routes %s\n", dragons.markers, dragons.routes, dragons.why);
    check("the renderer in: given by itself, six lines, six chasms and the six places under them",
          dragons.in && dragons.markers == 12 && dragons.routes == 6 && !dragons.why[0]);
    check("once", calls_of("set", "dragon_routes") == 1);
    check("the other script's beside them", state_of("other.camp").markers == 2);
    NSString *text = last_text("dragon_routes");
    [text writeToFile:[NSString stringWithFormat:@"%s/dragon_routes.tsv", folder]
           atomically:YES
             encoding:NSUTF8StringEncoding
                error:nil];

    /* what is refused, and why */
    NSDictionary *wrong = told_of(@"test_wrong");
    NSArray<NSString *> *said = wrong[@"said"];
    check("a layer, a place, one point, a width, two lines, no list, no armor: each refused with its reason",
          said.count == 7 && ![said containsObject:@""]);
    for (NSString *why in said) {
        printf("  refused: %s\n", why.UTF8String);
    }
    check("an owner's name too long", [wrong[@"name"] length] > 0);
    check("one handle a name, the script's own as its owner",
          [wrong[@"same"] boolValue] && [wrong[@"owner"] isEqual:@"wrong"]);
    check("what it had stays", state_of("wrong").markers == 1);

    /* the search's batch: armor, by the socket as today */
    NSString *armor = [NSString stringWithFormat:@"%s/armor.tsv", folder];
    [@"zonai-markers\t2\ncategory\t28e5deff\tArmor chest\n1\t2\t3\t1\t0\tHood\nitem\tHood\tArmor_006_Head\n"
      "4\t5\t6\t1\t0\tShirt\nitem\tShirt\tArmor_006_Upper\nend\t2\n" writeToFile:armor
                                                                       atomically:YES
                                                                         encoding:NSUTF8StringEncoding
                                                                            error:nil];
    char out[4096];
    char line[1300];
    snprintf(line, sizeof line, "bulk_markers load %s", armor.UTF8String);
    check("armor in", bulk->request(line, out, sizeof out));
    check("all of them drawn as one: 2 + 12 + 2 + 1", says(bulk, "markers 17:") && real->count() == 2);
    atomic_store(&worn[0], "Armor_006_Head");
    usleep(700000);
    check("a piece had: its marker alone goes", says(bulk, "1 of 2 markers hidden") && says(bulk, "markers 16:"));
    check("the dragons' stay", state_of("dragon_routes").markers == 12);

    /* its switch */
    store_turn("dragon_routes.on", 0);
    frames(3);
    check("switched off: its own go", !state_of("dragon_routes").markers && !state_of("dragon_routes").routes);
    check("no other's", state_of("other.camp").markers == 2 && real->count() == 2 && says(bulk, "markers 4:"));
    store_turn("dragon_routes.on", 1);
    frames(3);
    check("on again", state_of("dragon_routes").routes == 6 && state_of("dragon_routes").markers == 12);
    store_turn("scripts", 0);
    frames(3);
    check("Scripts off: gone too", !state_of("dragon_routes").markers && !state_of("dragon_routes").routes);
    store_turn("scripts", 1);
    frames(3);
    check("Scripts on: back", state_of("dragon_routes").routes == 6 && state_of("dragon_routes").markers == 12);
    const int given = calls_of("set", "dragon_routes");
    frames(60);
    check("handed over only when the switch changes", calls_of("set", "dragon_routes") == given);

    /* the renderer loaded again: it starts empty, each owner gives its own again */
    bulk = renderer(4, bulk_lib, bulk);
    check("the next one starts empty", !state_of("dragon_routes").markers && !real->count());
    frames(5);
    check("then all of the scripts' are back by themselves",
          state_of("dragon_routes").routes == 6 && state_of("other.camp").markers == 2);
    check("armor again", bulk->request(line, out, sizeof out));

    /* the script deleted: the library runs the rest anew */
    NSString *script = [NSString stringWithFormat:@"%s/data/scripts/dragon_routes.%@", folder, extension];
    [NSFileManager.defaultManager removeItemAtPath:script error:nil];
    [NSFileManager.defaultManager removeItemAtPath:[NSString stringWithFormat:@"%s/data/scripts/wrong.ts", folder]
                                             error:nil];
    const int cleared = calls_of("clear", "dragon_routes");
    till_loaded_again(&scripts, 5, scripts_lib);
    check("cleared by its own name", calls_of("clear", "dragon_routes") == cleared + 1);
    check("the example gone from the map", !state_of("dragon_routes").markers && !state_of("dragon_routes").routes);
    check("the other script's given anew, the armor as it was",
          state_of("other.camp").markers == 2 && real->count() == 2 && says(bulk, "1 of 2 markers hidden"));

    armor_example(&scripts, scripts_lib, bulk);
    armor_again(&scripts, scripts_lib);
    spoilers();
    dragon_positions(&scripts, scripts_lib);

    /* unloaded */
    unload(scripts);
    check("the dragons' markers with them", !state_of("dragon_positions").markers);
    check("the scripts out: none of theirs left", !state_of("other.camp").markers && !state_of("missing_armor").markers);
    check("the armor stays", real->count() == 2 && says(bulk, "markers 1:"));
    unload(bulk);
    check("the renderer out: natives answer 0", !state_of("dragon_routes").in
                                                    && !sdk_map_overlay_set("x", "zonai-markers\t2\nend\t0\n"));
}

int main(int argc, char **argv) {
    @autoreleasepool {
        if (argc != 6 && argc != 7) {
            return 2;
        }
        setvbuf(stdout, NULL, _IOLBF, 0);
        folder = argv[3];
        repository = argv[4];
        examples = argc == 7 ? @(argv[6]) : [@(argv[4]) stringByAppendingString:@"/examples/scripts"];
        extension = argc == 7 ? @"js" : @"ts";
        told = [NSMutableDictionary dictionary];
        host_make();
        natives_and_events(argv[1]);
        quest_marker(argv[1]);
        gameplay(argv[1]);
        switch_events(argv[1]);
        values_and_timers(argv[1]);
        example(argv[1], argv[2], argv[5]);
        printf("the scripts' runtime: %d checks, %d failed\n", checks, failures);
        return failures != 0;
    }
}
