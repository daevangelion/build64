# SPDX-License-Identifier: MIT
"""The Duke Nukem 3D front end of the cook (docs/specs/duke-cook.md,
duke-data.md, duke-static.md, duke-ui.md) against synthetic inputs made
here, and the counts the specs give against the player's data when it is
present ($B64_WORK/data/duke)."""
import hashlib
import io
import os
import pathlib
import struct
import tempfile
import types
import unittest
from unittest.mock import patch

import numpy as np

from tools.cook import build_map, n64_map, n64_pack, n64_tiles, n64_ui, src_anm
from tools.cook.duke import cart, check, maps, shareware, source, static, ui
from tools.cook.strict import SourceError

SQUARE = ((0, 0), (64, 0), (64, 64), (0, 64))


def square(first, x0=0, y0=0, links=None, **fields):
    """Four walls of a square at (x0, y0); links {side: (nextwall, nextsector)}."""
    links = links or {}
    out = []
    for i, (x, y) in enumerate(SQUARE):
        nw, ns = links.get(i, (-1, -1))
        out.append(build_map.WALL.make(x=x + x0, y=y + y0, point2=first + (i + 1) % 4, nextwall=nw, nextsector=ns,
                                       **fields.get(i, {})))
    return out


def three(sector_fields=(), wall_fields=None):
    """Sectors 0 at (0, 0); 1 at (1000, 0) and 2 at (1064, 0) sharing a wall
    (1's wall 5, 2's wall 11)."""
    walls = square(0) + square(4, 1000, 0, {1: (11, 2)}) + square(8, 1064, 0, {3: (5, 1)})
    for w, f in (wall_fields or {}).items():
        walls[w] = walls[w]._replace(**f)
    fields = list(sector_fields) + [{}] * (3 - len(sector_fields))
    sectors = [build_map.SECTOR.make(wallptr=4 * i, wallnum=4, **fields[i]) for i in range(3)]
    return sectors, walls


def plain(sectors, walls, sprites=(), start=(10, 10, 0, 0, 0)):
    x, y, z, ang, sect = start
    data = build_map.write_plain((7, x, y, z, ang, sect), sectors, walls, [build_map.SPRITE.make(**s) for s in sprites])
    return build_map.read_plain(data, strict=False)


class ColoursTest(unittest.TestCase):
    def lookup(self, remaps):
        out = bytearray([len(remaps)])
        for pal, remap in remaps:
            out += bytes([pal & 255]) + bytes(remap)
        bases = [bytes([k] * 768) for k in range(1, 6)]
        return bytes(out) + b"".join(bases)

    def test_lookup_dat_and_tables(self):
        swap = [(j + 1) % 256 for j in range(256)]
        remaps, bases = source.lookup_dat(self.lookup([(2, swap), (1, range(256))]))
        self.assertEqual(sorted(remaps), [1, 2])
        self.assertEqual(bases[4], bytes([5] * 768))
        shades = np.arange(32 * 256, dtype=np.int64).reshape(32, 256).astype(np.uint8)
        pal = np.zeros((256, 3), np.uint8)
        c = source.Colours(pal, shades, None, remaps, (bytes(768), *bases))
        self.assertTrue(np.array_equal(c.tables[1], shades))
        self.assertEqual(int(c.tables[2][7][10]), int(shades[7][11]))      # row s, entry j = T0[s][M[j]]
        self.assertEqual(len(c.lookups[2]), 64)
        self.assertTrue(np.array_equal(c.lookups[2][63], c.tables[2][31]))   # shade level l shows row min(l, 31)
        self.assertEqual(tuple(c.shown(1)[255]), (0, 0, 0))                  # 255 black in 0, 1, 2
        self.assertEqual(tuple(c.shown(3)[255]), (12, 12, 12))               # not in 3, 4, 5 (3 widened)
        self.assertEqual(tuple(c.base_of(5)[0]), tuple(c.shown(2)[0]))       # view id 5 draws slime (DD 2)
        self.assertEqual(sorted(c.palette_ids), [0, 1, 5])
        with self.assertRaisesRegex(SourceError, "view base palette id"):
            c.base_of(2)

    def test_lookup_dat_refuses(self):
        with self.assertRaisesRegex(SourceError, "bytes for"):
            source.lookup_dat(self.lookup([(1, range(256))])[:-1])
        with self.assertRaisesRegex(SourceError, "pal"):
            source.lookup_dat(self.lookup([(1, range(256)), (1, range(256))]))
        with self.assertRaisesRegex(SourceError, "pal"):
            source.lookup_dat(self.lookup([(-3, range(256))]))


