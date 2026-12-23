/* sdk.dylib: the natives (natives.def) as the surface "sdk", the node invoker's schema, and the developer socket's
   requests, each run on the game's main thread (the socket's thread waits up to 3 s for it):
     tools/zn call <area.name> [args]      a native ("player" for an actor argument, "" for an empty string)
     tools/zn natives                      the natives with their signatures
     tools/zn node <Name> [Param=value ...] [owner=player|0x...] [force]    a game node run once
     tools/zn nodes <regex>                the node classes with their parameters
     tools/zn enums [<start> | <Name>]     the game's enums by name (tools/gen/enums.py), or one's members
     tools/zn events                       the events' state (the pause menu, the pouch's categories)
   Events: "save_write" and "save_read" (data: the save file's path) when the game opens a save file, on its thread;
   "pouch_changed", "menu_open", "menu_close" (events.c). */
#include "lib/natives_call.h"
#include "sdk_int.h"

#include <dispatch/dispatch.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

enum {
    OUTS = 4,   /* outs */
    WAIT_S = 3, /* the socket's wait for the game thread */
    ANSWER = 1 << 16,
};

typedef struct {
    const char *area, *name, *params, *sig, *doc;
    uintptr_t fn;
} Native;

static const Native NATIVES[] = {
#define NATIVE(area, name, ret, params, sig, doc) {#area, #name, #params, sig, doc, (uintptr_t)sdk_##area##_##name},
#include <zonai/natives.def>
#undef NATIVE
};

static const SDK TABLE = {
#define NATIVE(area, name, ret, params, sig, doc) sdk_##area##_##name,
#include <zonai/natives.def>
#undef NATIVE
};

/* ---- the socket's requests: run on the game's main thread, the answer handed back ---- */
typedef struct Job Job;

struct Job {
    char line[1024];
    char out[ANSWER];
    int ok;
    int (*run)(Job *j);
    _Atomic int state; /* 0 queued, 1 done, 2 given up on (the game thread frees it) */
    dispatch_semaphore_t done;
};

static void job_on_game(void *arg) {
    Job *j = arg;
    j->ok = j->run(j);
    int queued = 0;
    if (atomic_compare_exchange_strong(&j->state, &queued, 1)) {
        dispatch_semaphore_signal(j->done);
    } else {
        dispatch_release(j->done);
        free(j);
    }
}

/* run(j) on the game's main thread, its answer into out: 1, or 0 (why in out) */
static int on_game(const char *line, int (*run)(Job *j), char *out, size_t n) {
    Job *j = calloc(1, sizeof *j);
    if (!j) {
        snprintf(out, n, "no memory");
        return 0;
    }
    snprintf(j->line, sizeof j->line, "%s", line);
    j->run = run;
    j->done = dispatch_semaphore_create(0);
    if (!zn_host->on_game_thread(job_on_game, j)) {
        dispatch_release(j->done);
        free(j);
        snprintf(out, n, "the game thread's queue is full");
        return 0;
    }
    const long late =
        dispatch_semaphore_wait(j->done, dispatch_time(DISPATCH_TIME_NOW, (int64_t)WAIT_S * (int64_t)NSEC_PER_SEC));
    int queued = 0;
    if (late && atomic_compare_exchange_strong(&j->state, &queued, 2)) {
        snprintf(out, n, "the game's main thread did not run it within %d s (no frames: loading?)", WAIT_S);
        return 0;
    }
    snprintf(out, n, "%s", j->out);
    const int ok = j->ok;
    dispatch_release(j->done);
    free(j);
    return ok;
}

/* the line's words after the first */
static const char *rest_of(const char *line) {
    const char *sp = strchr(line, ' ');
    return sp ? sp + 1 + strspn(sp + 1, " ") : "";
}

