"""A generator's RomFS mod beside the player's others: its files built on theirs, their originals kept, sizes set.

The files go to the RomFS mods folder (<data>/mods/v143), each built on what was there: the kept original, else the mods
folder's own (another mod's), else the game's. A mod that shares its files with others (message packs) gives strip (its
own changes taken out of a file): it builds on the mods folder's file with its changes taken out, so another mod's stay,
and removing takes out only its own (the original back when nothing else is left). Before a file is first written, the
mods folder's copy is kept in <data>/zonai/romfs/originals (or a note that there was none); removing puts it back. The
runtime loads only the files manifest.tsv names (each with its size, sha256 and its original's): each written file gets
its line, and a file the mods folder had not loses it on removal. The resource size table is shared by every mod: only
the written files' entries change (each file's new size and the game's own slack for it), and removing sets those
entries back.
"""

from __future__ import annotations

import hashlib
import shutil
import sys
from collections.abc import Callable
from pathlib import Path
from typing import TYPE_CHECKING

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "re"))  # romfs.py, layout.py
import layout

if TYPE_CHECKING:
    import romfs

DATA = Path.home() / "Library/Application Support/MacNativeGames/TOTK"
MODS = DATA / "mods/v143"
ORIGINALS = DATA / "zonai/romfs/originals"
TABLE = "System/Resource/ResourceSizeTable.Product.143.Nin_NX_NVN.rsizetable.zs"
MANIFEST_HEAD = "# path\tsize\tsha256\toriginal_sha256"

Ours = Callable[[str, bytes], bool]  # whether a file (its path, its bytes) already is this mod's
Strip = Callable[[str, bytes], "bytes | None"]  # a file without this mod's changes (None: not one it shares)


def table_name(path: str) -> str:
    """A file's name in the resource size table: its path without .zs."""
    return path.removesuffix(".zs")


