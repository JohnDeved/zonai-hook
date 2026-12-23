"""The bow fuse: fused from the menu, its cost once, its arrows, its cell's icon; reloaded and unloaded, fuse kept."""

from __future__ import annotations

import json
import re
from typing import TYPE_CHECKING

from zonai.check.util import between, generation, mark_line

if TYPE_CHECKING:
    from pathlib import Path

    from zonai.check.play import Play

BOW_STATUS = re.compile(r"bow's material (\S+) \((\d+) in the pouch\), on the arrow (\S+) ")


BOW_SITES = {  # bow_fuse's hooks and replaced functions: the game's own words
    0x4DAA94: 0xD10143FF,
    0x1D1FDF8: 0x97C10B58,
    0x1D1FA58: 0x940DEF3F,
    0x1D1FFD4: 0x940DE1B7,
    0x1C95A2C: 0x94100B21,
    0x2093E7C: 0xD10443FF,
    0x20932DC: 0xD107C3FF,
    0x2114184: 0x350031D5,
    0x2177088: 0x35000208,
    0x217830C: 0xD61F0140,
    0x20AB6C8: 0xD10203FF,
    0x20D4E40: 0x97AB3D20,
    0xCE22C0: 0x97FB0800,
}


GETTERS = (0x16FAC0, 0x6E8E88, 0x6E76D0, 0x19F9D4, 0x2A9E5AC, 0x9EEE70, 0x1B02F8)  # the game data getters bow_fuse
# answers through the SDK's gdfields: the SDK's replacements, with bow_fuse in or out
DURABILITY = "durability/durability (postfix)"
SHARED = {  # bow_fuse's places that another mod has too: theirs alone once bow_fuse is out (the rest are the game's)
    0x2093E7C: DURABILITY,  # pause_bow_item_pass
    0x20932DC: DURABILITY,  # pause_item_cell_setup
}
MENU = {  # the SDK's hooks for menu.refresh, with who else is there
    0x2176BE0: f"sdk/sdk, {DURABILITY}",  # pause_item_details
    0x217B5FC: "sdk/sdk",  # pause_menu_events
}


BOW_SHARED = (
    0x57592C  # the save file's open: bow_fuse's and the SDK's hook (chained), the SDK's alone once bow_fuse is out
)


BOW_FUSED = re.compile(r"bow_fuse: (\S+) \(place (\d+)\) fused with (\S+)$", re.MULTILINE)


BOW_PLACE = re.compile(r"bow_fuse: place (\d+) \S+ life -?\d+( equipped)?(, fused with (\S+))?")


BOW_STATUS_LINE = r"bow_fuse: player .* \(its user"


def bow_status(p: Play, arrow: dict[str, str] | None = None) -> None:
    """The bow's state after a draw (its arrow given the bow's material) put away: "bowfuse", logged by its hook.

    arrow: the nocked arrow and its material as the SDK's natives read them while it is drawn, into it.
    """
    after = p.seq()
    p.ask("pad zr 1.8 then zr+b 0.3 then b 0.3")
    if arrow is not None:
        p.frames(80)  # drawn, the bow's material on the arrow by now
        arrow["nocked"] = p.ask("call player.nocked_arrow")
        nocked = re.search(r"^= (0x[0-9a-f]+)", arrow["nocked"], re.MULTILINE)
        arrow["material"] = p.ask(f"call actor.arrow_material {nocked[1]}") if nocked else ""
    p.event("pad_done", after, 10)
    p.cmd("bowfuse")
    p.wait(BOW_STATUS_LINE, 5)


def bow_phase(p: Play) -> None:
    """Bow fuse: the menu's material fused with ZL (cost 2), then two shots, a put-away and a draw ended unused."""
    p.mark("fuse")
    p.cmd("value bow_fuse.cost 2")
    p.sync()
    p.pad("zr 1.2 then zr+up 1.6 then zr 1.5 then zr+zl 0.3 then zr 0.8 then zr+b 0.3 then b 0.3")
    p.wait(r"bow_fuse: \S+ \(place \d+\) fused with", 5)
    bow_status(p)
    # the bow picker (aiming, Right held): its cells set up, the fused one's material in its corner. bow_fuse asks for
    # the material's icon at the fuse, so it is there before the first cell shows it
    p.mark("picker")
    material = fused_material((p.out / "game.log").read_text(encoding="utf-8", errors="replace"), "picker")
    icon = {"material": material, "before": p.ask(f"call icon.texture {material}") if material else ""}
    p.pad("zr 1.2 then zr+right 1.5 then zr 0.4 then zr+b 0.3 then b 0.3")
    icon["after"] = p.ask(f"call icon.texture {material}") if material else ""
    (p.out / "bow_icon.json").write_text(json.dumps(icon, indent=1) + "\n")
    p.mark("shots")
    p.pad("zr 1.5 then none 1.5 then zr 1.5 then none 1.5")  # two shots: the bow's life twice (pouch_item)
    p.pad("zr 1.5 then zr+b 0.3 then b 0.3")  # a draw put away
    p.pad("zr 1.2 then zr+up 1.6 then zr+up 0.8 then none 2.5 then zr+b 0.3 then b 0.3")  # a draw ended unused
    arrow: dict[str, str] = {}
    bow_status(p, arrow)
    (p.out / "arrow.json").write_text(json.dumps(arrow, indent=1) + "\n")
    p.mark("bowdone")