/* ---- call: a native with its arguments as text ---- */
typedef struct {
    ZNCallFrame frame;
    int ints[OUTS];
    uint64_t numbers[OUTS]; /* a U out */
    double doubles[OUTS];   /* a D out */
    float floats[OUTS * 3];
    float vec[3];               /* a v in */
    char names[OUTS][SDK_LINE]; /* an S or L out */
    char *text;
    char outs[OUTS];
    int nouts;
} Args;

static const Native *native_named(const char *area_name) {
    for (size_t i = 0; i < sizeof NATIVES / sizeof NATIVES[0]; i++) {
        char full[96];
        snprintf(full, sizeof full, "%s.%s", NATIVES[i].area, NATIVES[i].name);
        if (strcmp(full, area_name) == 0) {
            return &NATIVES[i];
        }
    }
    return NULL;
}

/* an actor argument: "player", or a hex address */
static uint64_t actor_arg(const char *w) {
    return strcmp(w, "player") == 0 ? sdk_player_actor() : strtoull(w, NULL, 16);
}

/* a v in from "x,y,z": 1, or 0 */
static int vec_value(Args *a, const char *w, uint64_t *v) {
    *v = (uint64_t)(uintptr_t)a->vec;
    return zn_vec3_text(w, a->vec);
}

/* an in's value from the word w (i, s, p, u, v): 1, or 0 */
static int in_value(Args *a, char letter, const char *w, uint64_t *v) {
    if (!w) {
        return 0;
    }
    if (letter == 'v') {
        return vec_value(a, w, v);
    }
    if (letter == 'i') {
        *v = (uint64_t)strtoll(w, NULL, 0);
    } else if (letter == 'u') {
        *v = strtoull(w, NULL, 0);
    } else if (letter == 's') {
        *v = (uint64_t)(uintptr_t)(strcmp(w, "\"\"") == 0 ? "" : w); /* "" on the socket: an empty string */
    } else {
        *v = actor_arg(w);
    }
    return 1;
}

/* an out's place (I, U, F, D, V, S, T): 1, or 0 */
static int out_place(Args *a, char letter, uint64_t *v) {
    const int o = a->nouts;
    if (o == OUTS) {
        return 0;
    }
    if (letter == 'I') {
        *v = (uint64_t)(uintptr_t)&a->ints[o];
    } else if (letter == 'U') {
        *v = (uint64_t)(uintptr_t)&a->numbers[o];
    } else if (letter == 'D') {
        *v = (uint64_t)(uintptr_t)&a->doubles[o];
    } else if (letter == 'F' || letter == 'V') {
        *v = (uint64_t)(uintptr_t)&a->floats[(size_t)o * 3];
    } else if (letter == 'S' || letter == 'L') {
        *v = (uint64_t)(uintptr_t)a->names[o];
    } else {
        *v = (uint64_t)(uintptr_t)a->text;
    }
    a->outs[a->nouts++] = letter;
    return 1;
}

/* one argument (an in from the word w; an out points at its place): 1, or 0 */
static int add_arg(Args *a, char letter, const char *w) {
    if (letter == 'f' || letter == 'd') {
        return w
            && (letter == 'f' ? zn_call_float(&a->frame, strtof(w, NULL)) : zn_call_double(&a->frame, strtod(w, NULL)));
    }
    uint64_t v = 0;
    const int ok = zn_sig_in(letter) ? in_value(a, letter, w, &v) : zn_sig_out(letter) && out_place(a, letter, &v);
    return ok && zn_call_int(&a->frame, v);
}

