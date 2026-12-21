/* The entity binding: the surface "entity_source" (include/zonai/entity_feed.h) from the game's own actor lifecycle,
   for the SDK's entity.list and tracked spawns (src/sdk/entities.c). Read only, plus the game's own spawn request (as
   actor.spawn_awake makes it: src/sdk/spawn.h's block and checks). Optional: its build, names and isolated trial are
   optional/entities/README.md; the ordinary build and install do not contain it.

   Its places, by name (optional/entities/names.txt, each with its word, added to the session's names.txt only;
   static evidence for 1.4.3 in optional/entities/README.md):
   - actor_lifecycle_created (main+0x54ce7c in 1.4.3): in the actor manager's step (main+0x54cb00), right after the
     only store of state 3 ("made": the actor's init, vtable +0xa0, succeeded) to the actor's step state (+0x24):
     x19 the actor
   - actor_lifecycle_destroyed (main+0x552ccc in 1.4.3): in the delete request (main+0x552bb4, called only from that
     step), the only store of 7 to the step state, after the actor is on the manager's to-delete list and before the
     manager finalizes (7, 8, 9) and hands it to its deleter (10): x19 the actor, still live
   - actor_lifecycle_reset: an instruction at a load's start, before its actors are made. NOT KNOWN: optional. Without
     it the lifecycle can be in and claimed, but FROM_START never is, so entity.list says "partial [attached-late]"
     (actors made before the binding was in are not seen)
     (hooks before an instruction, ZN_HOOK; the words around created and destroyed are checked, LIFE_WORDS)
   - actor_handle_publish (main+0x54cebc in 1.4.3, optional/entities/README.md has the evidence): read, never hooked.
   There the game's actor step stores a made actor into its request's handle, str x19, [x25, #0x8], then sets the
   handle's state to 3; its words are checked (HANDLE_*'s sites) before the spawn part is in.
   - actor_request_create and g_actor_creator (already there: actor.spawn's)
   - g_actor_mgr (already there), actor_mgr_list_walk, actor_mgr_node_offset_store, actor_mgr_list_insert (read,
     never hooked; their words and neighbours checked): the manager's "in world" list, a circular doubly linked list
     whose sentinel is mgr+0x68 (next at +0x70), count +0x78, the node inside the actor at the offset mgr+0x7c holds
     (0x188), node +0 prev, +8 next. An actor is in it exactly while its step state is 4 or 5 (in at 3->4 and 6->4,
     out at ->6 and in the delete request before actor_lifecycle_destroyed). Adoption: the actors already there when
     the binding came, walked read only and fault-safe on the game's thread (never the game's lock), each checked under
     this file's lock (still linked both ways, step state 4 or 5, named) and fed with created(); walked again every
     ADOPT_EVERY frames for the actors that came back from state 6 or finished state 3. Actors in state 3 or 6 at the
     walk are not in it: ENTITY_SOURCE_ADOPTED, never FROM_START (entity.list "partial [adopted-unverified]").

   A spawn's completion is its own handle, polled: actor_request_create takes a handle from the game's pool into the
   caller's slot (state 2, pending, before it returns) and the game publishes the made actor into that very handle
   (state 3, the actor at +8, the actor's +0x1b8 back to the handle). The binding reads it each frame on the game's
   thread (fault-safe reads). Made is not in the world yet: an actor made for a handle does not enter it by itself (its
   init, main+0x630ac4, leaves that to the handle's holder; seen in the game: step state 3 for good, never drawn nor
   falling, there after a warp). So once it is made with the asked name, actor_handle_take lets that very actor go, as
   the game's own holders do: activated, unlinked, nothing deleted, the handle the game's again (never read after).
   spawn_done(ticket, actor, xyz) is sent once this actor (its id and first word the same) is in the world (step state
   4 or 5; xyz its position read then).
   A handle that leaves pending any other way (the pool's other states) was not seen made: no completion is sent (the
   SDK's deadline ends it as a timeout; "given up" is never inferred). The handle is never released: the game's
   release (actor_handle_release) of a made or pending handle asks for its actor's deletion. A request whose binding is
   reloaded, or that is made after its deadline, is followed no more: its actor stays outside the world.

   Two stages. Trial: the places installed, every event counted (tools/zn entity_source), nothing claimed: info() 0,
   so the SDK answers "unavailable". Verified: <data>/zonai/entity_source.txt has "verified lifecycle <print>" (and
   "verified spawn <print>"), the print the trial shows for these very places and their words; a moved place or another
   game's word makes another print and the binding is in trial again. The lines are a person's, written once the
   trial's checks held; nothing here writes them. The spawn part can be in (its trial) without the lifecycle; the
   SDK's tracked spawns need only the spawn part claimed (materialized with an entity id once the lifecycle is too).

   Truth: created() only with a name (unnamed: lost, FROM_START off till the next reset), destroyed() only for an
   actor fed (one never made, its step state still below 3 when its deletion came, is counted "unmade", no loss: its
   init failed, it was never an entity), pos() only for one fed and live: its step state read first (fault-safe) and
   3 to 6 (a state of 7 or more, or unreadable, is a deletion this binding missed: no position, the slot "suspect",
   destroyed() sent at the next frame, counted missed, FROM_START lost); a spawn's spawn_done() only from the handle
   its own request got, read made with the back link and the name agreeing; a handle twice in flight trusted for
   neither (the SDK's deadline ends both; the spawn claim withdrawn till the library is installed again), no handle:
   none. The feed is never called with this file's lock held (the SDK's frame holds its own when it calls pos()). */
#include "sdk/spawn.h"
#include <zonai/entity_feed.h>
#include <zonai/game.h>
#include <zonai/sdk.h>
#include <zonai/zonai.h>

#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>

enum {
    LIVE = 8192, /* actors followed at once: a power of two (open addressing, at most 3/4 full) */
    LIVE_MAX = LIVE / 4 * 3,
    FLIGHT = 64,                                /* spawn requests in flight */
    FLIGHT_FRAMES = ENTITY_SPAWN_DEADLINE + 60, /* then forgotten: the SDK has timed it out */
    ANSWER_LINE = 96,
};

/* the game's actor handle (a pool entry of 0x30: main+0x59a6e0 takes one, main+0xbaa530 makes the pool), as the
   actor step publishes a made actor into it (main+0x54ce78..0x54cef4); each word checked at actor_handle_publish */
enum {
    HANDLE_STATE = 0x0,   /* u32, its low 16 bits the state (and w8, w8, #0xffff @actor_handle_publish-0x24) */
    HANDLE_ACTOR = 0x8,   /* the made actor (str x19, [x25, #0x8] @actor_handle_publish) */
    ACTOR_HANDLE = 0x1b8, /* the actor's own handle (ldr x25, [x19, #0x1b8] @actor_handle_publish-0x44) */
    HANDLE_PENDING = 2,   /* taken for a request (main+0x59a7b8), and again after a delete (main+0x2ae4f2c) */
    HANDLE_MADE = 3,      /* its actor made (orr w9, w9, #0x3 @actor_handle_publish+0x18) */
    HANDLE_STATE_MASK = 0xffff,
};