SHAREWARE_DATA = pathlib.Path(os.environ.get("B64_DUKE_SHAREWARE_DATA", source.WORK / "data/duke-shareware"))


class SharewareTest(unittest.TestCase):
    def test_archive_rejects_non_pinned_bytes(self):
        with self.assertRaisesRegex(ValueError, "3dduke13.zip"):
            shareware.unpack(b"not the pinned archive")

    def test_fetch_requests_archive_as_build64_and_does_not_cache_wrong_bytes(self):
        with tempfile.TemporaryDirectory() as tmp, patch.object(
                shareware.urllib.request, "urlopen", return_value=io.BytesIO(b"not the archive")) as open_url:
            cache = pathlib.Path(tmp) / shareware.ARCHIVE
            with self.assertRaisesRegex(ValueError, "3dduke13.zip"):
                shareware.main(["--fetch", str(cache)])
            self.assertFalse(cache.exists())
            open_url.assert_called_once()
            self.assertIsInstance(open_url.call_args.args[0], shareware.urllib.request.Request)
            self.assertEqual(open_url.call_args.args[0].get_header("User-agent"), "build64-shareware/1")

    @unittest.skipUnless((SHAREWARE_DATA / source.GRP).is_file(),
                         "no Duke shareware extract")
    def test_authentic_shareware_data(self):
        data = source.Data(SHAREWARE_DATA)
        self.assertTrue(data.shareware)
        self.assertEqual(data.map_names(), [f"E1L{i}.MAP" for i in range(1, 7)])
        self.assertEqual(len(data.names(".MID")), 7)
        self.assertEqual(data.animations(), [])
        tiles = data.tiles()
        tiles.update(ui.glyph_tiles(tiles, data.colours(), shareware=True))
        vocs, _ = cart.voc_files(data, None)
        body, _ = ui.section(tiles, vocs, has_logo=False)
        check.ui({n64_ui.SECTION_ID: body}, has_logo=False)
        with self.assertRaisesRegex(SourceError, "logo row/time"):
            check.ui({n64_ui.SECTION_ID: body})

    def test_completeness_uses_edition_requirements(self):
        sections = {n64_pack.ID_MAPS: n64_pack.map_directory([("e1l1", 256, 0)]),
                    5: b"", 26: b"", 27: b"", 38: b"", 42: b"", 43: b"", 0x4000: b""}
        check.completeness(sections, (b"", set()), shareware=True)
        with self.assertRaisesRegex(SourceError, "cutscenes 39"):
            check.completeness(sections, (b"", set()))
        del sections[42]
        with self.assertRaisesRegex(SourceError, "EDITION 42"):
            check.completeness(sections, (b"", set()), shareware=True)


