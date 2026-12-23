#!/usr/bin/env python3.14
"""Game data's schema with its names: tools/gen/gdschema.py [-o gamedata.txt] [--main main.patched.bin] (Python 3.14).

The game data list (romfs GameData/GameDataList) holds every value by the murmur3 hash of its full name: its type,
its default, an array's size, an enum's member names, and for a struct its fields as pairs (the field name's hash,
the field's full name's hash: murmur3("Parent.Field")). The names themselves are not there. They are found from words:
the strings of the game's scripts and settings (SOURCES), main's, and the other catalogs' names (data/game).
A field is named when a word hashes to the field's name hash and Parent.word to its full one: two hashes, never chance.
A root has one hash only, and four million words hit some of 35,000 values by chance (about 30): a root is named by a
word that reads as one (plausible: 8 letters or more, or two words with vowels), or a struct by a field named.
A line each, in path order:
  "<kind> <path>"            a value: Bool, Int, Float, String64, Vector3, Enum, IntArray ... (the list's own kinds)
  "<kind> <path> <size>"     an array, its size (a struct array's: its items; a value array's: its values)
  "Struct <path> [<size>]"   a struct (its fields follow as <path>.<field>), an array of structs with its size
A field of an array of structs holds one value per item: the game reads it as Parent[index].Field.
"""

from __future__ import annotations

import argparse
import operator
import re
import sys
from collections import defaultdict
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "re"))  # romfs.py
sys.path.insert(0, str(Path(__file__).resolve().parent))
import romfs
from murmur import murmur3

ROOT = Path(__file__).resolve().parents[2]
LIST = r"GameData/GameDataList\.Product\.\d+\.byml\.zs"
SOURCES = re.compile(r"(AI|AISchedule|AS|Component|Event|Game|GameParameter|Logic|Sequence|System)/")
CATALOGS = ("actors.txt", "locations.txt", "nodes.txt", "messages.txt")  # data/game's other lists (catalogs.py first)
# names no file says, found for hashes the files do have (DragonMgrParam's GameDataHashPos and GameDataHashDir): taken
# only where the list has their hash
FOUND = (
    *(f"Dragon_{d}_{v}" for d in ("Electric", "Fire", "Ice") for v in ("Dir", "Pos")),
    "Dragon_Light_Dir",
    "Dragon_Light_Pos_For_Map",
)
TOKEN = re.compile(rb"[A-Za-z_][A-Za-z0-9_]{1,63}")
STRING = re.compile(rb"[A-Za-z][A-Za-z0-9_.\[\]]{4,95}")  # a name with its dots and indices, from its first letter
DOTTED = re.compile(rb"[A-Za-z_][A-Za-z0-9_]*(?:\.[A-Za-z_][A-Za-z0-9_]*)+")
SKIP = {"Bool64bitKey"}  # one per placed object, by its own key: no names
WORD = re.compile(r"[A-Z]?[a-z]+|[A-Z]+(?![a-z])|\d+")
VOWEL = re.compile(r"[aeiouyAEIOUY]")
LONG = 8  # a word this long hits by chance hardly ever (few long runs of letters in the files' binary parts)


def plausible(name: str) -> bool:
    """Whether a name one hash found reads as one: 8 letters or more, or two words with vowels (IsGet, MapData)."""
    if len(name) >= LONG and name[0].isalpha():
        return True
    words = WORD.findall(name)
    return "".join(words) == name and len(words) > 1 and all(len(w) > 1 and VOWEL.search(w) for w in words)


class Entry:
    """A value of the list."""

    def __init__(self, kind: str, e: dict[str, romfs.Byml]) -> None:
        """Its kind, size and struct fields."""
        self.kind = kind
        size = e.get("Size")
        default = e.get("DefaultValue")
        self.size = (
            size
            if isinstance(size, int)
            else (len(default) if kind.endswith("Array") and isinstance(default, list) else None)
        )
        default = default if isinstance(default, list) else []
        pairs = [(f.get("Hash"), f.get("Value")) for f in default if isinstance(f, dict)] if kind == "Struct" else []
        self.fields = [(h, v) for h, v in pairs if isinstance(h, int) and isinstance(v, int)]


def load(rom: romfs.Rom) -> dict[int, Entry]:
    """The list's values by hash."""
    path = next(p for p in sorted(rom.files) if re.fullmatch(LIST, p))
    doc = romfs.Byml8(rom.read(path)).document()
    data = doc.get("Data") if isinstance(doc, dict) else None
    out: dict[int, Entry] = {}
    for kind, es in data.items() if isinstance(data, dict) else ():
        for e in es if isinstance(es, list) and kind not in SKIP else ():
            h = e.get("Hash") if isinstance(e, dict) else None
            if isinstance(e, dict) and isinstance(h, int):
                out[h] = Entry(kind, e)
    return out


