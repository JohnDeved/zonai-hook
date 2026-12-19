# tests: unit tests and the live check's fixtures

Two kinds of tests. `make test` builds each `*_test.c` here into `build/tests/` (with the sanitizers named) and runs
them, no game needed. The live check, `tools/zn.py check --reload-test`, runs the game in a scripted session and loads
the fixtures in `mods/` and `scripts/` into it ([the tools](../docs/re/tools.md#toolsznpy)). Changing Zonai Hook:
[contributing](../docs/contributing.md).

## make test

| File | What it tests | Built with |
| --- | --- | --- |
| `hook_test.c` | the hook engine (`src/hook/hook.c`): each kind of instruction a hook can move gives the same results with a handler; chains (two hooks in order, a prefix returning early, postfixes reading the arguments and changing the result, a postfix on a recursive function); first instructions moved into a trampoline far away; a replacement calling the original, and two chained | the address and undefined-behaviour sanitizers |
| `race_test.c` | a site's chain swapped 100,000 times (one with a handler, then none, as a reload's commit does) while another thread calls the hooked function nonstop: every call gives one of the two results | the thread sanitizer |
| `sdk_test.c` | the SDK's parts that need no game: the node schema (a `nodes.txt` read), the node runner's binding and refusals, the per-save store (values, a slot written and read back), the enums (`game_enums.h`'s hashes, an `enums.txt` read, members by name and value), the `mem` natives (each size, none where nothing can be read, no write where the memory is not writable), the `mem` natives and `game.h`'s writers through the host's `write`, a native's call (`src/lib/natives_call.h`: each kind of argument where AArch64 passes it, too many refused, the signature letters) | the address and undefined-behaviour sanitizers |
| `watch_test.c` | hardware watchpoints (`src/loader/dev/watchpoint.c`): a store watch catches the writing thread once, at its store, with the address; a load watch on a value nobody reads catches nothing | none (the watchpoints take the breakpoint exceptions) |
| `pouch_test.c` | the SDK's pouch tracker (`src/sdk/pouch.c`) on a pouch of its own: a tag following its bow as an earlier bow goes, as the equipped one is used, as the bows are sorted; dropped when its bow breaks, not on one empty read; a material's tag followed by its kind; the store's keys moving with the tags; `pouch_item` for names, lives and the equipped place; the tags off while a save loads and the slot's put back after it | the address and undefined-behaviour sanitizers |
| `freecam_test.c` | `mods/freecam.c`'s hold on the controller, its source included, against a host standing in for the loader's take and the game's frames, controller reads and camera updates: no take-off while a menu has the game (no gameplay camera update for some frames, the SDK's `menu_open`, a settings panel), the take made only by the camera's hook in a running world, given back at a frame once a menu comes while it flies (not for one long frame, nor for quick frames), taken back as the world runs with the buttons held then left out (Plus that closed a menu does not land), landing always (the toggle in a menu, Plus, an unload), a reload keeping only a take that was on | the address and undefined-behaviour sanitizers |
| `stowed_gear_test.c` | `mods/stowed_gear.c`'s parts that need no game, its source included: the toggle chord's file and its reads, the surf's grace, the fade; the scabbards: which of the player's static slots holds one the gear names (any slot; none or two: none taken; a name that only starts another's), and `data/game/sheaths.txt`'s (the Eightfold Blade's three, a bow's quiver, none for a shield) | the address and undefined-behaviour sanitizers |
| `zn_test.c` | `zonai.h`'s helpers against a host of its own: places by name (a missing one refused and logged), a sites table installed in order, the vector registers, an optional site left out, `zn_every` with threads asking at once, `ZN_LOCKED` unlocking on an early return (a mutex and an unfair lock), `vec.h`'s math (directions both ways, easing, `zn_dt`, dead zones) | the thread sanitizer |

## mods: two test libraries

`tools/zn.py check --reload-test` builds these (`tools/zonai/check/variants.py`), loads them together into the running
game and drives them with command lines (`tools/zonai/check/sdk.py`).

| File | What it checks |
| --- | --- |
| `mods/svc_a.c` | the provider: the surface `test`, a frame handler, work queued for the game's thread, an event handler, a socket request (`svc hello`), `sym` and `find`, a prefix on the frame function, and the SDK's nodes as calls (`sdk_nodes`); the commands `svc queue`, `svc delay`, `svc node` |
| `mods/svc_b.c` | the user: the surface `test` from `svc_a` (before and after `svc_a` is unloaded), an event sent to it, and a postfix on the frame function `svc_a` also patches; the commands `svc call`, `svc ping`, `svc count` |

## scripts: the scripts' fixtures

The check copies `scripts/` into the session's scripts folder (`tools/zonai/check/run.py`) and judges the log
(`tools/zonai/check/scripts.py`), with `examples/scripts/cart_surf.ts`, `bow_trigger.ts` and `freecam.ts` (the C mods
as scripts), `recipes.ts` and `survival.ts` (with `lib/food.ts`); it expects `scripts: 18 scripts, 11 patches`. The
script free camera starts switched off (`freecam.on`, in the session's `zonai-mods.txt`): key 0 and the touchpad are the
C one's, but in the scriptcam phase. So does survival (`survival.on`) till its phase: its HUD and drain stay out of the
others.

| File | What it checks |
| --- | --- |
| `scripts/check.js` | the API from JavaScript: natives, a node, game data and `game.later` from a handler; a value; the SDK's events (`store_loaded`, `save_write`, `pouch_changed`, `menu_open`, `menu_close`); `game.enum`, `game.pouch.items` and a game data path; a native with several outs as an object (`pouch.item`); an Execute node's `then`; a prefix on `job_calc_main` called more often than frames; its frames line every `check.every` frames (the check sets 10 while it turns the scripts off and on). The check also edits it, and the scripts must install again |
| `scripts/broken.js` | a script's error as its file and line: a native at the top level gives `broken.js:3: Error: game.player.pos: on the game's thread only (in a handler)`, and the other scripts run on |
| `scripts/typed.ts` | TypeScript: an enum, an interface, a generic class imported from `lib/`, a native in a handler |
| `scripts/thrown.ts` | a TypeScript error at the file's own line (`thrown.ts:12: Error: thrown on line 12`), the types above it taken out |
| `scripts/syntax.ts` | a TypeScript syntax error noted at its line (`syntax.ts:3: ...`), the file left out |
| `scripts/modular.js` | a `.js` file with `import`: made a module like a `.ts` file |
| `scripts/pouch.ts` | the save and the pouch: `store_loaded`, then `game_loaded` once with the bows (and the same bows three seconds later: the pouch was whole), `pouch_item` (a bow's life as the bow phase shoots), `pouch_tag` (the sdk phase's tag on a bow moving with it as an earlier bow leaves the pouch and comes back) |
| `scripts/input.ts` | input and lifecycle: `ready` with an SDK native answering, `game.keep` counting the installs and `stop` before the next one (across the scripts phase's edit); the `key`, `tick` and `command` events; the controller taken (`game.pad.take`) and read with its analog triggers (`game.pad.read`) |
| `scripts/patch.ts` | the patch power, driven by `patch ...` commands: a hook on the camera's up z that skips its instruction once (an after patch sees s17 kept) and reads `sp`, the flags and a w register; natives from the game's thread (`pouch.remove` runs, `pouch.count` is refused); its handle switched off (no calls) and on; a word patch with the game's own word; `game.call` (the game's name hash equals `gd.hash`; refused at the top level); `game.mem`'s other types; `game.shared` and `game.emit` to `input.ts`, to `svc_a`, and `svc_b`'s event back |
| `scripts/lowlevel.ts` | the low-level API: an `after` patch where the game has just computed the camera's up y and z (`lookat_camera_up_z`), the registers read and written back, then the values the game stored from them read through `game.mem` and `game.offsets`; a fault-safe read and write where nothing is mapped; `game.after` on time and `game.cancel`; a switch of its own off and on (logged as it changes), and the Scripts switch stopping every script. The check also drives the ports: `cart_surf.ts`' after sites chained with the C mod's, `bow_trigger.ts` building a stand-in trigger's effect up in 12 steps (`tools/zn dualsense`), the trigger turned off ending it, and the C `bow_trigger` taking it with the script's switch off |
| `scripts/nodes.ts` | the nodes as calls, driven by `nodes check` (the sdk phase): `game.query`'s typed outputs (`Pos` as `[x, y, z]` where `game.player.pos` is), an enum input by its member's name, a string out and one in with spaces, `game.node` by the full name, `game.seq`, `game.execute`'s `then`, and the refusals thrown (no such node, an input it lacks, a wrong type or member, a class the invoker cannot build). `mods/svc_a.c`'s `svc node` makes the same calls from C (`sdk_nodes`) |
| `scripts/hud.ts` | the HUD from a script, driven by `hudtest set` and `hudtest clear` (the vitals phase): a row with a bar and one with a plain text, then all of the script's taken out |
| `scripts/data.ts` | game data as properties, driven by `data check` (the sdk phase): `game.data.Pouch.Bow.Content[0].Life` as `gd.get_int` reads it, the bows' array (its length 14, its names as `game.pouch.items` has them, `map`), a flag written in a handler and read back a frame on (then put back), an enum field by its member's name written back, a struct's fields listed, an unknown name `undefined`, a struct written refused; and, for `lint-ts` only, misspelt names the typings must reject (`@ts-expect-error`: an item, a place, an actor, an enum member, a flag's type) |
| `scripts/clash.js`, `scripts/clash.ts` | two scripts of one name: `clash.js` runs, `clash.ts` is left out with a note and never runs |
| `scripts/lib/tally.ts` | the module `typed.ts` and `modular.js` import (`lib/` is not run as a script). The check edits it too: a module's change installs the scripts again |
| `scripts/tsconfig.json` | for `make lint-ts`: the scripts' compiler options and `types/game.d.ts`; `syntax.ts` and `broken.js` are left out, both broken on purpose |
