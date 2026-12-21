# What a mod can do in the game

Everything a script or a C mod can reach, where it is documented, and recipes for common things, each checked live
in the check's save (`zn.py check --only recipes`).

## What there is

| Part | What it reaches | Scripts | C | Reference |
| --- | --- | --- | --- | --- |
| Script nodes | the game's own building blocks: about 5,100 queries, one-shot actions, actions over frames and the logic graphs' triggers and held nodes (the player, actors, the world, the weather, sound, the UI, saving, events) | `game.query.<Name>`, `game.oneshot`, `game.execute`, `game.trigger`, `game.hold`, `game.seq` | `sdk_nodes` | [nodes](reference/nodes/README.md), [nodes as calls](sdk/nodes.md) |
| Game data | the game's state: flags, counters, the pouch, the player's status, the map's progress (17,154 named values) | `game.data.<Path>` | `sdk->gd_get_*`, `gd_set_*` | [game data](reference/gamedata/README.md), [game data by path](sdk/gamedata.md) |
| Natives | the SDK's own calls: the pouch, the player, actors, messages, the store, icons, the pause menu | `game.<area>.<name>` | `sdk_use` | [natives](sdk/natives.md) |
| Events | the save written and read, the pouch changing, the pause menu, a game loaded | `game.on` | `h->on_event` | [events](sdk/events.md) |
| The game's events | 7,263 named talks, cutscenes and system demos, started by name; what their flowcharts' actors do | `game.event.request`, `playing`, `played` | `sdk_nodes` (`seq.oneshot.RequestEvent`) | [events](reference/events/README.md), [event actions](reference/event-actions/README.md) |
| Patches | the game's code itself, at a named place: before, after or instead of a function or an instruction | `game.patch` | `h->prefix`, `h->hook`, ... | [patching](c/patching.md), [places](reference/places.md) |
| Memory | the game's objects by their named offsets | `game.mem`, `game.offsets` | `game.h` | [the game's objects](c/game-objects.md) |
| The HUD | rows kept over the game (a label, a bar, a text) | `game.hud` | `h->hud` | [the scripts' API](js/api.md#the-hud) |
| Input | the controller, the keyboard, the DualSense's triggers | `game.pad`, `game.on("key")`, `game.dualsense` | `h->pad_read`, ... | [the scripts' API](js/api.md#input), [services](c/services.md) |
| The game's names | every actor, pouch item, message file and label, location, enum, animation command, UI screen, rumble, challenge and loading tip | the typings complete them, and check a literal where a native or a node takes one | | [actors](reference/actors.md), [items](reference/items.md), [messages](reference/messages/README.md), [locations](reference/locations.md), [enums](reference/enums.md), [animations](reference/animations/README.md), [screens](reference/screens.md), [rumbles](reference/rumbles.md), [challenges](reference/challenges.md), [tips](reference/tips.md) |

## Recipes

`examples/scripts/recipes.ts` runs each of these on a command (`recipe where`, `recipe time 7 30`, ...). They run on
the game's main thread: in a script, in a handler; in C, in a frame handler or `h->on_game_thread`. C's `sdk` is
`sdk_use(h)`, `n` is `sdk_nodes(h)`.

### Where the player is, and what they hold

```ts
const here = game.query.GetResidentPlayerPos(); // { Pos: [x, y, z], IsValid, ok }; or game.player.pos()
const sword = game.player.equipped("Weapon"); // an actor, 0 for none: Bow, Shield, ... (DynamicEquipmentSlot)
console.log(here.Pos, sword ? game.actor.name(sword) : "none"); // "Weapon_Sword_057"
```

```c
float pos[3];
char name[SDK_NAME];
const uint64_t sword = sdk->player_equipped(0); /* DynamicEquipmentSlot: Weapon 0, Bow 3, Shield 4 */
if (sdk->player_pos(pos) && sword && sdk->actor_name(sword, name)) { ... }
```

### The time of day

An Execute node: it sets the time over its frames, then reports success.

```ts
game.execute.WmSetTime({ TimeHour: 7, TimeMin: 30 }).then(() => {
  const now = game.seq.query.GetCurrentTime(); // { Hour: 7, Minute: 30, ... }
});
```

```c
ZNNode *k = n->begin("ExecuteWmSetTime");
const int id = k && n->set_int(k, "TimeHour", 7) && n->set_int(k, "TimeMin", 30) ? n->start(k, 0) : 0;
/* sdk->node_state(id, out) says when it is done */
```

### Moving the player

`ExecuteActorForceSetPos` places its owner at `Destination`; the player is placed as the game's frame runs, then
lands.

```ts
const from = game.player.pos();
if (from) game.execute.ActorForceSetPos({ Destination: game.vec.add(from, [20, 5, 0]) }, "player");
```

```c
ZNNode *k = n->begin("ExecuteActorForceSetPos");
const float to[3] = {x + 20, y + 5, z};
if (k && n->set_vec3(k, "Destination", to)) {
    (void)n->start(k, sdk->player_actor());
}
```

### Rupees

The game's own: `OneshotIncreaseRupee`, as the player (the counter counts up as a chest's do). The rupees are game
data too, for taking some away; a write shows a frame on.

