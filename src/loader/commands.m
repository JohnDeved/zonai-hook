/* Commands (the command file, the UI's queue, the developer socket): reload, load, unload, keep, start, latest. */

#include "loader/internal.h"

/* ---- commands (the command file, the UI's queue, the developer socket): reload, load, unload, keep, start, latest,
   set, value, state, word, panel, mark; the rest goes to the mods ---- */
static void say_lib_state(const ZNLibState *x) {
    say("state %s: %s generation %d%s",
        x->name,
        x->unloaded ? "unloaded," : "",
        x->gen,
        x->start ? " (start version)" : " (dev)");
    for (int m = 0; m < x->nmods; m++) {
        say("state   %s: %s, %s%s%s",
            x->mods[m].key,
            x->mods[m].in ? "in" : "out",
            x->mods[m].on ? "on" : "off",
            *x->mods[m].why ? ": " : "",
            x->mods[m].why);
    }
}

static void state(void) {
    ZNState *s = calloc(1, sizeof *s);
    zn_state(s);
    for (int l = 0; l < s->nlibs; l++) {
        say_lib_state(&s->libs[l]);
    }
    for (int i = 0; i < s->nvalues; i++) {
        say("state value %s = %g", s->values[i].key, s->values[i].v);
    }
    say("state hooks: %d sites, %d replaced functions, %zu of %zu stub bytes used, %u postfix calls dropped",
        nhook_sites,
        nrepl_sites,
        room - perm_lo,
        room - vroom,
        zn_postfix_dropped());
    say("state runner: %llu frames, %llu work done, %llu dropped, %d surfaces",
        (unsigned long long)atomic_load(&frames),
        (unsigned long long)atomic_load(&work_done),
        (unsigned long long)atomic_load(&work_dropped),
        nsurfaces);
    takers_state();
    free(s);
}

void chomp(char *s) {
    for (char *p = s; *p; p++) {
        if (*p == '\r' || *p == '\n') {
            *p = 0;
            return;
        }
    }
}

static void first_word(const char *rest, char out[64]) {
    snprintf(out, 64, "%.*s", (int)strcspn(rest, " "), rest);
}

/* absolute paths, split only before " /" */
static void reload_paths(const char *rest, int forced, const char *verb) {
    char (*paths)[1100] = calloc(LIBS, 1100);
    int force[LIBS];
    int n = 0;
    for (const char *p = rest; *p && n < LIBS;) {
        const char *next = strstr(p, " /");
        const size_t len = next ? (size_t)(next - p) : strlen(p);
        if (len) {
            force[n] = forced;
            snprintf(paths[n++], 1100, "%.*s", (int)len, p);
        }
        p = next ? next + 1 : p + len;
    }
    batch(paths, force, n, verb);
    free(paths);
}

static void run_reload(const char *rest) {
    reload_paths(rest, 0, "reloaded");
}

static void run_reload_forced(const char *rest) {
    reload_paths(rest, 1, "reloaded");
}

static void run_load(const char *rest) {
    reload_paths(rest, 0, "loaded");
}

static void run_unload(const char *rest) {
    char lib[64];
    first_word(rest, lib);
    unload(lib);
}

static void run_keep(const char *rest) {
    char lib[64];
    first_word(rest, lib);
    if (strcmp(lib, "all") != 0) {
        keep(lib);
        return;
    }
    for (int l = 0; l < nlibs; l++) {
        const Gen *g = atomic_load(&libs[l].active);
        if (g && !g->empty && !g->start) {
            keep(libs[l].name);
        }
    }
}

static void run_start(const char *rest) {
    char lib[64];
    first_word(rest, lib);
    if (strcmp(lib, "all") == 0) {
        load_start(0, NULL);
    } else {
        load_start(1, lib);
    }
}

/* again <lib>: the running generation's file installed again, forced (its mods' installs run anew: a library of
   scripts whose scripts changed) */
static void run_again(const char *rest) {
    char lib[64];
    char path[1100] = "";
    first_word(rest, lib);
    pthread_mutex_lock(&lock);
    const int l = lib_index(lib);
    const Gen *g = l >= 0 ? atomic_load(&libs[l].active) : NULL;
    if (g) {
        snprintf(path, sizeof path, "%s", g->path);
    }
    pthread_mutex_unlock(&lock);
    if (!path[0]) {
        say("again %s: not a library that is in", lib);
        return;
    }
    reload_paths(path, 1, "installed again");
}

static void run_latest(const char *rest) {
    char lib[64];
    first_word(rest, lib);
    const int l = lib_index(lib);
    if (l < 0 || !*libs[l].dev_path) {
        say("%s: no build from elsewhere yet", lib);
        return;
    }
    char (*p)[1100] = calloc(1, 1100);
    int force = 0;
    snprintf(p[0], 1100, "%s", libs[l].dev_path);
    batch(p, &force, 1, "latest build");
    free(p);
}

/* "<key> <number>" */
static int key_and_number(const char *rest, char key[64], double *v) {
    const size_t k = strcspn(rest, " ");
    if (!rest[k] || k >= 64) {
        return 0;
    }
    snprintf(key, 64, "%.*s", (int)k, rest);
    char *end = NULL;
    *v = strtod(rest + k + 1, &end);
    return end != rest + k + 1 && *end == 0;
}

