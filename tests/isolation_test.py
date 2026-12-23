"""A check's or session's game kept off the installation (tools/zonai/isolation.py), without a game.

A made-up installation (app, data folder, saves, mods, icons) and disposable copies beside it, in a temporary folder. The
game is a small script that runs for real: it writes the lines upstream's fs_host.c writes, for the folders it is given,
into its save, profile and proof folders, and goes when its input file says so. What a run may touch is what is compared:
every file of the installation, by content, time and inode, after good runs, refused ones, failed ones and rollbacks.
"""

from __future__ import annotations

import contextlib
import hashlib
import io
import os
import shutil
import subprocess
import sys
import tempfile
import time
import unittest
from pathlib import Path
from typing import TYPE_CHECKING, Any
from unittest import mock

REPO = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(REPO / "tools"))
from zonai import cli, common, game, install, isolation, update  # noqa: E402  (the package is found by the line above)
from zonai.check import run as check_run  # noqa: E402

if TYPE_CHECKING:
    from collections.abc import Callable, Iterator

READ_OUT = game.read_out  # itself, where the tests have a stand-in
GAME = """#!/bin/sh
echo $$ > "$TOTK_CONTROLS.pid"
for f in "$DM_SAVE/slot_00/progress.sav" "$TOTK_PROFILE_DIR/account.uid" "$TOTK_ROMFS_PROOF_DIR/.mods-verified-v1"; do
  echo written > "$f"
done
echo "[totk] host save storage (DM_SAVE): $DM_SAVE"
echo "[totk] fs mount save: -> $DM_SAVE"
echo "[totk] fs mount savt: -> $TOTK_PROFILE_DIR/temp"
echo "[totk] fs mount content: -> the application's RomFS (1 name)"
cat "$(dirname "$0")/says"
echo "[autoload] load started (save:/slot_00/progress.sav opened): done"
while ! grep -q close "$TOTK_INPUT_FILE"; do sleep 0.02; done
"""


def write(path: Path, text: str = "x") -> Path:
    """A file, its folders made."""
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text)
    return path


def files(folder: Path) -> dict[str, tuple[str, int, int]]:
    """Every file under a folder: its content's hash, time and inode; links by where they go."""
    found = {}
    for p in sorted(folder.rglob("*")):
        s = p.lstat()
        data = os.readlink(p).encode() if p.is_symlink() else p.read_bytes() if p.is_file() else b"folder"
        found[str(p)] = (hashlib.sha256(data).hexdigest(), s.st_mtime_ns if p.is_file() else 0, s.st_ino)
    return found