```ts
game.oneshot.IncreaseRupee({ Value: 100 }, "player");
game.data.PlayerStatus.CurrentRupee -= 50;
```

```c
ZNNode *k = n->begin("oneshot.IncreaseRupee");
if (k && n->set_int(k, "Value", 100)) {
    (void)n->run(k, sdk->player_actor());
}
n->end(k);
```

### Items in the pouch

Through the game's own pouch: the count, the screen and `pouch_changed` follow. Item names:
[items](reference/items.md).

```ts
game.pouch.add("Item_Fruit_A", 3);
game.pouch.remove("Item_Fruit_A", 3, "Use"); // a reason (PouchReason): true when there were enough
```

```c
(void)sdk->pouch_add("Item_Fruit_A", 3);
(void)sdk->pouch_remove("Item_Fruit_A", 3, POUCH_REASON_USE);
```

### An actor in the world

The game makes it within frames; `actor.find` finds it by name then. Actor names: [actors](reference/actors.md).

```ts
const p = game.player.pos();
if (p) game.actor.spawn("Item_Fruit_A", game.vec.add(p, [1.5, 1, 0]));
```

```c
float p[3];
if (sdk->player_pos(p)) {
    const float at[3] = {p[0] + 1.5F, p[1] + 1, p[2]};
    (void)sdk->actor_spawn("Item_Fruit_A", at);
}
```

#### Opt in to awake creation

The original `actor.spawn` keeps its existing names, coordinates and initialization. Its accepted requests
may leave a sleeping actor. For awake requests use the matching SDK and scripts builds together.
C mods must use the extended SDK table only with this SDK build or a compatible successor.

`actor.spawn_awake` forwards a nonempty actor ID at finite world coordinates 0.5 to 5 metres
from the player. It refuses during loading. The game resolves the ID. Choose a clear point above solid ground.
No owner, event or placement context is supplied. Context-sensitive actors can fail or destabilize the session.
A return of 0 means local or native refusal. A return of 1 means the game accepted the request.
Creation can still fail later. Do not automatically retry.

For a controlled test, check that the name is absent before requesting it. After the game advances, check the new
actor's name and position together, then verify that it is visible and can be picked up. A name lookup alone cannot
attribute an actor to a request, especially with other objects of the same type nearby. No request handle is issued.

```ts
const pos = game.player.pos();
if (pos) game.actor.spawn_awake("Item_Fruit_A", game.vec.add(pos, [1.5, 1, 0]));
```

### Life and stamina

The player's own, in its components (game data's `PlayerStatus.Life` and `.Stamina` are copies the game writes from
them each frame): life in quarter hearts up to its max, stamina up to `PlayerStatus.MaxStamina` (1400 a full wheel).

```ts
const life = game.player.life(); // { now: 44, max: 44 }: 11 hearts
game.player.set_life(12); // 3 hearts: 0 is dead
const stamina = game.player.stamina(); // { now: 1400, extra: 0 }
game.player.set_stamina(700); // half a wheel
```

```c
int now, max;
if (sdk->player_life(&now, &max)) {
    (void)sdk->player_set_life(now - 4); /* a heart off */
}
```

### A flag

Any game data value by its name; a write shows a frame on.

```ts
game.data.DemonStatue_MeetCount = 7; // typed: a number
game.gd.set_int("DemonStatue_MeetCount", 7); // the same by path, for a name the typings do not have
```

```c
(void)sdk->gd_set_int("DemonStatue_MeetCount", 7);
```

### The weather

