/* The loaded entities and tracked spawns (natives entity.*, actor.spawn_track, actor.spawn_state) on a binding's
   lifecycle and spawn completion (include/zonai/entity_feed.h): the SDK provides "entity_feed", takes "entity_source".

   - Identity: an entity's id is the SDK's own counter (kept across the SDK's reloads), never reused; actor pointers
     stay in this file. An id ends with its actor's destroyed(), a reset, or the lifecycle going out.
   - Snapshot: once a frame (on the game's main thread, not while a save loads) each live entity's position is read
     through the binding, only between its created() and destroyed(); the natives read the snapshot alone, never the
     game (any thread).
   - Truth: off (unavailable) without ENTITY_SOURCE_LIFECYCLE; partial while anything may be missing or old (the
     binding attached late or adopted the actors already there from a list not proven complete, this SDK generation
     not there at the load's start (a reload: no reset seen yet), a full table, a broken lifecycle, a position not
     read in the last snapshot, a cut list).
   - Spawns: off without ENTITY_SOURCE_SPAWN (the lifecycle is not needed). A request's id is the SDK's own counter
     (kept across reloads). Accepted only says the game took it; materialized only from spawn_done() for the
     request's own ticket (its own game handle read made); with the lifecycle its actor must also be a live entity
     of the requested type claimed by no other request, and its entity id is given. Another actor of the type never
     counts. */
#include "sdk_int.h"
#include "spawn.h"
#include <zonai/entity_feed.h>

#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>

enum {
    RECORDS = 4096,
    REQUESTS = 64,
    ORPHANS = 16,    /* completions that came before their request was noted (inside submit) */
    HEAD_ROOM = 192, /* the list's head line at most */
    LINE = 160,
    WHY = 64,
};

/* entity.list's reasons (bits) */
enum {
    WHY_LATE = 1 << 0,      /* the binding did not see this world's actors made, nor adopt them */
    WHY_ADOPTED = 1 << 1,   /* those there before it came adopted from a list not proven complete */
    WHY_OVERFLOW = 1 << 2,  /* the table was full: an entity not kept */
    WHY_ANOMALY = 1 << 3,   /* a created twice, a destroyed unknown */
    WHY_STALE = 1 << 4,     /* an entity of the type without a position in the last snapshot */
    WHY_TRUNCATED = 1 << 5, /* more within than the text holds */
    WHY_COUNT = 6,
};

typedef struct {
    uint64_t id; /* 0: a free place */
    uint64_t actor;
    char name[SDK_NAME];
    float pos[3];
    uint64_t pos_frame; /* the snapshot that read it, 0 none */
    int inactive;       /* made, not in the world then (pos() 2) */
    int claimed;        /* by a spawn request */
} Record;

typedef struct {
    int id; /* 0: a free place */
    int state;
    uint64_t ticket;
    char name[SDK_NAME];
    uint64_t made;  /* its frame */
    uint64_t actor; /* its completion's (0: none yet) */
    uint64_t entity;
    float pos[3]; /* where its actor was when its completion was read */
    int has_pos;
    char why[WHY];
} Request;

typedef struct {
    uint64_t ticket, actor;
    float pos[3];
    int has_pos, used;
} Orphan;

static pthread_mutex_t lock;
static pthread_once_t lock_once = PTHREAD_ONCE_INIT;
static Record records[RECORDS];
static Request requests[REQUESTS];
static Orphan orphans[ORPHANS];
static const EntitySource *source;
static int source_info;         /* info() at the last frame */
static int (*source_gen)(void); /* its info entry then: another one, another generation of the binding */
static uint64_t frame;
static uint64_t own_next = 1, own_request;
static uint64_t *next_id = &own_next;
static uint64_t *last_request = &own_request; /* kept: a reloaded SDK's request ids are new */
static int overflow, anomalies;
static int seen_start; /* this generation saw a reset (a load's start): else its table may lack older actors */

