"""The test save made ready: the slot the phases can be judged on, known before the game starts.

Some phases ask something of the save (bows to tell apart, a start on the surface). A save without it does not fail
them for a fault of the mods, but it does fail them. So each slot is read (progress.sav: pairs of a name's murmur3 hash
and its value, or its place in the file, as the game's data list names them), and the newest slot that has all the
phases need is the one the game loads. None: the check ends before anything is made, saying what each lacks.

Only the session's copy is changed, and only when its newest slot is not the one: the slots newer than the one chosen
are taken out of it. Nothing a phase checks is left out or made easier.
"""

from __future__ import annotations

import shutil
import struct
from typing import TYPE_CHECKING, NamedTuple

from murmur import murmur3

from zonai.check.sdk import SDK_ITEM, tag_bows
from zonai.common import say
from zonai.isolation import apart

if TYPE_CHECKING:
    from collections.abc import Sequence
    from pathlib import Path

    from zonai.check.sdk import Bow

MAGIC, ENTRIES, ENTRY = 0x01020304, 0x28, 8  # the header's first word, the pairs' start (it says their end), their size
NAME = 64  # a String64's bytes
BOWS = 14  # the pouch's bow places (the array holds a second set after them)
COST = 2  # the materials the bow phase's fuse takes
SHOTS = 6  # the arrows it may use up
SURFACE = (0.0, 1000.0)  # the height of a start on the surface: under it the depths, over it the sky islands
APPLE, APPLES = "Item_Fruit_A", 1


class Slot(NamedTuple):
    """A slot of the save, as its progress.sav has it."""

    path: Path
    saved: int  # its file's time: the game's "Continue" loads the newest
    height: float
    bows: list[Bow]
    equipped: int  # the equipped bow's place
    arrows: int
    materials: dict[str, int]


class Progress:
    """A progress.sav's values by name."""

    def __init__(self, data: bytes) -> None:
        """The pairs read.

        Raises:
            ValueError: it is no progress.sav.

        """
        self.data = data
        magic, _, end = (int(n) for n in struct.unpack_from("<3I", data))
        if magic != MAGIC or not ENTRIES < end <= len(data):
            msg = "not a progress.sav"
            raise ValueError(msg)
        self.at: dict[int, int] = dict(struct.iter_unpack("<2I", data[ENTRIES : end - (end - ENTRIES) % ENTRY]))

    def place(self, name: str) -> int:
        """Where a value that does not fit its pair is.

        Raises:
            ValueError: there is none.

        """
        at = self.at.get(murmur3(name.encode()))
        if at is None or not 0 < at < len(self.data):
            msg = f"no {name}"
            raise ValueError(msg)
        return at

    def array(self, name: str, size: int) -> list[bytes]:
        """An array's items, each of a size (after their count).

        Raises:
            ValueError: the file ends before the last.

        """
        at = self.place(name)
        count = int.from_bytes(self.data[at : at + 4], "little")
        items = self.data[at + 4 : at + 4 + count * size]
        if len(items) != count * size:
            msg = f"cut short in {name}"
            raise ValueError(msg)
        return [items[i : i + size] for i in range(0, len(items), size)]

    def ints(self, name: str) -> list[int]:
        """An IntArray."""
        return [int.from_bytes(v, "little", signed=True) for v in self.array(name, 4)]

    def strings(self, name: str) -> list[str]:
        """A String64Array ("" for an empty place)."""
        return [v.split(b"\0")[0].decode() for v in self.array(name, NAME)]


def read_slot(path: Path) -> Slot:
    """A slot's progress.sav.

    Raises:
        ValueError: it does not read as one.

    """
    try:
        p = Progress(path.read_bytes())
        _, height, _ = struct.unpack_from("<3f", p.data, p.place("PlayerStatus.SavePos"))
        names, lives = p.strings("Pouch.Bow.Content.Name"), p.ints("Pouch.Bow.Content.Life")
        materials = zip(p.strings("Pouch.Material.Content.Name"), p.ints("Pouch.Material.Content.StockNum"))
        return Slot(
            path.parent,
            path.stat().st_mtime_ns,
            height,
            [(i, name, life) for i, (name, life) in enumerate(zip(names[:BOWS], lives)) if name],
            next(iter(p.ints("Pouch.Bow.EquipIndex")), -1),
            sum(n for n in p.ints("Pouch.Arrow.Content.StockNum") if n > 0),
            {name: n for name, n in materials if name},
        )
    except struct.error as e:
        msg = f"cut short ({e})"
        raise ValueError(msg) from None


