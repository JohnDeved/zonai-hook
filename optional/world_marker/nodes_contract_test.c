/* The nodes world_marker asks, in an SDK image as built and the data files it reads (copies of the ones that are in):
   each is there, runs without an owner, takes the inputs and has the outputs under the names and types the library
   uses. Nothing is run: that is the game's code. And the SDK's natives keep their order: the ones an older image lists
   come first, the same, in a newer one's list. nodes_contract_test <data folder> <sdk.dylib> [<newer sdk.dylib>] */
#include <zonai/map_icons.h>
#include <zonai/sdk.h>

#include <dlfcn.h>
#include <stdlib.h>

static const char *folder;
static const ZNNodes *nodes;
static int (*natives)(const char *, char *, size_t);
static int (*call)(const char *, char *, size_t);
static const ZNMapIcons *icons;
static int failures;

static void check(const char *what, int ok) {
    failures += !ok;
    if (!ok) {
        (void)printf("FAIL %s\n", what);
    }
}

static int provide(const char *name, int version, const void *table, size_t bytes) {
    if (strcmp(name, "nodes") == 0) {
        check("the surface nodes, this version and size", version == NODES_VERSION && bytes == sizeof(ZNNodes));
        nodes = table;
    }
    if (strcmp(name, "map_icons") == 0) {
        icons = table;
    }
    return 1;
}

static void request(const char *word, int (*fn)(const char *, char *, size_t)) {
    natives = strcmp(word, "natives") == 0 ? fn : natives;
    call = strcmp(word, "call") == 0 ? fn : call;
}

static void data(const char *file, char *out, size_t n) {
    (void)snprintf(out, n, "%s/%s", folder, file);
}

static int path(int root, const char *file, char *out, size_t n) {
    (void)root;
    data(file, out, n);
    return 0;
}

static void *keep(const char *key, size_t size) {
    (void)key;
    return calloc(1, size);
}

static void *fresh(const char *key, size_t size, int *made) {
    *made = 1;
    return keep(key, size);
}

static uint64_t sym(const char *name) {
    (void)name;
    return 0;
}

static void quiet(const char *fmt, ...) {
    (void)fmt;
}

static void frame(void (*fn)(void)) {
    (void)fn;
}

static int game(void (*fn)(void *), void *arg) {
    fn(arg);
    return 1;
}

static uint64_t none(void) {
    return 0;
}

static const void *use(const char *name, int version) {
    static uint64_t (*table[256])(void);
    (void)name;
    (void)version;
    for (int i = 0; i < 256; i++) {
        table[i] = none;
    }
    return table;
}

static int load(const char *image) {
    static ZNHost h;
    static uint8_t main_none[16];
    h = (ZNHost){
        .size = sizeof h,
        .abi = ZN_ABI,
        .main = main_none,
        .sym = sym,
        .on_request = request,
        .log = quiet,
        .on_frame = frame,
        .on_game_thread = game,
        .path = path,
        .data_path = data,
        .keep = keep,
        .keep_fresh = fresh,
        .provide = provide,
        .use = use
    };
    void *d = dlopen(image, RTLD_NOW | RTLD_LOCAL);
    int n = 0;
    const ZNMod *m = d ? ((const ZNMod *(*)(int *))dlsym(d, "zn_module"))(&n) : NULL;
    nodes = NULL;
    natives = NULL;
    for (int i = 0; i < n; i++) {
        if (strcmp(m[i].key, "sdk") == 0) {
            (void)m[i].install(&h);
        }
    }
    return nodes && natives;
}

static int list(char names[256][64]) {
    static char text[1 << 18];
    int n = 0;
    text[0] = 0;
    (void)natives("natives", text, sizeof text);
    for (char *line = strtok(text, "\n"); line && n < 256; line = strtok(NULL, "\n")) {
        const size_t len = strcspn(line, " (");
        if (memchr(line, '.', len) && len < 64) {
            (void)snprintf(names[n++], 64, "%.*s", (int)len, line);
        }
    }
    return n;
}

