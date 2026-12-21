#!/usr/bin/env python3.14
"""Event flowcharts (.bfevfl, version 3) read whole, and changed by adding to them; the game's dictionaries made.

A file (little-endian; a pointer is a u64 file offset until the game relocates it): a header, its flowcharts (the
game's have one) and timelines, each found by name through a dictionary (DIC), a string pool (STR: each string a u16
length, its bytes, a NUL) and a relocation table (RELT: every pointer's place, 32 places to an entry). A flowchart:
its actors (a name, actions, queries, parameters), its events (an actor's action; a switch on an actor's query, with
its cases; a fork and its join; a sub flow: an entry point of this flowchart or another) and its entry points, by
name. An event's or an actor's parameters are a container: a DIC of names, each an item of a type (int, bool, float,
string, their arrays, an argument of the entry point), a string's text right after its item.

A DIC is Nintendo's radix tree (as BFRES has): each entry a bit of its name to test (from the last character's lowest
bit up), the entries to go to for a 0 and for a 1, and its name. dic() makes one as the game's tools do: check makes
each of the game's again from its names, and each is its own bytes.

A change keeps every byte of the file and adds after its string pool: the new strings, then the arrays that grow (the
actors, the events, an actor's actions and queries) copied with their new entries, the new parameter containers, and
the relocation table made again from every pointer (check: made again from a file's own pointers it is the file's
own). The old arrays stay where they were, nothing pointing at them.

tools/re/evfl.py show <file>      a flowchart's actors, its events (a line each) and its entry points
tools/re/evfl.py check [regex]    every flowchart of the game's (Event/EventFlow) read; its relocation table and
                                  dictionaries made again (each its own bytes), and the flowchart copied whole into
                                  new arrays and containers, then read back the same
"""

from __future__ import annotations

import json
import re
import struct
import sys
from dataclasses import dataclass, field
from pathlib import Path
from typing import TYPE_CHECKING, Union

if TYPE_CHECKING:
    from collections.abc import Iterable

MAGIC, VERSION, BOM = b"BFEVFL\0\0", 0x300, 0xFEFF
NONE = 0xFFFF  # no event, no entry point
ACTION, SWITCH, FORK, JOIN, SUBFLOW = range(5)  # an event's kinds
KINDS = ("action", "switch", "fork", "join", "subflow")
ACTOR, EVENT, ENTRY, CASE, DIC_ENTRY = 0x38, 0x28, 0x20, 8, 0x10  # sizes
ITEM = 0x10  # a container item's header: its type, its count, a DIC (a container's only)
ARGUMENT, CONTAINER, INT, BOOL, FLOAT, STRING, WSTRING, INTS, BOOLS, FLOATS, STRINGS, WSTRINGS, ACTOR_ID = range(13)
TRUE = 0x80000001  # a bool's true (false: 0)
NO_BIT = 0xFFFFFFFF  # a DIC's root entry's bit
SLOTS = 32  # pointers to a relocation entry


class Arg(str):  # noqa: FURB189 (a str the writer tells apart by its type, read and written as text)
    """An item of the argument type: the entry point's variable of this name."""

    __slots__ = ()


@dataclass(frozen=True)
class ActorRef:
    """An item of the actor type: an actor by its name and sub name."""

    name: str
    sub: str


Value = Union[bool, int, float, str, ActorRef, list[int], list[bool], list[float], list[str], "dict[str, Value]"]
Params = Union[int, "dict[str, Value]", None]  # an existing container's offset, a new container's items, none


class EvflError(ValueError):
    """Not a file, or not a change, these functions handle."""


def align(n: int, to: int) -> int:
    """N rounded up to a multiple of to."""
    return n + (-n) % to


# ---- dictionaries ----
def bit(name: bytes, n: int) -> int:
    """A name's bit n: bit n % 8 of its (n // 8)th character from the end (0 past its start)."""
    i = n >> 3
    return (name[-1 - i] >> (n & 7)) & 1 if i < len(name) else 0


