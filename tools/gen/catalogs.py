#!/usr/bin/env python3.14
"""The game's catalogs from the romfs: tools/gen/catalogs.py <out dir> (Python 3.14: romfs.py).

Writes, each sorted and one entry a line (data/game/, kept in git; make game-data):
  actors.txt     "<actor> <Category> <ClassName>"       every actor (RSDB ActorInfo)
  items.txt      "<item> <PouchCategory> <PouchUseType> <its English name>"  what the pouch holds (PouchActorInfo,
                 the name from ActorMsg/PouchContent)
  durability.txt "<item> <hits>"                         a weapon's, bow's or shield's durability, new (its
                 LifeParameters' MaxLife): mods/durability.c's most (a fused weapon has 25 more, DurabilityUp its value)
  sheaths.txt    "<item> <sheath> ..."                    the scabbards and quivers a weapon or bow names: each actor of
                 category Sheath its WeaponParam or BowParam names (its $parent's fields too: SheathName,
                 ReplaceSheathName, ReplaceSheathNameBindZ, QuiverName), its parents' fields first: the ones
                 mods/stowed_gear.c fades with their weapon (each found in the player's static equipment by its name)
  food.txt       "<item> <quarter hearts> <use> <effect> <level> <seconds>"   what eating or drinking an item from the
                 pause menu gives (PouchActorInfo: a material it can use, or a dish, whose own values are its place's)
  messages.txt   "<file> <label>"                         every message's file (msg.text's) and label, no text
  locations.txt  "<location> <Category>"                  the world's named places (RSDB Location)
  events.txt     "<event> <kind> <flowchart> <entry> [resident]"   every named event (RSDB EventSetting: its kind is its
                 component list's, "-" for no entry; resident: the global resident list's, always loaded)
  event_actions.txt  "<actor> <action|query> <name> <uses> [<param>:<type> ...]"   what the event flowcharts (the
                 current version of each) have their actors do and ask, how often, and with which parameters
  animations.txt "<sequence> <command>"                   every animation sequence's commands (AS/*.asb: the names
                 ASCommand and ASName take)
  screens.txt    "<screen> <class>"                       the UI's screens (RSDB UIScreen: ScreenName takes these)
  rumbles.txt    "<rumble> <file> <gain>"                 the controller's rumble patterns (RSDB RumbleCall)
  challenges.txt "<challenge> <requester> <location> <step> ..."   the quests (RSDB Challenge) and their steps
  tips.txt       "<tip> <when>"                           the loading screen's tips (RSDB LoadingTips), when each shows
"""

from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "re"))  # romfs.py
import romfs

ACTORS = r"RSDB/ActorInfo\.Product\.\d+\.rstbl\.byml\.zs"
ITEMS = r"RSDB/PouchActorInfo\.Product\.\d+\.rstbl\.byml\.zs"
LOCATIONS = r"RSDB/Location\.Product\.\d+\.rstbl\.byml\.zs"
MESSAGES = r"Mals/USen\.Product\.\d+\.sarc\.zs"  # US English: every language has the same files and labels
POUCH_NAMES = "ActorMsg/PouchContent.msbt"
EVENTS = r"RSDB/EventSetting\.Product\.\d+\.rstbl\.byml\.zs"
RESIDENT = "Event/ResidentEventList/Default.engine__event__ResidentEventList.bgyml"
RUMBLES = r"RSDB/RumbleCall\.Product\.\d+\.rstbl\.byml\.zs"
SCREENS = r"RSDB/UIScreen\.Product\.\d+\.rstbl\.byml\.zs"
CHALLENGES = r"RSDB/Challenge\.Product\.\d+\.rstbl\.byml\.zs"
TIPS = r"RSDB/LoadingTips\.Product\.\d+\.rstbl\.byml\.zs"
FLOW_VERSIONS = r"Event/EventFlow/EventFlowFileEntry\.Product\.\d+\.byml\.zs"


def table(rom: romfs.Rom, pattern: str) -> list[dict[str, romfs.Byml]]:
    """An RSDB table's rows (the first file matching)."""
    path = next(p for p in sorted(rom.files) if re.fullmatch(pattern, p))
    rows = romfs.Byml8(rom.read(path)).document()
    return [r for r in rows if isinstance(r, dict)] if isinstance(rows, list) else []


