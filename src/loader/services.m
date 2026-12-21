/* Services: the runner (the game's main thread, once a frame), surfaces, events, requests, names, paths. */

#include "loader/internal.h"

const uint32_t RUNNER_WORD = 0xf9400268U; /* ldr x8, [x19] */

CoreHook core_hooks[2];

int ncore_hooks;

/* queued work for the game's main thread, with the image it came from */
typedef struct {
    void (*fn)(void *);
    void *arg;
    const void *base;
} Work;

static pthread_mutex_t work_lock = PTHREAD_MUTEX_INITIALIZER;

static Work work[WORK];

static int work_head, work_count;

_Atomic uint64_t frames, work_done, work_dropped;

const void *loader_base;

const void *image_of(const void *fn) {
    Dl_info info;
    return dladdr(fn, &info) ? info.dli_fbase : NULL;
}

int h_on_game_thread(void (*fn)(void *), void *arg) {
    if (!fn) {
        return 0;
    }
    const Work w = {fn, arg, image_of((const void *)fn)};
    pthread_mutex_lock(&work_lock);
    const int ok = work_count < WORK;
    if (ok) {
        work[(work_head + work_count++) % WORK] = w;
    }
    pthread_mutex_unlock(&work_lock);
    return ok;
}

static int work_take(Work *w) {
    pthread_mutex_lock(&work_lock);
    const int ok = work_count > 0;
    if (ok) {
        *w = work[work_head];
        work_head = (work_head + 1) % WORK;
        work_count--;
    }
    pthread_mutex_unlock(&work_lock);
    return ok;
}

/* whether base is the loader's or a running generation's image */
int image_in(const void *base) {
    if (base == loader_base) {
        return 1;
    }
    for (int l = 0; l < nlibs; l++) {
        const Gen *g = atomic_load(&libs[l].active);
        if (g && g->base == base) {
            return 1;
        }
    }
    return 0;
}

/* at a commit: the work of generations no longer in dropped */
void work_drop_stale(void) {
    pthread_mutex_lock(&work_lock);
    int left = 0;
    Work still[WORK];
    for (int i = 0; i < work_count; i++) {
        const Work *w = &work[(work_head + i) % WORK];
        if (image_in(w->base)) {
            still[left++] = *w;
        }
    }
    atomic_fetch_add(&work_dropped, (uint64_t)(work_count - left));
    memcpy(work, still, sizeof still[0] * (size_t)left);
    work_head = 0;
    work_count = left;
    pthread_mutex_unlock(&work_lock);
}

/* the game's main thread, once a frame: the frame handlers, then queued work for 2 ms at most */
void runner(ZNContext *c) {
    (void)c;
    atomic_fetch_add_explicit(&frames, 1, memory_order_relaxed);
    renderer_frame();
    Handlers *h = hs();
    for (int k = 0; k < h->n[H_FRAME]; k++) {
        ((FrameFn)h->fn[H_FRAME][k])();
    }
    timers_frame();
    const uint64_t end = zn_now_ns() + RUN_BUDGET_NS;
    Work w;
    while (work_take(&w)) {
        w.fn(w.arg);
        atomic_fetch_add_explicit(&work_done, 1, memory_order_relaxed);
        if (zn_now_ns() > end) {
            break;
        }
    }
}

void h_on_frame(FrameFn f) {
    on(H_FRAME, (void *)f);
}

/* surfaces: stable tables, never freed; an entry is the provider's function or surface_out */
typedef struct {
    char name[32];
    int version;
    void *e[ENTRIES];
} Surface;

static pthread_mutex_t surface_lock = PTHREAD_MUTEX_INITIALIZER;

static Surface *surfaces[SURFACES];

int nsurfaces;

static uint64_t surface_out(void) {
    return 0;
}

/* the running generation that provides name / version, or NULL */
static const Provide *provider(const char *name, int version, int *lib) {
    for (int l = 0; l < nlibs; l++) {
        const Gen *g = atomic_load(&libs[l].active);
        for (int k = 0; g && k < g->nprovides; k++) {
            if (g->provides[k].version == version && strcmp(g->provides[k].name, name) == 0) {
                *lib = l;
                return &g->provides[k];
            }
        }
    }
    return NULL;
}

