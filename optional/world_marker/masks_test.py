#!/usr/bin/env python3.14
"""The ray masks world_marker uses, against the game's own files: what hides a marker, and what does not.

The masks and layers (Phive/Config/PhiveConfig.byml), the collision bodies of every actor (Pack/Actor) and the layers of
the fixed world (Phive/StaticCompoundBody). Read only; some ten seconds.
  python3.14 optional/world_marker/masks_test.py [<main.patched.bin> [<masks.txt out>]]

With the game's code: that the ray's node takes CustomReceiver and NoHit out of every mask. masks.txt, for the offline
test: "L <bit> <layer>" and "M <mask> <bits, as the node uses them>".
"""

from __future__ import annotations

import re
import struct
import sys
from collections import Counter
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools" / "re"))
import romfs

STRUCTURE, ANYTHING, GROUND = "CanBeMiasma", "FilterCameraBody", "HitOnlyGround"
FIXED = {"GroundHighRes", "GroundHighResSmooth"}
SOLID = FIXED | {
    "GroundHighResRough",
    "GroundObject",
    "GroundStaticTree",
    "Object",
    "SmallObject",
    "Player",
    "Friendly",
    "Character",
    "HugeCharacter",
}
NEVER = {
    "Object",
    "SmallObject",
    "GroundObject",
    "Player",
    "Friendly",
    "Character",
    "HugeCharacter",
    "RiddenRaumiGolem",
    "GroundStaticTree",
    "LowTree",
}
# what arrows, a ridden horse, characters' ground and feet stand on or stick in: the terrain is in each of these
ON_TERRAIN = ("BulletBody", "GroundForHorseRiddenByPlayer", "NpcAttachGround", "FootIK", "HitOnlyNonObjectGround")
LIVING = re.compile(r"^(Dm_)?(Player|Npc_|Enemy_|Animal_|GameRomHorse|Sage_)")
PLANT = re.compile(r"^(Minus)?Obj_(Tree|Plant)")
# the only living things with a body among the fixed ones (Molduga's own mound; one trader's donkey)
KNOWN_LIVING = {"Enemy_Sandworm", "GameRomHorseForStreetVender"}
# plants the game builds as fixed ground: stumps, the hollow giant trees, two more kinds of large ones, two weeds
KNOWN_PLANT = re.compile(r"Stump|TreeGiantHollow|TreeGashamahi|TreeGeneralleaf_E_LL|Plant_Weed_C")
RAY_NODE = 0x26EFBB0  # QueryPhysicsRayCastEntity's code
TAKES_OUT = (RAY_NODE + 0x10C, 0x120E7508)  # and w8, w8, #0xfffcffff
LAYERS_AT = 0x310  # a static compound's layers: big-endian words, 0xff none
Body = dict[str, str]


def bodies(rom: romfs.Rom, paths: list[str]) -> dict[str, list[tuple[str, Body]]]:
    """Each actor's collision bodies: their names and parameters."""
    out = {}
    for path in paths:
        pack = rom.read(path)
        out[path.removeprefix("Pack/Actor/").removesuffix(".pack.zs")] = [
            (name.split("/")[-1].split(".")[0], romfs.Byml8(pack[lo:hi]).document())
            for name, (lo, hi) in romfs.sarc_members(pack).items()
            if "/RigidBodyEntityParam/" in name
        ]
    return out


def layer(body: Body | None, named: dict[str, Body]) -> str:
    """A body's layer, its own or the one it takes from its parents ("": none said)."""
    while body:
        if "LayerEntity" in body:
            return body["LayerEntity"]
        body = named.get(body.get("$parent", "").split("/")[-1].split(".")[0])
    return ""


def fixed_world(rom: romfs.Rom, paths: list[str], names: list[str]) -> Counter[str]:
    """How many of the fixed world's files have bodies in each layer."""
    out: Counter[str] = Counter()
    for path in paths:
        words = struct.unpack_from(">32I", rom.read(path), LAYERS_AT)
        out.update({names[n] for n in words if n < len(names)})
    return out