class Base(unittest.TestCase):
    """The installation, the copies, and the installation unchanged at the end of every test."""

    def setUp(self) -> None:
        """Both made; the parts that read a real game or need a build stood in for."""
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.top = Path(folder.name).resolve()
        self.home = self.top / "home"
        self.data = self.home / "Library/Application Support/MacNativeGames/TOTK"
        self.real_app = self.make_app(self.top / "Applications/Game.app")
        for name in (
            "profile/save/f235/slot_00/progress.sav",
            "profile/cloud-sync/state",
            "profile/account.uid",
            "zonai/icons/Weapon_Bow_001.png",
            "zonai/mods/sdk.dylib",
            "zonai/libzonai.dylib",
            "zonai/rails.txt",
            "mods/v143/manifest.tsv",
            ".mods-verified-v1",
            "graphics-frame.txt",
        ):
            write(self.data / name, f"the player's {name}")
        (self.data / "game-slot").mkdir()
        self.app = self.make_app(self.top / "copies/Test.app")
        self.save = self.top / "copies/save"
        write(self.save / "slot_00/progress.sav", "a test save")
        self.build = self.top / "copies/build"
        write(self.build / "libzonai.dylib")
        write(self.build / "mods/sdk.dylib")
        self.romfs = self.top / "copies/romfs"
        write(self.romfs / "manifest.tsv", "a mod")
        self.out = self.top / "out"
        self.copies = isolation.Copies(self.app, self.save, self.build, self.romfs)
        self.enter(mock.patch.multiple(common, DATA=self.data, PLAYER_DATA=self.data, APP=self.real_app))
        self.enter(mock.patch.dict(os.environ, {"HOME": str(self.home), "PATH": os.environ["PATH"]}, clear=True))
        quiet = {n: lambda *_a, **_k: None for n in ("write_names", "write_nodes", "write_enums", "write_gamedata")}
        self.enter(mock.patch.multiple(game, read_out=lambda *_: None, **quiet))
        self.before = files(self.data) | files(self.real_app)

    def enter(self, patch: Any) -> None:  # noqa: ANN401 (mock's patchers have no common type)
        """A patch for the test's length."""
        patch.start()
        self.addCleanup(patch.stop)

    def make_app(self, app: Path, says: str = "") -> Path:
        """An app with the game's script, its main, a shader cache and a RomFS."""
        root = app / "Contents/Resources/totk"
        write(root / "build/totk-native", GAME).chmod(0o755)
        write(root / "build/says", says)
        write(root / "rewritten/v143/main.patched.bin")
        write(root / "build/shader-cache/rt-1/key")
        for name in ("runtime-index.bin", "romfs.bin"):
            write(root / "extracted/v143/romfs" / name)
        return app

    def tearDown(self) -> None:
        """The installation's files: none new, gone, rewritten or replaced."""
        self.assertEqual(files(self.data) | files(self.real_app), self.before)

    def gone(self) -> None:
        """The session's game has ended."""
        pid = int((self.out / "settings/controls.txt.pid").read_text())
        for _ in range(100):
            try:
                os.kill(pid, 0)
            except ProcessLookupError:
                return
            time.sleep(0.02)
        self.fail(f"the game ({pid}) still runs")

    @contextlib.contextmanager
    def refused(self, *said: str) -> Iterator[None]:
        """A block that ends the program with status 1, saying so."""
        out = io.StringIO()
        with contextlib.redirect_stdout(out), self.assertRaises(SystemExit) as end:
            yield
        self.assertEqual(end.exception.code, 1, out.getvalue())
        for part in said:
            self.assertIn(part, out.getvalue())


class Inputs(Base):
    """What a session is given: only disposable copies."""

    def inputs(self, **other: Path) -> None:
        """The inputs' check with some of them others."""
        out = other.pop("out", self.out)
        isolation.inputs(self.copies._replace(**other), out)

    def test_copies(self) -> None:
        """Copies are taken, and nothing is made of them yet."""
        self.inputs()
        self.assertFalse(self.out.exists())

    def test_the_real_ones(self) -> None:
        """Each input the installation's own, a folder in it, or one that holds it."""
        for name, path in (
            ("app", self.real_app),
            ("save", self.data / "profile/save/f235"),
            ("romfs_mods", self.data / "mods/v143"),
            ("build", self.data / "zonai"),
            ("out", self.data),
            ("out", self.data / "zonai/check"),
            ("out", self.home / "Library"),
            ("out", self.real_app.parent),
        ):
            with self.subTest(name=name, path=path), self.refused("not isolated", "real"):
                self.inputs(**{name: path})

    def test_aliases(self) -> None:
        """The same by a link, a link further up, dots, or (on a Mac's disk) other capitals."""
        link, up = self.top / "link", self.top / "up"
        link.symlink_to(self.data / "profile/save/f235")
        up.symlink_to(self.data.parent)
        ways = [link, up / "TOTK/profile/save/f235", self.top / "copies/../home" / self.save_in_data()]
        shouted = Path(str(self.data / "profile/save/f235").replace("/home/Library", "/HOME/library"))
        if shouted.exists():
            ways.append(shouted)
        for path in ways:
            with self.subTest(path=path), self.refused("real"):
                self.inputs(save=path)
        with self.refused("real"):
            self.inputs(out=up / "TOTK/new")

    def save_in_data(self) -> Path:
        """The player's save, from the home folder."""
        return (self.data / "profile/save/f235").relative_to(self.home)

    def test_shared_files(self) -> None:
        """A copy with a file that is the installation's too (a hard link), or a link out of it."""
        for name, folder, path in (
            ("save", self.save, self.data / "profile/save/f235/slot_00/progress.sav"),
            ("app", self.app, self.real_app / "Contents/Resources/totk/build/totk-native"),
            ("romfs_mods", self.romfs, self.data / "mods/v143/manifest.tsv"),
        ):
            for make in (os.link, os.symlink):
                there = folder / "shared"
                make(path, there)
                with self.subTest(name=name, make=make.__name__), self.refused("shared"):
                    self.inputs(**{name: folder})
                there.unlink()

    def test_missing(self) -> None:
        """A copy that is not there, a save without a slot."""
        for name in ("app", "save", "build", "romfs_mods"):
            with self.subTest(name=name), self.refused("not isolated"):
                self.inputs(**{name: self.top / "none"})
        (self.top / "empty").mkdir()
        with self.refused("no slot_"):
            self.inputs(save=self.top / "empty")

    def test_out(self) -> None:
        """--out: never a folder with someone's files, nor one with, or in, an input; a session's own is made anew."""
        mine = write(self.top / "mine/notes.txt", "notes")
        with self.refused("no session made"):
            self.inputs(out=mine.parent)
        with self.refused("no session made"):
            isolation.fresh(mine.parent)
        self.assertEqual(mine.read_text(), "notes")
        for path in (self.save, self.save / "new", self.save.parent, self.app / "new", self.home, REPO):
            with self.subTest(path=path), self.refused("not isolated"):
                self.inputs(out=path)
        with contextlib.redirect_stdout(io.StringIO()):
            isolation.fresh(self.out)
        write(self.out / "old")
        self.inputs()
        isolation.fresh(self.out)
        self.assertFalse((self.out / "old").exists())


