# SPDX-License-Identifier: MIT
"""n64_pack's data sets: the confined cook's read guard (in a child process:
an audit hook cannot be removed), the shareware's tile files and QFN-built
font tiles."""
import pathlib
import struct
import subprocess
import sys
import tempfile
import unittest

import numpy as np

from tools.cook import n64_pack, src_art
from tools.cook.blood import gui, rff
from tools.cook.blood.source import Extract

ROOT = pathlib.Path(__file__).resolve().parents[3]
GUARD = """
import pathlib, sys
from tools.cook import n64_pack
inside, outside = sys.argv[1:3]
n64_pack.confine([pathlib.Path(inside).parent, *sys.argv[3:]])
pathlib.Path(inside).read_bytes()
with open(outside + ".new", "wb") as f:      # writes are not checked
    f.write(b"x")
try:
    pathlib.Path(outside).read_bytes()
except PermissionError as error:
    print("refused", error)
    sys.exit(0)
print("read")
sys.exit(1)
"""


def colour_qfn(glyphs, baseline):
    """A type-2 QFN: glyphs {code: (pixels[h, w], advance, top)}."""
    records, pixels = [], b""
    for code in range(256):
        if code in glyphs:
            p, advance, top = glyphs[code]
            h, w = p.shape
            records.append(struct.pack("<IBBBb", len(pixels) if w * h else 0, w, h, advance, top))
            pixels += np.asarray(p, np.uint8).T.tobytes()
        else:
            records.append(struct.pack("<IBBBb", 0, 0, 0, 0, 0))
    head = b"FNT\x1a" + b"\x00\x01\x02\x00" + struct.pack("<H", len(pixels)) + bytes([0, 32, 122, 0, 0, baseline])
    head += bytes([255, 1, 8, 8]) + bytes(12)
    return head + b"".join(records) + pixels


class GuardTest(unittest.TestCase):
    def test_read_outside_refused(self):
        with tempfile.TemporaryDirectory() as a, tempfile.TemporaryDirectory() as b:
            inside, outside = pathlib.Path(a, "in.bin"), pathlib.Path(b, "out.bin")
            inside.write_bytes(b"1")
            outside.write_bytes(b"2")
            roots = [str(r) for r in n64_pack.allowed_roots(n64_pack.DATA_SETS["shareware"])[1:]]
            run = subprocess.run([sys.executable, "-c", GUARD, str(inside), str(outside), *roots], cwd=ROOT,
                                 capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
            self.assertIn(f"refused read outside the data set's allowed roots: {outside.resolve()}", run.stdout)

    def test_symlink_out_refused(self):
        with tempfile.TemporaryDirectory() as a, tempfile.TemporaryDirectory() as b:
            target = pathlib.Path(b, "data.bin")
            target.write_bytes(b"2")
            link = pathlib.Path(a, "link.bin")
            link.symlink_to(target)
            pathlib.Path(a, "in.bin").write_bytes(b"1")
            run = subprocess.run([sys.executable, "-c", GUARD, str(pathlib.Path(a, "in.bin")), str(link), str(ROOT)],
                                 cwd=ROOT, capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)

    def test_shareware_refuses_other_data(self):
        with tempfile.TemporaryDirectory() as data, tempfile.TemporaryDirectory() as out:
            pathlib.Path(data, "BLOOD.RFF").write_bytes(b"not the shareware")
            run = subprocess.run([sys.executable, "-m", "tools.cook.n64_pack", "--data-set", "shareware", "--data",
                                  data, "--maps", "e1m1", "-o", f"{out}/p"],
                                 cwd=ROOT, capture_output=True, text=True)
            self.assertNotEqual(run.returncode, 0)
            self.assertIn("n64_pack: BLOOD.RFF: 17 bytes sha256", run.stderr)
            self.assertFalse(pathlib.Path(out, "p").exists())

    def test_shareware_inputs(self):
        rff = n64_pack.shareware.FILES["BLOOD.RFF"][1]
        n64_pack.shareware_inputs({"blood.rff": rff})
        for bad in ({"BLOOD.RFF": "0" * 64}, {"SHA256SUMS.txt": rff}, {"sub/BLOOD.RFF": rff}):
            with self.assertRaises(ValueError):
                n64_pack.shareware_inputs(bad)


class SharewareTilesTest(unittest.TestCase):
    def test_share_art_and_font_tiles(self):
        glyph = np.array([[1, 255], [2, 3], [255, 4]], np.uint8)          # 3 high, 2 wide
        qfn = colour_qfn({32: (np.zeros((0, 0), np.uint8), 3, 0), 65: (glyph, 2, -2)}, baseline=4)
        with tempfile.TemporaryDirectory() as d:
            root = pathlib.Path(d)
            (root / "SHARE000.ART").write_bytes(src_art.build(0, {5: (np.full((2, 2), 7, np.uint8), 0)}, count=4096))
            (root / "BLOOD.RFF").write_bytes(rff.build([("QFN", "FONTBLOD", 1, rff.FLAG_CRYPT, qfn)]))
            x = Extract(root)
            self.assertEqual(x.art_names("blood"), ["share000.art"])
            self.assertEqual(x.games(), ["blood"])
            tiles = x.tileset("blood")
            base = gui.FONT_TILE_BASE + gui.FONT_TILES
            self.assertEqual(sorted(tiles.tiles), [5, base, base + 33])
            space, a = tiles.get(base), tiles.get(base + 33)
            self.assertEqual((space.width, space.height), (3, 4))
            self.assertTrue((np.asarray(space.pixels) == 255).all())
            self.assertEqual((a.width, a.height), (2, 5))
            want = np.full((5, 2), 255, np.uint8)
            want[2:5] = glyph
            self.assertTrue(np.array_equal(a.pixels, want))


if __name__ == "__main__":
    unittest.main()
