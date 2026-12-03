# SPDX-License-Identifier: MIT
import contextlib
import io
import os
import pathlib
import tempfile
import unittest

from tools.cook import blood_map, mapcensus, mapsizing
from tools.cook.build_map import SECTOR, BuildMap
from tools.cook.tests import mapsynth

DEFAULT = mapsizing.DEFAULT


def wide_room():
    """One convex sector of 257 walls: its wall indices need two bytes."""
    walls = mapsynth.ring([(i, i * i) for i in range(257)], 0)
    header = blood_map.HEADER.make(pskybits=0, revision=1)
    return blood_map.BloodMap(0x0700, header, [0], BuildMap([SECTOR.make(wallptr=0, wallnum=257, extra=-1)], walls, []),
                              [None], [None] * 257, [])


class ModelTest(unittest.TestCase):
    def setUp(self):
        self.map = mapsynth.two_rooms()         # 2 sectors, 12 walls, 5 sprites; 1, 1, 2 extension records
        self.shape = mapsizing.shape(self.map)

    def test_shape(self):
        self.assertEqual(self.shape, {'triangles': [8, 2], 'fan': [False, True], 'neighbours': [1, 1], 'wide': False})

    def test_default_model_by_hand(self):
        self.assertEqual(mapsizing.XSIZES, {'packed': (60, 24, 56), 'unpacked': (108, 36, 88)})
        self.assertEqual(mapsizing.measure(self.map, self.shape), {
            'sectors': 80,                              # 2 * 40
            'walls': 384,                               # 12 * 32
            'sprites': 44 * 4096,
            'sprite lists': 16 + 2064 + 8 * 4096,       # 3 sector heads, 1025 status heads (padded), links
            'bit arrays': 16 + 16 + 16 + 512,           # 2 sector arrays, walls, 4096 sprite bits
            'xsector': 112,                             # 108 padded to 16
            'xwall': 48,                                # 36 padded
            'xsprite': (2 + 576) * 88,
            'triangulation': 16 + 32,                   # 3 first-triangle entries; 10 triangles * 3 bytes
            'neighbour lists': 16 + 16,
            'wall sectors': 32,                         # 12 * 2, padded
            'total': 267232,
        })

    def test_each_option_changes_its_part_only(self):
        base = mapsizing.measure(self.map, self.shape)

        def changed(**fields):
            size = mapsizing.measure(self.map, self.shape, DEFAULT._replace(**fields))
            return {key: value for key, value in size.items() if value != base[key] and key != 'total'}

        self.assertEqual(changed(xlayout='packed'), {'xsector': 64, 'xwall': 32, 'xsprite': 578 * 56})
        self.assertEqual(changed(xsprite_growth=0), {'xsprite': 2 * 88})
        self.assertEqual(changed(neighbours=False), {'neighbour lists': 0})
        self.assertEqual(changed(wall_sector=False), {'wall sectors': 0})
        # Fans: the square sector 1 stores no index; 4 bytes per sector, 8 triangles left.
        self.assertEqual(changed(fans=True), {})
        self.assertEqual(mapsizing.measure(self.map, self.shape, DEFAULT._replace(fans=True))['triangulation'], 16 + 32)
        self.assertEqual(changed(sprite_pool=0), {
            'sprites': 22752,                           # 517 * 44 = 22748, padded
            'sprite lists': 16 + 2064 + 8 * 517 + 8,    # 4136 padded to 4144
            'bit arrays': 16 + 16 + 16 + 80,            # 65 bytes of sprite bits, padded
            'xsprite': 45504,                           # 2 + 576 records capped by the 517 slots: 517 * 88, padded
        })
        self.assertEqual(changed(sprite_pool=0, sprite_growth=1)['xsprite'], 6 * 88)   # capped by the 6 slots

    def test_fans_drop_the_indices_of_fan_sectors(self):
        square = mapsynth.square_room()
        shape = mapsizing.shape(square)
        self.assertEqual(shape['fan'], [True])
        self.assertEqual(mapsizing.measure(square, shape)['triangulation'], 16 + 16)
        self.assertEqual(mapsizing.measure(square, shape, DEFAULT._replace(fans=True))['triangulation'], 16)

    def test_sector_of_more_than_256_walls_needs_two_byte_indices(self):
        wide = wide_room()
        shape = mapsizing.shape(wide)
        self.assertEqual((shape['triangles'], shape['wide']), ([255], True))
        self.assertEqual(mapsizing.measure(wide, shape)['triangulation'], 16 + mapsizing.pad16(255 * 3 * 2))

    def test_pool_must_hold_the_files_sprites(self):
        with self.assertRaisesRegex(ValueError, '5 sprites do not fit a pool of 4'):
            mapsizing.measure(self.map, self.shape, DEFAULT._replace(sprite_pool=4))

    def test_pad16(self):
        self.assertEqual([mapsizing.pad16(n) for n in (0, 1, 16, 17)], [0, 16, 16, 32])