/* the words at actor_handle_publish (1.4.3's): main+0x54ce78, 0x54ce98, 0x54cebc, 0x54ced4 */
static const struct {
    int delta;
    uint32_t word;
} PUBLISH_WORDS[] = {
    {-0x44, 0xf940de79}, /* ldr x25, [x19, #0x1b8] */
    {-0x24, 0x12003d08}, /* and w8, w8, #0xffff */
    {0, 0xf9000733},     /* str x19, [x25, #0x8] */
    {0x18, 0x32000529},  /* orr w9, w9, #0x3 */
};

/* the lifecycle's places (1.4.3's): the actor in x19 at both, its step state a u32 at +0x24 */
enum {
    LIFE_ACTOR_REG = 19,
    ACTOR_ID = 0x10,   /* u32, the manager's counter: another actor at the same address has another */
    ACTOR_STEP = 0x24, /* ldr w8, [x21, #0x24]! @main+0x54cb44 (x21 = the actor, then its step state) */
    STEP_MADE = 3,     /* stored by stxr w9, w8, [x21] @actor_lifecycle_created-0xc */
    STEP_DELETING = 7, /* stored at actor_lifecycle_destroyed; 7..11 the manager's deletion (main+0x552bb4) */
};

typedef struct {
    int delta;
    uint32_t word;
} SiteWord;

/* actor_handle_take (main+0x89fe48): (void **slot, int activate, const void *ctx) -> the actor. The game's own way for
   a handle's holder to let its actor go: *slot in state 3 only, the actor activated (the request an actor made without
   a handle posts by itself) and unlinked from the handle, *slot cleared; nothing deleted */
static const SiteWord TAKE_WORDS[] = {
    {0x10, 0xf9400000}, /* ldr x0, [x0] */
    {0x20, 0x71000d1f}, /* cmp w8, #0x3 */
    {0x28, 0x12000021}, /* and w1, w1, #0x1 */
    {0x2c, 0x97f1b612}, /* bl main+0x50d6bc */
    {0x30, 0xf900027f}, /* str xzr, [x19] */
};

/* the words around actor_lifecycle_created (main+0x54ce68..0x54ce78; the site's own word is checked by its name). The
   last is actor_handle_publish-0x44 too: the same step, read by both */
static const SiteWord CREATED_WORDS[] = {
    {-0x14, 0x52800068}, /* mov w8, #0x3 */
    {-0x10, 0x885f7ebf}, /* ldxr wzr, [x21] */
    {-0xc, 0x88097ea8},  /* stxr w9, w8, [x21]: the step state 2 -> 3 */
    {-0x8, 0x35ffffc9},  /* cbnz w9, (the ldxr) */
    {-0x4, 0xf940de79},  /* ldr x25, [x19, #0x1b8]: x19 the actor */
};

/* the words around actor_lifecycle_destroyed (main+0x552cc8, 0x552cd0) */
static const SiteWord DESTROYED_WORDS[] = {
    {-0x4, 0x528000e8}, /* mov w8, #0x7 (the site: str w8, [x19, #0x24]) */
    {0x4, 0xf940de60},  /* ldr x0, [x19, #0x1b8]: x19 the actor */
};

/* the manager's "in world" list (states 4 and 5), as the game's own walk at actor_mgr_list_walk reads it */
enum {
    MGR_LIST = 0x68,       /* sentinel: +0 prev, +8 next (add x8, x22, #0x68 @actor_mgr_list_walk+4) */
    MGR_LIST_FIRST = 0x70, /* the sentinel's next (ldr x9, [x22, #0x70] @actor_mgr_list_walk) */
    MGR_LIST_COUNT = 0x78, /* s32 (str w8, [x24, #0x78] @actor_mgr_list_insert+0x18) */
    MGR_PHASE = 0x424,     /* low byte: 3 finalizing deletes, 4 draining the step queue; others are no reason to wait */
    PHASE_FINALIZING = 3,
    PHASE_DRAINING = 4,
    MGR_NODE_OFFSET = 0x7c, /* s32, the node's place in the actor (ldrsw x23, [x22, #0x7c] @actor_mgr_list_walk+0x10) */
    NODE_OFFSET = 0x188,    /* mov w8, #0x188 @actor_mgr_node_offset_store-8 */
    NODE_PREV = 0x0,
    NODE_NEXT = 0x8,
    STEP_IN_WORLD = 4, /* in the list: 4 and 5 */
    STEP_CALC_STOPPED = 5,
    ADOPT_EVERY = 30, /* frames between walks */
    WALK_SLACK = 64,  /* nodes past the count a walk may meet (made meanwhile) */
};

/* the words at and around the list's places (1.4.3's) */
static const SiteWord WALK_WORDS[] = {
    {-0x4, 0x941ab6d0}, /* bl (the manager's mutex locked) */
    {0x0, 0xf9403ac9},  /* ldr x9, [x22, #0x70]: the first */
    {0x4, 0x9101a2c8},  /* add x8, x22, #0x68: the sentinel */
    {0x10, 0xb9807ed7}, /* ldrsw x23, [x22, #0x7c]: the node's offset */
};
static const SiteWord NODE_OFFSET_WORDS[] = {
    {-0x8, 0x52803108}, /* mov w8, #0x188 */
    {0x0, 0xb9007e68},  /* str w8, [x19, #0x7c] */
};
static const SiteWord INSERT_WORDS[] = {
    {-0x88, 0xb9002668}, /* str w8, [x19, #0x24]: the step state 4 (w8 = 4 @-0x90) */
    {-0x14, 0xb9807f09}, /* ldrsw x9, [x24, #0x7c] */
    {-0x8, 0xf9403b08},  /* ldr x8, [x24, #0x70] */
    {-0x4, 0xf9003b09},  /* str x9, [x24, #0x70]: the new first */
    {0x0, 0xa900212a},   /* stp x10, x8, [x9]: its prev the sentinel, its next the old first */
    {0x18, 0xb9007b08},  /* str w8, [x24, #0x78]: count + 1 */
};

enum {
    SLOT_EMPTY,
    SLOT_FED,      /* created() sent */
    SLOT_UNFED,    /* seen made, not sent (trial, or no name) */
    SLOT_SUSPECT,  /* fed, then read not live (a deletion missed): destroyed() at the next frame */
    SLOT_ADOPTING, /* adopted from the list, its created() being sent (not under this file's lock) */
    SLOT_DOOMED,   /* its deletion came while adopting: destroyed() sent by the adopter after its created() */
};

typedef struct {
    uint64_t actor;
    uint64_t vtable; /* its first word when it was made or adopted: another means its memory is another object's */
    int state;
} Slot;

typedef struct {
    uint64_t handle, ticket, frame; /* ticket 0: poisoned (its handle was two requests'): its completion is no one's */
    char name[SDK_NAME];            /* asked for: the made actor's must be this */
    uint64_t actor, vtable;         /* once taken out of its handle (handle 0 then): the actor waited for */
    uint32_t id;                    /* its ACTOR_ID */
} Flight;

typedef struct {
    uint64_t created, unnamed, twice, destroyed, destroyed_unknown, unknown_since_reset, resets, overflow, off_thread;
    uint64_t unmade; /* deletions of actors never made (step state below 3): not entities, no loss */
    uint64_t missed; /* fed actors found not live by pos() (no destroyed seen): dropped, a loss */
    uint64_t walks, walk_torn, walk_busy, walk_bad_offset, adopted, adopt_rejected, doomed;
    int list_count, list_seen, list_known, list_new; /* the last complete walk's */
    uint64_t requests, refused, no_handle, collisions, made, left, mismatch, unreadable, expired;
    uint64_t taken, outside, gone; /* let out of the handle; of those: never in the world in time, deleted before it */
    uint64_t left_state[16];       /* the state a handle left pending for, unseen made (15: any other) */
} Counts;

