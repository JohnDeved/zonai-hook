"""Generate the private scripts module from the same local v143 data as catalogs.py."""

import argparse
import json
import re
from pathlib import Path

import catalogs
import romfs

ROOT = Path(__file__).resolve().parents[2]


def generate(rom):

    def read(path):
        return romfs.Byml8(rom.read(path)).document()

    table = read("Cooking/CookingTable.game__cooking__Table.bgyml")
    tags = read("RSDB/Tag.Product.143.rstbl.byml.zs")
    bits = bytes.fromhex(tags["BitTable"])
    keys = tags["TagList"]
    paths = tags["PathList"]
    assert len(bits) == (len(keys) * (len(paths) // 3) + 7) // 8
    groups = {}
    for i in range(0, len(paths), 3):
        if paths[i] != "Work/Actor/":
            continue
        start = i // 3 * len(keys)
        groups[paths[i + 1]] = [
            key for j, key in enumerate(keys, start) if key.startswith("Cook") and bits[j // 8] & (1 << (j % 8))
        ]
    assert "CookFruit" in groups["Item_Fruit_A"] and "CookMeat" in groups["Item_Meat_11"]
    labels = {}
    for line in (ROOT / "data/game/items.txt").read_text().splitlines():
        actor, _, _, *label = line.split()
        labels[actor] = re.sub(r"\{[^}]*\}", "", " ".join(label)) or actor
    attachments = {
        row["__RowId"]: row for row in read("RSDB/AttachmentActorInfo.Product.143.rstbl.byml.zs")
    }
    messages = catalogs.messages(rom)
    descriptions = messages["ActorMsg/PouchContent"]
    # Require the local captions and event text before emitting these use hints.
    assert "fire" in descriptions["FldObj_Pinecone_A_01_Caption"]
    assert "whirlwind" in messages["EventFlowMsg/Npc_RitoHatago004"]["Talk_0007"]
    uses = {"FldObj_Pinecone_A_01": ["updraft-on-fire"]}
    for seed in ("LightBall_Small", "LightBall_Large"):
        assert "light" in descriptions[seed + "_Caption"] and "struck" in descriptions[seed + "_Caption"]
        uses[seed] = ["light-on-impact"]
    pouch = {}
    materials = {}
    for row in catalogs.table(rom, catalogs.ITEMS):
        actor = row["__RowId"]
        if row.get("PouchCategory") != "Material":
            continue
        attachment = attachments.get(actor, {})
        types = attachment.get("AttachmentAdditionalSubType", "").split(",")
        if {"Blunt", "ShatterWeapon"}.issubset(types):
            uses.setdefault(actor, []).append("mining")
        pouch[actor] = dict(
            uses=uses.get(actor, []),
            label=labels[actor],
            fuseTags=[tag for tag in types if tag in {"Blunt", "ShatterWeapon"}],
            fuseDamage=attachment.get("AttachmentAdditionalDamage"),
        )
        if "Cook" not in groups.get(actor, []):
            continue
        materials[actor] = dict(
            label=labels[actor], tags=groups[actor], hp=row.get("HitPointRecover", 0),
            effect=row.get("CureEffectType", "None"), power=row.get("CureEffectLevel", 0),
            extra=row.get("SpiceBoostHitPointRecover", 0), time=row.get("SpiceBoostEffectiveTime", 0),
            critical=row.get("SpiceBoostSuccessRate", 0),
        )

    def rules(rows):
        for row in rows:
            actor = row["ResultActorName"]
            assert row.get("SingleRecipeMaterialNum", 1) == 1
            targets = [[t["Name"] for t in slot["TargetList"]] for slot in row["MaterialList"]]
            yield [actor, labels[actor], row.get("Bonus", {}).get("Heart", 0), targets]

    system = table["SystemData"]
    effects = {x["Name"]: [x["Rate"], x["MinLv"], x["MaxLv"], x["BaseTime"]] for x in system["EffectList"]}
    return dict(pouch=pouch, materials=materials, single=list(rules(table["SingleRecipeList"])), mixed=list(rules(table["RecipeList"])),
                effects=effects, recovery=system["LifeRecoverRate"], extract=system["EnemyExtractActorName"],
                failure=system["FailActorName"], fairy=system["FairyActorName"])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("romfs", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    rom = romfs.Rom(args.romfs)
    data = generate(rom)
    rows = catalogs.quests(rom, catalogs.messages(rom))
    if len(rows) != 285:
        raise ValueError("expected 285 quest definitions for 1.4.3")
    folder = args.output / "scripts/lib"
    folder.mkdir(parents=True, exist_ok=True)
    (args.output / "quests.txt").write_text("\n".join(rows) + "\n")
    inventory = {"pouch": data.pop("pouch")}
    for name, entries in [("inventory", inventory), ("cooking", data)]:
        out = folder / f"{name}-data.js"
        out.write_text("// Generated locally by tools/gen/cooking.py (v143).\n" + "".join(
            f"export const {key} = {json.dumps(value, separators=(',', ':'))};\n" for key, value in entries.items()
        ))
    print(len(inventory["pouch"]), "materials", len(data["materials"]), "cookable",
          len(data["single"]), "single", len(data["mixed"]), "mixed")