def lacks_for_bow(s: Slot) -> list[str]:
    """What the bow phases need: a bow in hand among others, a material to fuse, arrows to shoot."""
    lacks = []
    if len(s.bows) < 2 or s.equipped not in {b[0] for b in s.bows}:  # noqa: PLR2004 (one fused, one not)
        lacks.append("an equipped bow beside another")
    if max(s.materials.values(), default=0) < COST:
        lacks.append(f"{COST} of a material to fuse")
    if s.arrows < SHOTS:
        lacks.append(f"{SHOTS} arrows")
    return lacks


def lacks_for_sdk(s: Slot) -> list[str]:
    """What the SDK's phase needs: its item, a bow to tag that can be told from the others."""
    lacks = [] if s.materials.get(SDK_ITEM, 0) > 0 else [f"{SDK_ITEM} in the pouch"]
    if tag_bows(s.bows, s.equipped) is None:
        lacks.append("a bow unlike every other, after one of a kind that is not equipped")
    return lacks


def lacks_for_world(s: Slot) -> list[str]:
    """What the phases that move the player need: a start on the surface.

    From the sky the warp to the marsh leaves him hanging: no fall, tip or autosave (a Water Temple save, seen live).
    """
    low, high = SURFACE
    lacks = [] if low < s.height < high else [f"a start on the surface (it is at {s.height:.0f} m)"]
    return lacks if s.materials.get(APPLE, 0) >= APPLES else [*lacks, f"{APPLE} in the pouch"]


NEEDS = {
    "bow": lacks_for_bow,
    "bowreload": lacks_for_bow,
    "sdk": lacks_for_sdk,
    "survival": lacks_for_world,
    "recipes": lacks_for_world,
}


def lacking(s: Slot, phases: Sequence[str]) -> list[str]:
    """What a slot lacks for these phases, each once, with the phases that need it."""
    needed: dict[str, list[str]] = {}
    for phase in phases:
        for lack in NEEDS[phase](s) if phase in NEEDS else []:
            needed.setdefault(lack, []).append(phase)
    return [f"{lack} (for {', '.join(by)})" for lack, by in needed.items()]


def readable(save: Path) -> tuple[list[Slot], list[str]]:
    """The slots, the newest first, and why any others do not read."""
    slots, why = [], []
    for path in sorted(save.glob("slot_*/progress.sav")):
        try:
            slots.append(read_slot(path))
        except ValueError as e:  # noqa: PERF203 (six slots at most)
            why.append(f"{path.parent.name}: {e}")
    return sorted(slots, key=lambda s: s.saved, reverse=True), why


def choose(save: Path, phases: Sequence[str]) -> str:
    """The slot to play: the newest that has what the phases need, by its folder's name; none ends the run."""
    slots, why = readable(save)
    found = {s.path.name: lacking(s, phases) for s in slots}
    good = next((name for name, lacks in found.items() if not lacks), "")
    if not good:
        why += [f"{name} lacks {', '.join(lacks)}" for name, lacks in found.items()]
        say(f"the test save cannot show {', '.join(phases)}: {'; '.join(why)}", 1)
    return good


def make_ready(copy: Path, slot: str) -> list[str]:
    """The session's copy of the save with this slot its newest: the newer ones taken out, their names."""
    apart("the session's save", copy)
    saved = (copy / slot / "progress.sav").stat().st_mtime_ns
    newer = [p.parent for p in copy.glob("slot_*/progress.sav") if p.stat().st_mtime_ns > saved]
    for folder in newer:
        shutil.rmtree(folder)
    return sorted(f.name for f in newer)
