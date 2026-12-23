# The scripts' API

Every script sees one global object, `game`, and `console.log`. This page describes all of it: the natives and how
they are called, script nodes, enums, events, values, patches, notes, the per-save store, and the rules on threads,
numbers and errors. A first script: [your first script](getting-started.md); TypeScript and modules:
[TypeScript](typescript.md); the lists the API is made from: [natives](../sdk/natives.md),
[events](../sdk/events.md), [places](../reference/places.md). The source is `src/scripts/` (its
[README](../../src/scripts/README.md)); the typings are `src/scripts/game.base.d.ts` plus the generated part of
`game.d.ts`.

## At a glance

| Part | What it is | Where it works |
| --- | --- | --- |
| `game.<area>.<name>(...)` | the SDK's natives: the pouch, game data, the player, actors, the store, enums, messages | handlers; those marked "(any thread)" in patches too |
| `game.query.<Name>(params, owner)`, `game.oneshot.<Name>`, `game.seq.*` | a Query or OneShot script node, run once: its outputs in their types | handlers |
| `game.execute.<Name>(params, owner)`, `game.hold.<Name>` | an Execute script node run over frames; a Hold node held till stopped | handlers |
| `game.trigger.<Name>(params, owner)` | a logic graph's Trigger node, run once | handlers |
| `game.node(name, ...)`, `game.node.start(name, ...)` | the same by a node's full name | handlers |
| `game.data.<Path>` | game data as properties: `game.data.Pouch.Bow.Content[0].Life` | reads anywhere a native reads; writes in handlers |
| `game.event.request(name)`, `game.event.playing()`, `game.event.played(name)` | the game's named events: one started, one playing, one played ([events](../reference/events/README.md)) | handlers |
| `game.enum.<Type>.<Member>`, `game.enum.name(Type, value)` | the game's enums | handlers, patches |
| `game.pouch.items(category)` | a pouch category's items as objects | handlers, patches |
| `game.on(event, fn)` | `fn` on each event, on the game's main thread | a script's top level |
| `game.later(fn)` | `fn` on the game's main thread at its next frame | anywhere |
| `game.value(key, title, lo, hi, fallback)`, its `onChange(fn)` | a live number in the Zonai Hook panel, and `fn` told of its changes | a script's top level |
| `game.patch.hook` / `after` / `prefix` / `postfix(place, fn)` | `fn` at a named place in the game's code | a script's top level |
| `game.switch(title, key)`, its `onChange(fn)` | a switch of the script's own in the Zonai Hook panel, and `fn` told of its changes | a script's top level |
| `game.modSwitch(key)` | another mod's switch, read | a script's top level |
| `game.after(ms, fn)`, `game.cancel(id)` | `fn` on the game's main thread once `ms` have passed | anywhere |
| `game.mem.<type>(address)`, `game.mem.set_<type>(address, v)` | the game's memory, fault-safe | anywhere |
| `game.offsets.<NAME>` | `game.h`'s named offsets and constants | anywhere |
| `game.vec.<fn>(...)` | small 3D math on `[x, y, z]`, the game's directions, easing, dead zones | anywhere |
| `game.dualsense.onSlope` / `onOff(fn)`, `.slope(...)` | the DualSense's adaptive triggers | handlers at the top level; `slope` anywhere |
| `game.pad.take` / `read` / `holdBack`, `game.input.free` / `active`, `game.buttons`, `game.keys` | the controller and the Mac's inputs | handlers |
| `game.prompts.onDraw(fn)` | which button prompts keep the font's own glyph | a script's top level |
| `game.keep(key, init)` | an object kept across the scripts' installs | anywhere |
| `game.note(text, bad)` | a line over the game, and in the log | anywhere |
| `game.hud.set(key, row)`, `game.hud.clear(key)` | rows kept over the game's bottom left: a label, a bar, a text | anywhere |
| `game.marks.set(key, marks, alpha)`, `game.marks.clear(key)` | dots and polygons over the game picture | anywhere |
| `console.log(...)`, `warn`, `error` | a line in the log | anywhere |

Handlers are the functions given to `game.on` and `game.later`: they run on the game's main thread.

## Where code runs

A script's code runs in three places, and what it may call depends on which:

