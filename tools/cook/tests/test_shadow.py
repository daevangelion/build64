# SPDX-License-Identifier: MIT
"""The Shadow Warrior front end's rules (docs/specs/sw-data.md, sw-cook.md)
and the name-keyed sample directory, against synthetic inputs made here;
the counts the specs give against the player's data when it is present."""
import struct
import tempfile
import types
import unittest
import unittest.mock

import numpy as np

from tools.cook import build_map, n64_map, n64_models, n64_snd, n64_tiles, src_art, src_kvx
from tools.cook.shadow import cart, maps, source
from tools.cook.strict import SourceError

SQUARE = ((0, 0), (64, 0), (64, 64), (0, 64))


def square(at, first, x0=0, y0=0, links=None):
    """Four walls of a square at (x0, y0); links {side: (nextwall, nextsector)}."""
    links = links or {}
    out = []
    for i, (x, y) in enumerate(SQUARE):
        nw, ns = links.get(i, (-1, -1))
        out.append(build_map.WALL.make(x=x + x0, y=y + y0, point2=first + (i + 1) % 4, nextwall=nw, nextsector=ns))
    return out


def plain_map(sprites=(), extra=-1, start_sector=0, floorstat=(0, 0, 0), wall_fields=None):
    """Three sectors: 0 alone at (0, 0); 1 and 2 joined by a wall, at (1000, 0)
    and (1064, 0)."""
    walls = square(0, 0) + square(1, 4, 1000, 0, {1: (11, 2)}) + square(2, 8, 1064, 0, {3: (5, 1)})
    for w, fields in (wall_fields or {}).items():
        walls[w] = walls[w]._replace(**fields)
    sectors = [build_map.SECTOR.make(wallptr=4 * i, wallnum=4, extra=extra if i == 0 else 0, floorstat=floorstat[i])
               for i in range(3)]
    sprites = [build_map.SPRITE.make(**s) for s in sprites]
    data = build_map.write_plain((7, 10, 20, 30, 0, start_sector), sectors, walls, sprites)
    return build_map.read_plain(data, strict=False)


def marker(slot, hitag, x, y, sect, **more):
    return dict(picnum=maps.MARKER, hitag=hitag, lotag=slot, x=x, y=y, sectnum=sect, **more)


class ShiftTest(unittest.TestCase):
    def test_groups_move_in_slot_order_from_current_positions(self):
        sprites = [marker(0, maps.BASE, 5, 5, 0),               # 0: base slot 0
                   marker(1, maps.OFFSET, 1010, 10, 1),         # 1: offset slot 1: group {1, 2} by (-1005, -5)
                   marker(1, maps.OFFSET, 9, 9, 0),             # 2: slot 1 again: the lower index counts
                   marker(3, maps.OFFSET, 1020, 20, 2),         # 3: offset slot 3, base slot 2
                   marker(2, maps.BASE, 1030, 30, 1),           # 4: base slot 2, inside the group: moved first
                   dict(picnum=1, x=1040, y=40, sectnum=2)]     # 5: an ordinary sprite of the group
        c = maps.cook(plain_map(sprites, start_sector=2))
        self.assertEqual([(g.slot, g.marker, g.base_slot, g.d, g.sectors, g.start) for g in c.groups],
                         [(1, 1, 0, (-1005, -5), [1, 2], True), (3, 3, 2, (10, 10), [2, 1], True)])
        # walls of sectors 1, 2 moved by both; sector 0 never
        self.assertEqual((c.walls[0].x, c.walls[0].y), (0, 0))
        self.assertEqual((c.walls[4].x, c.walls[4].y), (1000 - 995, -5 + 10 + 0))
        self.assertEqual([(s.x, s.y) for s in c.sprites],
                         [(5, 5), (15, 15), (9, 9), (25, 25), (35, 35), (45, 45)])
        self.assertEqual(c.start[:2], (10 - 995, 20 + 5))
        self.assertEqual([s.statnum for s in c.sprites], [0] * 6)     # markers stay for the game to delete
        moved = maps.shift(c.sectors, c.walls, c.sprites, c.start)[3]
        self.assertEqual([g.d for g in moved], [(-10, -10), (10, 10)])   # a second application is not a no-op

    def test_offset_marker_in_slot_zero_moves_by_zero(self):
        c = maps.cook(plain_map([marker(0, maps.OFFSET, 1010, 10, 1)]))
        self.assertEqual([(g.slot, g.d) for g in c.groups], [(0, (0, 0))])

    def test_not_markers(self):
        for s in (marker(1, maps.OFFSET, 1, 1, 1, statnum=1), marker(1, 204, 1, 1, 1), marker(32, maps.OFFSET, 1, 1, 1),
                  dict(marker(1, maps.OFFSET, 1, 1, 1), picnum=2308)):
            self.assertEqual(maps.cook(plain_map([marker(0, maps.BASE, 0, 0, 0), s])).groups, [])


