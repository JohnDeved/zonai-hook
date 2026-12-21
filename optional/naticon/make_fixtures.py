"""naticon's fixtures, made in the given folder: a synthetic icon catalog and bundles (no game data)."""
import sys
from pathlib import Path

out = Path(sys.argv[1])
(out / "bad").mkdir(parents=True, exist_ok=True)

# the catalog: names as UI/Tex/Icon/<name>.bntx would give them (synthetic)
names = [f"Zn_Item_{c}" for c in "ABCDEFGH"] + [f"Zn_Icon_{i:03d}" for i in range(80)]
(out / "icons.txt").write_text("".join(n + "\n" for n in sorted(names)))

def bundle(*lines: str, end: int | None = None) -> bytes:
    body = [ln for ln in lines]
    return ("zonai-icons\t1\n" + "".join(ln + "\n" for ln in body)
            + f"end\t{len(body) if end is None else end}\n").encode()

(out / "v1.tsv").write_bytes(bundle("icon\tZn_Item_A\tZn_Icon_001", "icon\tZn_Item_B\tZn_Icon_002"))
(out / "v2.tsv").write_bytes(bundle("icon\tZn_Item_A\tZn_Icon_011", "icon\tZn_Item_B\tZn_Icon_012",
                                    "icon\tZn_Item_C\tZn_Item_D"))
(out / "empty.tsv").write_bytes(b"zonai-icons\t1\nend\t0\n")

H = b"zonai-icons\t1\n"
bad = {
    "header": b"zonai-resources\t1\nend\t0\n",
    "version": b"zonai-icons\t2\nend\t0\n",
    "no_end": H + b"icon\tZn_Item_A\tZn_Icon_001\n",
    "count": bundle("icon\tZn_Item_A\tZn_Icon_001", end=2),
    "after_end": bundle("icon\tZn_Item_A\tZn_Icon_001") + b"icon\tZn_Item_B\tZn_Icon_002\n",
    "no_newline": bundle("icon\tZn_Item_A\tZn_Icon_001")[:-1],
    "crlf": H.replace(b"\n", b"\r\n") + b"end\t0\r\n",
    "nul": H + b"icon\tZn_Item_A\x00\tZn_Icon_001\nend\t1\n",
    "fields": bundle("icon\tZn_Item_A\tZn_Icon_001\textra"),
    "few_fields": bundle("icon\tZn_Item_A"),
    "empty_field": bundle("icon\t\tZn_Icon_001"),
    "blank_line": H + b"\nend\t0\n",
    "unknown": bundle("swap\tZn_Item_A\tZn_Icon_001"),
    "texture": bundle("texture\tZn_Item_A\tmy.bntx"),
    "bntx": bundle("bntx\tZn_Item_A\tZn_Icon_001"),
    "png": bundle("png\tZn_Item_A\t/tmp/a.png"),
    "layout": bundle("layout\tPauseMenu\tx"),
    "msg": bundle("msg\tLayoutMsg/X\t0000"),
    "traversal": bundle("icon\tZn_Item_A\t../../Zn_Icon_001"),
    "absolute": bundle("icon\tZn_Item_A\t/UI/Tex/Icon/Zn_Icon_001"),
    "dotted": bundle("icon\tZn_Item_A\tZn_Icon_001.bntx"),
    "space": bundle("icon\tZn_Item_A\tZn Icon"),
    "utf8": bundle("icon\tZn_Item_A\tZn_Icon_é"),
    "too_long": bundle("icon\tZn_Item_A\t" + "Z" * 65),
    "unknown_to": bundle("icon\tZn_Item_A\tZn_Icon_999"),
    "unknown_from": bundle("icon\tZn_Item_Z\tZn_Icon_001"),
    "self": bundle("icon\tZn_Item_A\tZn_Item_A"),
    "duplicate": bundle("icon\tZn_Item_A\tZn_Icon_001", "icon\tZn_Item_A\tZn_Icon_002"),
}
for name, data in bad.items():
    (out / "bad" / f"{name}.tsv").write_bytes(data)
