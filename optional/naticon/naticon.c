/* naticon: the pause menu's item icons remapped from a reloadable bundle, to another of the game's own icons, loaded
   and released by the game itself the next time an item page sets its cells up.

   The resource and its lifetime (main 1.4.3, read statically; see README.md):
     pause_item_cell_setup (main+0x20932dc) at +0xb88: bl pause_item_icon_load(icon, x1 = &{char *name, int size}, 0,
     flag). pause_item_icon_load formats "UI/Tex/Icon/%s.bntx" from *x1 into the icon object's own buffer (+0xd8) at
     once, then pause_item_overlay_icon releases the icon's previous texture (res_unload, its reference dropped) and
     requests the new one through the icon's own binder (res_load, res_get; pause_item_overlay_frame loads one the game
     had not loaded in full and binds it). So the texture's load, binding and release are the game's, refcounted, per
     cell; this library only hands the game another of its own icon names at that call.

   Generations. A bundle (<zonai>/resources/icons.tsv, replaced by rename) is checked whole on the command thread
   against the game's icon catalog (<zonai>/resources/icons.txt) and built into one immutable block (a Gen). A frame
   boundary (on_frame) publishes it with one atomic store, but only at a resource boundary: while an item page is
   drawing (pause_item_overlay_frame ran since the last frame) the staged one is held, so an open page never mixes two
   generations; it takes effect when the next page sets its cells up. A reader (the prefix) does one acquire load and a
   binary search. No lock, no allocation, no logging.

   Pinning. A reader that loaded a generation may still be inside the call when a newer one is published; the cell it
   gave the game must stay valid, so a published generation is never freed while the process lives (bounded: 64
   generations, 4 MiB; past that a restart is needed for new ones, rollback and kept bundles still work). A staged one
   replaced before any frame published it was never seen and is freed.

   Fail closed. Anything wrong with the bundle or the catalog refuses the whole bundle (current, previous and staged
   unchanged). A call site that is not the expected bl leaves the prefix out: the game's icons everywhere.

   Isolated (refused, restart lane): new texture bytes (bntx/png), layouts, models and every other asset class. */
#include "naticon.h"

#include <zonai/zonai.h>

#include <CommonCrypto/CommonDigest.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

enum {
    STORE_VERSION = 1,
    GENS_MOST = 64,         /* published generations in one process */
    BYTES_MOST = 4 << 20,   /* their bytes */
    BUNDLE_MOST = 256 << 10, /* a bundle's bytes */
    CATALOG_MOST = 2 << 20, /* the icon catalog's bytes */
    ENTRIES_MOST = 4096,    /* a bundle's entries */
    NAME_MOST = 64,         /* an icon's name: [A-Za-z0-9_]{1,64} */
    WHY = 200,
    /* pause_item_cell_setup's bl to pause_item_icon_load (main+0x2093e64 - main+0x20932dc) */
    CELL_CALL = 0xb88,
};

/* line kinds naming asset classes this provider does not reload: they need the RomFS lane and the restart */
static const char *const ISOLATED[] = {"texture", "bntx", "png", "layout", "bflyt", "model", "bfres",
                                       "sound", "byml", "flow", "romfs", "msg"};

/* what the game reads at x1: {char *name, int size} (only the pointer is read: ldr x2, [x1]) */
typedef struct {
    const char *name;
    uint32_t size, pad;
} Cell;

typedef struct {
    uint32_t from, to; /* pool offsets: NUL-terminated names */
    Cell cell;         /* to, as the game's string object: x1 for a remapped icon */
} Entry;

typedef struct Gen {
    uint64_t id;
    uint8_t digest[CC_SHA256_DIGEST_LENGTH];
    uint32_t n;
    size_t bytes;
    _Atomic int published;
    const Entry *entries; /* sorted by from */
    const char *pool;
} Gen;

