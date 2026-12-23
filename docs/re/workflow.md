# Finding places in the game

A mod changes the game at places in its code, and reads its objects at offsets. This page is how such a place is
found, checked and named, from the first string to a name a mod uses; and how the game's data, script nodes and enums
are found. Every command is in [the tools](tools.md); the socket's commands are in
[the developer socket](../reference/socket.md); Ghidra's part is in [Ghidra](ghidra.md). What is known so far is
[places](../reference/places.md), made from `data/names.txt`.

## The game's main

All of the game's own code is one file, `main.patched.bin`, as upstream's port rewrote it:
`<app>/Contents/Resources/totk/rewritten/v143/main.patched.bin`. Its file offsets are main's offsets, so
`main+0x20986b0` means byte `0x20986b0` of that file and the same place in the running game. Its code ends at
`0x2bbc000` (`MAIN_TEXT_END` in `src/game_build.h`); read-only data and data follow, then upstream's tail.

There are two kinds of tools:

- **Static**, on the file, without the game: `tools/zn strings`, `xref --static`, `callers`, `func`,
  `scan --static`, `dis --static`, `decomp`, `name`, `romfs`. A target is `main+0x...` or a name from
  `data/names.txt`; for `xref --static` also a string, meaning each copy of it in main.
- **Live**, through the running game's developer socket: `tools/zn find`, `refine`, `read`, `trace`, `watchw`,
  `profile`, `dis`, `pad` and the rest. An address is an expression: a number, `main+0x...`, an upstream export, `[x]`
  for the 8 bytes at `x`. Place names are not expressions: `tools/zn sym <name>` gives a name's `main+0x...`.

## A game for research

Live research can use the normal game (the socket is `<data>/zonai/dev.sock`), but a research session keeps the
player's game and save out of it:

```sh
tools/zn.py session --app <test copy> --save <test save> --out /tmp/research
tools/zn.py session --app <test copy> --save <test save> --out /tmp/research --mods sdk,scripts
```

