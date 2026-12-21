/* optional/entities/entity_source.c (its source included) bound to the SDK's src/sdk/entities.c (linked) through a
   host of its own:
   the loader's sym, word, hook, provide and use, the game's events fired at the binding's hooks as a fake game would,
   the answers read only through the SDK's natives (entity.list as the socket and scripts call it, entity.pos,
   actor.spawn_track, actor.spawn_state). Out without its places; in trial (nothing claimed, every event counted) till
   an attestation for these very places; a moved place or another word back in trial; verified: two of a type at 3 m
   and 54 m, a radius, unloads, an unnamed actor making it partial till a load; spawns: accepted, pending, materialized
   only when its own handle (the game's pool entry, as main+0x54cebc publishes into it) reads made with the back link
   and the name agreeing (a new actor of the type never, another handle's never), refused, a handle leaving pending
   unseen made (never "failed": timeout), a wrong name or back link (timeout), no handle, one handle twice (neither
   trusted: timeout), made before the request returned, off the game's thread refused, the handles never written;
   actor_handle_publish's words checked; the spawn trial without the lifecycle; the spawn part attested alone
   (materialized from the handle, no entity id, each same-type request its own actor and place beside an unrelated
   one); the argument block as actor.spawn_awake builds it (src/sdk/spawn.h) and its range; a fed actor's deletion
   missed (its step state 7, or unreadable): no position read, dropped at the next frame, partial. Nothing of the
   game's. */
#include "entity_source.c" /* NOLINT(bugprone-suspicious-include): the binding's static parts, tested */
#include "lib/natives_call.h"
#include "sdk/sdk_int.h"

#include <math.h>
#include <stdarg.h>
#include <unistd.h>

const ZNHost *zn_host; /* the library's (src/lib/module.c) */

static int failures;

static void check(const char *what, int ok) {
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    failures += !ok;
}

/* ---- the fake game: actors, the places, the request function ---- */
enum {
    ACTORS = 64,
};

typedef struct {
    char name[SDK_NAME];
    float pos[3];
} FakeActor;

/* the game's actor handle as the binding reads it: a pool entry of 0x30 (state, the made actor, its mutex) */
typedef struct {
    uint32_t state, pad;
    uint64_t actor;
    uint8_t mutex[0x20];
} FakeHandle;

_Static_assert(sizeof(FakeHandle) == 0x30, "the game's handle size");

enum {
    HANDLES = 16,
    SHARED_HANDLE = HANDLES - 1, /* given to two requests (create_same_handle) */
};

static FakeActor actors[ACTORS];
static _Alignas(16) uint8_t actor_mem[ACTORS][0x300]; /* the actors' own memory: +0x1b8 their handle */
static FakeHandle handles[HANDLES], foreign_handle;
static int handles_used;
static uint64_t creator_object = 0xc0ffee0;
static uint64_t creator_global; /* g_actor_creator: holds the creator */
static int missing_spawn, word_changed;
static int create_refuse, create_no_handle, create_inline, create_same_handle;
static uint64_t last_handle;
static uint8_t last_arg[CREATE_ARG];
static const char *last_name;
static int create_calls;

static uint64_t addr(int i) {
    return (uint64_t)(uintptr_t)actor_mem[i];
}

static int index_of(uint64_t actor) {
    const uint64_t base = addr(0), i = (actor - base) / sizeof actor_mem[0];
    return actor >= base && i < ACTORS && (actor - base) % sizeof actor_mem[0] == 0 ? (int)i : -1;
}

static FakeHandle *handle_at(uint64_t h) {
    return (FakeHandle *)(uintptr_t)h;
}

/* ---- the hooks the binding installed, by place ---- */
static const char *const PLACE_NAMES[] = {
    "actor_lifecycle_created",
    "actor_lifecycle_destroyed",
    "actor_lifecycle_reset",
    "actor_handle_publish",
    "actor_request_create",
    "g_actor_creator",
    "g_actor_mgr",
    "actor_mgr_list_walk",
    "actor_mgr_node_offset_store",
    "actor_mgr_list_insert",
    "actor_handle_take",
    "actor_position_read",
    "actor_id_read",
};

enum {
    P_CREATED,
    P_DESTROYED,
    P_RESET,
    P_PUBLISH,
    P_CREATE,
    P_CREATOR,
    P_MGR,
    P_WALK,
    P_NODE_OFFSET,
    P_INSERT,
    P_TAKE,
    P_POSITION,
    P_ID,
    P_COUNT,
};

/* the list's places: code addresses of their own (far from the hooked ones: their words reach back 0x88) */
static uint64_t list_place(int i) {
    return 0x100000 + ((uint64_t)i * 0x1000);
}

/* ---- the fake actor manager: its "in world" list (sentinel +0x68, count +0x78, node offset +0x7c, phase +0x424) ----
 */
static _Alignas(16) uint8_t mgr_mem[0x468];
static uint64_t mgr_slot, mgr_got; /* g_actor_mgr: the GOT slot holding the manager's own slot */
static int missing_scan = 1;       /* the scan's own two names not in names.txt */
static int missing_adopt = 1;      /* the list's names not in names.txt (the older tests' state) */

static uint64_t mgr_addr(void) {
    return (uint64_t)(uintptr_t)mgr_mem;
}

static uint64_t rd64(uint64_t a) {
    uint64_t v = 0;
    memcpy(&v, (const void *)(uintptr_t)a, 8);
    return v;
}

static void wr64(uint64_t a, uint64_t v) {
    memcpy((void *)(uintptr_t)a, &v, 8);
}

static void wr32(uint64_t a, uint32_t v) {
    memcpy((void *)(uintptr_t)a, &v, 4);
}

static void mgr_reset(void) {
    memset(mgr_mem, 0, sizeof mgr_mem);
    wr64(mgr_addr() + 0x68, mgr_addr() + 0x68);
    wr64(mgr_addr() + 0x70, mgr_addr() + 0x68);
    wr32(mgr_addr() + 0x7c, 0x188);
    wr32(mgr_addr() + 0x424, 1); /* its phase at the frame point: not 0 in the game, and no reason to wait */
    mgr_slot = mgr_addr();
    mgr_got = (uint64_t)(uintptr_t)&mgr_slot;
}

static void (*hooked[P_COUNT])(ZNContext *);

static void fire(int place, uint64_t x0, uint64_t x1) {
    ZNContext c = {0};
    c.x[0] = x0;
    c.x[1] = x1;
    if (hooked[place]) {
        hooked[place](&c);
    }
}

/* a lifecycle place as the game reaches it: the actor in x19 (x0 something else, as at main+0x54ce7c and 0x552ccc) */
static void fire_actor(int place, uint64_t actor) {
    ZNContext c = {0};
    c.x[0] = 0xbad0bad0;
    c.x[LIFE_ACTOR_REG] = actor;
    if (hooked[place]) {
        hooked[place](&c);
    }
}

static void step_set(int i, uint32_t state) {
    memcpy(actor_mem[i] + ACTOR_STEP, &state, 4);
}

static void vtable_set(int i, uint64_t vt) {
    memcpy(actor_mem[i], &vt, 8);
}

static uint64_t node_of(int i) {
    return (uint64_t)(uintptr_t)actor_mem[i] + 0x188;
}

static int in_list(int i) {
    const uint64_t n = node_of(i), prev = rd64(n), next = rd64(n + 8);
    return prev && next && rd64(prev + 8) == n && rd64(next) == n;
}

/* the actor step's 3->4 (or 6->4): linked at the list's front, as at main+0x54d2a8 */
static void list_insert(int i) {
    const uint64_t sentinel = mgr_addr() + 0x68, n = node_of(i), first = rd64(sentinel + 8);
    wr64(n, sentinel);
    wr64(n + 8, first);
    wr64(first, n);
    wr64(sentinel + 8, n);
    wr32(mgr_addr() + 0x78, (uint32_t)((int32_t)rd64(mgr_addr() + 0x78) + 1));
}

/* off the list (->6, or the delete request before its store of 7) */
static void list_remove(int i) {
    if (!in_list(i)) {
        return;
    }
    const uint64_t n = node_of(i), prev = rd64(n), next = rd64(n + 8);
    wr64(prev + 8, next);
    wr64(next, prev);
    wr64(n, 0);
    wr64(n + 8, 0);
    wr32(mgr_addr() + 0x78, (uint32_t)((int32_t)rd64(mgr_addr() + 0x78) - 1));
}

static uint32_t actor_ids; /* the manager's counter */
static int missing_reset;
static int stay_outside; /* what the game makes stays in step state 3 (as seen live for a handle's actor) */

/* the step's 3 -> 4 (setup done): into the in-world list */
static void game_active(int i) {
    step_set(i, 4);
    if (!in_list(i)) {
        list_insert(i);
    }
}

static void game_made(int i, const char *name, float x, float y, float z) {
    snprintf(actors[i].name, sizeof actors[i].name, "%s", name);
    actors[i].pos[0] = x;
    actors[i].pos[1] = y;
    actors[i].pos[2] = z;
    vtable_set(i, 0xfeed0000ULL + (uint64_t)i);
    wr32(addr(i) + ACTOR_ID, ++actor_ids);
    memcpy(actor_mem[i] + ACTOR_POS, actors[i].pos, 12);
    step_set(i, STEP_MADE); /* the step's 2 -> 3, then the place */
    fire_actor(P_CREATED, addr(i));
    if (!stay_outside) {
        game_active(i);
    }
}

/* deactivated (a reason bit): ->6, off the list */
static void game_deactivated(int i) {
    list_remove(i);
    step_set(i, 6);
}

/* an actor there before the binding was in (its making not seen) */
static void game_had(int i, const char *name, float x, float y, float z) {
    snprintf(actors[i].name, sizeof actors[i].name, "%s", name);
    actors[i].pos[0] = x;
    actors[i].pos[1] = y;
    actors[i].pos[2] = z;
    vtable_set(i, 0xfeed0000ULL + (uint64_t)i);
    wr32(addr(i) + ACTOR_ID, ++actor_ids);
    memcpy(actor_mem[i] + ACTOR_POS, actors[i].pos, 12);
    step_set(i, 4);
    list_insert(i); /* in the world: on the manager's list */
}