/* a surface's entries from its provider now (surface_lock held) */
static void surface_fill(Surface *s) {
    int lib = -1;
    const Provide *p = provider(s->name, s->version, &lib);
    for (int i = 0; i < ENTRIES; i++) {
        void *f = (void *)(uintptr_t)surface_out;
        if (p && i < p->n) {
            memcpy((void *)&f, (const uint8_t *)p->table + ((size_t)i * 8), 8);
        }
        __atomic_store_n(&s->e[i], f ? f : (void *)(uintptr_t)surface_out, __ATOMIC_RELEASE);
    }
}

void surfaces_publish(void) {
    pthread_mutex_lock(&surface_lock);
    for (int i = 0; i < nsurfaces; i++) {
        surface_fill(surfaces[i]);
    }
    pthread_mutex_unlock(&surface_lock);
}

/* a surface the staging library may provide: its name, version and size well formed */
static int provide_ok(const char *name, int version, size_t size) {
    if (!*name || strlen(name) >= 32 || version < 1 || !size || size % 8 || size / 8 > ENTRIES) {
        say("provide %s: a name of 1 to 31 characters, a version from 1, up to %d function pointers", name, ENTRIES);
        return 0;
    }
    return 1;
}

int h_provide(const char *name, int version, const void *fns, size_t size) {
    if (!installing("provide") || !name || !fns || !provide_ok(name, version, size)) {
        return 0;
    }
    int lib = -1;
    const Provide *other = provider(name, version, &lib);
    if (other && lib != staging->lib) {
        say("provide %s %d: %s provides it", name, version, libs[lib].name);
        return 0;
    }
    for (int k = 0; k < staging->nprovides; k++) {
        if (staging->provides[k].version == version && strcmp(staging->provides[k].name, name) == 0) {
            say("provide %s %d: provided twice", name, version);
            return 0;
        }
    }
    if (staging->nprovides == PROVIDES) {
        say("provide %s: %d surfaces a library at most", name, PROVIDES);
        return 0;
    }
    Provide *p = &staging->provides[staging->nprovides++];
    *p = (Provide){"", version, staging_mod, (int)(size / 8), fns};
    snprintf(p->name, sizeof p->name, "%s", name);
    return 1;
}

const void *h_use(const char *name, int version) {
    if (!name || !*name || strlen(name) >= 32) {
        return NULL;
    }
    pthread_mutex_lock(&surface_lock);
    Surface *s = NULL;
    for (int i = 0; i < nsurfaces && !s; i++) {
        if (surfaces[i]->version == version && strcmp(surfaces[i]->name, name) == 0) {
            s = surfaces[i];
        }
    }
    if (!s && nsurfaces < SURFACES) {
        s = calloc(1, sizeof *s);
        if (s) {
            snprintf(s->name, sizeof s->name, "%s", name);
            s->version = version;
            surface_fill(s);
            surfaces[nsurfaces++] = s;
        }
    }
    pthread_mutex_unlock(&surface_lock);
    return s ? (const void *)s->e : NULL;
}

/* events: the handlers of that name, on the emitting thread */
void h_on_event(const char *name, EventFn f) {
    if (name) {
        on_named(H_EVENT, name, (void *)f);
    }
}

uint64_t zn_frames(void) {
    return atomic_load_explicit(&frames, memory_order_relaxed);
}

void h_emit(const char *name, const void *data, size_t n) {
    Handlers *h = hs();
    if (name) {
        dev_event(name, data, n); /* the socket's await */
    }
    for (int k = 0; name && k < h->n[H_EVENT]; k++) {
        if (strcmp(h->name[H_EVENT][k], name) == 0) {
            ((EventFn)h->fn[H_EVENT][k])(name, data, n);
        }
    }
}

void h_on_request(const char *word, RequestFn f) {
    if (word) {
        on_named(H_REQ, word, (void *)f);
    }
}

int zn_request(const char *line, char *out, size_t n) {
    const size_t len = strcspn(line, " ");
    Handlers *h = hs();
    for (int k = 0; k < h->n[H_REQ]; k++) {
        if (strlen(h->name[H_REQ][k]) == len && strncmp(h->name[H_REQ][k], line, len) == 0) {
            out[0] = 0;
            const int ok = ((RequestFn)h->fn[H_REQ][k])(line, out, n);
            out[n - 1] = 0;
            return ok ? 1 : 0;
        }
    }
    return -1;
}