def bow_reload_phase(p: Play) -> None:
    """Bow fuse reloaded (the fuse kept), unloaded (its sites' words), then back from its start version."""
    p.mark("bowreload")
    p.cmd(f"reload! {p.out / 'mods/bow_fuse.dylib'}")
    p.sync()
    bow_status(p)
    p.mark("bowunload")
    p.cmd("unload bow_fuse")
    for site in BOW_SITES:
        p.cmd(f"word {site:x}")
    p.cmd("patches")
    p.sync()
    p.mark("bowstart")
    p.cmd("start bow_fuse")  # back for the phases after (its fuse is the SDK's tag: kept whatever bow_fuse does)
    p.sync()


def fused_material(text: str, end: str = "shots") -> str:
    """The material the bow phase fused ("" for none), up to a mark."""
    fused = BOW_FUSED.search(between(text, "fuse", end))
    return fused.group(3) if fused else ""


def only_equipped_fused(text: str) -> bool:
    """The status after the fuse: one bow fused, the equipped one (its place in the pouch, not its kind)."""
    places = BOW_PLACE.findall(between(text, "fuse", "shots"))
    fused = [p for p in places if p[3]]
    return len(fused) == 1 and fused[0][1] == " equipped" and len(places) > 1


TEXTURE = re.compile(r"^= (0x[0-9a-f]+)$", re.MULTILINE)


def icon_loaded(text: str, out: Path) -> bool:
    """The fused material's icon loaded before the bow picker opened (bow_icon.json: its texture then, and after it)."""
    material = fused_material(text)
    path = out / "bow_icon.json"
    icon = json.loads(path.read_text()) if path.is_file() else {}
    picker = re.search(mark_line("picker"), text)
    before, after = TEXTURE.search(icon.get("before", "")), TEXTURE.search(icon.get("after", ""))
    return (
        icon.get("material") == material
        and picker is not None
        and f"icon: {material}'s texture loaded" in text[: picker.start()]
        and before is not None
        and after is not None
        and before[1] == after[1]
    )


def arrow_ok(out: Path, material: str) -> bool:
    """The SDK's arrow natives while the fused bow was drawn (arrow.json): an arrow, its material the bow's."""
    arrow = json.loads((out / "arrow.json").read_text()) if (out / "arrow.json").exists() else {}
    return (
        bool(material)
        and bool(re.search(r"^= 0x[0-9a-f]+", arrow.get("nocked", ""), re.MULTILINE))
        and (f"out = {material}\n" in arrow.get("material", ""))
    )


def bow_checks(text: str, out: Path) -> dict[str, bool]:
    """Bow fuse: one bow fused, its cost taken once, its material's icon on its cell, then none for its arrows."""
    before = BOW_STATUS.findall(between(text, "fuse", "shots"))
    after = BOW_STATUS.findall(between(text, "shots", "bowdone"))
    material = fused_material(text)
    return {
        "bow fuse: ZL fuses the menu's material, its cost taken": bool(material),
        "bow fuse: that bow fused (its place), not its kind": only_equipped_fused(text),
        "bow fuse: the material's icon loaded for the bow's cell (the bow picker)": icon_loaded(text, out),
        "bow fuse: the bow's arrows carry it": bool(after) and after[-1][0] == material and after[-1][2] == material,
        "bow fuse: none taken over two shots, a put-away and an unused draw": (
            bool(before) and bool(after) and before[-1][0] == material and before[-1][1] == after[-1][1]
        ),
        "player.nocked_arrow and actor.arrow_material: the drawn arrow carries the bow's material": arrow_ok(
            out, material
        ),
        "pouch_item: the bow's life as it shoots": bool(
            re.search(r"pouch: item Bow \d+ Life \d+ -> \d+", between(text, "shots", "bowdone"))
        ),
    }


def hooked(text: str, site: int) -> str:
    """Who hooks a place, as the last "patches" says ("" when it does not name the place)."""
    found = re.findall(rf"patches main\+{site:#x} hook: ([^\r\n]*)", text)
    return found[-1] if found else ""


def bow_reload_checks(text: str) -> dict[str, bool]:
    """Bow fuse across a reload and an unload."""
    material = fused_material(text)
    was = generation(text, "bow_fuse", "bowreload")
    reloaded = BOW_STATUS.findall(between(text, "bowreload", "bowunload"))
    unloaded = between(text, "bowunload", "bowstart")
    return {
        "bow fuse: a forced reload keeps the bow's material": (
            f"bow_fuse: generation {was + 1} in" in between(text, "bowreload", "bowunload")
            and bool(material)
            and bool(reloaded)
            and reloaded[-1][0] == material
        ),
        "bow fuse unloaded: its sites the game's own again, or the other mod's alone": "bow_fuse/" not in unloaded
        and all(
            hooked(unloaded, site) == SHARED[site]
            if site in SHARED
            else f"main+{site:#x}: the game's own again" in unloaded and f"main+{site:#x} {word:08x}" in unloaded
            for site, word in BOW_SITES.items()
        ),
        "bow fuse unloaded: the save file's open hooked by the SDK alone": (
            f"patches main+{BOW_SHARED:#x} hook: sdk/sdk\n" in unloaded.replace("\r", "")
        ),
        "bow fuse unloaded: the game data getters and the menu's hooks still the SDK's": all(
            f"patches main+{site:#x} replace: sdk/sdk\n" in unloaded.replace("\r", "") for site in GETTERS
        )
        and all(hooked(unloaded, site) == owners for site, owners in MENU.items()),
    }
