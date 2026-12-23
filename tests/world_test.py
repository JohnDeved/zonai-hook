"""The map data made by itself (tools/zonai/world.py): install, update, make reload's step and a session, without a game.

A made-up app, home and checkout in a temporary folder: the reader there writes what the app's index says and counts its
runs. The build, the other generators, the app's signature and the socket are stood in for.
"""

from __future__ import annotations

import contextlib
import io
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

REPO = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(REPO / "tools"))
from zonai import game, install, update, world  # noqa: E402  (the package is found by the line above)

READER = """import argparse, pathlib
ap = argparse.ArgumentParser()
ap.add_argument("out", type=pathlib.Path)
ap.add_argument("--romfs", type=pathlib.Path)
a = ap.parse_args()
with (pathlib.Path(__file__).parent / "runs").open("a") as f:
    f.write("run\\n")
text = (a.romfs / "runtime-index.bin").read_text()
(a.out / "rails.txt").write_text("" if text == "nothing" else f"R 1 0 Enemy_Dragon_Fire\\n0 0 0\\n1 1 1\\n{text}\\n")
if text == "broken":
    raise SystemExit("romfs: not a SARC pack")
(a.out / "places.txt").write_text(f"places {text}\\n")
(a.out / "finds.txt").write_text(f"finds {text}\\n")
"""


def ok(*_args: object, **_options: object) -> subprocess.CompletedProcess[str]:
    """A program that went well."""
    return subprocess.CompletedProcess([], 0, "", "")


