/* naticon through the entry the loader uses: the built library dlopen'd, zn_abi checked, its ZN_MOD installed against a
   host table with a fake main (the cell setup's bl to pause_item_icon_load encoded as in 1.4.3), then only its
   registrations driven: commands, the frame, the two prefixes (as the loader chains them: the active image's), the
   surface. The game's side of the call is emulated as main does it: ldr x2, [x1], then "UI/Tex/Icon/%s.bntx" into
   the icon's own buffer. Offline: temporary folders, generated fixtures, no game. Run under TSan and ASan (make test).

   usage: naticon_test <naticon.dylib> <fixtures dir> */
#include "naticon.h"

#include <zonai/zonai.h>

#include <copyfile.h>
#include <dlfcn.h>
#include <mach/mach.h>
#include <mach/mach_vm.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

const ZNHost *zn_host;

static char last[512];

#define CHECK(x)                                                                                    \
    do {                                                                                            \
        if (!(x)) {                                                                                 \
            fprintf(stderr, "%s:%d: CHECK(%s) failed; last log: %s\n", __FILE__, __LINE__, #x, last); \
            exit(1);                                                                                \
        }                                                                                           \
    } while (0)

enum {
    MAIN_SIZE = 0x8000,
    AT_SETUP = 0x1000, /* pause_item_cell_setup */
    AT_LOAD = 0x4000,  /* pause_item_icon_load */
    AT_FRAME = 0x5000, /* pause_item_overlay_frame */
    CELL_CALL = 0xb88,
    IMAGES = 8,
};

/* ---- the host ---- */

static pthread_mutex_t log_lock = PTHREAD_MUTEX_INITIALIZER;
static _Atomic int verbose;
static void (*command)(const char *);
static void (*frame)(void);
static int (*request_fn)(const char *, char *, size_t);
/* each installed image's prefixes; the active one (the loader's chain) is the last that installed */
static void (*icon_fn[IMAGES])(ZNContext *);
static void (*page_fn[IMAGES])(ZNContext *);
static _Atomic int images, active;
static const NaticonSurface *surface;
static NaticonSurface surface_copy;
static uint32_t switch_on = 1;
static void *kept_mem;
static size_t kept_size;
static uint8_t *fake_main;
static char root[256], res[300];
static const char *fixtures;

__attribute__((format(printf, 1, 2))) static void host_log(const char *fmt, ...) {
    va_list a;
    va_start(a, fmt);
    pthread_mutex_lock(&log_lock);
    vsnprintf(last, sizeof last, fmt, a);
    if (verbose) {
        fprintf(stderr, "  log: %s\n", last);
    }
    pthread_mutex_unlock(&log_lock);
    va_end(a);
}

static int host_read(uint64_t address, void *out, size_t n) {
    mach_vm_size_t got = 0;
    return address && !mach_vm_read_overwrite(mach_task_self(), address, n, (mach_vm_address_t)(uintptr_t)out, &got)
        && got == n;
}
static int host_write(uint64_t address, const void *bytes, size_t n) {
    memcpy((void *)(uintptr_t)address, bytes, n);
    return address != 0;
}
static void host_on_command(void (*fn)(const char *)) { command = fn; }
static void host_on_frame(void (*fn)(void)) { frame = fn; }
static void host_on_request(const char *word, int (*fn)(const char *, char *, size_t)) {
    CHECK(!strcmp(word, "naticon"));
    request_fn = fn;
}
static uint64_t host_sym(const char *name) {
    return !strcmp(name, "pause_item_cell_setup") ? AT_SETUP
         : !strcmp(name, "pause_item_icon_load")  ? AT_LOAD
         : !strcmp(name, "pause_item_overlay_frame") ? AT_FRAME
                                                    : 0;
}
static int host_prefix(uint64_t func, void (*fn)(ZNContext *)) {
    const int i = images;
    CHECK(func == AT_LOAD || func == AT_FRAME);
    if (func == AT_LOAD) {
        icon_fn[i] = fn;
    } else {
        page_fn[i] = fn;
    }
    return 1;
}
static uint32_t *host_sw(const char *key) {
    CHECK(!strcmp(key, "naticon"));
    return &switch_on;
}
static int host_provide(const char *name, int version, const void *table, size_t size) {
    CHECK(!strcmp(name, "naticon") && version == NATICON_SURFACE_VERSION && size == sizeof surface_copy);
    memcpy(&surface_copy, table, size);
    surface = &surface_copy;
    return 1;
}
static void *host_keep_fresh(const char *key, size_t size, int *fresh) {
    CHECK(!strcmp(key, "naticon.store.1"));
    *fresh = kept_mem == NULL;
    if (!kept_mem) {
        kept_mem = calloc(1, size);
        kept_size = size;
    }
    CHECK(size == kept_size);
    return kept_mem;
}
static int host_path(int r, const char *file, char *out, size_t n) {
    CHECK(r == ZN_DIR_ZONAI);
    return snprintf(out, n, "%s/%s", root, file) < (int)n;
}

static ZNHost host;

static void host_init(void) {
    host.size = sizeof host;
    host.abi = ZN_ABI;
    host.read = host_read;
    host.write = host_write;
    host.log = host_log;
    host.on_command = host_on_command;
    host.on_frame = host_on_frame;
    host.on_request = host_on_request;
    host.sym = host_sym;
    host.prefix = host_prefix;
    host.sw = host_sw;
    host.provide = host_provide;
    host.keep_fresh = host_keep_fresh;
    host.path = host_path;
    fake_main = aligned_alloc(16384, MAIN_SIZE);
    CHECK(fake_main);
    memset(fake_main, 0, MAIN_SIZE);
    host.main = fake_main;
}

/* the cell setup's call word: 1 bl pause_item_icon_load (1.4.3's), 0 a nop, 2 a b (no link) there, 3 a bl elsewhere */
static void set_call(int kind) {
    const uint32_t imm = (uint32_t)(((int64_t)AT_LOAD - (AT_SETUP + CELL_CALL)) >> 2) & 0x3ffffffU;
    const uint32_t word = kind == 1 ? 0x94000000U | imm
                        : kind == 2 ? 0x14000000U | imm
                        : kind == 3 ? 0x94000000U | ((imm + 4) & 0x3ffffffU)
                                    : 0xd503201fU;
    memcpy(fake_main + AT_SETUP + CELL_CALL, &word, 4);
}

static uint64_t cell_ret(void) { return (uint64_t)(uintptr_t)fake_main + AT_SETUP + CELL_CALL + 4; }

/* the library at path loaded and installed as the loader does: 1 when its prefixes went in */
static int install(const char *path) {
    void *lib = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    CHECK(lib);
    const int *abi = dlsym(lib, "zn_abi");
    const ZNMod *(*module)(int *) = (const ZNMod *(*)(int *))dlsym(lib, "zn_module");
    CHECK(abi && *abi == ZN_ABI && module);
    int n = 0;
    const ZNMod *m = module(&n);
    CHECK(n == 1 && !strcmp(m->key, "naticon"));
    const int i = images;
    CHECK(i < IMAGES);
    CHECK(m->install(&host) == 1);
    CHECK(frame && command && surface && request_fn);
    CHECK(!icon_fn[i] == !page_fn[i]);
    active = i;
    images = i + 1;
    return icon_fn[i] != NULL;
}

/* ---- the game's side ---- */

typedef struct {
    char *buf;
    int32_t size;
} SafeString; /* the cell setup's &name: {char *, int} on its stack */

typedef struct {
    char path[128]; /* the icon object's own buffer (+0xd8): what the game loads */
} Icon;

/* the chain's prefixes at pause_item_icon_load (from: the first image to the active one), then the callee as main:
   the name read through x1 and formatted into the icon's buffer. The name the game loads is returned (in icon) and
   x1's name pointer in *cell_name */
static const char *icon_load_chain(Icon *icon, const char *name, uint64_t ret, int from, const char **cell_name) {
    char buf[96];
    snprintf(buf, sizeof buf, "%s", name);
    SafeString s = {buf, (int32_t)sizeof buf};
    ZNContext c;
    memset(&c, 0, sizeof c);
    c.x[0] = (uint64_t)(uintptr_t)icon;
    c.x[1] = (uint64_t)(uintptr_t)&s;
    c.x[3] = 1;
    c.x[30] = ret;
    const int to = active;
    for (int i = from; i <= to; i++) {
        if (icon_fn[i]) {
            icon_fn[i](&c);
        }
        CHECK(c.skip == ZN_RUN && c.x[30] == ret && c.x[0] == (uint64_t)(uintptr_t)icon);
    }
    const char *x2 = *(const char *const *)(uintptr_t)c.x[1]; /* ldr x2, [x1] */
    snprintf(icon->path, sizeof icon->path, "UI/Tex/Icon/%s.bntx", x2);
    if (cell_name) {
        *cell_name = x2;
    }
    CHECK(!strcmp(buf, name)); /* the caller's string untouched */
    return icon->path + 12;
}

/* the name the game loads for a cell of item `name` now ("Zn_Icon_001.bntx" style, the .bntx cut) */
static void cell(const char *name, char *out, size_t n) {
    Icon icon;
    const char *got = icon_load_chain(&icon, name, cell_ret(), active, NULL);
    snprintf(out, n, "%.*s", (int)(strlen(got) - 5), got);
}

static int shows(const char *name, const char *want) {
    char got[96];
    cell(name, got, sizeof got);
    if (strcmp(got, want)) {
        fprintf(stderr, "  %s shows %s, wanted %s\n", name, got, want);
        return 0;
    }
    return 1;
}

/* a frame; page: an item page drew during it (its cells' frame prefix ran) */
static void tick(int page) {
    if (page && page_fn[active]) {
        ZNContext c;
        memset(&c, 0, sizeof c);
        page_fn[active](&c);
    }
    frame();
}

static void run(const char *line) { command(line); }

static void status(char *out, size_t n) { CHECK(request_fn("", out, n)); }

static unsigned long long field(const char *key) {
    char s[400], k[40];
    status(s, sizeof s);
    snprintf(k, sizeof k, " %s ", key);
    if (!strncmp(s, key, strlen(key)) && s[strlen(key)] == ' ') {
        return strtoull(s + strlen(key) + 1, NULL, 10);
    }
    const char *p = strstr(s, k);
    CHECK(p);
    return strtoull(p + strlen(k), NULL, 10);
}

/* status without the refusals counter */
static void state(char *out, size_t n) {
    status(out, n);
    char *r = strstr(out, " refusals ");
    CHECK(r);
    *r = 0;
}

/* ---- the files ---- */

static void put_bytes(const char *name, const void *data, size_t n) {
    char tmp[400], to[400];
    snprintf(tmp, sizeof tmp, "%s/.%s.tmp", res, name);
    snprintf(to, sizeof to, "%s/%s", res, name);
    FILE *f = fopen(tmp, "wb");
    CHECK(f && fwrite(data, 1, n, f) == n && fclose(f) == 0);
    CHECK(rename(tmp, to) == 0);
}

static void put(const char *fixture) {
    char from[400], to[400];
    snprintf(from, sizeof from, "%s/%s", fixtures, fixture);
    snprintf(to, sizeof to, "%s/.icons.tsv.tmp", res);
    CHECK(copyfile(from, to, NULL, COPYFILE_DATA) == 0);
    snprintf(from, sizeof from, "%s/icons.tsv", res);
    (void)unlink(from); /* a link, a FIFO or a folder put there by a test */
    (void)rmdir(from);
    CHECK(rename(to, from) == 0);
}

static void put_text(const char *text) { put_bytes("icons.tsv", text, strlen(text)); }

static int refused(void) { return strstr(last, "refused") != NULL; }

/* the bundle is refused and nothing a reader sees, nor anything staged or kept, changed */
static void expect_refused(const char *what) {
    char before[400], after[400];
    state(before, sizeof before);
    const unsigned long long r = field("refusals");
    run("naticon reload");
    if (!refused()) {
        fprintf(stderr, "%s: not refused (%s)\n", what, last);
        exit(1);
    }
    state(after, sizeof after);
    CHECK(!strcmp(before, after));
    CHECK(field("refusals") == r + 1);
    tick(0);
}

/* ---- the concurrent part ---- */

static _Atomic int stop;
static _Atomic unsigned long long reads, menus, mixed;

/* the names each item may show: (A, B, C) per generation; v1, v2 and none (the game's) */
static const char *const SEEN[][3] = {
    {"Zn_Item_A", "Zn_Item_B", "Zn_Item_C"},
    {"Zn_Icon_001", "Zn_Icon_002", "Zn_Item_C"},
    {"Zn_Icon_011", "Zn_Icon_012", "Zn_Item_D"},
};

static int which(int item, const char *got) {
    for (int g = 0; g < 3; g++) {
        if (!strcmp(SEEN[g][item], got)) {
            return g;
        }
    }
    return -1;
}

static void *reader(void *arg) {
    unsigned seed = (unsigned)(uintptr_t)arg;
    static const char *const ITEMS[] = {"Zn_Item_A", "Zn_Item_B", "Zn_Item_C"};
    while (!stop) {
        const int i = (int)(rand_r(&seed) % 3);
        char got[96];
        cell(ITEMS[i], got, sizeof got);
        CHECK(which(i, got) >= 0);
        const char *s = surface->icon(ITEMS[i]);
        CHECK(s && (!strcmp(s, ITEMS[i]) || which(i, s) >= 0));
        /* another caller of pause_item_icon_load (not the cells'): always the game's own */
        Icon icon;
        const char *other = icon_load_chain(&icon, ITEMS[i], cell_ret() + 64, active, NULL);
        CHECK(!strncmp(other, ITEMS[i], strlen(ITEMS[i])));
        reads++;
    }
    return NULL;
}

/* the game's thread: frames; an item page open for a few frames, its cells set up at each (scrolling): every cell of
   one open page from one generation */
static void *game(void *arg) {
    unsigned seed = (unsigned)(uintptr_t)arg;
    while (!stop) {
        tick(0);
        const int frames = 1 + (int)(rand_r(&seed) % 4);
        int gen = -1;
        for (int f = 0; f < frames; f++) {
            char a[96], b[96];
            cell("Zn_Item_A", a, sizeof a);
            cell("Zn_Item_B", b, sizeof b);
            const int ga = which(0, a), gb = which(1, b);
            CHECK(ga >= 0 && ga == gb);
            if (gen >= 0 && gen != ga) {
                mixed++;
            }
            gen = ga;
            tick(1); /* the page drew this frame */
        }
        menus++;
    }
    return NULL;
}

/* ---- the test ---- */

int main(int argc, char **argv) {
    CHECK(argc == 3);
    fixtures = argv[2];
    verbose = getenv("NATICON_VERBOSE") != NULL;
    snprintf(root, sizeof root, "build/run.XXXXXX");
    CHECK(mkdtemp(root));
    snprintf(res, sizeof res, "%s/resources", root);
    host_init();
    zn_host = &host;
    set_call(1);

    /* the loader's entry; the cell call checked */
    CHECK(install(argv[1]));
    CHECK(field("native") == 1);
    char s[400], s2[400];

    /* nothing published: the game's icons */
    CHECK(shows("Zn_Item_A", "Zn_Item_A"));
    CHECK(surface->generation() == 0 && !strcmp(surface->icon("Zn_Item_A"), "Zn_Item_A"));

    /* no folder, no catalog: refused */
    run("naticon reload");
    CHECK(refused() && strstr(last, "resources folder"));
    CHECK(mkdir(res, 0700) == 0);
    put("v1.tsv");
    run("naticon reload");
    CHECK(refused() && strstr(last, "icons.txt missing"));
    {
        char from[400], to[400];
        snprintf(from, sizeof from, "%s/icons.txt", fixtures);
        snprintf(to, sizeof to, "%s/icons.txt", res);
        CHECK(copyfile(from, to, NULL, COPYFILE_DATA) == 0);
    }

    /* v1: staged, seen only after a frame (a cell set up before it: the game's) */
    run("naticon reload");
    CHECK(strstr(last, "generation 1 staged"));
    CHECK(field("staged") == 1 && field("current") == 0);
    CHECK(shows("Zn_Item_A", "Zn_Item_A"));
    tick(0);
    CHECK(field("current") == 1 && field("staged") == 0);
    CHECK(shows("Zn_Item_A", "Zn_Icon_001") && shows("Zn_Item_B", "Zn_Icon_002") && shows("Zn_Item_C", "Zn_Item_C"));
    CHECK(!strcmp(surface->icon("Zn_Item_A"), "Zn_Icon_001") && surface->generation() == 1);

    /* the cell the game read v1's A through: kept for the process (pinned), checked at the end */
    Icon icon;
    const char *v1_cell = NULL;
    (void)icon_load_chain(&icon, "Zn_Item_A", cell_ret(), active, &v1_cell);
    CHECK(v1_cell && !strcmp(v1_cell, "Zn_Icon_001"));

    /* only the cell setup's call: another caller and the switch off get the game's */
    {
        const char *other = icon_load_chain(&icon, "Zn_Item_A", cell_ret() + 4, active, NULL);
        CHECK(!strcmp(other, "Zn_Item_A.bntx"));
    }
    switch_on = 0;
    CHECK(shows("Zn_Item_A", "Zn_Item_A") && !strcmp(surface->icon("Zn_Item_A"), "Zn_Item_A"));
    switch_on = 1;

    /* v2 while an item page is open: held until no page drew during a frame (the resource boundary) */
    put("v2.tsv");
    run("naticon reload");
    CHECK(strstr(last, "generation 2 staged"));
    const unsigned long long held = field("held");
    tick(1);
    tick(1);
    CHECK(field("held") == held + 2 && field("current") == 1);
    CHECK(shows("Zn_Item_A", "Zn_Icon_001"));
    tick(0);
    CHECK(field("current") == 2 && field("previous") == 1);
    CHECK(shows("Zn_Item_A", "Zn_Icon_011") && shows("Zn_Item_C", "Zn_Item_D"));

    /* the same file again: nothing to do */
    run("naticon reload");
    CHECK(strstr(last, "unchanged"));

    /* repeated rollback: deterministic toggling between 2 and 1, no new slot, each at a boundary */
    const unsigned long long kept = field("kept");
    for (int i = 0; i < 500; i++) {
        run("naticon rollback");
        const int page = i % 3 == 0;
        tick(page); /* held when a page drew */
        if (page) {
            tick(0);
        }
        const int want = i % 2 ? 2 : 1;
        CHECK(field("current") == (unsigned long long)want && field("previous") == (unsigned long long)(3 - want));
        CHECK(shows("Zn_Item_A", want == 1 ? "Zn_Icon_001" : "Zn_Icon_011"));
        CHECK(shows("Zn_Item_C", want == 1 ? "Zn_Item_C" : "Zn_Item_D"));
        CHECK(field("kept") == kept);
    }
    CHECK(field("current") == 2);

    /* a rollback pending, the file equal to the current one: the file wins (the current one staged over it) */
    run("naticon rollback");
    run("naticon reload");
    CHECK(strstr(last, "generation 2 staged again"));
    tick(0);
    CHECK(field("current") == 2 && shows("Zn_Item_A", "Zn_Icon_011"));

    /* a staged one replaced before any frame: never seen, freed (ASan: no use) */
    put("v1.tsv");
    run("naticon reload"); /* kept v1 again: no new slot */
    put("empty.tsv");
    run("naticon reload");
    CHECK(strstr(last, "staged (0 icons"));
    put("v2.tsv");
    run("naticon reload"); /* v2 is current: but a staged one is pending, so v2 again over it */
    tick(0);
    CHECK(field("current") == 2 && shows("Zn_Item_A", "Zn_Icon_011"));
    CHECK(field("kept") == kept); /* the empty one was never published */

    /* fail closed: every bad bundle refused whole, nothing changed */
    static const char *const BAD[] = {
        "header", "version", "no_end", "count", "after_end", "no_newline", "crlf", "nul", "fields", "few_fields",
        "empty_field", "blank_line", "unknown", "texture", "bntx", "png", "layout", "msg", "traversal", "absolute",
        "dotted", "space", "utf8", "too_long", "unknown_to", "unknown_from", "self", "duplicate",
    };
    for (size_t i = 0; i < sizeof BAD / sizeof BAD[0]; i++) {
        char f[64];
        snprintf(f, sizeof f, "bad/%s.tsv", BAD[i]);
        put(f);
        expect_refused(BAD[i]);
        CHECK(shows("Zn_Item_A", "Zn_Icon_011"));
    }
    CHECK(strstr(last, "given twice"));
    {
        char p[400], t[400];
        snprintf(p, sizeof p, "%s/icons.tsv", res);
        snprintf(t, sizeof t, "%s/v1.tsv", fixtures);
        char abs[1024];
        CHECK(realpath(t, abs));
        (void)unlink(p);
        CHECK(symlink(abs, p) == 0);
        expect_refused("a link");
        CHECK(strstr(last, "icons.tsv missing or a link")); /* the first layer (O_NOFOLLOW), not the inode check */
        (void)unlink(p);
        CHECK(mkfifo(p, 0600) == 0);
        expect_refused("a FIFO");
        (void)unlink(p);
        CHECK(mkdir(p, 0700) == 0);
        expect_refused("a folder");
        CHECK(rmdir(p) == 0);
        /* over the size limit (256 KiB): a comment line made long */
        const size_t big = (256 << 10) + 64;
        char *text = malloc(big);
        CHECK(text);
        memset(text, '#', big);
        memcpy(text, "zonai-icons\t1\n", 14);
        memcpy(text + big - 7, "\nend\t0\n", 7);
        put_bytes("icons.tsv", text, big);
        free(text);
        expect_refused("too big");
        /* a bad catalog: refused (a good bundle never seen: a kept one is reused without the catalog) */
        put_text("zonai-icons\t1\nicon\tZn_Item_F\tZn_Icon_050\nend\t1\n");
        snprintf(p, sizeof p, "%s/icons.txt", res);
        snprintf(t, sizeof t, "%s/icons.good", res);
        CHECK(rename(p, t) == 0);
        put_bytes("icons.txt", "Zn_Item_A\nZn bad\n", 17);
        expect_refused("a bad catalog");
        CHECK(strstr(last, "icons.txt line 2"));
        put_bytes("icons.txt", "Zn_Item_A\nZn_Icon_001", 21);
        expect_refused("a catalog without its last LF");
        CHECK(unlink(p) == 0);
        expect_refused("no catalog");
        CHECK(rename(t, p) == 0);
        /* the resources folder a link */
        snprintf(t, sizeof t, "%s/real", root);
        CHECK(rename(res, t) == 0);
        CHECK(symlink("real", res) == 0);
        expect_refused("a linked folder");
        CHECK(strstr(last, "resources folder missing or a link"));
        CHECK(unlink(res) == 0 && rename(t, res) == 0);
    }

    /* a rebuilt library (a second image) carries the state on; the loader chains only the active image's prefix */
    char second[400];
    snprintf(second, sizeof second, "%s/naticon2.dylib", root);
    CHECK(copyfile(argv[1], second, NULL, COPYFILE_DATA) == 0);
    state(s, sizeof s);
    CHECK(install(second));
    state(s2, sizeof s2);
    CHECK(!strcmp(s, s2));
    CHECK(shows("Zn_Item_A", "Zn_Icon_011"));

    /* one hop only, even with both images' prefixes in one chain (a bundle that maps A to B and B on) */
    put_text("zonai-icons\t1\nicon\tZn_Item_A\tZn_Item_B\nicon\tZn_Item_B\tZn_Icon_003\nend\t2\n");
    run("naticon reload");
    tick(0);
    {
        const char *got = icon_load_chain(&icon, "Zn_Item_A", cell_ret(), 0, NULL);
        CHECK(!strcmp(got, "Zn_Item_B.bntx"));
        got = icon_load_chain(&icon, "Zn_Item_B", cell_ret(), 0, NULL);
        CHECK(!strcmp(got, "Zn_Icon_003.bntx"));
    }

    /* concurrency: readers on 4 threads, the game's frames and pages, the command thread switching (v2 then v1
       published first: rollback toggles between the two) */
    put("v2.tsv");
    run("naticon reload");
    tick(0);
    put("v1.tsv");
    run("naticon reload");
    tick(0);
    CHECK(shows("Zn_Item_A", "Zn_Icon_001"));
    pthread_t r[4], g;
    for (int i = 0; i < 4; i++) {
        CHECK(pthread_create(&r[i], NULL, reader, (void *)(uintptr_t)(i + 1)) == 0);
    }
    CHECK(pthread_create(&g, NULL, game, (void *)(uintptr_t)99) == 0);
    const unsigned long long kept_before = field("kept");
    unsigned seed = 7;
    for (int i = 0; i < 400; i++) {
        switch (rand_r(&seed) % 4) {
            case 0:
                put("v1.tsv");
                run("naticon reload");
                break;
            case 1:
                put("v2.tsv");
                run("naticon reload");
                break;
            case 2:
                run("naticon rollback");
                break;
            default:
                put("bad/traversal.tsv");
                run("naticon reload");
                CHECK(refused());
                break;
        }
        usleep(200);
    }
    stop = 1;
    for (int i = 0; i < 4; i++) {
        pthread_join(r[i], NULL);
    }
    pthread_join(g, NULL);
    CHECK(mixed == 0 && menus > 50 && reads > 1000);
    CHECK(field("kept") == kept_before); /* v1 and v2 again: their kept generations */

    /* the generation limit: refused past it, current kept; rollback and a kept bundle still work */
    for (int i = 0; i < 80; i++) {
        char text[128];
        snprintf(text, sizeof text, "zonai-icons\t1\nicon\tZn_Item_E\tZn_Icon_%03d\nend\t1\n", i);
        put_text(text);
        run("naticon reload");
        tick(0);
    }
    CHECK(field("kept") == 64);
    CHECK(refused() && strstr(last, "restart is needed"));
    const unsigned long long cur = field("current");
    CHECK(shows("Zn_Item_E", "Zn_Icon_060"));
    run("naticon rollback");
    tick(0);
    CHECK(field("current") != cur);
    CHECK(shows("Zn_Item_E", "Zn_Icon_059"));
    put("v2.tsv");
    run("naticon reload");
    tick(0);
    CHECK(shows("Zn_Item_A", "Zn_Icon_011") && field("kept") == 64);

    /* pinned: v1's cell, read long ago, still there and unchanged */
    CHECK(!strcmp(v1_cell, "Zn_Icon_001"));

    /* a main whose cell call is not the expected bl (a nop, a b without link, a bl elsewhere): the prefix left out,
       the game's icons, bundles still checked */
    for (int kind = 0; kind < 4; kind++) {
        if (kind == 1) {
            continue;
        }
        set_call(kind);
        char other[400];
        snprintf(other, sizeof other, "%s/naticon_bad%d.dylib", root, kind);
        CHECK(copyfile(argv[1], other, NULL, COPYFILE_DATA) == 0);
        CHECK(!install(other));
        CHECK(field("native") == 0);
        CHECK(shows("Zn_Item_A", "Zn_Item_A"));
    }
    put("bad/self.tsv");
    expect_refused("self, no prefix");

    printf("naticon_test: ok (%llu reads, %llu pages, %llu publishes, %llu held, %llu refusals)\n",
           (unsigned long long)reads, (unsigned long long)menus, field("publishes"), field("held"), field("refusals"));
    char rm[400];
    snprintf(rm, sizeof rm, "rm -rf '%s'", root);
    (void)system(rm);
    return 0;
}