class SpriteRulesTest(unittest.TestCase):
    def test_alignment_48(self):
        c = maps.cook(plain_map([dict(cstat=305), dict(cstat=16), dict(cstat=32 | 1)]))
        self.assertEqual([s.cstat for s in c.sprites], [257, 16, 33])
        self.assertEqual(c.slab_cleared, [0])

    def test_sky(self):
        sky = dict(picnum=maps.MARKER, hitag=maps.SKY)
        for sprites, want in (([], (0, 8192)), ([dict(sky, lotag=2, ang=1536)], (2, 8192)),
                              ([dict(sky, lotag=1, ang=3000)], (1, 3000)),
                              ([dict(sky, lotag=1, ang=384), dict(sky, lotag=1, ang=1536)], (1, 8192))):
            c = maps.cook(plain_map(sprites))
            self.assertEqual((c.pskybits, c.horizon), want)
        with self.assertRaisesRegex(SourceError, "disagree"):
            maps.cook(plain_map([dict(sky, lotag=1), dict(sky, lotag=2)]))

    def test_visibility_and_header(self):
        for extra, visibility in ((-1, 512), (300, 300), (0, 0)):
            m = cart.map_view(plain_map(extra=extra))
            self.assertEqual((m.header.visibility, m.header.parallaxtype, m.header.pskybits, m.sky),
                             (visibility, 1, 0, [0] * 16))
            self.assertEqual(m.map.sectors[0].extra, extra)      # the tables stay as stored