class MapsTest(unittest.TestCase):
    def test_sky_rules_in_sector_order(self):
        def sky(*tiles, floors=()):
            secs = [build_map.SECTOR.make(ceilingstat=1, ceilingpicnum=t) for t in tiles]
            secs += [build_map.SECTOR.make(floorstat=1, floorpicnum=t) for t in floors]
            return maps.sky(secs)
        self.assertEqual(sky(89), ([1, 2, 1, 3, 4, 0, 2, 3], 17408, [89]))
        self.assertEqual(sky(89, 95), ([0] * 8, 32768, [89, 95]))           # the last decides the offsets
        self.assertEqual(sky(80)[:2], ([0, 2, 3, 0, 2, 0, 1, 0], 32768))
        self.assertEqual(sky(84)[:2], ([0, 0, 4, 0, 0, 1, 2, 3], 32768))
        self.assertEqual(sky(78, 95)[1], 65536)                            # 65,536 is never lowered
        self.assertEqual(sky(95, 78)[1], 65536)
        self.assertEqual(sky(floors=(89,)), ([0] * 8, 32768, []))           # no parallaxed ceiling: E3L6

    def test_inside_and_updatesector(self):
        sectors, walls = three()
        self.assertEqual(maps.inside(sectors, walls, 64, 64, 0), 1)        # max-x max-y corner inside
        self.assertEqual(maps.inside(sectors, walls, 0, 0, 0), 0)
        self.assertEqual(maps.inside(sectors, walls, 0, 32, 0), 0)         # min-x edge outside
        self.assertEqual(maps.inside(sectors, walls, 5, 5, 3), -1)
        self.assertEqual(maps.updatesector(sectors, walls, 10, 10, 0), 0)
        self.assertEqual(maps.updatesector(sectors, walls, 1070, 10, 1), 2)   # a neighbour
        self.assertEqual(maps.updatesector(sectors, walls, 10, 10, 2), 0)     # the downward scan
        self.assertEqual(maps.updatesector(sectors, walls, 1064, 32, -1), 1)  # on the shared wall: the lower x side
        self.assertEqual(maps.updatesector(sectors, walls, -5, -5, 0), -1)

    def test_mirrors(self):
        mirror = {"overpicnum": maps.MIRROR, "cstat": maps.WALL_MIRROR}
        sectors, walls = three(wall_fields={5: mirror})
        c = maps.cook(plain(sectors, walls))
        self.assertEqual((c.mirrors, c.links), ([5], [(1, 2, 5, 0, 0, 0, 0)]))
        sectors, walls = three(wall_fields={5: {"overpicnum": maps.MIRROR}})          # no cstat bit 5
        self.assertEqual(maps.cook(plain(sectors, walls)).mirrors, [])
        sectors, walls = three(sector_fields=({}, {}, {"ceilingpicnum": maps.MIRROR}), wall_fields={5: mirror})
        self.assertEqual(maps.cook(plain(sectors, walls)).mirrors, [])                 # its sector is one already
        sectors, walls = three(wall_fields={5: mirror, 6: mirror})                     # 6: one-sided
        self.assertEqual(maps.cook(plain(sectors, walls)).mirrors, [5])

    def test_start_sector_and_unchanged_tables(self):
        sectors, walls = three()
        sprites = [dict(picnum=1, x=1010, y=10, sectnum=1, cstat=48)]
        c = maps.cook(plain(sectors, walls, sprites, start=(1070, 10, 0, 0, 0)))
        self.assertEqual((c.start[4], c.file_sector), (2, 0))
        self.assertEqual(c.sprites[0].cstat, 48)            # no alignment-48 clearing, no group shift
        with self.assertRaisesRegex(SourceError, "no sector"):
            maps.cook(plain(sectors, walls, start=(-50, -50, 0, 0, 0)))


