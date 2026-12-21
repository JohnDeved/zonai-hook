/* natext: the game's own messages answered from a reloadable bundle, drawn natively the next time a menu builds its
   text. Offline prototype (not in the mod set, never run against the game).

   Generations. A bundle (<zonai>/resources/bundle.tsv, replaced by rename) is read and checked whole on the command
   thread. A good one becomes one immutable block (a Gen) and is staged. The next frame boundary (on_frame, on the
   game's main thread between its draw and calc) publishes it with one atomic store. A reader (the msg_get prefix, any
   thread) does one acquire load and searches that block. It takes no lock, allocates nothing and does not log.

   Lifetime. The game may keep a message's text pointer (an open menu's panes, a message object) for as long as it
   likes, so a published generation is never freed while the process lives. Their number and bytes are bounded. Past
   the bound, reloads are refused until a restart, and rollback still works. A staged generation that a newer one
   replaces before any frame published it was never seen by a reader, so it is freed.

   Fail closed. Anything wrong with the bundle (format, encoding, paths, classes, labels not in the game's catalog,
   sizes, the file itself) refuses the whole bundle. Current, previous and staged stay as they were.

   Classes. Live: menu/UI text (LayoutMsg, ActorMsg, StaticMsg, LocationMsg, ChallengeMsg) and mod strings ("mod"
   lines, served to other libraries through the natext surface). Isolated, refused with a reason: dialog flow text
   (EventFlowMsg, NpcTerrorMsg, ShoutMsg, StaffRollMsg) and every non-text asset class (layouts, event flows,
   textures, byml...). Those stay in the RomFS lane and need the restart.

   State (keep memory "natext.store.1") outlives a rebuild of this library. A Gen holds no function pointers or
   pointers into this image, so it stays valid when an older build of this library is left mapped. */
#include "natext.h"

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
    GENS_MOST = 64,            /* published generations in one process */
    BYTES_MOST = 16 << 20,     /* their bytes */
    BUNDLE_MOST = 1 << 20,     /* a bundle's bytes */
    CATALOG_MOST = 4 << 20,    /* the message catalog's bytes */
    ENTRIES_MOST = 8192,       /* a bundle's entries */
    UNITS_MOST = 1024,         /* a message's UTF-16 units (without its NUL) */
    NAME_MOST = 64,            /* a message file's name, a label, a mod owner or key */
    KEY_MOST = 2 * NAME_MOST + 24,
    LANG_NONE = 0,
    CLS_MSG = 0,
    CLS_MOD = 1,
    WHY = 200,
};

/* the game's languages (1.4.3's message packs), index + 1 is a lang code */
static const char *const LANGS[] = {"USen", "EUen", "USfr", "EUfr", "USes", "EUes", "EUde",
                                    "EUnl", "EUit", "EUru", "JPja", "KRko", "CNzh", "TWzh"};
enum { LANG_N = sizeof LANGS / sizeof LANGS[0] };

/* message file classes: menus' text is live; dialog flow text is isolated (its flows and timing are the event's) */
static const char *const LIVE[] = {"LayoutMsg", "ActorMsg", "StaticMsg", "LocationMsg", "ChallengeMsg"};
static const char *const DIALOG[] = {"EventFlowMsg", "NpcTerrorMsg", "ShoutMsg", "StaffRollMsg"};
/* line kinds that name asset classes this provider does not reload */
static const char *const ISOLATED[] = {"layout", "flow", "texture", "byml", "model", "sound", "romfs"};

typedef struct {
    uint32_t file, label; /* pool offsets: UTF-8, NUL-terminated */
    uint32_t utf8;        /* pool offset: the text, UTF-8 */
    uint32_t utf16;       /* pool offset (2-aligned): the text, UTF-16, NUL-terminated */
    uint32_t units;       /* its units without the NUL */
    uint8_t lang, cls;
} Entry;

typedef struct Gen {
    uint64_t id;
    uint8_t digest[CC_SHA256_DIGEST_LENGTH];
    uint32_t n;
    size_t bytes;
    _Atomic int published;
    const Entry *entries; /* sorted by lang, cls, file, label */
    const char *pool;
} Gen;

