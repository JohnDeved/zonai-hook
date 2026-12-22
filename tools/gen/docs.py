#!/usr/bin/env python3
"""The scripts' typings: game.d.ts, from the sources and the game's lists (data/game by default).

tools/gen/docs.py --dts <dir> [--nodes <nodes.txt>] [--enums <enums.txt>] [--gamedata <gamedata.txt>]
  <dir>/game.d.ts (src/scripts/game.base.d.ts, then natives.def, events.def, the game's enums, nodes, game data and
  catalogs) and a tsconfig.json, so an editor (VS Code) completes and checks the scripts there (zn.py install:
  <data>/zonai/scripts). make docs writes the repository's own, types/game.d.ts (reference.py, with the other pages).
"""

from __future__ import annotations

import argparse
import json
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import gamedocs
import gdts

ROOT = Path(__file__).resolve().parents[2]
GAME = ROOT / "data/game"  # the game's lists (kept in git; tools/gen/game.py)
NODES, ENUMS, GAMEDATA = GAME / "nodes.txt", GAME / "enums.txt", GAME / "gamedata.txt"
TS_IN = {"i": "number", "f": "number", "d": "number", "s": "string", "p": "Actor", "u": "number", "v": "Vec3"}
TS_OUT = {
    "I": "number",
    "U": "number",
    "F": "number",
    "D": "number",
    "V": "Vec3",
    "S": "string",
    "L": "string",
    "T": "string",
}
TS_RETURN = {"i": "number", "p": "number", "v": "void"}
GD_TYPES = {  # a gd native's path: the game data names of these types (the game data list's)
    "int": ("Int", "UInt", "IntArray"),
    "bool": ("Bool", "BoolExp", "BoolArray"),
    "float": ("Float", "FloatArray"),
    "string": ("String16", "String32", "String64", "String64Array"),
    "enum": ("Enum", "EnumArray"),
    "vec3": ("Vector3", "Vector3Array"),
}
BASE_DTS = ROOT / "src/scripts/game.base.d.ts"
EVENT = re.compile(
    r'EVENT\((\w+),\s*("(?:[^"\\]|\\.)*"),\s*("(?:[^"\\]|\\.)*"),\s*("(?:[^"\\]|\\.)*"),\s*((?:"(?:[^"\\]|\\.)*"\s*)+)\)'
)
BASE_TSCONFIG = ROOT / "src/scripts/tsconfig.base.json"  # the compiler options (the repo's folders extend it)
NATIVE = re.compile(
    r'NATIVE\((\w+), (\w+), ([^,]+), \(([^)]*)\),\s*"([^"]*)",\s*((?:"(?:[^"\\]|\\.)*"\s*)+)\)', re.DOTALL
)
SIG_PART = re.compile(r"\{\w+\}|.")  # a letter, or {Type}: an enum's int (its member names too)
LETTERS = {
    "i": "int",
    "f": "float",
    "s": "string",
    "p": "actor (a pointer; the socket and JavaScript take `player`)",
    "I": "int out",
    "F": "float out",
    "V": "float[3] out",
    "S": "char[64] out",
    "L": "char[256] out",
    "T": "char[4096] out",
    "v": "nothing",
}


def letter(part: str) -> str:
    """A parameter's signature letter in words ({Type}: an enum; v: a vec3 in, as a parameter)."""
    if part.startswith("{"):
        return f"{part[1:-1]} (a member's name, or its int)"
    return "float[3] (x,y,z; [x, y, z] in JavaScript)" if part == "v" else LETTERS.get(part, part)


def natives_md() -> str:
    """Every native: its C signature, its call from the socket and JavaScript, its description."""
    text = (ROOT / "include/zonai/natives.def").read_text(encoding="utf-8")
    rows = [
        "# The SDK's natives",
        "",
        "From `include/zonai/natives.def` (C: `sdk->area_name(...)`; socket: `tools/zn call",
        "area.name ...`; JavaScript: `game.area.name(...)`).",
        "",
    ]
    for area, name, ret, params, sig, doc in NATIVE.findall(text):
        description = "".join(re.findall(r'"((?:[^"\\]|\\.)*)"', doc)).replace('\\"', '"')
        arguments = ", ".join(letter(c) for c in SIG_PART.findall(sig.split(":", 1)[1])) or "none"
        rows += [
            f"## {area}.{name}",
            "",
            f"`{ret.strip()} {area}_{name}({params})`: {description}.",
            "",
            f"Arguments: {arguments}; returns {LETTERS.get(sig[0], sig[0])}.",
            "",
        ]
    return "\n".join(rows)


