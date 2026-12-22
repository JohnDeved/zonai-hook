"""A batch for bulk_markers from a placement search's JSON (tools/zn placements find ... --json): one file, one request.

  tools/zn placements find Erz --json --limit 1000000 | python3 -I optional/bulk_markers/placements_batch.py out.tsv

Each marker has its height (form 2 of the file), for its chevron against the player's; --flat writes form 1, without, for
a library before heights. A marker's label is its thing's name; one the game has no name for has the word searched for (Kochtopf). --label TEXT:
that for all; --no-labels: none. One category a name, each its colour; every placement found is a marker, or the run fails (a search cut by --limit, a
placement without a position). The file is game data: it stays on this Mac, not in git.
"""
from __future__ import annotations

import argparse
import json
import os
import sys
from collections import Counter
from typing import Any

LAYERS = {"sky": 0, "surface": 1, "depths": 2}
COLOURS = [  # apart from each other on the map's brown, green and black
    "ffd23cff", "4fc3ffff", "ff5a5aff", "7dff6aff", "ff8ae6ff", "ff9b2fff", "b79bffff", "38e8c6ff",
    "ffffffff", "c8e04cff", "ff6fa0ff", "8fb4ffff",
]
OTHERS = "c0c0c0ff"


def label_of(found: dict[str, Any], name: str) -> str:
    """The search's own word for what it could only name in English (taken_as "alias: cooking pot")."""
    ours = str(found.get("taken_as", "")).removeprefix("alias: ")
    return str(found["words"]) if name == ours else name


def batch(found: dict[str, Any], label: str | None = None, flat: bool = False) -> tuple[str, Counter[str]]:
    """The batch file, and how many markers each name has. label: for all of them ("" for none); flat: form 1."""
    placements = found["placements"]
    if found["found"] != len(placements):
        raise SystemExit(f"{found['found']} found, {len(placements)} given: search again with a larger --limit")
    names = Counter(str(p["name"]) for p in placements)
    order = [name for name, _ in names.most_common()]
    category = {name: min(i, len(COLOURS)) for i, name in enumerate(order)}
    lines = ["zonai-markers\t1" if flat else "zonai-markers\t2"]
    lines += [f"category\t{COLOURS[i]}\t{name}" for i, name in enumerate(order[: len(COLOURS)])]
    if len(order) > len(COLOURS):
        lines.append(f"category\t{OTHERS}\tother")
    for p in placements:
        at = p.get("position")
        if not at or p["layer"] not in LAYERS:
            raise SystemExit(f"no place on a map layer: {p['placement_id']}")
        up = "" if flat else f"{at[1]:.3f}\t"
        lines.append(f"{at[0]:.3f}\t{up}{at[2]:.3f}\t{LAYERS[p['layer']]}\t{category[p['name']]}"
                     + (f"\t{text}" if (text := label_of(found, str(p["name"])) if label is None else label) else ""))
    lines.append(f"end\t{len(placements)}" + ("" if flat else "\t0"))
    return "\n".join(lines) + "\n", names


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("out", help="the batch file to write")
    ap.add_argument("--label", help="this label for every marker")
    ap.add_argument("--no-labels", action="store_const", const="", dest="label", help="no labels")
    ap.add_argument("--flat", action="store_true", help="form 1: no heights")
    args = ap.parse_args()
    text, names = batch(json.load(sys.stdin), args.label, args.flat)
    whole = args.out + ".new"
    with open(whole, "w", encoding="utf-8") as f:
        f.write(text)
    os.replace(whole, args.out)
    print(f"{sum(names.values())} markers, {len(names)} names: {os.path.abspath(args.out)}")


if __name__ == "__main__":
    main()