static void run_set(const char *rest) {
    char key[64];
    double v = 0;
    if (key_and_number(rest, key, &v)) {
        zn_switch(key, v != 0);
    }
}

static void run_value(const char *rest) {
    char key[64];
    double v = 0;
    if (key_and_number(rest, key, &v)) {
        zn_value_set(key, v);
    }
}

static void run_word(const char *rest) {
    char *end = NULL;
    const unsigned long long off = strtoull(rest, &end, 16);
    if (end != rest) {
        say("main+%#llx %08x", off, h_word(off));
    }
}

static void run_state(const char *rest) {
    (void)rest;
    state();
}

/* a use as "lib/mod" ("loader" for the runner) */
static void use_name(const Use *u, char out[96]) {
    const Gen *g = u->lib >= 0 ? atomic_load(&libs[u->lib].active) : NULL;
    if (g) {
        snprintf(out, 96, "%s/%s", libs[u->lib].name, g->mods[u->mod]->key);
    } else {
        snprintf(out, 96, "loader");
    }
}

/* a chain's uses as "lib/mod, lib/mod (postfix)" (sep: between them) */
static void chain_text(const Use *us, int n, const char *sep, char *out, size_t size) {
    out[0] = 0;
    for (int k = 0; k < n; k++) {
        char who[96];
        use_name(&us[k], who);
        const size_t at = strlen(out);
        const char *kind = us[k].link.kind == ZN_LINK_POSTFIX && !us[k].with ? " (postfix)" : "";
        snprintf(out + at, size - at, "%s%s%s", k ? sep : "", who, kind);
    }
    if (!n) {
        snprintf(out, size, "none (the game's own)");
    }
}

/* who patches what: every hooked site's chain, every replaced function's, every other patched word */
static void run_patches(const char *rest) {
    (void)rest;
    char line[600];
    Use us[CHAIN_MOST];
    pthread_mutex_lock(&lock);
    for (int s = 0; s < nhook_sites; s++) {
        chain_text(us, hook_uses(hook_sites[s].site, us), ", ", line, sizeof line);
        say("patches main+%#llx hook: %s", (unsigned long long)hook_sites[s].site, line);
    }
    for (int s = 0; s < nrepl_sites; s++) {
        chain_text(us, repl_uses(repl_sites[s].func, us), " -> ", line, sizeof line);
        say("patches main+%#llx replace: %s", (unsigned long long)repl_sites[s].func, line);
    }
    for (int i = 0; i < ntable; i++) {
        if (table[i].owner >= 0) {
            say("patches main+%#llx %zu bytes: %s",
                (unsigned long long)table[i].off,
                table[i].n,
                libs[table[i].owner].name);
        }
    }
    pthread_mutex_unlock(&lock);
}

static void run_names(const char *rest) {
    (void)rest;
    names_read();
}

static void run_sym(const char *rest) {
    const uint64_t off = h_sym(rest);
    if (off) {
        say("sym %s main+%#llx", rest, (unsigned long long)off);
    }
}

static void run_find(const char *rest) {
    pthread_mutex_lock(&lock);
    const uint64_t off = h_find(rest);
    pthread_mutex_unlock(&lock);
    if (off) {
        say("find %s main+%#llx", rest, (unsigned long long)off);
    }
}

static void run_dev_hooks(const char *rest) {
    (void)rest;
    dev_apply();
}

static void run_panel(const char *rest) {
    char line[256];
    snprintf(line, sizeof line, "panel %s", rest);
    ui_command(*rest ? line : "panel");
}

static void run_hud(const char *rest) {
    (void)rest;
    hud_say();
}

static void run_marks(const char *rest) {
    (void)rest;
    marks_say();
}

static void run_mark(const char *rest) {
    say("mark %s", rest);
}