# ---- the scripts' typings ----
def quoted(names: list[str]) -> str:
    """A TypeScript union of string literals (never for none)."""
    return " | ".join(f'"{n}"' for n in names) or "never"


def read_enums(path: Path) -> dict[str, list[tuple[str, int]]]:
    """The installed enums.txt's named enums."""
    out: dict[str, list[tuple[str, int]]] = {}
    for line in path.read_text(encoding="utf-8").splitlines() if path.is_file() else ():
        f = line.split()
        if f and f[0] == "E":
            out[f[1]] = [(m.split("=")[0], int(m.split("=")[1])) for m in f[2:] if "=" in m]
    return out


def enums_ts(enums: dict[str, list[tuple[str, int]]]) -> list[str]:
    """Each enum's member names (type <Name>Member) and game.enum's object (interface Enums)."""
    rows = [f"type {name}Member = {quoted([m for m, _ in members])};" for name, members in enums.items()]
    rows.append("interface Enums {")
    for name, members in enums.items():
        rows.append(f"  readonly {name}: {{ {' '.join(f'readonly {m}: {v};' for m, v in members)} }};")
    rows += [
        "  /** the member of an enum with this value */",
        "  name(type: keyof Enums, value: number): string | undefined;",
    ]
    return [*rows, "}"]


def gd_ts(gamedata: Path) -> list[str]:
    """The game data's top-level values by the gd natives' types (a struct's fields: game.data; another path: any)."""
    by_type: dict[str, list[str]] = {}
    lines = gamedata.read_text(encoding="utf-8").splitlines() if gamedata.is_file() else []
    structs = {f[1] for f in (ln.split() for ln in lines) if len(f) > 1 and f[0] == "Struct"}
    for line in lines:
        f = line.split()
        if len(f) > 1 and f[0] != "Struct" and f[1].rsplit(".", 1)[0] not in structs:
            by_type.setdefault(f[0], []).append(f[1])
    return [
        f"type Gd{t.capitalize()} = {quoted(sorted({n for k in kinds for n in by_type.get(k, [])}))} | AnyString;"
        for t, kinds in GD_TYPES.items()
    ]


NAMED = {  # (area, parameter): the catalog its literal names are checked against (Named<T, U>)
    ("pouch", "item"): "ItemName",
    ("actor", "name"): "ActorName",
    ("msg", "file"): "MsgFile",
    ("icon", "base"): "ActorName",
    ("icon", "overlay"): "ActorName",
    ("enums", "type"): "EnumName",
}


def ts_param(part: str, area: str, name: str, cname: str, enums: dict[str, list[tuple[str, int]]]) -> str:
    """A native's parameter's TypeScript type."""
    if (area, cname) in NAMED:
        return f"Named<{cname.capitalize()}, {NAMED[area, cname]}>"
    if part.startswith("{"):
        t = part[1:-1]
        return f"{t}Member | number" if t in enums else "string | number"
    if area == "gd" and cname == "path":
        kind = next((t for t in GD_TYPES if t in name), "")
        return f"Gd{kind.capitalize()}" if kind else "string"
    return TS_IN.get(part, "unknown")