class Environment(Base):
    """What the game is given to find its folders."""

    def env(self, **own: str) -> dict[str, str]:
        """A session's environment for a caller with these variables."""
        with mock.patch.dict(os.environ, own):
            return game.session_env(self.out)

    def test_folders(self) -> None:
        """Every folder in the session's; the slot alone the Mac's one; the cloud sync off."""
        env = self.env()
        for name in ("PROFILE_DIR", "ROMFS_PROOF_DIR", "ROMFS_MODS", "SHADER_CACHE", "CONTROLS", "INPUT_FILE"):
            self.assertIn(self.out, Path(env[f"TOTK_{name}"]).parents, name)
        self.assertEqual(env["DM_SAVE"], str(self.out / "save"))
        self.assertEqual(env["TOTK_CLOUD_SAVE_DIR"], "0")
        self.assertEqual(env["TOTK_GAME_SLOT_DIR"], str(self.data / "game-slot"))
        isolation.sealed(env, self.out)

    def test_callers(self) -> None:
        """The caller's folders, socket and sync never reach the game."""
        real = str(self.data)
        env = self.env(
            DM_SAVE=real,
            TOTK_PROFILE_DIR=real,
            TOTK_CLOUD_SAVE_FOLDER=real,
            ZONAI_SOCK=f"{real}/zonai/dev.sock",
            ZONAI_MODS=real,
            DYLD_INSERT_LIBRARIES=f"{real}/zonai/libzonai.dylib",
        )
        isolation.sealed(env, self.out)
        self.assertNotIn("ZONAI_SOCK", env)
        self.assertNotIn("TOTK_CLOUD_SAVE_FOLDER", env)
        self.assertEqual(env["DYLD_INSERT_LIBRARIES"], str(self.out / "libzonai.dylib"))

    def test_sealed(self) -> None:
        """Any other variable that names the installation, or a folder taken off the session, ends the run."""
        for name, value in (
            ("TOTK_TEXTURE_PACK_DIR", str(self.data / "pack")),
            ("DM_OTHER", f"/tmp:{self.data}"),
            ("TOTK_HOME", "~/Library/Application Support/MacNativeGames/TOTK/profile"),
        ):
            with self.subTest(name=name), self.refused("not isolated", name):
                isolation.sealed(self.env(**{name: value}), self.out)
        for name in ("TOTK_PROFILE_DIR", "DM_SAVE", "TOTK_ROMFS_PROOF_DIR", "TOTK_ROMFS_MODS", "TOTK_CLOUD_SAVE_DIR"):
            with self.subTest(name=name), self.refused("not isolated", name):
                isolation.sealed({**self.env(), name: str(self.data)}, self.out)
            env = self.env()
            del env[name]
            with self.subTest(gone=name), self.refused("not isolated", name):
                isolation.sealed(env, self.out)

    def test_start(self) -> None:
        """start_game seals what it is told to add too, before the game starts."""
        (self.out / "settings").mkdir(parents=True)
        with mock.patch.object(game.subprocess, "Popen") as popen, self.refused("TOTK_PROFILE_DIR"):
            game.start_game(self.app, self.out, io.StringIO(), {"TOTK_PROFILE_DIR": str(self.data / "profile")})
        popen.assert_not_called()