/* names: the mapping (<data>/zonai/names.txt), read at start and by the "names" command; published whole */
typedef struct {
    char name[56];
    uint32_t off, word; /* word 0: not checked */
    int ok;             /* the word was main's own at the last read */
} Name;

typedef struct {
    int n;
    Name e[];
} Names;

static _Atomic(Names *) names;

/* a hex number after `prefix` at *p (then past it): 1, or 0 */
static int hex_after(const char **p, const char *prefix, unsigned long long *v) {
    const size_t n = strlen(prefix);
    if (strncmp(*p, prefix, n) != 0) {
        return 0;
    }
    char *end = NULL;
    *v = strtoull(*p + n, &end, 16);
    if (end == *p + n) {
        return 0;
    }
    *p = end;
    return 1;
}

/* "main+0x<off> <name> [0x<word>]  # ...": 1 for a name line (code or data) */
static int name_line(const char *line, Name *x) {
    unsigned long long off = 0;
    unsigned long long word = 0;
    const char *p = line + strspn(line, " \t");
    if (!hex_after(&p, "main+0x", &off) || off >= VIEW || off % 4) {
        return 0;
    }
    p += strspn(p, " \t");
    const size_t len = strcspn(p, " \t\r\n#");
    if (!len || len >= sizeof x->name) {
        return 0;
    }
    *x = (Name){"", (uint32_t)off, 0, 0};
    snprintf(x->name, sizeof x->name, "%.*s", (int)len, p);
    p += len;
    p += strspn(p, " \t");
    if (off < TEXT && hex_after(&p, "0x", &word)) { /* data: no word to check */
        x->word = (uint32_t)word;
    }
    return 1;
}

/* the mapping as read (any thread: no lock), its words not checked yet; NULL when there is none */
static Names *names_load(const char *path) {
    FILE *f = fopen(path, "r");
    int cap = 256;
    Names *t = f ? calloc(1, sizeof *t + (sizeof(Name) * (size_t)cap)) : NULL;
    char line[512];
    while (t && fgets(line, sizeof line, f)) {
        Name x;
        if (!name_line(line, &x)) {
            continue;
        }
        if (t->n == cap) {
            cap *= 2;
            Names *bigger = realloc(t, sizeof *t + (sizeof(Name) * (size_t)cap));
            if (!bigger) {
                break;
            }
            t = bigger;
        }
        t->e[t->n++] = x;
    }
    if (f) {
        (void)fclose(f);
    }
    return t;
}

/* the mapping read again, each entry's word checked against main's own, published (not with the lock held: it takes
   it for the check) */
void names_read(void) {
    char path[1300];
    snprintf(path, sizeof path, "%s/names.txt", dir);
    Names *t = names_load(path);
    if (!t) {
        say("names: no %s (zn.py install writes it)", path);
        return;
    }
    int changed = 0;
    pthread_mutex_lock(&lock);
    for (int i = 0; i < t->n; i++) {
        t->e[i].ok = !t->e[i].word || original_word(t->e[i].off) == t->e[i].word;
        changed += !t->e[i].ok;
    }
    pthread_mutex_unlock(&lock);
    atomic_store_explicit(&names, t, memory_order_release); /* the old table kept: a reader may hold it */
    say("names: %d from %s%s", t->n, path, changed ? "" : ", every word main's own");
    for (int i = 0; i < t->n && changed; i++) {
        if (!t->e[i].ok) {
            say("names: %s (main+%#x) is not this game's: its word changed", t->e[i].name, t->e[i].off);
        }
    }
}

uint64_t h_sym(const char *name) {
    const Names *t = atomic_load_explicit(&names, memory_order_acquire);
    for (int i = 0; t && name && i < t->n; i++) {
        if (strcmp(t->e[i].name, name) == 0) {
            if (!t->e[i].ok) {
                say("sym %s: main+%#x is not this game's (its word changed)", name, t->e[i].off);
                return 0;
            }
            return t->e[i].off;
        }
    }
    say("sym %s: not in the mapping", name ? name : "(null)");
    return 0;
}