A Hold node: the weather is the given one while it is held, the game's again once it is let go. `Weather` is a number
(as checked live, the game's list `Invalid, Bluesky, Cloudy, ...` less one): 0 Bluesky, 1 Cloudy, 2 Rain, 3 HeavyRain,
4 Snow, 5 HeavySnow, 6 ThunderStorm, 7 ThunderRain. `game.query.Weather()` reads it back, and
`game.hold.WmCheckCurrentIconWeather()` the icon (Sunny, Cloudy, Rainy, Snowy, Thunder). Stop one before holding the
next a frame later: a stop and a start in one frame, the stop wins.

```ts
const rain = game.hold.WmSetWeather({ BootUp: true, Weather: 2 });
// ... later
rain.stop();
```

```c
ZNNode *k = n->begin("hold.WmSetWeather");
int id = 0;
if (k && n->set_bool(k, "BootUp", 1) && n->set_int(k, "Weather", 2)) {
    id = n->start(k, 0); /* sdk->node_stop(id) lets it go */
} else {
    n->end(k);
}
```

### Gravity

`TriggerSetGravityMasterScale` (a Hold node, for its base) scales the world's gravity while it is held: at 0.2 the
player fell 3.2 m in 0.7 s where they fall 13 m.

```ts
const floaty = game.hold.TriggerSetGravityMasterScale({ IsDrive: true, GrabityScale: 0.2 }); // the game's spelling
floaty.stop();
```

### A tip on screen, the battle music, saving

```ts
game.oneshot.OpenInstantTips({ InstantTipsType: 1 }, "player"); // the screen InstantTips_00 opens
const battle = game.hold.SoundForceBattleBgm({ IsForceBattle: true }); // the battle music till battle.stop()
game.oneshot.AutoSaveMgrRequestAutoSave({}, "player"); // the game's autosave: save_write follows
```

The autosave is the game's own: it writes the save slot. The game drops a request made within about a minute of a
load (checked live); ask again. `game.seq.query.IsScreenClosed({ ScreenName: "InstantTips_00" })` says whether the tip
shows; the screens' names are in `RSDB/UIScreen` (`tools/zn romfs dump`).

### An event

The game's named events ([events](reference/events/README.md)) start by name. An event takes control of the game; one
that waits for the player (a message) waits till they go on. `DmF_SY_ScopeEnd` is a short one that ends by itself.

```ts
game.event.request("DmF_SY_ScopeEnd"); // game.seq.oneshot.RequestEvent({ EventName })
game.after(500, () => console.log(game.event.playing(), game.event.played("DmF_SY_ScopeEnd")));
```

```c
ZNNode *k = n->begin("seq.oneshot.RequestEvent");
if (k && n->set_string(k, "EventName", "DmF_SY_ScopeEnd")) {
    (void)n->run(k, 0);
}
n->end(k);
```

### A whole mod: survival

[examples/scripts/survival.ts](../examples/scripts/survival.ts) puts the parts above together: hunger, thirst and rest
meters in the HUD (`game.hud`), drained once a second by the game's clock (`seq.query.GetCurrentTime`) and faster by
what Link does (`BSAGetActionVerb`), heat and cold (`GetPlayerHeatLevel`, `GetPlayerColdLevel`) and the battle music
(`hold.SoundCheckInBattle`); filled by eating and drinking from the pause menu (`pouch_eaten`, with
[lib/food.ts](../examples/scripts/lib/food.ts) for what each item gives), by standing still in shallow water
(`PhysicsCctCheckFloatWater`, `PhysicsCctGetWaterDepth`), by the rain outdoors and by sleep (the clock's jump). Low
meters slow Link (`EventTriggerPlayerSetStickScaleFrame`) and his stamina's return (`player.stamina`,
`set_stamina`); an empty one takes a quarter heart every 30 s (`player.set_life`). The meters are kept with the slot
(`game.store`) and across installs (`game.keep`); the switch and its values are in the panel. The check's `survival`
phase runs each of these.

### Link's state

Checked live in a research session (`game.query.<Name>(..., "player")`, each run as the player):

| What | How | Seen |
| --- | --- | --- |
| what he does | `BSAGetActionVerb({ ActionSlot: 0 })`'s `ActionVerb` (the `ActionVerb` enum) | Wait 40 standing, Walk 1, Land 32, ParasailGlide 94; the enum's Run 4, Climb 70, Swim 97, Dash 192, Sleep 38 |
| in the air, gliding, swimming | `BSAIsActionVerbAttribute({ Attribute })` (`ActionVerbAttributes`: InAir 21, Parasail 26, Swim 14, Climb 22) | true while gliding for 21 and 26 |
| in water | `PhysicsCctCheckFloatWater()`'s `IsInWater`, `PhysicsCctGetWaterDepth()`'s `WaterDepth` | 1 and 0.34 m standing in a marsh's shallow water |
| heat, cold, shelter, rain | `seq.query.GetTemperaturePlayerPos()`, `seq.query.GetPlayerHeatLevel()` / `GetPlayerColdLevel()`, `WorldInfoGetIsUnderRoof()`, `WorldMgrIsRain()` | 18 °C, levels 0, no roof, no rain |
| on the ground | `PhysicsCctIsOnGround()` | 1 |
| the clock | `seq.query.GetCurrentTime()` | one minute of the game's a second (20 in 20 s): a day is 24 minutes |

His action has two slots (`game::bsa::ActionSlots`: Main 0, Sub 1, SP 2, SP2 3, SP3 4, the enum's names at
main+0x3637a40, read by main+0x197b324). Slot 0 (Main) is his body's: walking, climbing (`Climb`, `ClimbLadder`,
`WaterfallClimbing`), throwing (`Throw`, `ThrowWeapon`). Slot 1 (Sub) is his hands': `UseBow` aiming, `Scope`,
`UseSpecialPower`, `ThrowMaterial`, `Drawn`, `Sheathed`. Player.pack's `AI/Player.scheduler.*` set the Main verbs and
`AI/Player.sub.scheduler.*` the Sub ones (`ExecuteBSASetActionVerb` with `ActionSlot` Main or Sub). `BSAGetActionVerb`'s
run (main+0x25e9b78) reads the actor's BSA component (its components at +0x228, the BSA at +0x158) and the slot at
+0x1f0 + slot * 8. It takes the slot below 5, or slot 0 for any other value, and answers `None` for an empty slot.
`BSAGetActionVerbStatus` and `BSAIsActionSlotInterrupt` bound it the same way. Slot 1 is static only so far: not checked
live.