class MirrorTest(unittest.TestCase):
    def test_kinds_and_links(self):
        # wall 5 (sector 1, behind 2) and wall 11 (sector 2, behind 1): mirrors 0 and 1
        mirror = dict(overpicnum=maps.MIRROR, cstat=maps.WALL_TWO_SIDED_MIRROR)
        cam = dict(hitag=maps.CAMERA, lotag=7, x=-3, y=100, sectnum=0)
        c = maps.cook(plain_map([cam], wall_fields={5: mirror, 11: dict(mirror, lotag=maps.MAGIC, hitag=7)}))
        self.assertEqual([(m.k, m.wall, m.sector, m.behind, m.kind) for m in c.mirrors],
                         [(0, 5, 1, 2, "plain"), (1, 11, 2, 1, "window")])
        # wall 11 runs (1064, 64) -> (1064, 0): midpoint (1064, 32)
        self.assertEqual(c.links, [(1, 2, 5, 0, 0, 0, 0), (2, 3, 11, -3 - 1064, 100 - 32, 0, 0)])
        tv = maps.cook(plain_map([dict(cam, extra=maps.TV_BIT)], wall_fields={11: dict(mirror, lotag=maps.MAGIC, hitag=7)}))
        self.assertEqual([(m.kind, m.link) for m in tv.mirrors], [("tv", None)])
        behind_sky = maps.cook(plain_map(floorstat=(0, 0, 1), wall_fields={5: mirror}))
        self.assertEqual(behind_sky.mirrors, [])
        self.assertEqual(maps.run_time_tiles(c.sectors, c.walls, c.sprites, c.mirrors), [6000, 6001])

    def test_midpoint_truncates_toward_zero(self):
        walls = [build_map.WALL.make(x=x, y=y, point2=(i + 1) % 4, nextwall=-1, nextsector=1 if i == 0 else -1,
                                     overpicnum=maps.MIRROR, cstat=maps.WALL_TWO_SIDED_MIRROR, lotag=maps.MAGIC,
                                     hitag=1 if i == 0 else 0)
                 for i, (x, y) in enumerate(((-3, -3), (0, 0), (0, 64), (-64, 64)))]
        sectors = [build_map.SECTOR.make(wallnum=4), build_map.SECTOR.make(wallptr=4)]
        found = maps.mirrors(sectors, walls, [build_map.SPRITE.make(hitag=maps.CAMERA, lotag=1)])
        self.assertEqual(found[0].link[3:5], (1, 1))      # midpoint (-1, -1), not (-2, -2)

    def test_openings_need_their_run_time_tiles(self):
        c = maps.cook(plain_map(wall_fields={0: dict(picnum=342)}))
        self.assertEqual(maps.run_time_tiles(c.sectors, c.walls, c.sprites, c.mirrors), [2356, 2357])


class CoreTest(unittest.TestCase):
    def test_horizon_header_and_window_link(self):
        m = cart.map_view(plain_map())
        u = n64_map.Usage().scan(m, {})
        links = [(1, 3, 5, -7, 9, 0, 2)]
        v4, _ = n64_map.core(m, u, [link[:6] for link in links])
        v5, _ = n64_map.core(m, u, links, horizon=8192)
        self.assertEqual(struct.unpack_from(">I", v4, 4)[0], 4)
        self.assertEqual(struct.unpack_from(">II", v5, 4), (5, len(v5)))
        self.assertEqual(struct.unpack_from(">I12s", v5, 144), (8192, bytes(12)))
        self.assertEqual(struct.unpack_from(">I", v5, 68)[0], 160)      # the sectors follow the longer header
        self.assertEqual(len(v5), len(v4) + 16)
        self.assertEqual(v4[12:68], v5[12:68])                           # counts, sky fields, start: as version 4
        at = struct.unpack_from(">I", v5, 132)[0]
        self.assertEqual(struct.unpack_from(">hhHHiii", v5, at), (1, 5, 3, 2, -7, 9, 0))

    def test_records_section(self):
        r = cart.records(b"map file")
        self.assertEqual(n64_map.RECORDS_HEADER.unpack(r)[:9], (b"B64X", 4, 48, 0, 0, 0, 0, 0x0700, 0))


class TileTest(unittest.TestCase):
    def test_empty_tiles(self):
        pixels = np.zeros((128, 128), np.uint8)
        tiles = {340: src_art.Tile(340, 128, 128, src_art.picanm(5), pixels),
                 3830: src_art.Tile(3830, 128, 128, src_art.picanm(0), pixels)}
        out = cart.empty_tiles(tiles)
        self.assertEqual(sorted(out), [340, 2356, 2357, 3830] + list(range(6000, 6008)))
        self.assertEqual((out[340].width, out[340].height, out[340].anim.num), (0, 0, 5))
        self.assertEqual(out[3830].width, 128)
        usage = n64_map.Usage()
        jobs, stars = cart.tile_jobs(out, usage, types.SimpleNamespace(lookups={0: None}, base=None))
        self.assertEqual([j[0] for j in jobs], [3830])

        class Store:
            def add(self, pixels, pals, surface=False):
                return (0, types.SimpleNamespace(fmt=n64_tiles.FMT_CI8, flags=0, pieces=[b""], width=128, height=128,
                                                 average=0))
        with unittest.mock.patch.object(n64_tiles, "_entry", lambda item, flags=0: (0, 0, 0, 0)):
            sections, _, report = cart.tileset_sections(Store(), out, jobs, stars)
        tdir = sections[16]
        self.assertEqual(struct.unpack_from(">I", tdir, 8)[0], 6008)
        for num in (340, 2356, 2357, 6000, 6007):
            self.assertEqual(struct.unpack_from(">I", tdir, 16 + 8 * num)[0] >> 28, n64_tiles.FMT_EMPTY, num)
        self.assertNotEqual(struct.unpack_from(">I", tdir, 16 + 8 * 3830)[0] >> 28, n64_tiles.FMT_EMPTY)
        self.assertEqual(report["empty"], 11)


