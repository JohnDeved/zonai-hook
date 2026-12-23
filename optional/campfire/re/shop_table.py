#!/usr/bin/env python3.14
"""shop.h's places in the shop screen, judged against the game's own code: shop_table.py <main.patched.bin> [shop.h].

Nothing here comes from shop.h: the screen's class is found by the layout part it names, its function table by the
address its constructor stores, its entries by what they do and by what the game's own nodes call (nodes.txt).
"""

from __future__ import annotations

import array
import re
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
CODE_END = 0x2B9A000
GRID, LIST, SCREEN = b"\0Pa_ShopPouchSlideList_00\0", b"\0Pa_ShopSlideList_00\0", "ShopMenu_00"
GRID_OPEN, PAYMENT = 0xE4F12C84, 0xDAA74F5D  # game data the setup and the close write; only the close the second


def murmur3(s: str) -> int:
    """The game's hash of a name."""
    d, h, m = s.encode(), 0, 0xFFFFFFFF

    def mix(k: int) -> int:
        k = k * 0xCC9E2D51 & m
        return (k << 15 | k >> 17) * 0x1B873593 & m

    whole = len(d) & ~3
    for i in range(0, whole, 4):
        h ^= mix(int.from_bytes(d[i : i + 4], "little"))
        h = ((h << 13 | h >> 19) * 5 + 0xE6546B64) & m
    h ^= mix(int.from_bytes(d[whole:], "little")) ^ len(d)
    h = (h ^ h >> 16) * 0x85EBCA6B & m
    h = (h ^ h >> 13) * 0xC2B2AE35 & m
    return h ^ h >> 16


