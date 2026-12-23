"""The campfire and the quests in an installation: install, update's way back, make reload; without a game.

A made-up checkout, app and data folder with another mod's RomFS files and the player's own data in it. The build, the
campfire's generator and tools/zn are small programs that run for real; the generator itself, over the real game's
files, is optional/campfire's (gen/place.py).
"""

from __future__ import annotations

import contextlib
import hashlib
import io
import json
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from typing import TYPE_CHECKING, Any
from unittest import mock

REPO = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(REPO / "tools"))
from zonai import campfire, common, game, install, isolation, reload, update, world  # noqa: E402  (found by the line above)

if TYPE_CHECKING:
    from collections.abc import Iterator

EVENT, TEXTS, TABLE = (
    "Event/EventFlow/DmF_SY_Camp.101.bfevfl.zs",
    "Mals/EUen.Product.142.sarc.zs",
    "System/Resource/T.zs",
)
FIRE = "Pack/Actor/FireWood.pack.zs"
# gen/place.py's place: its files over the mods folder's, their originals, the whole manifest (BREAK: how it ends)
PLACE = """import hashlib, os, pathlib, shutil, sys
game, mods, kept, new = map(pathlib.Path, sys.argv[1:])
names = ["%s", "%s", "%s", "%s"]
lines = (mods / "manifest.tsv").read_text().splitlines() if (mods / "manifest.tsv").is_file() else ["# head"]
if os.environ.get("BREAK") == "late": names.append("Mals/none")
for n in names:
    a, b, o = mods / n, new / "mods" / n, new / "originals" / n
    b.parent.mkdir(parents=True, exist_ok=True); o.parent.mkdir(parents=True, exist_ok=True)
    was = a.read_text() if a.is_file() else ""
    if (kept / n).is_file(): shutil.copy2(kept / n, o)
    elif "+campfire" not in was: o.write_text(was) if was else o.with_suffix(".none").write_text("none")
    if n == "Mals/none": break
    b.write_text(was.replace("+campfire", "") + "+campfire")
    lines = [x for x in lines if x.split("\\t")[0] != n]
    lines.append(f"{n}\\t{b.stat().st_size}\\t{hashlib.sha256(b.read_bytes()).hexdigest()}\\t-")
if os.environ.get("BREAK") == "error": sys.exit("x would lose another mod's: y")
(new / "mods/manifest.tsv").write_text("\\n".join(lines) + "\\n")
print("\\n".join(names))
""" % (EVENT, FIRE, TEXTS, TABLE)
READER = """import argparse, pathlib
ap = argparse.ArgumentParser(); ap.add_argument("out", type=pathlib.Path); ap.add_argument("--romfs"); a = ap.parse_args()
for n in ("rails", "places", "finds", "quests"): (a.out / f"{n}.txt").write_text(f"{n} of the game\\n")
"""
ZN = """#!/bin/sh
echo "$@" >> "$(dirname "$0")/asked"
case "$1" in state) [ -f "$(dirname "$0")/state" ] || { echo "no socket" >&2; exit 1; }; cat "$(dirname "$0")/state";; esac
exit $(cat "$(dirname "$0")/code" 2>/dev/null || echo 0)
"""
STATE = "state sdk:  generation 1 (start version)\nstate   sdk: in, on\n"
OWN = "main+0x3000 theirs"


def write(path: Path, text: str = "x") -> Path:
    """A file, its folders made."""
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text)
    return path


def tree(folder: Path) -> dict[str, str]:
    """Every file's content by its name."""
    return {str(p.relative_to(folder)): p.read_text(errors="replace") for p in folder.rglob("*") if p.is_file()}


