# examples/scripts: example scripts

Scripts in TypeScript that show the scripts' API at work: the pouch and its events, a patch with the per-save store,
a value in the panel and a module of their own. Each file's first lines say what it does. Writing your own:
[your first script](../../docs/js/getting-started.md); the API: [the scripts' API](../../docs/js/api.md).

| File | What it shows |
| --- | --- |
| `where.ts` | Link's position in a note every so many seconds (a value in the panel, `where.seconds`), and a note when he goes below the surface or back; a timer looks four times a second (`game.after`), since no event tells where he is; imports `lib/every.ts` |
| `inventory.ts` | the pouch: the bows logged once a save is applied (`game_loaded`, `game.enum`, `game.pouch.items`, `game.pouch.equipped`), a note with the item's own name (`game.msg.text`) when a count changes (`pouch_changed`), and a bow's life as it is used (`pouch_item`) |
| `pickups.ts` | a prefix on the game's `pouch_add` (a place in `data/names.txt`) counting what goes into the pouch; the count kept per save slot in the per-save store (`game.store.set` from the patch, written when the game writes the slot), and a note with it when a slot loads (`store_loaded`) |
| `cart_surf.ts` | `mods/cart_surf.c` as a script: after the game loads a shield's surf wear (`game.patch.after`), it is 0 for a shield fused with something slippery (`game.mem`, `game.offsets`, `ctx.setS`); its own switch (`game.switch`). Switch `cart_surf` off first |
| `bow_trigger.ts` | `mods/bow.c` as a script: the DualSense bowstring's effect built up over the draw in 12 steps (`game.dualsense`, `game.after`), the C mod's build-up time (`bow_trigger.time`); switched off within a build-up (`onChange`) it is whole at once. Switch `bow_trigger` off first |
| `freecam.ts` | `mods/freecam.c` as a script: a hook on the camera update driving the gameplay camera (`ctx.d` / `setD`, `game.mem`, `game.offsets`), the controller taken while it flies (`game.pad`, `game.vec`'s dead zones and easing), key 0, a touchpad tap and the command `freecam script` (`key`, `tick`, `command`), the flight kept across installs (`game.keep`) and landed at an unload (`stop`'s `unloading`), the minimap (a prefix) and the world streaming (a hook and an after on the stack) following it, with switches; switched off, it lands (`onChange`); the C mod's values. The one example with a `"frame"` handler ([why](#nothing-runs-each-frame)). Switch `freecam` off first |
| `survival.ts` | hunger, thirst and rest: three meters in the HUD that drain with the game's time and what Link does, filled by eating and drinking from the pause menu (`pouch_eaten`, `lib/food.ts`), shallow water and sleep (the clock's jump); low ones slow him (the stick scaled) and his stamina's return, empty ones take hearts; kept with the save slot. Its switch, drain speed and hardcore in the panel, its timers there only while it is on (`onChange`); `survival`, `survival set hunger 20`, `survival drain 600`, `survival eat Item_Fruit_A` on the command line; the check's `survival` phase |
| `recipes.ts` | what a script can do in the game, each on a command (`recipe where`, `time 7 30`, `warp 20 5 0`, `rupees 100`, `give` / `take <item> <n>`, `spawn <actor>`, `flag <name> <n>`, `life 12`, `stamina 700`, `weather Rain` / `off`, `gravity 0.2` / `off`, `fall`, `tips 1`, `music on` / `off`, `save`): Query, Execute, Trigger and Hold nodes, game data and natives. [What a mod can do](../../docs/game.md) has each with its C form; the check runs them all (its `recipes` phase) |
| `dragon_positions.ts` | the three elemental dragons on the map where they are now, near or far, by the places the game itself keeps (`game.gd.get_vec3`, `lib/dragons.ts`): off until its value in the panel is 1 (`game.value` with `onChange`, as a switch cannot start off), a look a second while it is on (`game.after`), and no marker for a place that is missing, never written or old |
| `dragon_routes.ts` | the three elemental dragons' ways as lines on the surface and in the Depths, and a labelled marker at each chasm they enter or leave by and in the Depths where the way is cut under it, all from the game's map files (`game.rail`, `game.place`) in a layer of its own (`game.map.overlay`); its switch in the panel, told as it changes (`onChange`: nothing runs each frame). Needs `lib/rails.ts`, the `bulk_markers` library and `rails.txt`, `places.txt` (`tools/gen/world.py`) |
| `missing_armor.ts` | the armor you do not have yet, at the chests and stands the game's map files have it at (`game.item`), with names, prices, arrows for the height; a marker goes as its piece enters the inventory, upgraded or not. What people hand over (the Froggy set) or shops keep behind the counter is not in those files. Its switch and `spoiler_free` in the panel, told as they change (`onChange`), and a save as it is loaded (`game_loaded`). Needs the `bulk_markers` library and `finds.txt` (`tools/gen/world.py`) |
| `cooking.ts`, `materials.ts` | commands over the pouch's materials: `cooking preview Item_Fruit_A*3 Item_Meat_11` says the dish, its hearts and effect; `inventory list`, `inventory search <words>`. Their data is made from the installed game (`tools/gen/cooking.py`) |
| `lib/cooking.ts`, `lib/inventory.ts` | the modules under them, without handlers of their own; their data are `lib/cooking-data.js` and `lib/inventory-data.js` (not in git), its types `lib/cooking-data.d.ts` and `lib/inventory-data.d.ts` |
| `lib/armor_access.ts` | how a chest of armor is reached, classed by hand, for `missing_armor.ts`: empty as it comes |
| `lib/rails.ts` | a module: a rail of the map files as a line, its curves followed, cut where it crosses into the Depths |
| `lib/food.ts` | a module made from the game (`make docs`, data/game/food.txt): `FOOD[item]`, what eating or drinking each item from the pause menu gives (quarter hearts, use, effect, level, seconds) |
| `lib/dragons.ts` | a module: `placeOf(dragon)`, a dragon's place as the game data has it, and `watchDragons()`, those that can be believed now |
| `lib/every.ts` | a module: `onceEvery(seconds)`, true at most once each period, read anew each time so a live value can change it; `lib/` is not run as a script |
| `tsconfig.json` | for `make lint-ts` in the repository: the scripts' compiler options (`src/scripts/tsconfig.base.json`) and the repository's typings (`types/game.d.ts`, `make docs`) |

