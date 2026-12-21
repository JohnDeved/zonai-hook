/* src/sdk/entities.c through its entry points: the natives as the SDK table's slots and as the socket and the scripts
   call them (lib/natives_call.h: the arguments where AArch64 passes them), the surface "entity_feed" the SDK provides
   and a fake binding's "entity_source" it takes, through a host of its own. Off without a verified source; two of a
   type near and far, a type filter, distance order; stable ids (a reused actor address a new id); unloads; stale
   positions; a broken lifecycle, a full table, a cut list, the binding going out, a world reset; spawns: accepted,
   pending, materialized only from the request's own completion (an existing or new actor of the type never), failed
   (refused, given up, another type, claimed, a ticket twice, gone), timeout, concurrent requests completed out of
   order, a completion inside submit; spawns without the lifecycle (materialized from the handle alone, no entity id),
   the local refusals actor.spawn_awake has (loading, no player, out of range, no name: the binding never asked), the
   request ids kept across reloads, two same-type requests at once at two places each its own actor and place, the
   adopted-unverified reason. Nothing of the game's. */
#include "lib/natives_call.h"
#include "sdk/sdk_int.h"
#include <zonai/entity_feed.h>

#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

static int failures;

static void check(const char *what, int ok) {
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    failures += !ok;
}

/* ---- the fake binding: a world of actors, its spawn requests ---- */
enum {
    ACTORS = 4200,
    ASKED = 16,
};

typedef struct {
    float pos[3];
    int unreadable, inactive;
} FakeActor;

static FakeActor world[ACTORS];
static int info_bits;
static int refuse, same_ticket, inline_done, submits;
static int loading, no_player;
static const float PLAYER[3] = {4, 0, 4}; /* the spawn spots below are 0.5 to 5 m from it */

/* what entities.c takes from the rest of the SDK (loads.c, natives.c) */
int sdk_loading(void) {
    return loading;
}

int sdk_player_pos(float *xyz) {
    if (no_player) {
        return 0;
    }
    memcpy(xyz, PLAYER, sizeof PLAYER);
    return 1;
}

static uint64_t next_ticket = 100, last_ticket;
static const EntityFeed *feed;

static uint64_t addr(int i) {
    return 0x7000000ULL + ((uint64_t)i * 0x40);
}

static int b_info(void) {
    return info_bits;
}

static int b_pos(uint64_t actor, float *xyz) {
    const uint64_t i = (actor - 0x7000000ULL) / 0x40;
    if (actor < 0x7000000ULL || i >= ACTORS || world[i].unreadable) {
        return 0;
    }
    memcpy(xyz, world[i].pos, sizeof world[i].pos);
    return world[i].inactive ? ENTITY_POS_INACTIVE : ENTITY_POS_WORLD;
}

static int not_asked; /* the binding's own refusal (off the game's thread): -1 */

static int b_submit(const char *name, const float *xyz, uint64_t *ticket) {
    (void)name;
    (void)xyz;
    submits++;
    if (not_asked) {
        return -1;
    }
    if (refuse) {
        return 0;
    }
    *ticket = last_ticket = same_ticket ? last_ticket : next_ticket++;
    if (inline_done) {
        feed->spawn_done(*ticket, addr(inline_done), NULL); /* the game completing inside the request */
    }
    return 1;
}

static int b_info_again(void) { /* the binding's next generation: another entry in the same table */
    return info_bits;
}

static EntitySource SOURCE = {b_info, b_pos, b_submit};

/* ---- the host: keep, use, provide ---- */
static uint64_t kept_id, kept_request;
static const void *provided;
static char provided_name[32];

static void *h_keep(const char *key, size_t size) {
    if (size != sizeof kept_id) {
        return NULL;
    }
    return strcmp(key, "entities.next_id") == 0      ? &kept_id
         : strcmp(key, "entities.last_request") == 0 ? &kept_request
                                                     : NULL;
}

static const void *h_use(const char *name, int version) {
    return strcmp(name, "entity_source") == 0 && version == ENTITY_SOURCE_VERSION ? &SOURCE : NULL;
}