static void lock_make(void) {
    pthread_mutexattr_t a;
    pthread_mutexattr_init(&a);
    pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE); /* the binding may call the feed from pos or submit */
    pthread_mutex_init(&lock, &a);
    pthread_mutexattr_destroy(&a);
}

static pthread_mutex_t *held(void) {
    pthread_once(&lock_once, lock_make);
    return &lock;
}

static Record *live_actor(uint64_t actor) {
    for (int i = 0; actor && i < RECORDS; i++) {
        if (records[i].id && records[i].actor == actor) {
            return &records[i];
        }
    }
    return NULL;
}

static Record *live_id(uint64_t id) {
    for (int i = 0; id && i < RECORDS; i++) {
        if (records[i].id == id) {
            return &records[i];
        }
    }
    return NULL;
}

static void fail(Request *q, const char *why) {
    q->state = SPAWN_STATE_FAILED;
    snprintf(q->why, sizeof q->why, "%s", why);
}

static int in_flight(const Request *q) {
    return q->id && (q->state == SPAWN_STATE_ACCEPTED || q->state == SPAWN_STATE_PENDING);
}

/* a request whose own completion came: materialized. With the lifecycle, once its actor is a live entity of its type
   claimed by no other request (its entity id given); without it, as its handle was read (no entity id) */
static void resolve(Request *q) {
    if (!in_flight(q) || !q->actor) {
        return;
    }
    if (!(source_info & ENTITY_SOURCE_LIFECYCLE)) {
        q->state = SPAWN_STATE_MATERIALIZED;
        return;
    }
    Record *r = live_actor(q->actor);
    if (!r) {
        return; /* its created() not yet: the next one, or the deadline */
    }
    if (strcmp(r->name, q->name) != 0) {
        fail(q, "its completion is another type");
    } else if (r->claimed) {
        fail(q, "its actor is another request's");
    } else {
        r->claimed = 1;
        q->entity = r->id;
        q->state = SPAWN_STATE_MATERIALIZED;
    }
}

static void resolve_all(void) {
    for (int i = 0; i < REQUESTS; i++) {
        resolve(&requests[i]);
    }
}

static void fail_in_flight(const char *why) {
    for (int i = 0; i < REQUESTS; i++) {
        if (in_flight(&requests[i])) {
            fail(&requests[i], why);
        }
    }
}

/* the entities dropped: the world's actors gone, or the lifecycle out */
static void drop_records(void) {
    memset(records, 0, sizeof records);
    overflow = anomalies = 0;
}

/* the binding's library reloaded (its entries swapped in place): the new one feeds every actor again, so what the old
   one fed goes first (called before anything the new one says is taken) */
static void source_same(void) {
    int (*now)(void) = source ? source->info : NULL;
    if (now == source_gen) {
        return;
    }
    if (source_gen) {
        drop_records();
        memset(orphans, 0, sizeof orphans);
        fail_in_flight("unconfirmable: the spawn binding was installed again");
        seen_start = 0;
    }
    source_gen = now;
}

/* ---- the feed (the binding's calls) ---- */
static void feed_created(uint64_t actor, const char *name) {
    ZN_LOCKED(held()) {
        source_same();
        if (!actor || !name || !name[0] || strlen(name) >= SDK_NAME) {
            anomalies++;
            break;
        }
        Record *old = live_actor(actor);
        if (old) {
            anomalies++;
            memset(old, 0, sizeof *old); /* its destroyed() never came: that entity ends, a new id begins */
        }
        Record *r = NULL;
        for (int i = 0; i < RECORDS && !r; i++) {
            r = records[i].id ? NULL : &records[i];
        }
        if (!r) {
            overflow = 1;
            break;
        }
        *r = (Record){.id = (*next_id)++, .actor = actor};
        memcpy(r->name, name, strlen(name) + 1);
        resolve_all();
    }
}