class Base(unittest.TestCase):
    """The checkout, the app, the installation."""

    def setUp(self) -> None:
        """All made up; what reads the game's code or signs the app is left out."""
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.top = Path(folder.name).resolve()
        self.root, self.app, self.data = self.top / "checkout", self.top / "Game.app", self.top / "data"
        self.zonai, self.mods = self.data / "zonai", self.data / "mods/v143"
        for name in world.READERS:
            write(self.root / name, READER if name == "tools/gen/world.py" else "")
        for name in ("gamedata.txt", "durability.txt", "sheaths.txt"):
            write(self.root / "data/game" / name)
        write(self.root / "data/names.txt", "main+0x10 ours\n")
        write(self.root / "optional/campfire/names.txt", "# its own\nmain+0x20 docommand 0x1\nmain+0x28 equip 0x2\n")
        write(self.root / "optional/campfire/gen/place.py", PLACE)
        write(self.root / "optional/campfire/build.mk")
        write(self.root / "build/libzonai.dylib")
        for name in common.LIBRARIES:
            write(self.root / f"build/mods/{name}.dylib", f"new {name}")
        write(self.root / "tools/zn", ZN).chmod(0o755)
        write(self.app / "Contents/Resources/totk/rewritten/v143/main.patched.bin", "\1" * 64)
        for name in ("runtime-index.bin", "romfs.bin"):
            write(self.app / world.ROMFS / name)
        self.camp_builds = True
        here = {"DATA": self.data, "LIB_HOME": self.zonai / "libzonai.dylib", "MODS_HOME": self.zonai / "mods"}
        quiet = {
            n: lambda *_a, **_k: True for n in ("write_nodes", "write_enums", "write_typings", "bow_icons", "set_lib")
        }
        for module, parts in (
            (install, {"ROOT": self.root, "run": self.run_program, **here, **quiet}),
            (campfire, {"ROOT": self.root, "run": self.run_program}),
            (world, {"ROOT": self.root, "reader_python": lambda: sys.executable}),
            (campfire, {"reader_python": lambda: sys.executable}),
            (reload, {"ROOT": self.root, "DATA": self.data, "MODS_HOME": self.zonai / "mods"}),
        ):
            patch = mock.patch.multiple(module, **parts)
            patch.start()
            self.addCleanup(patch.stop)
        patch = mock.patch.dict(os.environ)
        patch.start()
        self.addCleanup(patch.stop)
        os.environ.pop("ZONAI_SOCK", None)
        self.said = ""

    def run_program(self, *args: object, **options: Any) -> subprocess.CompletedProcess[str]:  # noqa: ANN401 (run's own)
        """The build stood in for: the SDK with the campfire made when asked for; everything else as it is."""
        if args[0] != "make":
            return common.run(*args, **options)
        if "campfire-sdk" in args:
            if not self.camp_builds:
                return subprocess.CompletedProcess([], 2)
            write(self.root / "build/campfire/mods/sdk.dylib", "new sdk " + common.CAMPFIRE.decode())
        return subprocess.CompletedProcess([], 0)

    def players(self) -> None:
        """What an installation has of others: another mod's files and lines, scripts, settings, saves, a library."""
        write(self.mods / TEXTS, "other mod's texts")
        write(self.mods / "Font/other.zs", "a font")
        write(self.mods / "manifest.tsv", f"# made by hand\nFont/other.zs\t6\tab\t-\n{TEXTS}\t17\tcd\tef\n")
        write(self.data / "profile/save/slot_00/progress.sav", "the player's save")
        write(self.data / "zonai-mods.txt", "korok_map")
        write(self.zonai / "zonai-values.txt", "a = 1")
        write(self.zonai / "scripts/mine.ts", "mine")
        write(self.zonai / "mods/entity_source.dylib", "a library")
        write(self.zonai / "names.txt", f"{OWN}\n")

    def install(self, **how: bool) -> int:
        """zn.py install: its exit."""
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            try:
                install.install(self.app, **how)
            except SystemExit as e:
                self.said = out.getvalue()
                return int(e.code or 0)
        self.said = out.getvalue()
        return 0

    def listed(self) -> dict[str, str]:
        """manifest.tsv: each file's sha256."""
        lines = (self.mods / "manifest.tsv").read_text().splitlines()
        return {line.split("\t")[0]: line.split("\t")[2] for line in lines if line.count("\t") == 3}

    def camp(self) -> None:
        """The campfire is whole: its SDK, names, files, each listed as it is."""
        self.assertTrue(common.has_campfire(self.zonai / "mods/sdk.dylib"))
        names = (self.zonai / "names.txt").read_text().splitlines()
        self.assertEqual([n for n in names if n.split()[1] in {"docommand", "equip"}], campfire.names())
        for name in (EVENT, FIRE, TEXTS, TABLE):
            data = (self.mods / name).read_bytes()
            self.assertEqual(data.count(b"+campfire"), 1, name)
            self.assertEqual(self.listed()[name], hashlib.sha256(data).hexdigest())
        self.assertTrue(campfire.current(self.app, self.data))