/* the trial spawn's outcome (tools/zn entity_source spawn ...) */
typedef struct {
    int asked, taken;
    uint32_t err;
    uint64_t handle, ticket, frame, taken_frame, done_frame, actor;
    char name[SDK_NAME], actor_name[SDK_NAME];
    float xyz[3];
} Trial;

/* AAPCS64's stack arguments are 8-byte slots: actor_request_create's as 64 bits (src/sdk/world.c's) */
#define ACTOR_REQUEST_CREATE_PARAMS \
    (uint64_t creator,              \
     const char **name,             \
     void *arg,                     \
     void **handle,                 \
     uint64_t priority,             \
     uint64_t res,                  \
     uint64_t info,                 \
     uint64_t x7,                   \
     uint64_t flag,                 \
     uint32_t *err,                 \
     void **res_out)
#define PLACES(X, F)                                               \
    X(g_actor_creator)                                             \
    F(actor_request_create, uint64_t, ACTOR_REQUEST_CREATE_PARAMS) \
    F(actor_handle_take, uint64_t, (void **slot, uint64_t activate, const void *ctx))
ZN_PLACES(places, PLACES)
#define MGR_PLACES(X, F) X(g_actor_mgr)
ZN_PLACES(mgr_places, MGR_PLACES)

static void at_created(ZNContext *c);
static void at_destroyed(ZNContext *c);
static void at_reset(ZNContext *c);

static const ZNSite LIFECYCLE[] = {
    ZN_HOOK("actor_lifecycle_created", at_created),
    ZN_HOOK("actor_lifecycle_destroyed", at_destroyed),
};

/* not known: in only once data/names.txt has it (and its trial shows it) */
static const ZNSite RESET[] = {
    ZN_HOOK("actor_lifecycle_reset", at_reset),
};

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static Slot live[LIVE];
static int live_n;
static Flight flights[FLIGHT];
static int last_phase = -1; /* the manager's phase byte as last read (told by entity_source) */
static Counts counts;
static Trial trial;
static int lifecycle_in, spawn_in, reset_in;  /* the places installed */
static int adopt_in;                          /* the list's places and words this game's */
static int walked;                            /* a complete walk this generation (lifecycle verified) */
static uint64_t last_walk;                    /* its frame */
static int lifecycle_ok, spawn_ok;            /* attested for these places */
static int spawn_withdrawn;                   /* a handle was two requests' */
static uint64_t lifecycle_print, spawn_print; /* the places' and words' print */
static int scan_in, scan_ok;                  /* the list read without a hook (scan.h), attested */
static uint64_t scan_print;
static int saw_reset, lost; /* since this generation's install; since the last reset */
static uint64_t frame;
static pthread_t game_thread;
static int game_thread_known;
static uint64_t own_ticket;
static uint64_t *next_ticket = &own_ticket; /* kept across reloads: a new generation's tickets are new to the SDK */
static const EntityFeed *feed;
static const SDK *sdk;

/* ---- the live set: open addressing, deletion by backward shift (no tombstones) ---- */
static size_t home(uint64_t actor) {
    return (size_t)((actor >> 4) * 0x9e3779b97f4a7c15ULL >> 51) & (LIVE - 1); /* 13 bits */
}

static Slot *slot_of(uint64_t actor) {
    for (size_t i = home(actor), n = 0; n < LIVE; i = (i + 1) & (LIVE - 1), n++) {
        if (live[i].state == SLOT_EMPTY) {
            return NULL;
        }
        if (live[i].actor == actor) {
            return &live[i];
        }
    }
    return NULL;
}

/* a new slot for actor (not in the set): NULL when full */
static Slot *slot_add(uint64_t actor) {
    if (live_n >= LIVE_MAX) {
        return NULL;
    }
    size_t i = home(actor);
    while (live[i].state != SLOT_EMPTY) {
        i = (i + 1) & (LIVE - 1);
    }
    live_n++;
    live[i].actor = actor;
    live[i].vtable = game_u64(actor);
    return &live[i];
}

static void slot_drop(Slot *s) {
    size_t i = (size_t)(s - live);
    for (size_t j = (i + 1) & (LIVE - 1); live[j].state != SLOT_EMPTY; j = (j + 1) & (LIVE - 1)) {
        const size_t k = home(live[j].actor);
        const int stays = i <= j ? (i < k && k <= j) : (i < k || k <= j);
        if (!stays) {
            live[i] = live[j];
            i = j;
        }
    }
    live[i] = (Slot){0};
    live_n--;
}

/* ---- the binding's state, read by the SDK ---- */
static int on_game_thread(void) {
    return game_thread_known && pthread_equal(pthread_self(), game_thread);
}

static void note_thread(void) {
    if (!on_game_thread()) {
        counts.off_thread++;
        lost = 1; /* the contract's order (the game's thread) not kept: not known complete */
    }
}

static int scan_pos(uint64_t actor, float *xyz);
static int scanned; /* a whole scan this generation */

static int src_info(void) {
    int bits = 0;
    ZN_LOCKED(&lock) {
        if (lifecycle_in && lifecycle_ok) {
            bits = ENTITY_SOURCE_LIFECYCLE | (saw_reset && !lost ? ENTITY_SOURCE_FROM_START : 0)
                 | (walked ? ENTITY_SOURCE_ADOPTED : 0);
        }
        if (scan_in && scan_ok) {
            bits = ENTITY_SOURCE_LIFECYCLE | (scanned ? ENTITY_SOURCE_ADOPTED : 0);
        }
        bits |= spawn_in && spawn_ok ? ENTITY_SOURCE_SPAWN : 0; /* the spawn part stands alone */
    }
    return bits;
}

/* a fed actor still the one made (its first word as then) and live (made, no deletion begun), read fault-safe: 1 */
static int step_live(uint64_t actor, uint64_t vtable) {
    uint32_t step = 0;
    return vtable && game_u64(actor) == vtable && game_read32(actor + ACTOR_STEP, &step) && step >= STEP_MADE
        && step < STEP_DELETING;
}

/* in the world: on the manager's list exactly in these two step states (fault-safe): 1 */
static int in_world(uint64_t actor) {
    uint32_t step = 0;
    return game_read32(actor + ACTOR_STEP, &step) && (step == STEP_IN_WORLD || step == STEP_CALC_STOPPED);
}

static int src_pos(uint64_t actor, float *xyz) {
    if (scan_in) {
        return scan_ok ? scan_pos(actor, xyz) : 0;
    }
    int fed = 0;
    uint64_t vtable = 0;
    ZN_LOCKED(&lock) {
        const Slot *s = lifecycle_ok ? slot_of(actor) : NULL;
        fed = s && s->state == SLOT_FED;
        vtable = s ? s->vtable : 0;
    }
    if (!fed || !on_game_thread()) {
        return 0;
    }
    if (!step_live(actor, vtable)) {
        ZN_LOCKED(&lock) { /* its deletion missed: never read again, destroyed() at the next frame (not from here) */
            Slot *s = slot_of(actor);
            if (s && s->state == SLOT_FED) {
                s->state = SLOT_SUSPECT;
            }
        }
        return 0;
    }
    if (!sdk->actor_pos(actor, xyz)) { /* QueryActorGetPosition, between its two calls */
        return 0;
    }
    return in_world(actor) ? ENTITY_POS_WORLD : ENTITY_POS_INACTIVE;
}

