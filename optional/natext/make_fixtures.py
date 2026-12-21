"""Construct malformed byte sequences only in the test output directory."""
from pathlib import Path
import shutil

root = Path("build/fixtures")
shutil.copytree("fixtures", root, dirs_exist_ok=True)
(root / "bad/crlf.tsv").write_bytes(b'zonai-resources\t1\r\nlanguage\tUSen\r\nend\t0\r\n')
(root / "bad/no_newline.tsv").write_bytes(b'zonai-resources\t1\nlanguage\tUSen\nmsg\tLayoutMsg/CtrlGuide_00\t0000\tX\nend\t1')
(root / "bad/nul.tsv").write_bytes(b'zonai-resources\t1\nlanguage\tUSen\nmsg\tLayoutMsg/CtrlGuide_00\t0000\tA\x00B\nend\t1\n')
(root / "bad/overlong.tsv").write_bytes(b'zonai-resources\t1\nlanguage\tUSen\nmsg\tLayoutMsg/CtrlGuide_00\t0000\t\xc0\xaf\nend\t1\n')
(root / "bad/surrogate.tsv").write_bytes(b'zonai-resources\t1\nlanguage\tUSen\nmsg\tLayoutMsg/CtrlGuide_00\t0000\t\xed\xa0\x80\nend\t1\n')
(root / "bad/tag.tsv").write_bytes(b'zonai-resources\t1\nlanguage\tUSen\nmsg\tLayoutMsg/CtrlGuide_00\t0000\ta\x0eb\nend\t1\n')
(root / "bad/utf8.tsv").write_bytes(b'zonai-resources\t1\nlanguage\tUSen\nmsg\tLayoutMsg/CtrlGuide_00\t0000\tbad \xc3(\nend\t1\n')
(root / "bad/empty_text.tsv").write_bytes(b'zonai-resources\t1\nlanguage\tUSen\nmsg\tLayoutMsg/CtrlGuide_00\t0000\t\nend\t1\n')
