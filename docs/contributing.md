# Contributing

This page is for changing Zonai Hook itself: where things are, building, the checks `make lint` runs, the unit tests,
the generated files and the pages `make docs` makes, the live check on a test copy of the game, how to add a native,
an event, a socket command, a check or a test, and the code style. Writing a mod needs none of it: start at
[your first C mod](c/getting-started.md) or [your first script](js/getting-started.md). The index of all pages is
[docs/README.md](README.md).

## The layout

| Folder | What is there |
| --- | --- |
| [include/zonai](../include/zonai/README.md) | the public headers a mod includes, and the X-macro lists of natives and events |
| [src/loader](../src/loader/README.md) | `libzonai.dylib`, the loader: libraries, patches, services, commands, the panel (`ui/`), the developer socket (`dev/`) |
| [src/hook](../src/hook/README.md) | the patching engine: moved instructions, trampolines, chains; byte scans |
| [src/lib](../src/lib/README.md) | linked into every library: its registrations, the player's button layouts |
| [src/sdk](../src/sdk/README.md) | `sdk.dylib`: natives, script nodes, game data, enums, events, the per-save store |
| [src/scripts](../src/scripts/README.md) | `scripts.dylib`: JavaScript and TypeScript mods |
| `src/re` | `re.c`, `build/zn-re`: the game's main without the game (`tools/zn`'s static commands) |
| `src/game_build.h` | the game build Zonai Hook is made for: main's layout |
| [mods](../mods/README.md) | the mods, one C file (one library) each |
| [data](../data/README.md) | what is known about the game's main: place names, enum names |
| [tools](../tools/README.md) | `tools/zn`, `tools/zn.py`, the generators in `tools/gen`, the RE helpers in `tools/re` |
| [tests](../tests/README.md) | the unit tests and the live check's fixtures |
| [examples/scripts](../examples/scripts/README.md) | example scripts |
| `third_party/sucrase` | the TypeScript transpiler `scripts.dylib` embeds, with its license |
| [docs](README.md) | these pages |

Each folder's README names every file in it with what it does; `make lint` checks that it does.

## What you need

Besides what the install needs ([install](install.md)):

```sh
brew install llvm shellcheck shfmt   # clang-format, clang-tidy; shell checks and formatting
make dev-tools                       # .venv (Python 3.14): ruff, mypy, vulture, lizard (tools/requirements-dev.txt)
```

`make lint-ts` also needs `node` 22.18 or newer and what `npm ci` puts into `node_modules` (versions pinned in
`package-lock.json`; `make` runs it when it is missing),
and the game data an install writes; without them it says it skipped.

## Building

```sh
make          # the loader, every library, build/zn-re
make reload   # the same, then every changed library into the running game (FORCE=1: unchanged ones too)
make format   # clang-format, ruff format and fix, shfmt, over everything the lint checks
```

The build treats every warning as an error: `-Wall -Wextra` and each further warning that finds bugs in C and
Objective-C (the list, and why not `-Weverything`, is at the top of the `Makefile`). Mod libraries are built without
debug info, so the same source gives the same build and the loader skips an unchanged one on reload.

## `make lint`

`make lint` runs every part below and fails on any finding.

