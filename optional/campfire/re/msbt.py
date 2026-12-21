"""MSBT message files read and written with their bytes kept: labels in their hash slots, texts as raw UTF-16.

romfs.py's msbt() reads the texts as plain strings; this keeps each text's raw bytes (its control tags too), so a file
read and written back is the same file (checked on the game's LayoutMsg/CtrlGuide_00), and a label can be added.
Files with only LBL1 and TXT2 (the game's layout and event messages): any other section is refused. remove() undoes an
add(): a label added, then removed, gives the file's own bytes again.
"""

from __future__ import annotations

import struct
from dataclasses import dataclass, field

MAGIC = b"MsgStdBn"
HEADER = 0x20
SECTION = 0x10  # a section's header: its magic, its size, padding
PAD = 0xAB  # a section's padding to 16


class MsbtError(ValueError):
    """Not a file these functions handle."""


@dataclass
class Msbt:
    """A message file: its header, its labels by hash slot (in order) and its texts (raw UTF-16, each NUL-ended)."""

    head: bytes
    slots: list[list[tuple[str, int]]] = field(default_factory=list)
    texts: list[bytes] = field(default_factory=list)

    def labels(self) -> dict[str, int]:
        """Each label's text index."""
        return {name: i for slot in self.slots for name, i in slot}

    def text(self, label: str) -> bytes:
        """A label's raw text."""
        return self.texts[self.labels()[label]]

    def add(self, label: str, raw: bytes) -> None:
        """A label with its raw text (UTF-16LE, NUL-ended), or its text replaced when it is there."""
        if label in self.labels():
            self.texts[self.labels()[label]] = raw
            return
        self.slots[label_hash(label) % len(self.slots)].append((label, len(self.texts)))
        self.texts.append(raw)

    def remove(self, label: str) -> None:
        """A label taken out with its text (the later texts' indices one less); nothing for a label not there."""
        if label not in self.labels():
            return
        i = self.labels()[label]
        del self.texts[i]
        self.slots = [[(n, j - (j > i)) for n, j in slot if n != label] for slot in self.slots]


def label_hash(label: str) -> int:
    """A label's hash: its hash slot is this modulo the slots."""
    h = 0
    for c in label.encode():
        h = (h * 0x492 + c) & 0xFFFFFFFF
    return h


def utf16(text: str) -> bytes:
    """A plain text as a message's raw text."""
    return text.encode("utf-16-le") + b"\0\0"


def _sections(d: bytes) -> dict[bytes, bytes]:
    count = struct.unpack_from("<H", d, 0x0E)[0]
    out, at = {}, HEADER
    for _ in range(count):
        magic, size = d[at : at + 4], struct.unpack_from("<I", d, at + 4)[0]
        out[magic] = d[at + SECTION : at + SECTION + size]
        at += SECTION + size + ((-(SECTION + size)) % 16)
    return out


def read(d: bytes) -> Msbt:
    """A message file."""
    if d[:8] != MAGIC or d[8:10] != b"\xff\xfe":
        msg = "not a little-endian MSBT"
        raise MsbtError(msg)
    secs = _sections(d)
    if set(secs) != {b"LBL1", b"TXT2"}:
        msg = f"sections {sorted(secs)} not handled"
        raise MsbtError(msg)
    lbl, txt = secs[b"LBL1"], secs[b"TXT2"]
    slots = []
    for i in range(struct.unpack_from("<I", lbl, 0)[0]):
        n, at = struct.unpack_from("<2I", lbl, 4 + 8 * i)
        slot = []
        for _ in range(n):
            size = lbl[at]
            slot.append((lbl[at + 1 : at + 1 + size].decode(), struct.unpack_from("<I", lbl, at + 1 + size)[0]))
            at += 1 + size + 4
        slots.append(slot)
    n = struct.unpack_from("<I", txt, 0)[0]
    offs = [*struct.unpack_from(f"<{n}I", txt, 4), len(txt)]
    return Msbt(d[:HEADER], slots, [txt[offs[i] : offs[i + 1]] for i in range(n)])


def _section(magic: bytes, body: bytes) -> bytes:
    out = magic + struct.pack("<I", len(body)) + b"\0" * 8 + body
    return out + bytes([PAD]) * ((-len(out)) % 16)


def write(m: Msbt) -> bytes:
    """A message file's bytes."""
    names = b""
    table = b""
    at = 4 + 8 * len(m.slots)
    for slot in m.slots:
        table += struct.pack("<2I", len(slot), at + len(names))
        for name, i in slot:
            raw = name.encode()
            names += bytes([len(raw)]) + raw + struct.pack("<I", i)
    lbl = struct.pack("<I", len(m.slots)) + table + names
    offs, at = [], 4 + 4 * len(m.texts)
    for t in m.texts:
        offs.append(at)
        at += len(t)
    txt = struct.pack(f"<I{len(m.texts)}I", len(m.texts), *offs) + b"".join(m.texts)
    body = _section(b"LBL1", lbl) + _section(b"TXT2", txt)
    head = bytearray(m.head)
    struct.pack_into("<HHI", head, 0x0E, 2, 0, HEADER + len(body))
    return bytes(head) + body
