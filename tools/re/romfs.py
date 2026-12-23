#!/usr/bin/env python3.14
r"""The game's files (read only): the RomFS inside the app (romfs.bin and runtime-index.bin), its zstd packs and BYML.

tools/zn romfs <command> (Python 3.14 for compression.zstd). A path without "/" is an actor: Pack/Actor/<name>.pack.zs.
  ls <regex>                          the paths matching
  members <path>                      a pack's members, with their sizes
  dump <path> [member regex]          a BYML file, or a pack's BYML members, as JSON
  grep <text> <path regex>            the files (and members) whose bytes hold the text
  get <path> [member] -o <file>       the raw (decompressed) bytes
  msg <regex> [pack]                  messages (MSBT) whose label or text matches: member, label, text (tags as {g.t});
                                      the pack: Mals/USen.Product.*.sarc.zs
  icons <dir> [regex]                 UI/Tex/Icon's icons (actor names matching) as 144 px PNGs in dir, those not there
                                      yet (ASTC 4x4 deswizzled, decoded by ImageIO through sips)
  as <regex>                          animation sequences (AS/*.asb): each one's commands (their names), a line each
  evfl <regex>                        event flowcharts (Event/EventFlow/*.bfevfl) as JSON, a line each: their actors
                                      with their actions and queries, and each use of one with its parameters' types
"""

from __future__ import annotations

import argparse
import json
import re
import struct
import subprocess
import sys
import tempfile
from compression import zstd
from pathlib import Path
from typing import TYPE_CHECKING, BinaryIO, TypedDict

if TYPE_CHECKING:
    from collections.abc import Callable

ROMFS = Path("/Applications/Tears of the Kingdom.app/Contents/Resources/totk/extracted/v143/romfs")
Byml = dict[str, "Byml"] | list["Byml"] | str | int | float | bool | None
ARRAY, DICT, HASH32, HASH64 = 0xC0, 0xC1, 0x20, 0x21  # BYML node types


def read_index(path: Path) -> dict[str, tuple[int, int]]:
    """runtime-index.bin: each file's offset and size in romfs.bin."""
    data = path.read_bytes()
    magic, count, strings = struct.unpack_from("<8sQQ", data, 0)
    if magic != b"TOTKRFS1":
        sys.exit(f"romfs: {path} is not a TOTKRFS1 index")
    files = {}
    for i in range(count):
        offset, size, name, length = struct.unpack_from("<QQII", data, 24 + i * 24)
        files[data[strings + name : strings + name + length - 1].decode()] = (offset, size)
    return files


def sarc_members(data: bytes) -> dict[str, tuple[int, int]]:
    """A SARC pack's members: their start and end."""
    if data[:4] != b"SARC":
        sys.exit("romfs: not a SARC pack")
    header, _size, start = struct.unpack_from("<HxxII", data, 4)
    count = struct.unpack_from("<H", data, header + 6)[0]
    names = header + 12 + count * 16 + 8
    out = {}
    for i in range(count):
        _, attribute, lo, hi = struct.unpack_from("<4I", data, header + 12 + i * 16)
        offset = names + (attribute & 0xFFFFFF) * 4
        out[data[offset : data.index(0, offset, start)].decode()] = (start + lo, start + hi)
    return out