void h_data_path(const char *file, char *out, size_t n) {
    snprintf(out, n, "%s/%s", dir, file ? file : "");
}

char data_dir[1100]; /* <data>: beside controls.txt (set_paths) */

/* the folder of an ZN_DIR_ root into base: 1 when it is known */
static int root_dir(int root, char *base, size_t n) {
    char user[1100];
    char profile[1200];
    const char *home = zn_env("HOME");
    const char *prof = zn_env("TOTK_PROFILE_DIR");
    snprintf(user, sizeof user, "%s/Library/Application Support/MacNativeGames/TOTK", home ? home : "");
    if (prof && *prof) {
        snprintf(profile, sizeof profile, "%s", prof);
    } else {
        snprintf(profile, sizeof profile, "%s/profile", user);
    }
    const char *const roots[] = {dir, data_dir, user, profile, zn_env("TOTK_ROMFS_MODS")};
    const char *r = root >= 0 && root < (int)(sizeof roots / sizeof roots[0]) ? roots[root] : NULL;
    return r && *r && snprintf(base, n, "%s", r) > 0;
}

int h_path(int root, const char *file, char *out, size_t n) {
    char base[1200];
    out[0] = 0;
    if (!root_dir(root, base, sizeof base)) {
        return 0;
    }
    snprintf(out, n, "%s%s%s", base, file && *file ? "/" : "", file ? file : "");
    return 1;
}

int h_input_free(int input) {
    if (!zn_game_input()) {
        return 0;
    }
    if (input == ZN_INPUT_KEY0) {
        return !layout_bound(0);
    }
    return input == ZN_INPUT_TOUCHPAD && !layout_bound(1) && !settings_touchpad();
}

/* a pattern's matches, the game's own bytes (a patched word's original): their count, the first few in at[] */
typedef struct {
    uint8_t pat[64], mask[64];
    size_t len;
    uint64_t at[8];
    int count;
} Matches;

static int over_patch(uint64_t o, size_t len) {
    for (int i = 0; i < ntable; i++) {
        if (table[i].owner != FREE && overlaps(o, len, table[i].off, table[i].n)) {
            return 1;
        }
    }
    return 0;
}

static void add_match(Matches *m, uint64_t o) {
    for (int k = 0; k < m->count && k < 8; k++) {
        if (m->at[k] == o) {
            return;
        }
    }
    if (m->count < 8) {
        m->at[m->count] = o;
    }
    m->count++;
}

/* the windows over patched words, in the game's own bytes */
static void match_patched(Matches *m) {
    for (int i = 0; i < ntable; i++) {
        const uint64_t end = table[i].off + table[i].n;
        const uint64_t from = table[i].off >= m->len ? (table[i].off - m->len + 4) & ~(uint64_t)3 : 0;
        for (uint64_t o = from; table[i].owner != FREE && o < end && o + m->len <= TEXT; o += 4) {
            uint8_t own[64];
            original_bytes(o, own, m->len);
            if (scan_matches(own, m->pat, m->mask, m->len)) {
                add_match(m, o);
            }
        }
    }
}

/* (the lock held: the patch table) */
uint64_t h_find(const char *pattern) {
    char copy[400];
    char *words[64];
    int nw = 0;
    Matches m = {{0}, {0}, 0, {0}, 0};
    snprintf(copy, sizeof copy, "%s", pattern ? pattern : "");
    for (char *save = NULL, *w = strtok_r(copy, " ", &save); w && nw < 64; w = strtok_r(NULL, " ", &save)) {
        words[nw++] = w;
    }
    const int len = nw ? scan_pattern(words, nw, m.pat, m.mask) : -1;
    if (len <= 0) {
        say("find %s: hex bytes (?? any), up to 64", pattern ? pattern : "(null)");
        return 0;
    }
    m.len = (size_t)len;
    for (uint64_t o = 0; o + m.len <= TEXT; o += 4) {
        if (scan_matches(main_base + o, m.pat, m.mask, m.len) && !over_patch(o, m.len)) {
            add_match(&m, o);
        }
    }
    match_patched(&m);
    if (m.count != 1) {
        say("find %s: %d matches", pattern, m.count);
        return 0;
    }
    return m.at[0];
}