/* actor_request_create from the game's thread: 1 when the game took it (its handle and error in t), 0 when it refused,
   -1 when it was not asked (off the game's thread, a place missing, actor.spawn_awake's checks) */
static int request(const char *name, const float *xyz, uint64_t *ticket, Trial *t) {
    uint8_t arg[CREATE_ARG];
    float player[3];
    void *handle = NULL;
    const uint64_t creator = game_global(places.at.g_actor_creator);
    /* actor.spawn_awake's checks and block (src/sdk/spawn.h): a nonempty ID, 0.5 to 5 m from the player, awake */
    if (!places.actor_request_create || !creator || !spawn_name(name) || !xyz || !on_game_thread()
        || !sdk->player_pos(player) || !spawn_arg(arg, xyz, player)) {
        return -1;
    }
    ZN_LOCKED(&lock) {
        *ticket = ++*next_ticket;
        counts.requests++;
    }
    uint32_t err = 0;
    /* handle: the game's pool entry for this request, written before the call returns (0 when it took none) */
    const int taken =
        (int)(places.actor_request_create(creator, &name, arg, &handle, PRIORITY, 0, 0, 0, 0, &err, NULL) & 1);
    ZN_LOCKED(&lock) {
        t->taken = taken;
        t->err = err;
        t->handle = (uint64_t)(uintptr_t)handle;
        if (!taken) {
            counts.refused++;
        } else if (!handle) {
            counts.no_handle++; /* nothing to know its completion by: none sent, the SDK's deadline ends it */
        } else {
            Flight *f = NULL, *same = NULL;
            for (int i = 0; i < FLIGHT; i++) {
                same = flights[i].handle == t->handle ? &flights[i] : same;
                f = !f && !flights[i].handle && !flights[i].actor ? &flights[i] : f;
            }
            if (same) {
                /* two requests in flight, one handle (the first's freed unseen and taken again): neither one's
                   completion is known: the spawn claim is withdrawn for this generation */
                counts.collisions++;
                same->ticket = 0;
                spawn_withdrawn = spawn_ok;
                spawn_ok = 0;
            } else if (f) {
                *f = (Flight){.handle = t->handle, .ticket = *ticket, .frame = frame};
                snprintf(f->name, sizeof f->name, "%s", name);
            } else {
                counts.expired++; /* FLIGHT in flight: this one's completion not followed */
            }
        }
    }
    return taken;
}

static int src_submit(const char *name, const float *xyz, uint64_t *ticket) {
    Trial t = {0};
    return spawn_in && spawn_ok && ticket ? request(name, xyz, ticket, &t) : -1;
}

static const EntitySource SOURCE = {src_info, src_pos, src_submit};

/* ---- the game's events (its places' hooks) ---- */
static void at_created(ZNContext *c) {
    const uint64_t actor = c->x[LIFE_ACTOR_REG];
    char name[SDK_NAME] = "";
    const int named = actor && sdk->actor_name(actor, name) && strlen(name) < SDK_NAME;
    int was_fed = 0, fed = 0;
    ZN_LOCKED(&lock) {
        note_thread();
        counts.created++;
        Slot *s = actor ? slot_of(actor) : NULL;
        if (s) {
            counts.twice++; /* its deletion never seen: that one ends here, and a deletion was missed */
            lost = 1;
            was_fed = s->state == SLOT_FED || s->state == SLOT_SUSPECT || s->state == SLOT_ADOPTING
                   || s->state == SLOT_DOOMED;
            slot_drop(s);
        }
        s = actor ? slot_add(actor) : NULL;
        if (actor && !s) {
            counts.overflow++;
            lost = 1;
        }
        if (!s) {
            break;
        }
        counts.unnamed += !named;
        lost |= !named;
        s->state = named && lifecycle_ok ? SLOT_FED : SLOT_UNFED;
        fed = s->state == SLOT_FED;
    }
    if (was_fed) {
        feed->destroyed(actor);
    }
    if (fed) {
        feed->created(actor, name);
    }
}

static void at_destroyed(ZNContext *c) {
    const uint64_t actor = c->x[LIFE_ACTOR_REG];
    uint32_t step = 0; /* before the site's store of 7: the state it had */
    const int unmade = actor && game_read32(actor + ACTOR_STEP, &step) && step < STEP_MADE;
    int send = 0;
    ZN_LOCKED(&lock) {
        note_thread();
        counts.destroyed++;
        Slot *s = actor ? slot_of(actor) : NULL;
        if (!s && unmade) {
            counts.unmade++; /* its init never succeeded: never an entity, nothing missed */
            break;
        }
        if (!s) {
            counts.destroyed_unknown++; /* made before the binding was in, or a broken lifecycle */
            counts.unknown_since_reset += (uint64_t)saw_reset;
            lost |= saw_reset; /* after a reset every actor's making was to be seen: one was missed */
            break;
        }
        if (s->state == SLOT_ADOPTING || s->state == SLOT_DOOMED) {
            s->state = SLOT_DOOMED; /* its created() is being sent: the adopter sends destroyed() after it */
            break;
        }
        send = s->state == SLOT_FED || s->state == SLOT_SUSPECT;
        slot_drop(s);
    }
    if (send) {
        feed->destroyed(actor);
    }
}

static void at_reset(ZNContext *c) {
    (void)c;
    ZN_LOCKED(&lock) {
        note_thread();
        counts.resets++;
        memset(live, 0, sizeof live);
        memset(flights, 0, sizeof flights);
        live_n = 0;
        saw_reset = 1;
        lost = !on_game_thread();
    }
    if (lifecycle_ok) {
        feed->reset();
    }
}

/* ---- the actor manager ---- */
static uint64_t actor_mgr(void) {
    return mgr_places.at.g_actor_mgr ? game_u64(game_global(mgr_places.at.g_actor_mgr)) : 0;
}

/* the manager deleting or stepping its actors now (or its phase not read): 1 */
static int mgr_busy(uint64_t mgr) {
    uint32_t phase = 0;
    if (!game_read32(mgr + MGR_PHASE, &phase)) {
        return 1;
    }
    phase &= 0xff;
    last_phase = (int)phase;
    return phase == PHASE_FINALIZING || phase == PHASE_DRAINING;
}

/* ---- a request's own handle, read (written only by the game's own functions) ---- */
enum {
    POLL_PENDING,    /* still pending: read again next frame */
    POLL_READY,      /* made: *actor its actor, back link and name agreeing: to be taken out of the handle */
    POLL_WAITING,    /* taken out, not in the world yet: read again next frame */
    POLL_MADE,       /* taken out and in the world */
    POLL_GONE,       /* taken out, then deleted before it was in the world */
    POLL_LEFT,       /* left pending for another state, unseen made (*state that one) */
    POLL_MISMATCH,   /* made, but its actor's back link or name is not this request's */
    POLL_UNREADABLE, /* the handle or the actor could not be read */
};