class ReportTest(unittest.TestCase):
    def setUp(self):
        maps = [('TWO', mapsynth.two_rooms()), ('ONE', mapsynth.square_room(sprites=3)), ('WIDE', wide_room())]
        self.maps = [(name, m, mapsizing.shape(m)) for name, m in maps]
        self.report = mapsizing.report(self.maps)

    def test_tables(self):
        titles = [title for title, _, _ in self.report]
        self.assertEqual(titles, ['per map', 'worst maps', 'scenarios', 'triangulation'])
        per_map = self.report[0][2]
        self.assertEqual(per_map[0], ['TWO', '464', '180224', '35408', '51024', '10', '48', '64', '267232', '261.0',
                                      '-187.0', '242.8'])   # proposed: 248608 bytes
        self.assertEqual([row[0] for row in per_map], ['TWO', 'ONE', 'WIDE'])
        worst = self.report[1]
        self.assertEqual(worst[1], ('worst map', 'sectors', 'walls', 'sprites', 'sprite lists', 'bit arrays', 'xsector',
                                    'xwall', 'xsprite', 'triangulation', 'neighbour lists', 'wall sectors', 'total',
                                    'total KiB'))
        # WIDE: 48 + 8224 + 180224 + 34848 + 592 + 50688 + 1552 + 16 + 528; ONE: 48 + 128 + 180224 + 34848 + 560
        # + 50688 + 32 + 16 + 16.
        self.assertEqual([(row[0], row[-2], row[-1]) for row in worst[2]],
                         [('WIDE', '276720', '270.2'), ('TWO', '267232', '261.0'), ('ONE', '266560', '260.3')])
        self.assertEqual(worst[2][0][1:5], ['48', '8224', '180224', '34848'])
        scenarios = self.report[2][2]
        self.assertEqual(len(scenarios), len(mapsizing.SCENARIOS))
        self.assertEqual(scenarios[0][:6], ['A: the default model', 'WIDE', '276720', '270.2', 'TWO', '261.0'])
        self.assertEqual(scenarios[0][6], '0')
        facts = dict(self.report[3][2])
        self.assertEqual(facts['triangles'], str(10 + 2 + 255))
        self.assertEqual(facts['one-loop sectors that a fan covers'], '3')
        self.assertEqual(facts['maps with a sector of more than 256 walls'], '1')
        self.assertEqual(facts['most triangles in one map'], '255 (WIDE)')

    def test_document_check_finds_a_changed_number(self):
        text = '\n\n'.join(mapsizing.table(header, rows) for _, header, rows in self.report)
        cells, differences = mapcensus.diff_tables(self.report, mapcensus.markdown_tables(text))
        self.assertEqual(differences, [])
        self.assertGreater(cells, 100)
        _, differences = mapcensus.diff_tables(self.report, mapcensus.markdown_tables(text.replace('267232', '267233', 1)))
        self.assertEqual(differences, ["per map, row 1 (TWO), total: measured '267232', document '267233'"])

    def test_update_rewrites_the_generated_tables_and_nothing_else(self):
        stale = [(title, header, [['?'] * len(header)]) for title, header, _ in self.report]
        other = '| note | value |\n|---|---|\n| kept | 1 |'
        text = 'Intro.\n\n' + '\n\ntext between\n\n'.join(mapsizing.table(h, r) for _, h, r in stale) + '\n\n' + other + '\n'
        updated = mapsizing.update_document(text, self.report)
        self.assertEqual(mapcensus.diff_tables(self.report, mapcensus.markdown_tables(updated))[1], [])
        self.assertTrue(updated.startswith('Intro.\n\n| map |'))
        self.assertTrue(updated.endswith(other + '\n'))
        self.assertEqual(updated.count('text between'), 3)
        self.assertEqual(mapsizing.update_document(updated, self.report), updated)
        with self.assertRaisesRegex(ValueError, 'no table with header'):
            mapsizing.update_document('no tables here', self.report)

    def test_command_prints_updates_and_checks(self):
        def run(*args):
            text = io.StringIO()
            with contextlib.redirect_stdout(text):
                status = mapsizing.main(['--root', root, *args])
            return status, text.getvalue()

        with tempfile.TemporaryDirectory(dir=os.environ.get('TMPDIR')) as root:
            mapsynth.write_extract(root)
            document = pathlib.Path(root, 'sizing.md')
            document.write_text('\n\n'.join(mapsizing.table(header, [['?'] * len(header)])
                                            for _, header, _ in self.report) + '\n')
            status, text = run('--xlayout', 'packed', '--no-neighbours')
            self.assertEqual(status, 0)
            self.assertIn('| TWO | 464 | 180224 | 35408 | 32464 | 10 | 48 | 32 | 248640 |', text)
            self.assertEqual(run('--check', str(document))[0], 1)
            self.assertEqual(run('--update', str(document))[0], 0)
            status, text = run('--check', str(document))
            self.assertEqual((status, text.splitlines()[0].split(', ')[-1]), (0, '0 differences'))
            document.write_text(document.read_text().replace('267232', '267233', 1))
            status, text = run('--check', str(document))
            self.assertEqual(status, 1)
            self.assertIn("DIFF per map, row 1 (TWO), total: measured '267232', document '267233'", text)


if __name__ == '__main__':
    unittest.main()