class RomfsMod:
    """Files of one mod in the mods folder."""

    def __init__(
        self, rom: romfs.Rom, mods: Path, ours: Ours, strip: Strip | None = None, originals: Path = ORIGINALS
    ) -> None:
        """The mods folder, how to tell this mod's files, how to take its changes out, where originals are kept."""
        self.rom, self.mods, self.ours, self.strip, self.originals = rom, mods, ours, strip, originals

    def decode(self, path: str, raw: bytes) -> tuple[bytes, int]:
        """A stored file's bytes and its zstd dictionary (0: none or not compressed)."""
        return layout.unzstd(self.rom, raw) if path.endswith(".zs") else (raw, 0)

    def encode(self, path: str, data: bytes, dictionary: int) -> bytes:
        """Bytes as the file stores them."""
        return layout.tozstd(self.rom, data, dictionary) if path.endswith(".zs") else data

    def source(self, path: str) -> tuple[bytes, int]:
        """The file to build on.

        The mods folder's without this mod's changes (a shared file), else the kept original, else the mods folder's
        (not this mod's), else the game's.
        """
        kept, there = self.originals / path, self.mods / path
        if self.strip and there.is_file():
            data, d = self.decode(path, there.read_bytes())
            stripped = self.strip(path, data)
            if stripped is not None:
                return stripped, d
        if kept.is_file():
            return self.decode(path, kept.read_bytes())
        if there.is_file() and not kept.with_suffix(".none").is_file():  # none kept: the mods folder's is this one's
            data, d = self.decode(path, there.read_bytes())
            if not self.ours(path, data):
                return data, d
        return self.decode(path, self.rom.raw(path))

    def keep(self, paths: list[str]) -> None:
        """The mods folder's files (or a note that there were none) kept, once, before anything is written."""
        for path in paths:
            kept, there = self.originals / path, self.mods / path
            none = kept.with_suffix(".none")
            if kept.is_file() or none.is_file():
                continue
            kept.parent.mkdir(parents=True, exist_ok=True)
            if there.is_file():
                if path != TABLE and self.ours(path, self.decode(path, there.read_bytes())[0]):
                    sys.exit(f"romfs_mod: {there} already is this mod's, and its original is not kept")
                shutil.copy2(there, kept)
            else:
                none.write_text("the mods folder had none\n")

    def base(self, path: str) -> bytes:
        """The file the mods build on, as it was before any of them: the kept original, else the game's."""
        kept = self.originals / path
        return self.decode(path, kept.read_bytes() if kept.is_file() else self.rom.raw(path))[0]

    def base_aligns(self, path: str) -> dict[str, int]:
        """An archive's members' alignments, as the file the mods build on (base) shows them.

        A changed archive is written with these, never with those its changed offsets show, so a change taken out
        gives the same file again.
        """
        return layout.sarc_read(self.base(path))[1]

    def shared_left(self, path: str) -> int | None:
        """A shared file with only this mod's changes taken out, when another mod's stay in it: its new size.

        None when it is not one: its original goes back, as for a file of its own.
        """
        dest, kept = self.mods / path, self.originals / path
        if not self.strip or not dest.is_file():
            return None
        data, d = self.decode(path, dest.read_bytes())
        stripped = self.strip(path, data)
        if stripped is None:
            return None
        if kept.is_file():
            original: bytes | None = self.decode(path, kept.read_bytes())[0]
        elif kept.with_suffix(".none").is_file():
            original = self.decode(path, self.rom.raw(path))[0]
        else:
            original = None
        if stripped == original:
            return None
        self.put(path, stripped, d)
        return len(stripped)

    def put(self, path: str, data: bytes, dictionary: int) -> None:
        """A file into the mods folder (written whole, then moved in place), its manifest line updated."""
        raw = self.encode(path, data, dictionary)
        dest = self.mods / path
        dest.parent.mkdir(parents=True, exist_ok=True)
        tmp = dest.with_name(dest.name + ".new")
        tmp.write_bytes(raw)
        tmp.replace(dest)
        self.manifest(path, raw)

    def manifest(self, path: str, raw: bytes | None) -> None:
        """A file's line in the mods folder's manifest.tsv (raw None: the line taken out).

        The manifest alone makes the runtime's RomFS overlay: a file without a line is not loaded. A line holds the
        file's size and sha256, and its original's (the game's stored file's; "-" for a file the game lacks).
        """
        man = self.mods / "manifest.tsv"
        lines = man.read_text().splitlines() if man.is_file() else [MANIFEST_HEAD]
        at = next((i for i, line in enumerate(lines) if line.split("\t")[0] == path), len(lines))
        kept = [line for line in lines if line.split("\t")[0] != path]
        if raw is not None:
            original = hashlib.sha256(self.rom.raw(path)).hexdigest() if path in self.rom.files else "-"
            kept.insert(at, "\t".join([path, str(len(raw)), hashlib.sha256(raw).hexdigest(), original]))  # its place
        man.write_text("\n".join(kept) + "\n")

    def _table(self) -> tuple[bytes, int]:
        there = self.mods / TABLE
        return self.decode(TABLE, there.read_bytes() if there.is_file() else self.rom.raw(TABLE))

    def sizes(self, new: dict[str, int]) -> None:
        """The size table's entries for files of new sizes: each the new size and the game's own slack for it."""
        self.keep([TABLE])
        table, d = self._table()
        game = self.decode(TABLE, self.rom.raw(TABLE))[0]
        for path, size in new.items():
            entry = layout.restbl_get(game, table_name(path))
            if entry is None:
                continue
            slack = entry - len(self.decode(path, self.rom.raw(path))[0])
            now = layout.restbl_get(table, table_name(path)) or 0
            table = layout.restbl_set(table, table_name(path), max(size + slack, now))  # another mod's larger kept
        self.put(TABLE, table, d)

    def remove(self, paths: list[str]) -> None:
        """The files' originals back, and their size table entries as the original table had them.

        A shared file keeps the other mods' changes: only this mod's are taken out, its size table entry as sizes()
        makes it for what is left.
        """
        shared: dict[str, int] = {}
        for path in paths:
            kept, dest = self.originals / path, self.mods / path
            left = self.shared_left(path)
            if left is not None:
                shared[path] = left
            elif kept.is_file():
                shutil.copy2(kept, dest)
                self.manifest(path, dest.read_bytes())
            elif kept.with_suffix(".none").is_file():
                dest.unlink(missing_ok=True)
                self.manifest(path, None)
        if not (self.mods / TABLE).is_file():
            return
        table, d = self._table()
        kept = self.originals / TABLE
        before = self.decode(TABLE, kept.read_bytes() if kept.is_file() else self.rom.raw(TABLE))[0]
        game = self.decode(TABLE, self.rom.raw(TABLE))[0]
        for path in paths:
            entry = layout.restbl_get(before, table_name(path))
            if entry is None:
                continue
            if path in shared:
                slack = (layout.restbl_get(game, table_name(path)) or 0) - len(self.decode(path, self.rom.raw(path))[0])
                entry = max(shared[path] + slack, entry)  # the other mods' as their sizes() made it
            table = layout.restbl_set(table, table_name(path), entry)
        self.put(TABLE, table, d)