class WorldTest(unittest.TestCase):
    """Each way the SDK gets onto a Mac, and each state the map data can be in."""

    def setUp(self) -> None:
        """A checkout, an app and a home that has never seen Zonai Hook."""
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.top = Path(folder.name).resolve()
        self.root, self.app, self.data = self.top / "checkout", self.top / "Game.app", self.top / "data"
        self.home = self.data / "zonai"
        for name in world.READERS:
            self.file(self.root / name, READER if name.endswith("gen/world.py") else "")
        for name in ("build/libzonai.dylib", "build/mods/sdk.dylib", "build/mods/scripts.dylib", "data/names.txt"):
            self.file(self.root / name, "")
        for name in ("gamedata.txt", "durability.txt", "sheaths.txt"):
            self.file(self.root / "data/game" / name, "")
        self.file(self.app / "Contents/Resources/totk/rewritten/v143/main.patched.bin", "")
        self.romfs = self.app / world.ROMFS
        self.file(self.romfs / "romfs.bin", "image")
        self.index("one")
        self.live: list[tuple[object, ...]] = []  # what make reload's step asks the running game
        self.said = ""
        real = world.run
        zn = self.root / "tools/zn"
        changes = [
            mock.patch.multiple(
                install,
                ROOT=self.root,
                DATA=self.data,
                LIB_HOME=self.home / "libzonai.dylib",
                MODS_HOME=self.home / "mods",
                ICONS=self.home / "icons",
                OLD_ICONS=self.home / "bow_fuse/icons",
                run=ok,
                set_lib=lambda *_a: None,
            ),
            mock.patch.multiple(
                world,
                ROOT=self.root,
                DATA=self.data,
                reader_python=lambda: sys.executable,
                run=lambda *a, **o: self.live.append(a) if a[0] == zn else real(*a, **o),
            ),
        ]
        for change in changes:
            change.start()
            self.addCleanup(change.stop)

    @staticmethod
    def file(path: Path, text: str) -> None:
        """A file and its folder."""
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding="utf-8")

    def index(self, text: str) -> None:
        """The app's files are others now."""
        self.file(self.romfs / "runtime-index.bin", text)

    def runs(self) -> int:
        """How often the reader ran."""
        log = self.root / "tools/gen/runs"
        return len(log.read_text(encoding="utf-8").splitlines()) if log.exists() else 0

    def install(self) -> None:
        """zn.py install, what it says kept."""
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            install.install(self.app)
        self.said = out.getvalue()
        self.assertIn("at its next start", self.said, "the install went to its end")

    def files(self) -> dict[str, bytes]:
        """The data folder's map data."""
        return {n: (self.home / n).read_bytes() for n in (*world.FILES, world.STAMP) if (self.home / n).exists()}

    def whole(self, text: str) -> None:
        """All of it there, of this game, and nothing left lying about."""
        for name in world.FILES:
            self.assertIn(text, (self.home / name).read_text(encoding="utf-8"))
        self.assertTrue(world.current(self.home, world.made_from(self.romfs)))
        self.assertEqual(list(self.home.glob(".world-*")), [])

    def test_clean_install_then_again(self) -> None:
        """Made without being asked for; the second install does not read the game again."""
        self.install()
        self.whole("one")
        times = [(self.home / n).stat().st_mtime_ns for n in world.FILES]
        self.install()
        self.assertEqual(self.runs(), 1)
        self.assertEqual(times, [(self.home / n).stat().st_mtime_ns for n in world.FILES])
        self.assertNotIn("map", self.said)

    def test_missing_cut_short_or_damaged(self) -> None:
        """One install puts it right."""
        self.install()
        for n, name in enumerate(world.FILES):
            for harm in (Path.unlink, lambda p: p.write_bytes(p.read_bytes()[:5]), lambda p: p.write_bytes(b"")):
                before = self.runs()
                harm(self.home / name)
                self.install()
                self.assertEqual(self.runs(), before + 1, f"{name} ({n})")
                self.whole("one")

    def test_from_before_the_stamp(self) -> None:
        """An older install's files say nothing of their game or reader: made once more."""
        self.install()
        (self.home / world.STAMP).unlink()
        self.install()
        self.assertEqual(self.runs(), 2)
        (self.home / world.STAMP).write_text("[", encoding="utf-8")
        self.install()
        self.assertEqual(self.runs(), 3)
        self.whole("one")

    def test_another_game_or_reader(self) -> None:
        """Out of date: made again."""
        self.install()
        self.index("two")
        self.install()
        self.whole("two")
        with (self.root / world.READERS[0]).open("a", encoding="utf-8") as f:
            f.write("# another reader\n")
        self.install()
        self.assertEqual(self.runs(), 3)

    def test_failures_keep_what_was_there(self) -> None:
        """What cannot be made ends no install, takes nothing away and says why and what to do."""
        self.install()
        before = self.files()
        for text, why in (("broken", "romfs: not a SARC pack"), ("nothing", "the game's files gave no rails.txt")):
            self.index(text)
            self.install()
            self.assertIn(why, self.said)
            self.assertIn("the ones from before stay", self.said)
            self.assertEqual(self.files(), before)
        with mock.patch.object(world, "reader_python", lambda: None):
            self.install()
        self.assertIn("brew install python@3.14", self.said)
        self.assertIn("the same command again makes it", self.said)
        self.assertNotIn("tools/gen", self.said)
        (self.romfs / "runtime-index.bin").unlink()
        self.install()
        self.assertIn("No such file or directory", self.said)
        self.assertEqual(self.files(), before)
        self.assertEqual(list(self.home.glob(".world-*")), [])

    def test_failure_on_a_clean_install_then_put_right(self) -> None:
        """Python 3.14 comes later: the same install makes it."""
        with mock.patch.object(world, "reader_python", lambda: None):
            self.install()
        self.assertEqual(self.files(), {})
        self.assertIn("answer nothing", self.said)
        self.install()
        self.whole("one")

    def test_update(self) -> None:
        """zn.py update over a real checkout of upstream: the app's new files, the new data, before the check."""
        git = ["git", "-c", "user.name=t", "-c", "user.email=t@localhost"]
        origin, upstream = self.top / "origin", self.top / "upstream"
        for args in (["init", "-q", "-b", "main", origin], ["-C", origin, "commit", "-q", "--allow-empty", "-m", "a"]):
            subprocess.run([*git, *args], check=True)
        subprocess.run([*git, "clone", "-q", origin, upstream], check=True)
        subprocess.run([*git, "-C", origin, "commit", "-q", "--allow-empty", "-m", "b"], check=True)
        self.install()
        seen: list[bool] = []

        def new_runtime(*_args: object) -> bool:
            self.index("two")
            return True

        def check(*_args: object) -> dict[str, object]:
            seen.append(world.current(self.home, world.made_from(self.romfs)))
            return {"passed": True, "checks": {}}

        save = self.top / "save"
        (save / "slot_00").mkdir(parents=True)
        (save / "slot_00/progress.sav").write_text("a save")
        there = mock.patch.multiple(
            update,
            UPSTREAM=upstream,
            DATA=self.data,
            LIB_HOME=self.home / "libzonai.dylib",
            MODS_HOME=self.home / "mods",
            RUNS=self.top / "runs",
            game_running=lambda: False,
            info=lambda _app: {},
            update_runtime=new_runtime,
            check=check,
            choose=lambda *_: "slot_00",
        )
        with there, contextlib.redirect_stdout(io.StringIO()):
            update.update(self.app, self.top / "backups", save, bench_too=False, force=False, no_install=False)
        self.assertEqual(seen, [True])
        self.whole("two")

    def test_reload(self) -> None:
        """make reload's step: an older install's folder gets the data and the SDK reads it; then nothing is done."""
        self.home.mkdir(parents=True)
        with mock.patch.dict(os.environ), contextlib.redirect_stdout(io.StringIO()):
            os.environ.pop("ZONAI_SOCK", None)
            world.live_world(self.app)
            world.live_world(self.app)
            self.whole("one")
            mods = self.root / "build/mods"
            self.assertEqual(
                self.live, [(self.root / "tools/zn", "reload!", mods / "sdk.dylib", mods / "scripts.dylib")]
            )
            session = self.top / "session/settings/zonai"
            os.environ["ZONAI_SOCK"] = str(session / "dev.sock")
            world.live_world(self.app)
        self.assertTrue(world.current(session, world.made_from(self.romfs)))
        self.assertEqual(len(self.live), 2)

    def test_session(self) -> None:
        """A check's or session's folder: the installed data copied, read from the game only where there is none."""
        folder = self.top / "session/zonai"
        with contextlib.redirect_stdout(io.StringIO()):
            self.assertTrue(world.write_world(self.app, folder, self.home))
            self.assertEqual(self.runs(), 1)
            self.assertTrue(world.write_world(self.app, self.home))
            (folder / "rails.txt").unlink()
            self.assertTrue(world.write_world(self.app, folder, self.home))
        self.assertEqual(self.runs(), 2)
        self.assertEqual((folder / world.STAMP).read_bytes(), (self.home / world.STAMP).read_bytes())
        self.assertIs(game.write_world, world.write_world)


if __name__ == "__main__":
    unittest.main()