class Main:
    """The game's code and data, by offset."""

    def __init__(self, path: Path) -> None:
        """Its words, every address its code forms (adrp+add), and its calls."""
        self.d = path.read_bytes()
        self.w = array.array("I", self.d[:CODE_END])
        self.forms: list[tuple[int, int, int]] = []  # where, the address, its register
        self.calls: dict[int, list[int]] = {}  # where a function is called or branched to from
        page: dict[int, tuple[int, int]] = {}
        for k, x in enumerate(self.w):
            if x & 0x9F000000 == 0x90000000:
                v = (x >> 5 & 0x7FFFF) << 2 | x >> 29 & 3
                page[x & 31] = ((4 * k & ~0xFFF) + ((v - ((v >> 20) << 21)) << 12), k)
            elif x & 0xFFC00000 == 0x91000000 and (r := x >> 5 & 31) in page and k - page[r][1] < 24:
                self.forms.append((4 * k, page[r][0] + (x >> 10 & 0xFFF), x & 31))
            elif x & 0x7C000000 == 0x14000000:
                v = x & 0x3FFFFFF
                self.calls.setdefault(4 * (k + v - ((v >> 25) << 26)), []).append(4 * k)

    def u64(self, at: int) -> int:
        """A 64-bit word."""
        return int(struct.unpack_from("<Q", self.d, at)[0])

    def makes(self, lo: int, hi: int, value: int) -> bool:
        """Whether the code there builds this 32-bit constant."""
        low: dict[int, int] = {}
        for k in range(lo // 4, hi // 4):
            x = self.w[k]
            if x & 0xFFE00000 == 0x52800000:
                low[x & 31] = x >> 5 & 0xFFFF
            elif x & 0xFFE00000 == 0x72A00000 and (x >> 5 & 0xFFFF) << 16 | low.get(x & 31, 0) == value:
                return True
        return False


def only(what: str, found: list[int]) -> int:
    """The one answer.

    Raises:
        ValueError: none, or several.

    """
    if len(set(found)) != 1:
        msg = f"{what}: {[hex(x) for x in found]}"
        raise ValueError(msg)
    return found[0]


def derive(m: Main) -> dict[str, int]:
    """The screen's table, its size and the entries shop.h replaces or calls."""
    names = [m.d.index(part) + 1 for part in (GRID, LIST)]
    grids, lists = ([at for at, to, _ in m.forms if to == name] for name in names)
    user = only("code naming both its parts", [at for at in grids if any(abs(at - x) < 0x200 for x in lists)])  # noqa: PLR2004
    slots = range(0x3600000, 0x3960000, 8)
    held = sorted((m.u64(a), a) for a in slots if 0 < user - m.u64(a) < 0x400)
    build = held[-1][1]  # the class's entry that builds its parts: the nearest function before that code
    stored = [
        to
        for at, to, r in m.forms
        if build - 0x800 < to <= build
        and any(m.w[at // 4 + j] & 0xFFC0001F == 0xF9000000 | r for j in range(1, 24))  # str table, [object]
    ]
    table = max(stored)
    if m.u64(table - 8) or m.u64(table - 16):
        msg = f"no table's head before {table:#x}"
        raise ValueError(msg)
    n = 0
    while 0 < m.u64(table + 8 * n) < CODE_END:
        n += 1
    starts = [m.u64(table + 8 * i) for i in range(n)]
    own = {i: s for i, s in enumerate(starts) if abs(s - user) < 0x8000}  # the class's own functions
    nodes = (ROOT / "data/game/nodes.txt").read_text()
    wait = int(re.search(r"^N ExecuteWaitShopUIInput (?:\S+ ){7}(\S+)", nodes, re.M)[1], 16)  # type: ignore[index]
    allowed = [f for f, at in m.calls.items() if any(wait <= a < wait + 0x140 for a in at) and abs(f - user) < 0x8000]
    near = [f for f in m.calls if abs(f - user) < 0x8000]
    ask = max(allowed, key=lambda f: len(m.calls[f]))  # "may this be chosen": the wait node's and the A entry's
    called = [f for f in near if any(m.w[a // 4] >> 31 for a in m.calls[f])]  # by bl: a function starts there
    later = {i: min([x for x in [*own.values(), *called] if x > s], default=s + 0x800) for i, s in own.items()}
    decide = only("A", [i for i, s in own.items() if any(s <= a < later[i] for a in m.calls[ask])])
    coins = [m.d.index(x) + 1 for x in (b"\0CaveMasterMedal\0", b"\0MinusRupee_00\0")]  # only the details' painter has
    draws = [
        only("the prices drawn", [at for at, to, _ in m.forms if to == c and abs(at - user) < 0x8000]) for c in coins
    ]
    details = max(f for f in near if f < min(draws) and any(own[i] <= a < later[i] for i in own for a in m.calls[f]))
    cursor = only("the cursor", [i for i, s in own.items() if any(s <= a < later[i] for a in m.calls[details])])
    ore = m.d.index(b"\0Item_Ore_L\0") + 1  # drawn by the details, and by the screen's frame for its total
    frame = only(
        "its frame",
        [i for i, s in own.items() if s != details and any(s <= a < later[i] for a, to, _ in m.forms if to == ore)],
    )
    setup = only(
        "the setup",
        [i for i, s in own.items() if m.makes(s, later[i], GRID_OPEN) and not m.makes(s, later[i], PAYMENT)],
    )
    pads = [  # the object's entry whose answer the wait node reads the buttons from: [x0, #8]
        m.w[k] >> 10 & 0xFFF
        for k in range(wait // 4, wait // 4 + 0x50)
        if m.w[k] & 0xFFC00000 == 0xF9400000
        and m.w[k] >> 10 & 0xFFF  # (0: the table itself loaded)
        and any(
            m.w[k + j] & 0xFFFFFC1F == 0xD63F0000 and any(m.w[k + j + i] & 0xFFFFFFE0 == 0x39402000 for i in (1, 2, 3))
            for j in (1, 2, 3)
        )
    ]
    return {
        "SHOP_VTABLE": table,
        "SHOP_SLOTS": n,
        "SLOT_CURSOR": cursor,
        "SLOT_FRAME": frame,
        "SLOT_DECIDE": decide,
        "SLOT_SETUP": setup,
        "SLOT_PAD": only("the pad", pads),
        "SHOP_HASH": murmur3(SCREEN),
    }


def said(header: str) -> dict[str, int]:
    """What shop.h says."""
    out = {}
    for name, a, b in re.findall(r"\b((?:SHOP|SLOT)_[A-Z]+)\s*(?:=\s*|\s)(0x[0-9a-f]+|\d+)U?(?:\s*/\s*(8))?", header):
        out.setdefault(name, int(a, 0) // int(b or 1))
    return out


def judge(m: Main, header: str) -> list[str]:
    """What is wrong in shop.h: nothing when it is the game's."""
    have, want = said(header), derive(m)
    bad = [f"{k}: shop.h {have.get(k, -1):#x}, the game {v:#x}" for k, v in want.items() if have.get(k) != v]
    for name, at, word in re.findall(r"F\((\w+), (0x[0-9a-f]+), (0x[0-9a-f]+),", header):
        real = struct.unpack_from("<I", m.d, int(at, 16))[0]
        if real != int(word, 16):
            bad.append(f"{name}: {at} starts with {real:#x}")
        if int(at, 16) not in m.calls:
            bad.append(f"{name}: {at} is no function the game calls")
    return bad


def main() -> int:
    """The table told, then shop.h judged: 0 when it is right."""
    m = Main(Path(sys.argv[1]))
    header = Path(sys.argv[2] if len(sys.argv) > 2 else Path(__file__).resolve().parents[1] / "shop.h").read_text()  # noqa: PLR2004
    print({k: hex(v) for k, v in derive(m).items()})
    bad = judge(m, header)
    print("\n".join(bad) or "shop.h: the game's own places")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
