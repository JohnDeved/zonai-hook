/* icon.texture (src/sdk/icons.c) against a resource loader of its own that behaves as the game's
   (pause_item_overlay_icon, pause_item_overlay_frame): res_load with a kind-2 argument finds only an icon the game has
   loaded and refuses any other at once (status 8, nothing held); res_load_full (kind 1) loads it into the UI's icon
   heap (none before the UI has one), done some frames later; res_loaded says so, res_bind binds it, and only a bound
   binder answers res_get. An icon no menu has shown loads from the first ask, as the cells' own do; one the game has
   loaded is found without a load; no call into the game runs off the frame (icon.texture on a cell's thread only
   reads); a load refused in full is asked again a quarter second on; one loading or loaded never again. Under the
   address and undefined-behaviour sanitizers. */
#include "sdk/sdk_int.h"

#include <dirent.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

const ZNHost *zn_host;
static int fails;

static void check(const char *what, int ok) {
    if (!ok) {
        fails++;
        (void)printf("FAIL %s\n", what);
    }
}

/* ---- the game's resources here: an icon's resource, its TextureInfo at RES_TEXTURE, ready to draw ---- */
enum {
    ICONS = 8,
    REFUSED = 8,      /* res_load's status for an icon the game has not loaded */
    LOAD_FRAMES = 3,  /* a full load is done this many frames on */
    WAIT_US = 300000, /* past the SDK's quarter second before a refused load is asked again */
};

typedef struct {
    char actor[SDK_NAME];
    int loaded;  /* the game has loaded it (a menu showed it): res_load finds it */
    int frames;  /* a full load's frames to go (-1: none asked) */
    int in_heap; /* loaded into the UI's icon heap (by a full load) */
    _Alignas(16) uint8_t res[RES_TEXTURE + 8];
} Icon;

static Icon icons[ICONS];
static int nicons;
static int finds, full_loads, binds; /* the game's calls */
static int off_frame;                /* a call into the game made off the frame (a cell's thread) */
static int in_frame;
static uint64_t ui_heap; /* the UI object's icon heap (0: none yet) */

static uint64_t ready_fn(uint64_t tex) {
    (void)tex;
    return 1;
}

static const uint64_t TEXTURE_VTABLE[(TEXTURE_READY / 8) + 1] = {[TEXTURE_READY / 8] = (uint64_t)(uintptr_t)ready_fn};

/* the game's globals: the full load argument's class (its vtable +0x10), "", the UI object holding the icon heap */
static const uint64_t FULL_ARG_CLASS[4];
static const char EMPTY[] = "";
static uint64_t ui_object[(UI_ICON_HEAP / 8) + 1];
static uint64_t ui_global, got_class, got_empty, got_ui; /* the GOT slots (set in main) */

static Icon *icon_named(const char *actor) {
    for (int i = 0; i < nicons; i++) {
        if (strcmp(icons[i].actor, actor) == 0) {
            return &icons[i];
        }
    }
    Icon *ic = &icons[nicons++];
    snprintf(ic->actor, sizeof ic->actor, "%s", actor);
    ic->frames = -1;
    const uint64_t vtable = (uint64_t)(uintptr_t)TEXTURE_VTABLE;
    memcpy(ic->res + RES_TEXTURE, &vtable, sizeof vtable);
    return ic;
}

/* the path object's text, "UI/Tex/Icon/<actor>.bntx": its icon */
static Icon *icon_of(const void *path) {
    char actor[SDK_NAME];
    const char *text = NULL;
    memcpy((void *)&text, path, sizeof text);
    const char *start = strrchr(text, '/');
    const char *dot = strstr(text, ".bntx");
    if (!start || !dot || dot <= start + 1) {
        return NULL;
    }
    snprintf(actor, sizeof actor, "%.*s", (int)(dot - start - 1), start + 1);
    return icon_named(actor);
}

static Icon *icon_bound_to(const uint8_t *b) {
    uint64_t res = 0;
    memcpy(&res, b + 8, sizeof res);
    for (int i = 0; i < nicons && res; i++) {
        if (res == (uint64_t)(uintptr_t)icons[i].res) {
            return &icons[i];
        }
    }
    return NULL;
}

