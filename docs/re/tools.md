# The tools

Every command-line tool in `tools/`, with its usage: `tools/zn` (the game's main without the game, and the running
game through its socket), `zn-re` behind it, the RomFS reader, `tools/zn.py` (install, checks, research sessions,
updates, new mods) and the generators in `tools/gen`. How they fit together: [the RE workflow](workflow.md); Ghidra:
[Ghidra](ghidra.md); the socket's commands in full: [the developer socket](../reference/socket.md). Each file of
`tools/` is listed in its [README](../../tools/README.md).

## tools/zn

```sh
tools/zn <command> [words ...]
tools/zn                       # its own commands, then the running game's (help)
```

`tools/zn` runs the static commands below itself; any other command is one line to the running game's developer
socket, whose answer it prints. A shell script; it uses the Xcode command-line tools (`clang`, `llvm-objdump`) for
disassembly, `nc` for the socket and `jq` for `decomp`.

| Variable | What | Default |
| --- | --- | --- |
| `ZONAI_SOCK` | the socket | `<data>/zonai/dev.sock` (a research session prints its own) |
| `TOTK_MAIN` | the game's main for the static commands | `/Applications/Tears of the Kingdom.app/Contents/Resources/totk/rewritten/v143/main.patched.bin` |

### Without the game

A target is `main+0x...` (or `0x...`) or a name from `data/names.txt`; for `xref --static` it can also be a string,
meaning each copy of it in main. Every address printed is `main+0x...`, with its name when `data/names.txt` has one.

| Command | What it does |
| --- | --- |
| `tools/zn strings <regex> [most]` | the strings in main matching an extended regex (200 at most by default) |
| `tools/zn xref --static <target>` | the code that reaches the target (`b`, `bl`; `adrp` with `add`, a load or a store), each with the function it is in, and the 8-byte pointers to it in data (vtables, tables) |
| `tools/zn callers <target>` | the `bl` and `b` to it, each with its function |
| `tools/zn func <target>` | the function holding it: its start, size and number of callers, then each call, string and other address in it by its offset |
| `tools/zn scan --static <hex ...>` | where main's code has these bytes (memory order, `??` any byte), each with its function |
| `tools/zn dis --static <target> [n]` | `n` instructions (32) from the target |
| `tools/zn funcs <profile>` | a profile (`tools/zn profile 3 500 > p.txt`) summed by function, the busiest first |
| `tools/zn diff <a> <b>` | two profiles by function, those that ran most more in `b` first |
| `tools/zn decomp <target> [--here]` | the function holding the target as C, from Ghidra ([Ghidra](ghidra.md)) |
| `tools/zn name <main+0x...> <name> [what]` | a name for `data/names.txt` (a name for an address that has one replaces its line) |
| `tools/zn romfs <command> ...` | the game's files ([below](#romfspy)) |
| `tools/zn classes [regex]` | the script node classes found by their shape (a vtable whose slot 5 is `ai_node_bind`): each one's vtable, base enter, kind, scripts' call, or why it is left out (a selector, a module, a base class) |

A function, for these commands, starts at the closer of the last call target and the last prologue after an end of
code: exact for functions that are called, a guess for those only reached through a pointer (a vtable). `decomp` has
Ghidra's view. `dis --static` reads `build/main.o`, and the others `build/zn-re`; each is built the first time it is
needed (`make build/main.o`, `make build/zn-re`).

### Through the game's socket

