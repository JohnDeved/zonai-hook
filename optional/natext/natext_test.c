/* natext through the entry the loader uses: the built library dlopen'd, zn_abi checked, its ZN_MOD installed against a
   host table, then only its registrations driven (commands, the frame, the msg_get prefix, the natext surface).
   Offline: temporary folders, fixtures, no game. Run under the thread and the address sanitizer (make test).

   usage: natext_test <natext.dylib> <fixtures dir> <the game's message catalog (data/game/messages.txt)> */
#include "natext.h"

#include <zonai/zonai.h>

#include <dlfcn.h>
#include <errno.h>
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

const ZNHost *zn_host; /* the header's helpers' (unused here) */

#define CHECK(x)                                                                    \
    do {                                                                            \
        if (!(x)) {                                                                 \
            fprintf(stderr, "%s:%d: CHECK(%s) failed; last log: %s\n", __FILE__, __LINE__, #x, last); \
            exit(1);                                                                \
        }                                                                           \
    } while (0)

/* ---- the host ---- */

static char last[512];
static pthread_mutex_t log_lock = PTHREAD_MUTEX_INITIALIZER;
static _Atomic int refused_lines, verbose;
static void (*command)(const char *);
static void (*frame)(void);
static void (*prefix_fn)(ZNContext *);
static int (*request_fn)(const char *, char *, size_t);
static const NatextSurface *surface;
static NatextSurface surface_copy;
static uint32_t switch_on = 1;
static void *kept_mem;
static size_t kept_size;
static char root[256], res[300];
static const char *fixtures, *catalog;

__attribute__((format(printf, 1, 2))) static void host_log(const char *fmt, ...) {
    va_list a;
    va_start(a, fmt);
    pthread_mutex_lock(&log_lock);
    vsnprintf(last, sizeof last, fmt, a);
    if (strstr(last, "refused")) {
        refused_lines++;
    }
    if (verbose) {
        fprintf(stderr, "  log: %s\n", last);
    }
    pthread_mutex_unlock(&log_lock);
    va_end(a);
}

/* as the loader's (src/loader/patches.m): the kernel's copy, so a read may run past an object within mapped pages */
static int host_read(uint64_t address, void *out, size_t n) {
    mach_vm_size_t got = 0;
    return address && !mach_vm_read_overwrite(mach_task_self(), address, n, (mach_vm_address_t)(uintptr_t)out, &got)
        && got == n;
}

static int host_write(uint64_t address, const void *bytes, size_t n) {
    if (!address) {
        return 0;
    }
    memcpy((void *)(uintptr_t)address, bytes, n);
    return 1;
}

static void host_on_command(void (*fn)(const char *)) { command = fn; }
static void host_on_frame(void (*fn)(void)) { frame = fn; }
static void host_on_request(const char *word, int (*fn)(const char *, char *, size_t)) {
    CHECK(!strcmp(word, "natext"));
    request_fn = fn;
}
static uint64_t host_sym(const char *name) { return !strcmp(name, "msg_get") ? 0x20000 : 0; }
static int host_prefix(uint64_t func, void (*fn)(ZNContext *)) {
    CHECK(func == 0x20000);
    prefix_fn = fn;
    return 1;
}
static uint32_t *host_sw(const char *key) {
    CHECK(!strcmp(key, "natext"));
    return &switch_on;
}
/* as the loader: a surface's table stable for good, its entries swapped in place at the provider's reload */
static int host_provide(const char *name, int version, const void *table, size_t size) {
    CHECK(!strcmp(name, "natext") && version == NATEXT_SURFACE_VERSION && size == sizeof surface_copy);
    memcpy(&surface_copy, table, size);
    surface = &surface_copy;
    return 1;
}
static void *host_keep_fresh(const char *key, size_t size, int *fresh) {
    CHECK(!strcmp(key, "natext.store.1"));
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
}

/* the library at path loaded and installed as the loader does */
static void install(const char *path) {
    void *lib = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    CHECK(lib);
    const int *abi = dlsym(lib, "zn_abi");
    const ZNMod *(*module)(int *) = (const ZNMod *(*)(int *))dlsym(lib, "zn_module");
    CHECK(abi && *abi == ZN_ABI && module);
    int n = 0;
    const ZNMod *m = module(&n);
    CHECK(n == 1 && !strcmp(m->key, "natext"));
    CHECK(m->install(&host) == 1);
    CHECK(prefix_fn && frame && command && surface && request_fn);
}

/* ---- the game's side ---- */

typedef struct {
    uint64_t text;
    uint32_t len, pad;
    int64_t attr;
} MsgText;

/* msg_get as a menu calls it: the bundle's text as UTF-8 into out (1), or 0 when the game's own would be used */
static int msg(const char *file, const char *label, int n, char *out, size_t size, const uint16_t **units) {
    MsgText o = {0, 0, 0xabcd, -1};
    const char *f = file, *l = label;
    ZNContext c;
    memset(&c, 0, sizeof c);
    c.x[0] = (uint64_t)(uintptr_t)&o;
    c.x[1] = (uint64_t)(uintptr_t)&f;
    c.x[2] = (uint64_t)(uintptr_t)&l;
    c.x[3] = (uint64_t)n;
    prefix_fn(&c);
    if (c.skip != ZN_RETURN) {
        CHECK(c.skip == ZN_RUN && o.text == 0);
        return 0;
    }
    CHECK(c.x[0] == 1 && o.text && o.pad == 0xabcd && o.attr == -1);
    const uint16_t *s = (const uint16_t *)(uintptr_t)o.text;
    CHECK(s[o.len] == 0);
    if (units) {
        *units = s;
    }
    size_t used = 0;
    for (uint32_t i = 0; i < o.len; i++) {
        uint32_t cp = s[i];
        if (cp >= 0xd800 && cp < 0xdc00) {
            cp = 0x10000 + ((cp - 0xd800) << 10) + (s[++i] - 0xdc00U);
        }
        char b[4];
        size_t k = cp < 0x80 ? 1 : cp < 0x800 ? 2 : cp < 0x10000 ? 3 : 4;
        if (k == 1) {
            b[0] = (char)cp;
        } else if (k == 2) {
            b[0] = (char)(0xc0 | cp >> 6), b[1] = (char)(0x80 | (cp & 0x3f));
        } else if (k == 3) {
            b[0] = (char)(0xe0 | cp >> 12), b[1] = (char)(0x80 | ((cp >> 6) & 0x3f)), b[2] = (char)(0x80 | (cp & 0x3f));
        } else {
            b[0] = (char)(0xf0 | cp >> 18), b[1] = (char)(0x80 | ((cp >> 12) & 0x3f));
            b[2] = (char)(0x80 | ((cp >> 6) & 0x3f)), b[3] = (char)(0x80 | (cp & 0x3f));
        }
        CHECK(used + k < size);
        memcpy(out + used, b, k);
        used += k;
    }
    out[used] = 0;
    return 1;
}

static const char CONFIRM[] = "LayoutMsg/CtrlGuide_00", BUTTERFLY[] = "ActorMsg/PouchContent";

static int shows(const char *file, const char *label, const char *want) {
    char got[4200];
    const int ok = msg(file, label, 1, got, sizeof got, NULL);
    if (!want) {
        return !ok;
    }
    if (!ok || strcmp(got, want)) {
        fprintf(stderr, "  %s %s: %s, want %s\n", file, label, ok ? got : "(the game's)", want);
        return 0;
    }
    return 1;
}

/* ---- files ---- */

static void copy(const char *from, const char *to) {
    FILE *a = fopen(from, "rb"), *b = fopen(to, "wb");
    CHECK(a && b);
    char buf[65536];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, a)) > 0) {
        CHECK(fwrite(buf, 1, n, b) == n);
    }
    fclose(a);
    CHECK(!fclose(b));
}

