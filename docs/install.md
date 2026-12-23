# Installing Zonai Hook

This page covers what you need, how to build and install Zonai Hook, what the install changes, how to update the
port underneath it, how to take Zonai Hook out again, and the test copy the checks run on. Once it is in, read
[using the mods](using.md); when something goes wrong, [troubleshooting](troubleshooting.md). The index of all pages
is [docs/README.md](README.md).

## What you need

| What | Why |
| --- | --- |
| A Mac with Apple silicon | everything is built for `arm64` only |
| macOS 14 or later | the build's minimum (`-mmacosx-version-min=14.0`) |
| MacNativeGames' port of Tears of the Kingdom, game version 1.4.3, at `/Applications/Tears of the Kingdom.app` | the loader looks for 1.4.3's own code in the game's main and does nothing without it; another place works with `--app` |
| The Xcode Command Line Tools | `make` builds with `xcrun clang` and signs with `codesign` |
| Python 3.9 or later as `python3` | `tools/zn.py` (install, check, update) |
| Python 3.14 as `python3.14` (`brew install python@3.14`) | the tools the install runs to read the game (`tools/gen/nodes.py`, `enums.py`) run as `python3.14`; `tools/re/romfs.py`, which `enums.py`, `make game-data` and `tools/zn romfs` use, reads the game's files with `compression.zstd` |

The Command Line Tools install with:

```sh
xcode-select --install
```

Optional:

| What | For |
| --- | --- |
| VS Code | writing scripts: the install writes `game.d.ts` and `tsconfig.json` beside them, so the editor completes and checks them ([TypeScript](js/typescript.md)) |
| Ghidra 12 (`analyzeHeadless` and `ghidra` on the `PATH`) | `tools/zn decomp` ([Ghidra](re/ghidra.md)) |
| `make dev-tools` and `brew install llvm shellcheck shfmt` | `make format` and `make lint` when you change Zonai Hook itself ([contributing](contributing.md)) |
| A checkout of upstream at `~/Developer/MacNativeGames` with its work folder `~/Developer/TOTK_build` | `zn.py update` ([below](#updating-the-port)) |

## Install

Get the source and build it:

```sh
git clone https://github.com/JohnDeved/zonai-hook.git
cd zonai-hook
make
```

`make` builds the loader (`build/libzonai.dylib`), one library per mod file (`build/mods/<lib>.dylib`, plus
`sdk.dylib` and `scripts.dylib`) and `build/zn-re`.

Close the game, then install:

```sh
python3 tools/zn.py install
```

`tools/zn.py` refuses to install while a game is running ("a game is running: close it first"). Start the game as
usual. At the start a note appears over the game picture only when something is out or refused; to see that
everything is in, open the panel with key 9 ([using the mods](using.md#the-zonai-hook-panel)), or look in the log
(`<data>/zonai/zonai.log`) for a line like `mods: 11 of 11 in, 11 switched on, 8 libraries (started)` (`ps_prompts`
is out without a button icon mod).

`<data>` is the port's data folder, `~/Library/Application Support/MacNativeGames/TOTK` (the folder of upstream's
`controls.txt`). Zonai Hook keeps its own files in `<data>/zonai`.

## What the install does

`zn.py install` (`tools/zonai/install.py`), in this order:

1. Runs `make`, and stops if the build fails ("the library does not build").
2. Moves an old totk-homebrew install to Zonai Hook's names, once ([below](#moving-from-totk-homebrew)).
3. Copies the loader to `<data>/zonai/libzonai.dylib` and every library in `build/mods` to `<data>/zonai/mods/`:
   these are the start versions, loaded at each start. Each file is written beside the old one and renamed over it.
4. Decodes the game's own icons of bows and materials into `<data>/zonai/icons` (only the missing ones), for the
   SDK's captured icons (`icon.compose`: the bow fuse's pouch icons). An older `<data>/zonai/bow_fuse/icons` is moved
   there first.
5. Writes `<data>/zonai/names.txt`: the place names of `data/names.txt`, each with the word this app's main has
   there, which the loader checks ([places](concepts.md#places)). Lines of the installed one that name other places (an
   optional library's `names.txt` added by hand) stay.
6. Writes `<data>/zonai/nodes.txt`: the game's script node classes, for the SDK's node natives.
7. Writes `<data>/zonai/gamedata.txt`: the game data names, the first time only (about half a minute).
8. Makes the map data (`rails.txt`, `places.txt`, `finds.txt`) where it is missing or out of date
   ([below](#the-map-data)).
9. Writes `<data>/zonai/enums.txt`: the game's enums by name; then checks that `include/zonai/game_enums.h` and
   `game.h` match this game, and says so when they do not.
10. Writes `game.d.ts` and `tsconfig.json` into `<data>/zonai/scripts` for the scripts' editor.
11. Sets `DYLD_INSERT_LIBRARIES` in the app's `Info.plist` (`LSEnvironment`) to `<data>/zonai/libzonai.dylib`. When
    that value changed, it signs the app again (ad hoc, with the app's bundle identifier as its designated
    requirement), verifies the signature and registers the app with LaunchServices again.

Steps 4 to 9 need `python3.14`. When one of them fails the install says so and goes on: without the icons fused bows
show blank icons; without `nodes.txt` the node natives fail; without `enums.txt` scripts and the socket have no enum
names; without the map data there are no dragon routes. Put right what it names and install again.

The install never changes the game's own files beyond `Info.plist` and the signature.

### The map data

The dragons' routes, the named places and what chests and stands hold (`game.rail`, `game.place`, `game.item`) come from
the map files of your own installed game. The quests' list (`quests.txt`) is read with them. There is nothing to export: `zn.py install`, `zn.py update` and `make reload`
look at `<data>/zonai/rails.txt`, `places.txt` and `finds.txt` each time, and make them again, in a minute or two, only
when one is missing or damaged, or when the game's files or their reader (`tools/gen/world.py`) are others than they were
made from (`world.json` beside them says which). A `check` or `session` copies the installed ones.

New ones take the place of the old only once all are complete. When they cannot be made, the old ones stay, the rest of
the install goes on, and a line says why:

| `[zn] no new map data (dragon routes, places, chests): ...` | What to do |
| --- | --- |
| `it needs Python 3.14` | `brew install python@3.14`, or the installer from [python.org](https://www.python.org/downloads/macos/); then install again |
| `No such file or directory: ...romfs...` | the app is not the port's 1.4.3, or it is somewhere else: `--app` |
| anything else | the reader's own error; install again, and report it when it comes back |

### Moving from totk-homebrew

Zonai Hook was called totk-homebrew before. If `<data>/homebrew` exists, the install moves it once:

- everything in `<data>/homebrew` (the store, scripts, icons, ...) moves into `<data>/zonai`, where `<data>/zonai`
  does not already have a file of that name;
- `<data>/homebrew-mods.txt` becomes `<data>/zonai-mods.txt`, and the live values (`homebrew-values.txt`, in the
  folder) become `<data>/zonai/zonai-values.txt`;
- before any of that, the old folder and settings are packed into `<data>/backups/homebrew-<time>.tar.gz`;
- the old loader (`libtotk-homebrew*.dylib`) and `homebrew.log` are deleted from the moved files.

Libraries built for totk-homebrew's loader are refused by Zonai Hook; build them again
([troubleshooting](troubleshooting.md#a-library-is-refused)).

## Updating Zonai Hook

Get the new source and build it:

```sh
git pull
make
```

With the game running, `make reload` swaps the changed libraries in at once, for this session
([concepts](concepts.md#start-versions-and-builds-from-elsewhere)), and makes [the map data](#the-map-data) when the new
source needs it. To make them the start versions, and to get a new loader (the loader itself is never reloaded), close
the game and install again:

`make reload` asks the running game first. When its SDK has the optional campfire, it builds and loads the SDK with it;
when no game answers, or that SDK does not build, nothing is loaded.

`zn.py install --campfire` also puts in the optional [campfire](../optional/campfire/README.md): its SDK, its places' names
and its 20 files among the RomFS mods (`<data>/mods/v143`), made from your own game with Python 3.14. Other mods' changes
in the same files stay, and `<data>/zonai/romfs/originals` keeps each file as it was. When they cannot be made the
install ends before it changes anything. A later install or update keeps the campfire without the option.

```sh
python3 tools/zn.py install
```

## Updating the port

`zn.py update` brings upstream's latest runtime into the app, with a way back:

```sh
python3 tools/zn.py update --save <a test save's folder>
```

It (`tools/zonai/update.py`):

1. refuses while a game is running, or when upstream's checkout (`~/Developer/MacNativeGames`) has changes of its own;
2. fetches upstream; with no new commits it stops ("up to date with upstream"), unless `--force` is given;
3. backs up the app, `<data>`, the loader and the start versions into `~/Developer/TOTK-backups/update-<time>` (only
   the last three backups are kept);
4. runs upstream's `update_runtime.py` on the app (its output in
   `~/Developer/TOTK-sync-runs/update-<time>/update-app.log`);
5. installs Zonai Hook again (`zn.py install`) and runs [the check](#the-test-copy) on a clone of
   the updated app;
6. with `--bench`, runs the benchmark: the old app and the new one on a fixed camera route, in the order A B B A; it
   fails when the new one's average frame rate is below 92 % of the old one's, or its 1 % low below 80 %.

When the runtime update, the install, the check or the benchmark fails or is interrupted (Ctrl-C), the backup's app, loader and start versions are put back,
and the data the install writes for them (`names.txt`, `nodes.txt`, `enums.txt`, the map data, the icons, the typings, ...);
upstream's checkout goes back to where it was, and the updated app is kept in the run's folder as
`updated Tears of the Kingdom.app`. The rest of `<data>` is not put back by itself: its copy is in the backup (`TOTK-data`).

| Option | What it does |
| --- | --- |
| `--bench` | the benchmark too |
| `--force` | update and check even with no new upstream commits |
| `--no-install` | try the update and the check, then put the backup back |
| `--app <app>` | another app than `/Applications/Tears of the Kingdom.app` |
| `--backups <dir>` | another folder for the backups |

To see what it would do first, `zn.py rehearse` runs the same update on clones in one new folder:

```sh
python3 tools/zn.py rehearse --top /private/tmp/zr --app <a test copy> --zonai <a copy of <data>/zonai> \
  --save <a test save's folder> --upstream <upstream's checkout> --work <the app's work folder>
```

macOS itself holds it there (`sandbox-exec`): it can write in that folder alone, sets no preferences, registers no app,
signals no other program and cannot read the work folder and checkout it cloned. The app's copy has an ID of its own. No
game starts: the runtime's build and the played check are stood in for, and `--verdict fail`, `sign` or `interrupt` ends
them badly, after which every file has to be as before. `--play` does both for real, with the light game of a check.

## Removing Zonai Hook

Close the game, then:

```sh
python3 tools/zn.py install --remove
```

This takes `DYLD_INSERT_LIBRARIES` out of the app's `Info.plist` and signs the app again; the game starts without
Zonai Hook from then on. It leaves `<data>/zonai` and `<data>/zonai-mods.txt` where they are: your scripts, the
per-save store (which holds the bow fuses of each save) and the log stay. Install again to have it back as it was.
To delete Zonai Hook's files as well, delete `<data>/zonai` and `<data>/zonai-mods.txt` after the remove; that
loses the bow fuses and anything else the mods kept with your saves.

## The test copy

`zn.py check` plays a scripted session with the libraries and judges it from the log. It runs the game from the app
named by `--app`, a second copy of the app (a test copy), so the copy you play stays apart and another build
of the port can be checked before it replaces yours. `zn.py update` runs the same check on a clone of the updated app.

```sh
cp -Rc "/Applications/Tears of the Kingdom.app" ~/totk-test/Test.app   # a clone: takes no space
python3 tools/zn.py check --app ~/totk-test/Test.app --save ~/totk-test/save --out <dir>
```

Keep the test copy: at a new copy's first start macOS scans the app and builds its shaders anew (about ten minutes of
a busy Mac); later starts take a minute.

`--save` is a test save's folder, the one that holds `slot_00` and so on: a copy you made once, not the folder the
game you play saves to. It is copied for each check and never written. The check plays its newest slot that has what
the phases need (a start on the surface for `survival` and `recipes`, bows to tell apart for `sdk`, ...); with none it
ends before anything is made and says what each slot lacks (`tools/zonai/check/fixture.py`).

The game in a check never uses your installation (`tools/zonai/isolation.py`). A copy that is, holds or lies in your data
folder or the installed app, by whatever link or spelling, is refused, and so is one that shares a file with them. The
check makes its own folder in `--out` (its `<data>` is `<out>/settings`; a folder with other files in it is refused) with:

- a new, empty profile and a copy of the test save; the port's cloud sync is off;
- the RomFS mods of `--romfs-mods <copy>`, or none;
- the icons and map data of that app (kept in `build/check-data` for the next check);
- the libraries of `build/mods` (or `--build <dir>`) as its start versions, and its own copy of the loader;
- its own `names.txt`, `nodes.txt` and `enums.txt` for that app, and a copy of the app's shader cache;
- its own command file, input file, socket and log; it ignores your keyboard and controllers.

The check fails when the game's log shows a folder outside `--out`, or when a file of the installation is not as it was
before (`not isolated: ...`). Only the port's game slot is the real one: it lets one game run at a time on the Mac.

It loads the newest save, flies the free camera, fuses a bow (the save needs a bow and some materials), closes the
game, prints `ok` or `FAIL` for each check and the seconds each phase took, and writes `<out>/result.json`. It refuses
to start while a game is running.

The check's game is light: 640x360, the game's own frame controller, locked at 30 fps, no sound and no GPU keep-alive
(about half the CPU of 1080p uncapped, and much less of the GPU). Nothing a check looks at needs more. The silence is
the check's own game's (`TOTK_AUDIO_OFF`): the Mac's volume and your settings stay as they are. All of it is enforced
(`tools/zonai/light.py`): `check`, `session` and `update` refuse to start with a variable set that would undo it
(`TOTK_RENDER_RES=1280x720`, `TOTK_UNCAPPED_HZ`, `DM_PRESENT_HZ`, ...), and a check fails unless the game's log shows
the size, the lock, the pacing, no audio device opened and no GPU keep-alive, and its frames, counted for three
seconds, come at 30 a second at most (`fps` in `result.json`). The lines `not light: ...` say what was otherwise or missing; `result.json` has them too. For
work on graphics or speed, `--full` plays it at 1080p, uncapped, refuses no variable and leaves these checks out;
`bench` measures uncapped play.

Nothing in it waits for a fixed time: each step waits for what it caused, a line
in the log (or the loader having run the commands before it), an event the SDK or a mod emitted (the developer
socket's `await`: `game_loaded` to start, `menu_open`, `pouch_changed`, the pad's `pad_done`), or the game's own
frames (`frames`). Every phase takes about a minute and a half in all, the game's load included (it was over five);
`--only scripts,lowlevel` about a minute.

| Option | What it does |
| --- | --- |
| `--reload-test` | every phase: the reload tests too (refusals, keep / start / latest, unloads), the bow fuse reloaded and unloaded, the developer socket, the SDK, the scripts, the low-level script and the DualSense, the panel |
| `--only bow,scripts` | only these phases (and what they need), in their order: `freecam`, `bow`, `reload`, `bowreload`, `socket`, `sdk`, `scripts`, `patches`, `lowlevel`, `input`, `panel`, `scriptcam`, `recipes`; quicker while you work on one part |
| `--full` | for work on graphics or speed: the game at 1080p and uncapped, not held to the light game (`zn.py session` takes it too) |
| `--save <dir>` | the test save (required; `session` and `update` too) |
| `--romfs-mods <dir>` | a copy of RomFS mods to play with, as in `<data>/mods/v143` (default: none, so no button icon mod) |
| `--build <dir>` | the libraries and loader from another build folder |
| `--prompts playstation` | the session's button prompts setting |
| `--controls "south = a\neast = b"` | the session's `controls.txt` |

`zn.py session --app <copy> --save <test save> --out <dir>` starts a game for research the same way and keeps it up (three hours at
most); see [the reverse-engineering workflow](re/workflow.md).