These need a running game with the loader (the normal game, or a [research session](workflow.md#a-game-for-research)).
Without one, `tools/zn` says `zn: no game with the loader is running (<socket>)`. An address here is an expression:
numbers, `main`, an upstream export, `sw:<switch>`, `value:<key>`, `+` and `-`, and `[x]` for the 8 bytes at `x`
(`'[main+0x39601e8]'` is the pouch manager, the pointer at `g_pouch_mgr`). Place names from `data/names.txt` are not
expressions: `tools/zn sym <name>` gives one's `main+0x...`.

The socket's tools (each answered on the socket's thread):

| Command | What it does |
| --- | --- |
| `tools/zn read <expr> [n] [hex\|u8\|u16\|u32\|u64\|i32\|f32\|f64\|ptr\|str]` | memory: `n` bytes (64), or `n` values of a type |
| `tools/zn write <expr> <type> <value>...` | values written (main's code through its writable view) |
| `tools/zn dis <expr> [n]` | the live code as instructions (16 by default), the mods' patches included; disassembled by `tools/zn` |
| `tools/zn find <u8..f64\|str\|hex> <value> [in <from> <size>]` | a value's places in writable memory (in a range: readable memory), a new search |
| `tools/zn refine <value>` | the last search's places that hold this value now |
| `tools/zn places [from] [n]` | the last search's places, 100 at a time |
| `tools/zn scan <hex ...>` | bytes in main's code as it is now |
| `tools/zn xref <expr>` | main's code that reaches an address |
| `tools/zn trace <expr>[,<expr>...] [hits] [seconds] [x<n>=<value>]` | temporary hooks on up to 8 places: each one's first hits (5, within 5 s) with registers, the text `x0`..`x7` point at, `q0`..`q3`, a backtrace, and its callers counted |
| `tools/zn watchw <expr>[,<expr>...] [size] [seconds] [r\|w\|rw]` | hardware watchpoints on every thread (up to 4 addresses; 4 bytes, 10 s, writes by default): each thread's first access, with registers and a backtrace |
| `tools/zn profile [seconds] [hz]` | which of main's code runs (3 s at 500 Hz by default, 2000 Hz at most), sampled on every thread with its callers: `main+0x... count` lines |
| `tools/zn watch <expr> <type> [seconds] [hz]` | a value read over time (10 s at 30 Hz by default), each change |
| `tools/zn pad <buttons a+zr+up... \| none> [seconds] [lx= ly= rx= ry=] [then ...]` | Switch buttons and sticks held for the game, step by step (alone: what the game reads) |
| `tools/zn log [n]`, `tools/zn follow [seconds]` | the log's last lines; the log as it is written |
| `tools/zn window`, `tools/zn shot <path>` | the game window's number and frame; the window as a picture |
| `tools/zn help [command]` | the commands, or one |

The loader's commands, run on its command thread (their log lines are the answer; the same lines work in
`<data>/zonai/commands.txt`): `reload`, `reload!`, `load`, `unload`, `keep`, `start`, `latest`, `again`, `set`,
`value`, `word`, `state`, `patches`, `names`, `sym`, `code`, `panel`, `mark`, `dev-hooks`. Their words and what they do
are in [the developer socket](../reference/socket.md).

A library answers words of its own. The SDK's:

| Command | What it does |
| --- | --- |
| `tools/zn natives` | every native with its signature |
| `tools/zn call <area>.<name> [args ...]` | one native, run on the game's main thread (`tools/zn call pouch.list Bow`, `tools/zn call actor.spawn Item_Fruit_A 1768,127,278`) |
| `tools/zn nodes <regex>` | the script node classes matching, with their parameters |
| `tools/zn node <Name> [Param=value ...] [owner=player\|<hex address>] [force]` | one run of a Query or OneShot node: its outputs (`force`: a class it would refuse, run anyway, at a risk) |
| `tools/zn enums [<start> \| <Name>]` | the game's named enums (those starting so), or one's members |
| `tools/zn events` | the events' state: the pause menu open or closed, how many pouch categories' items are known |

`tools/zn` adds two of its own:

| Command | What it does |
| --- | --- |
| `tools/zn dis <expr> [n]` | the socket's `dis`, assembled back into instructions with `clang` and `llvm-objdump`, branch targets as main's offsets |
| `tools/zn capture [path]` | the game window, with the Zonai Hook panel and notes, as a picture (`/tmp/zn-capture.png` by default) |

## zn-re

`build/zn-re` is the program behind `tools/zn`'s static commands (`src/re/re.c`, built by `make`):

```sh
build/zn-re <main.patched.bin> <names.txt> strings <regex> [most]
build/zn-re <main.patched.bin> <names.txt> xref <target>
build/zn-re <main.patched.bin> <names.txt> callers <target>
build/zn-re <main.patched.bin> <names.txt> func <target>
build/zn-re <main.patched.bin> <names.txt> scan <hex ...>
build/zn-re <main.patched.bin> <names.txt> funcs <profile>
build/zn-re <main.patched.bin> <names.txt> diff <a> <b>
```

It maps the file, reads the names, names the import stubs after the symbols their slots are bound to (main's own
dynamic section), and takes every `bl` target as a function start. It shares its instruction decoders with the socket
(`src/hook/scan.c`).

## romfs.py

`tools/zn romfs <command>` runs `tools/re/romfs.py` (Python 3.14, for `compression.zstd`). It reads the RomFS inside
the app (`<app>/Contents/Resources/totk/extracted/v143/romfs`: `romfs.bin` and `runtime-index.bin`) without unpacking
it, its zstd packs with the game's own dictionaries. A path without `/` is an actor: `Pack/Actor/<name>.pack.zs`.

| Command | What it does |
| --- | --- |
| `ls <regex>` | the paths matching |
| `members <path>` | a pack's files, with their sizes |
| `dump <path> [member regex]` | a BYML file, or a pack's BYML files matching, as JSON (either byte order) |
| `grep <text> [path regex]` | the files, and pack members, whose bytes hold the text |
| `get <path> [member] -o <file>` | a file's (or a pack member's) bytes, decompressed |
| `msg <regex> [pack]` | messages whose label or text matches, with their file and label (tags as `{group.type}`); the pack: `Mals/USen.Product.*.sarc.zs` by default |
| `as <regex>` | animation sequences (`AS/*.asb`): each one's commands, a line each (`<sequence> <command>`) |
| `evfl <regex>` | event flowcharts (`Event/EventFlow/*.bfevfl`) as JSON, a line each: their actors with their actions and queries, and each use with its parameters' types (a file of timelines: none) |
| `icons <dir> [regex]` | the UI icons (`UI/Tex/Icon`) of the actors matching, as 144 px PNGs in `dir`, those not there yet |