def word(v: romfs.Byml) -> str:
    """A table cell as one word ("-" for none)."""
    s = str(v) if v is not None else ""
    return re.sub(r"\s+", "_", s) or "-"


def actors(rom: romfs.Rom) -> list[str]:
    """Every actor: its name, category and class."""
    rows = table(rom, ACTORS)
    names = ((r.get("ActorName") or r.get("__RowId"), r) for r in rows)
    return sorted({f"{name} {word(r.get('Category'))} {word(r.get('ClassName'))}" for name, r in names if name})


def messages(rom: romfs.Rom) -> dict[str, dict[str, str]]:
    """Every message file (its member path without .msbt) and its labels, with their texts."""
    path = next(p for p in sorted(rom.files) if re.fullmatch(MESSAGES, p))
    outer = rom.read(path)
    out: dict[str, dict[str, str]] = {}
    for member, (lo, hi) in sarc_sorted(outer):
        if member.endswith(".msbt"):
            out[member.removesuffix(".msbt")] = romfs.msbt(outer[lo:hi])
    return out


def sarc_sorted(data: bytes) -> list[tuple[str, tuple[int, int]]]:
    """A SARC's members by name."""
    return sorted(romfs.sarc_members(data).items())


def items(rom: romfs.Rom, names: dict[str, str]) -> list[str]:
    """What the pouch holds: name, category, use, English name; by category, then the pouch's own order."""
    rows = table(rom, ITEMS)
    rows.sort(key=lambda r: (str(r.get("PouchCategory")), int(str(r.get("PouchSortKey") or 0)), str(r.get("__RowId"))))
    out = []
    for r in rows:
        name = str(r["__RowId"])
        english = names.get(f"{name}_Name", "").replace("\n", " ").strip()
        out.append(f"{name} {word(r.get('PouchCategory'))} {word(r.get('PouchUseType'))} {english}".rstrip())
    return out


def food(rom: romfs.Rom) -> list[str]:
    """What eating or drinking each item gives: a usable material's recovery and effect; a dish's are its own."""
    out = []
    for r in table(rom, ITEMS):
        category = word(r.get("PouchCategory"))
        if category == "Food" or (category == "Material" and r.get("IsUsable")):
            out.append(
                f"{r['__RowId']} {int(str(r.get('HitPointRecover') or 0))} {word(r.get('PouchUseType'))} "
                f"{word(r.get('CureEffectType') or 'None')} {int(str(r.get('CureEffectLevel') or 0))} "
                f"{int(str(r.get('CureEffectiveTime') or 0))}"
            )
    return sorted(out)


def durability(rom: romfs.Rom) -> list[str]:
    """Each weapon's, bow's and shield's durability, new: its actor's LifeParameters' MaxLife."""
    out = []
    for r in table(rom, ITEMS):
        if word(r.get("PouchCategory")) not in {"Weapon", "Bow", "Shield"}:
            continue
        name = str(r["__RowId"])
        path = f"Pack/Actor/{name}.pack.zs"
        if path not in rom.files:
            continue
        pack = rom.read(path)
        for member, (lo, hi) in romfs.sarc_members(pack).items():
            if "/LifeParameters/" in member:
                doc = romfs.Byml8(pack[lo:hi]).document()
                most = doc.get("MaxLife") if isinstance(doc, dict) else None
                if isinstance(most, int) and most > 0:
                    out.append(f"{name} {most}")
                break
    return sorted(out)


def leaf(path: object) -> str:
    """A Work/... path's file name without its suffixes ("" for none)."""
    return re.sub(r"\..*$", "", str(path or "").rsplit("/", 1)[-1])


SHEATH_PARAM = re.compile(r"Component/(WeaponParam|BowParam)/([^/]+)\.game__component__\1\.bgyml")


def pack_params(rom: romfs.Rom, name: str) -> dict[str, dict[str, romfs.Byml]]:
    """An actor's pack's WeaponParam and BowParam files by name (its own and its parents': the pack holds the chain)."""
    path = f"Pack/Actor/{name}.pack.zs"
    pack = rom.read(path) if path in rom.files else b""
    params: dict[str, dict[str, romfs.Byml]] = {}
    for member, (lo, hi) in romfs.sarc_members(pack).items() if pack[:4] == b"SARC" else ():
        hit = SHEATH_PARAM.fullmatch(member)
        doc = romfs.Byml8(pack[lo:hi]).document() if hit and pack[lo : lo + 2] in {b"YB", b"BY"} else None
        if hit and isinstance(doc, dict):
            params[hit.group(2)] = doc
    return params