static void binder_set(uint8_t *b, uint8_t flags, uint8_t kind, int status, const Icon *ic) {
    const uint64_t res = ic ? (uint64_t)(uintptr_t)ic->res : 0;
    b[0] = flags;
    b[1] = kind;
    memcpy(b + 4, &status, sizeof status);
    memcpy(b + 8, &res, sizeof res);
}

static void game_call(void) {
    off_frame += !in_frame;
}

/* res_load, kind 2: found (bound at once) when the game has loaded the icon, else refused */
static int fake_res_load(void *binder, void *path, void *arg, int *status) {
    uint8_t *b = binder;
    const uint8_t *a = arg;
    game_call();
    finds++;
    const Icon *ic = icon_of(path);
    const int found = ic && a[8] == 2 && (ic->loaded || ic->in_heap);
    binder_set(b, found ? RES_REQUESTED | RES_BOUND : 0x0c, 2, found ? 3 : REFUSED, found ? ic : NULL);
    if (status) {
        *status = found ? 3 : REFUSED;
    }
    return found;
}

/* res_load_full, kind 1: the icon loaded into the argument's heap, done LOAD_FRAMES frames on (none without a heap) */
static int fake_res_load_full(void *binder, void *path, void *arg, int *status) {
    uint8_t *b = binder;
    const uint8_t *a = arg;
    uint64_t vtable = 0;
    uint64_t heap = 0;
    uint64_t text = 0;
    game_call();
    full_loads++;
    memcpy(&vtable, a, sizeof vtable);
    memcpy(&heap, a + 0x30, sizeof heap);
    memcpy(&text, a + 0x60, sizeof text);
    Icon *ic = icon_of(path);
    const int ok =
        ic && a[8] == 1 && heap && heap == ui_heap && text == got_empty && vtable == got_class + RES_LOAD_FULL_VTABLE;
    if (ok) {
        ic->frames = LOAD_FRAMES;
    }
    binder_set(b, ok ? RES_REQUESTED : 0x0c, 1, ok ? 4 : REFUSED, ok ? ic : NULL);
    if (status) {
        *status = ok ? 4 : REFUSED;
    }
    return ok;
}

/* res_loaded: requested, not bound, its load done */
static int fake_res_loaded(void *binder) {
    const uint8_t *b = binder;
    const Icon *ic = icon_bound_to(b);
    game_call();
    return (b[0] & (RES_REQUESTED | RES_BOUND)) == RES_REQUESTED && ic && ic->frames == 0;
}

/* res_bind: a loaded one bound (status 1) */
static int fake_res_bind(void *binder, void *zero) {
    uint8_t *b = binder;
    (void)zero;
    game_call();
    if (!fake_res_loaded(binder)) {
        return 0;
    }
    binds++;
    icon_bound_to(b)->in_heap = 1;
    b[0] |= RES_BOUND;
    memcpy(b + 4, &(int){1}, sizeof(int));
    return 1;
}

/* res_get: the resource of a bound binder, else 0 */
static uint64_t fake_res_get(void *binder) {
    const uint8_t *b = binder;
    uint64_t res = 0;
    memcpy(&res, b + 8, sizeof res);
    return (b[0] & (RES_REQUESTED | RES_BOUND)) == (RES_REQUESTED | RES_BOUND) ? res : 0;
}

/* a frame: the game's loads progress, then the SDK's */
static void frame(void) {
    for (int i = 0; i < nicons; i++) {
        icons[i].frames -= icons[i].frames > 0;
    }
    in_frame = 1;
    icons_frame();
    in_frame = 0;
}

static void frames(int n) {
    for (int i = 0; i < n; i++) {
        frame();
    }
}

/* ---- the host ---- */
static uint64_t sym(const char *name) {
    static const struct {
        const char *name;
        uint64_t at;
    } places[] = {
        {"res_load", (uint64_t)(uintptr_t)fake_res_load},
        {"res_load_full", (uint64_t)(uintptr_t)fake_res_load_full},
        {"res_loaded", (uint64_t)(uintptr_t)fake_res_loaded},
        {"res_bind", (uint64_t)(uintptr_t)fake_res_bind},
        {"res_get", (uint64_t)(uintptr_t)fake_res_get},
        {"res_load_arg_vtable", 0x1000},
        {"res_load_full_arg_class", (uint64_t)(uintptr_t)&got_class},
        {"res_empty_text", (uint64_t)(uintptr_t)&got_empty},
        {"ui_icon_heap_owner", (uint64_t)(uintptr_t)&got_ui},
    };

    for (size_t i = 0; i < sizeof places / sizeof places[0]; i++) {
        if (strcmp(name, places[i].name) == 0) {
            return places[i].at;
        }
    }
    return 0;
}