| Part | What it checks |
| --- | --- |
| `lint-format` | the formatting: `clang-format --dry-run --Werror` over the C and Objective-C (`include/zonai`, `src`, `mods`, `tests`), `ruff format --check` over the Python, `shfmt -d -i 2 -ci -bn -sr` over `tools/zn` and `tools/vendor-sucrase.sh` |
| `lint-c` | clang-tidy (`.clang-tidy`: every family that applies to C and Objective-C, the ones off listed with the reason), with the build's own flags from `build/compile_commands.json` |
| `lint-py` | `ruff check` (`ruff.toml`: every rule, the preview ones too, the exceptions with their reasons); `mypy --strict` with its optional error codes, for Python 3.9 (`tools/zn.py`, `tools/zonai`, the generators that run there) and 3.14 (the ones that read the game's files); `vulture` for unused Python |
| `lint-sh` | `shellcheck` with every optional check (`.shellcheckrc`, the exceptions with their reasons) |
| `lint-ts` | the TypeScript (the scripts' prelude, the example scripts, the check's scripts, the tests, the tools, the script template) and the JavaScript that is left: `oxlint` and `oxfmt` with the [oxc-standard](https://github.com/JohnDeved/ox-standard) preset, `tsc` over each folder's `tsconfig.json`, `prelude.inc` current with `prelude.ts` |
| `lint-size` | `lizard`: no function over complexity 15, 80 lines or 7 parameters (a `#lizard forgives` comment with the reason exempts one), no duplicate blocks; and no file over 900 lines (split it) |
| `lint-templates` | `zn.py new`'s mod template compiled as it is written |
| `lint-docs` | `tools/gen/reference.py --check`: the generated pages current, every switch named in [using the mods](using.md), every folder README naming each of its files, no relative link in the docs leading nowhere |
| `deadcode` | no global symbol defined in `src` or `mods` that nothing uses (the libraries' exports `zn_abi`, `zn_module`, `zn_stop` and Objective-C's metadata aside) |

clang-tidy also holds functions to cognitive complexity 15, 80 lines, nesting 4 and 7 parameters.

### TypeScript

Everything for JavaScript engines is written in TypeScript; JavaScript is what is made from it. `npm run check` (or
`make scripts-check`) runs all of its checks: the preset's lint and format, the types, the tests, and the scripts'
[parity](../tests/parity/README.md) with the public SDK. `npm run lint` fixes and formats, `npm run build` makes:

- `src/scripts/prelude.inc` from `src/scripts/prelude.ts` (kept in git, so `make` needs no node);
- `build/scripts/`: the example scripts as plain JavaScript. The game's scripts folder takes either; the library compiles
  TypeScript itself.

What stays JavaScript, and why:

| File | Why |
| --- | --- |
| `third_party/sucrase/sucrase.min.js` | not ours: the bundled compiler |
| `tests/scripts/check.js`, `broken.js`, `modular.js`, `clash.js` | they test that plain `.js` scripts run, are reported by their line, may import, and win over a `.ts` of their name: as TypeScript they would test something else |
| `examples/scripts/lib/*-data.js` | made from the installed game by `tools/gen/cooking.py`, not in git; their types are in the `.d.ts` beside them |

The preset is used as it comes (`.oxlintrc.json` extends it) but for: `new-cap` lets the game's nodes be called
(`game.query.GetTime()`); `unicorn/number-literal-case` is off, as it wants `0xFF` where the preset's own formatter writes
`0xff`; and `prelude.ts` may be one function in parentheses with the runtime's `__` names, which is what it is.

## `make test`

`make test` builds each `tests/*.c` into `build/tests/` and runs them in turn, stopping at the first failure. No game
is needed.

| Test | What it covers | Built with |
| --- | --- | --- |
| `hook_test.c` | every kind of instruction a hook moves, handlers changing registers or skipping, chains (prefixes returning at once, postfixes, recursion), trampolines and chained replacements | the address and undefined-behaviour sanitizers |
| `race_test.c` | a chain swapped 100,000 times while another thread runs its site | the thread sanitizer |
| `sdk_test.c` | the SDK's parts that need no game: the node schema and invoker, the per-save store, the enums, the `mem` natives and the host's write, a native's call | the address and undefined-behaviour sanitizers |
| `pouch_test.c` | the SDK's pouch tags and `pouch_item` on a pouch of its own: following, dropping, the store, a load | the address and undefined-behaviour sanitizers |
| `icons_test.c` | the SDK's `icon.texture` on a resource loader of its own: an icon no menu has shown loaded in full and bound from the first ask, one the game has loaded found, the loads only on the frame | the address and undefined-behaviour sanitizers |
| `zn_test.c` | `zonai.h`'s helpers: places, sites tables (optional sites too), vector registers, `zn_every`, `ZN_LOCKED`; `vec.h` | the thread sanitizer |
| `watch_test.c` | hardware watchpoints | none (they take the breakpoint exceptions) |
| `world_test.py` | the map data made by itself: a clean install, again, an update, `make reload`, a session; missing, cut short, of another game; what fails leaves what was there | `python3` |

## The live check

```sh
python3 tools/zn.py check --app <test copy of the app> --save <test save> --out <dir> [--reload-test | --only <phases>]
```

plays a scripted session with the libraries of `build/mods` on a copy of the app, in its own data folder under
`<dir>` (a copy of the test save, its own profile, settings, loader, names and shader cache), then judges it from the log:
every mod in, the free camera flying and letting go, a bow fused, the enums and offsets in the headers the game's
own. `--reload-test` adds reloads while the camera flies, refused and unchanged libraries, unloads, keep / start /
latest, the panel, the developer socket, the test libraries in `tests/mods` and scripts in `tests/scripts`, and the
SDK's natives and nodes. It prints `ok` or `FAIL` per check and the seconds per phase, and writes
`<dir>/result.json`. `--only scripts,lowlevel` runs just those phases (a few minutes less while you work on one
part); run every phase before a commit. The game is 640x360 at 30 fps, silent, and
the check fails when it was not, unless `--full` ([install](install.md#the-test-copy)).

`tools/zn.py` refuses to run a check while any game is running; never run one while you are playing. How to set up
the test copy: [install](install.md#the-test-copy).

## The generated files

| File | Made by | Kept in git |
| --- | --- | --- |
| `docs/c/host-api.md`, `docs/c/game-objects.md`, `docs/sdk/natives.md`, `docs/sdk/events.md`, `docs/reference/places.md`, `docs/reference/socket.md` | `make docs` (`tools/gen/reference.py`), from `include/zonai/zonai.h`, `game.h`, `natives.def`, `events.def`, `data/names.txt` and the command tables | yes: `make lint` fails while one is not current |
| `data/game/*.txt`: the game's script nodes, enums, game data schema, actors, items, messages, locations | `make game-data` (`tools/gen/game.py`), from a copy of the game app (`APP=`) | yes: the references and typings come from them |
| `docs/reference/nodes`, `gamedata`, `messages`, `enums.md`, `actors.md`, `items.md`, `locations.md`; `types/game.d.ts` | `make docs` (`tools/gen/gamedocs.py`, `tools/gen/docs.py`), from `data/game` | yes: `make lint` fails while one is not current |
| `include/zonai/game_enums.h` | `make enums` (`tools/gen/enums.py header`), from `data/enums.txt` and the game's main | yes; not edited by hand: `zn.py check` and `install` compare it with the game |
| `rails.txt`, `places.txt`, `finds.txt`, `quests.txt`, `world.json` | `zn.py install`, `make reload` (into `<data>/zonai`, `tools/gen/world.py` over the installed game's map files) | no |
| `game.d.ts`, `tsconfig.json` beside the scripts | `zn.py install` (into `<data>/zonai/scripts`, from the installed app's lists) | no |
| `third_party/sucrase/sucrase.min.js` | `tools/vendor-sucrase.sh [version]` (npm and esbuild in a temporary folder) | yes |

Edit the source, then run the generator: each generated page says which source it comes from.

`src/game_build.h` holds the game build's constants (where main's code and data end, the veneer space's places). The
loader, the socket and `zn-re` include it, the Python tools read it through `tools/gen/game_build.py`, and
`tools/re/ghidra/TotkSetup.java` repeats `MAIN_TEXT_END`. Another game version starts there and in `data/names.txt`.

## How to add

### A native

1. Append a line to `include/zonai/natives.def`:
   `NATIVE(area, name, return type, (parameters), "signature", "what it does")`. The list is only ever appended to:
   the surface `"sdk"` keeps its order. The signature's letters are explained at the top of the file; end the
   description with "(any thread)" when it runs no game code.
2. Write `sdk_<area>_<name>` in `src/sdk` (`gamedata.c` for `gd`, `store.c` for the store, `world.c` for the game's
   own functions, `natives.c` for nodes run by name). `sdk_int.h` declares it from the list, and the `SDK` table,
   `tools/zn call`, `tools/zn natives` and the scripts' `game.<area>.<name>` pick it up.
3. Name the game's places it uses in `data/names.txt` (`tools/zn name`) and look them up with `ZN_PLACES`.
4. `make docs` (its line in [natives](sdk/natives.md), and the scripts' typings in `types/game.d.ts`).
5. Ask it in the live check: add the `call` to a `SDK*_QUESTIONS` tuple in `tools/zonai/check/sdk.py` and a line for
   its answer to the checks there. Parts that need no game go in `tests/sdk_test.c`.

### An event

1. Append `EVENT(name, the data in C, the TypeScript handler, the thread, what happened)` to
   `include/zonai/events.def`.
2. Emit it where it happens: `zn_host->emit("name", data, n)` (the SDK's are in `src/sdk/events.c` and `sdk.c`).
3. `scripts.dylib` takes every event in the list and hands it to the scripts on the game's main thread (JSON text as
   an object); `make docs` makes its line in [events](sdk/events.md) and the typings get it.

### A socket command

- A command of the loader's, on its command thread and also in the command file: an entry in `COMMANDS` in
  `src/loader/commands.m` (its words, whether it needs them, the function, the usage and what it does). Its log lines
  are the socket's answer.
- A tool on the socket's own thread: an entry in `TOOLS` in `src/loader/dev/socket.m`, its function in one of the
  `dev/` files; it answers with `reply()` and `fail()`.
- A library's own word: `h->on_request` ([services](c/services.md#requests-your-own-toolszn-words)).

`make docs` makes [the developer socket](reference/socket.md) from the tables; `tools/zn help` reads them from the
game.

### A check

The live check's phases and checks are one module each in `tools/zonai/check` (`basic.py`, `bow.py`, `reload.py`,
`scripts.py`, `sdk.py`; `run.py` drives them). A phase sends lines to the session's command file
(`send(cmds, line, wait)`) or asks its socket (`ask_socket(sock, line)`); a checks function reads the log or the
answers and returns `{"what is checked": passed}`, which `run.py` merges into the result.

### A test

Add `tests/<name>_test.c` with a `main` that prints what failed and returns nonzero. In the `Makefile`, set
`SAN_<name>_test` to its sanitizer flags and `SRC_<name>_test` to the sources it builds with; `make test` picks it up.

## The code style

- C and Objective-C: `.clang-format` (4 spaces, 120 columns, one statement per line, braces always, a blank line
  between definitions, includes grouped: the project's and `<zonai/...>` first). clang-tidy's names: functions and
  variables `lower_case`, global constants and macros `UPPER_CASE`, types `CamelCase`.
- Python: `ruff.toml` (120 columns; Python 3.9, `tools/re/romfs.py` 3.14), typed for `mypy --strict`.
- Shell: `shfmt -i 2 -ci -bn -sr` and `.shellcheckrc`.
- Comments in the project's own voice: each file opens with what it is; a comment says what a thing is or holds
  ("the game's main thread, once a frame", "1 when every one is in"), not an order; Python docstrings say what a
  function gives. Every exemption (a `NOLINT`, a `#lizard forgives`, a rule off) carries its reason.
- `make format` before `make lint`.
