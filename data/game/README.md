# data/game: the game's own lists

Made from Tears of the Kingdom 1.4.3 (a copy of the game app: its main and RomFS) by `make game-data APP=<app>`
(`tools/gen/game.py`, Python 3.14, about a minute), kept in git so the references and typings need no game. Not edited
by hand: a second run writes the same files. `make docs` makes [the references](../../docs/README.md) and
`types/game.d.ts` from them.

| File | What it is | Made by |
| --- | --- | --- |
| `nodes.txt` | every script node class: `N <name> <kind> ...` and its parameters `P <name> <type> <dir> <offset> [default]` | `tools/gen/nodes.py` |
| `enums.txt` | every enum with a name (`E <name> <member>=<value> ...`) and game data's enums by hash (`G <hash> <member> ...`) | `tools/gen/enums.py data` |
| `gamedata.txt` | game data's schema: `<kind> <path> [size]`, structs' fields as `<path>.<field>` | `tools/gen/gdschema.py` |
| `actors.txt` | every actor: `<actor> <category> <class>` | `tools/gen/catalogs.py` |
| `items.txt` | what the pouch holds: `<item> <pouch category> <use> <English name>`, in the pouch's order | `tools/gen/catalogs.py` |
| `messages.txt` | every message file and label (`<file> <label>`), without their texts | `tools/gen/catalogs.py` |
| `locations.txt` | the world's named places: `<location> <category>` | `tools/gen/catalogs.py` |
| `events.txt` | every named event: `<event> <kind> <flowchart> <entry> [resident]` | `tools/gen/catalogs.py` |
| `animations.txt` | every animation sequence's commands: `<sequence> <command>` (the names `ASCommand` takes) | `tools/gen/catalogs.py` (`tools/re/romfs.py`'s `asb_commands`) |
| `screens.txt` | the UI's screens: `<screen> <class>` | `tools/gen/catalogs.py` |
| `rumbles.txt` | the controller's rumble patterns: `<rumble> <file> <gain>` | `tools/gen/catalogs.py` |
| `challenges.txt` | the quests: `<challenge> <asked by> <where> <step> ...` | `tools/gen/catalogs.py` |
| `durability.txt` | each weapon's, bow's and shield's durability new (its LifeParameters' MaxLife): `<item> <hits>` | `tools/gen/catalogs.py` |
| `sheaths.txt` | each weapon's and bow's scabbards and quivers: the actors of category Sheath its WeaponParam or BowParam names, its parents' too (SheathName, ReplaceSheathName, ReplaceSheathNameBindZ, QuiverName): `<item> <sheath> ...` | `tools/gen/catalogs.py` |
| `food.txt` | what eating or drinking an item from the pause menu gives: `<item> <quarter hearts> <use> <effect> <level> <seconds>` (a dish's are its own) | `tools/gen/catalogs.py` |
| `tips.txt` | the loading screen's tips: `<tip> <shown when>` | `tools/gen/catalogs.py` |
| `event_actions.txt` | what the event flowcharts' actors do and ask: `<actor> <action\|query> <name> <uses> <param>:<type> ...` | `tools/gen/catalogs.py` (`tools/re/romfs.py`'s `Evfl`) |