typedef struct {
    uint32_t version, bytes;
    _Atomic(const Gen *) current;  /* readers: any thread. Written at a frame only */
    _Atomic(const Gen *) previous; /* rollback's target. Written at a frame only */
    _Atomic(Gen *) staged;         /* the command thread puts, the frame takes */
    _Atomic uint32_t lang;         /* readers' language (LANG_NONE: every message the game's). Written at a frame */
    _Atomic uint32_t staged_lang;  /* lang + 1, 0: no change staged */
    const Gen *kept[GENS_MOST];    /* every published generation: never freed. Appended at a frame */
    _Atomic uint32_t kept_n;
    _Atomic size_t kept_bytes;
    uint64_t next_id; /* command thread */
    _Atomic uint64_t staged_id; /* for status: the staged Gen itself may be freed by the command thread */
    _Atomic uint64_t lookups, hits, publishes, refusals;
} Store;

static Store *store;
static uint32_t *on;    /* the panel's switch */
static int native;      /* the msg_get prefix is in */

/* ---- readers ---- */

static int key_cmp(const Gen *g, const Entry *e, uint32_t lang, uint32_t cls, const char *file, const char *label) {
    if (e->lang != lang) {
        return e->lang < lang ? -1 : 1;
    }
    if (e->cls != cls) {
        return e->cls < cls ? -1 : 1;
    }
    const int f = strcmp(g->pool + e->file, file);
    return f ? f : strcmp(g->pool + e->label, label);
}