static int poll_handle(uint64_t handle, const char *want, uint64_t *actor, uint32_t *state) {
    uint32_t word = 0, again = 0;
    char name[SDK_NAME] = "";
    if (!game_read32(handle + HANDLE_STATE, &word)) {
        return POLL_UNREADABLE;
    }
    *state = word & HANDLE_STATE_MASK;
    if (*state == HANDLE_PENDING) {
        return POLL_PENDING;
    }
    if (*state != HANDLE_MADE) {
        return POLL_LEFT;
    }
    *actor = game_u64(handle + HANDLE_ACTOR);
    /* published as actor then state: the state read again after the actor, the same made handle */
    if (!*actor || !game_read32(handle + HANDLE_STATE, &again) || again != word) {
        return POLL_UNREADABLE;
    }
    if (game_u64(*actor + ACTOR_HANDLE) != handle || !sdk->actor_name(*actor, name) || strcmp(name, want) != 0) {
        return POLL_MISMATCH;
    }
    return POLL_READY;
}

/* an actor taken out of its request's handle: still that very actor (its id and first word), in the world yet? */
static int poll_taken(const Flight *f) {
    uint32_t id = 0;
    if (!step_live(f->actor, f->vtable) || !game_read32(f->actor + ACTOR_ID, &id) || id != f->id) {
        return POLL_GONE;
    }
    return in_world(f->actor) ? POLL_MADE : POLL_WAITING;
}

/* a made actor let into the world, out of its handle (the game's thread, no lock held): f's actor set and
   poll_taken()'s answer, POLL_PENDING when it is to be tried again, POLL_MISMATCH when the game gave another actor */
static int take(Flight *f, uint64_t actor) {
    uint32_t id = 0;
    const uint64_t vtable = game_u64(actor);
    const uint64_t mgr = actor_mgr();
    if (mgr && mgr_busy(mgr)) {
        return POLL_PENDING;
    }
    if (!vtable || !game_read32(actor + ACTOR_ID, &id)) {
        return POLL_UNREADABLE;
    }
    void *slot = (void *)(uintptr_t)f->handle; /* NOLINT(performance-no-int-to-ptr) the game's own handle */
    const uint64_t got = places.actor_handle_take(&slot, 1, NULL);
    if (!got) {
        return POLL_PENDING; /* not made any more, or not yet: its handle read again */
    }
    f->handle = 0; /* the game's again: never read from here on */
    f->actor = got;
    f->vtable = vtable;
    f->id = id;
    return got == actor ? poll_taken(f) : POLL_MISMATCH;
}

/* ---- adoption: the actors already there, from the manager's "in world" list (read only, the game's thread) ---- */
/* one walk's candidates (the game's thread only) */
static uint64_t walk_node[LIVE_MAX];
static char walk_unknown[LIVE_MAX];

/* still in the list: both neighbours point back at it (the delete request unlinks before actor_lifecycle_destroyed) */
static int linked(uint64_t node) {
    const uint64_t prev = game_u64(node + NODE_PREV), next = game_u64(node + NODE_NEXT);
    return prev && next && game_u64(prev + NODE_NEXT) == node && game_u64(next + NODE_PREV) == node;
}

enum {
    WALK_BUSY = -1,   /* the manager at work, or its count changed while walked, or not the nodes seen: next frame */
    WALK_OFFSET = -2, /* its node offset not 0x188 */
    WALK_TORN = -3,   /* unreadable, too long, or not back at the sentinel */
};

/* the list walked from the sentinel's next to the sentinel, fault-safe: how many nodes (walk_node), or WALK_* */
static int walk_list(uint64_t mgr, int *count) {
    uint32_t offset = 0, n32 = 0, after = 0;
    if (mgr_busy(mgr)) {
        return WALK_BUSY;
    }
    if (!game_read32(mgr + MGR_NODE_OFFSET, &offset) || offset != NODE_OFFSET) {
        return WALK_OFFSET;
    }
    if (!game_read32(mgr + MGR_LIST_COUNT, &n32) || (int32_t)n32 < 0 || n32 > LIVE_MAX) {
        return WALK_TORN;
    }
    const uint64_t sentinel = mgr + MGR_LIST;
    const int most = (int)n32 + WALK_SLACK < LIVE_MAX ? (int)n32 + WALK_SLACK : LIVE_MAX;
    int n = 0;
    for (uint64_t node = game_u64(mgr + MGR_LIST_FIRST); node != sentinel; node = game_u64(node + NODE_NEXT)) {
        if (!node || n >= most) {
            return WALK_TORN;
        }
        walk_node[n++] = node;
    }
    if (!game_read32(mgr + MGR_LIST_COUNT, &after) || after != n32 || n != (int)n32) {
        return WALK_BUSY; /* changed while walked (or not yet as counted): next time */
    }
    *count = (int)n32;
    return n;
}

/* one unknown candidate adopted: checked under the lock, its created() sent without it: 1 when adopted */
static int adopt_one(uint64_t node) {
    const uint64_t actor = node - NODE_OFFSET;
    char name[SDK_NAME] = "";
    const int named = sdk->actor_name(actor, name) && strlen(name) < SDK_NAME;
    int send = 0, doomed = 0, adopted = 0;
    ZN_LOCKED(&lock) {
        if (slot_of(actor)) {
            break; /* made meanwhile (its created() seen) */
        }
        if (!linked(node) || !in_world(actor)) {
            counts.adopt_rejected++; /* left the list since the walk (its destroyed() then came, or comes) */
            break;
        }
        Slot *sl = slot_add(actor);
        if (!sl) {
            counts.overflow++;
            lost = 1;
            break;
        }
        adopted = 1;
        counts.adopted++;
        counts.unnamed += !named;
        lost |= !named;
        sl->state = named && lifecycle_ok ? SLOT_ADOPTING : SLOT_UNFED;
        send = sl->state == SLOT_ADOPTING;
    }
    if (!send) {
        return adopted;
    }
    feed->created(actor, name);
    ZN_LOCKED(&lock) {
        Slot *sl = slot_of(actor);
        if (sl && sl->state == SLOT_ADOPTING) {
            sl->state = SLOT_FED;
        } else if (sl && sl->state == SLOT_DOOMED) {
            slot_drop(sl); /* its deletion came while its created() was sent: destroyed() after it */
            counts.doomed++;
            doomed = 1;
        }
    }
    if (doomed) {
        feed->destroyed(actor);
    }
    return adopted;
}

static void adopt(void) {
    const uint64_t mgr = actor_mgr();
    int count = 0, known = 0, fresh = 0;
    const int n = mgr ? walk_list(mgr, &count) : WALK_TORN;
    ZN_LOCKED(&lock) {
        last_walk = n == WALK_BUSY ? last_walk : frame; /* busy: again next frame */
        counts.walk_busy += n == WALK_BUSY;
        counts.walk_bad_offset += n == WALK_OFFSET;
        counts.walk_torn += n == WALK_TORN;
        for (int i = 0; i < n; i++) {
            walk_unknown[i] = slot_of(walk_node[i] - NODE_OFFSET) == NULL;
            known += !walk_unknown[i];
        }
    }
    for (int i = 0; i < n; i++) {
        fresh += walk_unknown[i] && adopt_one(walk_node[i]);
    }
    if (n < 0) {
        return;
    }
    ZN_LOCKED(&lock) {
        counts.walks++;
        counts.list_count = count;
        counts.list_seen = n;
        counts.list_known = known;
        counts.list_new = fresh;
        walked |= lifecycle_ok;
    }
}