typedef struct {
    uint32_t version, bytes;
    _Atomic(const Gen *) current;  /* readers: any thread. Written at a frame only */
    _Atomic(const Gen *) previous; /* rollback's target. Written at a frame only */
    _Atomic(Gen *) staged;         /* the command thread puts, a frame takes */
    const Gen *kept[GENS_MOST];    /* every published generation: never freed. Appended at a frame */
    _Atomic uint32_t kept_n;
    _Atomic size_t kept_bytes;
    uint64_t next_id;            /* command thread */
    _Atomic uint64_t staged_id;  /* for status */
    _Atomic int page_drawn;      /* an item page drew since the last frame (pause_item_overlay_frame) */
    _Atomic uint64_t lookups, hits, publishes, held, refusals;
} Store;

static Store *store;
static uint32_t *on;          /* the panel's switch */
static int native;            /* the prefix is in */
static uint64_t cell_return;  /* main+: where the cell setup's call returns (this image's) */

/* ---- readers ---- */

static const Entry *find(const Gen *g, const char *name) {
    size_t lo = 0, hi = g->n;
    while (lo < hi) {
        const size_t mid = lo + (hi - lo) / 2;
        const int c = strcmp(g->pool + g->entries[mid].from, name);
        if (!c) {
            return &g->entries[mid];
        }
        if (c < 0) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return NULL;
}

/* a C string of the game's at addr into out (fault-safe, in page pieces): 1 when it ends within n - 1 bytes */
static int game_cstr(uint64_t addr, char *out, size_t n) {
    enum { PAGE = 16384 };
    for (size_t i = 0; addr && i < n;) {
        const size_t to_page = PAGE - ((addr + i) & (PAGE - 1));
        const size_t k = to_page < n - i ? to_page : n - i;
        if (!zn_host->read(addr + i, out + i, k)) {
            return 0;
        }
        if (memchr(out + i, 0, k)) {
            return 1;
        }
        i += k;
    }
    return 0;
}

/* x1 already one of the kept generations' cells (an earlier prefix in the chain remapped it): one hop only */
static int ours(uint64_t x1) {
    const uint32_t n = atomic_load_explicit(&store->kept_n, memory_order_acquire);
    for (uint32_t i = 0; i < n; i++) {
        const Gen *g = store->kept[i];
        const uint64_t lo = (uint64_t)(uintptr_t)g->entries, hi = lo + (uint64_t)g->n * sizeof(Entry);
        if (x1 >= lo && x1 < hi) {
            return 1;
        }
    }
    return 0;
}

/* pause_item_icon_load(icon, &{char *name, int size}, 0, flag), the cell setup's call only: x1 the bundle's cell
   for a remapped name, else the game's own. The game copies the name at once into the icon's buffer. */
static void at_icon_load(ZNContext *c) {
    if (!store || (on && !*on) || c->x[30] != cell_return || ours(c->x[1])) {
        return;
    }
    const Gen *g = atomic_load_explicit(&store->current, memory_order_acquire);
    if (!g || !g->n) {
        return;
    }
    atomic_fetch_add_explicit(&store->lookups, 1, memory_order_relaxed);
    uint64_t np = 0;
    char name[NAME_MOST + 2];
    if (!zn_host->read(c->x[1], &np, sizeof np) || !game_cstr(np, name, sizeof name)) {
        return;
    }
    const Entry *e = find(g, name);
    if (e) {
        c->x[1] = (uint64_t)(uintptr_t)&e->cell;
        atomic_fetch_add_explicit(&store->hits, 1, memory_order_relaxed);
    }
}

/* an item cell's frame (only while the pause menu's item pages show): a page is open, hold publication */
static void at_cell_frame(ZNContext *c) {
    (void)c;
    if (store) {
        atomic_store_explicit(&store->page_drawn, 1, memory_order_release);
    }
}

static uint64_t generation(void) {
    const Gen *g = store ? atomic_load_explicit(&store->current, memory_order_acquire) : NULL;
    return g ? g->id : 0;
}

/* the icon a name is shown with now (the bundle's, or name itself): for other libraries; valid for the process */
static const char *icon_of(const char *name) {
    const Gen *g = store && name && (!on || *on) ? atomic_load_explicit(&store->current, memory_order_acquire) : NULL;
    const Entry *e = g ? find(g, name) : NULL;
    return e ? e->cell.name : name;
}

static const NaticonSurface surface = {icon_of, generation};

/* ---- the frame: the one place readers' state changes ---- */

static void frame(void) {
    const int page = atomic_exchange_explicit(&store->page_drawn, 0, memory_order_acq_rel);
    if (!atomic_load_explicit(&store->staged, memory_order_acquire)) {
        return;
    }
    if (page) {
        atomic_fetch_add_explicit(&store->held, 1, memory_order_relaxed);
        return; /* an item page is open: published once none is */
    }
    Gen *g = atomic_exchange_explicit(&store->staged, NULL, memory_order_acq_rel);
    if (!g) {
        return;
    }
    if (!atomic_load_explicit(&g->published, memory_order_acquire)) {
        const uint32_t n = atomic_load_explicit(&store->kept_n, memory_order_relaxed);
        store->kept[n] = g; /* the command thread kept a slot free before staging */
        atomic_fetch_add_explicit(&store->kept_bytes, g->bytes, memory_order_relaxed);
        atomic_store_explicit(&store->kept_n, n + 1, memory_order_release);
        atomic_store_explicit(&g->published, 1, memory_order_release);
    }
    const Gen *old = atomic_exchange_explicit(&store->current, g, memory_order_acq_rel);
    if (old && old != g) {
        atomic_store_explicit(&store->previous, old, memory_order_release);
    }
    atomic_fetch_add_explicit(&store->publishes, 1, memory_order_relaxed);
    atomic_store_explicit(&store->staged_id, 0, memory_order_relaxed);
}

/* g staged for the next boundary; one staged before it that no frame published is freed (no reader saw it) */
static void stage(Gen *g) {
    atomic_store_explicit(&store->staged_id, g->id, memory_order_relaxed);
    Gen *old = atomic_exchange_explicit(&store->staged, g, memory_order_acq_rel);
    if (old && old != g && !atomic_load_explicit(&old->published, memory_order_acquire)) {
        free(old);
    }
}

/* ---- the bundle ---- */

typedef struct {
    char why[WHY];
    int line;
} Check;

__attribute__((format(printf, 2, 3))) static int refuse(Check *k, const char *fmt, ...) {
    va_list a;
    va_start(a, fmt);
    char text[WHY - 16];
    (void)vsnprintf(text, sizeof text, fmt, a);
    va_end(a);
    if (k->line) {
        (void)snprintf(k->why, sizeof k->why, "line %d: %s", k->line, text);
    } else {
        (void)snprintf(k->why, sizeof k->why, "%s", text);
    }
    return 0;
}

static int in(const char *s, const char *const *set, size_t n) {
    for (size_t i = 0; i < n; i++) {
        if (!strcmp(s, set[i])) {
            return 1;
        }
    }
    return 0;
}

/* [A-Za-z0-9_]{1,64}: no separators, dots or paths */
static int name_ok(const char *s, size_t end) {
    size_t n = 0;
    for (; n < end && s[n]; n++) {
        const char c = s[n];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_')) {
            return 0;
        }
    }
    return n >= 1 && n <= NAME_MOST;
}