/* the k-th out as text */
static size_t out_text(const Args *a, int k, char *out, size_t n) {
    const float *f = &a->floats[(size_t)k * 3];
    switch (a->outs[k]) {
        case 'I':
            return (size_t)snprintf(out, n, "out = %d\n", a->ints[k]);
        case 'U':
            return (size_t)snprintf(
                out,
                n,
                "out = %llu (%#llx)\n",
                (unsigned long long)a->numbers[k],
                (unsigned long long)a->numbers[k]
            );
        case 'D':
            return (size_t)snprintf(out, n, "out = %.17g\n", a->doubles[k]);
        case 'F':
            return (size_t)snprintf(out, n, "out = %g\n", (double)f[0]);
        case 'V':
            return (size_t)snprintf(out, n, "out = %g %g %g\n", (double)f[0], (double)f[1], (double)f[2]);
        case 'S':
        case 'L':
            return (size_t)snprintf(out, n, "out = %s\n", a->names[k]);
        default:
            return (size_t)snprintf(out, n, "%s", a->text);
    }
}

/* the native called with its arguments in registers (AArch64: integers and pointers in x0.., floats in s0.., doubles
   in d0..; a native returns an int, a pointer or nothing: natives.def's return letters i, p, v) */
static size_t invoke(const Native *nat, const Args *a, char *out, size_t n) {
    const char r = nat->sig[0];
    const uint64_t v = zn_call_invoke(nat->fn, &a->frame);
    if (r == 'p') {
        return (size_t)snprintf(out, n, "= %#llx\n", (unsigned long long)v);
    }
    return r == 'v' ? 0 : (size_t)snprintf(out, n, "= %d\n", (int)v);
}

/* the words of text into words (copy holds them): how many */
static int split(const char *text, char *copy, size_t n, char **words, int most) {
    int nw = 0;
    snprintf(copy, n, "%s", text);
    for (char *save = NULL, *w = strtok_r(copy, " ", &save); w && nw < most; w = strtok_r(NULL, " ", &save)) {
        words[nw++] = w;
    }
    return nw;
}

/* an enum argument ({Type} at *p, *p moved to its "}"): its value from the word w (a number or a member's name) */
static int add_enum_arg(Args *a, const char **p, const char *w) {
    const char *end = strchr(*p, '}');
    char type[SDK_NAME];
    int v = 0;
    if (!end) {
        return 0;
    }
    snprintf(type, sizeof type, "%.*s", (int)(end - *p - 1), *p + 1);
    *p = end;
    return enum_arg(type, w, &v) && zn_call_int(&a->frame, (uint64_t)(int64_t)v);
}

/* the native's arguments from the words after its name: 1, or 0 */
static int marshal(const Native *nat, Args *a, char *const *words, int nw) {
    int wi = 1;
    for (const char *p = strchr(nat->sig, ':') + 1; *p; p++) {
        if (*p == '{') {
            if (!add_enum_arg(a, &p, wi < nw ? words[wi] : NULL)) {
                return 0;
            }
            wi++;
            continue;
        }
        const int takes = zn_sig_in(*p);
        if (!add_arg(a, *p, takes && wi < nw ? words[wi] : NULL)) {
            return 0;
        }
        wi += takes;
    }
    return 1;
}

/* the calls that move the tracking marker take exactly their words, and never run once the socket gave up on them: 1,
   or 0 with why (every other call: 1) */
static int marker_words(Job *j, const char *name, int nw) {
    const int clear = strcmp(name, "quest.clear") == 0;
    const int track = strcmp(name, "quest.track") == 0;
    if ((!clear && !track) || (nw == (clear ? 2 : 3) && atomic_load(&j->state) == 0)) {
        return 1;
    }
    snprintf(
        j->out,
        sizeof j->out,
        clear ? "quest.clear needs exactly the currently tracked quest ID"
              : "quest.track needs exactly a quest ID and the currently tracked one, or none"
    );
    return 0;
}