def native_ts(native: tuple[str, ...], enums: dict[str, list[tuple[str, int]]]) -> str:
    """A native as a TypeScript method (an out: the result, undefined when the native says 0)."""
    area, name, _ret, params, sig, doc = native
    description = "".join(re.findall(r'"((?:[^"\\]|\\.)*)"', doc)).replace('\\"', '"').replace("*/", "* /")
    cnames = [re.findall(r"\w+", p)[-1] for p in params.split(",") if re.findall(r"\w+", p)]
    parts = SIG_PART.findall(sig.split(":", 1)[1])
    ins = [
        f"{cname}: {ts_param(part, area, name, cname, enums)}"
        for part, cname in zip(parts, cnames)
        if part not in TS_OUT
    ]
    outs = [(cname, TS_OUT[part]) for part, cname in zip(parts, cnames) if part in TS_OUT]
    if len(outs) > 1:  # an object by the outs' names
        result = "{ " + "; ".join(f"{cname}: {t}" for cname, t in outs) + " } | undefined"
    else:
        result = f"{outs[0][1]} | undefined" if outs else TS_RETURN.get(sig[0], "number")
    generic, ins = generics(area, name, [c for p, c in zip(parts, cnames) if p not in TS_OUT], ins)
    return f"    /** {description} */\n    {name}{generic}({', '.join(ins)}): {result};"


def generics(area: str, name: str, cnames: list[str], ins: list[str]) -> tuple[str, list[str]]:
    """A native's type parameters: one per parameter checked against a catalog; gd.set_enum's path and its members."""
    if (area, name) == ("gd", "set_enum"):  # a named value's members
        return "<P extends GdEnum>", ["path: P", "member: P extends keyof GdEnumMembers ? GdEnumMembers[P] : string"]
    named = [c for c in cnames if (area, c) in NAMED]
    types = ", ".join(f"{c.capitalize()} extends {NAMED[area, c]} | AnyString" for c in named)
    return (f"<{types}>" if named else ""), ins


NODE_IN = {
    "bool": "boolean | number",
    "int": "number",
    "float": "number",
    "string": "string",
    "vec3": "Vec3",
    "ptr": "number",
}
NODE_OUT = {"bool": "boolean", "int": "number", "float": "number", "string": "string", "vec3": "Vec3", "ptr": "number"}
NODE_CALLS = {  # a namespace (a call without its short name): its interface
    "query": "QueryCalls",
    "oneshot": "OneShotCalls",
    "execute": "ExecuteCalls",
    "trigger": "TriggerCalls",
    "hold": "HoldCalls",
    "seq.query": "SeqQueryCalls",
    "seq.oneshot": "SeqOneShotCalls",
    "seq.execute": "SeqExecuteCalls",
}
NODE_NAMES = {  # a string input by its name: the catalog it names (completed; any other string passes)
    **dict.fromkeys(("EventName",), "EventName"),
    **dict.fromkeys(
        ("ActorName", "TargetActorName", "ShootActorName", "ShootableActorName", "AnchorActorName"), "ActorName"
    ),
    **dict.fromkeys(("ASCommand", "ASName", "ASKeyName"), "ASName"),
    **dict.fromkeys(("ScreenName",), "ScreenName"),
    **dict.fromkeys(("ChallengeName",), "ChallengeName"),
    **dict.fromkeys(("StepName", "ChallengeStep"), "ChallengeStep"),
    **dict.fromkeys(("MessageId", "MessageID"), "MessageId"),
    **dict.fromkeys(("GameDataName",), "GdInt | GdBool | GdFloat | GdString | GdEnum"),
    **dict.fromkeys(("GameDataNameInt",), "GdInt"),
    **dict.fromkeys(("GameDataNameBool",), "GdBool"),
}
OVER_FRAMES = {"Execute", "Hold"}  # started: game.node.start, game.execute / game.hold; the rest run once


STRICT_NAMES = {"EventName", "ActorName", "ASName", "ScreenName", "ChallengeName", "ChallengeStep", "MessageId"}


def node_io(
    n: gamedocs.Node, enums: dict[str, list[tuple[str, int]]], generics: list[str] | None = None
) -> tuple[list[str], list[str]]:
    """A node's inputs (optional) and outputs as TypeScript fields (a name the class has twice: its first).

    With generics: an input naming a catalog (STRICT_NAMES) checks a literal against it (Named<T, U>, its T added).
    """
    ins, outs, seen = [], [], set()
    for p in n.params:
        if p.name in seen or p.type not in NODE_OUT or (n.kind == "Trigger" and p.name == "IsDrive"):
            continue
        seen.add(p.name)
        if p.dir == "out":
            outs.append(f"{p.name}: {NODE_OUT[p.type]}")
        else:
            t = f"{p.enum}Member | number" if p.enum in enums else NODE_IN[p.type]
            named = NODE_NAMES.get(p.name, "") if p.type == "string" else ""
            if generics is not None and named in STRICT_NAMES:
                generics.append(f"T{len(generics)} extends {named} | AnyString")
                t = f"Named<T{len(generics) - 1}, {named}>"
            elif named:
                t = f"{named} | AnyString"
            ins.append(f"{p.name}?: {t}")
    return ins, outs