/* the delete request: the place before the store of 7 (the state still the one it had), then 7 */
static void game_freed(int i) {
    list_remove(i); /* the delete request unlinks first (main+0x552c68) */
    fire_actor(P_DESTROYED, addr(i));
    step_set(i, 7);
    actors[i] = (FakeActor){0};
}

/* an actor whose init failed (step state 2) deleted: never made */
static void game_unmade(int i, const char *name) {
    snprintf(actors[i].name, sizeof actors[i].name, "%s", name);
    step_set(i, 2);
    game_freed(i);
}

static void game_load(void) {
    fire(P_RESET, 0, 0);
    memset(actors, 0, sizeof actors);
    mgr_reset();
}

/* the game's actor step publishing a made actor into a handle (main+0x54cebc): the actor's +0x1b8 to it (back: the
   handle the actor points to), the actor into +8, then the state made */
static void game_publish_back(uint64_t h, int i, uint64_t back) {
    memcpy(actor_mem[i] + ACTOR_HANDLE, &back, 8);
    handle_at(h)->actor = addr(i);
    handle_at(h)->state = (handle_at(h)->state & 0xffff0000U) | HANDLE_MADE;
}

static void game_publish(uint64_t h, int i) {
    game_publish_back(h, i, h);
}

/* actor_handle_take as the game's: a made handle's actor activated (into the world on its next step) and unlinked, the
   handle free, the slot cleared; else 0 and nothing */
static int takes, take_slow, take_refuse, missing_take;

static uint64_t fake_take(void **slot, uint64_t activate, const void *ctx) {
    FakeHandle *h = *slot;
    takes++;
    if (take_refuse || !h || (h->state & 0xffff) != HANDLE_MADE || activate != 1 || ctx) {
        return 0;
    }
    const uint64_t actor = h->actor;
    *h = (FakeHandle){0};
    *slot = NULL;
    memset(actor_mem[index_of(actor)] + ACTOR_HANDLE, 0, 8);
    if (!take_slow) {
        game_active(index_of(actor));
    }
    return actor;
}

/* actor_request_create as the game's: 1 when taken, *handle the request's (a pool entry, pending) */
static uint64_t fake_create(
    uint64_t creator,
    const char **name,
    void *arg,
    void **handle,
    uint64_t priority,
    uint64_t res,
    uint64_t info,
    uint64_t x7,
    uint64_t flag,
    uint32_t *err,
    void **res_out
) {
    (void)res, (void)info, (void)x7, (void)flag, (void)res_out;
    create_calls++;
    last_name = *name;
    memcpy(last_arg, arg, sizeof last_arg);
    if (creator != creator_object || priority != PRIORITY || create_refuse) {
        *err = 7;
        return 0;
    }
    FakeHandle *got = create_no_handle             ? NULL
                    : create_same_handle           ? &handles[SHARED_HANDLE]
                    : handles_used < SHARED_HANDLE ? &handles[handles_used++]
                                                   : NULL;
    if (got) {
        *got = (FakeHandle){.state = 0x10000U | HANDLE_PENDING}; /* the upper half the game's own bits */
    }
    last_handle = (uint64_t)(uintptr_t)got;
    *handle = got;
    if (create_inline) { /* made and published before the call returns */
        game_made(create_inline, *name, 1, 0, 1);
        game_publish(last_handle, create_inline);
    }
    return 1;
}

/* ---- the host ---- */
static char attest_path[256];
static uint64_t kept_ticket, kept_id;
static const EntitySource *bound;
static const EntityFeed *sdk_feed;
static void (*binding_frame_fn)(void);
static int (*answer_fn)(const char *, char *, size_t);

static uint64_t h_sym(const char *name) {
    for (int i = 0; i < P_COUNT; i++) {
        if (strcmp(name, PLACE_NAMES[i]) != 0) {
            continue;
        }
        if (i < P_PUBLISH && (word_changed & 2)) {
            return 0; /* the lifecycle's places not in names.txt */
        }
        if (i == P_RESET && missing_reset) {
            return 0; /* actor_lifecycle_reset not known (today's state) */
        }
        if (i == P_PUBLISH && missing_spawn) {
            return 0;
        }
        if (i == P_MGR) {
            return (uint64_t)(uintptr_t)&mgr_got; /* main+off is off: the GOT slot itself */
        }
        if (i == P_POSITION || i == P_ID) {
            return missing_scan ? 0 : list_place(i);
        }
        if (i == P_TAKE) {
            return missing_take ? 0 : (uint64_t)(uintptr_t)fake_take;
        }
        if (i >= P_WALK) {
            return missing_adopt ? 0 : list_place(i);
        }
        const uint64_t moved = i == P_CREATED && (word_changed & 1) ? 0x10 : 0; /* 1: created moved, 4 words on */
        return i == P_CREATE  ? (uint64_t)(uintptr_t)fake_create
             : i == P_CREATOR ? (uint64_t)(uintptr_t)&creator_global
                              : 0x1000 + ((uint64_t)i * 0x40) + moved;
    }
    return 0;
}

static uint32_t h_word(uint64_t off) {
    const uint64_t publish = 0x1000 + ((uint64_t)P_PUBLISH * 0x40);
    const uint64_t created = 0x1000 + ((uint64_t)P_CREATED * 0x40) + (word_changed & 1 ? 0x10 : 0);
    const uint64_t destroyed = 0x1000 + ((uint64_t)P_DESTROYED * 0x40);
    if (off == (uint64_t)(uintptr_t)&creator_global) {
        return (uint32_t)creator_global; /* data: its word now */
    }
    if ((word_changed & 32) && (off == created || off == destroyed)) {
        return 0x14000000U; /* b: hooked by an earlier generation of the binding (a reload) */
    }
    for (size_t i = 0; i < sizeof CREATED_WORDS / sizeof CREATED_WORDS[0]; i++) {
        if (off == created + (uint64_t)(int64_t)CREATED_WORDS[i].delta) {
            return CREATED_WORDS[i].word + (i == 2 && (word_changed & 8) ? 1 : 0); /* 8: another step around it */
        }
    }
    for (size_t i = 0; i < sizeof DESTROYED_WORDS / sizeof DESTROYED_WORDS[0]; i++) {
        if (off == destroyed + (uint64_t)(int64_t)DESTROYED_WORDS[i].delta) {
            return DESTROYED_WORDS[i].word + (i == 1 && (word_changed & 16) ? 1 : 0); /* 16: another register */
        }
    }
    for (size_t i = 0; i < sizeof PUBLISH_WORDS / sizeof PUBLISH_WORDS[0]; i++) {
        if (off == publish + (uint64_t)(int64_t)PUBLISH_WORDS[i].delta) {
            return PUBLISH_WORDS[i].word + (i == 2 && (word_changed & 4) ? 1 : 0); /* 4: another game's layout */
        }
    }
    for (size_t i = 0; i < sizeof TAKE_WORDS / sizeof TAKE_WORDS[0]; i++) {
        if (off == (uint64_t)(uintptr_t)fake_take + (uint64_t)(int64_t)TAKE_WORDS[i].delta) {
            return TAKE_WORDS[i].word + (i == 1 && (word_changed & 128) ? 1 : 0); /* 128: another function there */
        }
    }

    static const struct {
        int place;
        const SiteWord *w;
        size_t n;
    } L[] = {
        {P_WALK, WALK_WORDS, sizeof WALK_WORDS / sizeof WALK_WORDS[0]},
        {P_NODE_OFFSET, NODE_OFFSET_WORDS, sizeof NODE_OFFSET_WORDS / sizeof NODE_OFFSET_WORDS[0]},
        {P_INSERT, INSERT_WORDS, sizeof INSERT_WORDS / sizeof INSERT_WORDS[0]},
        {P_POSITION, POSITION_WORDS, sizeof POSITION_WORDS / sizeof POSITION_WORDS[0]},
        {P_ID, ID_WORDS, sizeof ID_WORDS / sizeof ID_WORDS[0]},
    };

    for (size_t k = 0; k < sizeof L / sizeof L[0]; k++) {
        for (size_t i = 0; i < L[k].n; i++) {
            if (off == list_place(L[k].place) + (uint64_t)(int64_t)L[k].w[i].delta) {
                return L[k].w[i].word + (k == 0 && i == 3 && (word_changed & 64) ? 1 : 0) /* 64: another layout */
                     + (k == 3 && i == 1 && (word_changed & 256) ? 0x400 : 0); /* 256: the position elsewhere */
            }
        }
    }
    return 0xd503201fU;
}

static int h_hook(uint64_t site, void (*fn)(ZNContext *)) {
    const int i = (int)((site - 0x1000) / 0x40);
    if (site < 0x1000 || i >= P_COUNT) {
        return 0;
    }
    hooked[i] = fn;
    return 1;
}

/* fault-safe, as the loader's: only the fake game's own memory reads, anything else is a fault (0) */
static int inside(uint64_t address, size_t n, const void *base, size_t size) {
    const uint64_t b = (uint64_t)(uintptr_t)base;
    return address >= b && n <= size && address - b <= size - n;
}

static int h_read(uint64_t address, void *out, size_t n) {
    if (!inside(address, n, actor_mem, sizeof actor_mem) && !inside(address, n, handles, sizeof handles)
        && !inside(address, n, &foreign_handle, sizeof foreign_handle)
        && !inside(address, n, &creator_global, sizeof creator_global) && !inside(address, n, mgr_mem, sizeof mgr_mem)
        && !inside(address, n, &mgr_slot, sizeof mgr_slot) && !inside(address, n, &mgr_got, sizeof mgr_got)) {
        return 0;
    }
    memcpy(out, (const void *)(uintptr_t)address, n);
    return 1;
}

static void h_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

static void h_log(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    printf("     log: ");
    vprintf(fmt, ap);
    printf("\n");
    va_end(ap);
}

static void *h_keep(const char *key, size_t size) {
    if (size != 8) {
        return NULL;
    }
    return strcmp(key, "entity_source.next_ticket") == 0 ? &kept_ticket
         : strcmp(key, "entities.next_id") == 0          ? &kept_id
                                                         : NULL;
}