class RuleDTest(unittest.TestCase):
    def rows(self, sector_fields=(), wall_fields=None, sprites=()):
        sectors, walls = three(sector_fields, wall_fields)
        sprites = [build_map.SPRITE.make(**s) for s in sprites]
        return static.rule_d(sectors, walls, sprites)

    def test_unmarked(self):
        self.assertEqual(self.rows().rows(), [(True, True, True, "-")] * 3)

    def test_moving_points_drag_the_neighbour(self):
        r = self.rows(sprites=[dict(picnum=static.SE, lotag=6, sectnum=1)]).rows()
        self.assertEqual(r[1], (False, False, True, "OD"))
        self.assertEqual(r[2], (False, False, True, "D"))    # owns walls dragged with 1's points
        self.assertEqual(r[0], (True, True, True, "-"))
        r = self.rows(sprites=[dict(picnum=static.SE, lotag=6, sectnum=1)]).rows(drop="D")
        self.assertTrue(r[2][0])                              # negative control: without D, 2 is missed

    def test_heights_and_light_clauses(self):
        r = self.rows(sector_fields=({"lotag": -32768 + 20},),
                      sprites=[dict(picnum=static.SE, lotag=17, sectnum=1), dict(picnum=static.SE, lotag=4, sectnum=2)],
                      wall_fields={11: {"cstat": 2}}).rows()
        self.assertEqual(r[0], (False, False, False, "S"))    # bits 14, 15 cleared
        self.assertEqual(r[1], (False, False, False, "VE"))   # 2's light reaches across its cstat-bit-1 wall
        self.assertEqual(r[2], (False, True, True, "E"))

    def test_type_0_heights_only_in_lotag_30(self):
        r = self.rows(sector_fields=({}, {"lotag": 30}),
                      sprites=[dict(picnum=static.SE, lotag=0, sectnum=0), dict(picnum=static.SE, lotag=0, sectnum=1)])
        self.assertEqual([row[2] for row in r.rows()], [True, False, True])

    def test_bridge_points_nearest(self):
        r = self.rows(sprites=[dict(picnum=static.SE, lotag=20, x=1060, y=30, sectnum=1)])
        self.assertEqual(r.rows()[1][3], "BD")
        self.assertEqual(r.rows()[2][3], "D")                 # its walls 5 and 6 start at x 1064
        self.assertEqual(static.find_distance_2d(0, 0), 0)
        self.assertEqual(static.find_distance_2d(-100, 0), 100 - 3 - 0)

    def test_walls_and_sprites(self):
        r = self.rows(sector_fields=({"ceilingpicnum": 120}, {"ceilingstat": 1, "ceilingpicnum": 79}),
                      wall_fields={5: {"overpicnum": 503}, 0: {"picnum": 130, "lotag": 1}},
                      sprites=[dict(picnum=3, sectnum=2), dict(picnum=634, sectnum=2)]).rows()
        self.assertEqual([row[3] for row in r], ["WK", "WR", "TLW"])

    def test_force_shield(self):
        r = self.rows(wall_fields={5: {"overpicnum": static.SHIELD_OVER}},
                      sprites=[dict(picnum=static.SE, lotag=19, hitag=7, sectnum=1),
                               dict(picnum=static.SE, lotag=0, hitag=7, sectnum=0)])
        rows = r.rows()
        self.assertEqual(rows[1], (False, False, False, "VXW"))   # 230 is also a breakable over-picture (W)
        self.assertEqual(rows[2], (False, True, True, "X"))       # across the over-picture 230 wall, neither G nor H
        self.assertEqual(rows[0][3], "OXD")
        self.assertTrue(r.rows(drop="X")[2][0])

    def test_fan_shadow(self):
        r = self.rows(sector_fields=({}, {}, {"floorpicnum": static.FAN_SHADOW}),
                      sprites=[dict(picnum=static.FAN, sectnum=2), dict(picnum=static.FAN, sectnum=0)]).rows()
        self.assertEqual([row[3] for row in r], ["-", "-", "F"])

    def test_type_5_neighbour(self):
        se = [dict(picnum=static.SE, lotag=5, sectnum=1)]
        self.assertEqual(self.rows(sprites=se).rows()[2], (False, False, False, "OD"))
        r = self.rows(sector_fields=({}, {}, {"lotag": 3}), sprites=se).rows()
        self.assertEqual(r[2], (False, False, True, "D"))         # lotag 3: not the neighbour

    def test_light_types_8_9_far_hitag(self):
        se = [dict(picnum=static.SE, lotag=8, sectnum=2)]
        self.assertEqual(self.rows(sprites=se).rows()[1][3], "E")
        self.assertEqual(self.rows(wall_fields={5: {"hitag": 1}}, sprites=se).rows()[1][3], "-")

    def test_cycler_and_panning(self):
        cyc = [dict(picnum=static.CYCLER, sectnum=1), dict(picnum=static.SE, lotag=24, sectnum=0)]
        r = self.rows(wall_fields={5: {"cstat": 2}}, sprites=cyc).rows()
        self.assertEqual([row[3] for row in r], ["P", "C", "C"])
        self.assertEqual(r[0], (False, True, True, "P"))
        r = self.rows(wall_fields={5: {"cstat": 2, "hitag": 1}}, sprites=cyc).rows()
        self.assertEqual(r[2][3], "-")