class Byml8:
    """A BYML document, either byte order ("YB": little-endian, "BY": big-endian, as the game data list)."""

    def __init__(self, d: bytes) -> None:
        """Its byte order, key and string tables.

        Raises:
            ValueError: not a BYML.

        """
        if d[:2] not in {b"YB", b"BY"}:
            msg = "not a BYML"
            raise ValueError(msg)
        self.d = d
        self.e = "<" if d[:2] == b"YB" else ">"
        keys_off, strs_off, self.root = self.u32s(4, 3)
        self.keys, self.strs = self.table(keys_off), self.table(strs_off)

    def u32s(self, off: int, n: int = 1) -> tuple[int, ...]:
        """N 32-bit words in the document's byte order."""
        return struct.unpack_from(f"{self.e}{n}I", self.d, off)

    def header(self, off: int) -> tuple[int, int]:
        """A node's type byte and its 24-bit count."""
        word = self.u32s(off)[0]
        return self.d[off], (word >> 8 if self.e == "<" else word & 0xFFFFFF)

    def table(self, off: int) -> list[str]:
        """A string table."""
        if not off:
            return []
        n = self.header(off)[1]
        offs = self.u32s(off + 4, n)
        return [self.d[off + o : self.d.index(b"\0", off + o)].decode("utf-8", "replace") for o in offs]

    def wide(self, kind: int, at: int) -> Byml:
        """A 64-bit value stored apart."""
        raw = self.d[at : at + 8]
        return struct.unpack(self.e + {0xD4: "q", 0xD5: "Q", 0xD6: "d"}[kind], raw)[0]  # type: ignore[no-any-return]

    def value(self, kind: int, raw: int) -> Byml:
        """One value by its type byte."""
        small: dict[int, Callable[[int], Byml]] = {
            0xA0: lambda r: self.strs[r],
            0xA1: lambda r: self.d[r + 4 : r + 4 + self.u32s(r)[0]].hex(),
            0xD0: bool,
            0xD1: lambda r: struct.unpack("<i", struct.pack("<I", r))[0],
            0xD2: lambda r: round(struct.unpack("<f", struct.pack("<I", r))[0], 6),
            0xD3: int,
            0xFF: lambda _r: None,
        }
        if kind in small:
            return small[kind](raw)
        if kind in {0xD4, 0xD5, 0xD6}:
            return self.wide(kind, raw)
        if kind in {ARRAY, DICT, HASH32, HASH64}:
            return self.node(raw)
        return f"<type {kind:#x}: {raw:#x}>"

    def hashed(self, off: int, n: int, width: int) -> dict[str, Byml]:
        """A dictionary by hash (BYML 7): n (hash, value) entries, then their type bytes."""
        step = width + 4
        types = self.d[off + 4 + n * step : off + 4 + n * step + n]
        out: dict[str, Byml] = {}
        for i in range(n):
            e = off + 4 + i * step
            h = int.from_bytes(self.d[e : e + width], "little" if self.e == "<" else "big")
            out[f"{h:#0{width * 2 + 2}x}"] = self.value(types[i], self.u32s(e + width)[0])
        return out

    def node(self, off: int) -> Byml:
        """An array or a dictionary."""
        kind, n = self.header(off)
        if kind == ARRAY:
            types = self.d[off + 4 : off + 4 + n]
            vals = off + 4 + ((n + 3) & ~3)
            return [self.value(types[i], self.u32s(vals + i * 4)[0]) for i in range(n)]
        if kind == DICT:
            out: dict[str, Byml] = {}
            for i in range(n):
                word, raw = self.u32s(off + 4 + i * 8, 2)
                k, t = (word & 0xFFFFFF, word >> 24) if self.e == "<" else (word >> 8, word & 0xFF)
                out[self.keys[k]] = self.value(t, raw)
            return out
        if kind in {HASH32, HASH64}:
            return self.hashed(off, n, 4 if kind == HASH32 else 8)
        return f"<node {kind:#x}>"

    def document(self) -> Byml:
        """The root node."""
        return self.node(self.root) if self.root else None


class Rom:
    """The app's RomFS and the zstd dictionaries its packs use."""

    def __init__(self, root: Path = ROMFS) -> None:
        """The index, the image and the dictionaries."""
        self.files = read_index(root / "runtime-index.bin")
        self.image: BinaryIO = (root / "romfs.bin").open("rb")
        self.dicts: dict[int, zstd.ZstdDict] = {}
        pack = zstd.decompress(self.raw("Pack/ZsDic.pack.zs"))
        for lo, hi in sarc_members(pack).values():
            d = zstd.ZstdDict(pack[lo:hi])
            self.dicts[d.dict_id] = d

    def raw(self, path: str) -> bytes:
        """A file's bytes as stored."""
        offset, size = self.files[path]
        self.image.seek(offset)
        return self.image.read(size)

    def read(self, path: str) -> bytes:
        """A file's bytes, decompressed."""
        data = self.raw(path)
        if not path.endswith(".zs"):
            return data
        info = zstd.get_frame_info(data)
        return (
            zstd.decompress(data, zstd_dict=self.dicts[info.dictionary_id])
            if info.dictionary_id
            else zstd.decompress(data)
        )