class Proof(Base):
    """What the log says of the game's folders, and the installation's files compared."""

    def test_strays(self) -> None:
        """Every folder in the session, or the reason."""
        good = [
            f"[totk] host save storage (DM_SAVE): {self.out}/save",
            f"[totk] fs mount save: -> {self.out}/save",
            f"[totk] fs mount savt: -> {self.out}/profile/temp",
            "[totk] fs mount content: -> the application's RomFS (1 name)",
            "[cloud-save] off (no sync folder)",
            f"[slot] held in {self.data}/game-slot",
        ]
        self.assertEqual(isolation.strays("\n".join(good), self.out), [])
        for bad, said in (
            ([], "the save: its folder is not in the log"),
            (good[:1], "the save's mount: not in the log"),
            ([*good, f"[totk] fs mount savc: -> {self.top}/elsewhere"], "savc:"),
            ([*good, f"[totk] fs mount savc: -> {self.out}-2/cache"], "savc:"),
            ([f"[totk] host save storage: {self.data}/profile/save/f235", *good[1:]], "the save:"),
            ([*good, "[cloud-save] in sync (generation 3)"], "cloud sync: in sync"),
            ([*good, f"[zonai] read {self.data}/zonai/icons"], "the log names"),
        ):
            with self.subTest(said=said):
                self.assertIn(said, "; ".join(isolation.strays("\n".join(bad), self.out)))

    def test_footprint(self) -> None:
        """A file of the installation new, gone, rewritten or replaced is named; the slot's own are not."""
        before = isolation.footprint()
        write(self.data / "game-slot/holder")
        self.assertEqual(isolation.changed(before), [])
        (self.data / "game-slot/holder").unlink()
        icon, new = self.data / "zonai/icons/Weapon_Bow_001.png", self.data / "zonai/icons/New.png"
        was = icon.stat()
        write(new)
        self.assertEqual(isolation.changed(before), [str(new)])
        new.unlink()
        moved = icon.rename(self.top / "moved")
        self.assertEqual(isolation.changed(before), [str(icon)])
        moved.rename(icon)
        text = icon.read_text()
        icon.write_text(text.upper())
        self.assertEqual(isolation.changed(before), [str(icon)])
        icon.write_text(text)
        os.utime(icon, ns=(was.st_atime_ns, was.st_mtime_ns))