class FramesTest(unittest.TestCase):
    def test_shown_frames(self):
        palette = np.zeros((256, 3), np.uint8)
        first = src_anm.encode_dump(np.full(4, 7, np.uint8))
        second = src_anm.encode_dump(np.array([1, 2, 3, 4], np.uint8))
        back = src_anm.encode_dump(np.full(4, 9, np.uint8))
        anim = src_anm.parse(src_anm.build(2, 2, palette, [first, second, back], last_delta=True))
        self.assertEqual(len(anim.frames), 2)
        shown = source.shown_frames(anim, "t")                     # R - 1: ANM frames 1 and 2
        self.assertEqual([f.ravel().tolist() for f in shown.frames], [[1, 2, 3, 4], [9, 9, 9, 9]])
        plain_anim = src_anm.parse(src_anm.build(2, 2, palette, [first, second]))
        self.assertEqual([f.ravel().tolist() for f in source.shown_frames(plain_anim, "t").frames], [[1, 2, 3, 4]])
        with self.assertRaisesRegex(SourceError, "at least 2"):
            source.shown_frames(src_anm.parse(src_anm.build(2, 2, palette, [first])), "t")

    def test_periods(self):
        self.assertEqual([source.period(n) for n in source.ANIMATIONS], [9, 18, 10, 10, 10, 14, 18, 10, 10, 14, 10])


class FakeData:
    shareware = False

    def __init__(self, files):
        self.files_ = files

    def names(self, suffix):
        return [n for n in self.files_ if n.endswith(suffix)]

    def file(self, name):
        return self.files_[name]


def con_image(con, version=cart.CON_VERSION, extra=b"BODY"):
    digests = [hashlib.sha256(con[n]).digest() for n in source.CON_FILES]
    size = cart.CON_HEADER.size + len(extra)
    return cart.CON_HEADER.pack(b"DCON", version, *digests, size) + extra