static int run_call(Job *j) {
    char copy[1024];
    char *words[16];
    int nw = split(rest_of(j->line), copy, sizeof copy, words, 16);
    /* Polygon points arrive as a quoted list on the developer socket. */
    if (nw >= 3 && (!strcmp(words[0], "map.poly_add") || !strcmp(words[0], "map.poly_set"))) {
        const size_t offset = (size_t)(words[2] - copy);
        char *points = copy + offset;
        if (*points == '"') {
            snprintf(points, sizeof copy - offset, "%s", rest_of(j->line) + offset);
            char *end = strchr(points + 1, '"');
            if (!end || (end[1] && end[1] != ' ')) {
                return 0;
            }
            *end = 0;
            words[2] = points + 1;
            nw = 3;
            if (end + 1 < copy + strlen(rest_of(j->line))) {
                char *save = NULL;
                for (char *w = strtok_r(end + 1, " ", &save); w && nw < 16; w = strtok_r(NULL, " ", &save)) {
                    words[nw++] = w;
                }
            }
        }
    }
    if (nw && !marker_words(j, words[0], nw)) {
        return 0;
    }
    const Native *nat = nw ? native_named(words[0]) : NULL;
    if (!nat) {
        snprintf(
            j->out,
            sizeof j->out,
            "call <area.name> [args]: %s is not a native (tools/zn natives)",
            nw ? words[0] : "nothing"
        );
        return 0;
    }
    Args *a = calloc(1, sizeof *a + SDK_TEXT);
    if (!a) {
        return 0;
    }
    a->text = (char *)(a + 1);
    if (!marshal(nat, a, words, nw)) {
        snprintf(j->out, sizeof j->out, "%s.%s%s: its arguments (%s)", nat->area, nat->name, nat->params, nat->sig);
        free(a);
        return 0;
    }
    size_t at = invoke(nat, a, j->out, sizeof j->out);
    for (int k = 0; k < a->nouts && at < sizeof j->out; k++) {
        at += out_text(a, k, j->out + at, sizeof j->out - at);
    }
    free(a);
    return 1;
}

/* ---- quests: the journal's, read only ---- */
static int run_quests(Job *j) {
    return quests_journal(j->out, sizeof j->out) >= 0;
}

static int answer_quests(const char *line, char *out, size_t n) {
    return on_game(line, run_quests, out, n);
}

static int answer_call(const char *line, char *out, size_t n) {
    return on_game(line, run_call, out, n);
}

static int answer_natives(const char *line, char *out, size_t n) {
    (void)line;
    size_t at = 0;
    for (size_t i = 0; i < sizeof NATIVES / sizeof NATIVES[0] && at < n; i++) {
        const Native *x = &NATIVES[i];
        at += (size_t)snprintf(out + at, n - at, "%s.%s%s  [%s]  %s\n", x->area, x->name, x->params, x->sig, x->doc);
    }
    return 1;
}

/* ---- node: one run of a game node ---- */
static int run_node(Job *j) {
    char copy[1024];
    char *words[32];
    char args[1024] = "";
    uint64_t owner = 0;
    int force = 0;
    const int nw = split(rest_of(j->line), copy, sizeof copy, words, 32);
    for (int i = 1; i < nw; i++) {
        const char *w = words[i];
        const size_t at = strlen(args);
        if (strncmp(w, "owner=", 6) == 0) {
            owner = actor_arg(w + 6);
        } else if (strcmp(w, "force") == 0) {
            force = 1;
        } else {
            snprintf(args + at, sizeof args - at, "%s%s", at ? " " : "", w);
        }
    }
    return node_run_text(nw ? words[0] : "", args, owner, j->out, sizeof j->out, force);
}

static int answer_node(const char *line, char *out, size_t n) {
    return on_game(line, run_node, out, n);
}

static int answer_nodes(const char *line, char *out, size_t n) {
    const int count = nodes_list(rest_of(line), out, n);
    if (count == 0) {
        snprintf(out, n, "no node class matches");
    }
    return count > 0;
}

/* ---- enums: the game's, by name ---- */
static int answer_enums(const char *line, char *out, size_t n) {
    const char *what = rest_of(line);
    if (*what && sdk_enums_members(what, out) > 0) {
        return 1;
    }
    if (enums_list(what, out, n) == 0) {
        snprintf(out, n, "no enum's name starts with \"%s\" (enums.txt: tools/gen/enums.py data, zn.py install)", what);
        return 0;
    }
    return 1;
}

