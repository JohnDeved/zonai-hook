# tests/parity: the scripts' side of the public contract

`make scripts-parity-test` runs offline, without the game: the built `scripts.dylib` and `bulk_markers.dylib` in a stand-in
for the loader, then the checks on what they did. Twice: with the examples as they are, and with the plain JavaScript made
of them, which must put the same on the map. It needs node and `npm ci`'s packages, and fails without them.

What is public has one source each, and scripts get theirs from it:

| Public | Its source | Scripts' runtime | Typings |
| --- | --- | --- | --- |
| the SDK's natives | `include/zonai/natives.def` | the bridge's table, compiled from it (`src/scripts/bridge.m`) | made from it |
| the SDK's events | `include/zonai/events.def` | the same (`context.m`) | made from it |
| names of offsets, answers, buttons, keys | `game.h`, `sdk.h`, `entity_feed.h`, `zonai.h` | `game_offsets.inc`, `zonai_inputs.inc`, made from them | made from them |
| enums, script nodes, game data | `data/game/*.txt` | asked of the SDK by name | made from them |
| the loader's own functions and `sdk.h`'s helpers | their headers | written by hand | `src/scripts/game.base.d.ts`, by hand |

The hand-written row is where scripts could fall behind, so `contract.txt` names each of those functions once: the
scripts' way to it, or why it stays C's. A new one in a header fails the test till it is there; one marked a gap fails it too.

The loader's own workings stay C's: a word of the developer socket, a search through the game's code, files on the Mac, the
loader's commands. They are no part of the gameplay SDK, and a script that had them could do more than change the game.

| File | What it is |
| --- | --- |
| `runtime_test.m` | calls every native from JavaScript and compares what C got and what came back, hears every event, writes down the `game` object's shape; turns a script's switches, sets its values and reads what it was told, and that its timers have no JavaScript run in between; then runs `examples/scripts/dragon_routes.ts` and `missing_armor.ts` beside other owners' markers |
| `check.ts` | the contract against the headers and the runtime, the runtime against `types/game.d.ts` in both directions, what the examples put on the map |
| `switch_store.m`, `switch_store.h` | the loader's own store of the switches (`src/loader/settings.m`) in the stand-in: what the panel and `set` call |
| `contract.txt` | the functions of the public headers, and how scripts have each |
| `scripts/` | the scripts `runtime_test` runs beside the examples: `natives.ts` calls every native and takes every event, `other.ts` has markers that must stay, `wrong.ts` makes the calls that must be refused; `gameplay.ts` and `marks_other.ts` use the loader's gameplay functions, `switches.ts` is told of its switches' changes, `timers.ts` of its values', with timers beside them; `quests.ts` moves the tracking marker (`quest.track`) |
| `world/` | made-up rails, places and finds for the examples. `WORLD=<folder>`: the installed game's (`tools/gen/world.py`) |

Not covered: what a native does in the game (its own test, `sdk_test.c` and the like, or the check in a running game).
