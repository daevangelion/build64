# SPDX-License-Identifier: MIT
"""Art budget pieces against synthetic inputs made here."""
import os
import pathlib
import struct
import tempfile
import unittest

import numpy as np

from tools.cook import artbudget, n64_tiles, src_art, tilefmt


def key_file(records, fields=48):
    """A key-record file (oracle-fixtures.md 13): records of (tick, player sprite, [sprite rows])."""
    out = b"B64K" + struct.pack("<7i", 1, 2, 3, fields, artbudget.SPRITE.itemsize, len(records), 300)
    for tick, player, sprites in records:
        values = [0] * fields
        values[0], values[1], values[41] = 100, 200, player
        out += struct.pack("<12i", tick, *([0] * 11)) + struct.pack(f"<{fields}i", *values) + struct.pack("<Ii", 7, 9)
        rows = np.zeros(len(sprites), artbudget.SPRITE)
        for row, (index, x, y, picnum, statnum, kind, cstat, repeat) in zip(rows, sprites):
            row["index"], row["x"], row["y"], row["picnum"], row["statnum"] = index, x, y, picnum, statnum
            row["lotag"], row["cstat"], row["xrepeat"], row["yrepeat"] = kind, cstat, repeat, repeat
        out += struct.pack("<ii", len(sprites), len(sprites)) + rows.tobytes() + struct.pack("<i", 0)
        out += struct.pack("<i", 2) + bytes(32) + struct.pack("<i", 3) + bytes(36) + bytes(8)
    return out


def tileset(extra=None):
    hole = np.array([[1, 255], [255, 2]], np.uint8)
    solid = np.full((2, 2), 3, np.uint8)
    walk = 1 | (src_art.ANIM_FORWARD << 6) | (1 << 28)        # 2 frames, 5 views: tiles 10..19
    data = {n: (hole, 0) for n in range(10, 20)}
    data[10] = (hole, walk)
    data.update({30: (hole, 0), 31: (solid, 0), 32: (hole, 0), 33: (hole * 1, 0), 40: (hole, 0)})
    data.update(extra or {})
    return src_art.TileSet([src_art.parse(src_art.build(0, data, count=64))])


class KeyRecordTest(unittest.TestCase):
    def setUp(self):
        self.scratch = tempfile.TemporaryDirectory(dir=os.environ.get("TMPDIR"))
        root = pathlib.Path(self.scratch.name)
        (root / "trace" / "e1m1").mkdir(parents=True)
        (root / "trace" / "cp01").mkdir(parents=True)
        hidden = [(i, 0, 0, 40, 0, 709, 0x8000, 64) for i in range(100, 158)]
        self.records = [(0, 1, [(1, 100, 200, 5, 6, 231, 0, 40), (7, 400, 600, 10, 6, 201, 0x101, 40)] + hidden),
                        (300, 1, [(7, 100, 712, 11, 6, 201, 1, 40), (9, 100, 264, 30, 1, 0, 0, 32)])]
        (root / "trace" / "e1m1" / "camp.k300").write_bytes(key_file(self.records))
        (root / "trace" / "cp01" / "camp.k300").write_bytes(key_file(self.records[1:]))
        self.root = root

    def tearDown(self):
        self.scratch.cleanup()

    def test_records_and_samples(self):
        path = self.root / "trace" / "e1m1" / "camp.k300"
        got = list(artbudget.key_records(path))
        self.assertEqual([(tick, int(player[41]), len(sprites)) for tick, player, sprites in got], [(0, 1, 60), (300, 1, 2)])
        self.assertEqual((int(got[0][2][1]["picnum"]), int(got[0][2][1]["cstat"]), int(got[1][2][1]["xrepeat"])), (10, 0x101, 32))
        path.write_bytes(path.read_bytes() + b"\0")
        with self.assertRaises(ValueError):
            list(artbudget.key_records(path))
        path.write_bytes(key_file(self.records))
        samples, files = artbudget.oracle_samples(self.root)
        self.assertEqual((files, len(samples["blood"][0]), len(samples["cryptic"][0])), (2, 61, 2))   # the player's sprite left out
        sprites, dist = samples["blood"]
        self.assertEqual(dist[sprites["index"] == 7].tolist(), [500.0, 512.0])
        self.assertEqual(artbudget.hidden_kinds(samples), {(0, 709)})