class ConAndVocTest(unittest.TestCase):
    def con_dir(self, image, names="A.VOC\nE1L1.MAP\n", sounds="0 A.VOC 0 0 4 0\n7 A.VOC -100 200 255 4\n"):
        d = pathlib.Path(tempfile.mkdtemp())
        (d / cart.CON_IMAGE).write_bytes(image)
        (d / cart.CON_NAMES).write_text(names)
        (d / cart.CON_SOUNDS).write_text(sounds)
        return d

    def test_con_image(self):
        con = {n: n.encode() * 3 for n in source.CON_FILES}
        data = FakeData(con)
        image, names, sounds, report = cart.con_input(self.con_dir(con_image(con)), data)
        self.assertEqual((names, report["bytes"]), ({"A.VOC", "E1L1.MAP"}, len(image)))
        self.assertEqual(sounds, {0: ("A.VOC", 0, 0, 4, 0), 7: ("A.VOC", -100, 200, 255, 4)})
        for bad in ("7 A.VOC 0 0 4 0\n0 A.VOC 0 0 4 0\n", "0 B.VOC 0 0 4 0\n", "450 A.VOC 0 0 4 0\n",
                    "0 A.VOC 0 0 256 0\n", "0 A.VOC 0 0\n"):
            with self.assertRaisesRegex(SourceError, "con-sounds"):
                cart.con_input(self.con_dir(con_image(con), sounds=bad), data)
        other = dict(con, **{"USER.CON": b"changed"})
        with self.assertRaisesRegex(SourceError, "USER.CON"):
            cart.con_input(self.con_dir(con_image(other)), data)
        with self.assertRaisesRegex(SourceError, "version"):
            cart.con_input(self.con_dir(con_image(con, 1)), data)
        with self.assertRaisesRegex(SourceError, "header says"):
            cart.con_input(self.con_dir(con_image(con) + b"x"), data)
        with self.assertRaisesRegex(SourceError, "8.3"):
            cart.con_input(self.con_dir(con_image(con), "a.voc\n"), data)

    def test_voc_choice(self):
        snakrm = b"Creative Voice File\x1a" + bytes(6) + bytes([9, 16, 0, 0]) + struct.pack("<I", 8000) + bytes(9)
        files = {n: b"" for n in ("KEEP.VOC", *source.UNNAMED_VOCS)}
        files["SNAKRM.VOC"] = snakrm
        data = FakeData(files)
        vocs, report = cart.voc_files(data, None)
        self.assertEqual(sorted(vocs), ["KEEP.VOC"])
        self.assertEqual((report["dropped"], report["empty"]), (sorted(source.UNNAMED_VOCS), ["SNAKRM.VOC"]))
        vocs, report = cart.voc_files(data, {"KEEP.VOC", "SNAKRM.VOC", "GONE.VOC", "E1L1.MAP"})
        self.assertEqual((sorted(vocs), report["absent"]), (["KEEP.VOC"], ["GONE.VOC"]))
        with self.assertRaisesRegex(SourceError, "expected 6"):
            cart.voc_files(data, {"KEEP.VOC", "SNAKRM.VOC", "BLANK.VOC"})

    def test_budget_classes(self):
        rows, total = cart.budget({"TEXL": {"cart": 32}, "UI": {"cart": 16}}, 64)
        self.assertEqual(total, cart.RESIDENT + 64 + 48)
        with self.assertRaisesRegex(SourceError, "budget class"):
            cart.budget({"id 99": {"cart": 16}}, 64)
        self.assertEqual(cart.section_kind(43), "game resources")
        self.assertEqual((cart.section_kind(26), cart.section_kind(27)), ("music", "music"))

    def test_completeness(self):
        s = {n64_pack.ID_MAPS: n64_pack.map_directory([("e1l1", 256, 0)]), 0x4000: b"", 43: b"", 26: b"",
             27: b"", 38: b"", 39: b"", 5: b""}
        check.completeness(s, (b"", set()))
        for ident in (43, 26, 27, 38, 0x4000):
            with self.assertRaisesRegex(SourceError, "not a complete cart"):
                check.completeness({k: v for k, v in s.items() if k != ident}, (b"", set()))
        with self.assertRaisesRegex(SourceError, "not a complete cart"):
            check.completeness(s, None)


class UiTest(unittest.TestCase):
    def test_sound_records(self):
        table = {n: (f, 0, 0, 7, 0) for n, f in ui.SOUNDS.values()}
        table[0] = ("KICKHIT.VOC", -50, 50, 4, 0)
        out = ui.sound_records(table)
        self.assertEqual((out["MOVE"], out[14]), (("KICKHIT.VOC", -50, 50, 149, 4), ("RIPEM08.VOC", 0, 0, 149, 7)))
        self.assertEqual(ui.sound_records(None)["BACK"], ("ITEM15.VOC", 0, 0, 149, 255))
        with self.assertRaisesRegex(SourceError, "the scripts name"):
            ui.sound_records({**table, 2: ("OTHER.VOC", 0, 0, 0, 0)})
        with self.assertRaisesRegex(SourceError, "backwards"):
            ui.sound_records({**table, 2: ("BULITHIT.VOC", 100, 0, 0, 0)})
        with self.assertRaisesRegex(SourceError, "not in the scripts"):
            ui.sound_records({k: v for k, v in table.items() if k != 243})

    def test_width_and_nearest(self):
        glyph = np.arange(18, dtype=np.uint8).reshape(2, 9)
        self.assertEqual(ui._width(glyph, 8).shape, (2, 8))
        padded = ui._width(glyph[:, :6], 8)
        self.assertEqual((padded.shape, int(padded[0, 7])), ((2, 8), ui.TRANSPARENT))
        pal = bytes(range(256)) * 3
        remap = ui.nearest(pal, pal)
        self.assertEqual(int(remap[10]), 10)
        self.assertEqual(int(remap[255]), 255)

    def test_numbering(self):
        self.assertEqual([f for f, _ in ui.FONTS], [5125, 5221, 5317])
        self.assertEqual((ui.TITLE_TILE, ui.CURSOR_TILE, ui.IDLE_TILE), (5413, 5414, 5421))
        self.assertEqual(ui.LOGO_TIME, 577)
        self.assertEqual(dict((n[3], (n[4], n[5])) for n in ui.names())["e1l1"], (53, 105))


