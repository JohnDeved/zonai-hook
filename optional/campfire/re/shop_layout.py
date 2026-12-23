#!/usr/bin/env python3.14
"""The layout shop.h asks for, judged by the game's files: shop_layout.py <main.patched.bin> <romfs> [shop.h].

OneShotSetShopType's word picks a frame of ShopMenu_00's Pattern animation, and that frame shows either the list
(N_Shop_00) or the pouch (N_Pouch_00). The words are the shopkeeper's: "Sell" is what a player buys from. A hidden list
cannot be chosen from; the cursor then lands on a button that sells nothing (seen live: a crash).
"""

from __future__ import annotations

import array
import re
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/re"))
import layout
import romfs

ROOT = Path(__file__).resolve().parents[3]
ARCHIVE = "UI/LayoutArchive/Common.Product.140.Nin_NX_NVN.blarc.zs"


def frames(main: bytes) -> dict[str, int]:
    """OneShotSetShopType's words and the frame each picks, from its code (nodes.txt: where it runs)."""
    text = (ROOT / "data/game/nodes.txt").read_text()
    at = int(re.search(r"^N OneShotSetShopType \S+ \S+ (\S+)", text, re.M)[1], 16)  # type: ignore[index]
    w = array.array("I", main[at : at + 0x160])
    page, held, out = {}, {}, {}
    for k, x in enumerate(w):
        if x & 0x9F000000 == 0x90000000:
            v = (x >> 5 & 0x7FFFF) << 2 | x >> 29 & 3
            page[x & 31] = ((at + 4 * k) & ~0xFFF) + ((v - ((v >> 20) << 21)) << 12)
        elif x & 0xFFC00000 == 0x91000000 and x >> 5 & 31 in page:
            held[x & 31] = page[x >> 5 & 31] + (x >> 10 & 0xFFF)
        elif x & 0xFFE0FC1F == 0xEB00001F and x >> 16 & 31 in held and w[k + 1] & 0xFF00001F == 0x54000000:
            to = w[k + 1 + (w[k + 1] >> 5 & 0x7FFFF)]
            word = held[x >> 16 & 31]
            out[main[word : main.index(b"\0", word)].decode()] = 0 if to == 0x2A1F03E1 else to >> 5 & 0xFFFF
    return out


def shown(anim: bytes, pane: str, frame: int) -> bool | None:
    """Whether a pane is shown at a frame of a visibility animation (None: it does not say)."""
    o = struct.unpack_from("<H", anim, 6)[0]
    for _ in range(struct.unpack_from("<H", anim, 16)[0]):
        magic, size = struct.unpack_from("<4sI", anim, o)
        if magic == b"pai1":
            n, at = struct.unpack_from("<HI", anim, o + 14)
            for i in range(n):
                e = o + struct.unpack_from("<I", anim, o + at + 4 * i)[0]
                if anim[e : e + 28].split(b"\0")[0].decode() != pane:
                    continue
                for j in range(anim[e + 28]):
                    g = e + struct.unpack_from("<I", anim, e + 32 + 4 * j)[0]
                    if anim[g : g + 4] == b"FLVI":
                        h = g + struct.unpack_from("<I", anim, g + 8)[0]
                        keys, _, ko = struct.unpack_from("<HHI", anim, h + 4)
                        vals = [struct.unpack_from("<fH", anim, h + ko + 8 * q) for q in range(keys)]
                        return bool([v for t, v in vals if t <= frame or t == vals[0][0]][-1])
        o += size
    return None


def judge(main: bytes, rom: romfs.Rom, header: str) -> list[str]:
    """What is wrong in shop.h: nothing when each screen shows what it chooses from."""
    anim = layout.sarc_read(rom.read(ARCHIVE))[0]["anim/ShopMenu_00_Pattern.bflan"]
    words = frames(main)
    print(words)
    buy, gear = re.search(r'kind == SHOP_BUY \? "ShopType=(\w+)" : "ShopType=(\w+)"', header).groups()  # type: ignore[union-attr]
    bad = []
    for what, word, wanted, other in (
        ("list", buy, "N_Shop_00", "N_Pouch_00"),
        ("grid", gear, "N_Pouch_00", "N_Shop_00"),
    ):
        see = {p: shown(anim, p, words[word]) for p in (wanted, other)}
        print(what, word, words[word], see)
        if see != {wanted: True, other: False}:
            bad.append(f"the {what}: ShopType={word} is frame {words[word]}, which shows {see}")
    return bad


def main() -> int:
    """0 when both are right."""
    header = Path(sys.argv[3] if len(sys.argv) > 3 else Path(__file__).resolve().parents[1] / "shop.h").read_text()  # noqa: PLR2004
    bad = judge(Path(sys.argv[1]).read_bytes(), romfs.Rom(Path(sys.argv[2])), header)
    print("\n".join(bad) or "each screen shows what it chooses from")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