/* ---- the scan: the same list without the lifecycle's hooks ---- */
#include "scan.h"

/* ---- the frame: the game's thread, the requests' handles and ages ---- */
/* the suspects (fed, then read not live by pos()): dropped as missed deletions, into gone: how many */
static int drop_suspects(uint64_t *gone, int most) {
    int n = 0;
    for (size_t i = 0; i < LIVE && n < most; i++) {
        gone[n] = live[i].actor;
        n += live[i].state == SLOT_SUSPECT;
    }
    for (int k = 0; k < n; k++) {
        Slot *s = slot_of(gone[k]);
        if (s) {
            slot_drop(s);
        }
        counts.missed++;
        lost = 1; /* a deletion not seen: not known complete till the next reset */
    }
    return n;
}

static void binding_frame(void) {
    Flight look[FLIGHT];

    struct {
        uint64_t ticket, actor;
        float xyz[3];
        int has_xyz;
    } done[FLIGHT];

    uint64_t gone[FLIGHT];
    int n_done = 0, n_gone = 0, send = 0;
    ZN_LOCKED(&lock) {
        game_thread = pthread_self();
        game_thread_known = 1;
        frame++;
        memcpy(look, flights, sizeof look);
        n_gone = drop_suspects(gone, FLIGHT);
    }
    for (int i = 0; i < n_gone; i++) {
        feed->destroyed(gone[i]);
    }
    for (int i = 0; i < FLIGHT; i++) {
        if (!look[i].handle && !look[i].actor) {
            continue;
        }
        const Flight was = look[i];
        uint64_t actor = was.actor;
        uint32_t state = 0;
        int got = actor ? poll_taken(&was) : poll_handle(was.handle, was.name, &actor, &state);
        if (got == POLL_READY) {
            got = was.ticket ? take(&look[i], actor) : POLL_MISMATCH; /* two requests' handle: no one's actor */
        }
        char actor_name[SDK_NAME] = "";
        float xyz[3] = {0};
        int has_xyz = 0;
        if (got == POLL_MADE) {
            (void)sdk->actor_name(actor, actor_name);
            has_xyz = sdk->actor_pos(actor, xyz); /* where it was made (its own, live: just read made) */
        }
        ZN_LOCKED(&lock) {
            Flight *f = &flights[i];
            if (f->handle != was.handle || f->actor != was.actor || f->ticket != was.ticket) {
                break; /* changed since (a load, a collision) */
            }
            if (look[i].actor && !was.actor) {
                *f = look[i]; /* taken now */
                counts.taken++;
                if (f->ticket == trial.ticket) {
                    trial.taken_frame = frame;
                }
            }
            if (got == POLL_PENDING || got == POLL_WAITING) {
                if (frame - f->frame > FLIGHT_FRAMES) {
                    counts.expired++;
                    counts.outside += got == POLL_WAITING;
                    *f = (Flight){0};
                }
                break;
            }
            counts.made += got == POLL_MADE && f->ticket; /* a poisoned one's counted as its collision */
            counts.left += got == POLL_LEFT;
            counts.left_state[state < 15 ? state : 15] += got == POLL_LEFT;
            counts.mismatch += got == POLL_MISMATCH && f->ticket;
            counts.gone += got == POLL_GONE;
            counts.unreadable += got == POLL_UNREADABLE;
            if (got == POLL_MADE && f->ticket) { /* ticket 0: poisoned, its completion no one's */
                if (f->ticket == trial.ticket) {
                    trial.done_frame = frame;
                    trial.actor = actor;
                    memcpy(trial.actor_name, actor_name, sizeof actor_name);
                }
                done[n_done].ticket = f->ticket;
                done[n_done].actor = actor;
                memcpy(done[n_done].xyz, xyz, sizeof xyz);
                done[n_done].has_xyz = has_xyz;
                n_done++;
            }
            *f = (Flight){0}; /* followed no more: made, or not knowable (the SDK's deadline ends it) */
        }
    }
    int walk_due = 0;
    ZN_LOCKED(&lock) {
        send = spawn_ok;
        walk_due = adopt_in && (!counts.walks || frame - last_walk >= ADOPT_EVERY);
    }
    if (walk_due) {
        adopt();
    }
    if (scan_due()) {
        scan();
        scanned = scan_counts.whole != 0;
    }
    for (int i = 0; send && i < n_done; i++) {
        if (scan_in) {
            scan_spawned(done[i].actor);
        }
        feed->spawn_done(done[i].ticket, done[i].actor, done[i].has_xyz ? done[i].xyz : NULL);
    }
}

/* the handle's layout at actor_handle_publish is this game's (each word there as 1.4.3's): 1 */
static int publish_words_ok(const ZNHost *h) {
    const uint64_t at = h->sym("actor_handle_publish");
    for (size_t i = 0; at && i < sizeof PUBLISH_WORDS / sizeof PUBLISH_WORDS[0]; i++) {
        if (h->word(at + (uint64_t)(int64_t)PUBLISH_WORDS[i].delta) != PUBLISH_WORDS[i].word) {
            return 0;
        }
    }
    return at != 0;
}

/* the words around a lifecycle place are this game's (1.4.3's): 1. Its neighbours only (never hooked here): the place's
   own word is its name's check (h->sym), and once hooked it is a branch */
static int site_words_ok(const ZNHost *h, const char *place, const SiteWord *w, size_t n) {
    const uint64_t at = h->sym(place);
    for (size_t i = 0; at && i < n; i++) {
        const uint32_t now = h->word(at + (uint64_t)(int64_t)w[i].delta);
        if (now != w[i].word) {
            ZN_LOG("%s%+d is %08x, not 1.4.3's %08x: its part stays out", place, w[i].delta, now, w[i].word);
            return 0;
        }
    }
    return at != 0;
}

static int adopt_words_ok(const ZNHost *h) {
    return site_words_ok(h, "actor_mgr_list_walk", WALK_WORDS, sizeof WALK_WORDS / sizeof WALK_WORDS[0])
        && site_words_ok(
               h,
               "actor_mgr_node_offset_store",
               NODE_OFFSET_WORDS,
               sizeof NODE_OFFSET_WORDS / sizeof NODE_OFFSET_WORDS[0]
        )
        && site_words_ok(h, "actor_mgr_list_insert", INSERT_WORDS, sizeof INSERT_WORDS / sizeof INSERT_WORDS[0]);
}

static int scan_words_ok(const ZNHost *h) {
    return adopt_words_ok(h)
        && site_words_ok(h, "actor_position_read", POSITION_WORDS, sizeof POSITION_WORDS / sizeof POSITION_WORDS[0])
        && site_words_ok(h, "actor_id_read", ID_WORDS, sizeof ID_WORDS / sizeof ID_WORDS[0]);
}

static int take_words_ok(const ZNHost *h) {
    return site_words_ok(h, "actor_handle_take", TAKE_WORDS, sizeof TAKE_WORDS / sizeof TAKE_WORDS[0]);
}

static int lifecycle_words_ok(const ZNHost *h) {
    return site_words_ok(h, "actor_lifecycle_created", CREATED_WORDS, sizeof CREATED_WORDS / sizeof CREATED_WORDS[0])
        && site_words_ok(
               h,
               "actor_lifecycle_destroyed",
               DESTROYED_WORDS,
               sizeof DESTROYED_WORDS / sizeof DESTROYED_WORDS[0]
        );
}