static int host_read(uint64_t address, void *out, size_t n) {
    memcpy(out, (const void *)(uintptr_t)address, n);
    return 1;
}

static void *keep(const char *key, size_t size) {
    (void)key;
    return calloc(1, size);
}

static int path(int root, const char *file, char *out, size_t n) {
    snprintf(out, n, "/tmp/icons_test.%d.%d/%s", (int)getpid(), root, file);
    return 1;
}

static void say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

static void say(const char *fmt, ...) {
    (void)fmt;
}

/* ---- a cell's corner asking on another thread (the inventory's cells') ---- */
typedef struct {
    const char *actor;
    uint64_t tex;
} Ask;

static void *cells(void *arg) {
    Ask *a = arg;
    a->tex = sdk_icon_texture(a->actor);
    return NULL;
}

static uint64_t from_cells(const char *actor) {
    Ask a = {actor, 0};
    pthread_t t = NULL;
    if (pthread_create(&t, NULL, cells, &a) != 0) {
        return 0;
    }
    (void)pthread_join(t, NULL);
    return a.tex;
}

static uint64_t texture_of(const char *actor) {
    return (uint64_t)(uintptr_t)icon_named(actor)->res + RES_TEXTURE;
}

/* ---- the cases ---- */
/* a fused bow's material no menu has shown (a cold start): loaded from the first ask, as a cell loads its own */
static void never_shown(void) {
    check("asked first (a bow's cell): 0, no call into the game off the frame", from_cells("WaterFruit") == 0);
    frame();
    check("the next frame: not found (refused), loaded in full", finds == 1 && full_loads == 1);
    check("loading: 0", sdk_icon_texture("WaterFruit") == 0);
    frames(LOAD_FRAMES - 1);
    check("loading: not asked again", finds == 1 && full_loads == 1 && binds == 0);
    frame();
    check("its load done: bound", binds == 1);
    check("drawn (main thread)", sdk_icon_texture("WaterFruit") == texture_of("WaterFruit"));
    check("drawn (a cell's thread)", from_cells("WaterFruit") == texture_of("WaterFruit"));
    frames(5);
    check("kept: not asked again", finds == 1 && full_loads == 1 && binds == 1);
}

/* the game's own already loaded (a bow's icon, the picker's): found, no full load */
static void loaded_already(void) {
    icon_named("Weapon_Bow_106")->loaded = 1;
    (void)sdk_icon_texture("Weapon_Bow_106");
    const int fulls = full_loads;
    frame();
    check("loaded by the game: found at once, no full load", full_loads == fulls);
    check("loaded by the game: drawn", sdk_icon_texture("Weapon_Bow_106") == texture_of("Weapon_Bow_106"));
}

/* before the UI has its icon heap (the title screen): nothing loaded in full, asked again a while later */
static void no_heap_yet(void) {
    ui_object[UI_ICON_HEAP / 8] = 0;
    ui_heap = 0;
    (void)sdk_icon_texture("BombFruit");
    const int asked = finds;
    frame();
    check("no UI heap: refused, no full load", finds == asked + 1 && sdk_icon_texture("BombFruit") == 0);
    ui_heap = 0x5000;
    ui_object[UI_ICON_HEAP / 8] = ui_heap;
    frame();
    check("the heap there: not asked again within the quarter second", finds == asked + 1);
    (void)usleep(WAIT_US);
    frames(LOAD_FRAMES + 1);
    check("a while later: loaded in full, bound, drawn", sdk_icon_texture("BombFruit") == texture_of("BombFruit"));
}

/* icon.compose on a profile the game keeps no icon folder in yet: the folder made, the picture in it; drop takes it out
 */