def param_fields(params: dict[str, dict[str, romfs.Byml]], name: str) -> dict[str, str]:
    """A param's text fields as file names, its own over its $parent's (an empty one replaces its parent's)."""
    chain: list[str] = []
    at = name
    while at in params and at not in chain:
        chain.append(at)
        at = leaf(params[at].get("$parent"))
    fields: dict[str, str] = {}
    for param in reversed(chain):  # the base first: the actor's own fields last
        fields |= {k: leaf(v) for k, v in params[param].items() if isinstance(v, str) and k != "$parent"}
    return fields


def sheaths(rom: romfs.Rom) -> list[str]:
    """Each weapon's and bow's scabbards and quivers: the Sheath actors its WeaponParam or BowParam names.

    A field whose value is an actor of category Sheath counts, whatever its name; "" (no scabbard) replaces a parent's.
    """
    category = {str(r.get("ActorName") or r.get("__RowId")): word(r.get("Category")) for r in table(rom, ACTORS)}
    out = []
    for r in table(rom, ITEMS):
        name = str(r["__RowId"])
        fields = param_fields(pack_params(rom, name), name) if word(r.get("PouchCategory")) in {"Weapon", "Bow"} else {}
        named = [v for v in fields.values() if category.get(v) == "Sheath"]
        if named:
            out.append(f"{name} {' '.join(dict.fromkeys(named))}")
    return sorted(out)


def events(rom: romfs.Rom) -> list[str]:
    """Every named event: its kind, flowchart and entry, and whether it is resident."""
    doc = romfs.Byml8(rom.read(RESIDENT)).document() if RESIDENT in rom.files else {}
    listed = doc.get("GlobalResidentEventList", []) if isinstance(doc, dict) else []
    resident = {leaf(e.get("EventName")) for e in listed if isinstance(e, dict)} if isinstance(listed, list) else set()
    out = []
    for r in table(rom, EVENTS):
        name = str(r.get("__RowId", ""))
        kind, flow = leaf(r.get("EventSettingComponentList")) or "-", leaf(r.get("FlowchartFileName")) or "-"
        tail = " resident" if name in resident else ""
        out.append(f"{name} {kind} {flow} {word(r.get('EntryPointName'))}{tail}")
    return sorted(out)


def flows(rom: romfs.Rom) -> list[str]:
    """Each event flowchart's current file (the newer copy EventFlowFileEntry names, else the base one)."""
    path = next((p for p in sorted(rom.files) if re.fullmatch(FLOW_VERSIONS, p)), None)
    doc = romfs.Byml8(rom.read(path)).document() if path else {}
    versions = doc.get("Versions", {}) if isinstance(doc, dict) else {}
    out = []
    for p in sorted(rom.files):
        m = re.fullmatch(r"Event/EventFlow/([^.]+)\.bfevfl\.zs", p)
        if m:
            v = versions.get(m[1]) if isinstance(versions, dict) else None
            newer = f"Event/EventFlow/{m[1]}.{v}.bfevfl.zs"
            out.append(newer if v and newer in rom.files else p)
    return out


def event_actions(rom: romfs.Rom) -> list[str]:
    """What the flowcharts have each actor do and ask: uses and parameters (their types as the flows give them)."""
    uses: dict[tuple[str, str, str], int] = {}
    params: dict[tuple[str, str, str], dict[str, str]] = {}
    for path in flows(rom):
        for u in romfs.Evfl(rom.read(path)).flowchart()["uses"]:
            key = (u["actor"], u["kind"], u["name"])
            uses[key] = uses.get(key, 0) + 1
            params.setdefault(key, {}).update(u["params"])
    return [
        " ".join([*key, str(n), *(f"{p}:{t}" for p, t in sorted(params[key].items()))])
        for key, n in sorted(uses.items())
    ]


def animations(rom: romfs.Rom) -> list[str]:
    """Every animation sequence's commands (AS/*.asb)."""
    out: set[str] = set()
    for path in sorted(p for p in rom.files if p.startswith("AS/") and ".asb" in p):
        stem = path.removeprefix("AS/").split(".")[0]
        out.update(f"{stem} {word(c)}" for c in romfs.asb_commands(rom.read(path)) if c)
    return sorted(out)