/* a fixture published as producers must: written beside, renamed in */
static void publish_file(const char *fixture) {
    char from[512], tmp[512], to[512];
    snprintf(from, sizeof from, "%s/%s", fixtures, fixture);
    snprintf(tmp, sizeof tmp, "%s/bundle.new", res);
    snprintf(to, sizeof to, "%s/bundle.tsv", res);
    copy(from, tmp);
    CHECK(!rename(tmp, to));
}

static void publish_text(const char *text) {
    char tmp[512], to[512];
    snprintf(tmp, sizeof tmp, "%s/bundle.new", res);
    snprintf(to, sizeof to, "%s/bundle.tsv", res);
    FILE *f = fopen(tmp, "wb");
    CHECK(f && fputs(text, f) >= 0 && !fclose(f));
    CHECK(!rename(tmp, to));
}

static void status(char *out, size_t n) {
    CHECK(request_fn("natext status", out, n));
}

static unsigned long long field(const char *name) {
    char s[512], key[64];
    status(s, sizeof s);
    snprintf(key, sizeof key, " %s ", name);
    const char *p = strstr(s, key);
    if (!p && !strncmp(s, name, strlen(name))) {
        p = s - 1;
    }
    CHECK(p);
    return strtoull(p + strlen(key), NULL, 10);
}

