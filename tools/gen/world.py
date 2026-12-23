#!/usr/bin/env python3.14
"""rails.txt, places.txt and finds.txt from the installed game's files, for the SDK's rail, place and item natives
(Python 3.14).

  python3.14 tools/gen/world.py <folder> [--romfs <the app's romfs folder>]

zn.py install, its sessions and make reload run it (tools/zonai/world.py): nobody has to, but for a folder of a kit.

rails.txt    the rails the map's records name (what a dragon, a patrol or a trolley follows): "R <id> <0|1 closed> <actor>
             ..." (the records' actors), then a line a point, "x y z", or "x y z x0 y0 z0 x1 y1 z1" where the game
             gives the point the two handles of a curve (Control0 before it, Control1 after it)
places.txt   the world's named places, tab-separated: "<location> <category> <x> <y> <z> <English name>", a line for each
             marker the map files have of it, or for its area where they have none
finds.txt    where the map files put a thing the pouch holds, and what an armor piece becomes: "I <item> <chest|sale> <x> <y>
             <z> <layer> <price> <access> <quest>" (in a chest; or on a stand that is for sale, its price in rupees, else 0),
             "R <item> <item> ..." (a piece as found, then each upgrade) and "Q <quest> <who> <x> <y> <z> <layer>" (where the one
             who gives a quest stands: only when they have a single place within 150 m of the quest's own location, so that
             the map files and the quest's entry agree). Not in them: what people hand
             over, enemies drop or shops keep.
             <access> is only what the files prove of a place: open (for sale, always there), quest (there by a flag of
             <quest>'s), gated (there by another flag), else unknown: a chest that is always there may still lie behind a
             puzzle, a fight or a locked door, and nothing in its record says so

The installed game's data: made on the player's own Mac, not kept in git.
"""

from __future__ import annotations

import argparse
import math
import re
import sys
from collections import defaultdict
from pathlib import Path
from typing import TYPE_CHECKING, Any

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "re"))
import romfs
from catalogs import CHALLENGES, ITEMS, LOCATIONS, messages, table
from catalogs import quests as quest_lines

if TYPE_CHECKING:
    from collections.abc import Iterator

FILES = re.compile(r"Banc/(MainField|MinusField)/.*\.bcett\.byml\.zs")
KINDS = ("LocationMarker", "LocationArea")  # a place's marker before its area
SKY, SURFACE, DEPTHS = 0, 1, 2
GIVER_WITHIN = 150  # metres from the quest's own location
DEPTHS_BELOW = -150  # metres: a chasm's own files hold both


def dicts(value: object) -> Iterator[dict[str, Any]]:
    """The dictionaries of a list."""
    if isinstance(value, list):
        yield from (v for v in value if isinstance(v, dict))


def numbers(value: object) -> str | None:
    """A vec3 as text, or None."""
    if not isinstance(value, list) or len(value) != 3:  # noqa: PLR2004
        return None
    if not all(isinstance(v, (int, float)) for v in value):
        return None
    return " ".join(f"{v:.3f}".rstrip("0").rstrip(".") for v in value)  # (a millimetre)


def point(p: dict[str, Any]) -> str | None:
    """A rail's point as its line."""
    at, before, after = (numbers(p.get(k)) for k in ("Translate", "Control0", "Control1"))
    return f"{at} {before} {after}" if at and before and after else at


def layer(path: str, y: float) -> int:
    """The map layer of a record: its file's folder says it, or the height."""
    if path.startswith("Banc/MinusField/") or y < DEPTHS_BELOW:
        return DEPTHS
    return SKY if path.startswith("Banc/MainField/Sky/") else SURFACE


def item_name(value: object) -> str:
    """An item's actor name out of a reference to it ("Work/Actor/Armor_007_Head.engine__actor__ActorParam.gyml")."""
    return re.sub(r"\..*$", "", str(value or "").rsplit("/", 1)[-1])


def access(actor: dict[str, Any], quests: dict[str, tuple[str, str]], *, sale: bool) -> str:
    """What the files prove of how a place is had: "<access> <quest or ->"."""
    presence = actor.get("Presence")
    if not isinstance(presence, dict):
        return "open -" if sale else "unknown -"
    flag = str(presence.get("FlagName", ""))
    quest = max((q for q in quests if flag.startswith(f"{q}_")), key=len, default="")
    return f"quest {quest}" if quest else "gated -"


def finds(path: str, actor: dict[str, Any], prices: dict[str, int], quests: dict[str, tuple[str, str]]) -> str | None:
    """A record as a line of finds.txt: a chest's thing, or a stand's that is for sale."""
    dynamic, at = actor.get("Dynamic"), numbers(actor.get("Translate"))
    if not isinstance(dynamic, dict) or not at:
        return None
    inside, worn = item_name(dynamic.get("Drop__DropActor")), item_name(dynamic.get("EquipArmorName1"))
    sale = any(link.get("Name") == "ForSale" for link in dicts(actor.get("Links")))
    item, how = (worn, "sale") if worn in prices and sale else (inside, "chest")
    if item not in prices:
        return None
    price = prices[item] if how == "sale" else 0
    reach = access(actor, quests, sale=how == "sale")
    return f"I {item} {how} {at} {layer(path, float(at.split()[1]))} {price} {reach}"