static void feed_destroyed(uint64_t actor) {
    ZN_LOCKED(held()) {
        source_same();
        for (int i = 0; actor && i < REQUESTS; i++) {
            if (in_flight(&requests[i]) && requests[i].actor == actor && (source_info & ENTITY_SOURCE_LIFECYCLE)) {
                fail(&requests[i], "its actor gone before it was an entity");
            }
        }
        Record *r = live_actor(actor);
        if (!r) {
            anomalies++;
            break;
        }
        memset(r, 0, sizeof *r);
    }
}

static void feed_reset(void) {
    ZN_LOCKED(held()) {
        source_same();
        drop_records();
        memset(orphans, 0, sizeof orphans);
        fail_in_flight("the world's actors went (a load)");
        seen_start = 1;
    }
}

static Request *by_ticket(uint64_t ticket) {
    for (int i = 0; ticket && i < REQUESTS; i++) {
        if (in_flight(&requests[i]) && requests[i].ticket == ticket) {
            return &requests[i];
        }
    }
    return NULL;
}

/* a completion for a request in flight */
static void complete(Request *q, uint64_t actor, const float *xyz) {
    if (!actor) {
        fail(q, "the game gave up");
    } else if (q->actor) {
        fail(q, "completed twice");
    } else {
        q->actor = actor;
        q->has_pos = xyz && isfinite(xyz[0]) && isfinite(xyz[1]) && isfinite(xyz[2]);
        if (q->has_pos) {
            memcpy(q->pos, xyz, sizeof q->pos);
        }
        resolve(q);
    }
}

static void feed_spawn_done(uint64_t ticket, uint64_t actor, const float *xyz) {
    ZN_LOCKED(held()) {
        Request *q = by_ticket(ticket);
        if (q) {
            complete(q, actor, xyz);
            break;
        }
        for (int i = 0; i < ORPHANS; i++) { /* its request not noted yet (inside submit), or long over: kept a while */
            if (!orphans[i].used) {
                orphans[i] = (Orphan){.ticket = ticket, .actor = actor, .used = 1};
                orphans[i].has_pos = xyz != NULL;
                if (xyz) {
                    memcpy(orphans[i].pos, xyz, sizeof orphans[i].pos);
                }
                break;
            }
        }
    }
}

static const EntityFeed FEED = {feed_created, feed_destroyed, feed_reset, feed_spawn_done};

/* ---- the frame: the binding's state, the snapshot, the requests' clocks ---- */
static void snapshot(void) {
    for (int i = 0; i < RECORDS; i++) {
        Record *r = &records[i];
        float p[3];
        const int got = r->id ? source->pos(r->actor, p) : 0;
        if (got && isfinite(p[0]) && isfinite(p[1]) && isfinite(p[2])) {
            memcpy(r->pos, p, sizeof r->pos);
            r->pos_frame = frame;
            r->inactive = got == ENTITY_POS_INACTIVE;
        }
    }
}

static void clocks(void) {
    for (int i = 0; i < REQUESTS; i++) {
        Request *q = &requests[i];
        if (!in_flight(q)) {
            continue;
        }
        q->state = q->made < frame ? SPAWN_STATE_PENDING : q->state;
        if (frame - q->made > ENTITY_SPAWN_DEADLINE) {
            q->state = SPAWN_STATE_TIMEOUT;
            snprintf(
                q->why,
                sizeof q->why,
                q->actor ? "made, never an entity in %d frames" : "no completion in %d frames",
                ENTITY_SPAWN_DEADLINE
            );
        }
    }
    memset(orphans, 0, sizeof orphans); /* a frame on: an orphan is no request's */
}