/* a bundle that must be refused: nothing readers see or the frame publishes changes */
static void refused(const char *what) {
    char before[512], after[512];
    status(before, sizeof before);
    const int r = refused_lines;
    command("natext reload");
    frame();
    status(after, sizeof after);
    if (refused_lines != r + 1) {
        fprintf(stderr, "%s: not refused (%s)\n", what, last);
        exit(1);
    }
    /* status equal but for refusals' count */
    *strstr(before, " refusals ") = 0;
    *strstr(after, " refusals ") = 0;
    CHECK(!strcmp(before, after));
    CHECK(shows(CONFIRM, "0000", "Confirm v2"));
    printf("  refused %-13s %s\n", what, strstr(last, ": ") ? strstr(last, "kept: ") + 6 : last);
}

/* ---- concurrency ---- */

static _Atomic int stop;
static _Atomic unsigned long long reads, answered;

/* any thread's lookups: a text is whole and one of the versions' */
static void *reader(void *arg) {
    (void)arg;
    char got[256];
    while (!stop) {
        if (msg(CONFIRM, "0000", 1, got, sizeof got, NULL)) {
            CHECK(!strcmp(got, "Confirm v1") || !strcmp(got, "Confirm v2"));
            answered++;
        }
        if (msg(BUTTERFLY, "Animal_Insect_AA_Name", 1, got, sizeof got, NULL)) {
            CHECK(!strcmp(got, "Hot Butterfly v1") || !strcmp(got, "Hot Butterfly v2"));
        }
        const char *m = surface->text("campfire", "label");
        CHECK(!m || !strcmp(m, "Rest Here v1") || !strcmp(m, "Rest Here v2"));
        reads++;
    }
    return NULL;
}

/* the game's main thread: frames, and between them a menu opened (its messages looked up): one menu's texts are all
   one generation's, because a generation changes only at a frame */
static _Atomic unsigned long long menus, mixed_frames;
static void *game(void *arg) {
    (void)arg;
    char a[256], b[256];
    while (!stop) {
        frame();
        const int x = msg(CONFIRM, "0000", 1, a, sizeof a, NULL);
        const int y = msg(BUTTERFLY, "Animal_Insect_AA_Name", 1, b, sizeof b, NULL);
        CHECK(x == y);
        if (x) {
            CHECK(a[strlen(a) - 1] == b[strlen(b) - 1]); /* "... v1" with "... v1" */
        }
        menus++;
    }
    return NULL;
}