def fields(rows: list[str]) -> str:
    """An object type of these fields: { a: T; b: U }, or {}."""
    return f"{{ {'; '.join(rows)} }}" if rows else "{}"


def node_doc(n: gamedocs.Node, big: set[str]) -> str:
    """A node's JSDoc: its kind, owner, parameters' defaults, its reference page."""
    owner = ", reads its owner" if n.context else ""
    defaults = [f"{p.name} = {p.default}" for p in n.params if p.default and p.dir != "out"]
    page = gamedocs.node_page_of(n, big)
    extra = f"; defaults {', '.join(defaults)}" if defaults else ""
    return f"/** {n.kind} {n.name}{owner}{extra} (docs/reference/nodes/{page}.md) */"


def nodes_ts(nodes: Path, enums: dict[str, list[tuple[str, int]]]) -> list[str]:
    """The nodes the SDK runs, by full name and in their kinds' namespaces.

    By full name: game.node's OneShotNodes and ExecuteNodes (each {in, out}); in the namespaces: game.query.<Name>'s
    QueryCalls and the rest.
    """
    found = gamedocs.read_nodes(nodes) if nodes.is_file() else []
    count: dict[str, int] = {}
    for n in found:
        count[n.family] = count.get(n.family, 0) + 1
    big = {f for f, c in count.items() if c >= gamedocs.FAMILY_PAGE}
    by_name: dict[str, list[str]] = {"OneShot": [], "Execute": []}
    calls: dict[str, list[str]] = {name: [] for name in NODE_CALLS.values()}
    for n in found:
        if n.refusal():
            continue
        ins, outs = node_io(n, enums)
        kind = "Execute" if n.kind in OVER_FRAMES else "OneShot"
        by_name[kind].append(f"  {n.name}: {{ in: {fields(ins)}; out: {fields(outs)} }};")
        generics: list[str] = []
        ins, _ = node_io(n, enums, generics)
        typeparams = f"<{', '.join(generics)}>" if generics else ""
        result = f'Running<"{n.name}">' if kind == "Execute" else fields([*outs, "ok: boolean"])
        calls[NODE_CALLS[n.namespace]] += [
            f"  {node_doc(n, big)}",
            f"  {n.short}{typeparams}(params?: {fields(ins)}, owner?: Actor): {result};",
        ]
    rows = []
    for kind, entries in by_name.items():
        rows += [f"interface {kind}Nodes {{", *entries, "}"]
    for name, entries in calls.items():
        rows += [f"interface {name} {{", *entries, "}"]
    return rows


def unquote(s: str) -> str:
    """C string literals as their text."""
    return "".join(p.encode().decode("unicode_escape") for p in re.findall(r'"((?:[^"\\]|\\.)*)"', s))


def events() -> list[tuple[str, str, str, str, str]]:
    """include/zonai/events.def: (name, C data, TypeScript handler, thread, what)."""
    found = EVENT.findall((ROOT / "include/zonai/events.def").read_text(encoding="utf-8"))
    return [(m[0], unquote(m[1]), unquote(m[2]), unquote(m[3]), unquote(m[4])) for m in found]


def events_ts() -> list[str]:
    """The SDK's events for game.on (merged into the base file's Events)."""
    return ["interface Events {", *(f"  /** {w} ({t}) */\n  {n}: {ts};" for n, _c, ts, t, w in events()), "}"]


GAME_H = ROOT / "include/zonai/game.h"
ANSWERS = [ROOT / "include/zonai/sdk.h", ROOT / "include/zonai/entity_feed.h"]  # what natives take and answer, named
ANSWER = re.compile(r"SDK_MAP_|SDK_ICON_|SPAWN_STATE_")
OFFSET = re.compile(r"^\s*([A-Z][A-Z0-9_]+)\s*=\s*([^,]+?),?\s*(?:/\*\s*(.*?)\s*\*/)?\s*$")