void entities_frame(void) {
    ZN_LOCKED(held()) {
        source_same();
        const int info = source && source->info ? source->info() : 0;
        frame++;
        if (!(info & ENTITY_SOURCE_LIFECYCLE) && (source_info & ENTITY_SOURCE_LIFECYCLE)) {
            drop_records();
            seen_start = 0; /* back mid-world: what it made meanwhile is not known */
        }
        if (!(info & ENTITY_SOURCE_SPAWN) && (source_info & ENTITY_SOURCE_SPAWN)) {
            fail_in_flight("unconfirmable: the spawn binding withdrew its claim");
        }
        source_info = info;
        if ((info & ENTITY_SOURCE_LIFECYCLE) && !sdk_loading()) {
            snapshot(); /* not while a save loads: its actors may be going without the manager (stale meanwhile) */
        }
        resolve_all();
        clocks();
    }
}

int entities_init(const ZNHost *h) {
    uint64_t *kept = h->keep ? h->keep("entities.next_id", sizeof *kept) : NULL;
    if (kept) {
        *kept = *kept ? *kept : 1;
        next_id = kept;
    }
    uint64_t *kept_request = h->keep ? h->keep("entities.last_request", sizeof *kept_request) : NULL;
    last_request = kept_request ? kept_request : &own_request;
    source = h->use("entity_source", ENTITY_SOURCE_VERSION);
    return h->provide("entity_feed", ENTITY_FEED_VERSION, &FEED, sizeof FEED);
}

/* ---- entity.list ---- */
typedef struct {
    const Record *r;
    double dist;
} Hit;

static Hit hits[RECORDS];

static int list_args_ok(const float *xyz, float radius, char *out) {
    return out && xyz && isfinite(xyz[0]) && isfinite(xyz[1]) && isfinite(xyz[2]) && radius > 0;
}

static double dist_of(const float *a, const float *b) {
    const double dx = (double)a[0] - (double)b[0], dy = (double)a[1] - (double)b[1], dz = (double)a[2] - (double)b[2];
    return sqrt((dx * dx) + (dy * dy) + (dz * dz));
}

/* those of a type not listed: too far, without a position in the last snapshot, made but not in the world */
typedef struct {
    int outside, stale, inactive;
} Left;

/* the type's entities in the world within radius into hits, nearest first: how many; the others counted */
static int gather(const float *xyz, float radius, const char *type, Left *left) {
    int n = 0;
    for (int i = 0; i < RECORDS; i++) {
        const Record *r = &records[i];
        if (!r->id || (type && type[0] && strcmp(r->name, type) != 0)) {
            continue;
        }
        if (r->pos_frame != frame) {
            left->stale++;
            continue;
        }
        if (r->inactive) {
            left->inactive++;
            continue;
        }
        const double d = dist_of(r->pos, xyz);
        if (d > (double)radius) {
            left->outside++;
            continue;
        }
        int at = n++;
        while (at > 0 && (hits[at - 1].dist > d || (hits[at - 1].dist == d && hits[at - 1].r->id > r->id))) {
            hits[at] = hits[at - 1];
            at--;
        }
        hits[at] = (Hit){r, d};
    }
    return n;
}

static const char *const WHY_NAMES[WHY_COUNT] =
    {"attached-late", "adopted-unverified", "overflow", "anomaly", "stale", "truncated"};

static void head(char *out, int why, int listed, const Left *left) {
    size_t at =
        (size_t)snprintf(out, HEAD_ROOM, "%s frame %llu [", why ? "partial" : "complete", (unsigned long long)frame);
    for (int b = 0, first = 1; b < WHY_COUNT && at < HEAD_ROOM; b++) {
        if (why & (1 << b)) {
            at += (size_t)snprintf(out + at, HEAD_ROOM - at, "%s%s", first ? "" : ",", WHY_NAMES[b]);
            first = 0;
        }
    }
    if (at < HEAD_ROOM) {
        snprintf(
            out + at,
            HEAD_ROOM - at,
            "] listed %d outside %d stale %d inactive %d\n",
            listed,
            left->outside,
            left->stale,
            left->inactive
        );
    }
}

