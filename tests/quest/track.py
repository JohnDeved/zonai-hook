"""quest.track over the built sdk.dylib (mock.c): asked as tools/zn asks it, its answer, what the marker is then, and how
often the game was asked to select. Run in the folder make quest-test lays out."""

from __future__ import annotations

import subprocess
from pathlib import Path

GET = "call quest.tracked"
EGG = "HotSpringEgg"
YIGA = "MinusYiga"
FOLDER = Path.cwd()


def run(mode: str, commands: list[str], sent: int, folder: Path = FOLDER) -> list[str]:
    """The answers to the commands in a fresh game of this mode, which was asked to select (or clear) sent times."""
    text = subprocess.check_output(
        [FOLDER / "mock", FOLDER / "kit/sdk.dylib", mode], cwd=folder, text=True, input="\n".join(commands) + "\n"
    )
    rows = text.split("<<<END>>>\n")
    assert rows.pop().strip() == f"dispatches={sent}", (mode, commands, text)
    assert len(rows) == len(commands), (mode, commands, text)
    return [r.strip() for r in rows]


def track(quest: str, expected: str) -> str:
    """The socket's line."""
    return f"call quest.track {quest} {expected}"


def on(answer: str) -> str:
    """The quest an answer to GET names ("": none)."""
    lines = answer.splitlines()
    assert lines[0] in {"= 0", "= 1"}, answer
    return lines[1].removeprefix("out =").strip()


def refused(mode: str, quest: str, expected: str, folder: Path = FOLDER) -> None:
    """Nothing sent, the marker as it was."""
    before, status, after = run(mode, [GET, track(quest, expected), GET], 0, folder)
    assert status == "= 0" and before == after, (mode, quest, expected, before, status, after)


# ---- success: from another quest, from none, back again, the one tracked already; clear still works on what it picked
before, status, now, journal = run("success", [GET, track(YIGA, EGG), GET, "quests"], 1)
assert (on(before), status, on(now)) == (EGG, "= 1", YIGA)
marked = [line.split() for line in journal.splitlines() if line.endswith(" selected")]
assert [(m[0], m[2]) for m in marked] == [(YIGA, "Begin")] and " FindHotSpring\n" in journal, journal
print("switch OK")
before, status, now = run("none", [GET, track(YIGA, "none"), GET], 1)
assert before.startswith("= 0") and (status, on(now)) == ("= 1", YIGA)
print("no prior selection OK")
first, back, now = run("success", [track(YIGA, EGG), track(EGG, YIGA), GET], 2)
assert (first, back, on(now)) == ("= 1", "= 1", EGG)
first, back, cleared, now, again = run(
    "success", [track(YIGA, EGG), track(EGG, YIGA), GET, track(EGG, EGG), track(YIGA, YIGA)], 2
)
assert (on(cleared), now, again) == (EGG, "= 1", "= 0")
print("back, tracked already (nothing sent) OK")

# ---- the hash committed later: 2, a second ask sends nothing, then the marker is there
status, pending, retry, other, _, now = run(
    "delayed", [track(YIGA, EGG), GET, track(YIGA, EGG), track(EGG, EGG), "commit", GET], 1
)
assert (status, on(pending), retry, other, on(now)) == ("= 2", EGG, "= 0", "= 0", YIGA)
print("pending commit OK")

# ---- expected out of date, or no selection where one was expected
for mode, expected in [
    ("success", "none"),
    ("success", YIGA),
    ("success", "hotspringegg"),
    ("success", "Nobody"),
    ("none", EGG),
    ("none", YIGA),
    ("wrong", EGG),
]:
    refused(mode, YIGA, expected)
refused("wrong", EGG, EGG)
print("stale expectation refused OK")

# ---- quests that cannot be tracked
UNSUITABLE = {
    "Nobody": "no such ID",
    "minusyiga": "another case",
    "none": "no quest",
    "AisyaRescue": "not begun (NotReady)",
    "AmberCollector": "complete",
    "ArrowMeister_Momo": "begun, no text yet (Ready)",
    "BallBring_MiniGame": "not in the journal's list",
    "AssassinGerudoBase": "no objective to show",
    "BirdManContest": "its step not to be read",
}
for quest, why in UNSUITABLE.items():
    refused("success", quest, EGG)
    refused("none", quest, "none")
    print(f"{quest}: {why}: refused OK")

# ---- a game that is not ready for it, or whose manager and marker disagree
for mode in ("no-manager", "no-player", "mismatch", "restore", "unknown", "complete", "loading"):
    refused(mode, YIGA, EGG)
    print(mode, "refused OK")

# ---- sent, but not to be confirmed: the node says success, the manager's selection does not
for mode in ("ignored", "replacement", "read-error", "progress", "foreign-hash"):
    assert run(mode, [track(YIGA, EGG)], 1) == ["= -1"], mode
    print(mode, "indeterminate OK")

# ---- without the node schema, and with two quests of one ID in the list
bare = FOLDER / "bare"
twice = FOLDER / "twice"
rows = (FOLDER / "offline/quests.txt").read_text().splitlines()
for folder, table in ((bare, rows), (twice, [next(r for r in rows if r.startswith(YIGA)), *rows[1:]])):
    (folder / "offline").mkdir(parents=True)
    (folder / "offline/quests.txt").write_text("\n".join(table) + "\n")
(twice / "offline/nodes.txt").symlink_to(FOLDER / "offline/nodes.txt")
refused("success", YIGA, EGG, bare)
print("no node schema refused OK")
refused("success", YIGA, EGG, twice)
print("ambiguous ID refused OK")

# ---- the socket's words: exactly two
for words in ("", YIGA, f"{YIGA} {EGG} now"):
    said, now = run("success", [f"call quest.track {words}".strip(), GET], 0)
    assert "needs exactly" in said and on(now) == EGG, said
print("wrong word counts refused OK")
print("quest.track: all passed")