class Install(Base):
    """zn.py install."""

    def test_fresh(self) -> None:
        """On a Mac without anything: the quests, and with --campfire all it needs; without it none of it."""
        self.assertEqual(self.install(), 0)
        self.assertEqual((self.zonai / "quests.txt").read_text(), "quests of the game\n")
        self.assertFalse(common.has_campfire(self.zonai / "mods/sdk.dylib"))
        self.assertFalse(self.mods.exists())
        self.assertNotIn("docommand", (self.zonai / "names.txt").read_text())
        shutil.rmtree(self.data)
        self.assertEqual(self.install(camp=True), 0)
        self.camp()
        self.assertEqual((self.zonai / "quests.txt").read_text(), "quests of the game\n")

    def test_players_data(self) -> None:
        """What others have stays: every file not the campfire's as it was, theirs in a shared one, their manifest lines."""
        self.players()
        before = tree(self.data)
        self.assertEqual(self.install(camp=True), 0)
        self.camp()
        after = tree(self.data)
        changed = {k for k in before if after.get(k) != before[k]}
        self.assertEqual(changed, {f"mods/v143/{TEXTS}", "mods/v143/manifest.tsv", "zonai/names.txt"})
        self.assertEqual((self.mods / TEXTS).read_text(), "other mod's texts+campfire")
        self.assertEqual((self.data / campfire.ORIGINALS / TEXTS).read_text(), "other mod's texts")
        manifest = (self.mods / "manifest.tsv").read_text()
        self.assertTrue(manifest.startswith("# made by hand\nFont/other.zs\t6\tab\t-\n"))
        self.assertIn(OWN, (self.zonai / "names.txt").read_text())

    def test_again(self) -> None:
        """Kept by a later install without the option; not made again when whole, made again when one is not."""
        self.players()
        self.install(camp=True)
        once = tree(self.data)
        self.assertEqual(self.install(), 0)
        self.assertEqual(tree(self.data), once)
        self.assertNotIn("making the campfire's files", self.said)
        for harm in (
            lambda: (self.mods / FIRE).unlink(),
            lambda: write(self.mods / TEXTS, "another mod's newer texts"),
            lambda: write(self.mods / "manifest.tsv", "# made by hand\nFont/other.zs\t6\tab\t-\n"),
            lambda: write(self.root / "optional/campfire/pages.h", "changed"),
        ):
            harm()
            self.assertEqual(self.install(), 0)
            self.assertIn("making the campfire's files", self.said)
            self.camp()
        self.assertEqual((self.mods / TEXTS).read_text(), "another mod's newer texts+campfire")
        self.assertEqual((self.data / campfire.ORIGINALS / TEXTS).read_text(), "other mod's texts")  # the first, once

    def test_cannot(self) -> None:
        """No Python, a generator that fails or leaves a file out, an SDK that does not build: nothing is changed."""
        self.players()
        before = tree(self.data)

        def refused(said: str) -> None:
            self.assertEqual(self.install(camp=True), 1)
            self.assertIn(said, self.said)
            self.assertEqual(tree(self.data), before)

        with mock.patch.object(campfire, "reader_python", lambda: None):
            refused("Python 3.14")
        for how, said in (("error", "would lose another mod's"), ("late", "were not made")):
            with mock.patch.dict(os.environ, {"BREAK": how}):
                refused(said)
        self.camp_builds = False
        refused("does not build")


class Update(Base):
    """What an update that failed puts back."""

    def test_back(self) -> None:
        """Every file as before: an installation that had the campfire, and one that had not."""
        self.players()
        for had in (False, True):
            with self.subTest(had=had):
                if had:
                    self.install(camp=True)
                    write(self.root / "optional/campfire/pages.h", "a newer generator")
                before = tree(self.data)
                dest = self.top / f"backup{had}"
                shutil.copytree(self.data, dest / "TOTK-data")
                self.assertEqual(self.install(camp=True), 0)
                write(self.mods / FIRE, "a newer build's")
                write(self.zonai / "scripts/meanwhile.ts", "saved meanwhile")
                self.assertNotEqual(tree(self.data), before)
                with mock.patch.multiple(update, DATA=self.data):
                    update.restore_written(dest)
                now = tree(self.data)
                self.assertEqual(now.pop("zonai/scripts/meanwhile.ts"), "saved meanwhile")
                (self.zonai / "scripts/meanwhile.ts").unlink()
                libraries = {
                    k for k in now if k.startswith("zonai/mods/") or k == "zonai/libzonai.dylib"
                }  # restore()'s
                self.assertEqual(
                    {k: v for k, v in now.items() if k not in libraries},
                    {k: v for k, v in before.items() if k not in libraries},
                )

    def test_session(self) -> None:
        """A check's session on such an installation: its names, what entity_source was found to be, the quests."""
        self.players()
        self.install(camp=True)
        write(self.zonai / "entity_source.txt", "verified")
        seen: list[Path] = []

        def check(copies: isolation.Copies, _out: Path) -> dict[str, object]:
            seen.append(copies.build)
            return {"passed": True, "checks": {}}

        runs = self.top / "runs"
        runs.mkdir()
        here = {"DATA": self.data, "LIB_HOME": self.zonai / "libzonai.dylib", "MODS_HOME": self.zonai / "mods"}
        with mock.patch.multiple(update, check=check, **here):
            self.assertEqual(update.check_failed(self.app, self.top, runs), "")
        self.assertEqual({n for n in game.OPTIONAL if (seen[0] / n).is_file()}, {"names.txt", "entity_source.txt"})
        self.assertIn("quests.txt", world.FILES)  # so a session has them as it has the rails