static const Entry *find(const Gen *g, uint32_t lang, uint32_t cls, const char *file, const char *label) {
    size_t lo = 0, hi = g->n;
    while (lo < hi) {
        const size_t mid = lo + (hi - lo) / 2;
        const int c = key_cmp(g, &g->entries[mid], lang, cls, file, label);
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

/* the generation and language a reader uses now (NULL: the game's own text) */
static const Gen *view(uint32_t *lang) {
    if (!store || (on && !*on)) {
        return NULL;
    }
    const Gen *g = atomic_load_explicit(&store->current, memory_order_acquire);
    *lang = atomic_load_explicit(&store->lang, memory_order_acquire);
    return g && *lang != LANG_NONE ? g : NULL;
}

/* a C string of the game's at addr into out (fault-safe): 1 when it ends within n - 1 bytes */
/* (host->read is a Mach trap: read in pieces that stay within a page, usually one, not byte by byte) */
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

/* MsgText as src/sdk/world.c reads msg_get's out (text, units); the rest of the caller's left as it is */
typedef struct {
    uint64_t text;
    uint32_t len;
} MsgOut;

/* msg_get(out, const char *const *file, const char *const *label, int n), any thread: the bundle's text for one
   (file, label) in the active language, else the game's own. Only n == 1 is answered (the UI's single message, as
   bow_fuse calls it); a list or another form goes to the game. */
static void at_msg_get(ZNContext *c) {
    uint32_t lang = 0;
    const Gen *g = view(&lang);
    if (!g || (uint32_t)c->x[3] != 1) {
        return;
    }
    atomic_fetch_add_explicit(&store->lookups, 1, memory_order_relaxed);
    uint64_t fp = 0, lp = 0;
    char file[NAME_MOST * 2 + 2], label[NAME_MOST + 1];
    if (!zn_host->read(c->x[1], &fp, 8) || !zn_host->read(c->x[2], &lp, 8) || !game_cstr(fp, file, sizeof file)
        || !game_cstr(lp, label, sizeof label)) {
        return;
    }
    const Entry *e = find(g, lang - 1, CLS_MSG, file, label);
    if (!e) {
        return;
    }
    const MsgOut o = {(uint64_t)(uintptr_t)(g->pool + e->utf16), e->units};
    if (!zn_host->write(c->x[0], &o, sizeof o.text + sizeof o.len)) { /* not past len: the caller's pad, attr */
        return;
    }
    atomic_fetch_add_explicit(&store->hits, 1, memory_order_relaxed);
    c->x[0] = 1;
    c->skip = ZN_RETURN;
}

static const char *mod_text(const char *owner, const char *key) {
    uint32_t lang = 0;
    const Gen *g = owner && key ? view(&lang) : NULL;
    const Entry *e = g ? find(g, lang - 1, CLS_MOD, owner, key) : NULL;
    return e ? g->pool + e->utf8 : NULL;
}

static uint64_t generation(void) {
    const Gen *g = store ? atomic_load_explicit(&store->current, memory_order_acquire) : NULL;
    return g ? g->id : 0;
}

static const NatextSurface surface = {mod_text, generation};

/* ---- the frame: the one place readers' state changes ---- */

static void frame(void) {
    Gen *g = atomic_exchange_explicit(&store->staged, NULL, memory_order_acq_rel);
    const uint32_t lang = atomic_exchange_explicit(&store->staged_lang, 0, memory_order_acq_rel);
    if (g) {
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
    if (lang) {
        atomic_store_explicit(&store->lang, lang - 1, memory_order_release);
    }
}

/* g staged for the next frame; one staged before it that no frame published is freed (no reader ever saw it) */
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

static int name_ok(const char *s) {
    size_t n = 0;
    for (; s[n]; n++) {
        const char c = s[n];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_')) {
            return 0;
        }
    }
    return n >= 1 && n <= NAME_MOST;
}

/* a message file ("Class/Name"): 1 live, 0 refused (why in k) */
static int file_ok(Check *k, const char *file) {
    const char *slash = strchr(file, '/');
    if (!slash || slash == file || strchr(slash + 1, '/')) {
        return refuse(k, "message file \"%.64s\" is not Class/Name", file);
    }
    char cls[NAME_MOST + 1];
    const size_t n = (size_t)(slash - file);
    if (n > NAME_MOST) {
        return refuse(k, "message class too long");
    }
    memcpy(cls, file, n);
    cls[n] = 0;
    if (in(cls, DIALOG, sizeof DIALOG / sizeof DIALOG[0])) {
        return refuse(k, "%s is dialog flow text: isolated, not hot-reloaded (restart lane)", cls);
    }
    if (!in(cls, LIVE, sizeof LIVE / sizeof LIVE[0])) {
        return refuse(k, "message class \"%.64s\" is not a live class", cls);
    }
    return name_ok(slash + 1) ? 1 : refuse(k, "message file name \"%.64s\" not [A-Za-z0-9_]{1,64}", slash + 1);
}

/* the text field (escapes \n and \\) as UTF-8 and UTF-16 (units[0..*nu), out[0..*no)): 1, or 0 refused */
static int text_ok(Check *k, const char *s, char *out, size_t *no, uint16_t *units, size_t *nu) {
    size_t o = 0, u = 0;
    const unsigned char *p = (const unsigned char *)s;
    while (*p) {
        uint32_t cp;
        size_t len = 1;
        if (*p == '\\') {
            if (p[1] == 'n') {
                cp = '\n';
            } else if (p[1] == '\\') {
                cp = '\\';
            } else {
                return refuse(k, "unknown escape (only \\n and \\\\)");
            }
            len = 2;
        } else if (*p < 0x80) {
            cp = *p;
        } else if ((*p & 0xe0) == 0xc0) {
            cp = *p & 0x1fU;
            len = 2;
        } else if ((*p & 0xf0) == 0xe0) {
            cp = *p & 0x0fU;
            len = 3;
        } else if ((*p & 0xf8) == 0xf0) {
            cp = *p & 0x07U;
            len = 4;
        } else {
            return refuse(k, "invalid UTF-8");
        }
        if (*p != '\\' && len > 1) {
            for (size_t i = 1; i < len; i++) {
                if ((p[i] & 0xc0) != 0x80) {
                    return refuse(k, "invalid UTF-8");
                }
                cp = cp << 6 | (p[i] & 0x3fU);
            }
            static const uint32_t least[] = {0, 0, 0x80, 0x800, 0x10000};
            if (cp < least[len] || cp > 0x10ffff || (cp >= 0xd800 && cp < 0xe000)) {
                return refuse(k, "invalid UTF-8 (overlong, surrogate or out of range)");
            }
        }
        if ((cp < 0x20 && cp != '\n') || cp == 0x7f || (cp >= 0x80 && cp < 0xa0)) {
            return refuse(k, "control character U+%04X (message tags are not accepted)", cp);
        }
        if (cp == 0xfffe || cp == 0xffff) {
            return refuse(k, "noncharacter U+%04X", cp);
        }
        const size_t need = cp >= 0x10000 ? 2 : 1;
        if (u + need > UNITS_MOST) {
            return refuse(k, "text longer than %d UTF-16 units", UNITS_MOST);
        }
        if (cp >= 0x10000) {
            units[u++] = (uint16_t)(0xd800 + ((cp - 0x10000) >> 10));
            units[u++] = (uint16_t)(0xdc00 + ((cp - 0x10000) & 0x3ff));
        } else {
            units[u++] = (uint16_t)cp;
        }
        if (*p == '\\') {
            out[o++] = (char)cp;
        } else {
            memcpy(out + o, p, len);
            o += len;
        }
        p += len;
    }
    if (!u) {
        return refuse(k, "empty text");
    }
    out[o] = 0;
    units[u] = 0;
    *no = o;
    *nu = u;
    return 1;
}

typedef struct {
    char *data; /* the catalog's bytes: "file label\n" lines */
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

static int catalog_has(const Catalog *c, const char *file, const char *label) {
    char key[KEY_MOST];
    (void)snprintf(key, sizeof key, "%s %s", file, label);
    const char *k = key;
    return bsearch(&k, c->lines, c->n, sizeof *c->lines, line_cmp) != NULL;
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

static int load_catalog(Check *k, Catalog *c) {
    size_t size = 0;
    char *data = read_whole(k, "messages.txt", CATALOG_MOST, &size);
    if (!data) {
        return 0;
    }
    if (data[size - 1] != '\n' || memchr(data, 0, size)) {
        free(data);
        return refuse(k, "messages.txt is not LF-terminated text");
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
        c->lines[c->n++] = p;
    }
    qsort(c->lines, c->n, sizeof *c->lines, line_cmp);
    return 1;
}

static void free_catalog(Catalog *c) {
    free(c->data);
    free(c->lines);
}

/* one parsed entry before the block is built */
typedef struct {
    char file[NAME_MOST * 2 + 2], label[NAME_MOST + 1];
    uint8_t lang, cls;
    size_t utf8_n, units;
    char *utf8;
    uint16_t *utf16;
} Item;

static int item_cmp(const void *a, const void *b) {
    const Item *x = a, *y = b;
    if (x->lang != y->lang) {
        return x->lang < y->lang ? -1 : 1;
    }
    if (x->cls != y->cls) {
        return x->cls < y->cls ? -1 : 1;
    }
    const int f = strcmp(x->file, y->file);
    return f ? f : strcmp(x->label, y->label);
}

/* fields of a tab-separated line (no empty ones): their number, or 0 when there are more than most */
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

static void free_items(Item *items, size_t n) {
    for (size_t i = 0; i < n; i++) {
        free(items[i].utf8);
        free(items[i].utf16);
    }
    free(items);
}

/* the bundle's text checked whole into items (sorted): their number, or -1 (why in k) */
static long parse(Check *k, char *text, size_t size, const Catalog *cat, Item **out) {
    if (memchr(text, 0, size) || text[size - 1] != '\n') {
        return refuse(k, "the bundle is not LF-terminated text") - 1;
    }
    Item *items = calloc(ENTRIES_MOST, sizeof *items);
    if (!items) {
        return refuse(k, "out of memory") - 1;
    }
    size_t n = 0;
    int lang = -1, ended = 0;
    static char utf8[UNITS_MOST * 4 + 1];
    static uint16_t units[UNITS_MOST + 1];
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
        char *f[6];
        const int nf = split(p, f, 6);
        for (int i = 0; i < nf; i++) {
            if (!*f[i]) {
                refuse(k, "empty field");
                goto bad;
            }
        }
        if (k->line == 1) {
            if (nf != 2 || strcmp(f[0], "zonai-resources") || strcmp(f[1], "1")) {
                refuse(k, "not a zonai-resources 1 bundle");
                goto bad;
            }
            continue;
        }
        if (!nf || f[0][0] == '#') {
            continue;
        }
        if (!strcmp(f[0], "language")) {
            int l = -1;
            for (int i = 0; nf == 2 && i < LANG_N; i++) {
                l = strcmp(f[1], LANGS[i]) ? l : i;
            }
            if (l < 0) {
                refuse(k, "unknown language");
                goto bad;
            }
            lang = l;
        } else if (!strcmp(f[0], "end")) {
            char *e = NULL;
            const unsigned long want = nf == 2 ? strtoul(f[1], &e, 10) : 0;
            if (nf != 2 || *e || want != n) {
                refuse(k, "end does not count %zu entries (truncated?)", n);
                goto bad;
            }
            ended = 1;
        } else if (!strcmp(f[0], "msg") || !strcmp(f[0], "mod")) {
            const int cls = f[0][1] == 's' ? CLS_MSG : CLS_MOD;
            if (nf != 4) {
                refuse(k, "%s needs file/owner, label/key and text", f[0]);
                goto bad;
            }
            if (lang < 0) {
                refuse(k, "entry before a language line");
                goto bad;
            }
            if (n == ENTRIES_MOST) {
                refuse(k, "more than %d entries", ENTRIES_MOST);
                goto bad;
            }
            if (cls == CLS_MSG && !file_ok(k, f[1])) {
                goto bad;
            }
            if (cls == CLS_MOD && !name_ok(f[1])) {
                refuse(k, "mod owner not [A-Za-z0-9_]{1,64}");
                goto bad;
            }
            if (!name_ok(f[2])) {
                refuse(k, "label/key \"%.64s\" not [A-Za-z0-9_]{1,64}", f[2]);
                goto bad;
            }
            if (cls == CLS_MSG && !catalog_has(cat, f[1], f[2])) {
                refuse(k, "%.64s %.64s is not one of the game's messages", f[1], f[2]);
                goto bad;
            }
            Item *it = &items[n];
            if (!text_ok(k, f[3], utf8, &it->utf8_n, units, &it->units)) {
                goto bad;
            }
            it->utf8 = malloc(it->utf8_n + 1);
            it->utf16 = malloc((it->units + 1) * 2);
            n++;
            if (!it->utf8 || !it->utf16) {
                refuse(k, "out of memory");
                goto bad;
            }
            memcpy(it->utf8, utf8, it->utf8_n + 1);
            memcpy(it->utf16, units, (it->units + 1) * 2);
            (void)snprintf(it->file, sizeof it->file, "%s", f[1]);
            (void)snprintf(it->label, sizeof it->label, "%s", f[2]);
            it->lang = (uint8_t)lang;
            it->cls = (uint8_t)cls;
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
            refuse(k, "%s %s %s given twice", LANGS[items[i].lang], items[i].file, items[i].label);
            goto bad;
        }
    }
    *out = items;
    return (long)n;
bad:
    free_items(items, n);
    return -1;
}

/* items into one block: the Gen, its entries, its pool */
static Gen *build(const Item *items, size_t n, const uint8_t digest[CC_SHA256_DIGEST_LENGTH]) {
    size_t pool = 0;
    for (size_t i = 0; i < n; i++) {
        pool += strlen(items[i].file) + 1 + strlen(items[i].label) + 1 + items[i].utf8_n + 1;
        pool = (pool + 1) & ~(size_t)1;
        pool += (items[i].units + 1) * 2;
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
        const Item *it = &items[i];
        e[i].lang = it->lang;
        e[i].cls = it->cls;
        e[i].file = (uint32_t)at;
        at += (size_t)stpcpy(p + at, it->file) - (size_t)(p + at) + 1;
        e[i].label = (uint32_t)at;
        at += (size_t)stpcpy(p + at, it->label) - (size_t)(p + at) + 1;
        e[i].utf8 = (uint32_t)at;
        memcpy(p + at, it->utf8, it->utf8_n + 1);
        at += it->utf8_n + 1;
        at = (at + 1) & ~(size_t)1;
        e[i].utf16 = (uint32_t)at;
        e[i].units = (uint32_t)it->units;
        memcpy(p + at, it->utf16, (it->units + 1) * 2);
        at += (it->units + 1) * 2;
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
    if ((text = read_whole(&k, "bundle.tsv", BUNDLE_MOST, &size))) {
        CC_SHA256(text, (CC_LONG)size, digest);
        /* the current one's bytes: nothing to do, unless another (a rollback) is staged: then the current one is
           staged again below, over it (the file is the latest word) */
        if (cur && !memcmp(cur->digest, digest, sizeof digest)
            && !atomic_load_explicit(&store->staged, memory_order_acquire)) {
            ZN_LOG("bundle unchanged (generation %llu)", (unsigned long long)cur->id);
            free(text);
            return;
        }
        /* the same bytes as a kept generation: that one again (checked when it was built; no new slot) */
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
    if (items) {
        free_items(items, (size_t)n);
    }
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
    ZN_LOG("generation %llu staged (%u messages, %zu bytes): shown from the next menu opened", (unsigned long long)g->id,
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

static void language(const char *name) {
    uint32_t l = 0;
    if (strcmp(name, "off")) {
        for (int i = 0; i < LANG_N && !l; i++) {
            l = strcmp(name, LANGS[i]) ? 0 : (uint32_t)i + 2; /* staged: lang + 1, lang: index + 1 */
        }
        if (!l) {
            ZN_LOG("unknown language %s", name);
            return;
        }
    } else {
        l = LANG_NONE + 1;
    }
    atomic_store_explicit(&store->staged_lang, l, memory_order_release);
}

static int status(char *out, size_t n) {
    const Gen *cur = atomic_load(&store->current), *prev = atomic_load(&store->previous);
    const uint32_t l = atomic_load(&store->lang);
    return snprintf(out, n,
                    "native %d lang %s current %llu previous %llu staged %llu kept %u/%d bytes %zu/%d lookups %llu hits "
                    "%llu publishes %llu refusals %llu",
                    native, l ? LANGS[l - 1] : "off", cur ? (unsigned long long)cur->id : 0ULL,
                    prev ? (unsigned long long)prev->id : 0ULL, (unsigned long long)atomic_load(&store->staged_id),
                    atomic_load(&store->kept_n), GENS_MOST, atomic_load(&store->kept_bytes), BYTES_MOST,
                    (unsigned long long)atomic_load(&store->lookups), (unsigned long long)atomic_load(&store->hits),
                    (unsigned long long)atomic_load(&store->publishes),
                    (unsigned long long)atomic_load(&store->refusals)) > 0;
}

static void command(const char *line) {
    if (!strcmp(line, "natext reload")) {
        reload();
    } else if (!strcmp(line, "natext rollback")) {
        rollback();
    } else if (!strncmp(line, "natext language ", 16)) {
        language(line + 16);
    } else if (!strcmp(line, "natext status")) {
        char s[256];
        if (status(s, sizeof s)) {
            ZN_LOG("%s", s);
        }
    }
}

static int request(const char *line, char *out, size_t n) {
    (void)line;
    return status(out, n);
}

static const ZNSite SITES[] = {ZN_PREFIX("msg_get", at_msg_get)};

ZN_MOD(natext, 120, "natext", "Native text hot reload", "Developer", NULL) {
    if (!ZN_HAS(h, keep_fresh) || !ZN_HAS(h, write) || !h->on_frame || !h->provide || !h->on_command) {
        return 0;
    }
    int fresh = 0;
    store = h->keep_fresh("natext.store.1", sizeof *store, &fresh);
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
    on = h->sw("natext");
    if (!h->provide("natext", NATEXT_SURFACE_VERSION, &surface, sizeof surface)) {
        return 0;
    }
    h->on_frame(frame);
    h->on_command(command);
    if (h->on_request) {
        h->on_request("natext", request);
    }
    native = ZN_SITES(SITES);
    if (!native) {
        ZN_LOG("msg_get not hooked: the game's own text stays; mod strings still served");
    }
    return 1;
}