def steps_of(row: dict[str, romfs.Byml]) -> str:
    """A challenge's steps by name."""
    steps = row.get("Steps")
    return " ".join(word(s.get("Name")) for s in steps if isinstance(s, dict)) if isinstance(steps, list) else ""


QUEST_TEXTS = "ChallengeMsg/Info_"  # a quest's journal texts: its Name, and a label per step that has one
QUEST_CATEGORY = "Mini"  # a Challenge row without a Category (its table leaves the default out): the side quests


def quest_steps(row: dict[str, romfs.Byml], texts: dict[str, str]) -> list[str]:
    """A quest's steps as "<step>:t" (the journal shows a text of its own there) or "<step>:-" (it keeps an earlier)."""
    steps = row.get("Steps")
    out = []
    for s in steps if isinstance(steps, list) else []:
        if isinstance(s, dict):
            name = word(s.get("Name"))
            out.append(f"{name}:{'-' if s.get('IsNotChangeAdventureLog') is True or name not in texts else 't'}")
    return out


def quests(rom: romfs.Rom, msgs: dict[str, dict[str, str]]) -> list[str]:
    """The journal's view of each quest: its category, whether the journal lists it, its steps and their texts."""
    out = []
    for r in table(rom, CHALLENGES):
        name = leaf(r.get("__RowId"))
        texts = msgs.get(QUEST_TEXTS + name, {})
        listed = r.get("IsListAdventureLog") is not False and "Name" in texts
        out.append(
            f"{name} {word(r.get('Category') or QUEST_CATEGORY)} {int(listed)} {' '.join(quest_steps(r, texts))}"
        )
    return sorted(line.rstrip() for line in out)


def tables(rom: romfs.Rom) -> dict[str, list[str]]:
    """The RSDB tables of names: the UI's screens, rumbles, challenges and their steps, loading tips."""
    return {
        "screens.txt": sorted(f"{word(r.get('Name'))} {word(r.get('Class'))}" for r in table(rom, SCREENS)),
        "rumbles.txt": sorted(
            f"{word(r.get('Name'))} {word(r.get('BnvibFileName'))} {word(r.get('Gain'))}" for r in table(rom, RUMBLES)
        ),
        "challenges.txt": sorted(
            f"{leaf(r.get('__RowId'))} {leaf(r.get('RequestActor')) or '-'} {leaf(r.get('RequestLocation')) or '-'} "
            f"{steps_of(r)}".rstrip()
            for r in table(rom, CHALLENGES)
        ),
        "tips.txt": sorted(f"{leaf(r.get('__RowId'))} {word(r.get('DispFlag'))}" for r in table(rom, TIPS)),
    }


def locations(rom: romfs.Rom) -> list[str]:
    """The world's named places: "Work/Location/AagetoMt.game__location__Location.gyml" -> AagetoMt."""
    out = set()
    for r in table(rom, LOCATIONS):
        name = re.sub(r"\..*$", "", str(r.get("__RowId", "")).rsplit("/", 1)[-1])
        if name:
            out.add(f"{name} {word(r.get('Category'))}")
    return sorted(out)


def main() -> None:
    """The command line."""
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("out", type=Path, help="the folder (data/game)")
    a = ap.parse_args()
    rom = romfs.Rom()
    msgs = messages(rom)
    files = {
        "actors.txt": actors(rom),
        "items.txt": items(rom, msgs.get(POUCH_NAMES.removesuffix(".msbt"), {})),
        "food.txt": food(rom),
        "durability.txt": durability(rom),
        "sheaths.txt": sheaths(rom),
        "messages.txt": [f"{f} {label}" for f in sorted(msgs) for label in sorted(msgs[f])],
        "locations.txt": locations(rom),
        "events.txt": events(rom),
        "event_actions.txt": event_actions(rom),
        "animations.txt": animations(rom),
        **tables(rom),
    }
    a.out.mkdir(parents=True, exist_ok=True)
    for name, lines in files.items():
        (a.out / name).write_text("".join(f"{line}\n" for line in lines), encoding="utf-8")
        print(f"{len(lines)} -> {a.out / name}")


if __name__ == "__main__":
    main()