class Reload(Base):
    """make reload."""

    def setUp(self) -> None:
        """An installation whose map data is current, so that only the libraries are to be loaded."""
        super().setUp()
        self.install()
        self.asked = self.root / "tools/asked"

    def reload(self, state: str | None, *, force: bool = False) -> tuple[int, list[str]]:
        """It beside a game that answers so (None: none runs): its exit, what tools/zn was asked after the state."""
        self.asked.unlink(missing_ok=True)
        (self.root / "tools/state").unlink(missing_ok=True)
        if state is not None:
            write(self.root / "tools/state", state)
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            try:
                code = reload.reload(self.app, force=force)
            except SystemExit as e:
                code = int(e.code or 0)
        self.said = out.getvalue()
        lines = self.asked.read_text().splitlines()
        self.assertEqual(lines[0], "state")
        return code, lines[1:]

    def sdks(self, lines: list[str]) -> set[str]:
        """The sdk.dylib builds asked for."""
        return {word for line in lines for word in line.split() if word.endswith("/sdk.dylib")}

    def test_campfire_stays(self) -> None:
        """A game whose SDK has the campfire gets that build, in or out, on or off; every other library as before."""
        camp = str(self.root / "build/campfire/mods/sdk.dylib")
        for line in ("in, on", "in, off", "out: no place x"):
            with self.subTest(line):
                code, lines = self.reload(f"{STATE}state   campfire: {line}\n")
                self.assertEqual((code, len(lines), self.sdks(lines)), (0, 1, {camp}))
                self.assertTrue(common.has_campfire(Path(camp)))
                self.assertEqual({Path(w).stem for w in lines[0].split()[1:]}, common.LIBRARIES)
        self.assertTrue(self.reload(f"{STATE}state   campfire: in, on\n", force=True)[1][0].startswith("reload! "))

    def test_unloaded(self) -> None:
        """The SDK is unloaded now, but the game starts with one that has it: the installation's, or the session's."""
        sdk = write(self.zonai / "mods/sdk.dylib", common.CAMPFIRE.decode())
        self.assertIn("/campfire/", *self.sdks(self.reload("state sdk: unloaded\n")[1]))
        session = self.top / "session"
        write(session / "mods/sdk.dylib", "ordinary")
        with mock.patch.dict(os.environ, {"ZONAI_SOCK": str(session / "settings/zonai/dev.sock")}):
            self.assertNotIn("/campfire/", *self.sdks(self.reload(STATE)[1]))  # a session's own, whatever is installed
            write(session / "mods/sdk.dylib", sdk.read_text())
            self.assertIn("/campfire/", *self.sdks(self.reload(STATE)[1]))

    def test_ordinary(self) -> None:
        """A game without it gets the ordinary SDK."""
        code, lines = self.reload(STATE)
        self.assertEqual((code, self.sdks(lines)), (0, {str(self.root / "build/mods/sdk.dylib")}))

    def test_nothing_loaded(self) -> None:
        """No answer, one that says nothing, or an SDK that does not build: nothing at all is loaded."""
        for state in (None, "", "error: busy\n"):
            code, lines = self.reload(state)
            self.assertEqual((code, lines), (1, []))
            self.assertIn("nothing loaded", self.said)
        self.camp_builds = False
        self.assertEqual(self.reload(f"{STATE}state   campfire: in, on\n"), (1, []))

    def test_world(self) -> None:
        """New map data loads the SDK again: the same one, the quests with it."""
        (self.zonai / "quests.txt").unlink()
        code, lines = self.reload(f"{STATE}state   campfire: in, on\n")
        self.assertEqual((code, len(lines)), (0, 2))
        self.assertEqual(self.sdks(lines), {str(self.root / "build/campfire/mods/sdk.dylib")})
        self.assertEqual((self.zonai / "quests.txt").read_text(), "quests of the game\n")

    def test_make(self) -> None:
        """The Makefile's reload goes this way, with FORCE too, and loads nothing by itself."""
        for force, option in (("", ""), ("FORCE=1", " --force")):
            said = subprocess.run(
                ["make", "-n", "-o", "all", "reload", *([force] if force else [])],
                cwd=REPO, check=True, capture_output=True, text=True,
            ).stdout  # fmt: skip
            last = said.strip().splitlines()[-1]
            self.assertEqual(last, f"python3 tools/zn.py reload{option}")
            self.assertNotIn("tools/zn reload", said)


if __name__ == "__main__":
    unittest.main()