static void h_data_path(const char *file, char *out, size_t n) {
    snprintf(out, n, "%s", strcmp(file, "entity_source.txt") == 0 ? attest_path : "/nonexistent");
}

static void h_on_frame(void (*fn)(void)) {
    binding_frame_fn = fn;
}

static void h_on_request(const char *word, int (*fn)(const char *, char *, size_t)) {
    answer_fn = strcmp(word, "entity_source") == 0 ? fn : answer_fn;
}

static int h_on_game_thread(void (*fn)(void *), void *arg) {
    fn(arg); /* the test is the game's thread */
    return 1;
}

/* the binding's surface as the loader's use() gives it: stable, 0 while its provider is out */
static int p_info(void) {
    return bound ? bound->info() : 0;
}

static int p_pos(uint64_t actor, float *xyz) {
    return bound ? bound->pos(actor, xyz) : 0;
}

static int p_submit(const char *name, const float *xyz, uint64_t *ticket) {
    return bound ? bound->submit(name, xyz, ticket) : 0;
}

static const EntitySource PROXY = {p_info, p_pos, p_submit};

/* the SDK's natives the binding uses (the fake world's), and entities.c's own */
static int f_actor_name(uint64_t actor, char *out) {
    const int i = index_of(actor);
    snprintf(out, SDK_NAME, "%s", i >= 0 ? actors[i].name : "");
    return out[0] != 0;
}

static int f_actor_pos(uint64_t actor, float *xyz) {
    const int i = index_of(actor);
    if (i < 0 || !actors[i].name[0]) {
        return 0;
    }
    memcpy(xyz, actors[i].pos, sizeof actors[i].pos);
    return 1;
}

static SDK sdk_table;

/* the feed the binding gets: the SDK's, with a hook to act as another thread would while created() is being sent */
static void (*during_created)(uint64_t actor);

static void x_created(uint64_t actor, const char *name) {
    if (during_created) {
        during_created(actor);
    }
    sdk_feed->created(actor, name);
}

static void x_destroyed(uint64_t actor) {
    sdk_feed->destroyed(actor);
}

static void x_reset(void) {
    sdk_feed->reset();
}

static void x_spawn_done(uint64_t ticket, uint64_t actor, const float *xyz) {
    sdk_feed->spawn_done(ticket, actor, xyz);
}

static const EntityFeed FEED_PROXY = {x_created, x_destroyed, x_reset, x_spawn_done};
static const float PLAYER[3] = {1, 1, 1}; /* every spawn spot below 0.5 to 5 m from it */
static int loading;

static int f_player_pos(float *xyz) {
    memcpy(xyz, PLAYER, sizeof PLAYER);
    return 1;
}

/* what entities.c takes from the rest of the SDK (loads.c, natives.c) */
int sdk_loading(void) {
    return loading;
}

int sdk_player_pos(float *xyz) {
    return f_player_pos(xyz);
}

static const void *h_use(const char *name, int version) {
    if (strcmp(name, "sdk") == 0 && version == SDK_VERSION) {
        return &sdk_table;
    }
    if (strcmp(name, "entity_feed") == 0 && version == ENTITY_FEED_VERSION) {
        return sdk_feed ? &FEED_PROXY : NULL;
    }
    return strcmp(name, "entity_source") == 0 && version == ENTITY_SOURCE_VERSION ? &PROXY : NULL;
}

static int h_provide(const char *name, int version, const void *table, size_t size) {
    if (strcmp(name, "entity_feed") == 0 && version == ENTITY_FEED_VERSION && size == sizeof(EntityFeed)) {
        sdk_feed = table;
        return 1;
    }
    if (strcmp(name, "entity_source") == 0 && version == ENTITY_SOURCE_VERSION && size == sizeof(EntitySource)) {
        bound = table;
        return 1;
    }
    return 0;
}

static const ZNHost HOST = {
    .size = sizeof(ZNHost),
    .abi = ZN_ABI,
    .main = NULL, /* main+off is off: the places' offsets are the fakes' addresses */
    .word = h_word,
    .hook = h_hook,
    .keep = h_keep,
    .read = h_read,
    .log = h_log,
    .on_frame = h_on_frame,
    .provide = h_provide,
    .use = h_use,
    .on_request = h_on_request,
    .sym = h_sym,
    .data_path = h_data_path,
    .on_game_thread = h_on_game_thread,
};

/* ---- driving ---- */
static char text[SDK_TEXT];
static const float HERE[3] = {0, 0, 0};

static void frame_tick(void) {
    if (binding_frame_fn) {
        binding_frame_fn();
    }
    entities_frame();
}

/* a new generation of the binding (a reload: a fresh image), installed; 1 when it is in */
static int binding_install(void) {
    memset(live, 0, sizeof live);
    memset(flights, 0, sizeof flights);
    memset(hooked, 0, sizeof hooked);
    counts = (Counts){0};
    trial = (Trial){0};
    live_n = lifecycle_in = spawn_in = reset_in = lifecycle_ok = spawn_ok = spawn_withdrawn = saw_reset = lost = 0;
    adopt_in = walked = 0;
    scan_in = scan_ok = scanned = scan_now = 0;
    scan_print = scan_frame = scan_tried = 0;
    scan_counts = (ScanCounts){0};
    scan_clear(0);
    scan_clear(1);
    last_walk = 0;
    handles_used = 0;
    memset(handles, 0, sizeof handles);
    lifecycle_print = spawn_print = frame = 0;
    game_thread_known = 0;
    bound = NULL;
    binding_frame_fn = NULL;
    const int in = entity_source_mod.install(&HOST);
    frame_tick(); /* the binding learns the game's thread */
    return in;
}

static int listed_in_head(int status);

/* entity.list as tools/zn call and game.entity.list place it (x0 xyz, s0 radius, x1 type, x2 out), and the slot: how
   many its head says it listed (-1 unavailable); its status (1 complete, 2 partial) checked against its head */
static int list(float radius, const char *type) {
    ZNCallFrame k = {0};
    (void)zn_call_int(&k, (uint64_t)(uintptr_t)HERE);
    (void)zn_call_float(&k, radius);
    (void)zn_call_int(&k, (uint64_t)(uintptr_t)type);
    (void)zn_call_int(&k, (uint64_t)(uintptr_t)text);
    const int called = (int)zn_call_invoke((uintptr_t)sdk_table.entity_list, &k);
    char first[SDK_TEXT];
    memcpy(first, text, sizeof first);
    const int direct = sdk_table.entity_list(HERE, radius, type, text);
    if (direct != called || strcmp(first, text) != 0) {
        check("entity.list: the slot and the call agree", 0);
    }
    const int status_ok = called == -1 ? strncmp(text, "unavailable", 11) == 0
                        : called == 1  ? strncmp(text, "complete", 8) == 0
                                       : called == 2 && strncmp(text, "partial", 7) == 0;
    if (!status_ok) {
        check("entity.list's status (1 complete, 2 partial, -1 unavailable) matches its head, never 0", 0);
    }
    return listed_in_head(called);
}

/* the head's "listed <n>", -1 when there is none (unavailable) */
static int listed_in_head(int status) {
    const char *at = status > 0 ? strstr(text, "] listed ") : NULL;
    int n = -1;
    return at && sscanf(at, "] listed %d", &n) == 1 ? n : -1;
}

static int head_is(const char *start) {
    return strncmp(text, start, strlen(start)) == 0;
}

static uint64_t id_on(int n) {
    const char *at = text;
    for (int i = 0; i < n && at; i++) {
        at = strchr(at, '\n');
        at = at ? at + 1 : NULL;
    }
    unsigned long long id = 0;
    return at && sscanf(at, "%llu", &id) == 1 ? id : 0;
}

static char answer_text[2048];

static const char *ask(const char *line) {
    answer_text[0] = 0;
    if (answer_fn) {
        answer_fn(line, answer_text, sizeof answer_text);
    }
    return answer_text;
}

/* the print the trial shows for what ("lifecycle", "spawn") */
static void print_shown(const char *what, char *out) {
    char want[64];
    snprintf(want, sizeof want, "attest: verified %s ", what);
    const char *at = strstr(ask("entity_source"), want);
    snprintf(out, 17, "%s", at ? at + strlen(want) : "");
}

static void attest(const char *lines) {
    FILE *f = fopen(attest_path, "w");
    fputs(lines, f);
    fclose(f);
}

static int state_of(int request) {
    return sdk_table.actor_spawn_state(request, text);
}

/* ---- the tests ---- */
static void test_out_without_places(void) {
    word_changed = 2; /* no lifecycle names in names.txt */
    missing_spawn = 1;
    check("no places: the binding is not in, provides nothing", !binding_install() && !bound);
    check(
        "no places: entity.list unavailable, says why",
        list(10, "") == -1 && strcmp(text, "unavailable [no-verified-lifecycle-source]\n") == 0
    );
    missing_spawn = 0;
}

/* the lifecycle's places unknown (today's state), actor_handle_publish known: the spawn trial alone, nothing claimed */
static void test_spawn_trial_without_lifecycle(void) {
    char lines[96], spawn[17];
    word_changed = 2; /* no lifecycle names in names.txt */
    attest("");
    check("no lifecycle places, the spawn's: in (its trial), provided", binding_install() && bound);
    print_shown("spawn", spawn);
    snprintf(lines, sizeof lines, "verified spawn %s\n", spawn); /* the spawn part attested alone */
    attest(lines);
    binding_install();
    const char *a = ask("entity_source");
    check(
        "no lifecycle, the spawn attested: SPAWN alone claimed; entity.list off",
        PROXY.info() == ENTITY_SOURCE_SPAWN && strstr(a, "lifecycle out, spawn in (verified)")
            && list(INFINITY, "") == -1
    );
    attest("");
    binding_install();
    ask("entity_source spawn Test_Wood 1 2 3");
    const uint64_t h = last_handle;
    frame_tick();
    game_made(12, "Test_Wood", 1, 2, 3); /* no lifecycle hook: game_made fires nothing the binding has */
    game_publish(h, 12);
    frame_tick();
    check(
        "the spawn trial without the lifecycle: its own handle read made 2 frames on, named",
        strstr(
            ask("entity_source"),
            "trial Test_Wood taken 1 err 0 handle set taken-at 2 in-world 2 actor in the world Test_Wood"
        ) != NULL
    );
    word_changed = 2 | 4; /* still no lifecycle places, and another game's word at actor_handle_publish */
    check("actor_handle_publish's words not the layout: nothing in", !binding_install());
    word_changed = 0;
    attest("");
}

