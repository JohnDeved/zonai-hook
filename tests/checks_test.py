"""The live check's own judgement (tools/zonai/check), without a game: what passes, and what it must not let pass.

The lines and lists are of real 1.4.3 runs (2026-12-23: all phases on two test saves). The panel is a small model of the
real one (its rows, titles and lines).
"""

from __future__ import annotations

import json
import re
import sys
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(REPO / "tools"))
from zonai.check import bow, reload, sdk  # noqa: E402  (the package is found by the line above)

OWN = "none (the game's own)"
DUR = "durability/durability (postfix)"


def log(*lines: str) -> str:
    """The loader's lines in the game's log."""
    return "".join(f"[zonai] {line}\n" for line in lines)


class Unloaded(unittest.TestCase):
    """bow_fuse unloaded beside durability, which has two of its places and one of the SDK's."""

    def text(self, **other: str) -> str:
        """The unload's log, with some places' hooks others (h<site>) and some words (w<site>)."""
        lines = [f"main+{s:#x}: the game's own again" for s in bow.BOW_SITES if s not in {0x2093E7C, 0x20932DC}]
        for site, word in bow.BOW_SITES.items():
            theirs = {0x2093E7C: "14917ef1", 0x20932DC: "149181cd"}.get(site, f"{word:08x}")
            lines.append(f"main+{site:#x} {other.get(f'w{site:x}', theirs)}")
        hooks = {s: OWN for s in bow.BOW_SITES if s != 0x20AB6C8}
        hooks |= {0x2093E7C: DUR, 0x20932DC: DUR, 0x2176BE0: f"sdk/sdk, {DUR}", 0x217B5FC: "sdk/sdk"}
        hooks[bow.BOW_SHARED] = "sdk/sdk"
        lines += [f"patches main+{s:#x} hook: {other.get(f'h{s:x}', owner)}" for s, owner in hooks.items()]
        lines += [f"patches main+{s:#x} replace: sdk/sdk" for s in bow.GETTERS]
        return log("mark bowreload", "mark bowunload", *lines, "mark bowstart")

    def results(self, text: str) -> list[bool]:
        """The unload's checks: its sites, the save's open, the getters and the menu's hooks."""
        return [ok for k, ok in bow.bow_reload_checks(text).items() if "unloaded" in k]

    def test_main(self) -> None:
        """As Main has it now: every place the game's own or the other mod's."""
        self.assertEqual(self.results(self.text()), [True, True, True])

    def test_left_behind(self) -> None:
        """A hook of bow_fuse's left anywhere, beside another mod's too, is found."""
        for site, owner in (
            ("4daa94", "bow_fuse/bow_fuse"),
            ("2093e7c", f"bow_fuse/bow_fuse, {DUR}"),
            ("20932dc", f"{DUR}, bow_fuse/bow_fuse (postfix)"),
        ):
            with self.subTest(site=site):
                self.assertFalse(self.results(self.text(**{f"h{site}": owner}))[0])

    def test_others_kept(self) -> None:
        """An unload that takes another mod's hook with it, or leaves a stranger's, is found."""
        for site in ("2093e7c", "20932dc"):
            for owner in (OWN, "other/other"):
                with self.subTest(site=site, owner=owner):
                    self.assertFalse(self.results(self.text(**{f"h{site}": owner}))[0])
        for site, owner in (("2176be0", "sdk/sdk"), ("2176be0", DUR), ("217b5fc", OWN), ("217b5fc", f"sdk/sdk, {DUR}")):
            with self.subTest(site=site, owner=owner):
                self.assertFalse(self.results(self.text(**{f"h{site}": owner}))[2])

    def test_words(self) -> None:
        """A place of bow_fuse's alone without the game's word is found."""
        self.assertFalse(self.results(self.text(w4daa94="14000001"))[0])

    def test_silent(self) -> None:
        """No answer proves nothing."""
        self.assertEqual(self.results(log("mark bowreload", "mark bowunload", "mark bowstart")), [False, False, False])