/* the lines that fit after the head room, into body: how many */
static int lines(int n, char *body, size_t room, int *cut) {
    size_t at = 0;
    int listed = 0;
    body[0] = 0;
    for (; listed < n; listed++) {
        char line[LINE];
        const Record *r = hits[listed].r;
        const int len = snprintf(
            line,
            sizeof line,
            "%llu %s %.2f %.2f %.2f %.2f\n",
            (unsigned long long)r->id,
            r->name,
            (double)r->pos[0],
            (double)r->pos[1],
            (double)r->pos[2],
            hits[listed].dist
        );
        if (len < 0 || at + (size_t)len >= room) {
            *cut = 1;
            break;
        }
        memcpy(body + at, line, (size_t)len + 1);
        at += (size_t)len;
    }
    return listed;
}

/* what may be missing from the whole table (reasons that hold for any query) */
static int coverage(void) {
    const int from_start = (source_info & ENTITY_SOURCE_FROM_START) && seen_start;
    const int adopted = (source_info & ENTITY_SOURCE_ADOPTED) != 0;
    return (from_start ? 0
            : adopted  ? WHY_ADOPTED
                       : WHY_LATE)
         | (overflow ? WHY_OVERFLOW : 0) | (anomalies ? WHY_ANOMALY : 0);
}

/* 1 complete, 2 partial (the head says why), -1 unavailable: never 0, so a script always gets the text */
int sdk_entity_list(const float *xyz, float radius, const char *type, char *out) {
    int status = -1;
    if (!out) {
        return -1;
    }
    out[0] = 0;
    ZN_LOCKED(held()) {
        if (!(source_info & ENTITY_SOURCE_LIFECYCLE) || !list_args_ok(xyz, radius, out)) {
            snprintf(
                out,
                SDK_TEXT,
                "unavailable [%s]\n",
                !(source_info & ENTITY_SOURCE_LIFECYCLE) ? "no-verified-lifecycle-source" : "bad-arguments"
            );
            break;
        }
        int cut = 0;
        Left left = {0};
        static char body[SDK_TEXT];
        const int n = gather(xyz, radius, type, &left);
        const int listed = lines(n, body, SDK_TEXT - HEAD_ROOM, &cut);
        const int why = coverage() | (left.stale ? WHY_STALE : 0) | (cut ? WHY_TRUNCATED : 0);
        head(out, why, listed, &left);
        strncat(out, body, SDK_TEXT - strlen(out) - 1);
        status = why ? 2 : 1;
    }
    return status;
}

int sdk_entity_pos(uint64_t id, float *xyz) {
    int ok = 0;
    ZN_LOCKED(held()) {
        const Record *r = source_info & ENTITY_SOURCE_LIFECYCLE ? live_id(id) : NULL;
        if (r && xyz && r->pos_frame == frame) {
            memcpy(xyz, r->pos, sizeof r->pos);
            ok = 1;
        }
    }
    return ok;
}

int sdk_entity_name(uint64_t id, char *out) {
    int ok = 0;
    if (out) {
        out[0] = 0;
    }
    ZN_LOCKED(held()) {
        const Record *r = source_info & ENTITY_SOURCE_LIFECYCLE ? live_id(id) : NULL;
        if (r && out) {
            memcpy(out, r->name, sizeof r->name);
            ok = 1;
        }
    }
    return ok;
}

/* ---- tracked spawns ---- */
static Request *request_place(void) {
    Request *oldest = NULL;
    for (int i = 0; i < REQUESTS; i++) {
        Request *q = &requests[i];
        if (!q->id) {
            return q;
        }
        if (!in_flight(q) && (!oldest || q->id < oldest->id)) {
            oldest = q; /* a finished one, forgotten first by age */
        }
    }
    return oldest;
}

static int spawn_on(void) {
    return (source_info & ENTITY_SOURCE_SPAWN) && source && source->submit;
}

