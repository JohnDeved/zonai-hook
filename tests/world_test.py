"""What install and update leave in the data folder, without a game: the map data (tools/zonai/world.py), also by make
reload's step and in a session; names.txt with a library's own names; a failed update put back.

A made-up app, home and checkout in a temporary folder: the reader there writes what the app's index says and counts its
runs. The build, the other generators, the app's signature and the socket are stood in for.
"""

from __future__ import annotations

import contextlib
import io
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

REPO = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(REPO / "tools"))
from zonai import campfire, game, install, reload, update, world  # noqa: E402  (the package is found by the line above)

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
(a.out / "quests.txt").write_text(f"quests {text}\\n")
"""


OWN = ["main+0x20 theirs 0xa9be7bfd", "main+0x3000 their_data"]  # an optional library's lines, a word of its own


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
        for name in ("build/libzonai.dylib", "build/mods/sdk.dylib", "build/mods/scripts.dylib"):
            self.file(self.root / name, "")
        for name in ("gamedata.txt", "durability.txt", "sheaths.txt"):
            self.file(self.root / "data/game" / name, "")
        self.main_bin = self.app / "Contents/Resources/totk/rewritten/v143/main.patched.bin"
        self.file(self.main_bin, "")
        self.main_bin.write_bytes(b"\1" * 64)
        self.file(self.root / "data/names.txt", "main+0x10 ours  # what it is\n")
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
                reader_python=lambda: sys.executable,
                run=real,
            ),
            mock.patch.multiple(
                reload,
                ROOT=self.root,
                DATA=self.data,
                run=lambda *a, **_o: self.live.append(a) or ok() if a[0] == zn else real(*a),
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

    def own_names(self) -> None:
        """What an optional library's README has the player add to names.txt."""
        with (self.home / "names.txt").open("a", encoding="utf-8") as f:
            f.write("\n" + "\n".join(OWN) + "\n")

    def tree(self) -> dict[str, bytes]:
        """Every file of the data folder."""
        return {str(p.relative_to(self.home)): p.read_bytes() for p in self.home.rglob("*") if p.is_file()}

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

    def update(self, *, passes: bool = True, no_install: bool = False) -> int:
        """zn.py update over a real checkout of upstream, its new runtime another main and other map files: its exit."""
        git = ["git", "-c", "user.name=t", "-c", "user.email=t@localhost"]
        origin, upstream = self.top / "origin", self.top / "upstream"
        for args in (["init", "-q", "-b", "main", origin], ["-C", origin, "commit", "-q", "--allow-empty", "-m", "a"]):
            subprocess.run([*git, *args], check=True)
        subprocess.run([*git, "clone", "-q", origin, upstream], check=True)
        subprocess.run([*git, "-C", origin, "commit", "-q", "--allow-empty", "-m", "b"], check=True)
        self.at_check: list[bool] = []

        def new_runtime(*_args: object) -> bool:
            self.index("two")
            self.main_bin.write_bytes(b"\2" * 64)
            return True

        def check(*_args: object) -> dict[str, object]:
            self.at_check.append(world.current(self.home, world.made_from(self.romfs)))
            self.names_at_check = (self.home / "names.txt").read_text(encoding="utf-8")
            return {"passed": passes, "checks": {"played": passes}}

        save = self.top / "save"
        (save / "slot_00").mkdir(parents=True, exist_ok=True)
        (save / "slot_00/progress.sav").write_text("a save")
        there = mock.patch.multiple(
            update,
            UPSTREAM=upstream,
            DATA=self.data,
            LIB_HOME=self.home / "libzonai.dylib",
            MODS_HOME=self.home / "mods",
            RUNS=self.top / "runs",
            LSREGISTER="/usr/bin/true",
            game_running=lambda: False,
            info=lambda _app: {},
            update_runtime=new_runtime,
            check=check,
            choose=lambda *_: "slot_00",
        )
        with there, contextlib.redirect_stdout(io.StringIO()):
            try:
                update.update(self.app, self.top / "backups", save, bench_too=False, force=False, no_install=no_install)
            except SystemExit as e:
                return int(e.code or 0)
        return 0

    def test_update(self) -> None:
        """The app's new files, the new data before the check, a library's own names kept."""
        self.install()
        self.own_names()
        self.assertEqual(self.update(passes=True), 0)
        self.assertEqual(self.at_check, [True])
        self.whole("two")
        self.assertIn("main+0x10 ours 0x02020202", self.names_at_check)
        for line in OWN:
            self.assertIn(line, (self.home / "names.txt").read_text(encoding="utf-8"))

    def test_failed_update(self) -> None:
        """The check fails, or --no-install: each file the install wrote is as it was, for the app that is back."""
        self.install()
        self.own_names()
        self.file(self.home / "scripts/game.d.ts", "typings")
        self.file(self.home / "zonai-values.txt", "the player's")
        before = self.tree()
        for options, code in (({"passes": False}, 1), ({"passes": True, "no_install": True}, 0)):
            self.assertEqual(self.update(**options), code)
            self.assertIn("main+0x10 ours 0x02020202", self.names_at_check)
            self.assertEqual(self.main_bin.read_bytes(), b"\1" * 64)
            self.assertEqual(self.tree(), before)
            self.whole("one")
            for folder in ("origin", "upstream", "runs", "backups"):
                shutil.rmtree(self.top / folder)

    def aborted(self, where: str) -> None:
        """An update that stops there: exit 1, app, upstream and data as before; what others wrote meanwhile stays."""
        mine = self.home / "scripts/mine.ts"
        self.file(mine, "before")
        self.file(self.data / "profile/save", "a save")
        before = self.tree()
        plist = self.app / "Contents/Info.plist"
        self.file(plist, "old")

        def icons() -> None:
            self.file(self.home / "icons/new.png", "made by the install")
            (self.home / "icons/one.png").write_text("changed", encoding="utf-8")
            mine.write_text("edited meanwhile", encoding="utf-8")

        def fail(at: str, how: BaseException) -> object:
            def f(*args: object, **_options: object) -> subprocess.CompletedProcess[str]:
                if at == "make" and args[0] != "make":
                    return ok()
                if at == "set_lib":
                    plist.write_text("new", encoding="utf-8")
                raise how

            return f

        stops = {
            "make": {"run": lambda *a, **_o: subprocess.CompletedProcess([], 2 if a[0] == "make" else 0, "", "")},
            "place": {"place": self.half_placed},
            "enums": {"write_enums": fail("enums", OSError("no space left"))},
            "interrupt": {"write_typings": fail("typings", KeyboardInterrupt())},
            "set_lib": {"set_lib": fail("set_lib", SystemExit(1))},
        }
        with mock.patch.multiple(install, bow_icons=icons, **stops[where]):
            self.assertEqual(self.update(), 1, where)
        self.assertEqual(self.at_check, [], "it stopped before the check")
        if where not in {"make", "place"}:  # the icons were reached, and a script saved while it ran
            before["scripts/mine.ts"] = b"edited meanwhile"
        self.assertEqual(self.tree(), before, where)
        self.assertEqual((self.main_bin.read_bytes(), plist.read_text(encoding="utf-8")), (b"\1" * 64, "old"))
        self.assertEqual((self.data / "profile/save").read_text(encoding="utf-8"), "a save")
        heads = [
            subprocess.run(
                ["git", "-C", self.top / "upstream", "log", "-1", "--format=%s", *ref],
                capture_output=True,
                text=True,
                check=True,
            ).stdout.strip()
            for ref in ([], ["origin/main"])
        ]
        self.assertEqual(heads, ["a", "b"], "upstream's checkout as it was: the next update tries again")
        for folder in ("origin", "upstream", "runs", "backups"):
            shutil.rmtree(self.top / folder)

    @staticmethod
    def half_placed(_src: Path, dest: Path) -> None:
        """The disk full while a library is copied beside the old one."""
        dest.with_suffix(".new").write_text("half", encoding="utf-8")
        raise OSError(28, "No space left on device")

    def test_update_stopped_by_its_install(self) -> None:
        """The build, a copy, a generator, Ctrl-C, the signature: whichever ends the install, the backup is back."""
        self.install()
        self.own_names()
        self.file(self.home / "icons/one.png", "an icon")
        self.file(self.home / "bow_fuse/kept.txt", "a mod's own")
        for where in ("make", "place", "enums", "interrupt", "set_lib"):
            with self.subTest(where):
                self.aborted(where)
                self.assertIn(OWN[0], (self.home / "names.txt").read_text(encoding="utf-8"))
                self.whole("one")

    def test_update_stopped_after_moving_the_old_folder(self) -> None:
        """A totk-homebrew folder the install had moved (migrate) is where it was, with its settings."""
        self.file(self.data / "homebrew/scripts/a.js", "a script")
        self.file(self.data / "homebrew/libtotk-homebrew.dylib", "the old loader")
        self.file(self.data / "homebrew/homebrew-values.txt", "values")
        self.file(self.data / "homebrew-mods.txt", "none")

        def everything() -> dict[str, bytes]:
            files = (p for p in self.data.rglob("*") if p.is_file() and "backups" not in p.parts)
            return {str(p.relative_to(self.data)): p.read_bytes() for p in files}

        before = everything()
        stop = mock.Mock(side_effect=SystemExit(1))
        with mock.patch.multiple(install, set_lib=stop):
            self.assertEqual(self.update(), 1)
        stop.assert_called_once()
        self.assertEqual(everything(), before)

    def test_failed_update_of_an_older_install(self) -> None:
        """What that install did not have yet (world.json) is out again."""
        self.install()
        (self.home / world.STAMP).unlink()
        before = self.tree()
        self.assertEqual(self.update(passes=False), 1)
        self.assertEqual(self.tree(), before)

    def test_own_names_stay(self) -> None:
        """An optional library's lines in names.txt stay over installs, once each and as they are; ours are made anew."""
        self.install()
        self.own_names()
        self.install()
        first = (self.home / "names.txt").read_text(encoding="utf-8")
        self.install()
        lines = (self.home / "names.txt").read_text(encoding="utf-8").splitlines()
        self.assertEqual("\n".join(lines) + "\n", first)
        self.assertEqual([line for line in lines if line in OWN], OWN)
        self.assertEqual(sum(" ours " in line for line in lines), 1)
        self.file(self.root / "data/names.txt", "main+0x10 ours\nmain+0x20 theirs  # ours now\n")
        self.install()
        lines = (self.home / "names.txt").read_text(encoding="utf-8").splitlines()
        self.assertEqual([line for line in lines if " theirs" in line], ["main+0x20 theirs 0x01010101"])
        self.assertIn(OWN[1], lines)

    def test_reload(self) -> None:
        """make reload's step: an older install's folder gets the data and the SDK reads it; then nothing is done."""
        self.home.mkdir(parents=True)
        with mock.patch.dict(os.environ), contextlib.redirect_stdout(io.StringIO()):
            os.environ.pop("ZONAI_SOCK", None)
            reload.live_world(self.app, self.root / "build/mods/sdk.dylib")
            reload.live_world(self.app, self.root / "build/mods/sdk.dylib")
            self.whole("one")
            mods = self.root / "build/mods"
            self.assertEqual(
                self.live, [(self.root / "tools/zn", "reload!", mods / "sdk.dylib", mods / "scripts.dylib")]
            )
            session = self.top / "session/settings/zonai"
            os.environ["ZONAI_SOCK"] = str(session / "dev.sock")
            reload.live_world(self.app, self.root / "build/mods/sdk.dylib")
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
