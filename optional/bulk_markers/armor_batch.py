"""A batch for bulk_markers whose markers go once the player has the armor: from a list of places with their armor's IDs.

  python3 -I optional/bulk_markers/armor_batch.py manifest.json out.tsv

manifest.json: [{"x", "y" (or null), "z", "layer" 0..2, "category" 0 chest | 1 reward, "label", "armor_ids": {name: [ID, ...]}}],
the IDs of one name being the piece as found and as upgraded: any of them is that piece. A marker of one piece goes with
it; one of several stays till all are had, and names those still to get. The file is game data: it stays on this Mac, not
in git.
"""
from __future__ import annotations

import json
import os
import re
import sys
from collections import Counter
from typing import Any

CATEGORIES = [("28e5deff", "Armor chest"), ("ffa44aff", "Armor reward")]
ID = re.compile(r"Armor_\w{1,57}", re.ASCII)


def batch(places: list[dict[str, Any]]) -> str:
    lines = ["zonai-markers\t2", *(f"category\t{colour}\t{name}" for colour, name in CATEGORIES)]
    seen: Counter[str] = Counter()
    for p in places:
        things: dict[str, list[str]] = p["armor_ids"]
        texts = [p["label"], *things]
        if not things or any("\t" in t or "\n" in t for t in texts) or not 0 <= p["category"] < len(CATEGORIES):
            raise SystemExit(f"not a marker with its armor: {p}")
        up = "-" if p.get("y") is None else p["y"]
        lines.append(f"{p['x']}\t{up}\t{p['z']}\t{p['layer']}\t{p['category']}\t{p['label']}")
        for name, ids in things.items():
            if not ids or not all(ID.fullmatch(i) for i in ids):
                raise SystemExit(f"not armor IDs: {name}: {ids}")
            seen.update(ids)
            # (one piece: the marker's own words, its price among them)
            lines.append("\t".join(["item", p["label"] if len(things) == 1 else name, *ids]))
    if twice := [i for i, n in seen.items() if n > 1]:
        print(f"at more than one marker, all of them go with it: {', '.join(twice)}", file=sys.stderr)
    lines.append(f"end\t{len(places)}\t0")
    return "\n".join(lines) + "\n"


def main() -> None:
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    with open(sys.argv[1], encoding="utf-8") as f:
        places = json.load(f)
    text = batch(places)
    whole = sys.argv[2] + ".new"
    with open(whole, "w", encoding="utf-8") as f:
        f.write(text)
    os.replace(whole, sys.argv[2])
    things = sum(len(p["armor_ids"]) for p in places)
    print(f"{len(places)} markers, {things} pieces of armor: {os.path.abspath(sys.argv[2])}")


if __name__ == "__main__":
    main()
