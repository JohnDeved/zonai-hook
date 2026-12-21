#include <zonai/zonai.h>
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <dlfcn.h>

typedef int (*Request)(const char *, char *, size_t);
static Request call;

static void req(const char *key, Request fn) {
    if (!strcmp(key, "call")) {
        call = fn;
    }
}

static int game(void (*fn)(void *), void *arg) {
    fn(arg);
    return 1;
}

static void frame(void (*fn)(void)) { (void)fn; }
static void logger(const char *fmt, ...) { (void)fmt; }
static uint64_t sym(const char *key) { (void)key; return 0; }

static void data(const char *file, char *out, size_t n) {
    snprintf(out, n, "./offline/%s", file);
}

static int path(int root, const char *file, char *out, size_t n) {
    (void)root;
    data(file, out, n);
    return 0;
}

static struct { const char *key; size_t size; void *data; } slots[128];
static size_t used;

static void *fresh(const char *key, size_t size, int *created) {
    for (size_t i = 0; i < used; i++) {
        if (!strcmp(slots[i].key, key)) {
            assert(slots[i].size == size);
            *created = 0;
            return slots[i].data;
        }
    }
    assert(used < 128);
    *created = 1;
    slots[used].key = strdup(key);
    slots[used].size = size;
    slots[used].data = calloc(1, size);
    return slots[used++].data;
}

static void *keep(const char *key, size_t size) {
    int created;
    return fresh(key, size, &created);
}

static int provide(const char *key, int version, const void *table, size_t bytes) {
    (void)key;
    (void)version;
    (void)table;
    (void)bytes;
    return 1;
}

/* no other library's surface here: every entry answers 0, as the loader's while its provider is out */
static uint64_t surface_out(void) { return 0; }

static const void *use(const char *key, int version) {
    (void)key;
    (void)version;
    static uint64_t (*table[256])(void);
    for (size_t i = 0; i < 256; i++) {
        table[i] = surface_out;
    }
    return table;
}

static Request load_sdk(const char *file) {
    static ZNHost h = {
        .size = sizeof h, .abi = ZN_ABI, .sym = sym, .on_request = req, .log = logger,
        .on_game_thread = game, .on_frame = frame, .path = path, .data_path = data,
        .keep = keep, .keep_fresh = fresh, .provide = provide, .use = use,
    };
    void *d = dlopen(file, RTLD_NOW | RTLD_LOCAL);
    if (!d) {
        puts(dlerror());
        exit(1);
    }
    assert(*(int *)dlsym(d, "zn_abi") == ZN_ABI);
    const ZNMod *(*module)(int *) = dlsym(d, "zn_module");
    int n = 0;
    const ZNMod *m = module(&n);
    call = NULL;
    assert(n == 1 && !strcmp(m->key, "sdk") && m->install(&h) && call);
    return call;
}

static void expect(const char *line, int value) {
    char out[1024] = {0};
    call(line, out, sizeof out);
    int got = -1;
    printf("%s %s", line, out);
    assert(sscanf(out, "= %d", &got) == 1 && got == value);
}

int main(int argc, char **argv) {
    assert(argc == 3);
    Request first = load_sdk(argv[1]);
    expect("call map.icon_add demo 1000 0 1 0", 65);
    expect("call map.icon_edge 65 1", 1);
    expect("call map.poly_add demo \"0,0 30,0 30,30 0,30\" 1 0 0", 130);
    Request second = load_sdk(argv[2]);
    assert(second != first);
    int edge_found = 0;
    for (size_t i = 0; i < used; i++) {
        if (!strcmp(slots[i].key, "sdk.map_icon_edge")) {
            edge_found = 1;
            assert(((int *)slots[i].data)[0] == 65);
        }
    }
    assert(edge_found);
    expect("call map.icon_edge 65 0", 1);
    expect("call map.icon_edge 130 1", 0);
    expect("call map.shape_clear demo", 2);
    expect("call map.icon_edge 65 1", 0);
    puts("PASS two SDK images sharing host storage");
    return 0;
}
