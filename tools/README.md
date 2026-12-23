# tools: the command-line tools

`tools/zn` is the developer's interface: the game's main without the game, and the running game through the loader's
socket. `tools/zn.py` installs Zonai Hook, runs the game in scripted sessions (the checks, research), updates upstream
and starts new mods and scripts; its code is the package `zonai/`. `gen/` makes the generated headers, typings and
docs; `re/` reads the game's files and drives Ghidra. Every command with its usage: [the tools](../docs/re/tools.md);
how they are used together: [the RE workflow](../docs/re/workflow.md).

| File | What it does |
| --- | --- |
| `zn` | `tools/zn <command>`: a request to the running game's socket (`<data>/zonai/dev.sock`, `ZONAI_SOCK`), and the static commands on `main.patched.bin` (`strings`, `xref --static`, `callers`, `func`, `scan --static`, `dis --static`, `funcs`, `diff`, `decomp`, `name`, `romfs`) |
| `zn.py` | `tools/zn.py <command>` (`install`, `check`, `session`, `update`, `reload`, `rehearse`, `bench`, `new`, `world`): runs `zonai/cli.py` |
| `build.ts` | what is made from the repository's TypeScript (`npm run build`): `src/scripts/prelude.inc` from `prelude.ts`, the example scripts as plain JavaScript in `build/scripts`; `--check`: whether `prelude.inc` is current |
| `vendor-sucrase.sh` | `third_party/sucrase/sucrase.min.js` made again from npm (Sucrase bundled for JavaScriptCore by esbuild), with its licenses; for whoever updates it |
| `requirements-dev.txt` | the Python tools `make dev-tools` puts in `.venv`: ruff, mypy, vulture, lizard |

## zonai: tools/zn.py's package