class Picker(unittest.TestCase):
    """The fused material's icon ready before the bow picker opens (bow_fuse 377fcba)."""

    FUSED = "bow_fuse: Weapon_Bow_106 (place 8) fused with WaterFruit"
    LOADED = "sdk: icon: WaterFruit's texture loaded"
    TEXTURE = "= 0x7b1e9f00f8\nok\n"

    def ok(self, *lines: str, **icon: str) -> bool:
        """The check on these lines, and what icon.texture answered."""
        with tempfile.TemporaryDirectory() as folder:
            answers = {"material": "WaterFruit", "before": self.TEXTURE, "after": self.TEXTURE, **icon}
            if icon.get("material") != "none":
                (Path(folder) / "bow_icon.json").write_text(json.dumps(answers))
            return bow.icon_loaded(log(*lines), Path(folder))

    def test_ready(self) -> None:
        """Loaded at the fuse; or earlier, by a fuse the save brought (it is said once)."""
        self.assertTrue(self.ok("mark fuse", self.FUSED, self.LOADED, "mark picker", "mark shots"))
        self.assertTrue(self.ok(self.LOADED, "mark fuse", self.FUSED, "mark picker", "mark shots"))

    def test_not_ready(self) -> None:
        """Loaded only as the picker shows it, never, or another's icon."""
        for lines in (
            ("mark fuse", self.FUSED, "mark picker", self.LOADED, "mark shots"),
            ("mark fuse", self.FUSED, "mark picker", "mark shots"),
            ("mark fuse", self.FUSED, "sdk: icon: Item_Enemy_18's texture loaded", "mark picker", "mark shots"),
            ("mark fuse", self.LOADED, "mark picker", "mark shots"),
        ):
            with self.subTest(lines=lines):
                self.assertFalse(self.ok(*lines))

    def test_texture(self) -> None:
        """No texture before or after the picker, one swapped meanwhile, none asked for."""
        good = ("mark fuse", self.FUSED, self.LOADED, "mark picker", "mark shots")
        for icon in (
            {"before": "= 0\nok\n"},
            {"after": "= 0\nok\n"},
            {"after": "= 0x7b1e9f0000\nok\n"},
            {"before": "error: no\n"},
            {"material": "Item_Enemy_18"},
            {"material": "none"},
        ):
            with self.subTest(icon=icon):
                self.assertFalse(self.ok(*good, **icon))


class Panel:
    """The panel as the loader logs it: a cursor over rows of which only some hold a value, and the check's Play."""

    def __init__(self, titles: list[str], *, wraps: bool) -> None:
        """The Values page with these values, each after a heading."""
        self.titles, self.wraps, self.at = titles, wraps, -1
        self.values = dict.fromkeys(titles, 12.0)
        self.text, self.timeouts, self.pressed = "", [], []
        self.sent = 0

    def size(self) -> int:
        """The log's length."""
        return len(self.text)

    def cmd(self, line: str) -> None:
        """A panel command: its line."""
        self.sent = self.size()
        if line == "panel down":
            self.at += 1
            if self.at == len(self.titles):
                self.at = 0 if self.wraps else self.at - 1
        elif line == "panel right":
            self.pressed.append(self.titles[self.at])
            self.values[self.titles[self.at]] += 2
        elif line == "state":
            self.text += log(f"state value freecam.speed = {self.values.get(SPEED, 12):g}")
        page = {"panel open": "Mods", "panel page 2": "History"}.get(line, "Values")
        if line == "panel close":
            self.text += log("panel: closed")
        elif line.startswith("panel"):
            title = self.titles[max(self.at, 0)]
            row = f"row {2 * max(self.at, 0) + 2} of {2 * len(self.titles) + 1}"
            self.text += log(f"panel: open, page {page}, {row}: {title} | ◀ {self.values[title]:.1f} ▶")

    def found(self, pattern: str, since: int | None = None) -> re.Match[str] | None:
        """Play.found."""
        return re.search(pattern, self.text[self.sent if since is None else since :], re.MULTILINE)

    def wait(self, pattern: str, _limit: float = 0, since: int | None = None) -> bool:
        """Play.wait, without the time."""
        return self.found(pattern, since) is not None

    def mark(self, name: str) -> None:
        """A phase's mark."""
        self.text += log(f"mark {name}")


SPEED = "Start speed (m/s; A resets to it)"
BEFORE = ["Build-up time (s)", "Bow fuse cost (materials)", "Wheel: across in its cell", "Wheel: up in its cell"]