def resolve(rom: Rom, path: str) -> str:
    """A path, or an actor's pack for a bare name."""
    p = path if "/" in path else f"Pack/Actor/{path}.pack.zs"
    if p not in rom.files:
        sys.exit(f"romfs: no {p}")
    return p


def dump(rom: Rom, path: str, member: str) -> None:
    """A BYML file, or a pack's BYML members matching, as JSON."""
    data = rom.read(path)
    if data[:4] != b"SARC":
        print(json.dumps(Byml8(data).document(), indent=1, ensure_ascii=False))
        return
    rx = re.compile(member)
    for m, (lo, hi) in sorted(sarc_members(data).items()):
        if rx.search(m) and data[lo : lo + 2] in {b"YB", b"BY"}:
            print(f"### {m}")
            print(json.dumps(Byml8(data[lo:hi]).document(), indent=1, ensure_ascii=False))


def msbt_section(data: bytes, magic: bytes) -> bytes:
    """An MSBT section's data ("" when it has none)."""
    at = 0x20
    while at + 16 <= len(data):
        size = struct.unpack_from("<I", data, at + 4)[0]
        if data[at : at + 4] == magic:
            return data[at + 16 : at + 16 + size]
        at += 16 + ((size + 15) & ~15)
    return b""


def msbt_text(raw: bytes) -> str:
    """A UTF-16 message, its control tags (0x0e group type size params, 0x0f group type) as {group.type}."""
    out, i = [], 0
    while i + 1 < len(raw):
        c = struct.unpack_from("<H", raw, i)[0]
        if c == 0:
            break
        if c == MSBT_TAG:
            group, kind, size = struct.unpack_from("<3H", raw, i + 2)
            out.append(f"{{{group}.{kind}}}")
            i += 8 + size
        elif c == MSBT_TAG_END:
            group, kind = struct.unpack_from("<2H", raw, i + 2)
            out.append(f"{{/{group}.{kind}}}")
            i += 6
        else:
            out.append(chr(c))
            i += 2
    return "".join(out)


def msbt(data: bytes) -> dict[str, str]:
    """An MSBT file's messages by label."""
    labels, texts = msbt_section(data, b"LBL1"), msbt_section(data, b"TXT2")
    if not labels or not texts:
        return {}
    n = struct.unpack_from("<I", texts, 0)[0]
    offs = [*struct.unpack_from(f"<{n}I", texts, 4), len(texts)]
    out = {}
    for slot in range(struct.unpack_from("<I", labels, 0)[0]):
        count, at = struct.unpack_from("<II", labels, 4 + slot * 8)
        for _ in range(count):
            length = labels[at]
            name = labels[at + 1 : at + 1 + length].decode("utf-8", "replace")
            index = struct.unpack_from("<I", labels, at + 1 + length)[0]
            if index < n:
                out[name] = msbt_text(texts[offs[index] : offs[index + 1]])
            at += 1 + length + 4
    return out


def messages(rom: Rom, rx_text: str, pack_rx: str) -> None:
    """The messages whose label or text matches, from the first pack matching."""
    rx, prx = re.compile(rx_text), re.compile(pack_rx)
    pack = next((p for p in sorted(rom.files) if prx.search(p)), None)
    if pack is None:
        sys.exit(f"romfs: no pack matches {pack_rx}")
    outer = rom.read(pack)
    for m, (lo, hi) in sorted(sarc_members(outer).items()):
        if not m.endswith(".msbt"):
            continue
        for label, text in msbt(outer[lo:hi]).items():
            if rx.search(label) or rx.search(text):
                print(f"{m}: {label} = {text}")


MSBT_TAG, MSBT_TAG_END = 0x0E, 0x0F  # a message's control tag, its closing tag
SIPS = "/usr/bin/sips"
GOB_W, GOB_H, GOB = 64, 8, 512  # the Tegra block-linear layout: a GOB is 64 bytes by 8 rows
ASTC_4X4 = 0x2D  # BNTX format type (its low byte: 6 sRGB, 1 unorm)
GL_ASTC_4X4 = {6: 0x93D0, 1: 0x93B0}  # GL_COMPRESSED_SRGB8_ALPHA8_ASTC_4x4, GL_COMPRESSED_RGBA_ASTC_4x4
ICON_PX = 144  # the game's captured icons' size


