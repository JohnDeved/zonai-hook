"""BYML 7 (little-endian) with every value's own type kept: read, changed, written as the game's writer lays it out."""

from __future__ import annotations

import struct
from dataclasses import dataclass, field

STRING, BOOL, INT, ARRAY, DICT = 0xA0, 0xD0, 0xD1, 0xC0, 0xC1
KEYS, WIDE = 0xC2, {0xD4, 0xD5, 0xD6}


@dataclass
class Node:
    """One value: its type byte and raw word (or its text, 64-bit bytes, or the nodes it holds)."""

    kind: int
    raw: int = 0
    text: str = ""
    wide: bytes = b""
    items: list[Node] = field(default_factory=list)
    fields: dict[str, Node] = field(default_factory=dict)


def text(v: str) -> Node:
    """A string."""
    return Node(STRING, text=v)


def flag(v: bool) -> Node:  # noqa: FBT001 (the value itself)
    """A bool."""
    return Node(BOOL, int(v))


def number(v: int) -> Node:
    """A signed int."""
    return Node(INT, v & 0xFFFFFFFF)


def table(**fields: Node) -> Node:
    """A map."""
    return Node(DICT, fields=fields)


def array(*items: Node) -> Node:
    """An array."""
    return Node(ARRAY, items=list(items))


def read(d: bytes) -> Node:
    """A document's root.

    Raises:
        ValueError: not a little-endian BYML of version 7, or a type this does not know.

    """
    if d[:4] != b"YB\x07\x00":
        msg = "not a BYML 7"
        raise ValueError(msg)

    def u32(o: int) -> int:
        return int(struct.unpack_from("<I", d, o)[0])

    def strings(off: int) -> list[str]:
        n = u32(off) >> 8 if off else 0
        at = [off + u32(off + 4 + 4 * i) for i in range(n)]
        return [d[o : d.index(b"\0", o)].decode() for o in at]

    keys, strs = strings(u32(4)), strings(u32(8))

    def value(kind: int, raw: int) -> Node:
        if kind == STRING:
            return text(strs[raw])
        if kind in WIDE:
            return Node(kind, wide=d[raw : raw + 8])
        if kind in {ARRAY, DICT}:
            return node(raw)
        if kind in {BOOL, INT, 0xD2, 0xD3, 0xFF}:
            return Node(kind, raw)
        msg = f"a BYML value of type {kind:#x}"
        raise ValueError(msg)

    def node(off: int) -> Node:
        kind, n = d[off], u32(off) >> 8
        if kind == ARRAY:
            vals = off + 4 + ((n + 3) & ~3)
            return array(*(value(d[off + 4 + i], u32(vals + 4 * i)) for i in range(n)))
        out = Node(DICT)
        for i in range(n):
            word = u32(off + 4 + 8 * i)
            out.fields[keys[word & 0xFFFFFF]] = value(word >> 24, u32(off + 8 + 8 * i))
        return out

    return node(u32(12))


def key_of(n: Node) -> tuple[object, ...]:
    """A node's whole content: equal ones are written once."""
    return (
        n.kind,
        n.raw,
        n.text,
        n.wide,
        tuple(key_of(x) for x in n.items),
        tuple((k, key_of(v)) for k, v in sorted(n.fields.items())),
    )


def write(root: Node) -> bytes:
    """A document's bytes: the tables sorted, equal arrays and maps shared."""
    keys: set[str] = set()
    strs: set[str] = set()

    def names(n: Node) -> None:
        if n.kind == STRING:
            strs.add(n.text)
        keys.update(n.fields)
        for c in (*n.items, *n.fields.values()):
            names(c)

    names(root)
    out = bytearray(16)

    def pad() -> None:
        while len(out) % 4:
            out.append(0)

    def strings(values: set[str]) -> tuple[int, dict[str, int]]:
        ordered = sorted(values, key=str.encode)
        if not ordered:
            return 0, {}
        off, raw = len(out), [v.encode() + b"\0" for v in ordered]
        out.extend(struct.pack("<I", KEYS | len(ordered) << 8))
        at = 4 + 4 * (len(ordered) + 1)
        for r in (*raw, b""):
            out.extend(struct.pack("<I", at))
            at += len(r)
        out.extend(b"".join(raw))
        pad()
        return off, {v: i for i, v in enumerate(ordered)}

    keys_off, key_at = strings(keys)
    strs_off, str_at = strings(strs)
    done: dict[tuple[object, ...], int] = {}

    def put(n: Node) -> int:
        """An array or map, then what it holds: its offset."""
        k = key_of(n)
        if k in done:
            return done[k]
        off = done[k] = len(out)
        named = sorted(n.fields.items(), key=lambda kv: kv[0].encode())
        kids = n.items or [v for _, v in named]
        out.extend(struct.pack("<I", n.kind | len(kids) << 8))
        if n.kind == ARRAY:
            out.extend(bytes(c.kind for c in kids))
            pad()
        slots = []
        for i, c in enumerate(kids):
            if n.kind == DICT:
                out.extend(struct.pack("<I", key_at[named[i][0]] | c.kind << 24))
            slots.append(len(out))
            out.extend(b"\0\0\0\0")
        for at, c in zip(slots, kids):
            if c.kind == STRING:
                raw = str_at[c.text]
            elif c.kind in WIDE:
                raw = len(out)
                out.extend(c.wide)
            else:
                raw = put(c) if c.kind in {ARRAY, DICT} else c.raw
            struct.pack_into("<I", out, at, raw)
        return off

    root_off = put(root)
    struct.pack_into("<2sH3I", out, 0, b"YB", 7, keys_off, strs_off, root_off)
    return bytes(out)