/* a completion that came inside submit, taken for the request now noted */
static void adopt_orphan(Request *q) {
    for (int i = 0; i < ORPHANS; i++) {
        if (orphans[i].used && orphans[i].ticket == q->ticket) {
            orphans[i].used = 0;
            complete(q, orphans[i].actor, orphans[i].has_pos ? orphans[i].pos : NULL);
            return;
        }
    }
}

/* actor.spawn_awake's own checks (a nonempty ID, a finite point 0.5 to 5 m from the player, no load): 1 */
static int spawn_args_ok(const char *name, const float *xyz) {
    uint8_t arg[CREATE_ARG];
    float player[3];
    return spawn_name(name) && strlen(name) < SDK_NAME && xyz && !sdk_loading() && sdk_player_pos(player)
        && spawn_arg(arg, xyz, player);
}

int sdk_actor_spawn_track(const char *name, const float *xyz) {
    int id = 0;
    if (!spawn_args_ok(name, xyz)) {
        return 0; /* refused here: the game not asked, no request */
    }
    ZN_LOCKED(held()) {
        Request *q = spawn_on() ? request_place() : NULL;
        if (!q) {
            break; /* off, or REQUESTS in flight */
        }
        const uint64_t next = *last_request + 1;
        *last_request = next > 0x7fffffff ? 1 : next;
        *q = (Request){.id = (int)*last_request, .made = frame};
        memcpy(q->name, name, strlen(name) + 1);
        id = q->id;
        uint64_t ticket = 0;
        /* not in flight while submit runs (state 0): by_ticket cannot find it half made */
        const int taken = source->submit(name, xyz, &ticket);
        if (taken < 0) {
            *q = (Request){0}; /* the game not asked: no request (its id never used again) */
            id = 0;
            break;
        }
        q->state = SPAWN_STATE_ACCEPTED;
        if (!taken) {
            fail(q, "the game refused it");
        } else if (!ticket || by_ticket(ticket)) {
            fail(q, "its ticket is another request's: no correlation");
            anomalies++;
        } else {
            q->ticket = ticket;
            adopt_orphan(q);
        }
    }
    return id;
}

static const char *const STATE_NAMES[] = {"unknown", "accepted", "pending", "materialized", "failed", "timeout"};

static void state_text(const Request *q, int state, char *out) {
    if (state == SPAWN_STATE_MATERIALIZED) {
        char entity[24] = "-";
        if (q->entity) {
            snprintf(entity, sizeof entity, "%llu", (unsigned long long)q->entity);
        }
        if (q->has_pos) {
            snprintf(
                out,
                SDK_TEXT,
                "materialized %s %s %.2f %.2f %.2f\n",
                entity,
                q->name,
                (double)q->pos[0],
                (double)q->pos[1],
                (double)q->pos[2]
            );
        } else {
            snprintf(out, SDK_TEXT, "materialized %s %s - - -\n", entity, q->name);
        }
    } else if (state == SPAWN_STATE_FAILED || state == SPAWN_STATE_TIMEOUT) {
        snprintf(out, SDK_TEXT, "%s %s: %s\n", STATE_NAMES[state], q->name, q->why);
    } else if (state == SPAWN_STATE_ACCEPTED || state == SPAWN_STATE_PENDING) {
        snprintf(
            out,
            SDK_TEXT,
            "%s %s frames %llu\n",
            STATE_NAMES[state],
            q->name,
            (unsigned long long)(frame - q->made)
        );
    } else {
        snprintf(out, SDK_TEXT, "%s\n", STATE_NAMES[state]);
    }
}

int sdk_actor_spawn_state(int request, char *out) {
    int state = SPAWN_STATE_UNKNOWN;
    ZN_LOCKED(held()) {
        const Request *q = NULL;
        for (int i = 0; i < REQUESTS && !q && request > 0; i++) {
            q = requests[i].id == request && requests[i].state ? &requests[i] : NULL;
        }
        state = q ? q->state : SPAWN_STATE_UNKNOWN;
        if (out) {
            state_text(q, state, out);
        }
    }
    return state;
}
