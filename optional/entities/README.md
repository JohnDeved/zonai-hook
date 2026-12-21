# Entities: the binding behind entity.* and actor.spawn_track (1.4.3)

`entity_source.dylib` feeds the SDK's `entity.list`, `entity.pos`, `entity.name`, `actor.spawn_track` and
`actor.spawn_state` with the game's own actors (contract: `include/zonai/entity_feed.h`). Without it those natives answer
"unavailable" or 0. `actor.spawn` and `actor.spawn_awake` do not use it.

Build and test, nothing installed:

    make -f Makefile -f optional/entities/build.mk OUT=build/entities entities-test entities-binding

## What it tells

- `entity.list`: the actors in the world (step state 4 or 5), by distance. `inactive` counts those made but not in it.
  Those there before the binding came are adopted from the actor manager's own list. That list lacks actors in step
  state 3 or 6, and no load's start is hooked: the answer is always `partial`, with the reason, never `complete`.
  The text holds 4096 bytes: `truncated` says when it was cut (ask by type or a smaller radius).
- `actor.spawn_track`: a request id; `actor.spawn_state` then goes accepted, pending, materialized (or failed, timeout).
  Matched by the request's own game handle only, never by name or place. An actor made for a handle does not enter the
  world by itself (`main+0x630ac4`): once matched, the game's own `actor_handle_take` lets it go. Materialized means
  that very actor is in the world.

## Trial, then attested

1. Isolated instance only. Put the lines of `names.txt` into its names table and the library into its mods.
2. `tools/zn entity_source` counts, claiming nothing. Expect unnamed, twice, missed, torn, bad-offset 0, adopted > 0.
   `tools/zn entity_source spawn Item_Fruit_A x y z` (0.5 to 5 m from the player): taken, in the world, there to pick up.
3. Only then write its two `attest:` lines (`verified lifecycle ...`, `verified spawn ...`) into
   `<data>/zonai/entity_source.txt`, and `tools/zn again entity_source` or start again. A moved place or another game's
   word makes another print: back in trial.

Limits: a request in flight while the binding is reloaded, or made after its deadline (600 frames), is followed no more
and its actor stays outside the world. Reloading the binding gives every entity a new id.

## Spawns only (for playing beside other mods)

`names.txt`'s `actor_handle_publish` and `actor_handle_take` alone, without the lifecycle's and the list's lines: no hook
is installed (the loader's hook space is small, about 2400 bytes for all mods; the lifecycle takes 160). Then only the
`verified spawn` line is needed. `actor.spawn_state` says `materialized - <type> x y z` (no entity id) and `entity.*`
answers "unavailable". The campfire SDK (`optional/campfire`) takes the same natives: build it as its README says.
