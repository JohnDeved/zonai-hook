# Troubleshooting

This page lists what can go wrong with Zonai Hook, what you see when it does, and what to do. It starts with where to
look; then each problem has its own section. How the pieces work is in [concepts](concepts.md); installing and
removing in [install](install.md); the mods in [using the mods](using.md).

`<data>` below is `~/Library/Application Support/MacNativeGames/TOTK`.

## Where to look

| Where | What it tells you |
| --- | --- |
| The notes over the game picture | each reload's outcome; red when something is out or refused |
| The panel (key 9): a mod's row | Out, in red; with the row chosen, the line at the bottom says why |
| The panel's History page | the last ten changes, the bad ones in red |
| The log, `<data>/zonai/zonai.log` | everything the loader and the mods say, with the time |
| `tools/zn state` | each library's generation, start version or dev build, each mod in or out, on or off, and why |
| `tools/zn patches` | every hooked place and replaced function with the mods on it, in order, and every patched word with its library |

```sh
tail -n 50 "$HOME/Library/Application Support/MacNativeGames/TOTK/zonai/zonai.log"
tools/zn log 50
tools/zn state
tools/zn patches
```

`tools/zn` runs from the repository and needs the game running. `tools/zn state` answers lines like these:

```text
state freecam:  generation 2 (start version)
state   freecam: in, on
state   freecam_map: in, on
state   freecam_world: in, off
state prompts:  generation 1 (start version)
state   ps_prompts: out, on: its install said no
state value freecam.speed = 12
```

## Zonai Hook does not start

No Zonai Hook item in the menu bar, key 9 does nothing, and no new lines in the log:

- The app does not load the loader. `zn.py install` sets `DYLD_INSERT_LIBRARIES` in the app's `Info.plist`; if the
  app was replaced or updated since, its `Info.plist` may no longer have it. Check it, and install again (the game
  closed):

  ```sh
  plutil -extract LSEnvironment xml1 -o - "/Applications/Tears of the Kingdom.app/Contents/Info.plist"
  python3 tools/zn.py install
  ```

- `ZONAI=0` is set in the game's environment: the loader does nothing at that start.

The loader starts but loads nothing:

| Log line | What to do |
| --- | --- |
| `no 1.4.3 main, or no room near it: no mods` | the game is not the 1.4.3 build Zonai Hook knows; it does nothing with another one |
| `names: no .../zonai/names.txt (zn.py install writes it)` | install again; without names every mod that patches by name is out |
| `the runner's place main+0x2dab78 is not 1.4.3's: no game-thread work, no frame handlers` | as the first line: the game's main is not the one Zonai Hook knows |
| `the last start ended within 20 s of loading its mods: this start runs without them` | the crash guard, [below](#the-mods-were-skipped-after-a-crash) |

## A library is refused

The note says `<lib> refused (<why>)`, the log `<lib>: refused (<why>)`, and the library's running generation (if it
has one) stays.

| Why | What to do |
| --- | --- |
| `built for the loader before Zonai Hook (ABI 2): build it again` | the library was built for totk-homebrew's loader: build it again from today's source (`make`) |
| `built for another loader ABI` | built against another `include/zonai/zonai.h`: build it against the one that matches the installed loader, or install the loader that matches (`zn.py install`, then restart) |
| `built for an older loader (no zn_abi)` | not a Zonai Hook library, or one built without `src/lib/module.c` |
| `no zn_module` | the same: build it with the Makefile |
| `not a library name ([a-z0-9_] then .dylib or -<n>.dylib)` | rename the file: lower case letters, digits and `_`, then `.dylib` or `-<n>.dylib` |
| `no such file` | the path is wrong; `reload` and `load` take absolute paths |
| `no copy` | the file could not be copied to `<data>/zonai/gen` |
| `not a 64-bit image` | the file is not a built library |
| `too many libraries` | 16 libraries at most: unload one first |
| a `dlopen` error | the library does not load: a missing symbol or framework, or a bad signature (the Makefile signs each library) |

An unchanged build is not refused: the note says `<lib> unchanged` and nothing happens. `make reload FORCE=1` (or
`reload!`) loads it anyway.

## A reload is refused: a mod would be out

The note says `<lib> refused (<mods> would be out · gen N stays)`, the log
`<lib>: generation N refused: <mods> would be out; generation M stays`. A mod that is in now failed to install in the
new build, so the whole new generation was taken back and the old one keeps running. Nothing in the game changed.

The reason is the last thing the mod's install said: look at the log lines just before the refusal. Fix the mod and
reload. To run the new build without that mod anyway, unload the library first, then load the build: an unloaded
library has no mod in that could drop out.

```sh
tools/zn unload cart_surf
tools/zn load /path/to/build/mods/cart_surf.dylib
```

