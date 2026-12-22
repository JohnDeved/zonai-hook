# The developer socket

<!-- Made by tools/gen/reference.py from src/loader/commands.m and src/loader/dev/socket.m: edit that, then make docs. -->

`tools/zn <command> ...` sends one line to the loader's socket (`<data>/zonai/dev.sock`; `ZONAI_SOCK` for a
session's) and prints the answer; `tools/zn help [command]` asks the game itself. The same commands work in
the command file (`<data>/zonai/commands.txt`, a line each). An expression: numbers, `main`, an upstream
export, `sw:<switch>`, `value:<key>`, `+` / `-`, `[x]` (the 8 bytes at x). tools/zn's own commands (the
game's main without the game: `dis --static`, `strings`, `xref --static`, `callers`, `func`, `decomp`,
`name`, `romfs`): [the RE tools](../re/tools.md).

## The loader's commands (on its command thread)

| Command | Words | What it does |
| --- | --- | --- |
| `reload` | `<path.dylib>...` | builds from elsewhere swapped in as one batch (an unchanged one skipped) |
| `reload!` | `<path.dylib>...` | the same, an unchanged one too |
| `load` | `<path.dylib>...` | libraries added while the game runs |
| `unload` | `<lib>` | a library out: its mods taken back, its sites the game's own again |
| `keep` | `<lib> \| all` | the running build kept as the start version (<data>/zonai/mods) |
| `start` | `<lib> \| all` | back to the start version |
| `latest` | `<lib>` | the last build from elsewhere, again |
| `again` | `<lib>` | the running build installed again: its mods' installs run anew |
| `set` | `<switch> <0\|1>` | a mod switched off or on (as in the panel) |
| `value` | `<key> <number>` | a live value set (as in the panel) |
| `word` | `<offset>` | main's word now at main+offset (hex) |
| `state` | | the libraries, their generations and mods, the live values |
| `patches` | | who patches what: each hooked site's chain, each replaced function's, each patched word |
| `names` | | the place names (<data>/zonai/names.txt) read again |
| `sym` | `<name>` | a place's main+offset by its name |
| `code` | `<hex bytes, ?? any>` | the only place in main's code with these bytes |
| `panel` | `[open\|close\|up\|down\|left\|right\|press\|page <n>]` | the Zonai Hook panel driven as by the pad |
| `hud` | | the HUD's rows, a line each in the log: its label, value, text |
| `renderer` | `reload \| rollback \| good \| status` | map renderer generation |
| `runtime` | `reload \| rollback \| good \| status` | marks runtime generation |
| `marks` | | the marks over the game (the SDK's map blips), each a line in the log |
| `mark` | `<text>` | a line in the log (the checks' phases) |
| `dev-hooks` | | the socket's traces applied (the socket's own) |

## The socket's tools (on the socket's thread)

| Command | Words | What it does |
| --- | --- | --- |
| `read` | `<expr> [n] [hex\|u8\|u16\|u32\|u64\|i32\|f32\|f64\|ptr\|str]` | memory at expr: n bytes (64), or n values of a type |
| `write` | `<expr> <type> <value>...` | values written at expr (main's code through its writable view) |
| `dis` | `<expr> [n]` | the live words at expr, as instructions (tools/zn disassembles them) |
| `find` | `<u8..f64\|str\|hex> <value> [in <from> <size>]` | a value in writable memory: a new search |
| `refine` | `<value>` | the last search's hits that hold value now |
| `places` | `[from] [n]` | the last search's hits |
| `scan` | `<hex bytes, ?? any>` | bytes in main's code (memory order) |
| `xref` | `<expr>` | main's code that reaches expr (adrp+add, adr, ldr literal, b, bl) |
| `trace` | `<expr>[,<expr>...] [hits] [seconds] [x<n>=<value>]` | temporary hooks: each site's first hits with registers and backtraces |
| `watch` | `<expr> <type> [seconds] [hz]` | a value read over time, each change |
| `log` | `[n]` | the log's last lines |
| `follow` | `[seconds]` | the log as it is written |
| `window` | | the game window: its number, frame and screen |
| `shot` | `<path>` | the game window as a picture |
| `pad` | `<buttons a+zr+up... \| none> [seconds] [lx= ly= rx= ry=] [lt= rt=] [then <buttons> ...]` | Switch buttons and sticks held for the game, lt= rt= the analog triggers pad_now gives (alone: what it reads) |
| `key` | `<code>` | a Mac key down as the mods see it (29: the 0 key) |
| `tick` | `[tap] [lt=<0..1>] [rt=<0..1>]` | a 120 Hz tick with a stand-in controller (tap: its touchpad) |
| `await` | `[<event> [seconds] [after <seq>]]` | an event emitted after seq (alone: the newest seq) |
| `frames` | `<n> [seconds]` | once n more of the game's frames have run |
| `watchw` | `<expr> [size] [seconds] [r\|w\|rw]` | who reads or writes some bytes: hardware watchpoints |
| `profile` | `[seconds] [hz]` | which of main's code runs, sampled, with its callers |
| `dualsense` | `slope <start> <end> <lo> <hi> \| off` | the DualSense handlers as if the game set a trigger effect, on a stand-in whose own effect is a log line |
| `help` | `[command]` | the commands, or one |

## A library's own

A library answers the words it registers (`h->on_request(word, fn)`); the SDK's: `call <area.name> [args]`,
`natives`, `node <Name> [Param=value ...]`, `nodes <regex>`, `enums [<start> | <Name>]`, `events`
([natives](../sdk/natives.md), [events](../sdk/events.md)).