def words(rom: romfs.Rom, main: Path | None) -> set[bytes]:
    """Every word and dotted string the game's files have (main's too): candidate names and name parts."""
    out: set[bytes] = {name.encode() for name in FOUND}
    blobs = [rom.read(p) for p in sorted(rom.files) if SOURCES.match(p)]
    if main and main.is_file():
        blobs.append(main.read_bytes())
    blobs += [f.read_bytes() for f in (ROOT / "data/game" / name for name in CATALOGS) if f.is_file()]
    for blob in blobs:
        for m in DOTTED.finditer(blob):
            s = m.group()
            out.add(s)
            out.update(s.split(b"."))
        out.update(m.group() for m in TOKEN.finditer(blob))
        out.update(m.group() for m in STRING.finditer(blob))
    return out


def preference(word: str) -> tuple[bool, int, str]:
    """A hash's words, the one taken first: one that reads as a name, the shortest."""
    return (not plausible(word), len(word), word)


def hashed(vocab: set[bytes]) -> dict[int, list[str]]:
    """The words by their hash."""
    by_hash: dict[int, list[str]] = defaultdict(list)
    for w in sorted(vocab):
        by_hash[murmur3(w)].append(w.decode("ascii", "replace"))
    return by_hash


def named(entries: dict[int, Entry], vocab: set[bytes]) -> dict[int, str]:
    """The values' names: roots (and fields) by a word or dotted string, then each struct's fields from its name."""
    by_hash = hashed(vocab)
    # one hash: the shortest word reading as a name, else one that names a field of its own (below)
    names = {h: min(by_hash[h], key=preference) for h in entries if by_hash.get(h)}
    queue = [h for h in names if entries[h].kind == "Struct"]
    fielded: set[int] = set()  # named by two hashes, or a struct with such a field
    while queue:
        parent = queue.pop()
        found = [h for h in fields_named(parent, names, entries, by_hash) if h not in fielded]
        fielded.update([parent, *found] if found else [])
        queue += [h for h in found if entries[h].kind == "Struct"]
    return kept(names, fielded, entries)


def kept(names: dict[int, str], fielded: set[int], entries: dict[int, Entry]) -> dict[int, str]:
    """The names kept: by two hashes or reading as a name, and their parents' kept too."""
    keep = {h for h in names if h in fielded or plausible(names[h])}
    return {h: names[h] for h in keep if all(p in keep for p in parents(h, names, entries))}


def fields_named(
    parent: int, names: dict[int, str], entries: dict[int, Entry], by_hash: dict[int, list[str]]
) -> list[int]:
    """A named struct's fields a word names by both hashes (its name's, Parent.word's): their hashes, names[] set."""
    out = []
    for field_hash, value_hash in entries[parent].fields:
        fulls = (f"{names[parent]}.{w}" for w in by_hash.get(field_hash, ()))
        full = next((f for f in fulls if murmur3(f.encode()) == value_hash), None)
        if full and value_hash in entries:
            names[value_hash] = full
            out.append(value_hash)
    return out


def parents(h: int, names: dict[int, str], entries: dict[int, Entry]) -> list[int]:
    """A named field's parents (by their names): a field is kept with its parents only."""
    out = []
    path = names[h]
    while "." in path:
        path = path.rsplit(".", 1)[0]
        ph = murmur3(path.encode())
        if ph in entries:
            out.append(ph)
    return out


def lines(entries: dict[int, Entry], names: dict[int, str]) -> list[str]:
    """The schema's lines, by path."""
    out = []
    for h, name in sorted(names.items(), key=operator.itemgetter(1)):
        e = entries[h]
        out.append(f"{e.kind} {name}" + (f" {e.size}" if e.size is not None else ""))
    return out


def main() -> None:
    """The command line."""
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("-o", type=Path, help="the output (default: standard output)")
    ap.add_argument("--main", type=Path, help="the game's main (main.patched.bin): its strings name more")
    a = ap.parse_args()
    rom = romfs.Rom()
    entries = load(rom)
    names = named(entries, words(rom, a.main))
    text = "".join(f"{line}\n" for line in lines(entries, names))
    if a.o:
        a.o.parent.mkdir(parents=True, exist_ok=True)
        a.o.write_text(text, encoding="utf-8")
        print(f"{len(names)} of {len(entries)} game data values named -> {a.o}")
    else:
        sys.stdout.write(text)


if __name__ == "__main__":
    main()