class UsesTest(unittest.TestCase):
    def test_classes_by_priority_and_views(self):
        u = artbudget.Uses(tileset())
        self.assertEqual(u.add("actor", 10), set(range(10, 20)))           # 2 frames x 5 views
        self.assertEqual(u.add("weapon/HUD", 10, views=False), {10, 11})
        u.sprite(3, {"picnum": 30, "cstat": 0, "xrepeat": 40, "yrepeat": 32})
        u.sprite(0, {"picnum": 30, "cstat": artbudget.CSTAT_HITSCAN, "xrepeat": 64, "yrepeat": 64})
        u.sprite(1, {"picnum": 32, "cstat": 0, "xrepeat": 8, "yrepeat": 8})
        u.add("PC 2D only", 33, views=False)
        self.assertEqual([u.of(n) for n in (10, 19, 30, 32, 33, 40)],
                         ["actor", "actor", "pickup", "effect", "PC 2D only", "unreferenced"])
        self.assertEqual((u.placed[30], u.hit, u.repeats[30]), ("pickup", {30}, [(40, 32), (64, 64)]))
        # a replaced Cryptic Passage tile is what its own maps make of it
        u.replaced = {10}
        u.sprite(0, {"picnum": 10, "cstat": 0, "xrepeat": 64, "yrepeat": 64})
        self.assertEqual((u.of(10), u.of(11)), ("decor", "actor"))

    def test_mask_split_shares_bitmaps_and_keeps_the_best_class(self):
        a, b = artbudget.Uses(tileset()), artbudget.Uses(tileset({41: (np.array([[255, 7]], np.uint8), 0)}))
        a.sprite(6, {"picnum": 30, "cstat": artbudget.CSTAT_HITSCAN, "xrepeat": 40, "yrepeat": 40})
        b.usage.repeat.add(41)
        bitmaps = artbudget.mask_split({"blood": a, "cryptic": b})
        self.assertEqual(len(bitmaps), 2)                                   # every 2x2 hole tile shares one bitmap
        shared = next(m for m in bitmaps if "actor" in m[1])
        self.assertEqual((shared[0], shared[2]), (1, True))
        self.assertEqual(sorted(next(m for m in bitmaps if m is not shared)[1]), ["world"])


class ReduceTest(unittest.TestCase):
    def test_art_rules(self):
        rules = artbudget.parse_art("actor=1/2,decor=1:2,effect=1/4:1,pc2d=drop,weapon=1,pickup=rows:1")
        self.assertEqual(rules, {"actor": (1, 0), "decor": (0, 2), "effect": (2, 1), "PC 2D only": "drop",
                                 "weapon/HUD": (0, 0), "pickup": ("rows", 1)})
        self.assertEqual(artbudget.parse_art(""), {})
        for bad in ("actors=1/2", "actor", "actor=1/3", "actor=1/2:0", "actor=1/2:x", "actor=rows", "actor=rows:0"):
            with self.assertRaises(ValueError):
                artbudget.parse_art(bad)

    def test_size_codes_and_reduced_pictures(self):
        self.assertEqual([n64_tiles.size_code(c, s) for c, s in ((48, 48), (64, 100), (32, 64), (50, 100), (25, 100),
                                                                (24, 47), (1, 3))],
                         [0, 7, 6, 0x81, 0x82, 0x81, 1])
        with self.assertRaises(ValueError):
            n64_tiles.size_code(30, 100)
        look = tilefmt.Lookup(np.repeat(np.arange(256, dtype=np.uint8)[:, None], 3, axis=1))
        pixels = np.tile(np.arange(47, dtype=np.uint8), (9, 1))
        self.assertIs(artbudget.reduced(pixels, look, 0), pixels)
        self.assertEqual(artbudget.reduced(pixels, look, 1).shape, (5, 24))
        self.assertEqual(artbudget.reduced(pixels, look, 2).shape, (3, 12))
        self.assertEqual(artbudget.reduced(pixels, look, 1, (16, 8)).shape, (4, 8))      # of a stated stored size
        store = n64_tiles.Store({0: look})
        probe = store.probe(pixels)
        self.assertEqual((probe.width, probe.height, len(store.blob), store.stats["tiles"]), (47, 9, 0, 0))

    def test_half_and_quarter(self):
        rgb = np.zeros((256, 3), np.uint8)
        rgb[:255] = np.arange(255)[:, None]
        artbudget._STATE["looks"] = {0: tilefmt.Lookup(rgb)}
        pixels = np.tile(np.arange(64, dtype=np.uint8) * 3, (96, 1))        # 64 x 96 gradient, CI8 natively
        native, half, quarter = artbudget.reduce_job(("sprite", pixels, (0,), 64, 96))
        self.assertEqual((native["w"], native["h"], native["mean"]), (64, 96, 0.0))
        self.assertEqual((half["w"], half["h"], quarter["w"], quarter["h"]), (32, 48, 16, 24))
        self.assertTrue(half["bytes"] > quarter["bytes"] > 0 and half["pieces"] == 1)
        self.assertTrue(0.0 < half["mean"] < quarter["mean"])
        self.assertEqual((artbudget.half_size(1), artbudget.half_size(5)), (1, 3))
        surface = artbudget.reduce_job(("surface", pixels, (0,), 32, 128))   # stored below its 64 x 128 period already
        self.assertGreater(surface[0]["mean"], 0.0)
        self.assertEqual((surface[1]["w"], surface[1]["h"]), (16, 64))

    def test_output_inside_the_repository_is_refused(self):
        with self.assertRaises(SystemExit):
            artbudget.main(["--out", str(pathlib.Path(artbudget.__file__).parent / "out")])


if __name__ == "__main__":
    unittest.main()