/* ---- the attestation: the places' offsets and words, printed ---- */
/* the first n_code names are code (name, offset, word); the rest data (name, offset: what is there changes as the game
   runs, seen in the game: g_actor_creator read at boot and in the world made two prints) */
static uint64_t print_of(const char *const *names, size_t n, size_t n_code, const ZNHost *h) {
    uint64_t p = 0xcbf29ce484222325ULL; /* FNV-1a */
    for (size_t i = 0; i < n; i++) {
        const uint64_t at = h->sym(names[i]);
        if (!at) {
            return 0;
        }
        char one[160];
        const int len = i < n_code
                          ? snprintf(one, sizeof one, "%s@%llx=%08x;", names[i], (unsigned long long)at, h->word(at))
                          : snprintf(one, sizeof one, "%s@%llx;", names[i], (unsigned long long)at);
        for (int k = 0; k < len && k < (int)sizeof one; k++) {
            p = (p ^ (uint8_t)one[k]) * 0x100000001b3ULL;
        }
    }
    return p;
}

static uint64_t fnv(uint64_t p, const char *s, int len) {
    for (int k = 0; k < len; k++) {
        p = (p ^ (uint8_t)s[k]) * 0x100000001b3ULL;
    }
    return p;
}

/* the lifecycle's print: each place's name and offset, and the words around created and destroyed as read now (never
   hooked here). Not the places' own words: hooked, they read as this binding's branch (a reload would change the
   print); h->sym checked them against data/names.txt's. Reset in or out makes another print */
static uint64_t lifecycle_print_of(const ZNHost *h, int with_reset, int with_adopt) {
    static const struct {
        const char *place;
        const SiteWord *w;
        size_t n;
        int part; /* 0 always, 1 with the reset, 2 with adoption */
    } P[] = {
        {"actor_lifecycle_created", CREATED_WORDS, sizeof CREATED_WORDS / sizeof CREATED_WORDS[0], 0},
        {"actor_lifecycle_destroyed", DESTROYED_WORDS, sizeof DESTROYED_WORDS / sizeof DESTROYED_WORDS[0], 0},
        {"actor_lifecycle_reset", NULL, 0, 1},
        {"actor_mgr_list_walk", WALK_WORDS, sizeof WALK_WORDS / sizeof WALK_WORDS[0], 2},
        {"actor_mgr_node_offset_store", NODE_OFFSET_WORDS, sizeof NODE_OFFSET_WORDS / sizeof NODE_OFFSET_WORDS[0], 2},
        {"actor_mgr_list_insert", INSERT_WORDS, sizeof INSERT_WORDS / sizeof INSERT_WORDS[0], 2},
    };

    uint64_t p = 0xcbf29ce484222325ULL;
    for (size_t i = 0; i < sizeof P / sizeof P[0]; i++) {
        if ((P[i].part == 1 && !with_reset) || (P[i].part == 2 && !with_adopt)) {
            continue;
        }
        const uint64_t at = h->sym(P[i].place);
        if (!at) {
            return 0;
        }
        char one[160];
        int len = snprintf(one, sizeof one, "%s@%llx;", P[i].place, (unsigned long long)at);
        p = fnv(p, one, len);
        for (size_t k = 0; k < P[i].n; k++) {
            const uint32_t w = h->word(at + (uint64_t)(int64_t)P[i].w[k].delta);
            len = snprintf(one, sizeof one, "%+d=%08x;", P[i].w[k].delta, w);
            p = fnv(p, one, len);
        }
    }
    return p;
}

/* "verified <what> <print>" in <data>/zonai/entity_source.txt for this print: 1 */
static int attested(const ZNHost *h, const char *what, uint64_t print) {
    char path[1200], line[ANSWER_LINE], want[ANSWER_LINE];
    h->data_path("entity_source.txt", path, sizeof path);
    FILE *f = print ? fopen(path, "r") : NULL;
    int ok = 0;
    snprintf(want, sizeof want, "verified %s %016llx", what, (unsigned long long)print);
    while (f && !ok && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        ok = strcmp(line, want) == 0;
    }
    if (f) {
        fclose(f);
    }
    return ok;
}

/* ---- tools/zn entity_source [spawn <name> <x> <y> <z>]: the trial's counts and its spawn ---- */
static void trial_spawn(void *arg) {
    (void)arg;
    Trial t = {0};
    uint64_t ticket = 0;
    char name[SDK_NAME];
    float xyz[3];
    ZN_LOCKED(&lock) {
        memcpy(name, trial.name, sizeof name);
        memcpy(xyz, trial.xyz, sizeof xyz);
        trial.ticket = *next_ticket + 1; /* request's (the game's thread: no other submit between) */
    }
    const int asked = spawn_in && request(name, xyz, &ticket, &t) >= 0;
    ZN_LOCKED(&lock) {
        trial.taken = asked && t.taken;
        trial.err = t.err;
        trial.handle = t.handle;
        trial.frame = frame;
        trial.ticket = asked ? ticket : 0;
    }
    ZN_LOG(
        "trial spawn %s: %s, handle %s, err %u",
        name,
        trial.taken ? "taken" : "not taken",
        t.handle ? "set" : "none",
        t.err
    );
}

static int answer_spawn(const char *args, char *out, size_t n) {
    char name[SDK_NAME];
    float xyz[3];
    if (sscanf(args, "%63s %f %f %f", name, &xyz[0], &xyz[1], &xyz[2]) != 4) {
        snprintf(out, n, "entity_source spawn <actor> <x> <y> <z>");
        return 0;
    }
    if (!spawn_in) {
        snprintf(out, n, "the spawn places are not in (names.txt: actor_handle_publish, its words)");
        return 0;
    }
    ZN_LOCKED(&lock) {
        trial = (Trial){.asked = 1};
        memcpy(trial.name, name, sizeof name);
        memcpy(trial.xyz, xyz, sizeof xyz);
    }
    if (!zn_host->on_game_thread(trial_spawn, NULL)) {
        snprintf(out, n, "the game's queue is full");
        return 0;
    }
    snprintf(out, n, "asked: see entity_source in a few frames");
    return 1;
}