class Runs(Base):
    """Whole runs of the standard commands with the stand-in game."""

    def check(self, **own: Any) -> Any:  # noqa: ANN401 (a result, with own the parts stood in for)
        """zn.py check, its phases and the other checks stood in for."""
        parts: dict[str, Any] = {
            "choose": lambda *_: "slot_00",
            "make_ready": lambda *_: [],
            "wait_for_world": lambda _p: True,
            "started_unproven": lambda _t: [],
            "measure": lambda _ask: 30.0,
            "light_checks": lambda *_: ({"light": True}, []),
            "drive": lambda *_: None,
            "basic_checks": lambda *_a, **_k: {},
            "save_checks": lambda _t: {},
            "judge": lambda *_: {},
            "run": lambda *_a, **_k: mock.Mock(returncode=0),
            **own,
        }
        with mock.patch.multiple(check_run, **parts), contextlib.redirect_stdout(io.StringIO()):
            return check_run.check(self.copies, self.out, only="freecam")

    def test_check(self) -> None:
        """A run that went well: the game wrote its save, profile and proof, all in the session's folder."""
        save = files(self.save)
        r = self.check()
        self.assertTrue(r["passed"], r)
        self.assertEqual(sum(k.startswith("isolated") for k in r["checks"]), 2)
        for name in ("save/slot_00/progress.sav", "profile/account.uid", "proof/.mods-verified-v1"):
            self.assertEqual((self.out / name).read_text(), "written\n")
        self.assertEqual((self.out / "romfs-mods/manifest.tsv").read_text(), "a mod")
        self.assertFalse((self.out / "profile/cloud-sync").exists())
        self.assertEqual(files(self.save), save)  # the test save is a template: never played on itself
        self.gone()

    def test_check_failures(self) -> None:
        """A run that fails anywhere (the load, a phase, a Control-C) leaves no game and the installation as it was."""

        def fail(error: BaseException) -> Callable[..., None]:
            def raises(*_args: object) -> None:
                self.assertTrue(self.started())
                raise error

            return raises

        for part, error in (
            ("wait_for_load", OSError("the log")),
            ("wait_for_world", KeyboardInterrupt()),
            ("drive", ValueError("a phase")),
        ):
            with self.subTest(part=part), self.assertRaises(type(error)):
                self.check(**{part: fail(error)})
            self.gone()

    def started(self) -> bool:
        """The game is up (its first line there), within two seconds."""
        for _ in range(100):
            if (self.out / "settings/controls.txt.pid").exists():
                return True
            time.sleep(0.02)
        return False

    def test_stray_game(self) -> None:
        """A game whose log names the installation is not played on, and the check says why."""
        write(self.app / "Contents/Resources/totk/build/says", f"[x] opened {self.data}/profile/save\n")
        drive = mock.Mock()
        r = self.check(drive=drive)
        drive.assert_not_called()
        self.assertFalse(r["passed"])
        self.assertIn("the log names", r["not_isolated"][0])
        said = io.StringIO()
        with contextlib.redirect_stdout(said), self.assertRaises(SystemExit):
            cli.report(r)
        self.assertIn("not isolated: the log names", said.getvalue())
        self.gone()

    def test_change_found(self) -> None:
        """A file of the installation changed meanwhile fails the check, by name."""
        there = self.data / "zonai/icons/New.png"
        r = self.check(drive=lambda *_: write(there))
        self.assertEqual(r["not_isolated"], [f"changed: {there}"])
        self.assertFalse(r["passed"])
        there.unlink()

    def test_refused_check(self) -> None:
        """The command line with the installation's own app or save: nothing made, no game."""
        for app, save in ((self.real_app, self.save), (self.app, self.data / "profile/save/f235")):
            args = ["zn.py", "check", "--app", app, "--out", self.out, "--save", save, "--build", self.build]
            with (
                self.subTest(app=app, save=save),
                mock.patch.object(sys, "argv", [str(a) for a in args]),
                mock.patch.object(cli, "game_running", lambda: False),
                mock.patch.object(game.subprocess, "Popen", side_effect=AssertionError("a game")),
                self.refused("not isolated"),
            ):
                cli.main()
            self.assertFalse(self.out.exists())

    def test_named(self) -> None:
        """check, session and update do not run without a save named."""
        for words in (["check", "--app", "A", "--out", "O"], ["session", "--app", "A", "--out", "O"], ["update"]):
            with contextlib.redirect_stderr(io.StringIO()) as said, self.assertRaises(SystemExit):
                cli.parser().parse_args(words)
            self.assertIn("--save", said.getvalue())

    def test_session(self) -> None:
        """A session: up on its own folders till it is closed; one that is not isolated is closed at once."""
        light = {"started_unproven": lambda _t: [], "measure": lambda _ask: 30.0}
        with mock.patch.multiple(game, **light):
            said = io.StringIO()
            real_say = game.say

            def say(text: str, code: int | None = None) -> None:
                if text.startswith("quit:"):
                    write(self.out / "input.txt", "close\n")
                real_say(text, code)

            with mock.patch.object(game, "say", say), contextlib.redirect_stdout(said):
                game.session(self.copies, self.out)
            self.assertIn(f"ZONAI_SOCK={self.out}/settings/zonai/dev.sock", said.getvalue())
            self.gone()
            write(self.app / "Contents/Resources/totk/build/says", "[totk] fs mount savc: -> /Users/x/cache\n")
            with self.refused("savc: /Users/x/cache"):
                game.session(self.copies, self.out)
            self.gone()

    def test_read_out(self) -> None:
        """Icons and map data come out of the app named into the build folder, then the session: never the data folder."""
        asked: list[tuple[object, ...]] = []

        def run(*args: object, **_options: object) -> mock.Mock:
            asked.append(args)
            write(Path(str(args[3])) / "Icon.png")
            return mock.Mock(returncode=0)

        (self.out / "zonai").mkdir(parents=True)
        with (
            mock.patch.object(game, "ROOT", self.top / "checkout"),
            mock.patch.object(install, "run", run),
            mock.patch.object(game, "write_world") as world,
        ):
            READ_OUT(self.app, self.out / "zonai")
        self.assertTrue((self.out / "zonai/icons/Icon.png").is_file())
        self.assertIn(self.app / "Contents/Resources/totk/extracted/v143/romfs", asked[0])
        for place in (Path(str(asked[0][3])), *(call.args[-1] for call in world.call_args_list)):
            self.assertIsNone(isolation.touches(place))


