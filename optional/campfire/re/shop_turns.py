#!/usr/bin/env python3.14
"""Which of the game's functions shop.h uses open an actor link, and from where shop.h calls them: shop_turns.py <main>.

The game opens a link to an actor only in that actor's own turn (or a related one's) while actors are being worked on;
elsewhere it answers with nothing, and its shop functions do not check (seen live: a crash in OneShotSetShopMaster).
So nothing that opens one may be called from the frame point. Followed along the code's real paths, not by address.
"""

from __future__ import annotations

import array
import bisect
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
CODE_END = 0x2B70000
OPENS = {0x45EFD4, 0x2804D0}  # an actor link opened (both forms)
DEPTH = 6


class Code:
    """Main's code by word."""

    def __init__(self, path: Path) -> None:
        """Its words, and where functions start (what is called)."""
        self.w = array.array("I", path.read_bytes()[:CODE_END])
        starts = set()
        for k, x in enumerate(self.w):
            if x >> 26 == 0x25:  # noqa: PLR2004 (bl)
                v = x & 0x3FFFFFF
                starts.add(k + v - ((v >> 25) << 26))
        self.starts = sorted(starts)
        self.known: dict[int, tuple[set[int], int]] = {}

    def calls(self, entry: int) -> tuple[set[int], int]:
        """What a function calls, along every path from its entry (tail calls too), and how many calls by pointer."""
        if entry in self.known:
            return self.known[entry]
        out: set[int] = set()
        seen: set[int] = set()
        blind, todo = 0, [entry // 4]
        while todo and len(seen) < 20000:  # noqa: PLR2004
            k = todo.pop()
            while 0 <= k < len(self.w) and k not in seen:
                seen.add(k)
                x = self.w[k]
                if x >> 26 in {0x25, 0x05}:
                    v = x & 0x3FFFFFF
                    to = k + v - ((v >> 25) << 26)
                    if x >> 31:
                        out.add(4 * to)
                    elif abs(to - k) < 0x800 and 4 * to not in OPENS:  # noqa: PLR2004
                        k = to
                        continue
                    else:
                        out.add(4 * to)
                        break
                elif x & 0xFF000010 == 0x54000000 or x & 0x7E000000 == 0x34000000:
                    v = x >> 5 & 0x7FFFF
                    todo.append(k + v - ((v >> 18) << 19))
                elif x & 0x7E000000 == 0x36000000:
                    v = x >> 5 & 0x3FFF
                    todo.append(k + v - ((v >> 13) << 14))
                elif x & 0xFFFFFC1F == 0xD63F0000:
                    blind += 1
                elif x & 0xFFFFFC1F in {0xD65F0000, 0xD61F0000}:
                    if x & 0xFFFFFC1F == 0xD61F0000:
                        if any(self.w[k - i] & 0x9F000000 == 0x10000000 for i in range(1, 12)):
                            # a jump table (adr before it): any of the function's cases may follow
                            end = self.starts[bisect.bisect_right(self.starts, k)]
                            todo += range(k + 1, min(end, k + 0x1000))
                        else:
                            blind += 1
                    break
                k += 1
        self.known[entry] = out, blind
        return out, blind

    def opens(self, entry: int, depth: int = DEPTH) -> list[int]:
        """The way from a function to an actor link opened: [] for none."""
        ways, seen = [[entry]], {entry}
        for _ in range(depth):
            longer = []
            for way in ways:
                for to in sorted(self.calls(way[-1])[0]):
                    if to in OPENS:
                        return [*way, to]
                    if to not in seen and to < CODE_END:
                        seen.add(to)
                        longer.append([*way, to])
            ways = longer
        return []


def places(header: str) -> dict[str, int]:
    """shop.h's functions of the game's."""
    return {n: int(at, 16) for n, at in re.findall(r"F\((\w+), (0x[0-9a-f]+), 0x[0-9a-f]+,", header)}


def nodes(header: str) -> dict[str, list[int]]:
    """The game's nodes shop.h runs: each one's code (its run; or its enter and update)."""
    text = (ROOT / "data/game/nodes.txt").read_text()
    out = {}
    for name in sorted(set(re.findall(r'"((?:OneShot|Execute|Query)\w+)"', header))):
        f = re.search(rf"^N {name} (.*)$", text, re.M)[1].split()  # type: ignore[index]
        run, enter, update = int(f[2], 16), int(f[6], 16), int(f[7], 16)
        out[name] = [run] if run else [enter, update]
    return out


def bodies(header: str) -> dict[str, str]:
    """shop.h's own functions, each with its text."""
    return {m[1]: m[2] for m in re.finditer(r"^static [^\n;=]*?\b(\w+)\([^;{]*\) \{\n(.*?)^\}", header, re.M | re.S)}


def ours_in_turn(header: str) -> set[str]:
    """shop.h's functions only the screen itself calls: the table's entries, and what only those call."""
    own = bodies(header)
    turn = set(re.findall(r"slot\[SLOT_\w+\] = \(uint64_t\)\(uintptr_t\)(\w+);", header))
    while True:
        more = set()
        for f in own:
            users = {g for g, t in own.items() if g != f and re.search(rf"\b{f}\b", t)}
            table = re.search(rf"\b{f}\b", header[header.index("static const ShopOps shop_native") :].split("};")[0])
            if users and users <= turn and not table and f not in turn:
                more.add(f)
        if not more:
            return turn
        turn |= more


def judge(code: Code, header: str) -> list[str]:
    """What shop.h calls out of turn: nothing when all is well."""
    own, turn, bad = bodies(header), ours_in_turn(header), []
    for name, at in places(header).items():
        way = code.opens(at)
        users = [f for f, t in own.items() if re.search(rf"\bsg\.{name}\(", t)]
        where = "screen" if set(users) <= turn else "frame point"
        print(f"{name:12} {'opens a link' if way else 'no link':13} {where:12} by pointer: {code.calls(at)[1]}")
        if way and not set(users) <= turn:
            bad.append(f"sg.{name} in {sorted(set(users) - turn)}: {' > '.join(hex(x) for x in way)}")
    for name, entries in nodes(header).items():
        way = next((w for e in entries if (w := code.opens(e))), [])
        blind = sum(code.calls(e)[1] for e in entries)
        print(f"{name:46} {'opens a link' if way else 'no link':13} by pointer: {blind}")
        if way:
            bad.append(f"{name}: {' > '.join(hex(x) for x in way)}")
    return bad


def main() -> int:
    """0 when nothing that opens an actor link is called from the frame point."""
    header = Path(sys.argv[2] if len(sys.argv) > 2 else Path(__file__).resolve().parents[1] / "shop.h").read_text()  # noqa: PLR2004
    bad = judge(Code(Path(sys.argv[1])), header)
    print("\n".join(f"OUT OF TURN {b}" for b in bad) or "nothing out of turn")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