static void test_trial(void) {
    attest("");
    check("places there, no attestation: in, provided", binding_install() && bound);
    check("trial: info() claims nothing", PROXY.info() == 0);
    game_load();
    game_made(1, "Test_Wood", 0, 0, 3);
    game_made(2, "", 0, 0, 5); /* no name */
    game_freed(1);
    step_set(9, 4);
    game_freed(9); /* made (its step past 3), its making never seen */
    frame_tick();
    check("trial: entity.list still unavailable", list(INFINITY, "") == -1);
    const char *a = ask("entity_source");
    check(
        "trial: every event counted (made 2, unnamed 1, freed 2, unknown 1 since the load, 1 load)",
        strstr(a, "lifecycle in (trial), spawn in (trial)")
            && strstr(a, "created 2 unnamed 1 twice 0 destroyed 2 unknown 1 unknown-since-reset 1 resets 1")
            && strstr(a, "off-thread 0")
    );
    char print[17];
    print_shown("lifecycle", print);
    check("trial: shows the print to attest", strlen(print) == 16 && strcmp(print, "0000000000000000") != 0);
    check("trial: pos() answers nothing", PROXY.pos(addr(2), (float[3]){0}) == 0);
}

static void test_attestation_bound_to_places(void) {
    char life[17], spawn[17], lines[128];
    binding_install();
    print_shown("lifecycle", life);
    print_shown("spawn", spawn);
    snprintf(lines, sizeof lines, "# after the trial\nverified lifecycle %s\n", life);
    attest(lines);
    binding_install();
    check(
        "attested lifecycle: LIFECYCLE claimed, SPAWN not",
        (PROXY.info() & ENTITY_SOURCE_LIFECYCLE) && !(PROXY.info() & ENTITY_SOURCE_SPAWN)
    );
    check("no load seen yet: not FROM_START", !(PROXY.info() & ENTITY_SOURCE_FROM_START));
    word_changed = 32; /* the places' own words a branch: this binding's hooks, from before a reload */
    binding_install();
    check("reloaded over its own hooks: the same print, still claimed", PROXY.info() & ENTITY_SOURCE_LIFECYCLE);
    word_changed = 1; /* actor_lifecycle_created moved (names.txt says so), the same words around it: another print */
    binding_install();
    check(
        "a moved place: another print, back in trial (nothing claimed)",
        PROXY.info() == 0 && strstr(ask("entity_source"), "lifecycle in (trial)")
    );
    word_changed = 0;
    snprintf(lines, sizeof lines, "verified lifecycle %s\nverified spawn %s\n", life, spawn);
    attest(lines);
    binding_install();
    check(
        "both attested: LIFECYCLE and SPAWN",
        (PROXY.info() & (ENTITY_SOURCE_LIFECYCLE | ENTITY_SOURCE_SPAWN))
            == (ENTITY_SOURCE_LIFECYCLE | ENTITY_SOURCE_SPAWN)
    );
    missing_spawn = 1;
    binding_install();
    check(
        "no actor_handle_publish: lifecycle only, spawn_track off",
        PROXY.info() == ENTITY_SOURCE_LIFECYCLE && sdk_table.actor_spawn_track("Test_Wood", HERE) == 0
    );
    missing_spawn = 0;
    word_changed = 4;
    binding_install();
    check(
        "actor_handle_publish's words another layout: spawn out, lifecycle still claimed",
        PROXY.info() == ENTITY_SOURCE_LIFECYCLE && strstr(ask("entity_source"), ", spawn out, reset in, adopt out\n")
    );
    word_changed = 0;
    binding_install();
}

static void test_lifecycle_through_sdk(void) {
    game_load();
    game_made(1, "Test_Wood", 0, 0, 54);
    game_made(2, "Test_Wood", 3, 0, 0);
    game_made(3, "Test_Rock", 1, 0, 0);
    frame_tick();
    check(
        "a load seen, all named: complete; two of a type at any distance, nearest first",
        list(INFINITY, "Test_Wood") == 2 && head_is("complete frame")
            && strstr(text, " Test_Wood 3.00 0.00 0.00 3.00\n") < strstr(text, " Test_Wood 0.00 0.00 54.00 54.00\n")
    );
    const uint64_t near = id_on(1), far = id_on(2);
    check(
        "within 50 m: the near one, the far one outside",
        list(50, "Test_Wood") == 1 && id_on(1) == near && strstr(text, "listed 1 outside 1 stale 0")
    );
    actors[2].pos[0] = 4;
    frame_tick();
    float p[3] = {0};
    check("moved: entity.pos the new place, the same id", sdk_table.entity_pos(near, p) && p[0] == 4.0F);
    game_freed(1);
    frame_tick();
    check(
        "the far one unloaded: gone, its id no more",
        list(INFINITY, "Test_Wood") == 1 && id_on(1) == near && !sdk_table.entity_pos(far, p)
    );
    game_made(1, "Test_Wood", 0, 0, 54); /* the same address again */
    frame_tick();
    list(INFINITY, "Test_Wood");
    check("its address made again: a new id", id_on(2) && id_on(2) != far && id_on(2) != near);
    game_made(4, "", 0, 0, 1); /* the game made one the binding cannot name */
    frame_tick();
    check(
        "an unnamed actor: partial (attached-late) till the next load",
        list(INFINITY, "") >= 0 && head_is("partial") && strstr(text, "attached-late")
    );
    game_load();
    frame_tick();
    check("a load: complete again, nothing listed", list(INFINITY, "") == 0 && head_is("complete"));
    step_set(7, 4);
    game_freed(7); /* made (its step past 3) but its making not seen since the load */
    frame_tick();
    check("an unknown actor freed after a load: partial", list(INFINITY, "") == 0 && head_is("partial"));
    game_load();
    frame_tick();
}

static void test_spawns(void) {
    game_made(1, "Test_Wood", 0, 0, 2); /* one of the type already there */
    frame_tick();
    const int a = sdk_table.actor_spawn_track("Test_Wood", (const float[3]){2, 3, 4});
    const uint64_t a_handle = last_handle;
    check("spawn_track: an id, accepted this frame", a > 0 && state_of(a) == SPAWN_STATE_ACCEPTED);
    uint8_t want[CREATE_ARG];
    spawn_arg(want, (const float[3]){2, 3, 4}, PLAYER);
    float got[3], rot[9], scale[3];
    uint32_t valid = 0;
    memcpy(got, last_arg, 12);
    memcpy(rot, last_arg + 0xc, sizeof rot);
    memcpy(scale, last_arg + 0x30, sizeof scale);
    memcpy(&valid, last_arg + 0x90, 4);
    check(
        "the request: the name, actor.spawn_awake's block (position, upright, scale 1, awake, flags, valid 7)",
        strcmp(last_name, "Test_Wood") == 0 && memcmp(want, last_arg, sizeof want) == 0 && got[0] == 2 && got[2] == 4
            && rot[0] == 1 && rot[4] == 1 && rot[8] == 1 && rot[1] == 0 && scale[1] == 1 && last_arg[0x48] == 0
            && last_arg[0x4c] == 1 && last_arg[0x4f] == 1 && valid == 7
    );
    frame_tick();
    check("a frame on: pending", state_of(a) == SPAWN_STATE_PENDING);
    game_made(5, "Test_Wood", 2, 3, 4); /* another of the type appears where it was asked: not its completion */
    frame_tick();
    check("a new actor of the type at the spot: still pending", state_of(a) == SPAWN_STATE_PENDING);
    foreign_handle.state = HANDLE_PENDING;
    game_publish((uint64_t)(uintptr_t)&foreign_handle, 5); /* the game's own request, made */
    frame_tick();
    check("another handle made: still pending", state_of(a) == SPAWN_STATE_PENDING);
    const int b = sdk_table.actor_spawn_track("Test_Rock", HERE);
    const uint64_t b_handle = last_handle;
    game_made(6, "Test_Rock", 0, 0, 0);
    game_publish(b_handle, 6);
    game_made(7, "Test_Wood", 2, 3, 4);
    game_publish(a_handle, 7);
    static FakeHandle want_handles[HANDLES];
    memcpy(want_handles, handles, sizeof want_handles);
    *(&want_handles[(FakeHandle *)(uintptr_t)a_handle - handles]) = (FakeHandle){0};
    *(&want_handles[(FakeHandle *)(uintptr_t)b_handle - handles]) = (FakeHandle){0};
    takes = 0;
    frame_tick();
    check(
        "the binding's frame: both let go once by the game's own function, no handle written otherwise",
        takes == 2 && memcmp(want_handles, handles, sizeof want_handles) == 0
    );
    const int a_state = state_of(a);
    unsigned long long a_id = 0;
    const int a_said = sscanf(text, "materialized %llu", &a_id) == 1;
    const int b_state = state_of(b);
    char b_text[SDK_TEXT];
    memcpy(b_text, text, sizeof b_text);
    list(INFINITY, "Test_Wood");
    char wood_line[64];
    snprintf(wood_line, sizeof wood_line, "\n%llu Test_Wood 2.00 3.00 4.00 ", a_id);
    check(
        "both handles made: each materialized as its own handle's actor (a's the 2nd actor at the spot)",
        a_state == SPAWN_STATE_MATERIALIZED && b_state == SPAWN_STATE_MATERIALIZED && a_said
            && strncmp(b_text, "materialized ", 13) == 0 && strstr(text, wood_line)
    );
    list(INFINITY, "Test_Wood");
    const char *first_at_spot = strstr(text, " Test_Wood 2.00 3.00 4.00 ");
    unsigned long long first_id = 0;
    while (first_at_spot && first_at_spot > text && first_at_spot[-1] != '\n') {
        first_at_spot--;
    }
    check(
        "the actor that appeared at the spot first is not the request's",
        first_at_spot && sscanf(first_at_spot, "%llu", &first_id) == 1 && first_id != a_id
    );
    create_refuse = 1;
    const int r = sdk_table.actor_spawn_track("Test_Wood", HERE);
    create_refuse = 0;
    check("refused: failed, said", state_of(r) == SPAWN_STATE_FAILED && strstr(text, "refused"));
    const int g = sdk_table.actor_spawn_track("Test_Wood", HERE);
    handle_at(last_handle)->state = 4; /* left pending for a state not known to mean anything: not "gave up" */
    frame_tick();
    check(
        "its handle left pending unseen made: not failed, still pending (no completion)",
        state_of(g) == SPAWN_STATE_PENDING
    );
    create_inline = 8;
    const int in = sdk_table.actor_spawn_track("Test_Wood", HERE);
    create_inline = 0;
    frame_tick();
    check("made before the request returned: materialized", state_of(in) == SPAWN_STATE_MATERIALIZED);
    const int wrong_name = sdk_table.actor_spawn_track("Test_Wood", HERE);
    game_made(11, "Test_Rock", 0, 0, 0);
    game_publish(last_handle, 11);
    const int wrong_back = sdk_table.actor_spawn_track("Test_Wood", HERE);
    game_made(13, "Test_Wood", 0, 0, 0);
    game_publish_back(last_handle, 13, (uint64_t)(uintptr_t)&foreign_handle);
    frame_tick();
    check(
        "made, but another name or the actor's back link elsewhere: not materialized",
        state_of(wrong_name) == SPAWN_STATE_PENDING && state_of(wrong_back) == SPAWN_STATE_PENDING
    );
    create_no_handle = 1;
    const int nh = sdk_table.actor_spawn_track("Test_Wood", HERE);
    create_no_handle = 0;
    create_same_handle = 1;
    const int s1 = sdk_table.actor_spawn_track("Test_Wood", HERE);
    const int s2 = sdk_table.actor_spawn_track("Test_Wood", HERE);
    create_same_handle = 0;
    game_made(9, "Test_Wood", 0, 0, 0);
    game_publish((uint64_t)(uintptr_t)&handles[SHARED_HANDLE], 9); /* whose? neither is known */
    for (int i = 0; i <= ENTITY_SPAWN_DEADLINE; i++) {
        frame_tick();
    }
    check(
        "no handle, one handle twice, left unseen, wrong name, wrong back link: never materialized; the shared "
        "handle withdrew the spawn claim, so those in flight failed as unconfirmable",
        state_of(nh) == SPAWN_STATE_FAILED && state_of(s1) == SPAWN_STATE_FAILED
            && strstr(text, "unconfirmable: the spawn binding withdrew") && state_of(s2) == SPAWN_STATE_FAILED
            && state_of(g) == SPAWN_STATE_FAILED && state_of(wrong_name) == SPAWN_STATE_FAILED
            && state_of(wrong_back) == SPAWN_STATE_FAILED
    );
    const char *k = ask("entity_source");
    check(
        "the counts: refused 1, no handle 1, a collision, made 3, left 1 (state 4), mismatch 2",
        strstr(k, "refused 1 no-handle 1 collisions 1 made 3 left 1 mismatch 2 unreadable 0")
            && strstr(k, "left-by-state 0:0 1:0 4:1 ")
    );
    check(
        "after a collision: the spawn claim withdrawn (spawn_track off), the lifecycle still claimed",
        PROXY.info() == (ENTITY_SOURCE_LIFECYCLE | ENTITY_SOURCE_FROM_START)
            && sdk_table.actor_spawn_track("Test_Wood", HERE) == 0
            && strstr(ask("entity_source"), "spawn in (withdrawn: one handle, two requests)")
    );
}