class ModelRowsTest(unittest.TestCase):
    def test_pivot_rows(self):
        voxels = np.full((2, 2, 30), src_kvx.EMPTY, np.int16)
        voxels[:, :, :] = 3
        model = src_kvx.parse(src_kvx.build(voxels))
        mip = model.mips[0]
        mip = types.SimpleNamespace(**{**mip.__dict__, "pivot": (256, 256, int(14.5 * 256))})
        model = types.SimpleNamespace(mips=(mip,))

        class Store:
            def add(self, pixels, pals):
                return None
        for pivot_rows, want in ((False, (30, 240, 240 + 232)), (True, (30, 232, 464))):
            data, _ = n64_models.section({0: model}, np.array([0]), Store(), pivot_rows=pivot_rows)
            _, _, records = n64_models.parse(data)
            self.assertEqual((records[0]["rows"], records[0]["middle16"], records[0]["middle_foot16"]), want)


class SourceTest(unittest.TestCase):
    def test_taunts(self):
        bodies = [b""] + [bytes([n]) * (n + 3) for n in range(1, 11)] + [b""]
        table = 12 + sum(len(b) for b in bodies)
        data, at, entries = bytearray(b"IWAD" + struct.pack("<II", 12, table)), 12, b""
        for n, body in enumerate(bodies):
            entries += struct.pack("<II8s", at, len(body), f"E{n}".encode())
            data += body
            at += len(body)
        out = source.taunts(bytes(data) + entries)
        self.assertEqual(sorted(out), [f"RTS{n:02d}" for n in range(1, 11)])
        self.assertEqual(out["RTS07"], bytes([7]) * 10)
        with self.assertRaisesRegex(SourceError, "lump"):
            source.taunts(b"PWAD" + bytes(8))

    def test_lock_pairs(self):
        self.assertEqual(source.lock_pairs(b"# lock\r\n900 6145\n\n12 34 # x\n"), [(12, 34), (900, 6145)])
        with self.assertRaisesRegex(SourceError, "bad line"):
            source.lock_pairs(b"12\n")


class ColoursTest(unittest.TestCase):
    def test_rows_clamp_at_the_last(self):
        shades = np.arange(32 * 256, dtype=np.uint32).reshape(32, 256).astype(np.uint8)
        swap = np.full((32, 256), 7, np.uint8)
        c = source.Colours(np.zeros((256, 3), np.uint8), shades, np.zeros((256, 256), np.uint8), {3: swap})
        self.assertEqual(sorted(c.lookups), [0, 3])
        self.assertEqual(c.lookups[0].shape, (64, 256))
        self.assertTrue(np.array_equal(c.lookups[0][31], shades[31]) and np.array_equal(c.lookups[0][63], shades[31]))
        self.assertTrue(np.array_equal(c.lookups[0][5], shades[5]))

    def test_palookup_layout(self):
        rows = [np.full((32, 256), p, np.uint8) for p in (1, 32)]
        data = b"SWPL" + struct.pack("<HH", 32, 2) + b"".join(struct.pack("<H", p) + r.tobytes()
                                                               for p, r in zip((1, 32), rows))
        tables = source.palookup(data)
        self.assertEqual(sorted(tables), [1, 32])
        self.assertEqual(int(tables[32][31, 255]), 32)
        with self.assertRaisesRegex(SourceError, "size"):
            source.palookup(data + b"\0")


