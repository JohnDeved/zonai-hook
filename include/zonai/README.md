# include/zonai: the public headers

What a mod includes: the loader's API, the game's objects as the mods know them, the SDK, and the lists the SDK's
natives and events are made from. Every mod library, the loader, the SDK and the scripts library build against these
(`-Iinclude`: `#include <zonai/zonai.h>`). The reference pages are made from them by `make docs`:
[the host API](../../docs/c/host-api.md), [the game's objects](../../docs/c/game-objects.md),
[natives](../../docs/sdk/natives.md), [events](../../docs/sdk/events.md).

| File | What it is |
| --- | --- |
| `zonai.h` | the API between the loader and a library: `ZNHost` (only ever appended to; `ZN_HAS`), `ZN_ABI`, `ZN_MOD`, `ZN_STOP`, the registers (`ZNContext`, `ZNArgs`), the controller, keys and folders, and the helpers (`ZN_LOG`, `ZN_NOTE`, `zn_every`, `ZN_LOCKED` for a mutex or an unfair lock, `zn_q_f`, `ZN_PLACES`, `ZN_FN`, the sites tables with `ZN_OPTIONAL`, the `a64_*` encoders) |
| `game.h` | the game's objects as the mods read them: named offsets, each with where it was found (an `@<site>` one is checked against the game's instruction there), `GAME()` and `GAME_VCALL()` for direct reads and calls, the fault-safe readers and writers (`game_u64`, `game_f32`, `game_global`, `game_set_f64`, `game_link_actor`, `game_equipped`, ...), and the game data getters' and setters' types (`GDEntry`, `GDGetFn`, ...) |
| `game_enums.h` | made by `make enums` from [data/enums.txt](../../data/enums.txt) and the game: its enums the mods use (`PouchCategory`, `PouchReason`, `DynamicEquipmentSlot`), game data names' hashes (`GD_HASH_*`) and array sizes (`GD_SIZE_*`). Not edited by hand |
| `sdk.h` | the SDK's surface for C mods: the `SDK` table (one entry per native), `sdk_use`, the text out sizes, printf-style game data paths and store keys (`sdk_gd_intf`, `sdk_store_setf`, ...), the script nodes as typed calls (`ZNNodes`, `sdk_nodes`), game data fields (`GDFields`) and the pouch's items (`sdk_pouch_items`) |
| `natives.def` | the SDK's natives, one `NATIVE(area, name, return, (parameters), signature, doc)` line each, only ever appended to: it makes the `SDK` table, the socket's `call`, the scripts' `game.<area>.<name>`, the typings and the docs |
| `events.def` | the SDK's events, one `EVENT(name, C data, TypeScript handler, thread, what)` line each: the scripts take every one, and the docs and typings are made from it |
| `bulk_markers.h` | the surface of `optional/bulk_markers`: thousands of dots on the map as one batch (`replace`, `clear`, `count`) |
| `map_icons.h` | the map icons that ask for a marker in the world, from the SDK to the library that draws it (the surface `map_icons`) |
| `vec.h` | small 3D math (doubles), the same as the scripts' `game.vec`: `ZNVec3` and its add, sub, scale, dot, cross, length, norm and lerp, the game's directions (`zn_dir`, `zn_yaw_pitch`), `zn_clamp`, frame-rate free easing (`zn_ease`, `zn_dt`) and a stick's dead zone (`zn_axis`) |

How to use them: [your first C mod](../../docs/c/getting-started.md), [patching](../../docs/c/patching.md),
[services](../../docs/c/services.md).