static int h_provide(const char *name, int version, const void *table, size_t size) {
    snprintf(provided_name, sizeof provided_name, "%s", name);
    provided = version == ENTITY_FEED_VERSION && size == sizeof(EntityFeed) ? table : NULL;
    return provided != NULL;
}

/* ---- the natives: the SDK table's slots, and the socket's / scripts' call ---- */
static SDK sdk;
static char text[SDK_TEXT];
static const float LINK[3] = {0, 0, 0};

/* entity.list as tools/zn call and game.entity.list place it: x0 xyz, s0 radius, x1 type, x2 out */
static int list_called(const float *xyz, float radius, const char *type) {
    ZNCallFrame k = {0};
    (void)zn_call_int(&k, (uint64_t)(uintptr_t)xyz);
    (void)zn_call_float(&k, radius);
    (void)zn_call_int(&k, (uint64_t)(uintptr_t)type);
    (void)zn_call_int(&k, (uint64_t)(uintptr_t)text);
    return (int)zn_call_invoke((uintptr_t)sdk.entity_list, &k);
}

static int last_status;
static int listed_in_head(int status);

/* entity.list: how many the head says it listed (-1 unavailable); its status (1 complete, 2 partial) checked */
static int list(float radius, const char *type) {
    const int direct = sdk.entity_list(LINK, radius, type, text);
    char first[SDK_TEXT];
    memcpy(first, text, sizeof first);
    const int called = list_called(LINK, radius, type);
    if (direct != called || strcmp(first, text) != 0) {
        check("the table's slot and the call agree", 0);
    }
    last_status = called;
    const int status_ok = called == -1 ? strncmp(text, "unavailable", 11) == 0
                        : called == 1  ? strncmp(text, "complete", 8) == 0
                                       : called == 2 && strncmp(text, "partial", 7) == 0;
    if (!status_ok) {
        check("entity.list's status (1 complete, 2 partial, -1 unavailable) matches its head, never 0", 0);
    }
    return listed_in_head(called);
}

static void place(int i, float x, float y, float z) {
    world[i].pos[0] = x;
    world[i].pos[1] = y;
    world[i].pos[2] = z;
}

static void spawn_actor(int i, const char *name, float x, float y, float z) {
    place(i, x, y, z);
    world[i].unreadable = 0;
    feed->created(addr(i), name);
}