static void *off_thread_spawn(void *arg) {
    *(int *)arg = sdk_table.actor_spawn_track("Test_Wood", HERE);
    return NULL;
}

static void test_off_thread(void) {
    binding_install(); /* a new generation: the spawn claim back */
    int id = 0;
    const int calls = create_calls;
    pthread_t t;
    pthread_create(&t, NULL, off_thread_spawn, &id);
    pthread_join(t, NULL);
    check("spawn_track off the game's thread: no request (0), the game not called", id == 0 && create_calls == calls);
}

static void test_trial_spawn(void) {
    char lines[160], life[17];
    print_shown("lifecycle", life);
    snprintf(lines, sizeof lines, "verified lifecycle %s\n", life); /* spawn not attested */
    attest(lines);
    binding_install();
    ask("entity_source spawn Test_Wood 1 2 3");
    const uint64_t h = last_handle;
    frame_tick();
    frame_tick();
    game_made(10, "Test_Wood", 1, 2, 3);
    game_publish(h, 10);
    frame_tick();
    const char *a = ask("entity_source");
    check(
        "trial spawn (spawn in trial): taken, its handle, read made 3 frames on, named",
        strstr(a, "spawn in (trial)")
            && strstr(a, "trial Test_Wood taken 1 err 0 handle set taken-at 3 in-world 3 actor in the world Test_Wood")
    );
    check("trial spawn: the SDK's spawn_track still off", sdk_table.actor_spawn_track("Test_Wood", HERE) == 0);
}

/* the words around created and destroyed: another step or another register there, the lifecycle stays out */
static void test_lifecycle_words(void) {
    attest("");
    word_changed = 8;
    check(
        "created's neighbours not 1.4.3's: lifecycle out, the spawn part still in",
        binding_install() && strstr(ask("entity_source"), "lifecycle out, spawn in")
    );
    word_changed = 16;
    check(
        "destroyed's neighbours not 1.4.3's (another register): lifecycle out",
        binding_install() && strstr(ask("entity_source"), "lifecycle out, spawn in")
    );
    word_changed = 0;
}

/* today's state: created and destroyed known, the reset not. Attested, the lifecycle is claimed but never from the
   start: what was there before the binding came is not seen, and entity.list says so (partial, attached-late) */
static void test_partial_without_reset(void) {
    char life[17], lines[96];
    missing_reset = 1;
    attest("");
    memset(actors, 0, sizeof actors);
    for (int i = 0; i < ACTORS; i++) {
        step_set(i, 0);
    }
    game_had(20, "Test_Wood", 1, 0, 0); /* loaded before the binding: two of the type, one near */
    game_had(21, "Test_Wood", 2, 0, 0);
    check("no reset place: in", binding_install() && strstr(ask("entity_source"), "reset out (not known"));
    print_shown("lifecycle", life);
    snprintf(lines, sizeof lines, "verified lifecycle %s\n", life);
    attest(lines);
    binding_install();
    check("attested without a reset: LIFECYCLE claimed, never FROM_START", PROXY.info() == ENTITY_SOURCE_LIFECYCLE);
    game_made(22, "Test_Wood", 0, 0, 54);
    game_made(23, "Test_Wood", 0, 3, 0);
    game_made(24, "Test_Rock", 0, 1, 0);
    frame_tick();
    check(
        "two of a type made since: listed nearest first, the head partial [attached-late]",
        list(INFINITY, "Test_Wood") == 2 && head_is("partial frame") && strstr(text, "[attached-late]")
            && strstr(text, " Test_Wood 0.00 3.00 0.00 3.00\n") < strstr(text, " Test_Wood 0.00 0.00 54.00 54.00\n")
    );
    check(
        "those there before the binding: not listed (the head says the list may lack them)",
        !strstr(text, " Test_Wood 1.00 0.00 0.00 ") && !strstr(text, " Test_Wood 2.00 0.00 0.00 ")
    );
    const uint64_t near = id_on(1), far = id_on(2);
    check(
        "radius 50: the near one, the far one counted outside",
        list(50, "Test_Wood") == 1 && id_on(1) == near && strstr(text, "listed 1 outside 1 stale 0")
    );
    check("every type, radius 2: the rock alone", list(2, "") == 1 && strstr(text, " Test_Rock 0.00 1.00 0.00 1.00\n"));
    actors[22].pos[2] = 2; /* the far one walks near: the order turns, the ids stay */
    frame_tick();
    check(
        "moved: the same ids, nearest first again",
        list(INFINITY, "Test_Wood") == 2 && id_on(1) == far && id_on(2) == near
    );
    game_unmade(25, "Test_Wood"); /* its init failed: deleted at step state 2 */
    game_freed(20);               /* one of those there before: deleted, never seen made */
    game_freed(23);               /* despawned */
    frame_tick();
    float p[3];
    check(
        "despawned: gone, its id no more; the other stays",
        list(INFINITY, "Test_Wood") == 1 && id_on(1) == far && !sdk_table.entity_pos(near, p)
    );
    const char *a = ask("entity_source");
    check(
        "the counts: an unmade deletion not a loss; an earlier actor's deletion unknown; no reset seen",
        strstr(a, "destroyed 3 unknown 1 unknown-since-reset 0 resets 0") && strstr(a, "unmade 1")
            && strstr(a, "reset-seen 0 lost 0")
    );
    check("no anomaly in the SDK's list from either", !strstr(text, "anomaly"));
    word_changed = 32; /* a reload over its own hooks */
    binding_install();
    check(
        "reloaded: still claimed (its print the same), still not from the start",
        PROXY.info() == ENTITY_SOURCE_LIFECYCLE
    );
    word_changed = 0;
    missing_reset = 0;
    attest("");
}

/* the spawn part attested alone (the lifecycle in trial): acceptance apart from creation; two same-type requests at
   once at two places, an unrelated one of the type there before and the game's own request made meanwhile; each
   request materialized from its own handle with its own actor's place; refused; timeout */