static void output(const char *node, const char *out, int type) {
    ZNNodeParam p[32];
    const int n = nodes->params(node, p, 32);
    int found = 0;
    for (int i = 0; i < n; i++) {
        found |= strcmp(p[i].name, out) == 0 && p[i].dir == ZN_NODE_OUT && p[i].type == type;
    }
    check(node, found);
}

/* a line as tools/zn call sends it: its number, -1 for another answer */
static int ask(const char *line) {
    char out[4096] = {0};
    int got = -1;
    (void)call(line, out, sizeof out);
    (void)printf("  %s %s%s", line, out, strchr(out, '\n') ? "" : "\n");
    return sscanf(out, "= %d", &got) == 1 ? got : -1;
}

/* the calls with a height in the image as built, by the developer socket's way in, up to the surface world_marker reads
 */
static void with_height(void) {
    ZNWorldIcon out[4];
    check("the surface map_icons", icons != NULL);
    const int flat = ask("call map.icon_add contract 100 -200 1 0");
    const int both = ask("call map.icon_add3 contract 10,20,30 1 0 3");
    check("two icons, ids of one kind", flat > 0 && both > 0 && flat != both);
    check(
        "the one that asks, with its height",
        icons && icons->world(out, 4) == 1 && out[0].id == both && out[0].xyz[1] == 20
    );
    char line[128];
    (void)snprintf(line, sizeof line, "call map.icon_move3 %d 11,-5,31 1", both);
    check("moved", ask(line) == 1 && icons && icons->world(out, 4) == 1 && out[0].xyz[1] == -5);
    (void)snprintf(line, sizeof line, "call map.icon_options %d 1", both);
    check("its marker off, its chevron kept", ask(line) == 1 && icons && icons->world(out, 4) == 0);
    (void)snprintf(line, sizeof line, "call map.icon_edge %d 1", both);
    check("the older calls take it", ask(line) == 1 && ask("call map.shape_clear contract") == 2);
}

int main(int argc, char **argv) {
    static char first[256][64];
    static char second[256][64];
    if (argc < 3) {
        return 2;
    }
    folder = argv[1];
    check("the SDK installs", load(argv[2]));
    if (!nodes) {
        return 1;
    }
    const float v[3] = {1, 2, 3};
    static const char *const MASKS[] = {"CanBeMiasma", "FilterCameraBody", "HitOnlyGround"};
    for (int i = 0; i < 3; i++) {
        ZNNode *k = nodes->begin("QueryPhysicsRayCastEntity");
        check(
            "the ray's inputs",
            k && nodes->set_vec3(k, "StartPos", v) && nodes->set_vec3(k, "EndPos", v)
                && nodes->set_text(k, "LayerHitMask", MASKS[i])
        );
        check("a mask that is none: refused", k && !nodes->set_text(k, "LayerHitMask", "NoSuchMask"));
        nodes->end(k);
    }
    output("QueryPhysicsRayCastEntity", "IsHit", ZN_NODE_BOOL);
    output("QueryPhysicsRayCastEntity", "Position", ZN_NODE_VEC3);
    output("QueryIsInSmallDungeon", "Bool", ZN_NODE_BOOL);
    output("QueryIsLargeDungeonMapMode", "IsMode", ZN_NODE_BOOL);
    const int n = list(first);
    if (argc > 3) {
        check("the newer SDK installs", load(argv[3]));
        const int m = natives ? list(second) : 0;
        int same = n > 0 && m >= n;
        for (int i = 0; i < n && same; i++) {
            same = strcmp(first[i], second[i]) == 0;
        }
        check("its natives: the older ones first, in their order", same);
        (void)printf("  %d natives, then %d; new:", n, m);
        for (int i = n; i < m; i++) {
            (void)printf(" %s", second[i]);
        }
        (void)printf("\n");
        with_height();
    }
    (void)printf(failures ? "contract: %d FAILED\n" : "contract: ok\n", failures);
    return failures != 0;
}