/* ---- events ---- */
static void at_save_open(ZNContext *c) {
    char path[160] = {0};
    if (zn_host->read(c->x[1], path, sizeof path - 1) && strncmp(path, "save:/", 6) == 0) {
        const int write = ((uint32_t)c->x[2] & NN_FS_OPEN_WRITE) != 0;
        store_save_file(path, write);
        zn_host->emit(write ? "save_write" : "save_read", path, strlen(path) + 1);
    }
}

/* bl nn::fs::OpenFile(handle, path, mode): missing, no per-save store (no save_write / save_read / store_loaded), the
   rest works */
static const ZNSite SAVE_OPEN[] = {ZN_HOOK("save_file_open_call", at_save_open, ZN_OPTIONAL)};

ZN_MOD(sdk, 1, "sdk", "SDK: natives and script nodes for the mods (off: the scripts stop)", "SDK", NULL) {
    natives_init(h);
    gamedata_init(h);
    world_init(h);
    if (!store_init(h)) {
        return 0;
    }
    char path[1200];
    h->data_path("nodes.txt", path, sizeof path);
    const int classes = nodes_load(path);
    if (classes <= 0) {
        ZN_LOG("no node schema at %s (zn.py install writes it with tools/gen/nodes.py): the node natives fail", path);
    } else {
        ZN_LOG("%d node classes", classes);
    }
    h->data_path("enums.txt", path, sizeof path);
    if (enums_load(path) < 0) {
        ZN_LOG("no enums at %s (zn.py install writes it with tools/gen/enums.py): no enum names", path);
    }
    if (!pouch_init(h)) {
        return 0;
    }
    events_init(h);
    h->on_frame(nodes_frame);
    h->on_frame(world_frame); /* the player first: the next two use it */
    h->on_frame(loads_frame);
    h->on_frame(pouch_frame);
    h->on_frame(icons_frame);
    h->data_path("quests.txt", path, sizeof path);
    if (quests_load(path) == 285) {
        h->on_request("quests", answer_quests);
    } else {
        ZN_LOG("quest catalog unavailable");
    }
    h->data_path("rails.txt", path, sizeof path);
    const int rails = rails_load(path);
    h->data_path("places.txt", path, sizeof path);
    const int places = places_load(path);
    h->data_path("finds.txt", path, sizeof path);
    if (rails < 0 || places < 0 || finds_load(path) < 0) {
        ZN_LOG("no rails.txt, places.txt, finds.txt (zn.py install makes them): rail.*, place.*, item.* answer 0");
    }
    overlays_init(h);
    h->on_request("call", answer_call);
    h->on_request("enums", answer_enums);
    h->on_request("natives", answer_natives);
    h->on_request("node", answer_node);
    h->on_request("nodes", answer_nodes);
    if (!h->provide("sdk", SDK_VERSION, &TABLE, sizeof TABLE) || !nodes_provide(h)) {
        return 0;
    }
    if (!icons_init(h)) {
        ZN_LOG("no captured icons (icon.compose)");
    }
    menu_init(h);
    map_init(h);
    shapes_init(h);
    if (!shapes_provide(h)) { /* the maps' icons work without it */
        ZN_LOG("no map_icons (markers in the world off)");
    }
    h->on_frame(shapes_frame);
    blips_init(h);
    h->on_frame(blips_frame); /* the map's blips handed to the loader's marks */
    if (!entities_init(h)) {  /* the rest works without it: entity.* answer "unavailable" */
        ZN_LOG("no entity_feed (entity.*, actor.spawn_track off)");
    }
    h->on_frame(entities_frame);
    if (!fields_init(h)) { /* the rest works without it */
        ZN_LOG("no game data fields (gdfields, gd.fake)");
    }
    return ZN_SITES(SAVE_OPEN);
}