static void test_spawn_alone(void) {
    char spawn[17], lines[96];
    attest("");
    creator_global = 0; /* at the game's start: no creator yet */
    binding_install();
    print_shown("spawn", spawn);
    creator_global = creator_object;
    char later[17];
    binding_install();
    print_shown("spawn", later);
    check("the spawn's print the same at the start and in the world", strcmp(spawn, later) == 0);
    snprintf(lines, sizeof lines, "verified spawn %s\n", spawn);
    attest(lines);
    binding_install();
    check("the spawn alone attested: SPAWN claimed, the lifecycle not", PROXY.info() == ENTITY_SOURCE_SPAWN);
    game_had(30, "Test_Wood", 1.5F, 1, 2); /* unrelated, there before, between the two spots */
    const int a = sdk_table.actor_spawn_track("Test_Wood", (const float[3]){2, 1, 2});
    const uint64_t ha = last_handle;
    const int b = sdk_table.actor_spawn_track("Test_Wood", (const float[3]){0, 1, 2});
    const uint64_t hb = last_handle;
    check(
        "two at once: two ids, both only accepted (no creation claimed)",
        a > 0 && b > a && ha && hb && ha != hb && state_of(a) == SPAWN_STATE_ACCEPTED
            && state_of(b) == SPAWN_STATE_ACCEPTED
    );
    frame_tick();
    foreign_handle.state = HANDLE_PENDING;
    game_made(33, "Test_Wood", 2, 1, 2); /* the game's own request, made at a's spot */
    game_publish((uint64_t)(uintptr_t)&foreign_handle, 33);
    frame_tick();
    check(
        "the unrelated one and another handle's actor at the spot: both still pending",
        state_of(a) == SPAWN_STATE_PENDING && state_of(b) == SPAWN_STATE_PENDING
    );
    game_made(31, "Test_Wood", 0, 1.1F, 2); /* b's first */
    game_publish(hb, 31);
    game_made(32, "Test_Wood", 2, 1.1F, 2);
    game_publish(ha, 32);
    frame_tick();
    char a_text[SDK_TEXT];
    state_of(a);
    memcpy(a_text, text, sizeof a_text);
    state_of(b);
    check(
        "each its own handle's actor, at its own place, no entity id (no lifecycle)",
        strcmp(a_text, "materialized - Test_Wood 2.00 1.10 2.00\n") == 0
            && strcmp(text, "materialized - Test_Wood 0.00 1.10 2.00\n") == 0
    );
    create_refuse = 1;
    const int r = sdk_table.actor_spawn_track("Test_Wood", (const float[3]){2, 1, 2});
    create_refuse = 0;
    check("refused by the game: its id, failed", r > b && state_of(r) == SPAWN_STATE_FAILED && strstr(text, "refused"));
    check(
        "out of actor.spawn_awake's range: refused here, the game not asked",
        sdk_table.actor_spawn_track("Test_Wood", (const float[3]){9, 9, 9}) == 0
    );
    const int t = sdk_table.actor_spawn_track("Test_Wood", (const float[3]){2, 1, 2});
    for (int i = 0; i <= ENTITY_SPAWN_DEADLINE; i++) {
        frame_tick();
    }
    check("never made: timeout", state_of(t) == SPAWN_STATE_TIMEOUT && strstr(text, "no completion"));
    attest("");
}

/* a fed actor whose deletion the binding missed (its step state 7, no destroyed seen): its position never read, the
   entity dropped at the next frame, the list partial; no stale entry or id stays */
static void test_missed_deletion(void) {
    char life[17], lines[96];
    attest("");
    binding_install();
    print_shown("lifecycle", life);
    snprintf(lines, sizeof lines, "verified lifecycle %s\n", life);
    attest(lines);
    binding_install();
    game_load();
    game_made(40, "Test_Wood", 1, 0, 0);
    game_made(41, "Test_Wood", 2, 0, 0);
    frame_tick();
    check("two fed after a load: complete", list(INFINITY, "Test_Wood") == 2 && head_is("complete"));
    const uint64_t gone = id_on(1), stays = id_on(2);
    step_set(40, 7); /* its deletion begun, the hook not reached (a path not known) */
    frame_tick();
    float p[3];
    check(
        "its step state 7: no position read, stale, partial",
        list(INFINITY, "Test_Wood") == 1 && head_is("partial") && strstr(text, "stale 1")
            && !sdk_table.entity_pos(gone, p)
    );
    frame_tick();
    check(
        "the next frame: dropped (no stale entry), the other kept, partial (a deletion missed)",
        list(INFINITY, "Test_Wood") == 1 && id_on(1) == stays && strstr(text, "stale 0") && head_is("partial")
            && !sdk_table.entity_name(gone, (char[SDK_NAME]){0})
    );
    check("counted missed", strstr(ask("entity_source"), "missed 1") != NULL);
    game_freed(40); /* its deletion seen later: nothing more to drop */
    game_load();
    frame_tick();
    check("the next load: complete again", list(INFINITY, "") == 0 && head_is("complete"));
    attest("");
}

/* ---- adoption: the actors already there, from the manager's in-world list ---- */
static void fresh_world(void) {
    memset(actors, 0, sizeof actors);
    memset(actor_mem, 0, sizeof actor_mem);
    mgr_reset();
}

static void frames(int n) {
    for (int i = 0; i < n; i++) {
        frame_tick();
    }
}

/* the trial's print attested (with the adoption's places when they are in), then a new generation */
static void attest_lifecycle(void) {
    char life[17], lines[96];
    attest("");
    binding_install();
    print_shown("lifecycle", life);
    snprintf(lines, sizeof lines, "verified lifecycle %s\n", life);
    attest(lines);
    binding_install();
}

/* the id listed at a place (its line's " <type> x y z "), 0 when not listed */
static uint64_t id_at(const char *type_xyz) {
    const char *at = strstr(text, type_xyz);
    while (at && at > text && at[-1] != '\n') {
        at--;
    }
    unsigned long long id = 0;
    return at && sscanf(at, "%llu", &id) == 1 ? id : 0;
}

/* as seen in the game: made for its handle, but outside the world: not materialized, its entity inactive, not listed */
static void test_made_outside(void) {
    char life[17], spawn[17], lines[96];
    missing_reset = 1;
    fresh_world();
    attest("");
    binding_install();
    print_shown("lifecycle", life);
    print_shown("spawn", spawn);
    snprintf(lines, sizeof lines, "verified lifecycle %s\nverified spawn %s\n", life, spawn);
    attest(lines);
    binding_install();
    frame_tick();
    stay_outside = 1; /* as the game does with a handle's actor */
    take_slow = 1;
    takes = 0;
    const int a = sdk_table.actor_spawn_track("Test_Wood", (const float[3]){2, 1, 2});
    const uint64_t ha = last_handle;
    const int b = sdk_table.actor_spawn_track("Test_Wood", (const float[3]){0, 1, 2});
    const uint64_t hb = last_handle;
    game_made(34, "Test_Wood", 2, 1, 2);
    game_publish(ha, 34);
    game_made(35, "Test_Wood", 0, 1, 2);
    game_publish(hb, 35);
    wr32(mgr_addr() + 0x424, 4);
    mgr_got = (uint64_t)(uintptr_t)&mgr_slot;
    frames(2);
    check("the manager at work: neither let go yet", takes == 0 && state_of(a) == SPAWN_STATE_PENDING);
    wr32(mgr_addr() + 0x424, 1);
    take_refuse = 1;
    frames(1);
    take_refuse = 0;
    check("not let go this time: tried again, nothing claimed", takes == 2 && state_of(a) == SPAWN_STATE_PENDING);
    frames(3);
    check(
        "both let go once each, not in the world yet: pending, inactive, not listed as around",
        takes == 4 && state_of(a) == SPAWN_STATE_PENDING && state_of(b) == SPAWN_STATE_PENDING
            && list(INFINITY, "Test_Wood") == 0 && strstr(text, "listed 0 outside 0 stale 0 inactive 2")
    );
    game_active(35); /* b's enters the world */
    frames(2);
    check(
        "one enters: only its own request materialized, listed",
        state_of(b) == SPAWN_STATE_MATERIALIZED && strstr(text, "0.00 1.00 2.00") && state_of(a) == SPAWN_STATE_PENDING
            && list(INFINITY, "Test_Wood") == 1 && strstr(text, "inactive 1")
    );
    /* the freed handle goes to another request of the game's, made at once: it is not a's nor b's */
    foreign_handle.state = HANDLE_PENDING;
    game_made(36, "Test_Wood", 3, 1, 3);
    game_publish(ha, 36);
    game_active(36);
    frames(2);
    check("its handle used again by the game: still only its own actor counts", state_of(a) == SPAWN_STATE_PENDING);
    frames(ENTITY_SPAWN_DEADLINE + 70);
    check(
        "never in the world: a timeout, told",
        state_of(a) == SPAWN_STATE_TIMEOUT && strstr(ask("entity_source"), "expired 1 taken 2 outside 1 gone 0")
    );
    const int c = sdk_table.actor_spawn_track("Test_Wood", (const float[3]){2, 1, 2});
    game_made(37, "Test_Wood", 2, 1, 2);
    game_publish(last_handle, 37);
    frames(1);
    game_freed(37); /* deleted before it was in the world, its memory made another at once */
    game_made(37, "Test_Wood", 2, 1, 2);
    game_active(37);
    frames(2);
    check(
        "let go, deleted, its address another's: not taken for it",
        state_of(c) != SPAWN_STATE_MATERIALIZED && strstr(ask("entity_source"), "gone 1")
    );
    take_slow = stay_outside = 0;
    word_changed = 128;
    binding_install();
    check(
        "another function at actor_handle_take: the spawn part out",
        strstr(ask("entity_source"), "spawn out") != NULL
    );
    word_changed = 0;
    missing_take = 1;
    binding_install();
    check("actor_handle_take not known: the spawn part out", strstr(ask("entity_source"), "spawn out") != NULL);
    missing_take = 0;
    game_freed(36);
    game_freed(37);
    game_freed(34);
    game_freed(35);
    missing_reset = 0;
    attest("");
}

