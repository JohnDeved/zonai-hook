# src/sdk: sdk.dylib

The SDK is a mod library of its own, `sdk.dylib` (its switch is `sdk`), that offers the other libraries the game's
own functions, its script nodes, game data by path, its enums by name, events and a per-save store, as the surface
`"sdk"`. A C mod takes it with `sdk_use(h)` from [include/zonai/sdk.h](../../include/zonai/sdk.h); the scripts
library is built on it; `tools/zn call`, `natives`, `node`, `nodes`, `enums` and `events` reach it through the
developer socket. The list of natives is [include/zonai/natives.def](../../include/zonai/natives.def), one line each;
their reference is [docs/sdk/natives.md](../../docs/sdk/natives.md), the events'
[docs/sdk/events.md](../../docs/sdk/events.md).

Using it from a mod: [docs/c/services.md](../../docs/c/services.md#the-sdk), [game data](../../docs/sdk/gamedata.md),
[the per-save store](../../docs/sdk/store.md). Adding a native or an event:
[docs/contributing.md](../../docs/contributing.md#how-to-add).

| File | What it does |
| --- | --- |
| `sdk.c` | the library's mod (`ZN_MOD(sdk, ...)`): the natives as the surface `"sdk"`, the node schema and enums loaded, the developer socket's requests (`call`, `natives`, `node`, `nodes`, `enums`) run on the game's main thread, and the save file hook behind `save_write`, `save_read` and the store |
| `memory.c` | the `mem` natives: the game's memory read through the host's fault-safe read, written with `mach_vm_write` where it is writable (`game.mem` in scripts) |
| `sdk_int.h` | what the SDK's files share: each native declared as `sdk_<area>_<name>` from `natives.def`, and each file's entry points |
| `natives.c` | the natives on the game's script nodes and the actor manager: the pouch's count and add, the node natives, the player's actor and position, actors by name, a game data name's hash |
| `spawn.h` | direct actor name and range checks and the awake creation argument |
| `world.c` | the natives on the game's own functions: the pouch's items (through game data paths) and its calls (use, remove, destroy the fused material, the menu's cursor), the player's equipment, an actor's position, spawning actors, a message's text |
| `gamedata.c` | game data by path (`gd.*`): a path resolved through the game's own struct, field and array getters, read and written with its getters and setters |
| `enums.c` | the game's enums by name from `<data>/zonai/enums.txt` (`enums.*`, enum arguments by member name, game data enums by member), and the murmur3 hash the game names things with |
| `events.c` | the events from the game: `pouch_changed` (prefixes on the game data's int setters), `menu_open` and `menu_close` (the pause menu's item cells drawn or not); `tools/zn events`. The same prefixes (and one on the string setter) mark a pouch category for `pouch.c` when an item's Life, Name or EquipIndex is written |
| `fields.c` | game data fields answered by the SDK: the game data getters replaced once (int, bool, float, enum, string, a struct's field; each optional), asking a table first: a library's fields (the surface `"gdfields"`: `sdk_gdfields(h)->add(record, index, hash, kind, fn)`) and fakes (`gd.fake`, `gd.unfake`: a value kept here, no code on the getters' path); `tools/zn fields` |
| `shapes.c` | the maps' shapes: the mods' icons (with a height: `map.icon_add3`, a chevron while the place is above or below the player) and polygons, placed as the game places its map and handed to the loader's marks; those that ask for a marker in the world told to the library that draws it (the surface `map_icons`) |
| `chevron.h` | the height chevron's one meaning, thresholds and shape, for `shapes.c` and `optional/bulk_markers` |
| `vitals.c` | the player's life and stamina, the actor's own (`player.life`, `set_life`, `stamina`, `set_stamina`): read and written in its components (game data's are copies) |
| `icons.c` | captured icons (`icon.compose`, `icon.drop`): a base icon with an overlay in its corner, as the game makes a fused item's, written as `<Category>_<number>.png` where the pause menu loads it; the number picked and answered at once, the picture made on a queue of its own (CoreGraphics, ImageIO) |
| `menu.c` | the pause menu's item details drawn again (`menu.refresh`): the menu's object kept while it is open, the redraw made by its own event handler on the game's thread |
| `loads.c` | a save's load followed to where it is applied: from the slot's `progress.sav` read (`store.c`) to the first frames with the player in a new world and the pouch readable, then `game_loaded`; meanwhile `sdk_loading()` |
| `pouch.c` | the pouch watched: the weapons, bows, shields and any tagged category read again the frame after their setters ran (and once a second), compared (`pouch_item`), and the mods' tags (`pouch.tag_set`, `tag_get`, `tag_index`) moved with their items (`pouch_tag`) and kept in the store; at `game_loaded` the slot's tags put back; `tools/zn tags` |
| `nodes.c` | the node runner: the game's script nodes built and run by name from the schema in `<data>/zonai/nodes.txt` (Query and OneShot ones once, Execute ones over frames), their values set and read as text, and the node classes listed |
| `calls.c` | the nodes' typed API, the surface `"nodes"` ([docs/sdk/nodes.md](../../docs/sdk/nodes.md)): inputs set and outputs read by name in their own types, a node run once or started over frames |
| `nodes_int.h` | between `nodes.c` and `calls.c`: the schema's classes and parameters, a call's cells, the shared lookups |
| `quests.c` | the journal's quests (`quest.*`) from `<data>/zonai/quests.txt` and game data, read only but for the tracking marker's two actions, each only while the marker is where the caller saw it: `quest.track` through the game's own select node, `quest.clear` through its manager's clear; `tools/zn quests` |
| `rails.c` | what the map files say of the world (`rail.*`, `place.*`, `item.*`, `quest.start`), from the player's own `<data>/zonai/rails.txt`, `places.txt` and `finds.txt` (`tools/gen/world.py`) |
| `overlays.c` | `map.overlay_*`: an owner's markers and routes handed to the library that draws them ([bulk_markers](../../optional/bulk_markers/README.md)) |
| `store.c` | the per-save store: each mod's values, written to `<data>/zonai/store/slot_NN.txt` when the game writes the slot's save and read back when it loads it, then `store_loaded` |
