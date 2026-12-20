# Using the mods

This page is for playing with Zonai Hook: the in-game panel, the notes over the game picture, every mod and its
switch, the live values, and the commands you can send while the game runs. To install it first, see
[install](install.md); for how the pieces fit together, [concepts](concepts.md); when something does not work,
[troubleshooting](troubleshooting.md). Writing your own mods starts at [the index](README.md).

`<data>` below is the port's data folder, `~/Library/Application Support/MacNativeGames/TOTK`.

## The Zonai Hook panel

The panel lists every library and its mods, switches them on and off, sets the live values and shows the recent
reloads. Open it with any of these, while the game has the input (upstream's settings panel is not open):

| Input | Opens the panel when |
| --- | --- |
| Key 9 | key 9 is not used in your keyboard layout (`keyboard.txt`) |
| Holding a DualSense or DualShock touchpad for a second | the touchpad is not upstream's settings button and does not drive a game button in `controls.txt` |
| The menu bar: Zonai Hook › Open the panel (9) | the game has the input |

While the panel is open, the game and the mods get a controller at rest. A button held as the panel opens is no
press; buttons held as it closes are kept from the game until you let them go.

| Controller | Keyboard | What it does |
| --- | --- | --- |
| D-pad or left stick up / down | Up / Down arrows | move between the rows (held: repeats) |
| D-pad or left stick left / right | Left / Right arrows | change the row: a mod off / on, a value down / up; on an action, the page |
| A | Return, Enter or Space | choose: a mod on or off, an action run |
| L / R | Shift-Tab / Tab | the page before / after |
| B, or a touchpad tap | Escape or 9 | close |

The panel reads the game's own controller state, so your button layout applies to it. It closes by itself when
upstream's settings panel opens.

The panel has three pages:

- **Mods.** A heading per library, with its generation, the time it went in, and whether it runs the start version or
  a dev build (a build loaded from elsewhere; see
  [start versions](concepts.md#start-versions-and-builds-from-elsewhere)). Under it, its mods with On, Off or Out
  (red; the line at the bottom says why). A mod loaded for the first time this session is marked "· new". A mod that
  is out cannot be switched, and a mod under another (its parent) only while the parent is on. Then the library's
  actions, those that apply: Keep as start version, Back to start version (or Load the start version), Use the latest
  build (or Load the latest build), Unload (this session). At the end, for all libraries: Back to the start versions,
  and Keep all as start versions while any library runs a dev build.
- **Values.** The live values, under the mod they belong to, each with its range.
- **History.** The last ten changes (reloads, loads, refusals, unloads, keeps), newest first, with their time; the
  bad ones in red.

The menu bar item opens the same panel; it has no other entries.

## Notes over the game picture

A note is one line at the bottom centre of the game picture: green when everything went in, red when something is
out or refused, gone after three seconds; a newer note replaces it. The loader shows one after each change to the
libraries (a reload, a load, an unload, a keep, back to a start version), and at the start only when something is
out or refused. Mods show their own (the bow fuse's cost, a script's error). Every note is also a line in the log,
`<data>/zonai/zonai.log`.

A reload's note reads like `Zonai reloaded: freecam gen 3 · 11 of 11 mods in`: the verb, each library's part (its
new generation, mods new this session, mods out, or "refused" with the reason, or "unchanged"), and how many mods
are in across all libraries.

## The mods

Each mod has a switch: its key in the panel, in the settings file and in commands. A mod switched off stays loaded;
the mod checks its switch and does nothing while it is off (the `sdk` library does not check its own yet, see
below). A switch under a parent is on only while the parent is on too.

| Switch | Library | What it does |
| --- | --- | --- |
| `freecam` | `freecam` | a free camera: key 0, a touchpad tap or the command `freecam` |
| `freecam_map` | `freecam` | the minimap follows the free camera (under `freecam`) |
| `freecam_world` | `freecam` | the world loads around the free camera (under `freecam`) |
| `cart_surf` | `cart_surf` | no shield wear surfing on a shield fused with something slippery |
| `korok_map` | `korok` | every Korok on the map, the found ones checked |
| `korok_minimap` | `korok` | on the minimap too (under `korok_map`) |
| `ps_prompts` | `prompts` | PlayStation button prompts as your button icon mod draws them |
| `bow_trigger` | `bow` | the DualSense's R2 resistance builds up as Link draws the bow |
| `bow_fuse` | `bow_fuse` | a material fused to a bow: its arrows get it free |
| `durability` | `durability` | each weapon's, bow's and shield's durability in the inventory: a gauge in its cell, "left/most" in its details |
| `stowed_gear` | `stowed_gear` | the weapon, bow, shield, their scabbards and the quiver on Link's back hidden, faded out once stowed and back as he draws them (or surfs on the shield); Minus + Plus together toggles it (`<data>/zonai/stowed_gear.txt`: `toggle = zl+down`) |
| `follow_cam` | `follow_cam` | four places for the camera behind Link, cycled in order: close over the shoulder, close, the game's own (the default), farther back; each change eased, the game's own camera back while aiming, locked on or in an event, held as it is while a menu is up (lock-on keeps the distance with `follow_cam_lockon` off; a raised shield keeps the place); while Link climbs (a wall, hanging and moving along a ledge, a ladder, up a waterfall), glides with the paraglider open, surfs on his shield or uses an ability (Ultrahand, Fuse, and Recall, Ascend, Autobuild alike) the game's own framing, distance and field of view, eased in, held through a jump off, a slip, a clamber or a moment with the paraglider closed and half a second after, then eased back to the place (a clamber onto a ledge while walking, falling, skydiving and blocking with a raised shield keep the place); with `follow_cam_bow` off, ordinary bow aiming in the shoulder place keeps its distance and field of view (no added zoom or slide; the eye stays on the game's own aiming line, so the reticle is the game's; a zoom or first person is the game's); walls kept (rays). Each place has its own field of view, in degrees on the game's own (the panel's `follow_cam.fov_stock`, `follow_cam.fov_far`, `follow_cam.fov_shoulder`, `follow_cam.fov_close`, -20 to +30; 0, the default, is the game's own), eased in on a change; whenever the game's camera takes over (climbing, the paraglider, shield surfing, an ability, events, lock-on, aiming, throws, the Purah Pad, the scope and the game's own zooms) the game's own field of view comes back with it, eased out as the place is, and the place's after (the game's own place with degrees of its own hands over as the others do); while the free camera flies the field of view is the free camera's alone, and on landing the place's degrees ease back in on the game's own (its saved value untouched) |
| `follow_cam_select` | `follow_cam` | holding Select (Minus) 0.4 s cycles the camera, once a hold; still holding, the right stick up steps nearer and down farther (shoulder, close, the game's, far; one step a push, the ends stop), left narrows and right widens the place's own field of view by 5 degrees (saved; the stick back in the middle before the next push, a diagonal does nothing until it leans one way); a shorter press is still the map, given as it is let go (under `follow_cam`; another binding in `<data>/zonai/follow_cam.txt`) |
| `sdk` | `sdk` | the SDK the other mods and the scripts use |
| `scripts` | `scripts` | JavaScript and TypeScript mods from `<data>/zonai/scripts` |

### Free camera: `freecam`, `freecam_map`, `freecam_world`

`freecam` detaches the camera from Link and lets you fly it. Turn the flight on and off with:

- key 0 on the Mac's keyboard, when key 0 is not used in your keyboard layout;
- a short tap on a DualSense or DualShock touchpad (a hold of a second opens the panel instead), when the touchpad is
  not upstream's settings button and drives no game button;
- the command `freecam` ([commands](#commands)).

While it flies, the camera has the controller and the game gets one at rest; buttons still held as it lands are kept
from the game until you let them go.

A flight starts at the game's own field of view as the game has it then, never with `follow_cam`'s degrees for its
place or an earlier flight's zoom; if the game's own is a zoom at that moment (aiming a bow, the scope), it starts at
the game's default of 50 degrees instead. While it flies the field of view is the free camera's alone: `follow_cam`
leaves it be. Landing gives the game's own back, and `follow_cam` eases its place's degrees back in.

A menu always keeps the controller. The free camera does not take off while one is up (the pause menu, the map, a load,
upstream's settings panel): the toggle does nothing but say `Free camera: not now, ...`. If a menu comes while it flies,
the controller goes back to the game once the world has stood still for a few frames (about a sixth of a second), and
the camera stays where it is; once the world runs again the camera takes the controller back and flies on, and the
buttons you still hold then (Plus or B that closed the menu) do nothing until you let them go. Landing works at any
time: Plus while it flies, or the toggle again, in a menu too.

| Input | While flying |
| --- | --- |
| Left stick | move forward, back and sideways, where the camera looks |
| Right stick | look around |
| R or X | rise |
| L or pressing the left stick | sink |
| ZR / ZL | faster / slower: an analog trigger by how far it is pressed; a digital one 10 % a press, and on while held past a quarter second |
| D-pad up / down | speed times 1.5 / divided by 1.5 |
| D-pad left / right | zoom out / in |
| B, held | the boost: the speed times `freecam.boost` |
| A | the start field of view (above) and the start speed back |
| Plus | land: the camera goes back to Link |

The speed stays between 0.25 and 600 m/s. Switching `freecam` off while it flies lands it. The flight survives a
reload of its library; unloading the library lands it first.

`freecam_map` makes the minimap show the camera's place instead of Link's while it flies. `freecam_world` makes the
world stream in around the camera instead of around Link, so the places you fly to load. Both are under `freecam`.

| Value | What it sets | Range | Default |
| --- | --- | --- | --- |
| `freecam.speed` | the start speed in m/s (A goes back to it) | 1 to 100 | 12 |
| `freecam.boost` | the speed factor while B is held | 1 to 20 | 5 |
| `freecam.look` | how fast the right stick turns the view | 0.5 to 5 | 1.92 |

The free camera needs the head-look camera that upstream's runtime exports; without it `freecam` is out, and so are
`freecam_map` and `freecam_world`.

### Shield surfing: `cart_surf`

With `cart_surf` on, a shield fused with something slippery (a cart, a sled, ice) takes no wear while you surf on it,
neither as you slide nor when you hit something. Other shields wear as usual.

### Koroks: `korok_map`, `korok_minimap`

`korok_map` puts every Korok on the map, found or not, a found one with a check mark. `korok_minimap` (under
`korok_map`) shows them on the minimap too. Switched off, the map is the game's own.

The check mark comes from a RomFS edit of the map icon's layout that is not part of this repository (the script that
made it is in the history: `git show 464475f:tools/make_korok_map_icons.py`). Without it, found Koroks are shown
like the missing ones.

### Button prompts: `ps_prompts`

For a PlayStation controller with a button icon mod: prompts for buttons in their default place keep the icon mod's
PlayStation glyphs, and a button you remapped gets upstream's live keycap instead. It needs:

- a button icon mod in the RomFS mods folder (its `Font/Font.Nin_NX_NVN.bfarc.zs`); without one, `ps_prompts` is
  out;
- upstream's Input › Button prompts on Auto or PlayStation.

### DualSense bow trigger: `bow_trigger`

When Link starts drawing a bow, upstream sets the DualSense's R2 to resist at full strength at once, with R2 already
pressed deep. With `bow_trigger` on, the resistance builds up over the build-up time instead (12 steps, a smooth
curve from about 2 % to full), and stops when the draw ends. It needs upstream's Input › DualSense bow trigger on.

| Value | What it sets | Range | Default |
| --- | --- | --- | --- |
| `bow_trigger.time` | the build-up time in seconds | 0.1 to 2 | 0.48 |

### Bow fuse: `bow_fuse`

`bow_fuse` lets you fuse a material to one bow, the way swords and shields are fused. Every arrow that bow draws then
gets the material for free.

To fuse:

1. Equip the bow (the bow in hand must be the pouch's equipped one) and aim. With the hint installed (below), the
   game's control guide shows "Fuse to Bow" with its button (ZL: L2 on a PlayStation pad) beside "Select material to
   attach", as one of its own hints.
2. Hold ZL: the game's material menu opens, as Up opens it for the arrow. Pick a material as usual.
3. Let go of ZL: the material goes on the arrow and is fused to the bow. B while the menu is up closes it, and nothing
   is fused.

`bow_fuse.cost` of that material (5 unless you change it) are used, once: the one the menu put on the arrow and
the rest from the pouch, and a green note says "Bow fused (5 used)". With fewer, a red note says how many you have and
nothing more is taken. While you
aim, the game does not see ZL (it sees Up held while ZL is). Fusing the same material again says it is fused already; another material
replaces the fuse and is paid for again.

After that, each arrow that bow nocks gets its material on its own, as if you had picked it, and none is taken for
it. A material you pick in the menu yourself is used for that shot and paid as usual. The pouch must still hold at
least one of the bow's material for the game to put it on the arrow (that one is not used); with none left, a red
note says so.

In the pouch, a fused bow shows like a fused shield: the fused name, the line `<bow> + <material>`, and "Destroy fused
material" in its menu, which takes the fuse off. Its cell keeps the bow's own icon, with the material's icon in its top
right corner (in the bow picker too). The material shows only in the pouch's menus, not on the bow itself.

The fuse belongs to that bow, not to every bow of its kind. It follows the bow as the pouch is sorted or changes, and
ends when the bow breaks or leaves the pouch. It is saved with the game in the SDK's per-save store: when the game
writes a save slot, its fuses go with it (`<data>/zonai/store/slot_NN.txt`), and loading the slot brings them back.
While `sdk.dylib` is not loaded, fuses are not saved or loaded.

Switched off, fused bows look and shoot like unfused ones; the fuses stay and are back when you switch it on.

| Value | What it sets | Range | Default |
| --- | --- | --- | --- |
| `bow_fuse.cost` | how many of the material a fuse takes | 1 to 41 | 5 |

The hint is the game's own: while the guide shows its aiming hint, the mod fills the guide's next slot as the game
fills its slots, so the button is drawn by the guide (a button icon mod's glyph too). Its text, "Fuse to Bow" in each
language, is a message the mod adds to each language's messages (built on yours, a text mod's included). Put it in,
or take it out again, with the game closed:

```sh
python3.14 tools/gen/bow_fuse_ui.py install   # or: remove
```

Without the message the slot shows no text. Switched off, the mod does not show the hint.

| Command | What it does |
| --- | --- |
| `bowfuse` | the state in the log at the next aim: the bow's material, what is on the arrow, each pouch bow and its fuse |
| `bowfuse clear` | every bow unfused |

The material's icon in the cell is the game's own, loaded as the cell loads the bow's. Fuses made before this kept a
picture of their own in the game's icon cache (`<profile>/cache/0/icon/Bow_NNN.png`); loading their save takes it away.

### Durability: `durability`

`durability` shows how many hits each weapon, bow and shield has left, in the inventory's own style: in its cell, a
small stamina wheel (the game's own ring and dark track, drawn by its own shader, in the UI's cream; orange when a
quarter or less is left, red at a tenth or three hits), and, in its details beside its attack, the hits left and its
most ("36/41") under the game's Durability Up icon (its arrow orange).

The gauge and the box are panes the inventory's layouts gain: a RomFS mod beside your others, made from the game's UI
archive as your mods have it (your own changes to it kept). Put it in (or take it out again) with the game closed:

```sh
python3.14 tools/gen/durability_ui.py install   # or: remove (the archive and size table as they were)
```

With the game running, `reload` installs it and also writes the layouts into the game's copy of the archive in memory:
System › To Title Screen, then Continue, shows them, without restarting the game.

The wheel's place and size in a cell are values in the panel (Values: `durability.x`, `durability.y`, `durability.size`):
they apply the next time the cells are drawn (switch tabs once).

In the world, when the equipped weapon, bow or shield loses durability (a fused weapon's extra hits too), a smaller wheel
fades in by Link as the stamina wheel does, drains from before the hit to after it, stays two seconds and fades out
(empty and red when the item broke). It sits where the stamina wheel shows, and below it while the stamina wheel is up.
Its values: `durability.hud_x` and `durability.hud_y` (its place beside the stamina wheel), `durability.hud_size` (the
stamina wheel's is 1), `durability.hud_hold` (seconds), and `durability.hud_preview` (1: shown now, to place it).

`install` keeps the two files it changes (`UI/LayoutArchive/Common...blarc.zs` and the resource size table) in
`<data>/zonai/romfs/originals` first; `remove` puts them back. Without the RomFS part the mod changes nothing.

### SDK: `sdk`

`sdk` is the library the other mods build on: the game's natives (pouch, game data, actors, messages, enums), its
script nodes, the per-save store and the events (saves, the pouch, the pause menu). `bow_fuse` and the scripts use
it; it also answers `tools/zn call`, `natives`, `node`, `nodes`, `enums` and `events`. See [natives](sdk/natives.md),
[events](sdk/events.md), [the store](sdk/store.md) and [game data](sdk/gamedata.md).

Switching `sdk` off stops the scripts (they are its users); the C mods' use of the SDK goes on, since they depend on
it (bow_fuse's save and its menu). To take the SDK out for a session, unload its library (the panel's Unload, or the
command `unload sdk`).

### Scripts: `scripts`

`scripts` runs every `.js` and `.ts` file directly in `<data>/zonai/scripts`, each on its own; files in subfolders
(such as `lib/`) are modules the scripts import. The folder is looked at every 60 frames: a script or module added,
changed or taken out has all scripts run again. An error shows as a red note `file:line: message`.

A new script that works as it is:

```sh
python3 tools/zn.py new script my_script
```

Switching `scripts` off stops every script (their handlers, patches and timers) until it is on again. A script can
have switches of its own (`game.switch`): rows under Scripts, with keys such as `cart_surf.on`, that go off with
Scripts. `examples/scripts/cart_surf.ts` and `bow_trigger.ts` are the `cart_surf` and `bow_trigger` mods as scripts:
to run one, switch the C mod off and copy the script in.

This writes `<data>/zonai/scripts/my_script.ts`; a running game runs it at once. A script's live values have keys
that start with its name (`my_script.seconds`). See [your first script](js/getting-started.md) and
[the API](js/api.md).

The scripts' library does not read its switch in this version either: to stop the scripts for a session, unload its
library (`unload scripts`), or move the files out of the folder.

## Switches and values in files

| File | What it holds |
| --- | --- |
| `<data>/zonai-mods.txt` | one line: the switches that are off, joined by `+` (`freecam_world+korok_minimap`), or `none` |
| `<data>/zonai/zonai-values.txt` | the live values you changed, one `key = number` line each |

The loader reads both at the start and writes them whenever you switch a mod or change a value; edit them only with
the game closed. A value outside its range is brought into it.

## Commands

Commands change things while the game runs. Send one with `tools/zn` (from the repository) or by adding a line to the
command file, `<data>/zonai/commands.txt`:

```sh
tools/zn freecam
echo "set korok_minimap 0" >> "$HOME/Library/Application Support/MacNativeGames/TOTK/zonai/commands.txt"
```

The loader runs each new whole line of the command file; lines already in it when the game started are skipped.
`tools/zn` also prints the command's log lines as its answer.

| Command | What it does |
| --- | --- |
| `set <switch> <0\|1>` | a mod off or on |
| `value <key> <number>` | a live value set |
| `state` | each library, its generation and mods (in or out, on or off, and why), the values |
| `start all` | back to the start versions (also after the crash guard skipped them) |
| `start <lib>`, `keep <lib>`, `latest <lib>`, `unload <lib>` | one library: as the panel's actions |
| `panel open`, `panel close` | the panel |
| `freecam` | the free camera on or off |
| `bowfuse`, `bowfuse clear` | the bow fuse's state in the log; every bow unfused |

The full list, with the developer tools, is [the developer socket](reference/socket.md).