def quest_givers(rom: romfs.Rom) -> dict[str, tuple[str, str]]:
    """Each quest: the actor who gives it and its location ("" for none)."""
    out = {item_name(r.get("__RowId")): (item_name(r.get("RequestActor")), item_name(r.get("RequestLocation")))
        for r in table(rom, CHALLENGES)}
    return out


def ranks(items: list[dict[str, Any]]) -> list[str]:
    """The armor's lines: a piece as found, then what each upgrade makes of it."""
    then = {str(r.get("__RowId")): item_name(r.get("ArmorNextRankActor")) for r in items}
    upgraded = set(then.values())
    out = []
    for name in sorted(n for n in then if n.startswith("Armor_") and n not in upgraded):
        line = [name]
        while (after := then.get(line[-1])) and after not in line:
            line.append(after)
        out.append(f"R {' '.join(line)}")
    return out


def read(
    rom: romfs.Rom, prices: dict[str, int], quests: dict[str, tuple[str, str]]
) -> tuple[list[str], dict[str, dict[str, list[str]]], list[str]]:
    """rails.txt's lines; each location's positions by the kind of record that has them; what is to be found where."""
    rails: dict[int, tuple[bool, list[str]]] = {}
    users: dict[int, set[str]] = defaultdict(set)
    places: dict[str, dict[str, list[str]]] = defaultdict(lambda: defaultdict(list))
    found: set[str] = set()
    givers: dict[str, set[str]] = {who: set() for who, _ in quests.values() if who}
    for path in sorted(p for p in rom.files if FILES.fullmatch(p)):
        doc = romfs.Byml8(rom.read(path)).document()
        doc = doc if isinstance(doc, dict) else {}
        for r in dicts(doc.get("Rails")):
            points = [line for p in dicts(r.get("Points")) if (line := point(p))]
            if len(points) > 1 and "Hash" in r:
                rails[r["Hash"]] = (bool(r.get("IsClosed")), points)
        for a in dicts(doc.get("Actors")):
            actor = str(a.get("Gyaml", ""))
            if line := finds(path, a, prices, quests):
                found.add(line)
            if actor in givers and (stands := numbers(a.get("Translate"))):
                givers[actor].add(f"{stands} {layer(path, float(stands.split()[1]))}")
            for r in dicts(a.get("Rails")):
                users[r.get("Dst", 0)].add(actor)
            if actor in KINDS and (at := numbers(a.get("Translate"))):
                dynamic = a.get("Dynamic")
                name = str(dynamic.get("Location", "")) if isinstance(dynamic, dict) else ""
                places[re.sub(r"\..*$", "", name.rsplit("/", 1)[-1])][actor].append(at.replace(" ", "\t"))
    lines = []
    for rail in sorted(set(rails) & set(users)):
        closed, points = rails[rail]
        lines += [f"R {rail} {int(closed)} {' '.join(sorted(users[rail]))}", *points]
    return lines, places, [*sorted(found), *starts(quests, givers, places)]


def starts(
    quests: dict[str, tuple[str, str]], givers: dict[str, set[str]], places: dict[str, dict[str, list[str]]]
) -> list[str]:
    """The quests' lines: those whose giver has one place, and only one, by the quest's own location."""
    out = []
    for quest, (who, where) in quests.items():
        spots = [[float(v) for v in at.split("\t")] for kind in places.get(where, {}).values() for at in kind]
        near = [
            at
            for at in givers.get(who, ())
            for x, _, z, _ in [[float(v) for v in at.split()]]
            if any(math.hypot(x - s[0], z - s[2]) <= GIVER_WITHIN for s in spots)
        ]
        if len(near) == 1:
            out.append(f"Q {quest} {who} {near[0]}")
    return sorted(out)


def place_lines(rom: romfs.Rom, places: dict[str, dict[str, list[str]]]) -> list[str]:
    """places.txt's lines."""
    names = messages(rom).get("LocationMsg/Location", {})
    out = []
    for r in table(rom, LOCATIONS):
        name = re.sub(r"\..*$", "", str(r.get("__RowId", "")).rsplit("/", 1)[-1])
        at = next((places[name][k] for k in KINDS if places.get(name, {}).get(k)), [])
        english = " ".join(names.get(name, "").split())
        out += [f"{name}\t{r.get('Category') or '-'}\t{p}\t{english}" for p in at]
    return sorted(set(out))


def main() -> None:
    """The command line."""
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("out", type=Path, help="the folder")
    ap.add_argument("--romfs", type=Path, default=romfs.ROMFS, help="the app's romfs folder")
    a = ap.parse_args()
    out, rom = a.out, romfs.Rom(a.romfs)
    items = list(table(rom, ITEMS))
    prices = {str(r.get("__RowId")): int(r.get("BuyingPrice") or 0) for r in items}
    rails, places, found = read(rom, prices, quest_givers(rom))
    files = {
        "rails.txt": rails,
        "places.txt": place_lines(rom, places),
        "finds.txt": [*found, *ranks(items)],
        "quests.txt": quest_lines(rom, messages(rom)),
    }
    for name, lines in files.items():
        whole = out / (name + ".new")
        whole.write_text("".join(f"{line}\n" for line in lines), encoding="utf-8")
        whole.replace(out / name)
        print(f"{len(lines)} lines -> {out / name}")


if __name__ == "__main__":
    main()