def first_difference(a: bytes, b: bytes) -> int:
    """The lowest bit two different names differ in.

    Raises:
        EvflError: the same name twice.

    """
    for n in range(8 * max(len(a), len(b))):
        if bit(a, n) != bit(b, n):
            return n
    msg = f"the same name twice: {a!r}"
    raise EvflError(msg)


def dic(names: list[str]) -> list[tuple[int, int, int]]:
    """A DIC's entries, the root first: each its bit, its entry for a 0, its entry for a 1 (names in the given order).

    The root (bit NO_BIT) leads to the first entry through its 0. Looking a name up from the root: while the next
    entry's bit is above this one's, go to that entry's 0 or 1 by the name's bit; the entry reached is the name's.
    """
    keys = [b"", *(n.encode() for n in names)]
    bits, zero, one = [NO_BIT], [0], [0]

    def child(at: int, key: bytes) -> int:
        return one[at] if bit(key, bits[at]) else zero[at]

    def higher(a: int, b: int) -> bool:  # b's bit above a's (the root's, NO_BIT, below every other)
        return (-1 if bits[b] == NO_BIT else bits[b]) > (-1 if bits[a] == NO_BIT else bits[a])

    for new in range(1, len(keys)):
        key = keys[new]
        at, nxt = 0, zero[0]
        while higher(at, nxt):
            at, nxt = nxt, child(nxt, key)
        b = first_difference(key, keys[nxt])
        at, nxt = 0, zero[0]
        while higher(at, nxt) and bits[nxt] < b:
            at, nxt = nxt, child(nxt, key)
        bits.append(b)
        zero.append(new if not bit(key, b) else nxt)
        one.append(new if bit(key, b) else nxt)
        if at == 0:
            zero[0] = new
        elif bit(key, bits[at]):
            one[at] = new
        else:
            zero[at] = new
    return list(zip(bits, zero, one))