/* the commands: each with its words and what it does (zn help; docs/reference/socket.md is made from this) */
static const struct {
    const char *verb;
    int needs_rest;
    void (*run)(const char *rest);
    const char *usage, *what;
} COMMANDS[] = {
    {
        "reload",
        1,
        run_reload,
        "<path.dylib>...",
        "builds from elsewhere swapped in as one batch (an unchanged one skipped)",
    },
    {"reload!", 1, run_reload_forced, "<path.dylib>...", "the same, an unchanged one too"},
    {"load", 1, run_load, "<path.dylib>...", "libraries added while the game runs"},
    {"unload", 1, run_unload, "<lib>", "a library out: its mods taken back, its sites the game's own again"},
    {"keep", 1, run_keep, "<lib> | all", "the running build kept as the start version (<data>/zonai/mods)"},
    {"start", 1, run_start, "<lib> | all", "back to the start version"},
    {"latest", 1, run_latest, "<lib>", "the last build from elsewhere, again"},
    {"again", 1, run_again, "<lib>", "the running build installed again: its mods' installs run anew"},
    {"set", 1, run_set, "<switch> <0|1>", "a mod switched off or on (as in the panel)"},
    {"value", 1, run_value, "<key> <number>", "a live value set (as in the panel)"},
    {"word", 1, run_word, "<offset>", "main's word now at main+offset (hex)"},
    {"state", 0, run_state, "", "the libraries, their generations and mods, the live values"},
    {
        "patches",
        0,
        run_patches,
        "",
        "who patches what: each hooked site's chain, each replaced function's, each patched word",
    },
    {"names", 0, run_names, "", "the place names (<data>/zonai/names.txt) read again"},
    {"sym", 1, run_sym, "<name>", "a place's main+offset by its name"},
    {"code", 1, run_find, "<hex bytes, ?? any>", "the only place in main's code with these bytes"},
    {
        "panel",
        0,
        run_panel,
        "[open|close|up|down|left|right|press|page <n>]",
        "the Zonai Hook panel driven as by the pad",
    },
    {"hud", 0, run_hud, "", "the HUD's rows, a line each in the log: its label, value, text"},
    {"renderer", 1, renderer_command, "reload | rollback | good | status", "map renderer generation"},
    {"runtime", 1, runtime_command, "reload | rollback | good | status", "marks runtime generation"},
    {"marks", 0, run_marks, "", "the marks over the game (the SDK's map blips), each a line in the log"},
    {"mark", 1, run_mark, "<text>", "a line in the log (the checks' phases)"},
    {"dev-hooks", 0, run_dev_hooks, "", "the socket's traces applied (the socket's own)"},
};

int zn_command_help(int i, const char **verb, const char **usage, const char **what) {
    if (i < 0 || (size_t)i >= sizeof COMMANDS / sizeof COMMANDS[0]) {
        return 0;
    }
    *verb = COMMANDS[i].verb;
    *usage = COMMANDS[i].usage;
    *what = COMMANDS[i].what;
    return 1;
}

static void command(char *line) {
    chomp(line);
    const char *space = strchr(line, ' ');
    const size_t verb_len = space ? (size_t)(space - line) : strlen(line);
    const char *rest = space ? space + 1 : "";
    for (size_t c = 0; c < sizeof COMMANDS / sizeof COMMANDS[0]; c++) {
        if (strlen(COMMANDS[c].verb) != verb_len || strncmp(line, COMMANDS[c].verb, verb_len) != 0) {
            continue;
        }
        if (COMMANDS[c].needs_rest && !*rest) {
            break;
        }
        COMMANDS[c].run(rest);
        return;
    }
    Handlers *h = hs(); /* a mod's own: a toggle's, or any */
    (void)inputs_command(line);
    for (int k = 0; k < h->n[H_CMD]; k++) {
        ((CmdFn)h->fn[H_CMD][k])(line);
    }
}

typedef struct {
    char line[1200];
    int fd;
    __unsafe_unretained dispatch_semaphore_t done;
} Posted;

static pthread_mutex_t posted_lock = PTHREAD_MUTEX_INITIALIZER;

static Posted posted[16];

static int nposted;

static int post(const char *line, int fd, dispatch_semaphore_t done) {
    pthread_mutex_lock(&posted_lock);
    const int ok = nposted < 16;
    if (ok) {
        snprintf(posted[nposted].line, sizeof posted[0].line, "%s", line);
        posted[nposted].fd = fd;
        posted[nposted++].done = done;
    }
    pthread_mutex_unlock(&posted_lock);
    return ok;
}

void zn_post(const char *line) {
    post(line, -1, nil);
}

int zn_run(const char *line, int fd) {
    dispatch_semaphore_t done = dispatch_semaphore_create(0);
    if (!post(line, fd, done)) {
        return 0;
    }
    dispatch_semaphore_wait(done, DISPATCH_TIME_FOREVER);
    return 1;
}

/* The next posted command, taken off the queue: 1, or 0 (none). */
static int next_posted(Posted *p) {
    pthread_mutex_lock(&posted_lock);
    const int have = nposted > 0;
    if (have) {
        *p = posted[0];
        memmove(&posted[0], &posted[1], sizeof posted[0] * (size_t)--nposted);
    }
    pthread_mutex_unlock(&posted_lock);
    return have;
}

static void run_posted(void) {
    Posted p = {"", -1, nil};
    while (next_posted(&p)) {
        reply_fd = p.fd;
        command(p.line);
        reply_fd = -1;
        if (p.done) {
            dispatch_semaphore_signal(p.done);
        }
    }
}

/* The command file's whole new lines from *at on; *at moves past them. */
static void run_file(const char *path, long *at) {
    char line[1200];
    FILE *f = fopen(path, "r");
    if (!f) {
        return;
    }
    if (fseek(f, *at, SEEK_SET) == 0) {
        while (fgets(line, sizeof line, f) && strchr(line, '\n')) {
            *at = ftell(f);
            command(line);
        }
    }
    (void)fclose(f); /* read only: nothing to lose */
}

void *commands(void *path) {
    struct stat st;
    long at = stat(path, &st) ? 0 : (long)st.st_size; /* from the end: old lines are done */
    for (;; usleep(50000)) {
        run_posted();
        run_file(path, &at);
    }
    return NULL;
}