class Update(Base):
    """zn.py update: its check on copies, its rollback the installation's own business."""

    def updated(self, check: Callable[..., Any]) -> list[str]:
        """An update whose runtime and install are stood in for: what restore was told ([]: not asked)."""
        told: list[str] = []

        def restore(*args: object) -> None:
            told.append(str(args[4]))
            raise SystemExit(1)

        parts = {
            "DATA": self.data,
            "LIB_HOME": self.data / "zonai/libzonai.dylib",
            "MODS_HOME": self.data / "zonai/mods",
            "RUNS": self.top / "runs",
            "game_running": lambda: False,
            "git": lambda *a: "" if a[0] == "status" else "1",
            "info": lambda _app: {},
            "backup": lambda *_: None,
            "update_runtime": lambda *_: True,
            "install": lambda _app: None,
            "restore": restore,
            "check": check,
            "choose": lambda *_: "slot_00",
        }
        with mock.patch.multiple(update, **parts), contextlib.redirect_stdout(io.StringIO()):
            try:
                update.update(self.real_app, self.top / "b", self.save, bench_too=False, force=True, no_install=False)
            except SystemExit:
                self.assertTrue(told)
        return told

    def test_copies(self) -> None:
        """The check gets copies of the app, the libraries and the mods, which isolation takes."""
        seen: list[Path] = []

        def check(copies: isolation.Copies, out: Path) -> dict[str, object]:
            isolation.inputs(copies, out)
            seen.extend(p for p in copies if p)
            return {"passed": True, "checks": {}}

        self.assertEqual(self.updated(check), [])
        self.assertEqual(len(seen), 4)
        self.assertFalse(seen[0].exists())  # a passed check's app copy is not kept

    def test_rollback(self) -> None:
        """A check that fails, is refused or cannot copy ends in the rollback, with the reason."""

        def failed(*_args: object) -> dict[str, object]:
            return {"passed": False, "checks": {"a": False}, "not_isolated": ["changed: x"]}

        def refused(*_args: object) -> None:
            isolation.refuse("something")

        def broken(*_args: object) -> None:
            raise subprocess.CalledProcessError(1, "cp")

        self.assertEqual(self.updated(failed), ["the check failed: a, changed: x"])
        for check in (refused, broken):
            shutil.rmtree(self.top / "runs")
            self.assertIn("the check could not run", self.updated(check)[0])

    def test_save_first(self) -> None:
        """The player's save as the test save: refused before anything of the app changes."""
        with (
            mock.patch.object(update, "RUNS", self.top / "runs"),
            mock.patch.object(update, "git", side_effect=AssertionError("git")),
            self.refused("not isolated", "real"),
        ):
            save = self.data / "profile/save/f235"
            update.update(self.real_app, self.top / "b", save, bench_too=False, force=True, no_install=False)
        self.assertFalse((self.top / "runs").exists())


if __name__ == "__main__":
    unittest.main()