## Missing armor, spoiler-free

`missing_armor.spoiler_free` in the panel (0 off, the default; 1 on) leaves only the armor that is proven to need no
solving, on the full map and the minimap alike, with its labels and arrows:

| A place is | When | Off | Spoiler-free |
| --- | --- | --- | --- |
| free | for sale and always there, by the map files; or classed so in `lib/armor_access.ts` | shown | shown |
| a quest's | there by a flag of that quest's, by the map files; or classed so | shown | hidden; before the quest is accepted, `Quest start` where its giver stands |
| gated | there by another flag of the game's | shown | hidden |
| a puzzle's | classed so in `lib/armor_access.ts` | shown | hidden |
| unknown | anything else | shown | hidden |

What that rests on, and how far it goes: the map files say of a record only whether it is always there, never what lies
before it. So of the 124 places of armor in 1.4.3, 24 are proven free (goods on stands), 15 a quest's, 4 gated, and 81
chests are unknown, though many of them are only a walk away. Nothing is guessed: a cave or the Depths alone makes no
puzzle. `lib/armor_access.ts` takes what somebody has checked in the game, with what it rests on; it ships empty, and it
never overrules the map files.

A `Quest start` is one marker a quest, however many pieces it gives, and says nothing of them. It is there only while the
quest is not accepted (game data's `Step_<quest>` is `NotReady` or `Ready`), its reward is a chest, and the map files have
its giver at one single place by the quest's own location. Otherwise, or when the step cannot be read, there is nothing.
Once accepted it goes, and the reward stays hidden. In 1.4.3 one of the chests has such a quest.

The game has no event for a quest's step, so while spoiler-free is on the steps are read once a second (`game.after`), and
at once when a save is loaded. With it off, or the script's switch off, no step is read at all.

## Nothing runs each frame

A script is told when its switch or a value changes (`onChange`), and of what happens in the game by an event; what has no
event is looked at by a timer that is there only while it is needed. `tests/examples.test.ts` goes through every example,
the plain JavaScript made of them and the template of `new script`, and fails on a new `"frame"` handler, and on a switch
asked in a frame handler or a timer, through whatever functions. What is left, and why:

| Where | What | Why |
| --- | --- | --- |
| `freecam.ts`, `"frame"` | the controller given back to the game once the world stands | that the camera's hook has stopped coming is told by nothing. It is counted in frames beside the time, so that one slow frame is no menu, and has to run while the hook does not, or a menu opened in flight would be without its controller |
| `freecam.ts`, `"tick"` | its switch, on a touchpad tap | the tap is told by the tick only; the switch is asked when there is one |
| `freecam.ts`, `cart_surf.ts`, patches | their switches, where the game calls | the answer is for that call; nothing runs for it that the game did not ask for |
| `survival.ts`, a timer | `hardcore`, as an empty meter hurts | every 30 s at most, and only then |

## Trying one

Copy a script, and `lib/` for `where.ts`, into `<data>/zonai/scripts` while the game runs; it runs within a second:

```sh
scripts="$HOME/Library/Application Support/MacNativeGames/TOTK/zonai/scripts"
cp examples/scripts/inventory.ts "$scripts/"
mkdir -p "$scripts/lib" && cp examples/scripts/lib/every.ts "$scripts/lib/" && cp examples/scripts/where.ts "$scripts/"
```

The scripts that were `.js` (`cooking.js`, `materials.js` and their `lib/`) are `.ts` now: take the old files out first, since of
two scripts of one name only the `.js` runs. `npm run build` makes plain JavaScript of all of them in `build/scripts`.

Do not copy `tsconfig.json`: the scripts' folder has its own, written by `tools/zn.py install` with its `game.d.ts`.
Take a script out by deleting it from that folder.