```sh
tools/zn romfs dump Item_Fruit_E 'AttachmentParam'
tools/zn romfs msg 'Keese Wing'
tools/zn romfs evfl 'DmF_SY_ScopeEnd\.'                 # an event flowchart: its actors, their actions, the uses
tools/zn romfs get GameData/GameDataList.Product.140.byml.zs -o /tmp/gamedata.byml
```

## tools/zn.py

`tools/zn.py` installs Zonai Hook and runs the game in scripted sessions. Every command but `new`, `bench` and `world` refuses
to run while a game runs (`a game is running: close it first`).

| Command | What it does |
| --- | --- |
| `tools/zn.py install [--app A] [--remove]` | builds (`make`), then puts the loader and every library into `<data>/zonai` as the start versions, writes the data the SDK and the scripts read (`names.txt`, `nodes.txt`, `gamedata.txt`, `enums.txt`, [the map data](../install.md#the-map-data), `bow_fuse`'s icons, the scripts' `game.d.ts` and `tsconfig.json`), checks the game's enums and offsets (`tools/gen/enums.py check`) and adds the loader to the app's `Info.plist` (signing the app again). An old `<data>/homebrew` folder is moved to `<data>/zonai` once, backed up first. `--remove`: the loader out of `Info.plist` |
| `tools/zn.py check --app A --save S --out DIR [--romfs-mods DIR] [--build DIR] [--prompts playstation] [--controls "south = a\neast = b"] [--reload-test]` | a scripted session on a copy of the save with every library: every mod in, the free camera flying, a bow fused; `--reload-test` adds the reloads, refusals, the panel, the socket, the SDK's natives and nodes, and the scripts in `tests/scripts`. Prints each check and writes `DIR/result.json` |
| `tools/zn.py session --app A --save S --out DIR [--build DIR] [--mods LIB,...]` | a game for research on a copy of the save (3 hours at most, 30 minutes idle): `tools/zn` on its socket, buttons with `tools/zn pad`; `--mods`: only those libraries ([workflow](workflow.md#a-game-for-research)) |
| `tools/zn.py update --save S [--bench] [--force] [--no-install] [--app A] [--backups DIR]` | upstream's latest into the app: a backup (the app, the data, the loader and libraries; the last three kept), upstream's `update_runtime.py`, install, check, and with `--bench` the benchmark; any failure puts the backup back. `--force`: also when up to date; `--no-install`: try it, then put the backup back |
| `tools/zn.py bench --a A --b B [--a-env K=V] [--b-env K=V] [--out DIR]` | the apps A and B in the order A B B A on a fixed camera route; B fails when it is slower than the noise allows |
| `tools/zn.py world [--app A]` | `make reload`'s last step, beside the running game: the map data made when it is missing or out of date, then the SDK and the scripts loaded again |
| `tools/zn.py new mod <name>` | `mods/<name>.c` from `tools/zonai/templates/mod.c` ([your first C mod](../c/getting-started.md)) |
| `tools/zn.py new script <name> [--scripts DIR]` | `<data>/zonai/scripts/<name>.ts` from `tools/zonai/templates/script.ts` ([your first script](../js/getting-started.md)) |

A name for `new` is lower case letters, digits and `_`, starting with a letter (31 at most); a name already taken is
refused.

## tools/gen

The generators. `make docs`, `make game-data` and `make enums` run them; they can also be run alone.

| Command | What it does |
| --- | --- |
| `python3 tools/gen/reference.py [--check]` | the reference pages made from the sources: `docs/c/host-api.md`, `docs/c/game-objects.md`, `docs/sdk/natives.md`, `docs/sdk/events.md`, `docs/reference/places.md`, `docs/reference/socket.md`, and from `data/game` (`gamedocs.py`): `docs/reference/nodes`, `gamedata`, `messages`, `enums.md`, `actors.md`, `items.md`, `locations.md`, and `types/game.d.ts`. `--check` writes nothing and fails when a page is not current, a switch is missing from `docs/using.md`, a folder's README does not name one of its files, or a relative link leads nowhere |
| `python3 tools/gen/docs.py --dts <dir> [--nodes ...] [--enums ...] [--gamedata ...]` | the scripts' typings: `<dir>/game.d.ts` and `<dir>/tsconfig.json` (`data/game`'s lists by default) |
| `tools/gen/game.py [--app <app>]` | `data/game` again from a copy of the game app: the steps below, `catalogs.py` and `gdschema.py` (`make game-data`) |
| `tools/gen/catalogs.py <dir>` | the RomFS's catalogs: `actors.txt`, `items.txt` (with their English names), `messages.txt` (files and labels), `locations.txt` |
| `tools/gen/gdschema.py [-o gamedata.txt] [--main M]` | game data's schema with its names (`<kind> <path> [size]`): a field's name checked by two hashes, a root's by one and a plausibility rule |
| `tools/gen/enums.py header [-o file] [--main M]` | `include/zonai/game_enums.h` from `data/enums.txt`, the game's enum lists and its game data list |
| `tools/gen/enums.py check [--main M]` | the header is the game's, each `data/enums.txt` line names one list, and `game.h`'s `@<site>` offsets are the immediates of their instructions |
| `tools/gen/enums.py data -o <file> [--main M]` | every enum it can name (for `game.enum`, the socket, the node runner): `<data>/zonai/enums.txt` at install |
| `tools/gen/nodes.py [-o nodes.txt] [--main M]` | every script node class read from main and the RomFS's node definitions: `<data>/zonai/nodes.txt` at install |

`enums.py`, `nodes.py`, `catalogs.py`, `gdschema.py` and `game.py` need Python 3.14 (they read the RomFS through `romfs.py`); `--main` defaults to
the installed app's `main.patched.bin`. `game_build.py` is a module, not a command: `src/game_build.h`'s constants for
the other Python tools.