def main() -> int:
    """The checks: 0 when they hold."""
    rom = romfs.Rom()
    pack = rom.read("Pack/Bootup.Nin_NX_NVN.pack.zs")
    lo, hi = next(v for k, v in romfs.sarc_members(pack).items() if k.endswith("PhiveConfig.byml"))
    config = romfs.Byml8(pack[lo:hi]).document()
    layers = config["LayerEntityCollection"]
    order = [m["ComponentName"] for m in config["LayerHitMaskEntityCollection"]]
    taken = 1 << layers.index("NoHit") | 1 << layers.index("CustomReceiver")
    masks = {m["ComponentName"]: m["MaskValue"] & ~taken for m in config["LayerHitMaskEntityCollection"]}
    hits = {k: {n for i, n in enumerate(layers) if v >> i & 1} for k, v in masks.items()}
    for name in (STRUCTURE, ANYTHING, GROUND):
        print(f"{name} (number {order.index(name)}) {masks[name]:#x}: hits {sorted(hits[name])}")

    index = romfs.read_index(romfs.ROMFS / "runtime-index.bin")
    actors = bodies(rom, [p for p in index if p.startswith("Pack/Actor/")])
    named = {name: body for all_of in actors.values() for name, body in all_of}
    on = {actor: {layer(body, named) for _, body in all_of} for actor, all_of in actors.items()}
    living = {a for a in on if LIVING.match(a)}
    plants = {a for a in on if PLANT.match(a)}
    in_way = {a for a in on if on[a] & hits[STRUCTURE]}
    world = fixed_world(rom, [p for p in index if p.startswith("Phive/StaticCompoundBody/")], layers)
    print(
        f"{len(on)} actors: {len(living)} living, {len(plants)} plants, {len(in_way)} in the way of the line of sight"
    )
    print(f"plants among them (fixed ground to the game): {sorted(plants & in_way)}")
    print(f"the fixed world's files, by layer: {dict(world)}")
    only = [k for k, v in hits.items() if v >= FIXED and not v & NEVER]
    print(f"masks with the fixed layers and nothing that must not hide: {only}")

    checks = {
        "the line of sight hits the fixed layers and no other": hits[STRUCTURE] == FIXED,
        "so no Link, character, tree or object": not hits[STRUCTURE] & NEVER,
        "a rough body is never without a fixed one": all(on[a] & FIXED for a in on if "GroundHighResRough" in on[a]),
        "the terrain is in the line of sight: the one fixed layer all that stands on it hits": set.intersection(
            *(hits[k] & (FIXED | {"GroundHighResRough"}) for k in ON_TERRAIN)
        )
        == {"GroundHighRes"},
        "the fixed world has it nearly everywhere": world["GroundHighRes"] > 20 * world["Water"] > 0,
        "nothing living is in the way but the two known": living & in_way == KNOWN_LIVING,
        "Link, and living things, were there to look at": {"Player"} <= living and len(living) > 500,
        "no plant is in the way but the known fixed ones": all(KNOWN_PLANT.search(a) for a in plants & in_way),
        "trees were there to look at": sum("GroundStaticTree" in on[a] for a in plants) > 100,
        "the test's ray hits everything solid, not the camera": hits[ANYTHING] >= SOLID
        and "CameraBody" not in hits[ANYTHING],
        "the old ground's ray would take a tree for the ground": "GroundStaticTree" in hits[GROUND],
    }
    if len(sys.argv) > 1:
        with Path(sys.argv[1]).open("rb") as code:
            code.seek(TAKES_OUT[0])
            word = struct.unpack("<I", code.read(4))[0]
        checks["the ray's node takes CustomReceiver and NoHit out"] = word == TAKES_OUT[1]
    for what, ok in checks.items():
        print("ok  " if ok else "FAIL", what)
    if len(sys.argv) > 2:  # noqa: PLR2004
        lines = [f"L {i} {n}" for i, n in enumerate(layers)] + [f"M {k} {v:#x}" for k, v in masks.items()]
        Path(sys.argv[2]).write_text("\n".join(lines) + "\n", encoding="utf-8")
    return 0 if all(checks.values()) else 1


if __name__ == "__main__":
    sys.exit(main())