class NamedSamplesTest(unittest.TestCase):
    def test_directory(self):
        a = (np.arange(40, dtype=np.int16) * 300, 11111)
        b = (np.arange(33, dtype=np.int16) * 200, 22222)
        with tempfile.TemporaryDirectory() as cache:
            parts, report = n64_snd.named({"C.VOC": a, "B.VOC": b, "A.VOC": a}, 4, cache, 2)
        head, names, samples = n64_snd.read_sndn(parts[n64_snd.ID_SFXT])
        self.assertEqual((head["samples"], head["names"]), (2, 3))
        self.assertEqual(names, [("A.VOC", 0), ("B.VOC", 1), ("C.VOC", 0)])
        self.assertEqual(len(parts[n64_snd.ID_SFXT]), 32 + 3 * 16 + 2 * 16)
        # 11,111 Hz kept; 22,222 Hz halved: ceil(33 / 2) stored samples
        self.assertEqual([(s[1], s[2], s[3], s[4]) for s in samples], [(40, 11111, 0, 40), (17, 22222, 1, 33)])
        self.assertEqual(samples[1][0], 32)          # sample 0: 3 frames of 9 bytes, padded to 32
        self.assertEqual(len(parts[n64_snd.ID_SFXB]), 64)  # sample 1: 2 frames, padded to 32
        self.assertEqual(report["half_rate_samples"], 1)
        with self.assertRaisesRegex(SourceError, "upper-case"):
            n64_snd.named({"a.voc": a}, 4)


@unittest.skipUnless(source.DATA.is_dir() and (source.WORK / "fixtures/sw/snap").is_dir(),
                     "Shadow Warrior data or fixtures not present")
