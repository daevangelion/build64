# SPDX-License-Identifier: MIT
import pathlib
import unittest

from tools.cook.build_map import SECTOR, SPRITE, WALL, BuildMap, Record
from tools.cook.mapcensus import markdown_tables
from tools.cook.strict import SourceError
from tools.cook.tests import mapsynth

SPEC = pathlib.Path(__file__).resolve().parents[3] / 'docs' / 'formats' / 'src-map.md'


class RecordTest(unittest.TestCase):
    def test_layouts_are_the_specification_tables(self):
        tables = [rows for head, rows in markdown_tables(SPEC.read_text())
                  if len(head) == 4 and head[:3] == ('Offset', 'Type', 'Field') and head[3].startswith('Notes')]
        self.assertEqual(len(tables), 3)
        for record, rows in zip((SECTOR, WALL, SPRITE), tables):
            spec = tuple((int(r[0]), r[1], r[2].strip('`')) for r in rows)
            self.assertEqual(record.rows, spec, record.name)
        self.assertEqual((SECTOR.size, WALL.size, SPRITE.size), (40, 32, 44))

    def test_round_trip_keeps_signs_and_byte_order(self):
        wall = WALL.make(x=-113920, y=130560, point2=5, nextwall=-1, nextsector=-1, cstat=0xC3FF, shade=-128,
                         pal=14, xrepeat=255, extra=-1)
        raw = WALL.pack(wall)
        self.assertEqual(len(raw), 32)
        self.assertEqual(raw[:4], (-113920).to_bytes(4, 'little', signed=True))
        self.assertEqual(raw[14:16], b'\xff\xc3')
        self.assertEqual(WALL.unpack(raw), wall)
        sprite = SPRITE.make(z=-461824, ang=-8192, xoffset=-96, shade=63, cstat=0x8000)
        self.assertEqual(SPRITE.unpack(b'\0' * 3 + SPRITE.pack(sprite), 3), sprite)
        sector = SECTOR.make(ceilingz=-567296, floorz=2899968, floorstat=0x8000, ceilingshade=-1, lotag=600)
        self.assertEqual(SECTOR.unpack(SECTOR.pack(sector)), sector)

    def test_rows_must_tile_the_record(self):
        with self.assertRaises(AssertionError):
            Record('Gap', 4, ((0, 'u8', 'a'), (2, 'u16', 'b')))
        with self.assertRaises(AssertionError):
            Record('Short', 4, ((0, 'u16', 'a'),))


class ValidateTest(unittest.TestCase):
    def setUp(self):
        self.map = mapsynth.two_rooms().map

    def broken(self, table, index, **fields):
        rows = list(getattr(self.map, table))
        rows[index] = rows[index]._replace(**fields)
        return BuildMap(**{**dict(sectors=self.map.sectors, walls=self.map.walls, sprites=self.map.sprites),
                           table: rows})

    def test_a_sound_map_has_no_irregularity(self):
        self.assertEqual(self.map.validate(), [])
        self.assertEqual(self.map.wall_sectors(), [0] * 8 + [1] * 4)

    def test_every_structural_rule_fails_loudly(self):
        cases = [
            ('wall ranges must be consecutive', self.broken('sectors', 1, wallptr=7)),
            ('wallnum 0', self.broken('sectors', 1, wallnum=0)),
            ('exceed the wall table', self.broken('sectors', 1, wallnum=5)),
            ('sectors cover 12 of 13 walls', BuildMap(self.map.sectors, self.map.walls + [WALL.make()], [])),
            ('point2 8 outside sector 0', self.broken('walls', 3, point2=8)),
            ('not a permutation', self.broken('walls', 3, point2=1)),
            ('both -1 or both valid', self.broken('walls', 0, nextwall=4)),
            ('both -1 or both valid', self.broken('walls', 8, nextsector=2)),
            ('end points differ', self.broken('walls', 8, nextwall=6)),
            ('sprite 1: sectnum 2', self.broken('sprites', 1, sectnum=2)),
            ('sprite 1: sectnum -1', self.broken('sprites', 1, sectnum=-1)),
        ]
        for message, bad in cases:
            with self.assertRaisesRegex(SourceError, message):
                bad.validate()

    def test_allowed_irregularities_are_reported_not_fatal(self):
        # Wall 8's partner points elsewhere; wall 9 names a sector that does not own its nextwall.
        walls = list(self.map.walls)
        walls[7] = walls[7]._replace(nextwall=-1, nextsector=-1)
        walls[9] = walls[9]._replace(nextsector=1)
        bmap = BuildMap(self.map.sectors, walls, self.map.sprites)
        self.assertEqual(bmap.validate(), [('nextwall not reciprocal', 8), ('nextsector does not own nextwall', 9)])


class LoopTest(unittest.TestCase):
    def test_loops_follow_point2(self):
        bmap = mapsynth.two_rooms().map
        self.assertEqual(bmap.loops(0), [[0, 1, 2, 3], [4, 5, 6, 7]])
        self.assertEqual(bmap.loops(1), [[8, 9, 10, 11]])
        areas = [bmap.loop_area2(loop) for loop in bmap.loops(0)]
        self.assertEqual(areas, [2 * 1024 * 1024, -2 * 256 * 256])
        self.assertTrue(all(bmap.loop_is_contiguous(loop) for loop in bmap.loops(0)))

    def test_a_loop_stored_inside_another_loops_index_run(self):
        # Walls 0..2 and 7 are the outer square; walls 3..6 are the hole,
        # stored in the middle of the outer loop's run (section 12, item 1).
        order = [0, 1, 2, 7]
        walls = [None] * 8
        for k, (x, y) in enumerate(mapsynth.OUTER):
            walls[order[k]] = WALL.make(x=x, y=y, point2=order[(k + 1) % 4], nextwall=-1, nextsector=-1)
        walls[3:7] = mapsynth.ring(mapsynth.HOLE, 3)
        bmap = BuildMap([SECTOR.make(wallptr=0, wallnum=8)], walls, [])
        self.assertEqual(bmap.validate(), [])
        self.assertEqual(bmap.loops(0), [[0, 1, 2, 7], [3, 4, 5, 6]])
        self.assertFalse(bmap.loop_is_contiguous([0, 1, 2, 7]))
        self.assertEqual(bmap.loop_area2([0, 1, 2, 7]), 2 * 1024 * 1024)


if __name__ == '__main__':
    unittest.main()