def offsets() -> list[tuple[str, str]]:
    """game.h's named offsets and constants (its anonymous enums), and the natives' (sdk.h): (name, what it is)."""
    answers = [c for h in ANSWERS for c in constants(h) if ANSWER.match(c[0])]
    return [*constants(GAME_H), *answers]


def constants(header: Path) -> list[tuple[str, str]]:
    """A header's anonymous enums' members: (name, what it is)."""
    out: list[tuple[str, str]] = []
    lines = header.read_text(encoding="utf-8").splitlines()
    inside = False
    for i, line in enumerate(lines):
        if line.startswith("enum {"):
            inside = True
        elif line.startswith("};"):
            inside = False
        elif inside and (m := OFFSET.match(line if not line.rstrip().endswith("=") else line + lines[i + 1])):
            out.append((m[1], re.sub(r"\s+", " ", m[3] or "")))
    return out


def offsets_inc() -> str:
    """src/scripts/game_offsets.inc: game.h's and the natives' names for scripts (game.offsets); the compiler checks each one."""
    rows = [f'{{"{n}", {n}}},' for n, _ in offsets()]
    return (
        "/* Made by tools/gen/docs.py from include/zonai/game.h, sdk.h and entity_feed.h (make docs): game.offsets in scripts. */\n"
        + "\n".join(rows)
        + "\n"
    )


ZONAI_H = ROOT / "include/zonai/zonai.h"
INPUT_NAME = re.compile(r"^\s*ZN_(BUTTON|KEY)_(\w+)\s*=")


GD_EXTRA = [  # the prelude's gd.fake: a number or a boolean too
    "    fake(path: string, value: string | number | boolean): number;",
]
MEM_EXTRA = [  # game.mem beside the natives (src/scripts/reach.m)
    "    /** signed: undefined where nothing can be read */",
    "    i8(address: number): number | undefined;",
    "    i16(address: number): number | undefined;",
    "    i32(address: number): number | undefined;",
    "    i64(address: number): number | undefined;",
    "    /** the C string a pointer at ptrAt leads to (most bytes, 256) */",
    "    cstr(ptrAt: number, most?: number): string | undefined;",
    "    vec3(address: number): Vec3 | undefined;",
    "    set_vec3(address: number, v: Vec3): boolean;",
    "    /** n bytes (64 KB at most) */",
    "    read(address: number, n: number): Uint8Array | undefined;",
    "    write(address: number, bytes: ArrayLike<number>): boolean;",
]


def inputs() -> dict[str, list[str]]:
    """zonai.h's button bits and Mac key codes: their names without ZN_BUTTON_ / ZN_KEY_."""
    out: dict[str, list[str]] = {"BUTTON": [], "KEY": []}
    for line in ZONAI_H.read_text(encoding="utf-8").splitlines():
        if m := INPUT_NAME.match(line):
            out[m[1]].append(m[2])
    return out


def inputs_inc() -> str:
    """src/scripts/zonai_inputs.inc: zonai.h's buttons and keys for scripts (game.buttons, game.keys)."""
    names = inputs()
    rows = [f"BUTTON({n})" for n in names["BUTTON"]] + [f"KEY({n})" for n in names["KEY"]]
    return (
        "/* Made by tools/gen/docs.py from include/zonai/zonai.h (make docs): game.buttons, game.keys in scripts. */\n"
        + "\n".join(rows)
        + "\n"
    )


def inputs_ts() -> list[str]:
    """game.buttons' and game.keys' typings."""
    names = inputs()
    return [
        "/** zonai.h's controller buttons: game.pad.read()'s held and pressed bits, game.pad.holdBack's */",
        "interface GameButtons {",
        *(f"  readonly {n}: number;" for n in names["BUTTON"]),
        "}",
        "/** zonai.h's Mac key codes: game.on(\"key\")'s */",
        "interface GameKeys {",
        *(f"  readonly {n}: number;" for n in names["KEY"]),
        "}",
    ]


