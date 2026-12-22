# Events

<!-- Made by tools/gen/reference.py from include/zonai/events.def: edit that, then make docs. -->

The SDK (`sdk.dylib`) sends these. A C mod takes one with `h->on_event(name, fn)` (`fn(name, data, size)`), a
script with `game.on(name, fn)` (also `"frame"`, each frame). A handler runs on the thread named: keep it
short, and hand game calls to the game's main thread (`game.later`, `h->on_game_thread`) when it is another.

| Event | When | Thread | Data (C) | Script handler |
| --- | --- | --- | --- | --- |
| `save_write` | the game opens a save file to write it (save:/slot_NN/progress.sav, save:/option.sav, ...) | the game's, as it opens the file | the save file's path (C text) | `(path: string) => void` |
| `save_read` | the game opens a save file to read it: a slot loading | the game's, as it opens the file | the save file's path (C text) | `(path: string) => void` |
| `store_loaded` | a slot's per-save store read back (its progress.sav loaded): the mods take their kept values from here | the game's, reading the slot | the slot (int) | `(slot: number) => void` |
| `pouch_changed` | a pouch item's count set or added to (StockNum) | the one writing the count | JSON {"category", "index", "item", "old", "new"} (C text) | `(e: { category: PouchCategoryMember; index: number; item: string; old: number; new: number }) => void` |
| `pouch_eaten` | an item eaten or drunk from the pause menu (count: how many there were); a dish's recovery and effect, read before its place empties | the game's, as the pause menu takes the item | JSON {"category", "index", "item", "count", a dish's "life", "effect", "level", "time"} | `(e: { category: PouchCategoryMember; index: number; item: string; count: number; life?: number; effect?: string; level?: number; time?: number }) => void` |
| `menu_open` | the pause menu's item pages shown | the game's main thread | none | `() => void` |
| `menu_close` | the pause menu's item pages gone (a few frames) | the game's main thread | none | `() => void` |
| `game_loaded` | a slot's save applied (after store_loaded): the player in the world and the pouch readable; once per load. Pouch tags are the slot's from here (none moved before it) | the game's main thread | the slot (int) | `(slot: number) => void` |
| `pouch_item` | a weapon's, bow's or shield's Name or Life changed at a place, or which one is equipped (EquipIndex: index the new one, old and new the places, -1 none) | the game's main thread, the frame after the change | JSON {"category", "index", "field", "old", "new"} (C text) | `(e: { category: PouchCategoryMember; index: number; field: "Name" \| "Life" \| "EquipIndex"; old: number \| string; new: number \| string }) => void` |
| `pouch_tag` | a tagged item moved in the pouch (to: its new place) or gone (to: -1, the tag dropped) | the game's main thread, the frame after the change | JSON {"category", "index", "mod", "value", "to"} (C text) | `(e: { category: PouchCategoryMember; index: number; mod: string; value: string; to: number }) => void` |
| `map_overlays` | the bulk_markers library is in, or in again, without anything of map.overlay_set's: its owners give theirs now | the game's main thread | none | `() => void` |