It runs the app on a copy of the test save, in its own folder (`--out`): settings, the libraries, the log
(`<out>/zonai.log`). It stays up three hours at most, and closes after 30 minutes without a line in its input file
(the socket's commands do not count). When it is up it prints:

- `export ZONAI_SOCK=<out>/settings/zonai/dev.sock`: `tools/zn` uses that socket from then on;
- the game's memory layout, for `tools/zn find ... in <from> <size>`;
- how to close it: `printf "close\n" >> <out>/input.txt`.

`--mods` loads only the libraries named (`""` none), which leaves room for more trace hooks (about 50 sites). The
session takes scripted input only, no keyboard or controller: `tools/zn pad` holds the Switch's buttons and sticks for
the game, step by step (`tools/zn pad zr 1.5 then zr+up 1 then zr 0.8`). `tools/zn shot <path>` and
`tools/zn capture` take pictures of the window. `tools/zn.py` refuses to start a session while another game runs.

## Static: from a string to a function

The game names much of what it does: its script nodes, its game data, its messages, its files. A string is often the
way in. This walk-through finds the code behind the script node `OneShotAddOrRemovePouchContent` (the output is the
tools' own, with the names `data/names.txt` has today):

```sh
tools/zn strings 'OneShotAddOrRemovePouchContent'
```

```text
main+0x2cbc238 OneShotAddOrRemovePouchContent
1 found
```

```sh
tools/zn xref --static OneShotAddOrRemovePouchContent
```

```text
target main+0x2cbc238
main+0x24f731c adrp+add         in main+0x24f72f8
1 found
```

The string is used once, by an `adrp` and `add` at `main+0x24f731c`: the node class's `getName`, which loads its name
and returns. `in main+0x24f72f8` is `zn-re`'s guess of the function around it; a function only reached through a
pointer has no call to it, so its start is a guess. What points at that code tells:

```sh
tools/zn xref --static main+0x24f731c
```

```text
target main+0x24f731c OneShotAddOrRemovePouchContent_name
main+0x37cec48 data             (a pointer: a vtable or a table)
1 found
```

A pointer to it in data: the class's vtable. A node class's vtable has its name in slot 17 and, for a Query or
OneShot node, its run in slot 34 (`tools/gen/nodes.py` reads every class this way). Slot 17 is `main+0x37cec48`, so the
vtable starts `17 * 8` bytes before it, at `main+0x37cebc0`, and slot 34 is `main+0x37cecd0`, which holds
`main+0x24f6b18`. In a running game, `tools/zn read main+0x37cebc0 35 ptr` shows the whole vtable with each entry as
`main+0x...`. Then the run itself:

```sh
tools/zn func main+0x24f6b18
```

```text
main+0x24f6b18 OneShotAddOrRemovePouchContent_execute: 0x7c4 bytes, 0 callers
  +0x34   call    main+0x2195a40
  +0x40   address main+0x396d628 pouch_reason_names
  +0x358  address main+0x39601e8 g_pouch_mgr
  +0x3ec  address main+0x39601e8 g_pouch_mgr
  +0x464  call    main+0x20986b0 pouch_add
  +0x494  address main+0x395dff0 g_game_data
  +0x4a0  address main+0x39601e8 g_pouch_mgr
  +0x4ac  call    main+0xd61a80 pouch_category_key
  +0x4e0  call    main+0x16fac0 game_data_struct_field
  +0x500  string  main+0x2c70fb0 "PouchSort_Armor_Head"
  +0x50c  call    main+0x2b01140
  +0x52c  call    main+0x19f9d4 game_data_int
  +0x58c  address main+0x39601e8 g_pouch_mgr
  +0x5b0  call    main+0x20aba0c
  +0x5d0  call    main+0x19f9d4 game_data_int
  +0x5f0  call    main+0x16fdcc game_data_set_int
  +0x618  call    main+0x20ac080
  +0x640  call    main+0x20aad04
  +0x678  call    main+0x20aba44
  +0x6a4  call    main+0xd62b58 pouch_can_remove_by_name
  +0x6d4  call    main+0x209b754 pouch_remove_by_name
  ...
```

`func` lists the function's calls, the strings and the other addresses it loads: here the pouch manager, the pouch's add
and remove, and game data getters and setters, most of which have names by now. `0 callers`: it is reached through the
vtable only. `tools/zn callers pouch_add` lists every call to the pouch's add: 14, among them the ones in the arrow's
`arrow_material_give_back` and `attachment_return`, the calls `bow_fuse` patches.

To read a function as C, `tools/zn decomp main+0x24f6b18` ([Ghidra](ghidra.md)). For the instructions,
`tools/zn dis --static main+0x24f6b18 40`.

## Live: values, accesses, calls

**A value in memory.** `find` searches the game's writable memory for a value; change it in the game, then `refine`
keeps the places that hold the new one:

```sh
tools/zn find u32 13 in 0x7030000000 0x100000000   # in the range the session printed
tools/zn refine 12                                 # after the game changed it to 12
tools/zn places                                    # more of the places, 100 at a time
```

Without `in <from> <size>`, only memory that is both readable and writable is searched; upstream write-protects pages
it tracks, among them the game's data, so give the game's range to search those too. `str` and `hex` find text and
bytes. Not everything the game shows is a plain number in memory: game data is read through getters
([below](#game-data)).

**Who writes it.** `watchw` sets hardware watchpoints (up to four addresses) on every thread and reports each thread's
first access: where it happened (`main+0x...`), the caller, `x0`..`x7` (and the text they point at) and a backtrace.

```sh
tools/zn watchw 0x7086c1541c 4 10 w       # 4 bytes, 10 seconds, writes (r, w, rw)
```

The answer also says on how many threads the watchpoint was set and how many refused it.

**Who calls it, and with what.** `trace` hooks up to eight places for a few seconds and reports their first hits: all
registers, the text `x0`..`x7` point at, `q0`..`q3` as floats, the return address and a backtrace, and every caller
counted. A last `x<n>=<value>` keeps only the hits where that register holds the value:

```sh
tools/zn sym pouch_add                            # main+0x20986b0
tools/zn trace main+0x20986b0 3 30                # its first 3 hits within 30 s (pick something up meanwhile)
tools/zn trace main+0x20986b0,main+0x209b754 4 30 # the pouch's add and remove-by-name together
tools/zn trace main+0x209b754 4 60 x4=11          # remove-by-name, only with reason 11 in x4 (an arrow's material)
```

Tracing the pouch's add, remove and use together, and reading each hit's caller and backtrace, shows which path took
or gave back an item.

**What runs while something happens.** `profile` samples every thread's position in main, with its callers. Two
profiles, one while nothing happens and one while the thing happens, compared by function:

```sh
tools/zn profile 3 500 > idle.txt
tools/zn profile 3 500 > doing.txt     # while doing it in the game
tools/zn diff idle.txt doing.txt       # the functions that ran more during it, first
tools/zn funcs doing.txt               # the busiest functions
```

**The code as it runs.** `tools/zn dis main+0x628828 8` disassembles the live code, the mods' patches included;
`tools/zn read`, `watch` (a value over time), `log` and `follow` do the rest.

## Naming it

A place found gets a name in `data/names.txt`, with what is known about it:

```sh
tools/zn name main+0x20986b0 pouch_add '(mgr, name, ..., reason, count, ...)'
```

That writes the line `main+0x20986b0 pouch_add  # (mgr, name, ..., reason, count, ...)`. A name for an address that
has one replaces its line; the new line goes at the end of the file, so move it into its group. A function's start
names the function; a place inside one is a label (a hooked instruction, a `bl`). Data has names too (`g_pouch_mgr`).

From then on:

- the static commands print it wherever the address shows, and `tools/zn decomp` gives it to Ghidra;
- `make docs` lists it in [places](../reference/places.md);
- `tools/zn.py install` (the game closed) writes `<data>/zonai/names.txt` from it, with the game's instruction word at
  each place in the code. The loader answers a mod's name from that file and checks the word first: a name whose code
  changed (another game version) answers 0, and the mod is left out with a log line instead of patching the wrong
  code. `tools/zn names` makes a running game read the file again.

## Using it

A C mod names its places (`ZN_HOOK("arrow_material_check", at_check)`, `ZN_PLACES`, `h->sym("pouch_add")`:
[patching](../c/patching.md)); a script patches one by name (`game.patch.prefix("pouch_add", fn)`:
[the scripts' API](../js/api.md#patches)). Neither uses a number.

**Offsets in the game's objects** are named in `include/zonai/game.h` ([the game's objects](../c/game-objects.md)),
each with where the game itself uses it: `@<site>[+-delta]` is a `data/names.txt` place whose instruction has that
offset as its immediate.

```c
ACTOR_COMPONENTS = 0x228,      /* the component table @equipment_user_of */
COMPONENTS_EQUIP_USER = 0x230, /* EquipmentUser * @equipment_user_of+8 */
```

```sh
tools/zn dis --static equipment_user_of 4
```

```text
  cbffa0: f9411408     	ldr	x8, [x0, #0x228]
  cbffa4: b4000068     	cbz	x8, 0xcbffb0
  cbffa8: f9411900     	ldr	x0, [x8, #0x230]
  cbffac: d65f03c0     	ret
```

`tools/gen/enums.py check`, run by `tools/zn.py install` and `tools/zn.py check`, decodes the instruction at every
such site and fails when its immediate is not the offset written. A new game version shows at once which offsets
moved.

## Game data

The game keeps its state (the pouch, flags, counters) as game data, read and written through getters and setters by
the hash of a name. The SDK reaches it by path: `tools/zn call gd.get_int 'Pouch.Bow.Content[0].Life'`, in a script
`game.gd.get_int(...)` ([game data](../sdk/gamedata.md)). The pouch's counts are game data too
(`Pouch.<Category>.Content[i].StockNum`).

The names come from the game's files. The game data list (`GameData/GameDataList.Product.*.byml` in the RomFS) has each
value's type and the murmur3 hash of its name, not the name; a struct lists its fields as two hashes each, the field's
name and its full path. `tools/gen/gdschema.py` hashes every word of the game's scripts, settings, main and catalogs:
a field is named when both of its hashes match, a root when one does and the word reads as a name. The schema it writes,
`data/game/gamedata.txt` (`make game-data`), is kept in git; `tools/zn.py install` copies it to
`<data>/zonai/gamedata.txt`, and the [reference](../reference/gamedata/README.md) and the typings come from it.

## Script nodes

The game's AI, logic and sequence scripts are made of node classes (`QueryGetPouchContentNumByActorName`); the SDK
runs them by name. `tools/gen/nodes.py` reads them all from main at install: each class's vtable (slot 17 its name,
24 its parameters' registration, 25 to 27 enter, update and leave, 15 its result, 34 a Query's or OneShot's run), its
size from its create function, and from the RomFS node definitions (`AI/NodeDefinition` and `Logic/NodeDefinition`)
its inputs' defaults and enum types.

A class is found by its shape, not its name: a vtable whose slot 5 is `ai_node_bind`, slot 17 a function returning a
name, slot 24 in code (6,987 in 1.4.3). Its kind is its name's when the name says it (`Query...`, `OneShot...`,
`Execute...`, `Seq...`), else its base enter's (slot 25, named in `data/names.txt`: `ai_query_on_enter`,
`ai_oneshot_on_enter`, `ai_trigger_on_enter`, `ai_hold_on_enter`, ...). That finds the ones spelled otherwise
(`OneshotIncreaseRupee`, `QueyMathVector3fGetDirection`) and the logic graphs' Trigger and Hold nodes; selectors and
modules (they drive child nodes) and the bases themselves are left out. `tools/zn classes <regex>` shows each class's
base, kind and call, or why it is left out: a new kind of node shows there first as an unknown base enter. The result is `<data>/zonai/nodes.txt`, and the repository's copy
`data/game/nodes.txt` (`make game-data`), which the [reference](../reference/nodes/README.md) comes from.

```sh
tools/zn nodes 'GameData(Int|Bool)$'                    # classes matching, with their parameters
tools/zn node QueryBSAGetActionVerbID ActionVerb=Run     # one run: its outputs
make game-data docs                                     # all of them: docs/reference/nodes
```

## Enums

The game's main holds the member lists of its enums as text (`Weapon`, `Bow`, `Arrow`, ...), without their type
names. `tools/gen/enums.py` names them:

- `data/enums.txt` names the ones the mods use by their first members: `enum PouchCategory Weapon Bow Arrow`;
- a node definition's input type names a list when its defaults fit that list alone;
- a field name the game loads near a list's use names it (`TargetActionVerb` names `ActionVerb`);
- game data enums come from the game data list (a member's value is the murmur3 of its name).

`make enums` writes `include/zonai/game_enums.h` (`POUCH_CATEGORY_BOW`, `GD_HASH_NAME`,
`GD_SIZE_POUCH_BOW_CONTENT`: the hashes and sizes listed in `data/enums.txt`); `tools/zn.py install` writes every
named enum to `<data>/zonai/enums.txt` for scripts (`game.enum`) and the socket (`tools/zn enums PouchCategory`, an
enum argument by member name); `make docs` writes [their page](../reference/enums.md) from `data/game/enums.txt`.

## The game's files

`tools/zn romfs` reads the game's RomFS inside the app, without unpacking it: its zstd packs and BYML files. A path
without `/` is an actor's pack.

```sh
tools/zn romfs ls 'GameDataList|aidefn'                          # paths matching
tools/zn romfs members Item_Fruit_E                              # an actor pack's files, with their sizes
tools/zn romfs dump Item_Fruit_E 'AttachmentParam/Item_Fruit_E'  # its BYML members as JSON
tools/zn romfs msg '^Item_Enemy_18_Name$'                        # messages by label or text
```

```text
ActorMsg/PouchContent.msbt: Item_Enemy_18_Name = Keese Wing
```

`grep` finds the files holding some text, `get` writes a file's bytes out, and `icons` decodes UI icons into PNGs
([the tools](tools.md#romfspy)).