@unittest.skipUnless(source.DATA.is_dir(), "no Duke Nukem 3D data")
class DataTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.data = source.Data()
        cls.data.check()
        cls.cooked = {n: maps.cook(cls.data.map(n)) for n in cls.data.map_names()}

    def test_pinned(self):
        with self.assertRaisesRegex(SourceError, "sha256"):
            d = source.Data(tempfile.mkdtemp())
            for name in source.PINNED:
                (d.root / name).write_bytes(b"x")
            d.check()

    def test_colours(self):
        c = self.data.colours()
        self.assertEqual(sorted(c.lookups), list(range(26)))
        for pal in (3, 9):
            self.assertTrue(np.array_equal(c.tables[pal], c.tables[0]))
        self.assertEqual(int(c.remaps[4][255]), 0)
        self.assertEqual(len(c.stored), 6)
        self.assertTrue(all(c.stored[k] != c.stored[0] for k in range(1, 6)))
        tpal = n64_tiles.palettes(c, np.ones(256), 26, bases=tuple(source.VIEW_PALETTES))
        self.assertEqual(len(tpal), 16 + 80 + 260 * 26 + 512 * 26 * 3)      # duke-cook.md 2: V = 3 (46,792)
        self.assertEqual(list(tpal[16:32]), [0, 1, 0, 0, 0, 2] + [0] * 10)

    def test_maps(self):
        self.assertEqual(len(self.cooked), 41)
        mirrors = {cart.map_name(n): len(c.mirrors) for n, c in self.cooked.items() if c.mirrors}
        self.assertEqual(mirrors, {"e1l1": 2, "e1l2": 2, "e2l6": 2, "e2l7": 2, "e3l11": 1, "e4l1": 1, "e4l2": 1,
                                   "e4l6": 1})
        sky = {cart.map_name(n): (c.horizon, c.sky) for n, c in self.cooked.items()}
        self.assertEqual(sky["e1l1"], (17408, [1, 2, 1, 3, 4, 0, 2, 3]))
        self.assertEqual(sky["e4l9"], (65536, [0] * 8))
        self.assertEqual(sky["e3l6"], (32768, [0] * 8))
        self.assertEqual(sky["e2l11"], (32768, [0] * 8))
        irregular = {cart.map_name(n): [w for kind, w in c.irregular if kind == "nextwall not reciprocal"]
                     for n, c in self.cooked.items()}
        self.assertEqual({k: v for k, v in irregular.items() if v},
                         {"e2l4": [1643, 1644, 1645, 1646], "e4l1": [207, 211], "e4l2": [579, 580, 581, 585, 586, 587]})

    def test_irregular_walls_survive_the_core(self):
        pm = self.data.map("E4L1.MAP")
        m = cart.map_view(pm)
        core, _ = n64_map.core(m, cart.map_usage(m, {}), m.cooked.links, 0, cart.SPRITE_POOL, horizon=m.cooked.horizon)
        walls = check.CORE_HEADER.unpack_from(core)[18]
        for w in (207, 211):
            self.assertEqual(core[walls + 32 * w:walls + 32 * (w + 1)], check.WALL.pack(*pm.map.walls[w]))

    def test_rule_d_survey(self):
        """duke-static.md 3: sector totals and the clause survey [data]."""
        counts, listed, geometry, heights, total = {}, 0, 0, 0, 0
        for c in self.cooked.values():
            r = static.rule_d(c.sectors, c.walls, c.sprites)
            rows = r.rows()
            total += len(rows)
            listed += sum(x[0] for x in rows)
            geometry += sum(x[1] for x in rows)
            heights += sum(x[2] for x in rows)
            for marks in r.clauses:
                for k in marks:
                    counts[k] = counts.get(k, 0) + 1
        self.assertEqual((total, listed, geometry, heights), (14680, 7941, 11426, 12278))
        self.assertEqual(counts, {"O": 475, "B": 36, "V": 1113, "S": 806, "T": 393, "D": 1021, "E": 1903, "C": 843,
                                  "L": 39, "P": 402, "W": 1254, "K": 160, "R": 35})

    def test_animations(self):
        frames = {n: len(a.frames) for n, a in self.data.animations()}
        # duke-audio.md 7.2: F = R - 1
        self.assertEqual(frames, {"LOGO.ANM": 64, "CINEOV2.ANM": 157, "CINEOV3.ANM": 180, "RADLOGO.ANM": 1,
                                  "DUKETEAM.ANM": 1, "VOL41A.ANM": 46, "VOL42A.ANM": 41, "VOL43A.ANM": 41,
                                  "VOL4E1.ANM": 46, "VOL4E2.ANM": 50, "VOL4E3.ANM": 80})

    def test_vocs(self):
        vocs, report = cart.voc_files(self.data, None)
        self.assertEqual((len(vocs), report["empty"], len(report["dropped"])), (324, ["SNAKRM.VOC"], 6))

    def test_ui_section(self):
        tiles = self.data.tiles()
        tiles.update(ui.glyph_tiles(tiles, self.data.colours()))
        vocs, _ = cart.voc_files(self.data, None)
        body, report = ui.section(tiles, vocs)
        self.assertLessEqual(len(body), n64_ui.LIMIT)
        self.assertEqual([f["height"] for f in report["fonts"]], [8, 15, 6])
        self.assertEqual(tiles[ui.FONTS[ui.SMALL][0] + ord("2") - 32].width, 8)    # D13: digits advance 8
        check.ui({n64_ui.SECTION_ID: body})
        with self.assertRaisesRegex(SourceError, "UI sounds"):
            ui.section(tiles, set(vocs) - {"ITEM15.VOC"})

    def test_check_maps_refuses(self):
        """check.maps against a pack's map sections, and a moved start."""
        name = "E1L8.MAP"
        m = cart.map_view(self.data.map(name))
        u = cart.map_usage(m, {})
        core, _ = n64_map.core(m, u, m.cooked.links, 0, cart.SPRITE_POOL, horizon=m.cooked.horizon)
        s = {n64_pack.ID_MAPS: n64_pack.map_directory([("e1l8", n64_pack.ID_MAP, 0)]), n64_pack.ID_MAP: core,
             n64_pack.ID_MAP + 1: cart.swcart.records(self.data.file(name))}
        check.maps(s, self.data, ["e1l8"])
        bad = bytearray(core)
        struct.pack_into(">i", bad, 4 * 16, m.cooked.start[4] + 1)      # the start sector field
        s[n64_pack.ID_MAP] = bytes(bad)
        with self.assertRaisesRegex(SourceError, "start"):
            check.maps(s, self.data, ["e1l8"])
        s[n64_pack.ID_MAP] = core
        with self.assertRaisesRegex(SourceError, "not the cart's maps"):
            check.maps(s, self.data)                                    # the default: all 41 maps
        with self.assertRaisesRegex(SourceError, "not the cart's maps"):
            check.maps(s, self.data, ["e1l1"])
        bad = bytearray(s[n64_pack.ID_MAP + 1])
        bad[40] ^= 1                                                    # the map file's CRC-32
        s[n64_pack.ID_MAP + 1] = bytes(bad)
        with self.assertRaisesRegex(SourceError, "records"):
            check.maps(s, self.data, ["e1l8"])


if __name__ == "__main__":
    unittest.main()
