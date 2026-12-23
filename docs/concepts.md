# Concepts

This page explains how Zonai Hook works: the loader, the libraries and their mods, switches and values, how a
library is reloaded while the game runs, how mods name and patch the game's code, the services between libraries,
the SDK, the scripts, kept memory, the crash guard and the ABI, and where its files are. To write a mod, start with
[your first C mod](c/getting-started.md) or [your first script](js/getting-started.md); which code runs on which
thread is in [threads](threads.md); the whole API is [the host API](c/host-api.md).

## The loader

The loader, `libzonai.dylib` (`src/loader`), is injected when the game starts: `zn.py install` puts it in the app's
`Info.plist` as `DYLD_INSERT_LIBRARIES`. It is never reloaded. It does nothing in a process that is not the game, or
when `ZONAI=0` is set.

At the start, on a thread of its own, it:

1. waits for the game's main to be mapped and finds it by 1.4.3's own words at three places (without them: "no
   1.4.3 main, or no room near it: no mods");
2. sets up the veneer space (room for the code it writes, within a branch of all of main) and a writable view of
   main;
3. reads the switches, the live values and the place names;
4. puts in its dispatchers (the game's controller reads, upstream's prompt drawing, the DualSense trigger calls) and
   its runner (a hook between each frame's draw and calc, for `on_frame` and queued work);
5. loads the start versions of the libraries, under the [crash guard](#the-crash-guard);
6. starts the command thread (the command file, the panel's actions) and the developer socket (`tools/zn`).

The loader owns what must outlive any library: the patch table (each patched place's original bytes and the library
that owns it), the veneer space, the switches, the live values, kept memory and the dispatchers. Mods reach
upstream's runtime only through its exported names (`h->upstream(name)`). The panel, the notes and the menu bar item
are the loader's too (`src/loader/ui`); see [using the mods](using.md).

## Libraries and mods

A **library** is one `.dylib` the loader loads, reloads and unloads on its own:

| Source | Library |
| --- | --- |
| `mods/<lib>.c` (with `src/lib` linked in) | `build/mods/<lib>.dylib` |
| `src/sdk/` | `build/mods/sdk.dylib` |
| `src/scripts/` | `build/mods/scripts.dylib` |

A library's name comes from its file name, up to the first `.` or `-`, in `[a-z0-9_]` (`freecam-1765.dylib` is
`freecam`). The loader takes 16 libraries at most.

A **mod** is one registration in a library, so one library can hold several (`freecam.c` has `freecam`,
`freecam_map` and `freecam_world`):

```c
ZN_MOD(freecam_map, 11, "freecam_map", "Minimap follows the camera", "Free camera", "freecam") {
    return installed && ZN_SITES(MAP); /* 1: the mod is in */
}
```

| Argument | What it is |
| --- | --- |
| `name` | the registration's C name |
| `order` | where the mod's sites and handlers go among everyone's (lower first); also the order a library's mods install in |
| `key` | its switch; one library's only (a second library with the same key has that mod out: "`<key>` is `<lib>`'s") |
| `title` | its row in the panel |
| `section` | the panel heading; a library's heading is its first mod's section, without a part in parentheses |
| `parent` | the key of another mod of the same library whose switch this one sits under, or `NULL` |

The body is the mod's **install**: it uses the host's building blocks (`h`, a `ZNHost`) and returns 1 when the mod is
in. It runs on the loader's own thread with the loader's lock held ([threads](threads.md)).

## Switches and live values

A **switch** is a mod's on and off. `h->sw(key)` gives a word that is 1 while the switch and its parent are on; its
address never changes, so a hook (or a veneer) can read it at any time. A mod is installed whether its switch is on
or not, and checks the word itself. The switches that are off are kept in `<data>/zonai-mods.txt`.

A **live value** is a number a mod reads and the player sets: `h->value(key, title, lo, hi, fallback)` gives a
`const double *` that starts at the saved value (or `fallback`), stays within `lo` and `hi`, and shows on the panel's
Values page. The values set are kept in `<data>/zonai/zonai-values.txt`.

## Generations

Each time a library is loaded it gets a new **generation**, numbered per library. A load goes like this:

1. **Copy.** The file is copied to `<data>/zonai/gen/<lib>-<n>.dylib` and opened from there, so the build can be
   overwritten meanwhile. A build whose build ID (`LC_UUID`) is the running one's, with all its mods in, is skipped as
   unchanged (`reload!` loads it anyway). Libraries are built without debug information, so the same source gives the
   same build.
2. **Open.** Its [ABI](#the-abi) is checked; a library that does not fit is refused.
3. **Staging.** Each mod's install runs in turn. What it asks for (patches, hooks, replacements, veneers, handlers,
   surfaces) goes into the staging generation, not into the game. A mod whose install returns 0, or asks for
   something it cannot have, is **out**: everything it staged is taken back, and the last log line of its install is
   the reason the panel shows.
4. **Judging.** When a mod that is in now would be out in the new generation, the whole generation is **refused**:
   all of it is taken back and the running generation stays. A mod that is new, or was out already, may be out
   without a refusal.
5. **Commit.** The places the library no longer patches get the game's own bytes back, the new veneers and patches
   are written, the generation is swapped in, every chain is rebuilt, the handlers and surfaces are published, work
   queued by generations no longer in is dropped, and their hold on the controller ends.

Several libraries loaded together (`make reload`, the start versions) are a **batch**: staged together, committed at
once, with one note.

A hook or replacement is made once per place; a reload swaps only the function it calls. A veneer whose bytes did not
change stays where it is; space no longer used comes back after a grace period. An old generation's code is never
unmapped while the game runs, so a thread still inside it when the new one comes in finishes safely.

**Unloading** a library calls its optional `ZN_STOP` until that returns 1 (up to a second), so it can land (the free
camera flies back to Link), then commits an empty generation: all its mods out, all its places the game's own. An
unload lasts for this session; the next start loads the start version again.

## Start versions and builds from elsewhere

A library's **start version** is `<data>/zonai/mods/<lib>.dylib`: the loader loads every start version at each start,
in one batch. `zn.py install` writes them from `build/mods`.

A **build from elsewhere** is any other file given to the loader, such as `build/mods/<lib>.dylib` from
`make reload`. It runs for this session only; the panel calls it a dev build.

```sh
make reload           # build, then the changed libraries into the running game as one batch
make reload FORCE=1   # all of them, unchanged ones too
```

After that it makes the SDK's [map data](install.md#the-map-data) when it is missing or out of date, and loads the SDK
and the scripts again so that they have it.

| Command | In the panel | What it does |
| --- | --- | --- |
| `reload <path>...` | | builds swapped in as one batch; an unchanged one skipped |
| `reload! <path>...` | | the same, unchanged ones too |
| `load <path>...` | | libraries added |
| `keep <lib>` or `keep all` | Keep as start version | the running build becomes the start version; the one before goes to `<data>/zonai/mods/.previous/` |
| `start <lib>` or `start all` | Back to start version | the start version loaded again |
| `latest <lib>` | Use the latest build | the last build from elsewhere loaded again |
| `again <lib>` | | the running build installed again: its mods' installs run anew (the scripts use this) |
| `unload <lib>` | Unload (this session) | the library out until the next start |

Paths must be absolute; several are split before each ` /`, so a path may contain spaces. All commands:
[the developer socket](reference/socket.md).

## Places

Mods name the game's code instead of using addresses. `data/names.txt` maps names to offsets in main:

```text
main+0x628828 lookat_camera_update_site  # x19 the controller, x20 the camera: freecam's hook
```

`zn.py install` writes it to `<data>/zonai/names.txt` with the word this app's main has at each place in its code.
The loader reads that file at the start (and again on the command `names`) and checks each word against main's own
(the game's bytes, even where a mod has patched them). `h->sym(name)` then answers the place's offset, or 0 with a
log line when the name is unknown ("sym X: not in the mapping") or its word changed ("sym X: main+0x... is not this
game's (its word changed)"). `ZN_PLACES` and `ZN_SITES` log "no place X (data/names.txt; or the game's word there is
not 1.4.3's)" and the mod stays out, instead of patching the wrong code. Places in main's data have no word to check.

`h->find("08 80 40 f9 ?? ?? ?? b4")` is the other way in: the only match of a byte pattern in main's code.

A new name goes into `data/names.txt` with `tools/zn name main+0x... <name> [what]` and reaches the game with the next
`zn.py install`; `tools/zn names` makes a running loader read `<data>/zonai/names.txt` again. Every name:
[places](reference/places.md); finding new ones: [the reverse-engineering workflow](re/workflow.md).

## Sites

A site is a place a mod changes. There are six kinds:

| Kind | Host call, table entry | What runs |
| --- | --- | --- |
| hook | `h->hook`, `ZN_HOOK` | `fn(ZNContext *)` before the instruction at the place, with every register (`x0` to `x30`, `sp`, `nzcv`, `q0` to `q31`); `c->skip = ZN_SKIP` leaves the instruction out |
| after | `h->after`, `ZN_AFTER` | after the instruction (after a `bl`: once the call returns) |
| prefix | `h->prefix`, `ZN_PREFIX` | at a function's start: change its arguments, or return at once (`c->skip = ZN_RETURN`, `x0` / `q0` the result) |
| postfix | `h->postfix`, `ZN_POSTFIX` | when the function returns: `x0` / `q0` its result (changeable), `c->args` its arguments |
| replace | `h->replace`, `ZN_REPLACE` | the function replaced; the call returns the original to call on (the next mod's replacement) |
| patch | `h->patch`, `ZN_PATCH` | 4 or 8 bytes of main, written at the commit |

Hooks, afters, prefixes, postfixes and replacements **chain**: any number of mods from any libraries on one place,
run in their mods' order (then by library), each taken out on its own when its mod goes out. The loader's own hook
(the runner) comes first in its chain. A patch does not chain: a word belongs to one library ("main+0x...: `<lib>`'s
site"), and a hooked place cannot be patched (hook it instead). For the rare place a hook is too slow, `h->space`,
`h->put` and `h->jump` write veneers of a mod's own.

`tools/zn patches` lists every hooked place and replaced function with its chain, and every patched word with its
library. How to write them: [patching the game](c/patching.md).

## Services

Libraries work with each other and with the game through the loader ([services](c/services.md)):

- **The game's main thread.** `h->on_frame(fn)` runs once a frame on the game's main thread, between the frame's draw
  and calc, where the game runs nothing of its own. `h->on_game_thread(fn, arg)` queues work for that place from any
  thread (256 entries, 2 ms a frame at most).
- **Surfaces.** `h->provide(name, version, table, size)` offers a table of a library's functions (64 at most) to the
  others; one library provides a name and version, a library at most 8, and there are 32 surfaces in all.
  `h->use(name, version)` gives the table's address, valid for good: before its provider is in and after it is out,
  every entry returns 0; at the provider's reload its entries are swapped in place. The SDK is the surface `sdk`.
- **Events.** `h->emit(name, data, n)` calls every `h->on_event(name, fn)` handler, on the emitting thread. The SDK's
  events: [events](sdk/events.md).
- **Requests.** `h->on_request(word, fn)` answers `tools/zn <word> ...` on the socket's thread.
- **Commands.** `h->on_command(fn)` gets each command the loader does not take itself (`freecam`, `bowfuse`).
- **Input.** `on_pad` (each controller read), `on_key` (a Mac key), `on_tick` (120 Hz with the controllers),
  `on_prompt`, `on_slope` and `on_trigger_off` (upstream's prompts and DualSense triggers); `take_pad` and `pad_read`
  take the controller from the game, `hold_back` keeps buttons from it, `input_free` says whether key 0 or the
  touchpad is free in the player's layouts.

## The SDK

The SDK, `sdk.dylib` (`src/sdk`), is a library like the others that provides the surface `sdk` (and `nodes`,
`gdfields`):

- **Natives**, one line each in `include/zonai/natives.def`: the pouch, game data, the player, actors, messages,
  enums, nodes, the store. C calls them through `const SDK *sdk = sdk_use(h)`, scripts as `game.<area>.<name>(...)`,
  the socket as `tools/zn call <area.name> ...`. Most run game code and belong on the game's main thread; those
  marked "any thread" may be called anywhere. [Natives](sdk/natives.md).
- **Script nodes**: the game's own building blocks, built and run by themselves: a Query or OneShot node once, an
  Execute node over frames, their values set and read in their own types (`sdk_nodes`, in scripts
  `game.query.<Name>` and the rest). The classes come from `<data>/zonai/nodes.txt`. [Nodes](sdk/nodes.md), every
  one in [the reference](reference/nodes/README.md).
- **Game data by path**, such as `Pouch.Bow.Content[2].Life` (in scripts also as properties, `game.data`), and fields
  a library answers instead of the game (`gdfields`, `gd.fake`). [Game data](sdk/gamedata.md).
- **Enums**: the game's own enum names and values (`<data>/zonai/enums.txt`).
- **The per-save store**: values a mod keeps with a save slot, in `<data>/zonai/store/slot_NN.txt`, written when the
  game writes the slot and read back when it loads. [The store](sdk/store.md).
- **Events**: the save written and read, the store loaded, a game loaded, the pouch and its items changing, a tag
  moving, the pause menu. [Events](sdk/events.md).

What all of it reaches in the game, with recipes checked live: [what a mod can do](game.md).

## Scripts

The scripts' library, `scripts.dylib` (`src/scripts`), runs JavaScript and TypeScript on JavaScriptCore. Each `.js` or
`.ts` file directly in `<data>/zonai/scripts` runs in a context of its own; files in subfolders are modules it can
import. TypeScript and `import` / `export` are turned into JavaScript by Sucrase (built in); types are taken out, not
checked (the editor checks them with `game.d.ts`).

A script's top level runs while the library installs, so what it registers there (`game.on` handlers,
`game.patch` hooks, `game.value`) is staged like a C mod's; after the top level those calls fail. Game calls run on
the game's main thread, in handlers and `game.later`. When a file in the folder changes, the library is installed
again (`again scripts`). An error is a red note `file:line: message`. See [your first script](js/getting-started.md)
and [the API](js/api.md).

## Kept memory

`h->keep(key, size)` returns zeroed memory that outlives the library's generations: a later generation asking for the
same key and size gets the same memory. `h->keep_fresh(key, size, &fresh)` also says whether it was just made. The
free camera keeps flying across a reload this way, the bow fuse keeps its fuses and the SDK its store.

Kept memory lasts until the game closes (the per-save store is what outlives that). A different size is a different
block, but the same size with another layout is read as the old one: change the key with the layout (the free
camera's is `freecam.2`). There are 64 kept blocks at most.

## The crash guard

Before it loads the start versions, the loader writes `<data>/zonai/starting`. It deletes the file 20 seconds later,
or earlier when the game closes normally. When the game ends any other way within those 20 seconds (a crash, a
kill), the file stays, and the next start loads no mods, once:

- the log says "the last start ended within 20 s of loading its mods: this start runs without them";
- a red note says "Zonai: the last start ended right after loading the mods, so this one runs without them (Zonai
  Hook › Back to start versions loads them)";
- the panel's History says "started without mods".

The loader, the panel, the commands and the socket still run: the panel's Back to the start versions, or the command
`start all`, loads the mods. The start after that loads them as usual.

## The ABI

`include/zonai/zonai.h` is the whole interface between the loader and a library. `ZN_ABI` is 3. Every library exports
`zn_abi` and `zn_module` (its `ZN_MOD` registrations; both from `src/lib/module.c`), and may export `zn_stop`
(`ZN_STOP`). The loader refuses a library:

| Refusal | Why |
| --- | --- |
| built for another loader ABI | its `zn_abi` is not 3 |
| built for the loader before Zonai Hook (ABI 2): build it again | it was built for totk-homebrew's loader (its `hb_` names) |
| built for an older loader (no zn_abi) | it has neither |

`ZNHost` is only ever added to at its end; its members never move. `h->size` is the running loader's size of it, and
`ZN_HAS(h, member)` tells a library built against a newer header whether the running loader has a member before it
calls it. The loader itself is never reloaded: a new loader takes `zn.py install` and a restart.

## Files and folders

`<data>` is the folder of upstream's `controls.txt`, normally `~/Library/Application Support/MacNativeGames/TOTK`.

| Path | What it is |
| --- | --- |
| `<data>/zonai-mods.txt` | the switches that are off |
| `<data>/zonai/libzonai.dylib` | the loader, as the app's `Info.plist` names it |
| `<data>/zonai/mods/<lib>.dylib` | the start versions |
| `<data>/zonai/mods/.previous/<lib>.dylib` | the start version before the last keep |
| `<data>/zonai/gen/<lib>-<n>.dylib` | each generation's copy (emptied at each start) |
| `<data>/zonai/zonai.log` | the log (also on the game's standard error, as `[zonai] ...`) |
| `<data>/zonai/zonai-values.txt` | the live values set |
| `<data>/zonai/commands.txt` | the command file |
| `<data>/zonai/dev.sock` | the developer socket (`tools/zn`) |
| `<data>/zonai/names.txt` | the place names with this game's words |
| `<data>/zonai/nodes.txt`, `enums.txt`, `gamedata.txt` | the game's script nodes, enums and game data names, for the SDK |
| `<data>/zonai/scripts/` | the scripts, with `game.d.ts` and `tsconfig.json` |
| `<data>/zonai/store/slot_NN.txt` | the per-save store |
| `<data>/zonai/icons/` | the game's bow and material icons, for the SDK's captured icons (`icon.compose`) |
| `<data>/zonai/starting` | the crash guard's mark |
| `<data>/backups/homebrew-<time>.tar.gz` | the totk-homebrew folder as it was before the install moved it |

## Environment variables

Zonai Hook's own:

| Variable | What it does | Without it |
| --- | --- | --- |
| `ZONAI` | `0`: the loader does nothing at this start | the loader runs |
| `ZONAI_MODS` | the folder of the start versions (where `keep` writes) | `<data>/zonai/mods` |
| `ZONAI_LOG` | the log file | `<data>/zonai/zonai.log` |
| `ZONAI_INPUT` | the command file | `<data>/zonai/commands.txt` |
| `ZONAI_SOCK` | the developer socket; `tools/zn` reads it too | `<data>/zonai/dev.sock` |
| `ZONAI_STUBS` | the bytes kept for hook and replacement stubs when the veneer space near main is small (research sessions set 4096 to leave room for traces) | half of it |

The port's own, which the loader reads:

| Variable | What the loader takes from it |
| --- | --- |
| `TOTK_CONTROLS` | the path of `controls.txt`: its folder is `<data>`, and the player's layouts (`controls.txt`, `keyboard.txt`) are read there |
| `TOTK_PROFILE_DIR` | the game's profile folder (`ZN_DIR_PROFILE`; otherwise `~/Library/Application Support/MacNativeGames/TOTK/profile`) |
| `TOTK_ROMFS_MODS` | the RomFS mods folder (`ZN_DIR_ROMFS_MODS`), where `ps_prompts` looks for the button icon mod |
| `TOTK_IGNORE_USER_INPUT` | not 0: no keys and no 120 Hz tick (scripted sessions drive the panel through the command file) |