static void test_adopt_existing(void) {
    missing_reset = 1; /* today's state: no reset place */
    missing_adopt = 0;
    fresh_world();
    game_had(20, "Test_Wood", 0, 0, 3);  /* there before the binding, in the world */
    game_had(21, "Test_Wood", 0, 0, 54); /* the same name, far */
    game_had(22, "Test_Rock", 1, 0, 0);
    game_had(23, "Test_Wood", 0, 0, 2); /* deactivated (state 6): not on the list */
    game_deactivated(23);
    snprintf(actors[24].name, sizeof actors[24].name, "Test_Wood"); /* made, its setup not done (state 3) */
    actors[24].pos[2] = 4;
    vtable_set(24, 0xfeed0000ULL + 24);
    step_set(24, 3);
    attest_lifecycle();
    const char *a = ask("entity_source");
    check(
        "attested with adoption: LIFECYCLE and ADOPTED, never FROM_START",
        PROXY.info() == (ENTITY_SOURCE_LIFECYCLE | ENTITY_SOURCE_ADOPTED) && strstr(a, "adopt in")
            && strstr(a, "adopted 3 rejected 0 doomed 0 list-count 3 list-seen 3 list-known 0 list-new 3")
    );
    check(
        "the two there before of one name: both listed, nearest first, partial [adopted-unverified]",
        list(INFINITY, "Test_Wood") == 2 && head_is("partial frame") && strstr(text, "[adopted-unverified]")
            && strstr(text, " Test_Wood 0.00 0.00 3.00 3.00\n") < strstr(text, " Test_Wood 0.00 0.00 54.00 54.00\n")
    );
    const uint64_t near = id_on(1), far = id_on(2);
    check("their ids: two, distinct", near && far && near != far);
    check(
        "state 6 and state 3 at the walk: not listed (the head says partial)",
        !strstr(text, " 0.00 0.00 2.00 ") && !strstr(text, " 0.00 0.00 4.00 ")
    );
    check(
        "radius 50: the near one, the far one outside",
        list(50, "Test_Wood") == 1 && id_on(1) == near && strstr(text, "listed 1 outside 1 stale 0")
    );
    game_made(25, "Test_Wood", 0, 0, 3); /* made since, at the very place of an adopted one */
    game_active(25);
    frame_tick();
    list(INFINITY, "Test_Wood");
    const uint64_t twin = id_at(" Test_Wood 0.00 0.00 3.00 ");
    check(
        "an equal-name object made at the same place: both listed, two ids",
        list(INFINITY, "Test_Wood") == 3 && strstr(text, " Test_Wood 0.00 0.00 3.00 ")
            && strstr(strstr(text, " Test_Wood 0.00 0.00 3.00 ") + 1, " Test_Wood 0.00 0.00 3.00 ") && twin
    );
    actors[21].pos[2] = 1; /* the far one walks near */
    frame_tick();
    float p[3] = {0};
    check(
        "moved: the same id, nearest first now",
        list(INFINITY, "Test_Wood") == 3 && id_on(1) == far && sdk_table.entity_pos(far, p) && p[2] == 1
    );
    frames(ADOPT_EVERY);
    check(
        "the next walk: nothing adopted twice (made since: known)",
        strstr(ask("entity_source"), "adopted 3 ") && strstr(answer_text, "list-known 4 list-new 0")
    );
    game_active(24); /* state 3 -> 4 */
    step_set(23, 4); /* 6 -> 4 */
    list_insert(23);
    frames(ADOPT_EVERY);
    check(
        "those that finished state 3 or came back from 6: adopted at the next walk, listed",
        strstr(ask("entity_source"), "adopted 5 ") && list(INFINITY, "Test_Wood") == 5
            && strstr(text, " Test_Wood 0.00 0.00 2.00 ") && strstr(text, " Test_Wood 0.00 0.00 4.00 ")
    );
    game_freed(20); /* deleted: off the list, then the hook */
    frame_tick();
    check(
        "an adopted one deleted: gone, its id answers nothing",
        list(INFINITY, "Test_Wood") == 4 && !sdk_table.entity_pos(near, p) && !strstr(text, "anomaly")
    );
    for (int i = 21; i <= 25; i++) { /* an area change: all of them deleted through the manager */
        game_freed(i);
    }
    game_made(26, "Test_Wood", 0, 1, 0);
    game_active(26);
    frame_tick();
    check(
        "after the area change: only the new one, no stale entry",
        list(INFINITY, "") == 1 && strstr(text, "stale 0") && strstr(text, " Test_Wood 0.00 1.00 0.00 ")
    );
    a = ask("entity_source");
    check(
        "the area change's deletions all known (no unknown, no missed)",
        strstr(a, "unknown 0 ") && strstr(a, "missed 0")
    );
    game_freed(26);
    missing_adopt = 1;
    missing_reset = 0;
    attest("");
}

static void test_adopt_guards(void) {
    missing_reset = 1;
    missing_adopt = 0;
    fresh_world();
    game_had(30, "Test_Wood", 0, 0, 1);
    wr32(mgr_addr() + 0x78, 2); /* its count not the nodes linked: changing */
    attest_lifecycle();
    check(
        "the list's count not its nodes: no walk, not ADOPTED (attached-late)",
        PROXY.info() == ENTITY_SOURCE_LIFECYCLE && strstr(ask("entity_source"), "walks 0 torn 0 busy ")
            && list(INFINITY, "") == 0 && strstr(text, "[attached-late]")
    );
    wr32(mgr_addr() + 0x78, 1);
    frame_tick();
    check(
        "as counted again: walked, adopted (the phase 1: no reason to wait)",
        (PROXY.info() & ENTITY_SOURCE_ADOPTED) && list(INFINITY, "") == 1 && strstr(text, "[adopted-unverified]")
    );
    wr32(mgr_addr() + 0x424, 4); /* the manager stepping its actors */
    game_had(29, "Test_Wood", 0, 0, 3);
    frames(ADOPT_EVERY + 1);
    check("the manager at work: not walked", list(INFINITY, "") == 1 && strstr(ask("entity_source"), "phase 4 "));
    wr32(mgr_addr() + 0x424, 1);
    frame_tick();
    check("done: walked at once", list(INFINITY, "") == 2);
    game_freed(29);
    game_freed(30);

    fresh_world();
    game_had(31, "Test_Wood", 0, 0, 1);
    wr32(mgr_addr() + 0x7c, 0x190); /* another node offset than the ctor's */
    binding_install();
    check(
        "another node offset: nothing walked or adopted",
        strstr(ask("entity_source"), "bad-offset 1 adopted 0") && list(INFINITY, "") == 0
    );
    wr32(mgr_addr() + 0x7c, 0x188);
    game_freed(31);

    fresh_world();
    game_had(32, "Test_Wood", 0, 0, 1);
    game_had(33, "Test_Wood", 0, 0, 2); /* first: 33, then 32 */
    const uint64_t next = rd64(node_of(32) + 8);
    wr64(node_of(32) + 8, 0x10); /* a torn link: unreadable */
    binding_install();
    check(
        "a torn list: the walk dropped whole, nothing adopted, not ADOPTED",
        strstr(ask("entity_source"), "torn 1 ") && strstr(answer_text, "adopted 0 ") && list(INFINITY, "") == 0
            && strstr(text, "[attached-late]")
    );
    wr64(node_of(32) + 8, next);
    frames(ADOPT_EVERY);
    check("whole again: both adopted", list(INFINITY, "") == 2 && strstr(text, "[adopted-unverified]"));
    list(INFINITY, "");
    const uint64_t taken = id_at(" Test_Wood 0.00 0.00 1.00 ");
    vtable_set(32, 0xbadbad); /* its memory another object's, no deletion seen (a teardown without the manager) */
    frames(2);
    float p[3];
    check(
        "an actor's memory changed under it: never read, dropped, counted missed",
        list(INFINITY, "") == 1 && !sdk_table.entity_pos(taken, p) && strstr(ask("entity_source"), "missed 1")
    );
    game_freed(33);

    word_changed = 64; /* another layout at actor_mgr_list_walk */
    binding_install();
    check(
        "the walk's words another layout: adoption out, the lifecycle another print (back in trial)",
        strstr(ask("entity_source"), "adopt out") && strstr(answer_text, "lifecycle in (trial)") && PROXY.info() == 0
    );
    word_changed = 0;
    missing_adopt = 1;
    missing_reset = 0;
    attest("");
}

/* another thread deleting while an adopted actor's created() is sent: created then destroyed, in that order */
static int doom_index = -1, reject_index = -1;

static void delete_meanwhile(uint64_t actor) {
    if (doom_index >= 0 && actor == addr(doom_index)) {
        const int i = doom_index;
        doom_index = -1;
        game_freed(i); /* this very one: unlinked, its destroyed hook while it is being adopted */
    }
    if (reject_index >= 0) {
        const int i = reject_index;
        reject_index = -1;
        game_freed(i); /* another candidate of the same walk */
    }
}

static void test_adopt_races(void) {
    char life[17], lines[96];
    missing_reset = 1;
    missing_adopt = 0;
    fresh_world();
    game_had(40, "Test_Wood", 0, 0, 1);
    game_had(41, "Test_Wood", 0, 0, 2); /* the walk meets 41 first */
    attest("");
    binding_install();
    print_shown("lifecycle", life);
    snprintf(lines, sizeof lines, "verified lifecycle %s\n", life);
    attest(lines);
    doom_index = 41;
    reject_index = 40;
    during_created = delete_meanwhile;
    binding_install();
    during_created = NULL;
    const char *a = ask("entity_source");
    check(
        "deleted while being adopted: created then destroyed (doomed 1); one deleted before its turn: rejected 1",
        strstr(a, "adopted 1 rejected 1 doomed 1") != NULL
    );
    check(
        "the SDK holds neither, no stale entry, no anomaly",
        list(INFINITY, "") == 0 && strstr(text, "stale 0") && !strstr(text, "anomaly")
    );
    missing_adopt = 1;
    missing_reset = 0;
    attest("");
}

/* ---- the scan: the same list without a hook ---- */
static int pos_calls;

static int f_no_actor_pos(uint64_t actor, float *xyz) {
    (void)actor;
    (void)xyz;
    pos_calls++;
    return 0;
}

static void moved(int i, float x, float y, float z) {
    const float to[3] = {x, y, z};
    memcpy(actor_mem[i] + ACTOR_POS, to, sizeof to);
}

static int hooks_in(void) {
    int n = 0;
    for (int i = 0; i < P_COUNT; i++) {
        n += hooked[i] != NULL;
    }
    return n;
}

static void scan_setup(int with_spawn) {
    char scan_p[17], spawn[17], lines[96];
    word_changed = 2; /* the lifecycle's names left out */
    missing_scan = missing_adopt = 0;
    attest("");
    binding_install();
    print_shown("scan", scan_p);
    print_shown("spawn", spawn);
    snprintf(
        lines,
        sizeof lines,
        "verified scan %s\n%s%s\n",
        scan_p,
        with_spawn ? "verified spawn " : "",
        with_spawn ? spawn : ""
    );
    attest(lines);
    binding_install();
}