def deswizzle(data: bytes, row_bytes: int, rows: int, block_height: int) -> bytes:
    """Block-linear (GOBs of 64 bytes x 8 rows, block_height GOBs tall) to linear rows, 16 bytes at a time."""
    gobs_wide = (row_bytes + GOB_W - 1) // GOB_W
    out = bytearray(row_bytes * rows)
    for y in range(rows):
        gy, yi = divmod(y, GOB_H)
        by, gb = divmod(gy, block_height)
        for x in range(0, row_bytes, 16):
            gx, xi = divmod(x, GOB_W)
            at = (by * gobs_wide * block_height + gx * block_height + gb) * GOB
            at += (xi // 32) * 256 + (yi // 2) * 64 + ((xi % 32) // 16) * 32 + (yi % 2) * 16
            out[y * row_bytes + x : y * row_bytes + x + 16] = data[at : at + 16]
    return bytes(out)


def bntx_ktx(d: bytes) -> bytes | None:
    """A BNTX's first texture (ASTC 4x4) as a KTX 1 file; None for another format."""
    brti = d.find(b"BRTI")
    brtd = d.find(b"BRTD")
    if brti < 0 or brtd < 0:
        return None
    fmt, _access, w, h, _depth, _arrays, bhl2 = struct.unpack_from("<7I", d, brti + 28)
    if fmt >> 8 != ASTC_4X4 or (fmt & 0xFF) not in GL_ASTC_4X4:
        return None
    bw, bh = (w + 3) // 4, (h + 3) // 4
    blocks = deswizzle(d[brtd + 16 :], bw * 16, bh, 1 << bhl2)
    header = b"\xabKTX 11\xbb\r\n\x1a\n" + struct.pack(
        "<13I", 0x04030201, 0, 1, 0, GL_ASTC_4X4[fmt & 0xFF], 0x1908, w, h, 0, 0, 1, 1, 0
    )
    return header + struct.pack("<I", len(blocks)) + blocks


def icons(rom: Rom, out: Path, actor_rx: str) -> None:
    """The icons as PNGs, those missing; sips decodes a batch of KTX files at once."""
    out.mkdir(parents=True, exist_ok=True)
    rx = re.compile(actor_rx)
    todo = []
    for p in sorted(rom.files):
        m = re.fullmatch(r"UI/Tex/Icon/(.+)\.bntx\.zs", p)
        if m and rx.search(m.group(1)) and not (out / f"{m.group(1)}.png").exists():
            todo.append((m.group(1), p))
    with tempfile.TemporaryDirectory() as tmp:
        batch = []
        for name, p in todo:
            ktx = bntx_ktx(rom.read(p))
            if ktx is not None:
                (Path(tmp) / f"{name}.ktx").write_bytes(ktx)
                batch.append(str(Path(tmp) / f"{name}.ktx"))
        for i in range(0, len(batch), 100):
            subprocess.run(
                [SIPS, "-s", "format", "png", "-Z", str(ICON_PX), *batch[i : i + 100], "--out", str(out)],
                capture_output=True,
                check=False,
            )
    print(f"{len(todo)} icons decoded into {out}")


# ---- event flowcharts (.bfevfl, version 3: little-endian, pointers as file offsets) ----
EVFL_TYPES = (
    *("argument", "container", "int", "bool", "float", "string", "wstring"),
    *("int[]", "bool[]", "float[]", "string[]", "wstring[]", "actor"),
)
EVFL_ACTION, EVFL_SWITCH = 0, 1  # an event's kinds that use an actor (an action; a switch on a query)
EVFL_ACTOR, EVFL_EVENT = 0x38, 0x28  # an actor's and an event's sizes
NO_INDEX = 0xFFFF


class EvflActor(TypedDict):
    """A flowchart's actor: its name, sub name, actions and queries."""

    name: str
    sub: str
    actions: list[str]
    queries: list[str]


class EvflUse(TypedDict):
    """An event's use of an actor's action or query, with its parameters' types."""

    actor: str
    kind: str
    name: str
    params: dict[str, str]


class EvflChart(TypedDict):
    """A flowchart: its name, actors and uses."""

    name: str
    actors: list[EvflActor]
    uses: list[EvflUse]


class Evfl:
    """An event flowchart: its actors (their actions and queries) and the events using them, with their parameters."""

    def __init__(self, data: bytes) -> None:
        """The file's bytes (a BFEVFL).

        Raises:
            ValueError: not a BFEVFL.

        """
        if data[:8] != b"BFEVFL\0\0":
            msg = "not a bfevfl"
            raise ValueError(msg)
        self.d = data

    def u16(self, at: int) -> int:
        """A u16."""
        return int(struct.unpack_from("<H", self.d, at)[0])

    def u64(self, at: int) -> int:
        """A u64 (a pointer)."""
        return int(struct.unpack_from("<Q", self.d, at)[0])

    def string(self, ptr: int) -> str:
        """A string where a pointer leads (u16 length, the text)."""
        return self.d[ptr + 2 : ptr + 2 + self.u16(ptr)].decode("utf-8", "replace") if ptr else ""

    def names(self, dic: int) -> list[str]:
        """A dictionary's names, in order (the root entry left out)."""
        count = int(struct.unpack_from("<I", self.d, dic + 4)[0]) if dic and self.d[dic : dic + 4] == b"DIC " else 0
        return [self.string(self.u64(dic + 8 + 16 * (i + 1) + 8)) for i in range(count)]

    def container(self, ptr: int) -> dict[str, str]:
        """A parameter container: each parameter's type."""
        if not ptr:
            return {}
        items = [self.u64(ptr + 0x10 + 8 * i) for i in range(self.u16(ptr + 2))]
        kinds = [EVFL_TYPES[self.d[k]] if self.d[k] < len(EVFL_TYPES) else "?" for k in items]
        return dict(zip(self.names(self.u64(ptr + 8)), kinds, strict=False))

    def strings(self, ptr: int, count: int) -> list[str]:
        """An array of string pointers."""
        return [self.string(self.u64(ptr + 8 * i)) for i in range(count)] if ptr else []

    def flowchart(self) -> EvflChart:
        """The first flowchart: its name, actors and uses ({actor, kind, name, params}); none in a timelines' file."""
        if not self.u16(0x20):
            return {"name": "", "actors": [], "uses": []}
        fc = self.u64(self.u64(0x28))
        actors: list[EvflActor] = []
        at = self.u64(fc + 0x28)
        for i in range(self.u16(fc + 0x10)):
            a = at + EVFL_ACTOR * i
            actors.append(
                {
                    "name": self.string(self.u64(a)),
                    "sub": self.string(self.u64(a + 8)),
                    "actions": self.strings(self.u64(a + 0x18), self.u16(a + 0x30)),
                    "queries": self.strings(self.u64(a + 0x20), self.u16(a + 0x32)),
                }
            )
        uses: list[EvflUse] = []
        events = self.u64(fc + 0x30)
        for i in range(self.u16(fc + 0x16)):
            e = events + EVFL_EVENT * i
            kind, actor, index = self.d[e + 8], self.u16(e + 0xC), self.u16(e + 0xE)
            if kind in {EVFL_ACTION, EVFL_SWITCH} and actor != NO_INDEX and actor < len(actors):
                listed = actors[actor]["actions"] if kind == EVFL_ACTION else actors[actor]["queries"]
                if index < len(listed):
                    uses.append(
                        {
                            "actor": actors[actor]["name"],
                            "kind": "action" if kind == EVFL_ACTION else "query",
                            "name": listed[index],
                            "params": self.container(self.u64(e + 0x10)),
                        }
                    )
        return {"name": self.string(self.u64(fc + 0x20)), "actors": actors, "uses": uses}


# ---- animation sequences (.asb, version 0x417): a 0x6C-byte header, then the commands, 0x30 bytes each ----
ASB_COMMANDS, ASB_POOL, ASB_HEADER, ASB_COMMAND = 0xC, 0x24, 0x6C, 0x30


def asb_commands(data: bytes) -> list[str]:
    """An animation sequence's commands by name (the names ASCommand / ASName take), in its order."""
    if data[:4] != b"ASB ":
        return []
    count, pool = struct.unpack_from("<I", data, ASB_COMMANDS)[0], struct.unpack_from("<I", data, ASB_POOL)[0]
    out = []
    for i in range(count):
        at = pool + struct.unpack_from("<I", data, ASB_HEADER + ASB_COMMAND * i)[0]
        end = data.find(b"\0", at)
        out.append(data[at:end].decode("utf-8", "replace") if at < len(data) and end > at else "")
    return out


def asb(rom: Rom, path_rx: str) -> None:
    """Each animation sequence matching: its commands, a line each ("<sequence> <command>")."""
    for path in sorted(p for p in rom.files if p.startswith("AS/") and ".asb" in p and re.search(path_rx, p)):
        stem = path.removeprefix("AS/").split(".")[0]
        for command in asb_commands(rom.read(path)):
            print(stem, command)


def evfl(rom: Rom, path_rx: str) -> None:
    """Each event flowchart matching, as a JSON line."""
    for path in sorted(p for p in rom.files if p.startswith("Event/EventFlow/") and ".bfevfl" in p):
        if re.search(path_rx, path):
            print(json.dumps({"file": path, **Evfl(rom.read(path)).flowchart()}))


def grep(rom: Rom, text: str, path_rx: str) -> None:
    """The files (and pack members) holding the text."""
    needle, rx = text.encode(), re.compile(path_rx)
    for p in sorted(rom.files):
        if not rx.search(p):
            continue
        try:
            data = rom.read(p)
        except (zstd.ZstdError, KeyError) as e:
            print(f"! {p}: {e}", file=sys.stderr)
            continue
        if needle not in data:
            continue
        if data[:4] == b"SARC":
            hits = sorted(m for m, (lo, hi) in sarc_members(data).items() if needle in data[lo:hi])
            print(f"{p}: {', '.join(hits)}")
        else:
            print(p)


def ls(rom: Rom, args: list[str]) -> None:
    """The paths matching."""
    rx = re.compile(args[0] if args else ".")
    print("\n".join(p for p in sorted(rom.files) if rx.search(p)))


def members(rom: Rom, args: list[str]) -> None:
    """A pack's members with their sizes."""
    for m, (lo, hi) in sorted(sarc_members(rom.read(resolve(rom, args[0]))).items()):
        print(f"{hi - lo:8d} {m}")


def get(rom: Rom, args: list[str], out: Path) -> None:
    """A file's (or a pack member's) bytes into out."""
    data = rom.read(resolve(rom, args[0]))
    if len(args) > 1:
        lo, hi = sarc_members(data)[args[1]]
        data = data[lo:hi]
    out.write_bytes(data)
    print(f"{len(data)} bytes -> {out}")


def second(args: list[str], default: str) -> str:
    """The second argument, or the default."""
    return args[1] if len(args) > 1 else default


COMMANDS: dict[str, Callable[[Rom, list[str], Path], None]] = {
    "ls": lambda rom, args, _o: ls(rom, args),
    "members": lambda rom, args, _o: members(rom, args),
    "dump": lambda rom, args, _o: dump(rom, resolve(rom, args[0]), second(args, ".")),
    "grep": lambda rom, args, _o: grep(rom, args[0], second(args, ".")),
    "icons": lambda rom, args, _o: icons(rom, Path(args[0]), second(args, ".")),
    "msg": lambda rom, args, _o: messages(rom, args[0], second(args, r"Mals/USen\.Product")),
    "evfl": lambda rom, args, _o: evfl(rom, args[0] if args else "."),
    "as": lambda rom, args, _o: asb(rom, args[0] if args else "."),
    "get": get,
}


def main() -> None:
    """The command line."""
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("cmd", choices=sorted(COMMANDS))
    ap.add_argument("args", nargs="*")
    ap.add_argument("-o", type=Path)
    ap.add_argument("--romfs", type=Path, default=ROMFS, help="another app's RomFS folder")
    a = ap.parse_args()
    COMMANDS[a.cmd](Rom(a.romfs), a.args, a.o)


if __name__ == "__main__":
    main()