class PlayerDataTest(unittest.TestCase):
    """The counts sw-cook.md prints [data], and the oracle's tick-0 snapshots."""

    @classmethod
    def setUpClass(cls):
        cls.data = source.Data()
        dragon = sorted(p.name.upper() for p in (cls.data.root / "dragon").iterdir() if p.name.upper().endswith(".MAP"))
        cls.cooked = {}
        for game, names in (("sw", cls.data.map_names("sw")), ("td", dragon), ("wt", cls.data.map_names("wt"))):
            for name in names:
                cls.cooked[game, name] = maps.cook(cls.data.map(game, name))

    def test_groups(self):
        marked = {}
        for (game, _), c in self.cooked.items():
            if c.groups:
                marked[game] = marked.get(game, 0) + 1
        self.assertEqual(marked, {"sw": 14, "td": 7, "wt": 16})
        groups = [g for c in self.cooked.values() for g in c.groups]
        self.assertEqual((len(groups), sum(g.start for g in groups)), (58, 9))
        g = self.cooked["sw", "$BULLET.MAP"].groups
        self.assertEqual([(x.base_slot, x.slot, x.marker, x.d, len(x.sectors), x.sectors[0], x.walls, x.sprites, x.start)
                          for x in g], [(0, 1, 32, (-18944, 38912), 4, 149, 52, 39, False)])
        self.assertEqual(len({frozenset(x.sectors) for x in self.cooked["sw", "$HIDTEMP.MAP"].groups}), 1)
        for (game, name), c in self.cooked.items():      # a second application moves only $HIDTEMP's group
            again = maps.shift(c.sectors, c.walls, c.sprites, c.start)[3]
            self.assertEqual(any(x.d != (0, 0) for x in again), name == "$HIDTEMP.MAP" and game == "sw", (game, name))

    def snapshot(self, path):
        raw = (source.WORK / "fixtures/sw/snap" / path).read_bytes()
        head = struct.unpack_from("<4s17i", raw, 0)
        ns, nw, pool, live = head[3], head[4], head[8], head[9]
        at = 80 + 40 * ns
        walls = [build_map.WALL.unpack(raw, at + 32 * i) for i in range(nw)]
        sprites = [build_map.SPRITE.unpack(raw, at + 32 * nw + 44 * i) for i in range(pool)]
        return walls, sprites, live

    def test_tick0_snapshots(self):
        for game, name, path, walls_moved, offset in (("sw", "$BULLET.MAP", "swbullet/walk-t0.snap", 52, 32),
                                                      ("wt", "$WHIRL.MAP", "wtwhirl/walk-t0.snap", 58, 441)):
            c = self.cooked[game, name]
            walls, sprites, live = self.snapshot(path)
            group = {s for g in c.groups for s in g.sectors}
            moved = [w for s in group for w in range(c.sectors[s].wallptr, c.sectors[s].wallptr + c.sectors[s].wallnum)]
            self.assertEqual(sum((walls[w].x, walls[w].y) == (c.walls[w].x, c.walls[w].y) for w in moved),
                             walls_moved)
            same = [i for i, s in enumerate(c.sprites) if s.sectnum in group and sprites[i].statnum < live
                    and sprites[i].picnum == s.picnum]
            self.assertEqual([i for i in same if (sprites[i].x, sprites[i].y) != (c.sprites[i].x, c.sprites[i].y)],
                             [offset])
        tank = self.cooked["sw", "TANK.MAP"]
        _, sprites, live = self.snapshot("dmtank/duel-t0.snap")
        self.assertEqual([tank.sprites[i].cstat for i in (73, 75)], [257, 257])
        self.assertFalse(any(s.statnum < live and s.cstat & 0x30 == 0x30 for s in sprites))

    def test_sprites_mirrors_sky(self):
        self.assertEqual(sum(len(c.slab_cleared) for c in self.cooked.values()), 10)
        kinds = {}
        for (game, _), c in self.cooked.items():
            for m in c.mirrors:
                kinds[game, m.kind] = kinds.get((game, m.kind), 0) + 1
        self.assertEqual(kinds, {("sw", "plain"): 6, ("sw", "window"): 5, ("sw", "tv"): 5, ("td", "plain"): 2,
                                 ("wt", "plain"): 9, ("wt", "window"): 11, ("wt", "tv"): 5})
        window = self.cooked["sw", "$SHRINE.MAP"].mirrors[2]
        self.assertEqual((window.wall, window.camera, window.link), (1628, 1342, (224, 3, 1628, 11008, 35136, 0, 477)))
        skies = {}
        for c in self.cooked.values():
            if c.sky_markers:
                skies[c.pskybits] = skies.get(c.pskybits, 0) + 1
            self.assertEqual(c.horizon, 8192)
        self.assertEqual(skies, {1: 39, 2: 6, 0: 3})

    def test_voxels_and_lock(self):
        models, tile_map, files = self.data.voxels("sw")
        self.assertEqual((len(models), len(files), int((tile_map >= 0).sum())), (59, 59, 68))
        self.assertEqual(files.count("KEYCARD.KVX"), 1)
        off = [files[k] for k, m in models.items() if m.mips[0].pivot[2] * 2 != m.mips[0].size[2] * 256]
        self.assertEqual(off, ["MEDKIT.KVX", "SHOTGUN.KVX", "SHTGAMMO.KVX", "NITEVIS.KVX", "RAILGUN.KVX", "UZISIDE.KVX",
                               "SHADOW.KVX", "MINE.KVX", "MINE2.KVX", "MINE3.KVX", "SWITCH3A.KVX", "SWITCH3B.KVX"])
        lock = self.data.lock("sw")
        self.assertEqual((len(lock), sum(r == 6145 for _, r in lock)), (296, 257))


if __name__ == "__main__":
    unittest.main()