| File | What it does |
| --- | --- |
| `zonai/__init__.py` | the package; its docstring is `zn.py -h`'s summary of the commands |
| `zonai/cli.py` | the command line: each command's options, the refusal while a game runs |
| `zonai/common.py` | what every part shares: the folders, running programs, saying things, the switches (from the `ZN_MOD` lines), the game's main |
| `zonai/install.py` | `install`: the build, the loader and libraries as start versions, the data the SDK reads (`names.txt`, `nodes.txt`, `gamedata.txt`, `enums.txt`), `bow_fuse`'s icons, the scripts' typings, the app's `Info.plist`; an old `homebrew` folder moved once |
| `zonai/world.py` | the map data (`rails.txt`, `places.txt`, `finds.txt`, `world.json`: what they were made from) for `install`, the sessions and `make reload` (`zn.py world`): made where it is missing, damaged or out of date, whole or not at all |
| `zonai/game.py` | a game on a copy of the save: its folder, environment, input and socket; `session` |
| `zonai/rehearsal.py` | `zn.py rehearse`: `update` on clones in one new folder, in a macOS sandbox that lets it write there alone; what it refuses, and the checks on what it left |
| `zonai/campfire.py` | the optional campfire in an installation: its SDK built, its names, its files made (`optional/campfire/gen/place.py`), put in place and known again |
| `zonai/reload.py` | `zn.py reload` (`make reload`): what was built into the running game, the SDK with the campfire when the game has it, then new map data |
| `zonai/isolation.py` | a check's or session's game kept off the installation: only disposable copies taken, its folders and environment, its proof from the log and the installation's files |
| `zonai/light.py` | the light game of `check` and `session` (640x360, 30 fps, silent): its environment and frame lock, what it refuses, and its proof from the game's log and frames |
| `zonai/update.py` | `update`: upstream's latest into the app, backed up, installed and checked (and benchmarked), the backup put back on a failure |
| `zonai/bench.py` | `bench`: A B B A on a fixed camera route; B fails when it is slower than the noise |
| `zonai/new.py` | `new`: a mod (`mods/<name>.c`) or a script (`<data>/zonai/scripts/<name>.ts`) from a template |
| `zonai/check/__init__.py` | `check`'s package: the scripted session's phases and their checks, one module each |
| `zonai/check/run.py` | `check`: the session prepared (the scripts of `tests/scripts` copied in, the test libraries built), its phases driven in order (all, or `--only`'s), each timed, then judged into `result.json` |
| `zonai/check/play.py` | the running check: commands, input and socket requests, each followed by a wait on what it caused, never on time: a line in the loader's log (or a mark once the loader ran every command before it), an event after a sequence number (the socket's `await`: the SDK's, the pad's `pad_done`), the game's frames |
| `zonai/check/fixture.py` | the test save made ready: each slot read (`progress.sav`), the newest that has what the phases need played, or the check ended with what is missing |
| `zonai/check/basic.py` | every mod in, the old data folder moved, upstream's prompts through the loader's hook; the save's load (`game_loaded`); the free camera flying and letting go, and the script one (`examples/scripts/freecam.ts`, the scriptcam phase: kept flying across an install, its minimap and world patches) |
| `zonai/check/bow.py` | the bow fuse: fused from the menu, its cost once, its arrows, its icon; reloaded, unloaded and back with its fuse kept |
| `zonai/check/reload.py` | the reload tests (reloads while flying, refusals, keep, start, latest, unloads) and the developer socket (read, dis, window, trace, watch) |
| `zonai/check/sdk.py` | the SDK: the test libraries in `tests/mods`, the natives, nodes, game data, enums, events and the store through the socket; the nodes as calls (`svc node`, `nodes check`) and `game.data` (`data check`) |
| `zonai/check/scripts.py` | the scripts in `tests/scripts`: natives, a node, a patch, `game.later`, errors, TypeScript, modules, an edit installing them again |
| `zonai/check/input.py` | input: the free camera toggled by key 0 and a touchpad tap (the socket's `key` and `tick` stand-ins), the scripts' `key`, `tick` and `command` events, their take and read of the controller with its analog triggers |
| `zonai/check/patches.py` | the scripts' patch power (`tests/scripts/patch.ts` by its commands): skip, sp, flags, w; natives from a patch on the game's thread; a handle switched off and on; `game.call`; `game.mem`'s other types and a word patch; scripts and libraries talking (`game.emit`, `game.shared`) |
| `zonai/check/vitals.py` | the player's life and stamina set through the natives and read back by the game's own query and game data, then put back; a script's HUD rows (`tests/scripts/hud.ts`) listed by the loader's `hud` command, then gone |
| `zonai/check/survival.py` | the survival mod (`examples/scripts/survival.ts`, switched on for it): its meters in the HUD, drained, filled by eating, drinking, shallow water and sleep, a starving Link's slower walk (the W key), an empty meter's quarter heart, the meters kept across an install and with the slot (the recipes' autosave) |
| `zonai/check/recipes.py` | the recipes (`examples/scripts/recipes.ts` by its commands, last: it moves the player): the player's place and gear, the time of day, a move, rupees, the pouch, an actor spawned, a flag, each read back |
| `zonai/check/variants.py` | the libraries the reload tests load: a broken `cart_surf`, a test mod, an old-ABI library, a `freecam` from elsewhere, `tests/mods`' two |
| `zonai/check/util.py` | reading the session's log (between its `mark` lines, a library's generation before a mark) and the socket's answers |
| `zonai/templates/mod.c` | `new mod`'s template: a mod that works as written |
| `zonai/templates/script.ts` | `new script`'s template: a note with Link's position every so many seconds, a value in the panel |

## gen: the generators

| File | What it does |
| --- | --- |
| `gen/reference.py` | the reference pages made from the sources (`docs/c/host-api.md`, `docs/c/game-objects.md`, `docs/sdk/natives.md`, `docs/sdk/events.md`, `docs/reference/places.md`, `docs/reference/socket.md`), the game's (`gamedocs.py`) and `types/game.d.ts`; `--check` (`make lint-docs`): pages current, every switch in `docs/using.md`, every file named in its folder's README, no dead link |
| `gen/world.py` | `rails.txt`, `places.txt` and `finds.txt` for the SDK's `rail`, `place` and `item` natives, from the installed game's map files: made on the player's own Mac by `zonai/world.py`, not in git |
| `gen/docs.py` | the scripts' typings (`types/game.d.ts` through `reference.py`; `--dts <dir>`: `game.d.ts` and `tsconfig.json` there, at install) |
| `gen/gamedocs.py` | the game's reference pages from `data/game`: `docs/reference/nodes`, `gamedata`, `messages`, `enums.md`, `actors.md`, `items.md`, `locations.md` |
| `gen/game.py` | `data/game` again from a copy of the game app (`make game-data`): runs `nodes.py`, `enums.py data`, `catalogs.py`, `gdschema.py` |
| `gen/enums.py` | the game's enums by name: `include/zonai/game_enums.h` (`header`), the check of it and of `game.h`'s `@<site>` offsets (`check`), `<data>/zonai/enums.txt` and `data/game/enums.txt` (`data`) |
| `gen/nodes.py` | the game's script node classes, read from main and the RomFS's node definitions: `<data>/zonai/nodes.txt`, `data/game/nodes.txt` |
| `gen/catalogs.py` | the RomFS's catalogs: `data/game/actors.txt`, `items.txt`, `messages.txt`, `locations.txt`, `events.txt`, `event_actions.txt`, `animations.txt`, `screens.txt`, `rumbles.txt`, `challenges.txt`, `tips.txt`, `food.txt`, `durability.txt` |
| `gen/durability_ui.py` | the durability mod's RomFS part: the inventory's layouts with its panes added (a cell's gauge, the details' box: `PaPauseInfoParamDur_00`), the UI archive rebuilt from the player's own and its size table entry set; `install` (originals kept), `remove`, `build` |
| `gen/bow_fuse_ui.py` | the bow fuse's RomFS part: the message "Fuse to Bow" (`LayoutMsg/CtrlGuide_00` 0090) in each language, which `mods/bow_fuse.c` puts in the control guide's next slot while aiming; `install`, `remove`, `build` |
| `gen/romfs_mod.py` | the generators' RomFS mods beside the player's others: each file built on the kept original, the mods folder's or the game's; originals kept in `<data>/zonai/romfs/originals`; the shared resource size table changed entry by entry, and set back on removal |
| `gen/gdschema.py` | game data's schema with its names (`data/game/gamedata.txt`): the game data list's values, structs and sizes, named from the game's words by their murmur3 hashes |
| `gen/murmur.py` | the game's name hash (murmur3), for the generators |
| `gen/gdts.py` | `game.data`'s typings (`GameData` and an interface per struct) from the schema, its paths classed as `src/scripts/gamedata.m` classes them |
| `gen/game_build.py` | `src/game_build.h`'s constants (main's layout) for the Python tools |

