#!/usr/bin/env python3.14
"""The event's signal, judged by the game's files: event_signal.py <main.patched.bin> <romfs> [menu.c].

It must be a number the game never saves, that no code of the game's writes (it knows its values by their hash), and
that no text shows but its owner's. SimpleIntForMessage fails: the shop screen's cells write their counts to it, which
menu.c took for the event being gone (seen live: the grid closed at once).
"""

from __future__ import annotations

import array
import re
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE.parents[2] / "tools/re")]
import romfs
from shop_table import murmur3

CODE_END = 0x2B9A000


def writers(main: bytes, value: int) -> list[int]:
    """Where the game's code or data holds a value's hash."""
    w = array.array("I", main[: len(main) & ~3])
    out, low = [], {}
    for k, x in enumerate(w[: CODE_END // 4]):
        if x & 0xFFE00000 == 0x52800000:
            low[x & 31] = (x >> 5 & 0xFFFF, k)
        elif x & 0xFFE00000 == 0x72A00000 and x & 31 in low and k - low[x & 31][1] < 40:  # noqa: PLR2004
            if (x >> 5 & 0xFFFF) << 16 | low[x & 31][0] == value:
                out.append(4 * k)
    return out + [4 * (CODE_END // 4 + i) for i, v in enumerate(w[CODE_END // 4 :]) if v == value]


def judge(main: bytes, rom: romfs.Rom, name: str) -> list[str]:
    """What speaks against this name: nothing when it is free."""
    bad = []
    found = writers(main, murmur3(name))
    if found:
        bad.append(f"the game's code knows it, at {len(found)} places ({', '.join(hex(x) for x in found[:4])} ...)")
    if name.encode() + b"\0" in main:
        bad.append("the game's code has its name")
    path = next(p for p in rom.files if p.startswith("GameData/GameDataList"))
    ints = romfs.Byml8(rom.read(path)).document()["Data"]["Int"]  # type: ignore[index, call-overload]
    entry = next((e for e in ints if e["Hash"] == murmur3(name)), None)
    if not entry or entry["SaveFileIndex"] != -1:
        bad.append("it is no number, or it is saved")
    users = [
        p for p in rom.files if p.startswith(("Event/", "Sequence/", "Logic/", "AI/")) and name.encode() in rom.read(p)
    ]
    print(name, "used by", [p.rsplit("/", 1)[-1] for p in users])
    if any("MiniGame" not in p for p in users):
        bad.append(f"used beside mini games: {users[:4]}")
    return bad


def main() -> int:
    """0 when menu.c's signal is free, and the event's the same."""
    here = Path(__file__).resolve().parents[1]
    text = Path(sys.argv[3] if len(sys.argv) > 3 else here / "menu.c").read_text()  # noqa: PLR2004
    name = re.search(r'signal_path\[\] = "(\w+)"', text)[1]  # type: ignore[index]
    event = re.search(r'^SIGNAL = "(\w+)"', (here / "gen/campfire_ui.py").read_text(), re.M)[1]  # type: ignore[index]
    bad = judge(Path(sys.argv[1]).read_bytes(), romfs.Rom(Path(sys.argv[2])), name)
    bad += [] if event == name else [f"the event speaks through {event}"]
    print("\n".join(bad) or "the signal is free")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