## A mod is out

The panel shows Out in red; `tools/zn state` says `out` with the reason. The reason is the last log line of the mod's
install:

| Reason | What it means | What to do |
| --- | --- | --- |
| `<lib>: no place <name> (data/names.txt; or the game's word there is not 1.4.3's)` | a place the mod needs is unknown, or its word changed | the line before says which: `sym <name>: not in the mapping` (add the name to `data/names.txt`, then `zn.py install`) or `... is not this game's (its word changed)` ([below](#a-places-word-changed)) |
| `<key> is <lib>'s` | two libraries register the same switch | rename the key in one of them |
| `its install said no` | the install returned 0 without saying why | see the mod: `ps_prompts` needs a button icon mod, `freecam` needs upstream's head-look camera, `freecam_map` and `freecam_world` need `freecam` in ([using the mods](using.md)) |
| `<lib>: <place>: not installed` | a hook or replacement could not be made there | the line before says why: the instruction there cannot move, no stub space, another library's patch, or a hook and a replacement on one function ([patching](c/patching.md)) |
| `no veneer space left for <key> (<n> bytes; it comes back within seconds, or at a restart)` | the space for the code mods write is used up for now | reload again in a few seconds, or restart the game |
| `main+0x...: <lib>'s site` | another library patches that word | only one library may patch a word; hook the place instead |
| `main+0x...: a hooked site (hook, prefix, postfix or replace it instead)` | the word to patch is a hooked place | hook, prefix, postfix or replace it instead |

## A place's word changed

At the start the log says `names: <name> (main+0x...) is not this game's: its word changed`, and the mods that use the
place are out. `<data>/zonai/names.txt` holds the word the game's main had at each place when `zn.py install` last ran;
the game's main is now different there, usually because upstream's runtime was updated without `zn.py update`. The
loader leaves the mod out rather than patch code that may have moved.

Installing again records the new words and lets the mods back in, so first make sure the places still mean the same
code:

- `python3 tools/zn.py check --app <a test copy> --save <a test save> --out <dir>` plays the mods through and says which checks fail;
- the install checks `include/zonai/game_enums.h` and `game.h` against the game and says "include/zonai/game_enums.h
  or game.h is not this game's (above): the mods may read the wrong places" when they do not match;
- `tools/zn dis --static <name>` shows the code at a place, to compare with what `data/names.txt` says it is.

When a place moved, find it again ([the reverse-engineering workflow](re/workflow.md)) and correct `data/names.txt`.
`zn.py update` does the update, the install and the check in one go, and puts everything back when the check fails
([install](install.md#updating-the-port)).

## The mods were skipped after a crash

A red note at the start: "Zonai: the last start ended right after loading the mods, so this one runs without them
(Zonai Hook › Back to start versions loads them)". The game ended within 20 seconds of loading the mods, other than
by closing normally, so the crash guard started this one without them, once.

- To load them now: the panel's Back to the start versions, or `tools/zn start all`.
- The next start loads them again by itself.
- If the game crashes right after loading them again, find the library: unload them one at a time, or move a start
  version out of `<data>/zonai/mods` (the game closed) and start again. The log's last lines before the crash say what
  was loading.

## The panel does not open

| Cause | What to do |
| --- | --- |
| Key 9 is used in your keyboard layout (`keyboard.txt`) | hold the touchpad for a second, or use the menu bar: Zonai Hook › Open the panel (9) |
| The touchpad is upstream's settings button, or drives a game button in `controls.txt` | key 9 or the menu bar |
| Upstream's settings panel is open (the game does not have the input) | close it first |
| The Command key is held | keys with Command go to the game, not to the panel |
| The log says `panel: no game window` | the game window is not up yet |

From a terminal: `tools/zn panel open`.

## The free camera does not turn on

- Key 0 is used in your keyboard layout, or the touchpad drives a game button or is the settings button: use the
  other one, or `tools/zn freecam`.
- `freecam` is switched off: switch it on in the panel (a switched-off free camera does not take off).
- `freecam` is out: the panel's line says why; `its install said no` means upstream's runtime does not give it the
  head-look camera it flies.
- The note `Free camera: not now, ...` (and `freecam: no take-off: ...` in the log): a menu has the game. It says
  which: `no gameplay camera update` (the pause menu, the map, a load), `the pause menu is up`, or `the input is not
  the game's` (upstream's settings panel). Close it and try again; the menu keeps the controller meanwhile.

## Bow fuse problems

| What you see | Why | What to do |
| --- | --- | --- |
| ZL does nothing | the bow in hand is not the pouch's equipped bow, no material was on the arrow in the last fifth of a second, or `bow_fuse` is off or out | equip the bow, pick the material, press ZL while it is on the arrow |
| Red note "Bow fuse needs N of this material (you have M)" | fewer than `bow_fuse.cost` in the pouch | gather more, or lower `bow_fuse.cost` in the panel's Values |
| Red note "Bow fuse: none of its material left to show (one is needed, none is used)" | the game puts a material on the arrow only when the pouch has one | keep at least one of the bow's material |
| Fused bows have blank icons | the install could not decode the game's icons (it needs `python3.14`): "the icons were not made" | install again with Python 3.14 |
| A fuse is gone | the bow broke or left the pouch (the log: `bow_fuse: <bow> (fused with <material>) gone from the pouch`), or the slot was saved or loaded while `sdk.dylib` was not loaded (fuses are saved and loaded through it) | `tools/zn bowfuse`, then aim: the log lists each pouch bow and its fuse |

## Script errors

A script's error is a red note and a log line `scripts: <file>:<line>: <message>`; the other scripts go on. Fix the
file and save it: the folder is looked at every 60 frames and the scripts run again.

| Message | What it means |
| --- | --- |
| `<file>:<line>: <message>` | a syntax error (TypeScript too, as Sucrase reports it) or an exception thrown while the script ran |
| `<file>: left out, another script is named <name> too` | two scripts with one name (`a.js` and `a.ts`): only the first in name order runs |
| `import <path>: no such file (./ or ../ in the scripts' folder)` | imports take relative paths inside the scripts' folder |
| `game.<area>.<name>: on the game's thread only (in a handler)` | a native that runs game code, called at the top level or in a patch ([threads](threads.md#scripts)) |
| `game.node: on the game's thread only (in a handler)` | the same for a node |
| `game.on: at a script's top level, with a function` | `game.on` only at the top level |
| `game.value: at a script's top level` | the same for `game.value` |
| `game.patch: <name> is not a place it can patch` | the name is not in `<data>/zonai/names.txt`, its word changed, or no hook can be made there |
| `game.patch: at a script's top level, a function, 32 patches at most` | too many patches, or one made outside the top level |
| `A script's patch is called too often: left out` | the patch ran over 2,000 times a second and is off until the scripts run again |
| `<file>: no TypeScript (Sucrase did not load)` | the scripts' library was built without its TypeScript compiler |

TypeScript's type errors do not show in the game: types are taken out, not checked. Your editor checks them with the
`game.d.ts` and `tsconfig.json` that `zn.py install` writes beside the scripts ([TypeScript](js/typescript.md)).

A script's note "no map data" (the dragon routes, the missing armor): close the game and run
`python3 tools/zn.py install`, which makes it ([the map data](install.md#the-map-data)).

## Messages from the tools

| Message | What to do |
| --- | --- |
| `[zn] a game is running: close it first` | `zn.py install`, `check`, `session` and `update` need the game closed |
| `zn: no game with the loader is running (<socket>)` | start the game with Zonai Hook installed; for a session, `export ZONAI_SOCK=<out>/settings/zonai/dev.sock` |
| `error: no 1.4.3 main yet` | the game is still starting; try again |
| `the game's main thread did not run it within 3 s (no frames: loading?)` | a `call` or `node` waits for a frame; try again once the game shows one |
| `error: the command queue is full` | too many commands at once; try again |
| `[zn] the node schema was not made (the SDK's node natives fail)` | install with `python3.14` available |
| `[zn] the game data names were not made (gamedata.txt)` | the same |
| `[zn] the enums were not made (enums.txt: no enum names in scripts and the socket)` | the same |
| `[zn] no new map data (dragon routes, places, chests): ...` | the line says why: [the map data](install.md#the-map-data) |

## Getting the old totk-homebrew folder back

The install packed the old folder and settings into `<data>/backups/homebrew-<time>.tar.gz` before moving them. Where
`<data>/zonai` already had a file of the same name, its own was kept and the old one is only in that backup. To get
files out of it, unpack it somewhere else and copy back what you need (the game closed):

```sh
mkdir ~/homebrew-restore
tar -xzf "$HOME/Library/Application Support/MacNativeGames/TOTK/backups/homebrew-<time>.tar.gz" -C ~/homebrew-restore
ls ~/homebrew-restore/homebrew
```

It holds `homebrew/` (the old folder as it was: store, scripts, icons, the old loader) and `homebrew-mods.txt` where
it existed.

## Taking Zonai Hook out

To play without it, close the game and remove it from the app; your files stay for later:

```sh
python3 tools/zn.py install --remove
```

To keep it installed but stop one library for this session, unload it in the panel or with `tools/zn unload <lib>`.
To stop a mod for good, switch it off; `sdk` and `scripts` do not read their switches yet, so for those move the
library out of `<data>/zonai/mods` with the game closed (the next `zn.py install` puts it back). Details:
[install](install.md#removing-zonai-hook).