| Where | Runs | May call |
| --- | --- | --- |
| the top level | once, while the scripts library installs | `game.on`, `game.patch.*`, `game.value` and `game.switch`, their `onChange`, `game.dualsense.onSlope` / `onOff` (only here), `game.later`, `game.after` / `game.cancel`, `game.note`, `console.*` |
| handlers (`game.on`, including `"frame"`; a switch's or a value's `onChange`), `game.later` functions and timers (`game.after`) | the game's main thread, between a frame's draw and calc (their JavaScript on the scripts' own thread while it waits) | everything but the registrations |
| patch functions (`game.patch.*`) and DualSense handlers | whichever thread reaches the place (their JavaScript on the scripts' own thread while it waits) | the "(any thread)" natives (`game.mem` too), `game.enum`, `game.pouch.items`, `game.dualsense.slope`, `game.later`, `game.after`, `game.note`, `console.*` |

**Register at the top level; call the game in handlers.** At the game's start, the SDK library and the scripts library
go in together, in one batch, and the SDK's natives answer only once that batch is in. A native called at a script's
top level during that first install gets 0 or `undefined`: `game.enum.PouchCategory` is `undefined`,
`game.pouch.items("Bow")` is `[]`. The same line works when the scripts install again later, with the SDK already in,
so a script that calls the game at its top level behaves differently at the start than after an edit. An enum looked
up while it answers nothing is asked again the next time it is used.

A native that is not marked "(any thread)", and the nodes, throw outside handlers (in a patch too, even one the main
thread reaches): `game.pouch.count: on the game's thread only (in a handler)`. From a patch, hand such calls to the
main thread with `game.later`. [Threads](../threads.md) has the why.

```ts
// the top level: what the script registers
const every = game.value("seconds", "Example: a note every (s)", 5, 600, 60);

function count(): void {
  // a handler, then a timer: the game's main thread, every native
  game.after(every() * 1000, count); // the next one
  const wings = game.pouch.count("Item_Enemy_18");
  const bows = game.pouch.items(game.enum.PouchCategory.Bow).length;
  game.note(`${wings} Keese Wings, ${bows} bows`);
}
game.on("ready", count);

game.patch.prefix("pouch_add", () => {
  // a patch: the "(any thread)" natives here, the others through game.later
  const meets = game.gd.get_int("DemonStatue_MeetCount");
  game.later(() => console.log("pouch_add; meets", meets, "wings", game.pouch.count("Item_Enemy_18")));
});
```

The natives that work on any thread (their description in [natives](../sdk/natives.md) ends "(any thread)"):

| Area | Natives |
| --- | --- |
| `gd` | `get_int`, `get_bool`, `get_float`, `get_string`, `get_enum`, `get_vec3`, `size`, `hash`, `record` |
| `pouch` | `list`, `equipped`, `count_now`, `index`, `item` |
| `enums` | `value`, `name`, `members` |
| `store` | `get`, `set` |
| `player` | `equip_user` |
| `mem` | all of them: `u8` .. `f64`, `set_u8` .. `set_f64` |

All scripts share one JavaScript machine: while one thread runs a script's code, another that reaches a patch waits.
Keep patch functions short.

## Natives

`game.<area>.<name>(...)` calls the SDK's native `area.name`. The list, with each one's C signature and description,
is [natives](../sdk/natives.md) (made from `include/zonai/natives.def`); `tools/zn natives` prints it from the running
game, and `tools/zn call <area>.<name> ...` runs one from a shell.

| Area | What |
| --- | --- |
| `game.pouch` | the pouch: counts, items, add, remove, use, the equipped item, the menu's cursor |
| `game.gd` | game data by path: `"DemonStatue_MeetCount"`, `"Pouch.Bow.Content[2].Life"` ([game data](../sdk/gamedata.md)) |
| `game.player` | the player's actor, position, equipment |
| `game.actor` | an actor's name and position, an actor by name, a new actor |
| `game.store` | the per-save store ([below](#the-per-save-store)) |
| `game.enums` | the game's enums as text (`game.enum` is the easier way) |
| `game.quest` | the journal's quests, and the tracking marker: `tracked`, `track`, `clear` |
| `game.msg` | a message's text in the game's language |

```ts
game.on("menu_open", () => {
  const wings: number = game.pouch.count("Item_Enemy_18"); // no out: the number it returns
  const pos: Vec3 | undefined = game.player.pos(); // one out: [x, y, z], or undefined
  const bow = game.pouch.item("Bow", 0); // several outs: { name, count, effect, value }, or undefined
  const lines = game.pouch.list(game.enum.PouchCategory.Bow); // an enum argument by its number
  const meets = game.gd.get_int("DemonStatue_MeetCount"); // game data by path
  const life = game.gd.get_int("Pouch.Bow.Content[0].Life");
  const name = game.actor.name("player"); // an actor: "player", or an address
  console.log(wings, pos, bow && bow.name, lines, meets, life, name);
});
```

### Arguments

The arguments follow the native's signature, in order; its outs are not passed.

| Parameter (signature letter) | Pass |
| --- | --- |
| string (`s`) | a string (any other value is turned into text) |
| int (`i`) | a number; it is cut to a 32-bit integer |
| float (`f`) | a number |
| actor (`p`) | `"player"` for the player's actor, or an actor's address as a number (any other string is 0) |
| vec3 (`v`) | `[x, y, z]` |
| enum (`{Type}`) | a member's name (`"Bow"`) or its number (`game.enum.PouchCategory.Bow`); an unknown name throws `game.pouch.list: Bows is not a PouchCategory (game.enum.PouchCategory)` |

```ts
game.on("menu_close", () => {
  const pos = game.player.pos();
  if (pos) {
    game.actor.spawn("Item_Fruit_A", [pos[0], pos[1] + 2, pos[2]]); // a vec3 argument: [x, y, z]
  }
});
```

### Results

| The native has | It returns |
| --- | --- |
| no out | the number it returns: an int, or an address (`player.actor`, `actor.find`, `player.equipped`, `gd.record`, `player.equip_user`) |
| one out | the out's value: a number, `[x, y, z]`, or a string; `undefined` when the native returns 0 |
| several outs | an object with one field per out, named by the native's C parameters (`pouch.item` gives `{ name, count, effect, value }`); `undefined` when it returns 0 |

A native with outs returns 0 when there is nothing to give: an unknown game data path, no player yet, an empty pouch
category (`pouch.list` and `enums.members` return how many lines they wrote). So check for `undefined`. While the SDK
library is out, every native returns 0.

### Map icons with a height

`game.map.icon_add(owner, x, z, layer, rgba)` puts a dot on the full map and the minimap. With a place in the world
instead of `x, z`, it takes options, each off unless given:

```ts
const id = game.map.icon_add("my_mod", [x, y, z], { altitude: true, edge: true });
game.map.icon_move(id, [x, y, z], 1); // the layer: 0 sky, 1 surface, 2 depths
```

| Option | What it does |
| --- | --- |
| `altitude` | a static chevron inside the dot while the place is above or below the player: from 4 metres, till under 2.5 |
| `world` | a small arrow with the distance in metres over the place itself, only while it can be seen; needs the library [`world_marker`](../../optional/world_marker/README.md) |
| `edge` | on the minimap: held at the rim along its bearing while it is outside (`map.icon_edge`) |
| `layer`, `color` | 1 (the surface) and the SDK's colour when not given |

A `y` of `NaN` is a height that is not known: a plain dot, no marker. So is one moved with `icon_move(id, x, z, layer)`.

### Markers and routes of your own

`game.map.overlay()` is the script's own layer on the full map and the minimap, for more than a few dots: markers with
their height (an arrow while they are above or below the player) and a label under the cursor, and lines. The
[`bulk_markers`](../../optional/bulk_markers/README.md) library draws it with the map itself, so nothing trails when it is
panned.

```ts
const overlay = game.map.overlay(); // game.map.overlay("camps"): another of the script's, beside it
overlay.set({
  markers: [{ at: [2578, 240, -1430], label: "Ember Trousers", armor: [{ ids: ["Armor_1061_Lower"] }] }],
  routes: [{ points: [[0, 0], [500, 200], [900, 100]], color: 0x5ac8ffff, width: 4, dashed: true }],
});
overlay.clear();
```

- `set` puts all of it in place of what the layer had. It throws what is wrong with it, and what was there stays.
- A layer is one owner's: `set` and `clear` never touch another script's, a C mod's, the player's pins or the search's
  batch. It goes with the script (deleted, changed, unloaded).
- `set` is `false` while the library is not in; the layer is then given to it by itself once it is, and again after it
  was loaded anew.
- A marker with `armor` goes as soon as every piece it lists is in the inventory (any one of a piece's `ids`), and comes
  back when it is not. `state.hidden` counts them.
- For all scripts and mods together: 16 owners, 2048 dots drawn on the full map (more become groups with a count) and 32
  on the minimap, 256 lines.

`game.rail`, `game.place` and `game.item` say where things are by the game's own map files, so no script has to carry
coordinates; `examples/scripts/dragon_routes.ts` and `missing_armor.ts` are made of them. They answer from files
`tools/zn.py install` and `make reload` make out of the installed game by themselves
([the map data](../install.md#the-map-data)).

## Script nodes

The game's AI and event scripts are built of nodes: small classes that ask something (Query), do something once
(OneShot) or over frames (Execute). A script calls one like a function, by its kind and its name without the kind:
`QueryGetResidentPlayerPos` is `game.query.GetResidentPlayerPos`. The event sequences' nodes (`Seq...`) are under
`game.seq`.

| Call | Runs |
| --- | --- |
| `game.query.<Name>(params, owner)` | a Query node, once: its outputs and `ok` |
| `game.oneshot.<Name>(params, owner)` | a OneShot node, once: its outputs and `ok` |
| `game.execute.<Name>(params, owner)` | an Execute node over frames: [the running node](#execute-nodes) |
| `game.trigger.<Name>(params, owner)` | a logic graph's Trigger node, once (its work runs as its `IsDrive` input rises: the call does that): its outputs and `ok` |
| `game.hold.<Name>(params, owner)` | a logic graph's Hold node, held over frames till stopped: the running node, its state `"held"` |
| `game.seq.query`, `game.seq.oneshot`, `game.seq.execute` | the same for the `Seq` nodes |
| `game.node(fullName, params, owner)`, `game.node.start(...)` | the same by the class's full name |

`params` sets the node's inputs by name, each in its own type: numbers, booleans, strings (spaces and all, 127 bytes
at most), a vec3 as `[x, y, z]`, an enum by its member's name (or its number), an address as a number. `owner` is the
actor it runs as: `"player"`, an actor's address, or none (a node that reads its owner needs one; its reference page
says so). The outputs come back in their types too, with `ok`: `false` when the node ran and reported a failure. When
the node cannot run, the call throws why: no such node, an input it does not have, a value of another type, or a class
the invoker cannot build by itself. Nodes run on the game's main thread: call them in handlers.

```ts
game.on("menu_open", () => {
  const here = game.query.GetResidentPlayerPos(); // { Pos: [x, y, z], IsValid: true, ok: true }
  const verb = game.query.BSAGetActionVerbID({ ActionVerb: "Run" }); // an enum input by member: { ID: 4, ok: true }
  const name = game.query.ActorNameFromActorFileName({ ActorFileName: "Weapon_Bow_001" }); // a string out
  console.log(here.Pos, verb.ID, name.ActorName);
});
```

`game.d.ts` types every node the SDK can run, so an editor completes the names, inputs and outputs.
[The node reference](../reference/nodes/README.md) documents all of them, by family, and says why a refused one is.
The node classes are read from the game (`tools/gen/nodes.py`, `<data>/zonai/nodes.txt` at install);
`tools/zn nodes <regex>` lists them, `tools/zn node <Name> Param=value ...` runs one from a shell, and C calls them
through `sdk_nodes` ([nodes](../sdk/nodes.md)).

### Execute nodes

`game.execute.<Name>(params, owner)` (or `game.node.start(fullName, params, owner)`) starts one of the game's Execute
nodes, which runs over frames as the game's AI drives it, and returns an object for it. It throws when the node is
refused, or when 16 already run.

| Member | What |
| --- | --- |
| `id` | the node's number |
| `state` | how it runs now, the first word of its state's text: `"none"`, `"busy"`, `"success"`, `"failure"`, `"stopped"`, ...; `"gone"` once it is no longer kept |
| `done` | `false` while its state is `"busy"` or `"none"`, else `true` |
| `outputs` | its outputs so far, as an object |
| `stop()` | the node stopped and forgotten: 1 when it was |
| `then(fn)` | `fn(s)` once, at the first frame it is done; `s` is `{ state, done, head, outputs }` (`head`: the state's first line, as `<Name>: success, done after 40 frames`) |

```ts
game.on("menu_close", () => {
  const landing = game.execute.CctWaitUntilLanding({}, "player");
  console.log("started node", landing.id, landing.state); // "busy" while it runs
  landing.then((s) => console.log("landing:", s.state)); // once done: "success", "failure", ...
});
```

`state`, `done` and `outputs` ask the game each time they are read, so read them in handlers. A Hold node
(`game.hold.<Name>`) is the same object, held over frames till `stop()`: its state `"held"`, `done` false. The nodes
a script starts stop with it: when the scripts install again (at their first frame) or are unloaded.

## Game data

`game.data` reads and writes the game's state (flags, counters, the pouch, the player's progress) as properties:
structs are objects, arrays of structs are arrays, values come back as numbers, booleans, strings, `[x, y, z]`, and an
enum's as its member's name. A write goes through the game's own setter, in a handler, and shows a frame on.

```ts
game.on("menu_open", () => {
  const first = game.data.Pouch.Bow.Content[0];
  console.log(first.Name, first.Life, first.Effect.Type);
  const bows = game.data.Pouch.Bow.Content.filter((b) => b.Name !== "").length;
  game.data.DemonStatue_MeetCount = 2;
});
```

Every name the schema has is typed (`GameData`), with its members for an enum; [the game data
reference](../reference/gamedata/README.md) lists them. A name it does not have reads `undefined`: `game.gd.get_int`
and the rest take any path ([game data by path](../sdk/gamedata.md), with how the schema's paths map).

## Enums

`game.enum.<Type>.<Member>` is a member's number; `game.enum.name(Type, value)` is the name of the member with that
number, or `undefined`. Each enum's object is made the first time a script uses it, from the enums the SDK reads from
`<data>/zonai/enums.txt` (made by `tools/gen/enums.py` at install); an unknown type is `undefined`. Both work in
handlers and in patches, on any thread, but not at the top level ([where code runs](#where-code-runs)).
`tools/zn enums` lists the enums, `tools/zn enums PouchCategory` one's members.

`game.pouch.items(category)` is a category's items as objects, `{ index, name, count, effect?, value? }` (`effect`
and `value` when the item has them), from `pouch.list`; an empty category gives `[]`. It works in handlers and in
patches.

```ts
game.on("menu_open", () => {
  const bow: number = game.enum.PouchCategory.Bow; // 1
  const named = game.enum.name("PouchCategory", 1); // "Bow"
  const bows: PouchItem[] = game.pouch.items("Bow"); // [{ index, name, count, effect?, value? }]
  console.log(bow, named, bows.map((b) => `${b.name} (${b.count})`).join(", "));
});
```

## Events

`game.on(event, fn)` calls `fn` on each event. It works only at a script's top level (elsewhere it throws
`game.on: at a script's top level, with a function`) and returns `true`.

| Event | When | `fn` gets |
| --- | --- | --- |
| `"frame"` | once a frame | nothing |
| `"ready"` | the first frame after the scripts installed: the SDK's natives answer from here (at a script's top level at the game's start they may not yet) | nothing |
| `"stop"` | before the scripts install again or are unloaded (natives marked "any thread" only); at an unload, `false` asks again (a second at most) | `unloading`: `true` at an unload, `false` before an install (what `game.keep` keeps goes on) |
| `"key"` | a Mac key down | its code (`game.keys.DIGIT_0`, ...) |
| `"tick"` | 120 times a second | the Mac controllers: `[{ touchpad, lt, rt }]` (touchpad 1 on a tap's tick, -1 without one; the analog triggers 0..1) |
| `"command"` | a command line no command of the loader's took (the command file, `tools/zn`) | the line |
| the SDK's: `save_write`, `save_read`, `store_loaded`, `game_loaded`, `pouch_changed`, `pouch_item`, `pouch_tag`, `menu_open`, `menu_close` | as [events](../sdk/events.md) describes | the event's data: a save file's path, a slot number, an object (`pouch_changed`'s `{ category, index, item, old, new }`, ...), or nothing |

Every handler runs on the game's main thread, whatever thread the event happened on: the scripts library hands each
SDK event to the main thread, and its handlers run at the next frame. So every native works in a handler.

`game_loaded` is the one to read a save's state in: it comes once per load, with the pouch holding the slot's items
and the player in the world. `pouch_item` tells a weapon's, bow's or shield's Name or Life changing at a place, or
which one is equipped; `pouch_tag` that a tagged item moved ([pouch tags](../sdk/store.md#pouch-tags)).

```ts
game.on("game_loaded", (slot) => console.log("slot", slot, "loaded:", game.pouch.items("Bow").length, "bows"));
game.on("save_write", (path) => console.log("the game writes", path));
game.on("pouch_changed", (e) => {
  if (e.category === "Material" && e.new > e.old) {
    game.note(`${e.item}: ${e.old} -> ${e.new}`);
  }
});
```

## Later

`game.later(fn)` runs `fn` on the game's main thread at its next frame. It works anywhere, which makes it the way out
of a patch. Its queue (256 entries) is shared with every library, and runs for 2 ms a frame at most; when it is full,
`fn` does not run and the log says `scripts: game.later: the queue is full`. Work still queued when the scripts install
again is dropped. A `game.later` from within a `game.later` function joins the queue being run, so it can run in the
same frame: to wait for frames, use `game.after` (a game data write, for one, shows a frame on).

```ts
game.patch.prefix("pouch_add", () => {
  // a patch runs on whichever thread reaches the place: hand the game calls to the main thread
  game.later(() => {
    game.note(`Keese Wings: ${game.pouch.count("Item_Enemy_18")}`);
  });
});
```

## Values

`game.value(key, title, lo, hi, fallback)` makes a live number and returns a function that reads it. It works only at
a script's top level, with `lo` below `hi`; otherwise it throws `game.value: at a script's top level`.

- The panel's Values page shows it by its `title`, under the scripts library; left and right change it, between `lo`
  and `hi`.
- Its full key is `<script>.<key>`, the script's file name without its extension first: `where.seconds` for
  `where.ts`. `tools/zn value where.seconds 30` sets it from a shell.
- It starts at the number saved for its key, if there is one, else at `fallback`. A change is saved in
  `<data>/zonai/zonai-values.txt`, and the number stays when the scripts install again.

```ts
const most = game.value("most", "Example: most a note shows", 1, 999, 10); // the panel: example.most
game.on("pouch_changed", (e) => {
  if (e.new > most()) {
    game.note(`${e.item}: more than ${most()}`, true); // a red note
  }
});
```

**Told of its changes.** `onChange(fn)` of that same function takes `fn(value)`, as a switch's does ([below](#switches)):
for a script that shows something by the number, with no `"frame"` handler or timer that asks each time.

```ts
const size = game.value("size", "Example: how large", 10, 100, 20);
size.onChange((v) => game.marks.set("dot", [{ at: [0, 0], size: v }]));
```

The first call is at the script's first frame, after its `"ready"` handlers and its switches' `onChange`, with the
number as it is; then one for each change, at the next frame, whoever made it (the panel, `tools/zn value`), never twice
the same. While Scripts is off nothing is told: once it is on, the number if it is another one. After `"stop"` nothing
more is told. At a script's top level, as often as wanted.

## Switches

`game.switch(title, key = "on")` gives the script a switch of its own and returns a function reading it. It works only
at a script's top level (else it throws `game.switch: at a script's top level`).

- The panel shows it as a row under Scripts, by its `title`; the player turns it on and off there as a mod's.
- Its full key is `<script>.<key>`: `cart_surf.on` for `cart_surf.ts`. `tools/zn set cart_surf.on 0` sets it from a
  shell; an off one is kept in `<data>/zonai-mods.txt`, as a mod's.
- Its parent is `scripts`: switching Scripts off turns it off too.
- 8 switches for all scripts together.

The Scripts switch (`scripts`) itself stops every script while it is off: their handlers, patches, timers and DualSense
handlers do nothing until it is on again (but a switch's `onChange` is told that it went off, below).

```ts
const on = game.switch("Example: notes on the pouch"); // the panel: a row under Scripts, key example.on
game.on("pouch_changed", (e) => {
  if (on()) {
    game.note(`${e.item}: ${e.old} -> ${e.new}`);
  }
});
```

**Told of its changes.** `onChange(fn)` of that same function takes `fn(on)`, for a script that shows something while its
switch is on and does nothing in between (no `"frame"` handler that asks each time):

```ts
const wanted = game.switch("Example: a marker on the map");
const overlay = game.map.overlay();
wanted.onChange((on) => {
  if (on) {
    overlay.set({ markers: [{ at: [0, 0], label: "the middle" }] });
  } else {
    overlay.clear();
  }
});
```

- The first call says how the switch stands, on or off, at the script's first frame: after its `"ready"` handlers, with
  the SDK's natives answering. If Scripts is off then, it comes once Scripts is on.
- Then one call for each change, at the next frame, whoever turned it: the panel, `tools/zn set`, or Scripts (or the
  SDK's switch), which has it off and on again with them. `fn(false)` is the one call a script gets while Scripts is
  off, so that it can take back what it shows; its timers and `game.later` do nothing then.
- Never twice the same: turning it to what it is, or off and on again within one frame, is no change.
- It runs on the game's main thread as a handler does and may call everything a handler may. If the switch is turned
  while `fn` runs, `fn` is told at the next frame, not inside that call.
- After `"stop"` nothing more is told; the scripts installed anew are told how their switches stand from the start.
- At a script's top level, as often as wanted: each `fn` is called, in order.

`game.modSwitch(key)` reads another mod's switch the same way, by its key (`tools/zn state` lists them), without an `onChange`: a script that
leaves the camera alone while `freecam` flies asks `const freecam = game.modSwitch("freecam")`, then `freecam()`. It only
reads; a key no mod has reads as on. At a script's top level, 16 for all scripts.

## Patches

`game.patch.hook(place, fn)`, `game.patch.after(place, fn)`, `game.patch.prefix(place, fn)` and
`game.patch.postfix(place, fn)` put `fn` at a named place in the game's code, as a C mod's `h->hook`, `h->after`,
`h->prefix` and `h->postfix` do ([patching](../c/patching.md)). The
places are the names in `data/names.txt` ([places](../reference/places.md)); a name the loader does not know, or
whose code is not this game's, throws `game.patch: no place <name> (data/names.txt), or not this game's`. They work
only at a script's top level and return the patch's handle. Other mods' patches on the same place run in their order.

| Kind | `fn(ctx)` runs | Useful there |
| --- | --- | --- |
| `hook(place, fn)` | before the instruction at the place | `ctx.x(i)`, `ctx.setX(i, v)`: any register |
| `after(place, fn)` | after the instruction at the place (before the next one) | what it just loaded or computed: `ctx.s(0)` after `ldr s0, ...`, which `ctx.setS(0, v)` changes |
| `prefix(place, fn)` | when the function at the place is entered | `ctx.x(0)`..`ctx.x(7)`: its arguments; `ctx.setX` changes them; `ctx.ret(v)` returns `v` at once and the function does not run |
| `postfix(place, fn)` | when that function returns | `ctx.x(0)`: its result, `ctx.setX(0, v)` changes it; `ctx.arg(i)`: argument `i` (0 to 7) as it was called |

| `ctx` member | What |
| --- | --- |
| `x(i)` | register `x0`..`x30` as a number (signed) |
| `setX(i, v)` | register `xi` set to `v` |
| `w(i)` | its low 32 bits, unsigned (`w0`..`w30`) |
| `skip()` | a hook: the instruction there is not run; the game goes on after it |
| `sp()` | the stack pointer as the game's code has it there |
| `flags()`, `setFlags(nzcv)` | the condition flags: N Z C V as 8 4 2 1 |
| `ret(v)` | a prefix: return `v` (in `x0`) to the caller at once |
| `arg(i)` | a postfix: the function's argument `i` |
| `s(i)`, `d(i)` | vector register `i` (0 to 31) as its float (`s0`..`s31`) or double (`d0`..`d31`) |
| `setS(i, v)`, `setD(i, v)` | the same, set as the scalar instruction sets it: the rest of the register 0. A prefix returning a float: `ctx.setS(0, v); ctx.ret(0)` |

```ts
let adds = 0;
let counts = 0;
let most = 0;

// a prefix: before the function runs; its arguments are x0..x7
game.patch.prefix("pouch_add", () => {
  adds++;
});

// a postfix: as it returns; x0 is its result, ctx.arg(i) the arguments it was called with
game.patch.postfix("pouch_count_by_name", (ctx) => {
  counts++;
  most = Math.max(most, ctx.x(0));
});

// a hook: before one instruction, with every register (this one is a bl: x0..x7 are its arguments)
game.patch.hook("arrow_material_take", (ctx) => {
  console.log("an arrow takes", ctx.x(2), "of its material"); // console.log works on any thread
});

game.on("menu_open", () => console.log(`pouch_add ${adds} calls, pouch_count_by_name ${counts}, most ${most}`));
```

The handle a patch returns: `enabled` (set it `false` and the patch returns before any JavaScript, costing nothing,
until it is set `true` again), `calls` (its function's calls so far), `left` (left out for its rate, below). A fourth
argument, `{ rate: 10000 }`, raises the calls a second a patch may take (20,000 at most).

`game.patch.word(place, word)` puts a word of the game's code at a place, and `game.patch.nop(place)` makes the
instruction there do nothing; both at the top level, from the commit on, taken back when the scripts install again.

In a patch, natives marked "(the game's threads)" (`pouch.use`, `pouch.remove`, `pouch.destroy_attachment`) work: the
game's thread that hit the patch makes their call, as the game's main thread makes a handler's. The rest of the
game's natives, and nodes, belong to handlers; "(any thread)" ones work anywhere.

The limits:

- **32 patches** for all scripts together. More throws `game.patch: 32 patches for all scripts, all made`.
- **2,000 calls a second** for each patch (or its `rate`). A patch called more often than that within one second is
  left out: it stops running, a red note says `A script's patch is called too often: left out`, and the log gives its
  number (`scripts: patch 3 called over 2000 times a second: left out`). It stays out until the scripts install again.
  Hot code is a C mod's job ([patching](../c/patching.md)).
- **No `replace`.** That is C only; a prefix that returns at once does the same for one function.
- `ctx` is only valid while `fn` runs: read what you need from it there, not later.
- JavaScript never runs on one of the game's threads: upstream runs them on stacks of their own at times, which
  JavaScriptCore cannot use. It all runs on the scripts library's own thread, the game's thread waiting meanwhile
  (handlers too: the game's main thread makes their natives' and nodes' calls for them while it waits). The registers
  are the same; each patch costs some microseconds more, so it should stay short.
- `setS` and `setD` zero the rest of the vector register, as the game's own scalar instructions do. Right after an
  instruction that wrote a scalar (`ldr s0`, `fmul s17, ...`) that is exactly what is there; elsewhere the game may be
  using the whole register.

## Game memory and the named offsets

`game.mem` reads and writes the game's memory, from any thread (patches too):

| Call | Gives |
| --- | --- |
| `game.mem.u8(address)`, `u16`, `u32`, `u64` | the number there, or `undefined` where nothing can be read |
| `game.mem.f32(address)`, `f64` | the float or double there, or `undefined` |
| `game.mem.set_u8(address, v)` .. `set_u64`, `set_f32`, `set_f64` | `1` when written, else `0` |
| `game.mem.i8(address)` .. `i64` | the signed number there, or `undefined` |
| `game.mem.cstr(ptrAt, most)` | the C string the pointer at `ptrAt` leads to (`most` bytes, 256), or `undefined` |
| `game.mem.vec3(address)`, `set_vec3(address, [x, y, z])` | three floats |
| `game.mem.read(address, n)`, `write(address, bytes)` | `n` bytes as a `Uint8Array` (64 KB at most); bytes written from an array-like |

They never crash the game: a read goes through the loader's fault-safe read (about a microsecond), a write through the
kernel, which refuses memory that is not writable, such as the game's code (patching code is `game.patch`'s job). A
script's numbers hold 53 bits exactly: addresses fit, a `u64` above 2^53 does not.

`game.offsets` holds the named offsets and constants of `include/zonai/game.h` ([the game's objects](../c/game-objects.md)),
so a script reads an object the way a C mod does, without magic numbers: `game.offsets.WEAPON_FUSED`,
`game.offsets.CAMERA_UP`, `game.offsets.WEAPON_SLIPPERY`; and what natives take and answer, by `sdk.h`'s names
(`SDK_MAP_OPEN`, `SDK_ICON_ALTITUDE`, `SPAWN_STATE_MATERIALIZED`). The typings list each with its comment.

`examples/scripts/cart_surf.ts` is `mods/cart_surf.c` as a script: right after the game loads a shield's surf wear into
`s0`, it is 0 when the shield is fused with something slippery.

```ts
const on = game.switch("No shield wear surfing on carts, sleds, ice");
const { WEAPON_FUSED, WEAPON_FLAGS, WEAPON_SLIPPERY } = game.offsets;

function noWear(ctx: PatchContext, shield: number): void {
  if (on() && game.mem.u8(shield + WEAPON_FUSED) && (game.mem.u32(shield + WEAPON_FLAGS) ?? 0) & WEAPON_SLIPPERY) {
    ctx.setS(0, 0); // the ratio the game just loaded: none
  }
}

game.patch.after("shield_surf_wear_load", (ctx) => noWear(ctx, ctx.x(0)));
game.patch.after("shield_surf_hit_wear_load", (ctx) => noWear(ctx, ctx.x(9)));
```

## Reaching further

| Call | What it does |
| --- | --- |
| `game.sym(place)` | a place's address (main + its offset in `data/names.txt`), 0 for none |
| `game.upstream(name)` | an export of upstream's runtime: its address, 0 for none |
| `game.call(place, sig, ...args)` | the game's function at a place (or an address) called with a signature in `natives.def`'s letters: `"i:si"` returns an int and takes a string and an int; returns `i`, `p`, `u` or `v`, ins `i f d s p u v`, outs `I U F D V S L T`. In a handler (on the game's main thread) or a patch (on the thread it hit); a wrong signature crashes the game |
| `game.shared(name)` | one object a name, the same for every script until they install again |
| `game.emit(name, data)` | an event to every library and script (`h->emit`): `data` as text, an object as its JSON. `game.on(name, fn)` takes any library's or script's event by its name |

```ts
game.on("menu_open", () => {
  const hash = game.call("name_hash", "i:si", "Player", 0); // the game's own string hash: as game.gd.hash("Player")
  console.log("Player hashes to", hash, game.gd.hash("Player"));
});
game.shared("party").count = 3; // another script reads game.shared("party").count
game.on("party_changed", (data) => console.log("a library or script says", data));
game.emit("party_changed", { count: 3 });
```

## Vectors

`game.vec` is `<zonai/vec.h>` for scripts: plain functions on `[x, y, z]` arrays, from any thread.

| Call | Gives |
| --- | --- |
| `add(a, b)`, `sub(a, b)`, `scale(a, s)`, `cross(a, b)`, `lerp(a, b, t)` | a new `[x, y, z]` (`lerp`: `t` 0 is `a`, 1 is `b`) |
| `dot(a, b)`, `len(a)` | a number |
| `norm(a)` | `a`'s direction, length 1 (`[0, 0, 0]` stays) |
| `dir(yaw, pitch)`, `yawPitch(d)` | the game's direction for a yaw (about +y, from +z) and a pitch (up from the horizon), in radians; and back, as `[yaw, pitch]` |
| `clamp(v, lo, hi)` | `v` within `lo..hi` |
| `ease(dt, rate)` | how far toward a target to move in `dt` seconds at `rate` per second, the same at any frame rate |
| `axis(v, deadzone)` | a stick's axis (-1..1) with its dead zone taken out: 0 inside it, then 0..1 from its edge |

```ts
const { add, sub, scale, dir, ease } = game.vec;
const at: Vec3 = [0, 0, 0];
const yaw = Math.PI / 2; // facing +x
const step = (target: Vec3, dt: number): Vec3 => add(at, scale(sub(target, at), ease(dt, 8))); // part way there
const ahead = add(at, scale(dir(yaw, 0), 10)); // 10 m ahead, level
```

## Timers

`game.after(ms, fn)` runs `fn` on the game's main thread once `ms` milliseconds have passed, to about a frame; it
returns an id that `game.cancel(id)` takes back. `fn` runs where natives work, like a handler; a timer set at a
script's top level starts counting at once. Timers stop with the scripts when they install again.

While no timer is due nothing runs: the library compares the soonest one with the clock in C, once a frame, and calls
JavaScript when its time has come. So a function that asks for its own next turn is the way to do something every so
often. A `"frame"` handler that compares `Date.now()` runs its JavaScript each frame for the same.

```ts
const id = game.after(5000, () => game.note("five seconds"));
game.on("menu_open", () => game.cancel(id)); // the menu opened first: no note
```

## The DualSense triggers

`game.dualsense` lets a script take over the effects the game sets on a DualSense's adaptive triggers (upstream's
"DualSense bow trigger" setting must be on for the bow's):

- `game.dualsense.onSlope(fn)`, at a script's top level: `fn({trigger, start, end, lo, hi})` each time the game sets
  a trigger's slope effect, on the thread it sets it from (natives marked "(any thread)" only there). Returning `true`
  takes it over: the game's own effect is not applied.
- `game.dualsense.onOff(fn)`, at a script's top level: `fn(trigger)` each time the game turns a trigger's effect off.
- `game.dualsense.slope(trigger, start, end, lo, hi)`: a slope effect on a trigger the handlers saw, as the game would
  set it (on the Mac's main thread, soon after); a number that is not such a trigger throws.

Scripts' handlers run before the C mods' (the scripts library loads first): with both `bow_trigger` and
`bow_trigger.ts` on, the script takes the effect. `tools/zn dualsense slope <start> <end> <lo> <hi>` and
`tools/zn dualsense off` run the handlers on a stand-in trigger whose own effect is a log line, to try a script without
a controller ([the socket](../reference/socket.md)).

`examples/scripts/bow_trigger.ts` is `mods/bow.c` as a script: the bowstring's effect builds up over the draw in 12
steps instead of at full strength.

```ts
const STEPS = 12;
const on = game.switch("R2's bowstring builds up as Link draws (no kick)");
const time = game.value("time", "Build-up time (s)", 0.1, 2, 0.48); // bow_trigger.time, the C mod's too
let ramp = 0; // the running build-up's number: a newer one, or the trigger off, ends it
let bow = 0; // its trigger

function step(effect: TriggerSlope, id: number, i: number): void {
  if (id !== ramp || effect.trigger !== bow) {
    return;
  }
  const x = (i + 1) / STEPS;
  const f = on() ? x * x * (3 - 2 * x) : 1;
  game.dualsense.slope(effect.trigger, effect.start, effect.end, effect.lo * f, effect.hi * f);
  if (f < 1) {
    game.after((time() / STEPS) * 1000, () => step(effect, id, i + 1));
  }
}

game.dualsense.onSlope((effect) => {
  if (!on()) {
    return false; // the game's own effect (or the C mod's)
  }
  bow = effect.trigger;
  step(effect, ++ramp, 0);
  return true;
});

game.dualsense.onOff((trigger) => {
  if (trigger === bow) {
    ramp++;
    bow = 0;
  }
});
```

## Notes and the log

`game.note(text, bad)` shows `text` over the game, at the bottom of its window, for about three seconds: green, or red
when `bad` is `true`. A newer note replaces it. It also writes `note: <text>` to the log. It works anywhere, but a note
made while the scripts install (at a top level) is replaced at once by the loader's own note for the install, and one
made at the game's start, before its window shows, is not shown: the log has both.

`console.log(...parts)` writes one line to the log, `<data>/zonai/zonai.log`: `script <file>: <parts>`, the parts
turned into text as `String()` does and joined by spaces (an object prints as `[object Object]`: use
`JSON.stringify`). It works anywhere. `console` has only `log`.

## The HUD

`game.hud.set(key, row)` keeps a row in the HUD, a box over the game's bottom left that stays till the row is taken
out: a `label`, a bar when there is a `value` (0 to 1), a `text` at its right, in a `color` (`"#rrggbb"`, or `green`,
`red`, `yellow`, `blue`, `white`). Setting a key again changes its row in place; the box is drawn again each time, so
a few times a second is fine. `game.hud.clear(key)` takes one row out, `game.hud.clear()` all of the script's. The rows
are the script's own (its keys never meet another script's) and go when the scripts stop or install again. The HUD
holds 16 rows for all mods; the loader's command `hud` lists them in the log (`hud: <label> <value> <text>`).

```ts
game.hud.set("hunger", { label: "Hunger", value: 0.7, text: "70%", color: "#d9a441" });
game.on("menu_open", () => game.hud.clear()); // the pause menu shows over it otherwise
```

C mods: `h->hud(ZN_LIB, key, spec)`, the row as JSON (`"{\"label\": \"Hunger\", \"value\": 0.7}"`), `NULL`
for spec taking it out ([the host API](../c/host-api.md)).

## Marks over the picture

`game.marks.set(key, marks, alpha = 1)` draws dots and polygons over the game picture, for things whose place on the screen
the script knows (what is on a map has [its own](#markers-and-routes-of-your-own)). Places are in the game's UI: 1920 x 1080,
`[0, 0]` its centre, y up, fitted to the window as the picture is. Colours are `0xRRGGBBAA`.

```ts
game.marks.set("aim", [
  { at: [0, 0], size: 8, color: 0xffffffc0 }, // a dot: size its diameter, line its ring's colour
  { points: [[-40, -30], [40, -30], [0, 40]], color: 0, line: 0x5ac8ffff, size: 2 }, // a polygon: size its outline's width
]);
game.marks.clear("aim"); // clear(): all of the script's
```

Setting a key replaces its marks; what is wrong with them is thrown, and what it had stays. Other scripts' and mods' marks
are never touched. They go when the script does, and while the Scripts switch is off. The loader takes one set a library,
so 256 marks and 8192 points are for all scripts together. C mods: `h->shape_marks`, which can also cut its set to a
rectangle.

## The per-save store

`game.store` keeps strings with the save slot ([the store](../sdk/store.md)): a value set is written when the game
next writes that slot, and comes back when it loads (then `store_loaded` runs).

| Call | What |
| --- | --- |
| `game.store.get(mod, key)` | the value, or `undefined` (any thread) |
| `game.store.set(mod, key, value)` | a value kept with the slot; `""` takes it out (any thread) |
| `game.store.slot()` | the slot the store holds (the last one loaded), -1 before a load (the game's main thread) |

```ts
const mod = "example";
game.on("store_loaded", (slot) => {
  const seen = Number(game.store.get(mod, "seen") || 0) + 1;
  game.store.set(mod, "seen", String(seen)); // written with the game's next save of this slot
  game.note(`Slot ${slot} loaded ${seen} times with this script`);
});
```

`get` and `set` work on any thread, so a patch can keep a count in the store as it happens
([examples/scripts/pickups.ts](../../examples/scripts/pickups.ts)).

## Numbers

Every number in JavaScript is a double. Integers are exact up to 2^53; a 64-bit value above that (a register holding
something other than an address or a count) loses its low bits in `ctx.x(i)`, and `ctx.setX(i, v)` writes `v` as a
64-bit integer. An int argument to a native is cut to 32 bits. Addresses in the game's memory are well below 2^53 and
pass through exactly.

## Errors

A thrown error, from a script's top level or from any function the game calls, is a red note
`<file>:<line>: <message>` and a log line `scripts: <file>:<line>: <message>`; the line is the file's own, in
TypeScript too. The other scripts and handlers go on. A handler that throws stays registered and is reported each time.

An error while the scripts install (at a top level, a file that does not compile, a script left out for its name) is
followed at once by the loader's note for the install, which takes the red note's place: read those in the log
(`tools/zn log 40`, or `<data>/zonai/zonai.log`).

## Input

| Call | What it does |
| --- | --- |
| `game.pad.take(on)` | takes the controller from the game (it gets one at rest) or gives it back; buttons held as it is given back stay away from the game until let go. The scripts share one take; it ends when they install again |
| `game.pad.read()` | `{ taken, held, pressed, lx, ly, rx, ry, lt, rt, at }`: the buttons held and pressed since the last read (`game.buttons`' bits), the sticks -1..1, the analog triggers 0..1, when the game read it (ms) |
| `game.pad.holdBack(buttons)` | those buttons kept from the game from its next read until each is let go |
| `game.input.free("key0" \| "touchpad")` | the game has that input free: no settings panel, the player's layouts do not use it |
| `game.input.active()` | the game has the input at all: `false` while the port's own settings panel or a text entry has it (Zonai Hook's panel does not take it) |
| `game.prompts.onDraw(fn)` | at a script's top level: `fn({ device, playstation, codepoint, moved })` as the port draws a button prompt, on the thread that draws it; `true` keeps the font's own glyph (a button icon mod's). `moved`: the player's layout moved those buttons, so the font's glyph would name the wrong one. The port draws a glyph once for each of the game's textures and keeps it: another answer, or the script gone, shows in what it draws next, not in what is drawn already |

```ts
game.on("key", (code) => {
  if (code === game.keys.DIGIT_0 && game.input.free("key0")) {
    game.pad.take(!game.pad.read().taken); // 0 takes the controller, 0 again gives it back
  }
});
game.on("frame", () => {
  const p = game.pad.read();
  if (p.taken && p.pressed & game.buttons.A) {
    console.log("A, the sticks at", game.vec.axis(p.lx, 0.08), game.vec.axis(p.ly, 0.08));
  }
});
```

## When the scripts run again

Adding, changing or removing any script or module in `<data>/zonai/scripts` installs the scripts library again (the
folder is looked at every 60 frames). Every script then runs again from its top in a fresh context: handlers, patches
and values are registered anew and the old ones go, variables start over, queued `game.later` work is dropped, and a
patch that was left out is back. Values keep their numbers. What should outlive that belongs in a value, the store,
or `game.keep(key, init)`: an object kept across installs (as JSON, 64 KB for all scripts): the first time `init`,
then the object as the last install left it. `"stop"` runs before an install, `"ready"` at its first frame.

```ts
const state = game.keep("flight", { flying: false, speed: 12 });
game.on("ready", () => console.log(state.flying ? "still flying, at" : "landed, at", state.speed, "m/s"));
```

## The typings

`game.d.ts` (written by `tools/zn.py install`) types all of the above. The names a script can use:

| Type | What |
| --- | --- |
| `Vec3` | `[number, number, number]` |
| `Actor` | an actor's address, or `"player"` |
| `PouchItem` | an item of `game.pouch.items` |
| `PatchContext` | a patch function's `ctx` |
| `Running<N>`, `NodeState<N>` | what `game.execute.<Name>` and `game.node.start` return, and what `then` passes |
| `QueryCalls`, `OneShotCalls`, `ExecuteCalls`, `SeqCalls` | `game.query`, `game.oneshot`, `game.execute`, `game.seq`: each node a function |
| `ActorName`, `ItemName`, `ItemsOf`, `MsgFile`, `LocationName`, `Place`, `EnumName` | the game's catalogs as names: the natives taking one (`pouch.*`'s item, `actor.find`, `msg.text`'s file, `game.patch`, `game.sym`, ...) check a literal against them |
| `Named<T, U>` | such a parameter: a literal must be one of `U` (a misspelt `"Item_Enemy_1B"` is an error), a `string` variable passes |
| `Events` | the events and their handlers |
| `Enums`, `<Type>Member` | the game's enums, and each one's member names |
| `GameData`, `GD$<Path>` | `game.data` and each struct's fields |
| `OneShotNodes`, `ExecuteNodes` | each script node's inputs and outputs, by its full name (`game.node`) |
| `GdInt`, `GdBool`, `GdFloat`, `GdString`, `GdEnum`, `GdVec3` | the game data names of each type (any other string is allowed too) |