class PanelPhase(unittest.TestCase):
    """The panel's phase finds its value by the title."""

    def run_phase(self, titles: list[str], *, wraps: bool = True) -> tuple[Panel, bool]:
        """The phase over a page with these values, and its check."""
        panel = Panel(titles, wraps=wraps)
        reload.panel_phase(panel)  # type: ignore[arg-type]
        return panel, all(reload.panel_checks(panel.text).values())

    def test_anywhere(self) -> None:
        """First, third (before durability had values), fifth, last: that value alone is changed."""
        for titles in ([SPEED, *BEFORE], [*BEFORE[:2], SPEED], [*BEFORE, SPEED, "Boost"], [*BEFORE, SPEED]):
            with self.subTest(titles=titles):
                panel, ok = self.run_phase(titles)
                self.assertTrue(ok)
                self.assertEqual(panel.pressed, [SPEED])

    def test_gone(self) -> None:
        """A page without it: no other value touched, the check fails, whether the cursor wraps or stays."""
        for wraps in (True, False):
            with self.subTest(wraps=wraps):
                panel, ok = self.run_phase(BEFORE, wraps=wraps)
                self.assertFalse(ok)
                self.assertEqual(panel.pressed, [])
                self.assertEqual(panel.timeouts, ["panel: a value Start speed"])


SKY = "0 Weapon_Bow_029 45\n1 Weapon_Bow_014 40\n2 Weapon_Bow_006 25\n3 Weapon_Bow_006 25\n4 Weapon_Bow_106 34\n"
SKY += "5 Weapon_Bow_105 26\n6 Weapon_Bow_106 34\n7 Weapon_Bow_105 26 AttackUpPlus 10\n8 Weapon_Bow_106 33\n"
FIELD = "0 Weapon_Bow_105 14\n1 Weapon_Bow_029 41\n2 Weapon_Bow_014 40\n3 Weapon_Bow_011 17\n4 Weapon_Bow_006 25\n"
FIELD += "5 Weapon_Bow_006 25\n6 Weapon_Bow_006 25\n"


class Tags(unittest.TestCase):
    """The pouch tag followed on a bow that can be told from the others."""

    def test_chosen(self) -> None:
        """The two saves' bows: the last alone of its look, the first alone of its name and not equipped."""
        self.assertEqual(sdk.tag_bows(sdk.bows_of(SKY), 8), ((8, "Weapon_Bow_106", 33), (0, "Weapon_Bow_029", 45)))
        self.assertEqual(sdk.tag_bows(sdk.bows_of(FIELD), 0), ((3, "Weapon_Bow_011", 17), (1, "Weapon_Bow_029", 41)))

    def test_none(self) -> None:
        """No bow alone of its look after one that can go: none, never a guess."""
        for bows in ([], [(0, "A", 5)], [(0, "A", 5), (1, "B", 5), (2, "B", 5)], [(0, "A", 5), (1, "A", 4)]):
            with self.subTest(bows=bows):
                self.assertIsNone(sdk.tag_bows(bows, None))
        self.assertIsNone(sdk.tag_bows([(0, "A", 5), (1, "B", 5)], 0))  # the one before it is equipped

    def answers(self, out: str, back: str) -> list[bool]:
        """The tag's checks with these places answered after each change."""
        gone = "0 Weapon_Bow_105 14\n1 Weapon_Bow_014 40\n2 Weapon_Bow_011 17\n3 Weapon_Bow_006 25\n"
        got = {"tag list": FIELD, "tagged": "Weapon_Bow_011 17", "tag set": "= 1\nok\n", "tag out list": gone}
        got |= {"tag out": out, "tag back list": gone + "4 Weapon_Bow_029 41\n", "tag back": back}
        return list(sdk.tag_checks(got).values())

    def test_judged(self) -> None:
        """The tag with its bow; left at its old place, on a neighbour, or gone."""
        self.assertEqual(self.answers("= 2\nok\n", "= 2\nok\n"), [True, True, True])
        for place in ("= 3\nok\n", "= 1\nok\n", "= -1\nok\n", ""):
            with self.subTest(place=place):
                self.assertEqual(self.answers(place, place), [True, False, False])

    def test_did_not_go(self) -> None:
        """No bow taken out: the tag where it was is no proof."""
        got = {"tag list": FIELD, "tagged": "Weapon_Bow_011 17", "tag set": "= 1\nok\n", "tag out list": FIELD}
        got |= {"tag out": "= 3\nok\n", "tag back list": FIELD, "tag back": "= 3\nok\n"}
        self.assertFalse(list(sdk.tag_checks(got).values())[1])


if __name__ == "__main__":
    unittest.main()