/* the id listed on line `n` (1: the first after the head), 0 for none */
static uint64_t id_on(int n) {
    const char *at = text;
    for (int i = 0; i < n && at; i++) {
        at = strchr(at, '\n');
        at = at ? at + 1 : NULL;
    }
    unsigned long long id = 0;
    return at && sscanf(at, "%llu", &id) == 1 ? id : 0;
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

static void world_reset(int bits) {
    feed->reset();
    memset(world, 0, sizeof world);
    info_bits = bits;
    entities_frame();
}

#define FULL (ENTITY_SOURCE_LIFECYCLE | ENTITY_SOURCE_FROM_START | ENTITY_SOURCE_SPAWN)

static void test_install_and_off(void) {
    const ZNHost h = {.keep = h_keep, .use = h_use, .provide = h_provide};
    check("installed: entity_feed provided", entities_init(&h) && strcmp(provided_name, "entity_feed") == 0);
    feed = provided;
    sdk.entity_list = sdk_entity_list;
    sdk.entity_pos = sdk_entity_pos;
    sdk.entity_name = sdk_entity_name;
    sdk.actor_spawn_track = sdk_actor_spawn_track;
    sdk.actor_spawn_state = sdk_actor_spawn_state;
    entities_frame();
    check(
        "no binding: list unavailable (-1), says why",
        list(10, "") == -1 && strcmp(text, "unavailable [no-verified-lifecycle-source]\n") == 0
    );
    check("no binding: spawn_track off (0)", sdk.actor_spawn_track("Test_Wood", (const float[3]){5, 0, 5}) == 0);
    info_bits = ENTITY_SOURCE_LIFECYCLE | ENTITY_SOURCE_FROM_START;
    entities_frame();
    check(
        "lifecycle without spawn: spawn_track still off",
        sdk.actor_spawn_track("Test_Wood", (const float[3]){5, 0, 5}) == 0
    );
    check("bad arguments: unavailable, said", list(0, "") == -1 && head_is("unavailable [bad-arguments]"));
}

static void test_near_far_and_ids(void) {
    world_reset(FULL);
    spawn_actor(1, "Test_Wood", 0, 0, 54);
    spawn_actor(2, "Test_Wood", 3, 0, 0);
    spawn_actor(3, "Test_Rock", 1, 0, 0);
    entities_frame();
    check(
        "two of a type, any distance: both, nearest first",
        list(INFINITY, "Test_Wood") == 2 && head_is("complete frame")
            && strstr(text, " Test_Wood 3.00 0.00 0.00 3.00\n") && strstr(text, " Test_Wood 0.00 0.00 54.00 54.00\n")
    );
    const uint64_t near = id_on(1), far = id_on(2);
    check(
        "their ids: two, stable order by distance",
        near && far && near != far && strstr(text, "\n") < strstr(text, " 3.00\n")
    );
    check(
        "within 50 m: the near one, the far one outside",
        list(50, "Test_Wood") == 1 && id_on(1) == near && strstr(text, "listed 1 outside 1 stale 0")
    );
    check(
        "any type within 50 m: the rock (1 m) then the near wood; the far one outside",
        list(50, "") == 2 && strstr(text, "Test_Rock 1.00") < strstr(text, "Test_Wood 3.00")
            && strstr(text, "outside 1")
    );
    check("any type, any distance: all three", list(INFINITY, "") == 3);
    check("no address in the text", strstr(text, "0x") == NULL && strstr(text, "117440") == NULL);

    place(2, 4, 0, 0); /* it moves */
    float p[3];
    check("between snapshots: the last snapshot's position", sdk.entity_pos(near, p) && p[0] == 3);
    entities_frame();
    check(
        "the next snapshot: the new one, the same id",
        sdk.entity_pos(near, p) && p[0] == 4 && list(50, "Test_Wood") == 1 && id_on(1) == near
    );
    char name[SDK_NAME];
    check("its type by id", sdk.entity_name(far, name) && strcmp(name, "Test_Wood") == 0);

    feed->destroyed(addr(1)); /* the far one unloads */
    entities_frame();
    check(
        "unloaded: not listed, its id answers nothing",
        list(INFINITY, "Test_Wood") == 1 && !sdk.entity_pos(far, p) && !sdk.entity_name(far, name)
    );
    spawn_actor(1, "Test_Wood", 0, 0, 54); /* the same address made again */
    entities_frame();
    check(
        "the address reused: a new id, the old never again",
        list(INFINITY, "Test_Wood") == 2 && id_on(2) != far && id_on(2) > far && !sdk.entity_pos(far, p)
    );
    check("complete still", head_is("complete"));
}

static void test_partial(void) {
    float p[3];
    world_reset(FULL);
    spawn_actor(1, "Test_Wood", 1, 0, 0);
    spawn_actor(2, "Test_Wood", 2, 0, 0);
    entities_frame();
    world[2].unreadable = 1;
    entities_frame();
    list(10, "Test_Wood");
    const uint64_t one = id_on(1);
    check(
        "a position not read this frame: left out, stale, partial",
        strstr(text, "partial frame") == text && strstr(text, "[stale]") && strstr(text, "listed 1 outside 0 stale 1")
    );
    check("its id: no position (none old given)", sdk.entity_pos(one + 1, p) == 0);
    check(
        "just made, no snapshot yet: stale too",
        (spawn_actor(3, "Test_Rock", 0, 0, 0), list(10, "Test_Rock")) == 0 && strstr(text, "stale 1")
    );

    feed->destroyed(addr(99)); /* a destroyed for no entity */
    entities_frame();
    list(10, "Test_Rock");
    check("a broken lifecycle: partial [anomaly]", strstr(text, "[anomaly]") != NULL);
    feed->created(addr(3), "Test_Rock"); /* created twice: the first entity ends */
    entities_frame();
    check("created twice: one entity, partial", list(10, "Test_Rock") == 1 && strstr(text, "anomaly"));

    world_reset(ENTITY_SOURCE_LIFECYCLE); /* attached late */
    spawn_actor(1, "Test_Wood", 1, 0, 0);
    entities_frame();
    check("attached late: partial [attached-late]", list(10, "") == 1 && strstr(text, "[attached-late]"));

    world_reset(FULL);
    for (int i = 0; i < 200; i++) {
        spawn_actor(i + 1, "Test_Wood", (float)i * 0.01F, 0, 0);
    }
    entities_frame();
    const int n = list(10, "Test_Wood");
    check(
        "more than the text holds: cut, partial [truncated], whole lines",
        n > 10 && n < 200 && strstr(text, "[truncated]") && text[strlen(text) - 1] == '\n' && strlen(text) < SDK_TEXT
    );

    world_reset(FULL);
    for (int i = 0; i < 4097; i++) {
        spawn_actor(i + 1, "Test_Wood", 0, 0, 0);
    }
    entities_frame();
    check("a full table: partial [overflow]", list(1, "Test_Wood") >= 0 && strstr(text, "overflow"));

    world_reset(FULL);
    spawn_actor(1, "Test_Wood", 1, 0, 0);
    entities_frame();
    list(10, "");
    const uint64_t before = id_on(1);
    info_bits = 0; /* the binding goes out */
    entities_frame();
    check("the binding out: unavailable, ids end", list(10, "") == -1 && !sdk.entity_pos(before, p));
    info_bits = ENTITY_SOURCE_LIFECYCLE; /* back mid-world */
    entities_frame();
    check("back mid-world: nothing old, partial (late)", list(10, "") == 0 && strstr(text, "attached-late"));
    info_bits = FULL; /* back, even claiming it saw the world from its start */
    entities_frame();
    spawn_actor(2, "Test_Wood", 1, 0, 0);
    entities_frame();
    check(
        "back claiming from start, no reset since: still partial (late)",
        list(10, "") == 1 && strstr(text, "partial") == text && strstr(text, "attached-late")
    );
    feed->reset(); /* the next load */
    spawn_actor(3, "Test_Wood", 1, 0, 0);
    entities_frame();
    check("after the next load's reset: complete again", list(10, "") == 1 && head_is("complete"));
}

/* ---- spawns ---- */
static int state(int q) {
    return sdk.actor_spawn_state(q, text);
}

/* actor.spawn_track as called: x0 name, x1 xyz */
static int track(const char *name, const float *xyz) {
    ZNCallFrame k = {0};
    (void)zn_call_int(&k, (uint64_t)(uintptr_t)name);
    (void)zn_call_int(&k, (uint64_t)(uintptr_t)xyz);
    return (int)zn_call_invoke((uintptr_t)sdk.actor_spawn_track, &k);
}

static void test_spawn_never_inferred(void) {
    const float at[3] = {5, 0, 5};
    world_reset(FULL);
    spawn_actor(1, "Test_Wood", 5, 0, 5); /* one already there */
    entities_frame();
    const int q = track("Test_Wood", at);
    check(
        "taken: accepted this frame (acceptance only)",
        q > 0 && state(q) == SPAWN_STATE_ACCEPTED && strcmp(text, "accepted Test_Wood frames 0\n") == 0
    );
    entities_frame();
    check("a frame on: pending", state(q) == SPAWN_STATE_PENDING);
    spawn_actor(2, "Test_Wood", 5, 0, 5); /* a new one of the type appears there, with no completion */
    entities_frame();
    check("an existing or new one of the type: still pending", state(q) == SPAWN_STATE_PENDING);
    for (int i = 0; i < ENTITY_SPAWN_DEADLINE; i++) {
        entities_frame();
    }
    check("no completion: timeout, said why", state(q) == SPAWN_STATE_TIMEOUT && strstr(text, "no completion"));
    feed->spawn_done(last_ticket, addr(2), NULL);
    entities_frame();
    check("a completion after the timeout: still timeout", state(q) == SPAWN_STATE_TIMEOUT);
    check("an unknown request: 0", state(9999) == SPAWN_STATE_UNKNOWN && strcmp(text, "unknown\n") == 0);
}

static void test_spawn_materialized(void) {
    const float at[3] = {5, 0, 5};
    char name[SDK_NAME];
    world_reset(FULL);
    spawn_actor(1, "Test_Wood", 5, 0, 5);
    entities_frame();
    list(INFINITY, "Test_Wood");
    const uint64_t there = id_on(1); /* the one there before */
    const int q = track("Test_Wood", at);
    const uint64_t t = last_ticket;
    spawn_actor(2, "Test_Wood", 5, 0.1F, 5);
    feed->spawn_done(t, addr(2), (const float[3]){5, 0.1F, 5});
    entities_frame();
    unsigned long long id = 0;
    check(
        "its own completion, its actor an entity: materialized with its id, type and the place it was made",
        state(q) == SPAWN_STATE_MATERIALIZED && sscanf(text, "materialized %llu Test_Wood 5.00 0.10 5.00\n", &id) == 1
            && sdk.entity_name(id, name) && strcmp(name, "Test_Wood") == 0
    );
    check("that id is the new one, not the one there before", there && id != there);

    const int r = track("Test_Wood", at); /* completion before created */
    feed->spawn_done(last_ticket, addr(3), NULL);
    entities_frame();
    check("completed, not yet an entity: pending", state(r) == SPAWN_STATE_PENDING);
    spawn_actor(3, "Test_Wood", 5, 0, 5);
    check("then made: materialized", state(r) == SPAWN_STATE_MATERIALIZED);

    const int a = track("Test_Wood", at), b = track("Test_Wood", at); /* two at once, the same place and type */
    const uint64_t ta = last_ticket - 1, tb = last_ticket;
    spawn_actor(4, "Test_Wood", 5, 0, 5);
    spawn_actor(5, "Test_Wood", 5, 0, 5);
    feed->spawn_done(tb, addr(5), NULL); /* out of order */
    feed->spawn_done(ta, addr(4), NULL);
    unsigned long long ia = 0, ib = 0;
    state(a);
    sscanf(text, "materialized %llu", &ia);
    state(b);
    sscanf(text, "materialized %llu", &ib);
    check("two at once, completed out of order: each its own entity", ia && ib && ia != ib && ib == ia + 1);

    inline_done = 6; /* the game completes inside the request */
    const int c = track("Test_Wood", at);
    inline_done = 0;
    spawn_actor(6, "Test_Wood", 5, 0, 5);
    check("completed inside the request: kept, then materialized", state(c) == SPAWN_STATE_MATERIALIZED);
}

static void test_spawn_failures(void) {
    const float at[3] = {5, 0, 5};
    world_reset(FULL);
    refuse = 1;
    const int q = track("Test_Wood", at);
    refuse = 0;
    check(
        "refused by the game: a request id, failed, said why",
        q > 0 && state(q) == SPAWN_STATE_FAILED && strcmp(text, "failed Test_Wood: the game refused it\n") == 0
    );
    const int g = track("Test_Wood", at);
    feed->spawn_done(last_ticket, 0, NULL);
    check("given up: failed", state(g) == SPAWN_STATE_FAILED && strstr(text, "gave up"));
    const int o = track("Test_Wood", at);
    spawn_actor(1, "Test_Rock", 5, 0, 5);
    feed->spawn_done(last_ticket, addr(1), NULL);
    check("completed with another type: failed", state(o) == SPAWN_STATE_FAILED && strstr(text, "another type"));
    const int m = track("Test_Wood", at);
    spawn_actor(2, "Test_Wood", 5, 0, 5);
    feed->spawn_done(last_ticket, addr(2), NULL);
    const int n = track("Test_Wood", at);
    feed->spawn_done(last_ticket, addr(2), NULL); /* the same actor for another request */
    check(
        "an actor claimed already: the second failed",
        state(m) == SPAWN_STATE_MATERIALIZED && state(n) == SPAWN_STATE_FAILED && strstr(text, "another request's")
    );
    const int x = track("Test_Wood", at);
    same_ticket = 1;
    const int y = track("Test_Wood", at);
    same_ticket = 0;
    check(
        "a ticket twice: the second failed (no correlation)",
        state(y) == SPAWN_STATE_FAILED && strstr(text, "ticket") && state(x) == SPAWN_STATE_ACCEPTED
    );
    feed->spawn_done(last_ticket, addr(7), NULL);
    feed->destroyed(addr(7));
    check("its actor gone before it was an entity: failed", state(x) == SPAWN_STATE_FAILED && strstr(text, "gone"));
    const int w = track("Test_Wood", at);
    world_reset(FULL);
    check("a world reset: in flight failed", state(w) == SPAWN_STATE_FAILED && strstr(text, "load"));
    const int z = track("Test_Wood", at);
    info_bits = ENTITY_SOURCE_LIFECYCLE | ENTITY_SOURCE_FROM_START; /* the spawn route unverified now */
    entities_frame();
    check(
        "spawn unverified: new requests off, one in flight failed (its completion can no longer come)",
        track("Test_Wood", at) == 0 && state(z) == SPAWN_STATE_FAILED
            && strstr(text, "unconfirmable: the spawn binding withdrew")
    );
}

/* the spawn part alone (the lifecycle not attested): acceptance and creation kept apart, each request materialized
   from its own completion only, with its own actor's place; no entity id; entity.list stays unavailable */
static void test_spawn_without_lifecycle(void) {
    const float a_at[3] = {5, 0, 5}, b_at[3] = {3, 0, 5};
    world_reset(ENTITY_SOURCE_SPAWN);
    const int a = track("Test_Wood", a_at), b = track("Test_Wood", b_at); /* two of a type at once */
    const uint64_t ta = last_ticket - 1, tb = last_ticket;
    check("two at once: two request ids, both accepted", a > 0 && b == a + 1 && state(a) == SPAWN_STATE_ACCEPTED);
    entities_frame();
    feed->spawn_done(999999, addr(40), (const float[3]){5, 0, 5}); /* another request's completion (not ours) */
    entities_frame();
    check(
        "another ticket's completion: both still pending",
        state(a) == SPAWN_STATE_PENDING && state(b) == SPAWN_STATE_PENDING
    );
    feed->spawn_done(tb, addr(31), (const float[3]){3, 0.2F, 5}); /* out of order */
    feed->spawn_done(ta, addr(30), (const float[3]){5, 0.2F, 5});
    char a_text[SDK_TEXT];
    state(a);
    memcpy(a_text, text, sizeof a_text);
    state(b);
    check(
        "without the lifecycle: each materialized at its own place, no entity id ('-')",
        strcmp(a_text, "materialized - Test_Wood 5.00 0.20 5.00\n") == 0
            && strcmp(text, "materialized - Test_Wood 3.00 0.20 5.00\n") == 0
    );
    check("without the lifecycle: entity.list unavailable", list(INFINITY, "") == -1);
    const int c = track("Test_Wood", a_at);
    for (int i = 0; i <= ENTITY_SPAWN_DEADLINE; i++) {
        entities_frame();
    }
    check(
        "no completion: timeout, said",
        state(c) == SPAWN_STATE_TIMEOUT && strstr(text, "timeout Test_Wood: no completion")
    );
}

/* actor.spawn_awake's own checks before the game is asked: 0, no request, the binding never called */
static void test_local_refusals(void) {
    world_reset(FULL);
    const int before = submits;
    char long_name[SDK_NAME + 8];
    memset(long_name, 'A', sizeof long_name - 1);
    long_name[sizeof long_name - 1] = 0;
    loading = 1;
    const int while_loading = track("Test_Wood", (const float[3]){5, 0, 5});
    loading = 0;
    no_player = 1;
    const int without_player = track("Test_Wood", (const float[3]){5, 0, 5});
    no_player = 0;
    check(
        "refused here (0), the game never asked: loading, no player, too near, too far, no name, NaN, a long name",
        while_loading == 0 && without_player == 0 && track("Test_Wood", (const float[3]){4.2F, 0, 4}) == 0
            && track("Test_Wood", (const float[3]){10, 0, 4}) == 0 && track("", (const float[3]){5, 0, 5}) == 0
            && track(NULL, (const float[3]){5, 0, 5}) == 0 && track("Test_Wood", (const float[3]){NAN, 0, 5}) == 0
            && track(long_name, (const float[3]){5, 0, 5}) == 0 && track("Test_Wood", NULL) == 0 && submits == before
    );
    check("in range again: asked", track("Test_Wood", (const float[3]){5, 0, 5}) > 0 && submits == before + 1);
    not_asked = 1;
    const int unasked = track("Test_Wood", (const float[3]){5, 0, 5});
    not_asked = 0;
    check("the binding did not ask the game (-1): no request id, not \"refused\"", unasked == 0);
}

/* with the lifecycle: two same-type requests at two places beside an unrelated one of the type; each id its own */
static void test_spawn_distinct_with_lifecycle(void) {
    world_reset(FULL);
    spawn_actor(50, "Test_Wood", 4, 0, 5); /* unrelated, between the two spots */
    entities_frame();
    list(INFINITY, "Test_Wood");
    const uint64_t unrelated = id_on(1);
    const int a = track("Test_Wood", (const float[3]){5, 0, 5}), b = track("Test_Wood", (const float[3]){3, 0, 5});
    const uint64_t ta = last_ticket - 1, tb = last_ticket;
    spawn_actor(52, "Test_Wood", 3, 0, 5);
    spawn_actor(51, "Test_Wood", 5, 0, 5);
    feed->spawn_done(ta, addr(51), (const float[3]){5, 0, 5});
    feed->spawn_done(tb, addr(52), (const float[3]){3, 0, 5});
    entities_frame();
    unsigned long long ia = 0, ib = 0;
    state(a);
    const int sa = sscanf(text, "materialized %llu Test_Wood 5.00", &ia);
    state(b);
    const int sb = sscanf(text, "materialized %llu Test_Wood 3.00", &ib);
    float pa[3] = {0}, pb[3] = {0};
    check(
        "two same-type at once: two entities, neither the unrelated one, each at its own place",
        sa == 1 && sb == 1 && ia != ib && ia != unrelated && ib != unrelated && sdk.entity_pos(ia, pa) && pa[0] == 5
            && sdk.entity_pos(ib, pb) && pb[0] == 3
    );
    check("all three listed, three ids", list(INFINITY, "Test_Wood") == 3);
}

/* the actors there before the binding adopted from a list not proven complete: partial, said so */
static void test_adopted_reason(void) {
    world_reset(ENTITY_SOURCE_LIFECYCLE | ENTITY_SOURCE_ADOPTED);
    spawn_actor(1, "Test_Wood", 1, 0, 0);
    entities_frame();
    check(
        "adopted, completeness not proven: partial [adopted-unverified], not attached-late",
        list(10, "") == 1 && head_is("partial frame") && strstr(text, "[adopted-unverified]")
            && !strstr(text, "attached-late")
    );
    info_bits = ENTITY_SOURCE_LIFECYCLE | ENTITY_SOURCE_FROM_START | ENTITY_SOURCE_ADOPTED;
    entities_frame();
    check("from the start and a reset seen: complete", list(10, "") == 1 && head_is("complete"));
}

/* while a save loads no position is read: the list says stale, then reads again */
static void test_no_reads_while_loading(void) {
    world_reset(FULL);
    spawn_actor(1, "Test_Wood", 1, 0, 0);
    entities_frame();
    loading = 1;
    place(1, 2, 0, 0);
    entities_frame();
    check(
        "a save loading: no read, stale, partial",
        list(10, "") == 0 && head_is("partial") && strstr(text, "stale 1")
    );
    loading = 0;
    entities_frame();
    float p[3];
    list(10, "");
    check("the load over: read again", sdk.entity_pos(id_on(1), p) && p[0] == 2 && head_is("complete"));
}

/* the natives marked (any thread) read only the snapshot: a thread listing while the main thread feeds and snapshots */
static atomic_int stop_reader;
static int reader_ok = 1;

static void *reader(void *arg) {
    (void)arg;
    char own[SDK_TEXT];
    float p[3];
    while (!atomic_load(&stop_reader)) {
        const int n = sdk_entity_list(LINK, INFINITY, "Test_Wood", own);
        reader_ok &= (n == 1 && strncmp(own, "complete", 8) == 0) || (n == 2 && strncmp(own, "partial", 7) == 0);
        (void)sdk_entity_pos(1, p);
    }
    return NULL;
}

static void test_threads(void) {
    pthread_t t;
    world_reset(FULL);
    atomic_store(&stop_reader, 0);
    pthread_create(&t, NULL, reader, NULL);
    for (int round = 0; round < 300; round++) {
        spawn_actor(1 + (round % 50), "Test_Wood", (float)round, 0, 0);
        entities_frame();
        feed->destroyed(addr(1 + ((round + 25) % 50)));
    }
    atomic_store(&stop_reader, 1);
    pthread_join(t, NULL);
    check("listing on another thread while fed and snapshotted: always a whole answer", reader_ok);
}

static void test_inactive(void) {
    float p[3];
    world_reset(FULL);
    spawn_actor(1, "Test_Wood", 1, 0, 0);
    spawn_actor(2, "Test_Wood", 2, 0, 0);
    world[2].inactive = 1;
    entities_frame();
    check(
        "made but not in the world: counted inactive, not listed, still complete",
        list(10, "Test_Wood") == 1 && strstr(text, "listed 1 outside 0 stale 0 inactive 1") && head_is("complete")
    );
    const uint64_t one = id_on(1);
    check("its id still answers", sdk.entity_pos(one + 1, p) == 1 && p[0] == 2);
    world[2].inactive = 0;
    entities_frame();
    check("in the world: listed, the same id", list(10, "Test_Wood") == 2 && id_on(2) == one + 1);
    world[2] = (FakeActor){0};
}

static void test_binding_reloaded(void) {
    float p[3];
    world_reset(FULL);
    spawn_actor(1, "Test_Wood", 1, 0, 0);
    entities_frame();
    list(10, "Test_Wood");
    const uint64_t old = id_on(1);
    const int q = sdk.actor_spawn_track("Test_Wood", (const float[3]){4, 1, 5});
    SOURCE.info = b_info_again;
    spawn_actor(1, "Test_Wood", 1, 0, 0); /* the new generation adopts it, before the SDK's next frame */
    entities_frame();
    check(
        "the binding reloaded: every entity anew, no anomaly, no doubles",
        list(10, "Test_Wood") == 1 && id_on(1) > old && !sdk.entity_pos(old, p) && !strstr(text, "anomaly")
    );
    check("and not complete: this load's start not seen by it", head_is("partial"));
    check(
        "its requests in flight: failed, not guessed",
        q > 0 && sdk.actor_spawn_state(q, text) == SPAWN_STATE_FAILED && strstr(text, "installed again")
    );
    SOURCE.info = b_info;
    entities_frame();
}

static void test_ids_kept(void) {
    check("the id counter lives in the host's kept memory (an SDK reload goes on from it)", kept_id > 4000);
    check("the request counter too: request ids are not reused after a reload", kept_request > 10);
}

int main(void) {
    test_install_and_off();
    test_near_far_and_ids();
    test_partial();
    test_spawn_never_inferred();
    test_spawn_materialized();
    test_spawn_failures();
    test_spawn_without_lifecycle();
    test_local_refusals();
    test_spawn_distinct_with_lifecycle();
    test_adopted_reason();
    test_no_reads_while_loading();
    test_inactive();
    test_binding_reloaded();
    test_threads();
    test_ids_kept();
    printf("%s\n", failures ? "FAILED" : "all passed");
    return failures ? 1 : 0;
}