def offsets_ts() -> list[str]:
    """game.offsets' typings: each name with game.h's comment."""
    rows = [
        "/** game.h's named offsets and constants (docs/c/game-objects.md), and what natives take and answer (sdk.h) */",
        "interface GameOffsets {",
    ]
    for name, what in offsets():
        rows += [f"  /** {what} */" if what else "", f"  readonly {name}: number;"]
    return [r for r in rows if r] + ["}"]


def catalog(name: str, field: int = 0) -> list[str]:
    """A data/game catalog's names (its lines' first word)."""
    path = GAME / name
    lines = path.read_text(encoding="utf-8").splitlines() if path.is_file() else []
    return sorted({ln.split(" ")[field] for ln in lines if ln})


def food_ts() -> str:
    """examples/scripts/lib/food.ts: data/game/food.txt as a module scripts import (what eating an item gives)."""
    path = GAME / "food.txt"
    rows = [ln.split(" ") for ln in path.read_text(encoding="utf-8").splitlines() if ln] if path.is_file() else []
    uses = sorted({r[2] for r in rows})
    return "\n".join(
        [
            "// Made by tools/gen/docs.py from data/game/food.txt (make docs): what eating or drinking an item",
            "// from the pause menu gives (docs/reference/food.md). A dish's (Item_Cook_*) are its own: pouch_eaten",
            "// has them.",
            "",
            "/** how the item is taken: eaten (a material, a dish, a skewer...) or drunk */",
            f"export type FoodUse = {quoted(uses)};",
            '/** its recovery (quarter hearts), use, effect (the game\'s CureEffectType, "None"), level, seconds */',
            "export type Food = readonly [life: number, use: FoodUse, effect: string, level: number, time: number];",
            "",
            "export const FOOD: { readonly [item in FoodName]: Food } = {",
            *(f'  {r[0]}: [{r[1]}, "{r[2]}", "{r[3]}", {r[4]}, {r[5]}],' for r in rows),
            "};",
            "",
        ]
    )


def challenge_steps() -> list[str]:
    """Every challenge step's name."""
    path = GAME / "challenges.txt"
    lines = path.read_text(encoding="utf-8").splitlines() if path.is_file() else []
    return sorted({step for ln in lines for step in ln.split(" ")[3:]})


def catalogs_ts() -> list[str]:
    """The catalogs' names as types: actors, items (and by category), message files, locations, places."""
    items: dict[str, list[str]] = {}
    for line in (GAME / "items.txt").read_text(encoding="utf-8").splitlines() if (GAME / "items.txt").is_file() else ():
        f = line.split(" ")
        items.setdefault(f[1], []).append(f[0])
    names_txt = (ROOT / "data/names.txt").read_text(encoding="utf-8")
    places = sorted(set(re.findall(r"^main\+0x[0-9a-f]+ (\w+)", names_txt, re.MULTILINE)))
    return [
        "/** every actor's name (docs/reference/actors.md) */",
        f"type ActorName = {quoted(catalog('actors.txt'))};",
        "/** every pouch item's name (docs/reference/items.md) */",
        f"type ItemName = {quoted(catalog('items.txt'))};",
        "/** the game's named enums' names (game.enum's) */",
        "type EnumName = keyof Enums & string;",
        "/** a category's item names */",
        "interface ItemsOf {",
        *(f"  {cat}: {quoted(sorted(names))};" for cat, names in sorted(items.items()) if cat != "-"),
        "}",
        "/** a named event (docs/reference/events): game.event.request's */",
        f"type EventName = {quoted(catalog('events.txt'))};",
        "/** an animation command (docs/reference/animations): the nodes' ASCommand, ASName */",
        f"type ASName = {quoted(sorted(set(catalog('animations.txt', 1))))};",
        "/** an item the pause menu eats or drinks (docs/reference/food.md; lib/food.ts: what it gives) */",
        f"type FoodName = {quoted(catalog('food.txt'))};",
        "/** a UI screen (docs/reference/screens.md): the nodes' ScreenName */",
        f"type ScreenName = {quoted(catalog('screens.txt'))};",
        "/** a rumble pattern (docs/reference/rumbles.md) */",
        f"type RumbleName = {quoted(catalog('rumbles.txt'))};",
        "/** a challenge (docs/reference/challenges.md): the nodes' ChallengeName */",
        f"type ChallengeName = {quoted(catalog('challenges.txt'))};",
        "/** a challenge's step (docs/reference/challenges.md): the nodes' StepName */",
        f"type ChallengeStep = {quoted(challenge_steps())};",
        "/** a message by its file and label (docs/reference/messages): the nodes' MessageId */",
        "type MessageId = `${MsgFile}:${string}`;",
        "/** a message file (docs/reference/messages) */",
        f"type MsgFile = {quoted(catalog('messages.txt'))};",
        "/** a named place in the world */",
        f"type LocationName = {quoted(catalog('locations.txt'))};",
        "/** a named place in the game's code (data/names.txt): game.patch's, game.sym's */",
        f"type Place = {quoted(places)};",
    ]