int main(int argc, char **argv) {
    CHECK(argc == 4);
    fixtures = argv[2];
    catalog = argv[3];
    verbose = getenv("NATEXT_VERBOSE") != NULL;
    CHECK(getcwd(root, 128));
    strlcat(root, "/build/run.XXXXXX", sizeof root);
    CHECK(mkdtemp(root));
    snprintf(res, sizeof res, "%s/resources", root);
    host_init();
    install(argv[1]);
    char s[512];
    status(s, sizeof s);
    printf("installed: %s\n", s);

    /* nothing published: every message the game's */
    CHECK(shows(CONFIRM, "0000", NULL));
    CHECK(surface->text("campfire", "label") == NULL);

    /* no folder: refused, nothing staged */
    command("natext reload");
    CHECK(refused_lines == 1 && field("staged") == 0);
    CHECK(!mkdir(res, 0700));
    publish_file("v1.tsv");
    command("natext reload");
    CHECK(refused_lines == 2 && strstr(last, "messages.txt"));
    char cat[512];
    snprintf(cat, sizeof cat, "%s/messages.txt", res);
    copy(catalog, cat);

    /* v1: staged by the command, shown only after a frame, and only with a language chosen */
    command("natext reload");
    CHECK(field("staged") == 1 && field("current") == 0);
    CHECK(shows(CONFIRM, "0000", NULL));
    frame();
    CHECK(field("current") == 1);
    CHECK(shows(CONFIRM, "0000", NULL)); /* no language yet */
    command("natext language USen");
    CHECK(shows(CONFIRM, "0000", NULL)); /* a language too changes at a frame */
    frame();
    CHECK(shows(CONFIRM, "0000", "Confirm v1"));
    CHECK(shows(BUTTERFLY, "Animal_Insect_AA_Name", "Hot Butterfly v1"));
    CHECK(shows(CONFIRM, "0001", NULL));                              /* not in the bundle: the game's */
    CHECK(!msg(CONFIRM, "0000", 2, s, sizeof s, NULL));               /* a list: the game's */
    CHECK(!strcmp(surface->text("campfire", "label"), "Rest Here v1")); /* a mod string */
    CHECK(surface->text("campfire", "other") == NULL && surface->generation() == 1);
    const uint16_t *v1_units = NULL;
    CHECK(msg(CONFIRM, "0000", 1, s, sizeof s, &v1_units));
    const char *v1_mod = surface->text("campfire", "label");
    printf("v1 published at a frame: \"%s\"\n", s);

    /* v2: the menu opened before the frame still shows v1, the next one v2 */
    publish_file("v2.tsv");
    command("natext reload");
    CHECK(shows(CONFIRM, "0000", "Confirm v1"));
    frame();
    CHECK(shows(CONFIRM, "0000", "Confirm v2"));
    CHECK(shows("StaticMsg/AttachedEquipmentNamingRule", "AddAttachment", "Two lines\nwith 🦋 v2"));
    /* a pointer the game took from v1 is still v1's text, unchanged */
    CHECK(v1_units[0] == 'C' && v1_units[8] == 'v' && v1_units[9] == '1' && v1_units[10] == 0);
    CHECK(!strcmp(v1_mod, "Rest Here v1"));
    printf("v2 published; v1's pointers still valid and unchanged\n");

    /* the panel switch off: the game's text */
    switch_on = 0;
    CHECK(shows(CONFIRM, "0000", NULL) && surface->text("campfire", "label") == NULL);
    switch_on = 1;

    /* every bad bundle refused whole; current, previous, staged untouched */
    static const char *const bad[] = {"header",    "no_end",   "count",       "no_newline",   "after_end",  "crlf",
                                      "utf8",      "overlong", "surrogate",   "tag",          "escape",     "traversal",
                                      "absolute",  "dialog",   "layout",      "flow",         "unknown",    "kind",
                                      "class",     "label",    "duplicate",   "no_language",  "bad_language",
                                      "empty_text", "fields",  "nul",         "too_long"};
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        char name[64];
        snprintf(name, sizeof name, "bad/%s.tsv", bad[i]);
        publish_file(name);
        refused(bad[i]);
    }
    /* the file itself: a link, a fifo, a linked folder, too big, no catalog */
    char to[512], other[512];
    snprintf(to, sizeof to, "%s/bundle.tsv", res);
    snprintf(other, sizeof other, "%s/v1-copy.tsv", root);
    snprintf(s, sizeof s, "%s/v1.tsv", fixtures);
    copy(s, other);
    unlink(to);
    CHECK(!symlink(other, to));
    refused("symlink");
    unlink(to);
    CHECK(!mkfifo(to, 0600));
    refused("fifo");
    unlink(to);
    CHECK(!mkdir(to, 0700));
    refused("directory");
    rmdir(to);
    {
        FILE *f = fopen(to, "wb");
        CHECK(f && !ftruncate(fileno(f), (2 << 20)) && !fclose(f));
        refused("oversize");
    }
    publish_file("v1.tsv");
    char moved[512];
    snprintf(moved, sizeof moved, "%s/resources.real", root);
    CHECK(!rename(res, moved) && !symlink(moved, res));
    refused("linked-folder");
    CHECK(!unlink(res) && !rename(moved, res));
    publish_text("zonai-resources\t1\nlanguage\tUSen\nmsg\tLayoutMsg/CtrlGuide_00\t0000\tNew\nend\t1\n");
    CHECK(!rename(cat, moved));
    refused("no-catalog");
    publish_file("v1.tsv");
    CHECK(!rename(moved, cat));

    /* the same bytes as a kept generation: that one again, no new slot; the current one's: nothing */
    const unsigned long long kept = field("kept");
    command("natext reload"); /* v1's bytes */
    CHECK(field("staged") == 1 && field("kept") == kept);
    frame();
    CHECK(shows(CONFIRM, "0000", "Confirm v1") && field("previous") == 2);
    command("natext reload");
    CHECK(strstr(last, "unchanged"));

    /* rollback goes back and forth */
    command("natext rollback");
    frame();
    CHECK(shows(CONFIRM, "0000", "Confirm v2"));
    command("natext rollback");
    frame();
    CHECK(shows(CONFIRM, "0000", "Confirm v1"));
    printf("rollback: v2, then v1 again; kept %llu\n", field("kept"));

    /* a staged generation replaced before any frame: freed (never seen), the newer one published */
    publish_text("zonai-resources\t1\nlanguage\tUSen\nmsg\tLayoutMsg/CtrlGuide_00\t0000\tConfirm A\nend\t1\n");
    command("natext reload");
    const unsigned long long staged_a = field("staged");
    publish_text("zonai-resources\t1\nlanguage\tUSen\nmsg\tLayoutMsg/CtrlGuide_00\t0000\tConfirm B\nend\t1\n");
    command("natext reload");
    CHECK(field("staged") == staged_a + 1 && field("kept") == kept);
    frame();
    CHECK(shows(CONFIRM, "0000", "Confirm B") && field("kept") == kept + 1);
    command("natext rollback");
    frame();
    CHECK(shows(CONFIRM, "0000", "Confirm v1"));

    /* a published generation staged again (rollback) and replaced before any frame: kept, never freed (a menu may
       still hold its text) */
    const uint16_t *b_units = NULL;
    command("natext rollback"); /* B staged again */
    frame();
    CHECK(msg(CONFIRM, "0000", 1, s, sizeof s, &b_units) && !strcmp(s, "Confirm B"));
    command("natext rollback"); /* v1 staged again */
    publish_text("zonai-resources\t1\nlanguage\tUSen\nmsg\tLayoutMsg/CtrlGuide_00\t0000\tConfirm B\nend\t1\n");
    command("natext reload"); /* B's bytes: B staged again, replacing v1 before a frame */
    publish_file("v1.tsv");
    command("natext reload"); /* v1's bytes: v1 staged again, replacing B before a frame */
    frame();
    CHECK(shows(CONFIRM, "0000", "Confirm v1") && field("kept") == kept + 1);
    CHECK(b_units[8] == 'B' && b_units[9] == 0 && !strcmp(v1_mod, "Rest Here v1"));
    publish_text("zonai-resources\t1\nlanguage\tUSen\nmsg\tLayoutMsg/CtrlGuide_00\t0000\tConfirm B\nend\t1\n");
    command("natext reload");
    frame();
    CHECK(shows(CONFIRM, "0000", "Confirm B"));
    /* the current bundle reloaded over a pending rollback: the file wins */
    command("natext rollback");
    command("natext reload");
    frame();
    CHECK(shows(CONFIRM, "0000", "Confirm B"));
    publish_file("v1.tsv");
    command("natext reload");
    frame();
    printf("published generations staged again and replaced before a frame: kept, their text unchanged\n");

    /* languages: JPja, then off (the game's) */
    publish_file("v2.tsv");
    command("natext reload");
    command("natext language JPja");
    frame();
    CHECK(shows(CONFIRM, "0000", "決定 v2") && shows(BUTTERFLY, "Animal_Insect_AA_Name", NULL));
    command("natext language off");
    frame();
    CHECK(shows(CONFIRM, "0000", NULL));
    command("natext language XXyy");
    command("natext language USen");
    frame();
    CHECK(shows(CONFIRM, "0000", "Confirm v2"));

    /* the library rebuilt and installed again (another image; the old one stays mapped, as the loader leaves it):
       the kept state carries on, and the old image's prefix still answers from it */
    void (*old_prefix)(ZNContext *) = prefix_fn;
    char second[512];
    snprintf(second, sizeof second, "%s/natext-rebuilt.dylib", root);
    copy(argv[1], second);
    install(second);
    CHECK(prefix_fn != old_prefix);
    CHECK(shows(CONFIRM, "0000", "Confirm v2") && field("current") == 2);
    void (*new_prefix)(ZNContext *) = prefix_fn;
    prefix_fn = old_prefix;
    CHECK(shows(CONFIRM, "0000", "Confirm v2"));
    prefix_fn = new_prefix;
    printf("reinstalled from a second image: generation %llu kept\n", field("current"));

    /* concurrent readers: 4 lookup threads, the game's thread (frames and menus), the command thread switching between
       v1 and v2, rolling back and changing language */
    pthread_t r[4], g;
    for (int i = 0; i < 4; i++) {
        pthread_create(&r[i], NULL, reader, NULL);
    }
    pthread_create(&g, NULL, game, NULL);
    const unsigned long long kept_before = field("kept");
    for (int i = 0; i < 400; i++) {
        publish_file(i % 2 ? "v1.tsv" : "v2.tsv");
        command("natext reload");
        if (i % 7 == 0) {
            command("natext rollback");
        }
        if (i % 11 == 0) {
            command(i % 22 ? "natext language USen" : "natext language EUen");
        }
        if (i % 13 == 0) {
            publish_file("bad/dialog.tsv");
            command("natext reload");
        }
        usleep(200);
    }
    command("natext language USen");
    usleep(20000);
    stop = 1;
    for (int i = 0; i < 4; i++) {
        pthread_join(r[i], NULL);
    }
    pthread_join(g, NULL);
    CHECK(field("kept") == kept_before); /* v1, v2 only ever staged again */
    CHECK(answered > 0 && menus > 0);
    printf("concurrent: %llu reads (%llu answered), %llu menus over frames, every text whole and one generation's\n",
           (unsigned long long)reads, (unsigned long long)answered, (unsigned long long)menus);
    (void)mixed_frames;

    /* the budget: new generations till it is full, then refused (current kept); rollback still works */
    int made = 0;
    for (int i = 0; i < 100; i++) {
        char text[256];
        snprintf(text, sizeof text,
                 "zonai-resources\t1\nlanguage\tUSen\nmsg\tLayoutMsg/CtrlGuide_00\t0000\tConfirm n%d\nend\t1\n", i);
        publish_text(text);
        const int r0 = refused_lines;
        command("natext reload");
        frame();
        if (refused_lines != r0) {
            CHECK(strstr(last, "restart is needed"));
            break;
        }
        made++;
    }
    CHECK(field("kept") == 64);
    char want[64];
    snprintf(want, sizeof want, "Confirm n%d", made - 1);
    CHECK(shows(CONFIRM, "0000", want));
    command("natext rollback");
    frame();
    snprintf(want, sizeof want, "Confirm n%d", made - 2);
    CHECK(shows(CONFIRM, "0000", want));
    publish_file("v2.tsv"); /* kept already: allowed when full */
    command("natext reload");
    frame();
    CHECK(shows(CONFIRM, "0000", "Confirm v2"));
    printf("budget: %d more generations, then refused (\"%s\"); rollback and kept bundles still work\n", made,
           "a restart is needed for more");

    status(s, sizeof s);
    printf("final: %s\nall natext checks passed\n", s);
    return 0;
}