Every ability is the Sub slot's `UseSpecialPower`: `AI/Player.sub.action.specialpower.module` picks the power
(`SelectorPlayerSpecialPower`: `UltraHand`, `OneTouchBond` (Fuse), `ReverseRecorder` (Recall), `CeilingClipper`
(Ascend), `SheikahCamera`, `AutoBuilder`, `Amiibo`) in native code, so the verb does not tell them apart; no documented
query names the power in use (the `SpecialPower` queries ask about the actor held, rewound or built). The paraglider
open is the Main slot's `ParasailGlide` (seen live above); the other airborne actions, `Fall`, `Glide` and `AirDive`,
are not it (`AI/Player.scheduler.*`: each can lead to `ParasailGlide`; which of them is skydiving is not checked live).

`PhysicsCctSetSpeedRate` on the player reads back (`PhysicsCctGetSpeedRate`) and stays set, but does not slow him (10.7
m against 9.6 m walked in 2 s at 1 and 0.3). `EventTriggerPlayerSetStickScaleFrame({ Frame, Scale })` does: it scales
the stick for `Frame` frames, then wears off (5.4 m walked in 2 s at 0.7, 9.8 m without it).

Eating from the pause menu goes through `pouch_menu_use` (data/names.txt), whose `game_data_add_int(-1)` on the item's
`StockNum` (`pouch_eat_take_call`) is the eat: `pouch_changed` follows, with no reason (it does not pass
`pouch_count_stat`, which the pouch's own add and remove report to). The events `DmF_SY_SleepBed`, `DmF_SY_SleepHotel`
and `DmF_SY_Camp` (a bed, an inn, a campfire) set their `HavePlayedEvent.*` flags once and keep them: a sleep shows as
the clock's jump.

The player's life and stamina are in their components (game.h `COMPONENTS_LIFE`, `COMPONENTS_STAMINA`): a write there
sticks, and the game data's copies follow a frame on.

### Not here, and why

| Wanted | What was found |
| --- | --- |
| the weather by `OneShotWmSetWeatherForFlowchart` | it crashes the game a few seconds after it runs (the SDK refuses it); `HoldWmSetWeather` above works |
| heal and damage by a node | the nodes setting the life (`OneShotSetLife`) or the stamina (`OneshotStaminaAllRecovery`) are refused (member objects); `player.set_life` and `player.set_stamina` (above) write the actor's own. `OneShotPlayerAddStaminaOnce` runs, but a change could not be seen in the check |
| a companion's message | `OneshotShowCompanionMessage` runs, but showed nothing without a companion |
| moving the player with `SeqOneShotSetPlayerPos` | it crashes the game (a sequence node: it wants the event system around it); the SDK refuses it |

A node the SDK does not refuse can still need the game's AI or event system around it: try one in a research session
first (`tools/zn.py session`), as these were.