static int answer(const char *line, char *out, size_t n) {
    const char *args = line + strspn(line, " ");
    args += strcspn(args, " ");
    args += strspn(args, " ");
    if (strncmp(args, "spawn", 5) == 0) {
        return answer_spawn(args + 5, out, n);
    }
    ZN_LOCKED(&lock) {
        const Counts *k = &counts;
        snprintf(
            out,
            n,
            "lifecycle %s%s, spawn %s%s, reset %s, adopt %s\n"
            "attest: verified lifecycle %016llx\nattest: verified spawn %016llx\n"
            "frame %llu live %d reset-seen %d lost %d\n"
            "created %llu unnamed %llu twice %llu destroyed %llu unknown %llu unknown-since-reset %llu resets %llu "
            "overflow %llu off-thread %llu unmade %llu missed %llu\n"
            "phase %d walks %llu torn %llu busy %llu bad-offset %llu adopted %llu rejected %llu doomed %llu "
            "list-count %d list-seen %d list-known %d list-new %d\n"
            "requests %llu refused %llu no-handle %llu collisions %llu made %llu left %llu mismatch %llu "
            "unreadable %llu expired %llu taken %llu outside %llu gone %llu\n"
            "left-by-state 0:%llu 1:%llu 4:%llu 5:%llu 6:%llu 7:%llu 8:%llu 9:%llu other:%llu\n"
            "trial %s taken %d err %u handle %s taken-at %lld in-world %lld actor %s %s\n",
            lifecycle_in ? "in" : "out",
            lifecycle_in ? (lifecycle_ok ? " (verified)" : " (trial)") : "",
            spawn_in ? "in" : "out",
            !spawn_in         ? ""
            : spawn_withdrawn ? " (withdrawn: one handle, two requests)"
            : spawn_ok        ? " (verified)"
                              : " (trial)",
            reset_in ? "in" : "out (not known: never from-start)",
            adopt_in ? "in" : "out",
            (unsigned long long)lifecycle_print,
            (unsigned long long)spawn_print,
            (unsigned long long)frame,
            live_n,
            saw_reset,
            lost,
            (unsigned long long)k->created,
            (unsigned long long)k->unnamed,
            (unsigned long long)k->twice,
            (unsigned long long)k->destroyed,
            (unsigned long long)k->destroyed_unknown,
            (unsigned long long)k->unknown_since_reset,
            (unsigned long long)k->resets,
            (unsigned long long)k->overflow,
            (unsigned long long)k->off_thread,
            (unsigned long long)k->unmade,
            (unsigned long long)k->missed,
            last_phase,
            (unsigned long long)k->walks,
            (unsigned long long)k->walk_torn,
            (unsigned long long)k->walk_busy,
            (unsigned long long)k->walk_bad_offset,
            (unsigned long long)k->adopted,
            (unsigned long long)k->adopt_rejected,
            (unsigned long long)k->doomed,
            k->list_count,
            k->list_seen,
            k->list_known,
            k->list_new,
            (unsigned long long)k->requests,
            (unsigned long long)k->refused,
            (unsigned long long)k->no_handle,
            (unsigned long long)k->collisions,
            (unsigned long long)k->made,
            (unsigned long long)k->left,
            (unsigned long long)k->mismatch,
            (unsigned long long)k->unreadable,
            (unsigned long long)k->expired,
            (unsigned long long)k->taken,
            (unsigned long long)k->outside,
            (unsigned long long)k->gone,
            (unsigned long long)k->left_state[0],
            (unsigned long long)k->left_state[1],
            (unsigned long long)k->left_state[4],
            (unsigned long long)k->left_state[5],
            (unsigned long long)k->left_state[6],
            (unsigned long long)k->left_state[7],
            (unsigned long long)k->left_state[8],
            (unsigned long long)k->left_state[9],
            (unsigned long long)(k->left_state[10] + k->left_state[11] + k->left_state[12] + k->left_state[13]
                                 + k->left_state[14] + k->left_state[15]),
            trial.asked ? trial.name : "-",
            trial.taken,
            trial.err,
            trial.handle ? "set" : "none",
            trial.taken_frame ? (long long)(trial.taken_frame - trial.frame) : -1LL,
            trial.done_frame ? (long long)(trial.done_frame - trial.frame) : -1LL,
            trial.actor ? "in the world" : "none",
            trial.actor_name[0] ? trial.actor_name : "-"
        );
        const size_t at = strlen(out);
        if (scan_in) {
            (void)scan_told(out + at, n - at);
        }
    }
    return 1;
}

/* the places all there (each looked up, its word checked): 1 */
static int all_there(const ZNHost *h, const ZNSite *s, size_t n) {
    for (size_t i = 0; i < n; i++) {
        if (!h->sym(s[i].place)) {
            return 0;
        }
    }
    return 1;
}

ZN_MOD(entity_source, 50, "entity_source", "Entity binding: the game's actors for the SDK's entity.list", "SDK", NULL) {
    enum {
        SPAWN_CODE = 3
    }; /* of SPAWN_NAMES, the first ones code */

    static const char *const SPAWN_NAMES[] =
        {"actor_handle_publish", "actor_request_create", "actor_handle_take", "g_actor_creator"};
    uint64_t *kept = h->keep("entity_source.next_ticket", sizeof *kept);
    next_ticket = kept ? kept : &own_ticket;
    sdk = sdk_use(h);
    feed = h->use("entity_feed", ENTITY_FEED_VERSION);
    if (!sdk || !feed) {
        return 0;
    }
    const int with_mgr = mgr_places_resolve();
    if (all_there(h, LIFECYCLE, sizeof LIFECYCLE / sizeof LIFECYCLE[0]) && lifecycle_words_ok(h)) {
        const int with_reset = all_there(h, RESET, 1);
        const int with_adopt = with_mgr && adopt_words_ok(h);
        lifecycle_print =
            lifecycle_print_of(h, with_reset, with_adopt); /* the words before this generation hooks them */
        if (!ZN_SITES(LIFECYCLE) || (with_reset && !ZN_SITES(RESET))) {
            return 0;
        }
        lifecycle_in = 1;
        reset_in = with_reset;
        adopt_in = with_adopt;
        if (!adopt_in) {
            ZN_LOG("no adoption (the manager's list places or words): actors there before the binding not listed");
        }
        lifecycle_ok = attested(h, "lifecycle", lifecycle_print);
        if (!reset_in) {
            ZN_LOG("no actor_lifecycle_reset: FROM_START never claimed (entity.list partial: attached-late)");
        }
    }
    if (!lifecycle_in && with_mgr && h->sym("actor_position_read") && h->sym("actor_id_read") && scan_words_ok(h)) {
        static const char *const SCAN_NAMES[] = {
            "actor_mgr_list_walk",
            "actor_mgr_node_offset_store",
            "actor_mgr_list_insert",
            "actor_position_read",
            "actor_id_read",
            "g_actor_mgr"
        };
        scan_print = print_of(SCAN_NAMES, 6, 5, h);
        scan_in = scan_print != 0;
        scan_ok = scan_in && attested(h, "scan", scan_print);
        ZN_LOG(
            "the radius scan %s: the game's own list read, no hook",
            scan_ok ? "verified" : "in trial (claims nothing)"
        );
    }
    const int calls = places_resolve();
    if (calls && publish_words_ok(h) && take_words_ok(h)) { /* nothing installed for it */
        spawn_print = print_of(SPAWN_NAMES, sizeof SPAWN_NAMES / sizeof SPAWN_NAMES[0], SPAWN_CODE, h);
        spawn_in = spawn_print != 0;
        spawn_ok = spawn_in && attested(h, "spawn", spawn_print);
    } else if (calls && h->sym("actor_handle_publish")) {
        ZN_LOG("spawn out: actor_handle_publish's words are not the handle's layout this binding reads");
    }
    if (!lifecycle_in && !spawn_in && !scan_in) {
        ZN_LOG("not in: the lifecycle's places and actor_handle_publish are not known (optional/entities/README.md)");
        return 0;
    }
    h->on_frame(binding_frame);
    h->on_request("entity_source", answer);
    ZN_LOG(
        "lifecycle %s, spawn %s",
        !lifecycle_in  ? "out (its places not known; claims nothing)"
        : lifecycle_ok ? "verified"
                       : "in trial (claims nothing)",
        spawn_in ? (spawn_ok ? "verified" : "in trial (claims nothing)") : "out"
    );
    return h->provide("entity_source", ENTITY_SOURCE_VERSION, &SOURCE, sizeof SOURCE);
}