static void composed_first(void) {
    static const uint8_t png[] = {
        /* one grey pixel */
        0x89, 'P',  'N',  'G',  0x0d, 0x0a, 0x1a, 0x0a, 0,    0,    0,    0x0d, 'I',  'H',  'D',  'R',  0,
        0,    0,    1,    0,    0,    0,    1,    8,    0,    0,    0,    0,    0x3a, 0x7e, 0x9b, 0x55, 0,
        0,    0,    0x0a, 'I',  'D',  'A',  'T',  0x78, 0x9c, 0x63, 0x68, 0,    0,    0,    0x82, 0,    0x81,
        0x77, 0xcd, 0x72, 0xb6, 0,    0,    0,    0,    'I',  'E',  'N',  'D',  0xae, 0x42, 0x60, 0x82,
    };
    static const int ROOTS[] = {ZN_DIR_ZONAI, ZN_DIR_PROFILE};
    char dir[1024];
    char file[1100];
    for (int i = 0; i < 2; i++) {
        (void)path(ROOTS[i], "", dir, sizeof dir);
        (void)mkdir(dir, 0755);
    }
    (void)path(ZN_DIR_ZONAI, "icons", dir, sizeof dir);
    (void)mkdir(dir, 0755);
    (void)snprintf(file, sizeof file, "%s/Zn_A.png", dir);
    FILE *f = fopen(file, "wb");
    check("a source icon", f && fwrite(png, 1, sizeof png, f) == sizeof png);
    if (f) {
        (void)fclose(f);
    }
    (void)path(ZN_DIR_ZONAI, "enums.txt", file, sizeof file);
    f = fopen(file, "w");
    if (f) {
        (void)fprintf(f, "E PouchCategory Weapon=0 Bow=1\n");
        (void)fclose(f);
    }
    check("the categories", enums_load(file) == 1);
    (void)path(ZN_DIR_PROFILE, "cache", dir, sizeof dir);
    (void)mkdir(dir, 0755);
    (void)path(ZN_DIR_PROFILE, "cache/0", dir, sizeof dir);
    (void)mkdir(dir, 0755);
    (void)path(ZN_DIR_PROFILE, "cache/0/icon", dir, sizeof dir);
    check("no icon folder yet", access(dir, F_OK) != 0);
    const int number = sdk_icon_compose("Zn_A", "Zn_A", 1, -1);
    check("compose: a number", number >= 0);
    int made = 0;
    for (int i = 0; i < 200 && !made; i++) { /* on the SDK's queue */
        usleep(10000);
        DIR *d = opendir(dir);
        for (const struct dirent *e = d ? readdir(d) : NULL; e; e = readdir(d)) {
            made |= strstr(e->d_name, ".png") != NULL && e->d_name[0] != '.';
        }
        if (d) {
            (void)closedir(d);
        }
    }
    check("compose: its picture, the folder made for it", made);
    (void)path(ZN_DIR_PROFILE, "cache/0/icon/Bow_000.png", file, sizeof file);
    check("drop", number == 0 && access(file, F_OK) == 0 && sdk_icon_drop(1, number));
    for (int i = 0; i < 200 && access(file, F_OK) == 0; i++) {
        usleep(10000);
    }
    check("drop: the picture gone", access(file, F_OK) != 0);
}

int main(void) {
    static ZNHost h;
    ui_heap = 0x5000;
    ui_object[UI_ICON_HEAP / 8] = ui_heap;
    got_class = (uint64_t)(uintptr_t)FULL_ARG_CLASS;
    got_empty = (uint64_t)(uintptr_t)EMPTY;
    ui_global = (uint64_t)(uintptr_t)ui_object;
    got_ui = (uint64_t)(uintptr_t)&ui_global;
    h.size = sizeof h;
    h.sym = sym;
    h.read = host_read;
    h.keep = keep;
    h.path = path;
    h.log = say;
    zn_host = &h;
    if (!icons_init(&h)) {
        (void)printf("FAIL icons_init\n");
        return 1;
    }
    check("no actor: 0", sdk_icon_texture("") == 0 && sdk_icon_texture(NULL) == 0 && finds == 0);
    never_shown();
    loaded_already();
    no_heap_yet();
    composed_first();
    check("no call into the game off the frame", off_frame == 0);
    (void)printf("icons_test: %s\n", fails ? "FAILED" : "ok");
    return fails ? 1 : 0;
}