## re: the game's files and Ghidra

| File | What it does |
| --- | --- |
| `re/layout.py` | the game's UI layouts read and written: BFLYT panes, materials and textures (`panes`, `mats`, `layouts`), SARC archives (packed as the game's: byte-identical round trips), zstd with the game's dictionaries, the resource size table's entries |
| `re/byml.py` | BYML documents read and written with their value types kept (byte-identical round trips): dictionaries, arrays, strings, numbers |
| `re/fcpx.py` | font compositions (`fcpx/*.bfcpx`: which characters a text font takes from which font) read and written, byte-identical round trips (the game's nine and a button icon mod's); a composition given another font's characters closed the game at its start |
| `re/live.py` | the running game's memory through the developer socket (read, write, find), and an archive it holds changed in place: a layout written into the UI archive's copy shows after To Title Screen and Continue, no restart (`durability_ui.py reload`) |
| `re/msbt.py` | MSBT message files read and written with their raw texts (byte-identical round trips), a label added in its hash slot |
| `re/romfs.py` | `tools/zn romfs`: the RomFS inside the app, read only: `ls`, `members`, `dump` (BYML as JSON), `grep`, `get`, `msg` (messages), `icons` (UI icons as PNGs) |
| `re/ghidra/TotkSetup.java` | `make ghidra`'s setup: main cut into its segments, a function at each import stub and `bl` target, then the names ([Ghidra](../docs/re/ghidra.md)) |
| `re/ghidra/TotkNames.java` | `data/names.txt` into Ghidra: a function starting at a name's offset renamed, any other address labelled |
| `re/ghidra/TotkFunction.java` | `tools/zn decomp`'s fallback: a function made at an address where Ghidra has none |