MAP_EXTRA = [
    "    /** the script's own markers and routes on the maps (one a name): map.overlay_set for scripts, gone with it */",
    "    overlay(name?: string): MapOverlay;",
    "    /** a map icon at a place in the world, with its height: each option is off unless it is asked for */",
    "    icon_add(owner: string, at: Vec3, options?: MapIconOptions): number;",
    "    /** a map icon moved with its height ([x, y, z]; y NaN: not known) on a layer */",
    "    icon_move(id: number, at: Vec3, layer: number): number;",
]


def dts(nodes: Path, enums_path: Path, gamedata: Path) -> str:
    """game.d.ts."""
    enums = read_enums(enums_path)
    if "PouchCategory" not in enums:
        enums["PouchCategory"] = []
    areas: dict[str, list[str]] = {}
    for native in NATIVE.findall((ROOT / "include/zonai/natives.def").read_text(encoding="utf-8")):
        if native[0] != "node":
            areas.setdefault(native[0], []).append(native_ts(native, enums))
    rows = [
        BASE_DTS.read_text(encoding="utf-8").rstrip("\n"),
        "// ---- generated (tools/gen/docs.py --dts: natives.def, the game's enums, nodes and game data names) ----",
        *enums_ts(enums),
        *gd_ts(gamedata),
        *gdts.gamedata_ts(gamedata, gamedocs.read_enums(enums_path)[1] if enums_path.is_file() else {}),
        *nodes_ts(nodes, enums),
        *catalogs_ts(),
        *events_ts(),
        *offsets_ts(),
        *inputs_ts(),
        "interface Game {",
    ]
    for area, methods in areas.items():
        extra = (
            [
                "    /** the pouch's items: [{index, name, count, effect?, value?}] */",
                "    items(category: PouchCategoryMember | number): PouchItem[];",
            ]
            if area == "pouch"
            else MEM_EXTRA
            if area == "mem"
            else GD_EXTRA
            if area == "gd"
            else MAP_EXTRA
            if area == "map"
            else []
        )
        rows += [f"  {area}: {{", *methods, *extra, "  };"]
    rows.append("}")
    return "\n".join(rows) + "\n"


def main() -> None:
    """The command line."""
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--nodes", type=Path, default=NODES)
    ap.add_argument("--enums", type=Path, default=ENUMS)
    ap.add_argument("--gamedata", type=Path, default=GAMEDATA)
    ap.add_argument("--dts", type=Path, required=True, help="the scripts' folder: game.d.ts and tsconfig.json there")
    a = ap.parse_args()
    a.dts.mkdir(parents=True, exist_ok=True)
    (a.dts / "game.d.ts").write_text(dts(a.nodes, a.enums, a.gamedata), encoding="utf-8")
    tsconfig = {**json.loads(BASE_TSCONFIG.read_text(encoding="utf-8")), "include": ["*.ts", "*.js", "lib/**/*"]}
    (a.dts / "tsconfig.json").write_text(json.dumps(tsconfig, indent=2) + "\n", encoding="utf-8")
    (a.dts / "jsconfig.json").unlink(missing_ok=True)  # before TypeScript: tsconfig.json covers .js files too
    print(f"game.d.ts, tsconfig.json -> {a.dts}")


if __name__ == "__main__":
    main()