/* name in the resources folder read whole (most bytes), the folder and file not links, the file regular and the same
   before and after: NUL-terminated (free it), or NULL (why in k) */
static char *read_whole(Check *k, const char *name, size_t most, size_t *size) {
    char dir[1024];
    if (!zn_host->path(ZN_DIR_ZONAI, "resources", dir, sizeof dir)) {
        refuse(k, "no zonai folder");
        return NULL;
    }
    const int d = open(dir, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (d < 0) {
        refuse(k, "resources folder missing or a link");
        return NULL;
    }
    const int fd = openat(d, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    char *buf = NULL;
    struct stat a, b, c;
    if (fd < 0) {
        refuse(k, "%s missing or a link", name);
    } else if (fstat(fd, &a) || !S_ISREG(a.st_mode)) {
        refuse(k, "%s is not a regular file", name);
    } else if (a.st_size <= 0 || (size_t)a.st_size > most) {
        refuse(k, "%s is empty or over %zu bytes", name, most);
    } else if (!(buf = malloc((size_t)a.st_size + 1))) {
        refuse(k, "out of memory");
    } else {
        const ssize_t n = read(fd, buf, (size_t)a.st_size + 1);
        if (n != a.st_size || fstat(fd, &b) || b.st_size != a.st_size || b.st_mtimespec.tv_sec != a.st_mtimespec.tv_sec
            || b.st_mtimespec.tv_nsec != a.st_mtimespec.tv_nsec || fstatat(d, name, &c, AT_SYMLINK_NOFOLLOW)
            || c.st_ino != a.st_ino || c.st_dev != a.st_dev) {
            refuse(k, "%s changed while it was read (replace it by rename)", name);
            free(buf);
            buf = NULL;
        } else {
            buf[n] = 0;
            *size = (size_t)n;
        }
    }
    if (fd >= 0) {
        close(fd);
    }
    close(d);
    return buf;
}

typedef struct {
    char *data; /* the catalog's bytes: one icon name a line (UI/Tex/Icon/<name>.bntx) */
    const char **lines;
    size_t n;
} Catalog;

static int line_cmp(const void *a, const void *b) {
    const char *x = *(const char *const *)a, *y = *(const char *const *)b;
    for (;; x++, y++) {
        const int cx = *x == '\n' ? 0 : (unsigned char)*x, cy = *y == '\n' ? 0 : (unsigned char)*y;
        if (cx != cy || !cx) {
            return cx - cy;
        }
    }
}

static int catalog_has(const Catalog *c, const char *name) {
    return bsearch(&name, c->lines, c->n, sizeof *c->lines, line_cmp) != NULL;
}

static int load_catalog(Check *k, Catalog *c) {
    size_t size = 0;
    char *data = read_whole(k, "icons.txt", CATALOG_MOST, &size);
    if (!data) {
        return 0;
    }
    if (data[size - 1] != '\n' || memchr(data, 0, size)) {
        free(data);
        return refuse(k, "icons.txt is not LF-terminated text");
    }
    size_t n = 0;
    for (size_t i = 0; i < size; i++) {
        n += data[i] == '\n';
    }
    c->lines = malloc(n * sizeof *c->lines);
    if (!c->lines) {
        free(data);
        return refuse(k, "out of memory");
    }
    c->data = data;
    c->n = 0;
    for (char *p = data; p < data + size; p = strchr(p, '\n') + 1) {
        if (!name_ok(p, (size_t)(strchr(p, '\n') - p))) {
            return refuse(k, "icons.txt line %zu is not an icon name [A-Za-z0-9_]{1,64}", c->n + 1);
        }
        c->lines[c->n++] = p;
    }
    qsort(c->lines, c->n, sizeof *c->lines, line_cmp);
    return 1;
}

static void free_catalog(Catalog *c) {
    free(c->data);
    free(c->lines);
}

typedef struct {
    char from[NAME_MOST + 1], to[NAME_MOST + 1];
} Item;

static int item_cmp(const void *a, const void *b) {
    return strcmp(((const Item *)a)->from, ((const Item *)b)->from);
}

/* fields of a tab-separated line: their number, or 0 when there are more than most */
static int split(char *line, char **f, int most) {
    int n = 0;
    for (char *p = line;;) {
        if (n == most) {
            return 0;
        }
        f[n++] = p;
        char *t = strchr(p, '\t');
        if (!t) {
            return n;
        }
        *t = 0;
        p = t + 1;
    }
}

/* the bundle checked whole into items (sorted): their number, or -1 (why in k) */
static long parse(Check *k, char *text, size_t size, const Catalog *cat, Item **out) {
    if (memchr(text, 0, size) || text[size - 1] != '\n') {
        return refuse(k, "the bundle is not LF-terminated text") - 1;
    }
    Item *items = calloc(ENTRIES_MOST, sizeof *items);
    if (!items) {
        return refuse(k, "out of memory") - 1;
    }
    size_t n = 0;
    int ended = 0;
    k->line = 0;
    for (char *p = text, *nl; p < text + size; p = nl + 1) {
        nl = strchr(p, '\n');
        *nl = 0;
        k->line++;
        if (ended) {
            refuse(k, "text after end");
            goto bad;
        }
        if (nl > p && nl[-1] == '\r') {
            refuse(k, "CRLF line ending");
            goto bad;
        }
        char *f[4];
        const int nf = split(p, f, 4);
        for (int i = 0; i < nf; i++) {
            if (!*f[i]) {
                refuse(k, "empty field");
                goto bad;
            }
        }
        if (k->line == 1) {
            if (nf != 2 || strcmp(f[0], "zonai-icons") || strcmp(f[1], "1")) {
                refuse(k, "not a zonai-icons 1 bundle");
                goto bad;
            }
            continue;
        }
        if (!nf || f[0][0] == '#') {
            continue;
        }
        if (!strcmp(f[0], "end")) {
            char *e = NULL;
            const unsigned long want = nf == 2 ? strtoul(f[1], &e, 10) : 0;
            if (nf != 2 || *e || want != n) {
                refuse(k, "end does not count %zu entries (truncated?)", n);
                goto bad;
            }
            ended = 1;
        } else if (!strcmp(f[0], "icon")) {
            if (nf != 3) {
                refuse(k, "icon needs an item icon and the icon to show");
                goto bad;
            }
            if (n == ENTRIES_MOST) {
                refuse(k, "more than %d entries", ENTRIES_MOST);
                goto bad;
            }
            for (int i = 1; i < 3; i++) {
                if (!name_ok(f[i], (size_t)-1)) {
                    refuse(k, "icon name \"%.64s\" not [A-Za-z0-9_]{1,64}", f[i]);
                    goto bad;
                }
                if (!catalog_has(cat, f[i])) {
                    refuse(k, "%.64s is not one of the game's icons (UI/Tex/Icon)", f[i]);
                    goto bad;
                }
            }
            if (!strcmp(f[1], f[2])) {
                refuse(k, "%.64s mapped to itself", f[1]);
                goto bad;
            }
            (void)snprintf(items[n].from, sizeof items[n].from, "%s", f[1]);
            (void)snprintf(items[n].to, sizeof items[n].to, "%s", f[2]);
            n++;
        } else if (in(f[0], ISOLATED, sizeof ISOLATED / sizeof ISOLATED[0])) {
            refuse(k, "asset class \"%s\" is not hot-reloadable here (restart lane)", f[0]);
            goto bad;
        } else {
            refuse(k, "unknown line kind \"%.32s\"", f[0]);
            goto bad;
        }
    }
    if (!ended) {
        k->line = 0;
        refuse(k, "no end line (truncated?)");
        goto bad;
    }
    qsort(items, n, sizeof *items, item_cmp);
    for (size_t i = 1; i < n; i++) {
        if (!item_cmp(&items[i - 1], &items[i])) {
            k->line = 0;
            refuse(k, "%s given twice", items[i].from);
            goto bad;
        }
    }
    *out = items;
    return (long)n;
bad:
    free(items);
    return -1;
}

/* items into one block: the Gen, its entries (with their cells), its pool */
static Gen *build(const Item *items, size_t n, const uint8_t digest[CC_SHA256_DIGEST_LENGTH]) {
    size_t pool = 0;
    for (size_t i = 0; i < n; i++) {
        pool += strlen(items[i].from) + 1 + strlen(items[i].to) + 1;
    }
    const size_t head = (sizeof(Gen) + 15) & ~(size_t)15;
    const size_t bytes = head + n * sizeof(Entry) + pool;
    char *block = calloc(1, bytes);
    if (!block) {
        return NULL;
    }
    Gen *g = (Gen *)(void *)block;
    Entry *e = (Entry *)(void *)(block + head);
    char *p = (char *)(e + n);
    size_t at = 0;
    for (size_t i = 0; i < n; i++) {
        e[i].from = (uint32_t)at;
        at += (size_t)(stpcpy(p + at, items[i].from) - (p + at)) + 1;
        e[i].to = (uint32_t)at;
        const size_t len = (size_t)(stpcpy(p + at, items[i].to) - (p + at));
        e[i].cell.name = p + at;
        e[i].cell.size = (uint32_t)len + 1;
        at += len + 1;
    }
    g->n = (uint32_t)n;
    g->bytes = bytes;
    g->entries = e;
    g->pool = p;
    memcpy(g->digest, digest, CC_SHA256_DIGEST_LENGTH);
    atomic_init(&g->published, 0);
    return g;
}

/* ---- commands (the command thread) ---- */

static void reload(void) {
    Check k = {{0}, 0};
    const Gen *cur = atomic_load_explicit(&store->current, memory_order_acquire);
    const uint32_t kept = atomic_load_explicit(&store->kept_n, memory_order_acquire);
    const size_t kept_bytes = atomic_load_explicit(&store->kept_bytes, memory_order_relaxed);
    Catalog cat = {0};
    size_t size = 0;
    char *text = NULL;
    Item *items = NULL;
    long n = -1;
    Gen *g = NULL;
    uint8_t digest[CC_SHA256_DIGEST_LENGTH];
    if ((text = read_whole(&k, "icons.tsv", BUNDLE_MOST, &size))) {
        CC_SHA256(text, (CC_LONG)size, digest);
        /* the current one's bytes: nothing to do, unless another (a rollback) is staged: then the current one is
           staged again below, over it (the file is the latest word) */
        if (cur && !memcmp(cur->digest, digest, sizeof digest)
            && !atomic_load_explicit(&store->staged, memory_order_acquire)) {
            ZN_LOG("bundle unchanged (generation %llu)", (unsigned long long)cur->id);
            free(text);
            return;
        }
        for (uint32_t i = 0; i < kept; i++) {
            if (!memcmp(store->kept[i]->digest, digest, sizeof digest)) {
                free(text);
                stage((Gen *)(uintptr_t)store->kept[i]);
                ZN_LOG("generation %llu staged again (the same bundle)", (unsigned long long)store->kept[i]->id);
                return;
            }
        }
        if (kept >= GENS_MOST || kept_bytes >= BYTES_MOST) {
            refuse(&k, "%u generations (%zu bytes) kept: a restart is needed for more", kept, kept_bytes);
        } else if (load_catalog(&k, &cat) && (n = parse(&k, text, size, &cat, &items)) >= 0) {
            g = build(items, (size_t)n, digest);
            if (!g) {
                refuse(&k, "out of memory");
            } else if (kept_bytes + g->bytes > BYTES_MOST) {
                refuse(&k, "generation of %zu bytes over the budget: a restart is needed for more", g->bytes);
                free(g);
                g = NULL;
            }
        }
    }
    free(text);
    free(items);
    if (cat.data) {
        free_catalog(&cat);
    }
    if (!g) {
        atomic_fetch_add_explicit(&store->refusals, 1, memory_order_relaxed);
        ZN_LOG("bundle refused, generation %llu kept: %s", cur ? (unsigned long long)cur->id : 0ULL, k.why);
        return;
    }
    g->id = ++store->next_id;
    stage(g);
    ZN_LOG("generation %llu staged (%u icons, %zu bytes): shown from the next item page opened", (unsigned long long)g->id,
           g->n, g->bytes);
}

static void rollback(void) {
    const Gen *prev = atomic_load_explicit(&store->previous, memory_order_acquire);
    if (!prev) {
        ZN_LOG("no previous generation");
        return;
    }
    stage((Gen *)(uintptr_t)prev); /* published: never freed, never written */
    ZN_LOG("generation %llu staged again (rollback)", (unsigned long long)prev->id);
}

static int status(char *out, size_t n) {
    const Gen *cur = atomic_load(&store->current), *prev = atomic_load(&store->previous);
    return snprintf(out, n,
                    "native %d current %llu previous %llu staged %llu kept %u/%d bytes %zu/%d lookups %llu hits %llu "
                    "publishes %llu held %llu refusals %llu",
                    native, cur ? (unsigned long long)cur->id : 0ULL, prev ? (unsigned long long)prev->id : 0ULL,
                    (unsigned long long)atomic_load(&store->staged_id), atomic_load(&store->kept_n), GENS_MOST,
                    atomic_load(&store->kept_bytes), BYTES_MOST, (unsigned long long)atomic_load(&store->lookups),
                    (unsigned long long)atomic_load(&store->hits), (unsigned long long)atomic_load(&store->publishes),
                    (unsigned long long)atomic_load(&store->held),
                    (unsigned long long)atomic_load(&store->refusals)) > 0;
}

static void command(const char *line) {
    if (!strcmp(line, "naticon reload")) {
        reload();
    } else if (!strcmp(line, "naticon rollback")) {
        rollback();
    } else if (!strcmp(line, "naticon status")) {
        char s[320];
        if (status(s, sizeof s)) {
            ZN_LOG("%s", s);
        }
    }
}

static int request(const char *line, char *out, size_t n) {
    (void)line;
    return status(out, n);
}

/* the cell setup's call is the bl this prefix expects (A64 bl imm26): its return address, else 0 */
static uint64_t cell_call(const ZNHost *h) {
    const uint64_t setup = h->sym("pause_item_cell_setup"), load = h->sym("pause_item_icon_load");
    uint32_t word = 0;
    if (!setup || !load || !h->read(AT(h, setup + CELL_CALL), &word, sizeof word) || (word & 0xfc000000U) != 0x94000000U) {
        return 0;
    }
    const int64_t imm = (int64_t)((uint64_t)(word & 0x3ffffffU) << 38) >> 36; /* sign-extended, times 4 */
    return setup + CELL_CALL + (uint64_t)imm == load ? AT(h, setup + CELL_CALL + 4) : 0;
}

static const ZNSite SITES[] = {
    ZN_PREFIX("pause_item_icon_load", at_icon_load),
    ZN_PREFIX("pause_item_overlay_frame", at_cell_frame),
};

ZN_MOD(naticon, 121, "naticon", "Native icon hot reload", "Developer", NULL) {
    if (!ZN_HAS(h, keep_fresh) || !h->on_frame || !h->provide || !h->on_command || !h->sym || !h->main) {
        return 0;
    }
    int fresh = 0;
    store = h->keep_fresh("naticon.store.1", sizeof *store, &fresh);
    if (!store) {
        return 0;
    }
    if (fresh) {
        store->version = STORE_VERSION;
        store->bytes = sizeof *store;
    } else if (store->version != STORE_VERSION || store->bytes != sizeof *store) {
        ZN_LOG("kept state of another layout: a restart is needed");
        store = NULL;
        return 0;
    }
    on = h->sw("naticon");
    if (!h->provide("naticon", NATICON_SURFACE_VERSION, &surface, sizeof surface)) {
        return 0;
    }
    h->on_frame(frame);
    h->on_command(command);
    if (h->on_request) {
        h->on_request("naticon", request);
    }
    /* armed only once every site is in: a prefix left in by a partial install answers nothing */
    const uint64_t ret = cell_call(h);
    native = ret && ZN_SITES(SITES);
    cell_return = native ? ret : 0;
    if (!native) {
        ZN_LOG("the item cells' icon call is not the expected one: the game's own icons stay (bundles still checked)");
    }
    return 1;
}