static void scan_end(void) {
    word_changed = 0;
    missing_scan = missing_adopt = 1;
    attest("");
}

static uint64_t id_near(const char *type_xyz) {
    list(INFINITY, "");
    return id_at(type_xyz);
}

static void test_scan(void) {
    float p[3];
    fresh_world();
    game_had(1, "Test_Wood", 3, 0, 0);
    game_had(2, "Test_Wood", 1, 0, 0);
    game_had(3, "Test_Wood", 0, 0, 40);
    game_had(4, "Test_Rock", 2, 0, 0);
    word_changed = 2;
    missing_scan = missing_adopt = 0;
    attest("");
    binding_install();
    check(
        "the scan in trial: counts, claims nothing, no hook",
        PROXY.info() == 0 && list(INFINITY, "") == -1 && hooks_in() == 0
            && strstr(ask("entity_source"), "scan in (trial), no hooks: whole 1 torn 0 busy 0, objects 4")
    );
    sdk_table.actor_pos = f_no_actor_pos;
    pos_calls = 0;
    scan_setup(0);
    frames(2);
    check(
        "attested: LIFECYCLE and ADOPTED, never FROM_START; still no hook",
        PROXY.info() == (ENTITY_SOURCE_LIFECYCLE | ENTITY_SOURCE_ADOPTED) && hooks_in() == 0
    );
    check(
        "already there, one name thrice: each its own entity, nearest first, honest: partial",
        list(INFINITY, "Test_Wood") == 3 && head_is("partial") && strstr(text, "[adopted-unverified]")
            && id_on(1) != id_on(2) && id_on(2) != id_on(3)
            && strstr(text, " Test_Wood 1.00 0.00 0.00 1.00\n") < strstr(text, " Test_Wood 3.00 0.00 0.00 3.00\n")
    );
    check("within a radius", list(5, "Test_Wood") == 2 && strstr(text, "listed 2 outside 1 stale 0 inactive 0"));
    const uint64_t near = id_near(" Test_Wood 1.00 0.00 0.00 "), rock = id_near(" Test_Rock 2.00 ");
    moved(2, 1.5F, 0.5F, 0);
    frames(SCAN_EVERY + 1);
    check("moved: the same id, its place now", sdk_table.entity_pos(near, p) && p[0] == 1.5F && p[1] == 0.5F);
    game_had(5, "Test_Wood", 1.5F, 0.5F, 0); /* one more of the name, at the very same place */
    frames(SCAN_EVERY + 1);
    check(
        "another of the name on the same spot: one more, not mixed up",
        list(5, "Test_Wood") == 3 && id_near(" Test_Rock 2.00 ") == rock
    );
    game_freed(2);
    game_freed(3);
    frames(SCAN_EVERY + 1);
    check(
        "deleted: gone within a scan, no stale entry",
        list(INFINITY, "Test_Wood") == 2 && !sdk_table.entity_pos(near, p) && strstr(text, "stale 0")
    );
    const uint64_t was = id_near(" Test_Wood 3.00 ");
    game_freed(1);
    game_had(1, "Test_Wood", 3, 0, 0); /* at once another at the same address, place, name and class */
    frames(SCAN_EVERY + 1);
    const uint64_t now = id_near(" Test_Wood 3.00 ");
    check(
        "its memory used again: a new entity, the old id never",
        was && now && was != now && !sdk_table.entity_pos(was, p) && strstr(ask("entity_source"), "reused 1 ")
    );
    game_deactivated(1);
    frames(SCAN_EVERY + 1);
    check(
        "out of the world, still made: inactive, not listed",
        list(INFINITY, "Test_Wood") == 1 && strstr(text, "inactive 1")
    );
    game_active(1);
    frames(SCAN_EVERY + 1);
    check("back in it: the same entity", id_near(" Test_Wood 3.00 ") == now && strstr(ask("entity_source"), "back 1 "));
    for (int i = 1; i < 6; i++) {
        game_freed(i);
    }
    game_had(6, "Test_Wood", 900, 0, 0);
    frames(SCAN_EVERY + 1);
    check(
        "an area change: only what is there now",
        list(INFINITY, "") == 1 && strstr(text, " Test_Wood 900.00 ") && strstr(text, "stale 0 inactive 0")
    );
    check("no game function asked for a place", pos_calls == 0);
    game_freed(6);
    sdk_table.actor_pos = f_actor_pos;
    scan_end();
}

static void test_scan_guards(void) {
    fresh_world();
    game_had(1, "Test_Wood", 1, 0, 0);
    game_had(2, "Test_Wood", 2, 0, 0);
    scan_setup(0);
    frames(2);
    const uint64_t next = rd64(node_of(2) + 8);
    wr64(node_of(2) + 8, 0x10); /* a link into nowhere */
    frames(SCAN_EVERY + 3);
    check(
        "a torn list: the scan thrown away whole, the last good one stands",
        list(INFINITY, "") == 2 && scan_counts.torn > 0
    );
    frames(SCAN_OLD + SCAN_EVERY);
    check(
        "torn for long: no old place given, said stale",
        list(INFINITY, "") == 0 && strstr(text, "stale 2") && strstr(text, "stale]")
    );
    wr64(node_of(2) + 8, node_of(2)); /* a ring that never gets back */
    frames(3);
    check("a ring: ends, thrown away", list(INFINITY, "") == 0);
    wr64(node_of(2) + 8, next);
    frames(2);
    check("whole again: both, at once", list(INFINITY, "") == 2 && strstr(text, "stale 0"));
    wr32(mgr_addr() + 0x424, 4);
    const uint64_t whole = scan_counts.whole;
    frames(20);
    check("the manager at work: not read", scan_counts.whole == whole);
    wr32(mgr_addr() + 0x424, 2);
    wr32(mgr_addr() + 0x78, 3);
    frames(20);
    check("its count not what is linked: thrown away", scan_counts.whole == whole);
    wr32(mgr_addr() + 0x78, 2);
    wr32(addr(1) + ACTOR_STEP, 6); /* leaving on another thread, still linked */
    frames(20);
    check("one in it not in an in-world state: thrown away", scan_counts.whole == whole);
    wr32(addr(1) + ACTOR_STEP, 4);
    frames(2);
    mgr_slot = 0; /* no manager (the game going down) */
    frames(20);
    mgr_slot = mgr_addr();
    frames(2);
    check("no manager for a while: nothing read, then on", list(INFINITY, "") == 2);
    game_freed(1);
    game_freed(2);
    word_changed = 2 | 256;
    binding_install();
    check("the position elsewhere in another game: the scan out", !strstr(ask("entity_source"), "scan in"));
    word_changed = 0;
    missing_reset = 1;
    binding_install();
    check(
        "with the lifecycle's names: its hooks, not the scan too",
        hooks_in() == 2 && !strstr(ask("entity_source"), "scan in")
    );
    missing_reset = 0;
    scan_end();
}

static void test_scan_with_spawns(void) {
    fresh_world();
    game_had(1, "Test_Wood", 2, 1, 2); /* one there before, on a's very spot */
    scan_setup(1);
    frames(2);
    const uint64_t old = id_near(" Test_Wood 2.00 ");
    stay_outside = 1;
    const int a = sdk_table.actor_spawn_track("Test_Wood", (const float[3]){2, 1, 2});
    const uint64_t ha = last_handle;
    const int b = sdk_table.actor_spawn_track("Test_Wood", (const float[3]){0, 1, 2});
    const uint64_t hb = last_handle;
    game_made(3, "Test_Wood", 0, 1, 2);
    game_publish(hb, 3);
    game_made(2, "Test_Wood", 2, 1, 2);
    game_publish(ha, 2);
    frames(2);
    unsigned long long ea = 0, eb = 0;
    check(
        "two spawns beside the scan: both materialized at once, not at the next scan",
        state_of(a) == SPAWN_STATE_MATERIALIZED && sscanf(text, "materialized %llu", &ea) == 1
            && state_of(b) == SPAWN_STATE_MATERIALIZED && sscanf(text, "materialized %llu", &eb) == 1
    );
    check("each with its own entity, none the old one", ea && eb && ea != eb && ea != old && eb != old);
    frames(SCAN_EVERY + 1);
    check(
        "the scan finds the same entities, no doubles",
        list(INFINITY, "Test_Wood") == 3 && !strstr(text, "anomaly") && id_near(" Test_Wood 0.00 1.00 2.00 ") == eb
    );
    stay_outside = 0;
    game_freed(1);
    game_freed(2);
    game_freed(3);
    scan_end();
}

int main(void) {
    zn_host = &HOST;
    snprintf(attest_path, sizeof attest_path, "/tmp/entity_source_test.%d.txt", (int)getpid());
    creator_global = creator_object;
    mgr_reset();
    sdk_table.actor_name = f_actor_name;
    sdk_table.actor_pos = f_actor_pos;
    sdk_table.player_pos = f_player_pos;
    sdk_table.entity_list = sdk_entity_list;
    sdk_table.entity_pos = sdk_entity_pos;
    sdk_table.entity_name = sdk_entity_name;
    sdk_table.actor_spawn_track = sdk_actor_spawn_track;
    sdk_table.actor_spawn_state = sdk_actor_spawn_state;
    check("the SDK's entities in: entity_feed provided", entities_init(&HOST) && sdk_feed);
    test_out_without_places();
    test_spawn_trial_without_lifecycle();
    test_trial();
    test_attestation_bound_to_places();
    test_lifecycle_through_sdk();
    test_spawns();
    test_off_thread();
    test_trial_spawn();
    test_lifecycle_words();
    test_partial_without_reset();
    test_spawn_alone();
    test_made_outside();
    test_missed_deletion();
    test_adopt_existing();
    test_adopt_guards();
    test_adopt_races();
    test_scan();
    test_scan_guards();
    test_scan_with_spawns();
    unlink(attest_path);
    printf("%s (%d failed)\n", failures ? "FAILED" : "all passed", failures);
    return failures != 0;
}
