/* The loaded entities' lifecycle and tracked spawns between a binding library and the SDK (src/sdk/entities.c),
   behind the natives entity.list, entity.pos, entity.name, actor.spawn_track and actor.spawn_state.

   Two surfaces, each taken with h->use (valid for good; every entry returns 0 while its provider is out):
   - "entity_source" (ENTITY_SOURCE_VERSION), provided by a binding library (optional/entities/entity_source.c): the
     one that hooks the game's own actor creation and deletion and reads a spawn request's own game handle. The SDK
     takes it; while the binding is out, info() is 0 and the natives answer "unavailable" / 0 (the SDK drops what it
     had: nothing it holds is trusted past the binding).
   - "entity_feed" (ENTITY_FEED_VERSION), provided by the SDK: the binding tells it what happens.

   The binding's contract. It claims a bit only once its places are checked against the game (names.txt words and
   the neighbouring words) and a person attested them after the isolated trial (optional/entities/README.md):
   - LIFECYCLE: created(actor, name) for every actor the game makes, once, before the SDK may ask its position;
     destroyed(actor) for every one it deletes, before its memory is freed; both on the game's main thread.
     pos(actor) reads a live, fed actor's position on the game's main thread (the SDK asks only between the two): 1
     in the world, 2 made but not in it (not entered yet, held by its requester, or taken out: "inactive", counted
     and never listed), 0 not read.
   - FROM_START: the binding saw every actor of the world now loaded made (a reset at the load's start, or every
     actor already there adopted from a list proven complete). Without it entity.list is always "partial".
   - ADOPTED: the actors already there when the binding came were fed through created() from the game's own actor
     list, but that list's completeness is not proven: entity.list says "partial [adopted-unverified]".
   - SPAWN (independent of LIFECYCLE): submit(name, xyz, &ticket) makes the game's own request on the main thread: 1
     when the game took it (native acceptance only), its ticket unique among requests ever made (kept across
     reloads); 0 when the game refused it; -1 when the game was not asked (off its thread, the binding's checks).
     spawn_done(ticket, actor, xyz) at most once per ticket, only from that very request's own game handle read made,
     with the actor's back link to it and the asked name (never inferred from another actor of the name appearing),
     and only once that actor is in the world (made alone is not enough: seen in the game, an actor made for a handle
     stays outside the world, never drawn nor falling); xyz its position read then (NULL: not read). Anything else
     sends nothing: the SDK's deadline makes it a timeout.

   A binding may instead find created() and destroyed() by reading the game's own list again and again, without a hook
   (optional/entities/scan.h): then both come within a few frames, not at the moment itself, an actor made and gone in
   between is never told, positions are as old as the last reading, and it claims ADOPTED, never FROM_START.

   Another generation of the binding (its library reloaded: the surface's entries swapped in place) starts anew: the
   SDK drops the entities (new ids) and fails the requests in flight; nothing is carried over. */
#pragma once
#include <stdint.h>

#define ENTITY_SOURCE_VERSION 1
#define ENTITY_FEED_VERSION   1

/* info()'s bits (0: no binding, or nothing attested) */
enum {
    ENTITY_SOURCE_LIFECYCLE = 1 << 0,  /* created / destroyed / pos keep the contract above */
    ENTITY_SOURCE_FROM_START = 1 << 1, /* it saw every actor of this world made */
    ENTITY_SOURCE_SPAWN = 1 << 2,      /* submit / spawn_done keep the contract above */
    ENTITY_SOURCE_ADOPTED = 1 << 3,    /* the actors there before it came were adopted, completeness not proven */
};

/* pos()'s answers besides 0 */
enum {
    ENTITY_POS_WORLD = 1,    /* in the world */
    ENTITY_POS_INACTIVE = 2, /* made, not in the world */
};

typedef struct {
    int (*info)(void);
    int (*pos)(uint64_t actor, float *xyz);
    int (*submit)(const char *name, const float *xyz, uint64_t *ticket);
} EntitySource;

typedef struct {
    void (*created)(uint64_t actor, const char *name);
    void (*destroyed)(uint64_t actor);
    void (*reset)(void);
    void (*spawn_done)(uint64_t ticket, uint64_t actor, const float *xyz);
} EntityFeed;

/* actor.spawn_state's answers */
enum {
    SPAWN_STATE_UNKNOWN = 0,      /* no such request (or long forgotten) */
    SPAWN_STATE_ACCEPTED = 1,     /* the game took it this frame (native acceptance, nothing made yet) */
    SPAWN_STATE_PENDING = 2,      /* taken, frames since, its own completion not seen yet */
    SPAWN_STATE_MATERIALIZED = 3, /* its own handle's actor in the world (its entity id with the lifecycle) */
    SPAWN_STATE_FAILED = 4,       /* refused by the game, or its completion could not be trusted (why) */
    SPAWN_STATE_TIMEOUT = 5,      /* no completion in ENTITY_SPAWN_DEADLINE frames */
};

#define ENTITY_SPAWN_DEADLINE 600 /* frames */