def relocations(slots: Iterable[int], at: int, size: int) -> bytes:
    """A relocation table at at for pointers in these places, covering the file's first size bytes."""
    places = sorted(set(slots))
    entries: list[tuple[int, int]] = []
    i = 0
    while i < len(places):
        base, mask = places[i], 0
        while i < len(places) and places[i] < base + 8 * SLOTS:
            mask |= 1 << ((places[i] - base) // 8)
            i += 1
        entries.append((base, mask))
    head = b"RELT" + struct.pack("<3I", at, 1, 0) + struct.pack("<Q4I", 0, 0, size, 0, len(entries))
    return head + b"".join(struct.pack("<2I", b, m) for b, m in entries)


# ---- the model ----
@dataclass
class Actor:
    """A flowchart's actor: its names, its actions and queries (by name), its parameters."""

    name: str
    sub: str = ""
    argument: str = ""
    actions: list[str] = field(default_factory=list)
    queries: list[str] = field(default_factory=list)
    params: Params = None
    entry: int = NONE  # its argument's entry point
    cut: int = 1
    at: int = 0  # its entry's place in the file (0: a new actor)
    lists: tuple[int, int] = (0, 0)  # the file's arrays of its actions and queries
    read: tuple[list[str], list[str]] = ([], [])  # the actions and queries the file has


@dataclass
class Event:
    """A flowchart's event: its kind and what that kind has."""

    name: str
    kind: int
    next: int = NONE  # an action's, join's or sub flow's next event
    actor: int = NONE  # an action's or switch's actor
    item: int = NONE  # its action or query, by index in the actor's
    params: Params = None
    cases: list[tuple[int, int]] = field(default_factory=list)  # a switch's (value, event)
    forks: list[int] = field(default_factory=list)  # a fork's events
    join: int = NONE  # a fork's join
    flowchart: str = ""  # a sub flow's flowchart ("": this one)
    entry: str = ""  # a sub flow's entry point
    raw: bytes = b""  # the file's 0x28 bytes (empty: a new event)
    read: list[tuple[int, int]] = field(default_factory=list)  # a switch's cases as the file has them


@dataclass
class EntryPoint:
    """A flowchart's entry point: its first event, its sub flows' events, its variables (name: (type, value))."""

    name: str
    main: int
    subflows: list[int]
    variables: dict[str, tuple[int, int]]


class Evfl:
    """An event flowchart file: its first flowchart read whole, changed by adding to it, built again."""

    def __init__(self, data: bytes) -> None:
        """The file's bytes.

        Raises:
            EvflError: not a version 3 BFEVFL with a flowchart.

        """
        if data[:8] != MAGIC or self._u32(data, 8) != VERSION or self._u16(data, 0xC) != BOM:
            msg = "not a little-endian version 3 bfevfl"
            raise EvflError(msg)
        self.d = bytes(data)
        if not self.u16(0x20):
            msg = "no flowchart"
            raise EvflError(msg)
        self.fc = self.u64(self.u64(0x28))
        self.relt = self.u32(0x18)
        self.name = self.string(self.u64(self.fc + 0x20))
        self.actors = [self._actor(self.u64(self.fc + 0x28) + ACTOR * i) for i in range(self.u16(self.fc + 0x10))]
        self.events = [self._event(self.u64(self.fc + 0x30) + EVENT * i) for i in range(self.u16(self.fc + 0x16))]
        self.entries = self._entries()
        self.pool = self._pool()

    # -- reading --
    @staticmethod
    def _u16(d: bytes, at: int) -> int:
        return int(struct.unpack_from("<H", d, at)[0])

    @staticmethod
    def _u32(d: bytes, at: int) -> int:
        return int(struct.unpack_from("<I", d, at)[0])

    def u16(self, at: int) -> int:
        """A u16 of the file's."""
        return self._u16(self.d, at)

    def u32(self, at: int) -> int:
        """A u32 of the file's."""
        return self._u32(self.d, at)

    def u64(self, at: int) -> int:
        """A u64 of the file's (a pointer)."""
        return int(struct.unpack_from("<Q", self.d, at)[0])

    def string(self, ptr: int) -> str:
        """The string a pointer leads to (its u16 length, its text), "" for none."""
        return self.d[ptr + 2 : ptr + 2 + self.u16(ptr)].decode() if ptr else ""

    def names(self, ptr: int) -> list[str]:
        """A DIC's names, in order (its root left out)."""
        if not ptr or self.d[ptr : ptr + 4] != b"DIC ":
            return []
        return [self.string(self.u64(ptr + 8 + DIC_ENTRY * (i + 1) + 8)) for i in range(self.u32(ptr + 4))]

    def dic_entries(self, ptr: int) -> list[tuple[int, int, int]]:
        """A DIC's entries as the file has them: each its bit, its entry for a 0 and for a 1 (the root first)."""
        n = self.u32(ptr + 4)
        return [struct.unpack_from("<I2H", self.d, ptr + 8 + DIC_ENTRY * i) for i in range(n + 1)]

    def item(self, ptr: int) -> Value:
        """A container item's value (a container: its items by name).

        Raises:
            EvflError: an item of a type not handled.

        """
        kind, n, at = self.d[ptr], self.u16(ptr + 2), ptr + ITEM
        if kind == CONTAINER:
            return self.container(ptr)
        if kind in {ARGUMENT, STRING, STRINGS, ACTOR_ID}:
            texts = [self.string(self.u64(at + 8 * i)) for i in range(n)]
            if kind == ACTOR_ID:
                return ActorRef(texts[0], texts[1])
            return Arg(texts[0]) if kind == ARGUMENT else texts[0] if kind == STRING else texts
        if kind in {INT, INTS}:
            ints = list(struct.unpack_from(f"<{n}i", self.d, at))
            return ints[0] if kind == INT else ints
        if kind in {BOOL, BOOLS}:
            bools = [bool(v) for v in struct.unpack_from(f"<{n}I", self.d, at)]
            return bools[0] if kind == BOOL else bools
        if kind in {FLOAT, FLOATS}:
            floats = list(struct.unpack_from(f"<{n}f", self.d, at))
            return floats[0] if kind == FLOAT else floats
        msg = f"an item of type {kind} at {ptr:#x}"
        raise EvflError(msg)

    def container(self, ptr: int) -> dict[str, Value]:
        """A container's items by name ({} for none)."""
        if not ptr:
            return {}
        keys = self.names(self.u64(ptr + 8))
        return {keys[i]: self.item(self.u64(ptr + ITEM + 8 * i)) for i in range(self.u16(ptr + 2))}

    def params(self, params: Params) -> dict[str, Value]:
        """An actor's or event's parameters by name."""
        return self.container(params) if isinstance(params, int) else dict(params or {})

    def _strings(self, ptr: int, n: int) -> list[str]:
        return [self.string(self.u64(ptr + 8 * i)) for i in range(n)] if ptr else []

    def _actor(self, a: int) -> Actor:
        acts, queries = self.u64(a + 0x18), self.u64(a + 0x20)
        return Actor(
            self.string(self.u64(a)),
            self.string(self.u64(a + 8)),
            self.string(self.u64(a + 0x10)),
            self._strings(acts, self.u16(a + 0x30)),
            self._strings(queries, self.u16(a + 0x32)),
            self.u64(a + 0x28),
            self.u16(a + 0x34),
            self.u16(a + 0x36),
            a,
            (acts, queries),
            (self._strings(acts, self.u16(a + 0x30)), self._strings(queries, self.u16(a + 0x32))),
        )

    def _event(self, e: int) -> Event:
        ev = Event(self.string(self.u64(e)), self.d[e + 8], raw=self.d[e : e + EVENT])
        a, b, c, p = self.u16(e + 0xA), self.u16(e + 0xC), self.u16(e + 0xE), self.u64(e + 0x10)
        if ev.kind in {ACTION, JOIN, SUBFLOW}:
            ev.next = a
        if ev.kind in {ACTION, SWITCH}:
            ev.actor, ev.item, ev.params = b, c, p
        if ev.kind == SWITCH:
            cases = self.u64(e + 0x18)
            ev.cases = [(self.u32(cases + CASE * i), self.u16(cases + CASE * i + 4)) for i in range(a)]
            ev.read = list(ev.cases)
        elif ev.kind == FORK:
            ev.join, ev.forks = b, [self.u16(p + 2 * i) for i in range(a)]
        elif ev.kind == SUBFLOW:
            ev.params, ev.flowchart, ev.entry = p, self.string(self.u64(e + 0x18)), self.string(self.u64(e + 0x20))
        return ev

    def _entries(self) -> list[EntryPoint]:
        out = []
        at = self.u64(self.fc + 0x40)
        for i, name in enumerate(self.names(self.u64(self.fc + 0x38))):
            p = at + ENTRY * i
            subs, n = self.u64(p), self.u16(p + 0x18)
            keys, defs = self.names(self.u64(p + 8)), self.u64(p + 0x10)
            variables = {k: (self.u16(defs + 0x10 * j + 0xA), self.u32(defs + 0x10 * j)) for j, k in enumerate(keys)}
            out.append(EntryPoint(name, self.u16(p + 0x1C), [self.u16(subs + 2 * j) for j in range(n)], variables))
        return out

    def _pool(self) -> dict[str, int]:
        """The string pool's strings: each text's place."""
        at = self.d.find(b"STR ", self.fc)
        if at < 0:
            return {}
        out: dict[str, int] = {}
        p = at + 0x14
        for _ in range(self.u32(at + 0x10)):
            out.setdefault(self.string(p), p)
            p += align(2 + self.u16(p) + 1, 2)
        return out

    def covered(self) -> int:
        """The bytes the relocation table's first section covers (the file's up to the end of its strings)."""
        return self.u32(self.relt + 0x10 + 0xC)

    def slots(self) -> list[int]:
        """The places of every pointer in the file (its relocation table's)."""
        sections = self.u32(self.relt + 8)
        out = []
        for s in range(sections):
            sec = self.relt + 0x10 + 0x18 * s
            first, n = self.u32(sec + 0x10), self.u32(sec + 0x14)
            entries = self.relt + 0x10 + 0x18 * sections + 8 * first
            for e in range(n):
                base, mask = self.u32(entries + 8 * e), self.u32(entries + 8 * e + 4)
                out += [base + 8 * k for k in range(SLOTS) if mask >> k & 1]
        return out

    def dics(self) -> list[int]:
        """The places of the file's DICs (the flowcharts', the containers', the entry points')."""
        out = [self.u64(0x30), self.u64(0x40), self.u64(self.fc + 0x38)]
        seen: set[int] = set()

        def walk(ptr: int) -> None:
            if ptr and ptr not in seen and self.d[ptr] == CONTAINER:
                seen.add(ptr)
                out.append(self.u64(ptr + 8))
                for i in range(self.u16(ptr + 2)):
                    walk(self.u64(ptr + ITEM + 8 * i))

        for a in self.actors:
            walk(a.params if isinstance(a.params, int) else 0)
        for e in self.events:
            walk(e.params if isinstance(e.params, int) else 0)
        at = self.u64(self.fc + 0x40)
        out += [self.u64(at + ENTRY * i + 8) for i in range(len(self.entries)) if self.u16(at + ENTRY * i + 0x1A)]
        return [p for p in out if p]

    # -- changing --
    def actor(self, name: str, params: dict[str, Value] | None = None) -> int:
        """The actor of this name's index (no sub name), a new one with these parameters when there is none."""
        for i, a in enumerate(self.actors):
            if a.name == name and not a.sub:
                return i
        self.actors.append(Actor(name, params=dict(params or {})))
        return len(self.actors) - 1

    def action(self, actor: int, name: str) -> int:
        """The actor's action of this name's index, added when it has none."""
        acts = self.actors[actor].actions
        if name not in acts:
            acts.append(name)
        return acts.index(name)

    def query(self, actor: int, name: str) -> int:
        """The actor's query of this name's index, added when it has none."""
        queries = self.actors[actor].queries
        if name not in queries:
            queries.append(name)
        return queries.index(name)

    def _new_name(self) -> str:
        """A new event's name: Event and the next number after the flowchart's."""
        numbers = [int(m.group(1)) for m in (re.fullmatch(r"Event(\d+)", e.name) for e in self.events) if m]
        return f"Event{max(numbers, default=-1) + 1}"

    def add_action(self, actor: str, action: str, params: dict[str, Value], nxt: int = NONE) -> int:
        """A new event: the actor's action (both added when the flowchart lacks them), then nxt: its index."""
        a = self.actor(actor)
        self.events.append(Event(self._new_name(), ACTION, nxt, a, self.action(a, action), dict(params)))
        return len(self.events) - 1

    def add_switch(self, actor: str, query: str, params: dict[str, Value], cases: dict[int, int]) -> int:
        """A new event: a switch on the actor's query, each value's event: its index."""
        a = self.actor(actor)
        ev = Event(self._new_name(), SWITCH, actor=a, item=self.query(a, query), params=dict(params))
        ev.cases = sorted(cases.items())
        self.events.append(ev)
        return len(self.events) - 1

    def build(self) -> bytes:
        """The file with every change: the old bytes, then the new strings, arrays, containers and relocations."""
        return _Builder(self).build()


# ---- building ----
class _Builder:
    """The changed file put together: the new parts after the string pool, their pointers relocated."""

    def __init__(self, ev: Evfl) -> None:
        self.ev = ev
        self.out = bytearray(ev.d[: ev.relt])
        self.slots = set(ev.slots())
        self.strings: dict[str, int] = {}

    def ptr(self, at: int, target: int) -> None:
        """A pointer written at at, its place relocated (none for 0)."""
        struct.pack_into("<Q", self.out, at, target)
        if target:
            self.slots.add(at)
        else:
            self.slots.discard(at)

    def put(self, data: bytes, to: int = 8) -> int:
        """Bytes added at the end (aligned to to): their place."""
        self.out += b"\0" * ((-len(self.out)) % to)
        at = len(self.out)
        self.out += data
        return at

    def text(self, s: str) -> int:
        """A string's place: the pool's, or one added."""
        if s in self.ev.pool:
            return self.ev.pool[s]
        if s not in self.strings:
            raw = s.encode()
            self.strings[s] = self.put(struct.pack("<H", len(raw)) + raw + b"\0", 2)
        return self.strings[s]

    def texts(self) -> None:
        """Every string the new parts need, added before them (so the parts' places follow)."""
        for a in self.ev.actors:
            for s in (a.name, a.sub, a.argument, *a.actions, *a.queries):
                self.text(s)
        for e in self.ev.events:
            if not e.raw:
                for s in (e.name, e.flowchart, e.entry):
                    self.text(s)
            for p in (e.params,):
                if isinstance(p, dict):
                    self._keys(p)
        for a in self.ev.actors:
            if isinstance(a.params, dict):
                self._keys(a.params)

    def _keys(self, items: dict[str, Value]) -> None:
        self.text("")
        for k, v in items.items():
            self.text(k)
            if isinstance(v, dict):
                self._keys(v)

    def dic(self, keys: list[str]) -> int:
        """A DIC of these names added: its place."""
        entries = dic(keys)
        at = self.put(b"DIC " + struct.pack("<I", len(keys)) + b"\0" * (DIC_ENTRY * len(entries)))
        for i, (b, zero, one) in enumerate(entries):
            e = at + 8 + DIC_ENTRY * i
            struct.pack_into("<I2H", self.out, e, b, zero, one)
            self.ptr(e + 8, self.text(["", *keys][i]))
        return at

    def item(self, value: Value) -> int:
        """A container item added (a string's text right after it): its place (_kind refuses a value not handled)."""
        if isinstance(value, dict):
            return self.container(value)
        kind, values = _kind(value)
        if kind in {ARGUMENT, STRING, STRINGS, ACTOR_ID}:
            at = self.put(struct.pack("<BxHIQ", kind, len(values), 0, 0) + b"\0" * (8 * len(values)))
            for i, s in enumerate(values):
                raw = str(s).encode()
                self.ptr(at + ITEM + 8 * i, self.put(struct.pack("<H", len(raw)) + raw + b"\0"))
            return at
        fmt = {INT: "i", INTS: "i", BOOL: "I", BOOLS: "I", FLOAT: "f", FLOATS: "f"}[kind]
        packed = [TRUE if v is True else 0 if v is False else v for v in values]
        return self.put(struct.pack(f"<BxHIQ{len(values)}{fmt}", kind, len(values), 0, 0, *packed))

    def container(self, items: dict[str, Value]) -> int:
        """A container of these items added: its place."""
        at = self.put(struct.pack("<BxHIQ", CONTAINER, len(items), 0, 0) + b"\0" * (8 * len(items)))
        self.ptr(at + 8, self.dic(list(items)))
        for i, v in enumerate(items.values()):
            self.ptr(at + ITEM + 8 * i, self.item(v))
        return at

    def params(self, params: Params) -> int:
        """An existing container's place, or a new one added."""
        return self.container(params) if isinstance(params, dict) else params or 0

    def array(self, texts: list[str]) -> int:
        """An array of string pointers added: its place (0 for none)."""
        if not texts:
            return 0
        at = self.put(b"\0" * (8 * len(texts)))
        for i, s in enumerate(texts):
            self.ptr(at + 8 * i, self.text(s))
        return at

    def actors(self) -> int:
        """The actors' array added (each one's lists new when they grew): its place."""
        ev = self.ev
        rows = []
        for a in ev.actors:
            same = a.at and a.read == (a.actions, a.queries)
            lists = a.lists if same else (self.array(a.actions), self.array(a.queries))
            rows.append((a, lists, self.params(a.params)))
        at = self.put(b"\0" * (ACTOR * len(rows)))
        for i, (a, (acts, queries), params) in enumerate(rows):
            p = at + ACTOR * i
            for off, target in ((0, self.text(a.name)), (8, self.text(a.sub)), (0x10, self.text(a.argument))):
                self.ptr(p + off, target)
            self.ptr(p + 0x18, acts)
            self.ptr(p + 0x20, queries)
            self.ptr(p + 0x28, params)
            struct.pack_into("<4H", self.out, p + 0x30, len(a.actions), len(a.queries), a.entry, a.cut)
        return at

    def event(self, at: int, e: Event) -> None:
        """An event's 0x28 bytes written at at: an existing one's own with its next and cases, or a new one's."""
        if e.raw:
            self.out[at : at + EVENT] = e.raw
            for k in range(0, EVENT, 8):  # its pointers, now here
                target = struct.unpack_from("<Q", e.raw, k)[0]
                if k == 0 or (target and k >= ITEM):  # its name, then its pointers from 0x10
                    self.ptr(at + k, target)
        else:
            self.ptr(at, self.text(e.name))
            self.out[at + 8] = e.kind
        if e.kind in {ACTION, JOIN, SUBFLOW}:
            struct.pack_into("<H", self.out, at + 0xA, e.next)
        if e.kind in {ACTION, SWITCH} and not e.raw:
            struct.pack_into("<2H", self.out, at + 0xC, e.actor, e.item)
        if e.kind == SWITCH:
            struct.pack_into("<H", self.out, at + 0xA, len(e.cases))

    def events(self) -> int:
        """The events' array added: its place.

        Raises:
            EvflError: a new fork or sub flow (not handled).

        """
        ev = self.ev
        parts = []
        for e in ev.events:
            params = self.params(e.params) if not e.raw or isinstance(e.params, dict) else -1
            cases = 0
            if e.kind == SWITCH and (not e.raw or e.read != e.cases):
                cases = self.put(b"".join(struct.pack("<IHxx", v, n) for v, n in e.cases))
            parts.append((params, cases))
        if any(e.kind in {FORK, SUBFLOW} and not e.raw for e in ev.events):
            msg = "a new fork or sub flow: not handled"
            raise EvflError(msg)
        at = self.put(b"\0" * (EVENT * len(ev.events)))
        for i, (e, (params, cases)) in enumerate(zip(ev.events, parts)):
            p = at + EVENT * i
            self.event(p, e)
            if params >= 0 and e.kind in {ACTION, SWITCH, SUBFLOW}:
                self.ptr(p + 0x10, params)
            if cases:
                self.ptr(p + 0x18, cases)
        return at

    def build(self) -> bytes:
        """The whole file."""
        ev = self.ev
        self.texts()
        actors, events = self.actors(), self.events()
        fc = ev.fc
        self.ptr(fc + 0x28, actors)
        self.ptr(fc + 0x30, events)
        counts = (len(ev.actors), sum(len(a.actions) for a in ev.actors), sum(len(a.queries) for a in ev.actors))
        struct.pack_into("<4H", self.out, fc + 0x10, *counts, len(ev.events))
        size = len(self.out)
        relt = self.put(b"")
        self.out += relocations(self.slots, relt, size)
        struct.pack_into("<2I", self.out, 0x18, relt, len(self.out))
        return bytes(self.out)


def _kind(value: Value) -> tuple[int, list[object]]:
    """An item's type and its values.

    Raises:
        EvflError: a value of a type not handled.

    """
    if isinstance(value, Arg):
        return ARGUMENT, [str(value)]
    if isinstance(value, ActorRef):
        return ACTOR_ID, [value.name, value.sub]
    scalars: list[tuple[type, int, int]] = [(bool, BOOL, BOOLS), (int, INT, INTS), (float, FLOAT, FLOATS)]
    scalars.append((str, STRING, STRINGS))
    for typ, one, many in scalars:
        if isinstance(value, typ):
            return one, [value]
        if isinstance(value, list) and value and all(isinstance(v, typ) for v in value):
            return many, list(value)
    msg = f"a value not handled: {value!r}"
    raise EvflError(msg)


# ---- the commands ----
def describe(ev: Evfl, i: int) -> str:
    """An event as a line: its index, kind, name, where it goes, its actor's action or query and its parameters."""
    e = ev.events[i]
    head = f"{i:4} {KINDS[e.kind]:7} {e.name:12}"
    params = json.dumps(ev.params(e.params), ensure_ascii=False)
    if e.kind in {ACTION, SWITCH}:
        a = ev.actors[e.actor]
        what = f"{a.name}.{(a.actions if e.kind == ACTION else a.queries)[e.item]} {params}"
        return f"{head} {what} -> {e.next if e.kind == ACTION else e.cases}"
    if e.kind == FORK:
        return f"{head} {e.forks} join {e.join}"
    if e.kind == SUBFLOW:
        return f"{head} {e.flowchart}::{e.entry} {params} -> {e.next}"
    return f"{head} -> {e.next}"


def show(data: bytes) -> None:
    """A flowchart's actors, events and entry points, printed."""
    ev = Evfl(data)
    print(f"flowchart {ev.name}: {len(ev.actors)} actors, {len(ev.events)} events")
    for i, a in enumerate(ev.actors):
        print(f"actor {i} {a.name} {a.sub!r} actions {a.actions} queries {a.queries}")
    for i in range(len(ev.events)):
        print(describe(ev, i))
    for p in ev.entries:
        print(f"entry {p.name}: event {p.main}, sub flows {p.subflows}, variables {p.variables}")


Row = tuple[object, ...]  # an actor or an event as plain values


def event_rows(ev: Evfl) -> list[Row]:
    """Each event as plain values (its parameters read), in order."""
    return [
        (e.name, e.kind, e.next, e.actor, e.item, ev.params(e.params), e.cases, e.forks, e.join, e.flowchart, e.entry)
        for e in ev.events
    ]


def model(ev: Evfl) -> list[object]:
    """What a flowchart says, as plain values (its events' and actors' parameters read): for comparing two."""
    actors = [(a.name, a.sub, a.argument, a.actions, a.queries, ev.params(a.params), a.entry, a.cut) for a in ev.actors]
    return [ev.name, actors, event_rows(ev), [(p.name, p.main, p.subflows, p.variables) for p in ev.entries]]


def copied(data: bytes) -> bytes:
    """A flowchart built again with all of it new.

    Every actor's lists and parameters, every event's parameters and cases written anew, as a change writes its own.
    """
    ev = Evfl(data)
    for a in ev.actors:
        a.params, a.read = ev.params(a.params) or None, ([], [])
    for e in ev.events:
        if e.kind in {ACTION, SWITCH, SUBFLOW}:
            e.params = ev.params(e.params) or None
        e.read = []
    return ev.build()


def check_one(data: bytes) -> list[str]:
    """What is wrong with one flowchart's reading, its tables made again, and its copy: nothing when all is right."""
    ev = Evfl(data)
    wrong = []
    if relocations(ev.slots(), ev.relt, ev.covered()) != data[ev.relt :]:
        wrong.append("its relocation table made again differs")
    wrong += [f"its DIC at {p:#x} made again differs" for p in ev.dics() if dic(ev.names(p)) != ev.dic_entries(p)]
    if model(Evfl(copied(data))) != model(ev):
        wrong.append("its copy reads differently")
    return wrong


def check(rx: str) -> None:
    """Every flowchart of the game's whose path matches, checked; a line for each wrong one, then the counts."""
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import romfs  # noqa: PLC0415 (Python 3.14, for the game's zstd: only this command reads the game)

    rom = romfs.Rom()
    paths = sorted(p for p in rom.files if p.startswith("Event/EventFlow/") and ".bfevfl" in p and re.search(rx, p))
    good = bad = timelines = 0
    for path in paths:
        try:
            wrong = check_one(rom.read(path))
        except EvflError as e:
            if str(e) == "no flowchart":
                timelines += 1
                continue
            wrong = [str(e)]
        if wrong:
            bad += 1
            print(f"{path}: {'; '.join(wrong)}")
        else:
            good += 1
    print(f"evfl: {good} flowcharts right, {bad} wrong, {timelines} of timelines only")
    if bad:
        sys.exit(1)


def main() -> None:
    """The command line."""
    args = sys.argv[1:]
    if args[:1] == ["show"] and len(args) == 2:  # noqa: PLR2004 (the command and its file)
        show(Path(args[1]).read_bytes())
    elif args[:1] == ["check"]:
        check(args[1] if len(args) > 1 else ".")
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main()
