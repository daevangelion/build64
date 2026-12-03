# SPDX-License-Identifier: MIT
import unittest

from tools.cook import blood_map, mapcensus
from tools.cook.tests import mapsynth


def rows():
    out = []
    for name, source, m in (('TWO', 'RFF', mapsynth.two_rooms()), ('ONE', 'RFF', mapsynth.square_room(sprites=3)),
                            ('CPX', 'CP', mapsynth.two_rooms())):
        data = blood_map.encode(m)
        out.append(mapcensus.measure(name, source, data, blood_map.read(data, name)))
    return out


def render(tables):
    """The tables as a Markdown document."""
    text = []
    for title, header, body in tables:
        text += [f'## {title}', '', '| ' + ' | '.join(header) + ' |', '|' + '---|' * len(header)]
        text += ['| ' + ' | '.join(row) + ' |' for row in body] + ['']
    return '\n'.join(text)


class MeasureTest(unittest.TestCase):
    def test_columns_follow_the_census_definitions(self):
        row = rows()[0]
        expect = {
            'map': 'TWO', 'src': 'RFF', 'ver': '7.00', 'bytes': 1063, 'sectors': 2, 'walls': 12, 'sprites': 5,
            'xsector': 1, 'xwall': 1, 'xsprite': 2,
            'st 0': 1, 'st 3': 1, 'st 4': 0, 'st 6': 1, 'st 10': 2, 'st 11': 0, 'st 12': 0, 'st 16': 0,
            # ceilings 20, 22; floor 21; walls 10, 11, 12; overpicnum 40 of the masked two-sided wall 9
            'world tiles': 7,
            'sprite tiles': 4,          # 31, 32, 0, 30
            'union': 11,
            'sky tiles': 4,             # ceiling 20 of sector 0 is parallaxed; offsets 0..3
            'sloped sect': 1, 'parallax sect': 1, '2-sided walls': 8, 'masked': 1, 'one-way': 0,
            'max walls/sect': 8, 'loops': 3, 'max loops/sect': 2, 'max spr/sect': 3,
            'face spr': 3, 'wall spr': 1, 'floor spr': 1,
            'x min': 0, 'x max': 1024, 'y min': 0, 'y max': 1024, 'x extent': 1024, 'y extent': 1024,
            'z min': -16384, 'z max': 1024,
        }
        self.assertEqual(row, expect)

    def test_slope_needs_the_bit_and_a_value(self):
        m = mapsynth.two_rooms()
        m.map.sectors[1] = m.map.sectors[1]._replace(floorstat=0, floorheinum=512)
        m.map.sectors[0] = m.map.sectors[0]._replace(ceilingstat=0x0003, ceilingheinum=0)
        row = mapcensus.measure('X', 'RFF', b'', m)
        self.assertEqual((row['sloped sect'], row['ver']), (0, '7.00'))
        m.version = 0x0603
        self.assertEqual(mapcensus.measure('X', 'RFF', b'', m)['ver'], '6.03')

    def test_masked_overpicnum_counts_only_on_two_sided_walls(self):
        m = mapsynth.two_rooms()
        m.map.walls[0] = m.map.walls[0]._replace(cstat=0x0030, overpicnum=99)      # one-sided
        row = mapcensus.measure('X', 'RFF', b'', m)
        self.assertEqual((row['world tiles'], row['masked'], row['one-way']), (7, 1, 0))

    def test_unknown_statnum_fails(self):
        m = mapsynth.two_rooms()
        m.map.sprites[1] = m.map.sprites[1]._replace(statnum=5)
        with self.assertRaisesRegex(mapcensus.SourceError, r'statnum values \[5\]'):
            mapcensus.measure('X', 'RFF', b'', m)


class DiffTest(unittest.TestCase):
    def setUp(self):
        self.rows = rows()
        self.tables = mapcensus.tables(self.rows)

    def test_worst_rows(self):
        by_title = {title: body for title, _, body in self.tables}
        self.assertEqual(by_title['worst counts'][1], ['sectors', '2', 'TWO, CPX', '5'])
        self.assertEqual(by_title['worst tiles'][0], ['world tiles', '7', 'TWO, CPX', ''])
        self.assertEqual(by_title['worst tiles'][10], ['loops', '3', 'TWO, CPX', '7'])
        self.assertEqual(by_title['extremes'][6], ['z min', '-16384', 'TWO, CPX', ''])
        self.assertEqual(by_title['extremes'][7], ['z max', '1024', 'TWO, CPX', ''])
        self.assertEqual(by_title['extremes'][0], ['x min', '0', 'TWO, ONE, CPX', ''])

    def test_same_document_has_no_difference(self):
        document = mapcensus.markdown_tables(render(self.tables))
        self.assertEqual(len(document), 6)
        cells, differences = mapcensus.diff_tables(self.tables, document)
        self.assertEqual(differences, [])
        self.assertEqual(cells, 3 * 18 + 15 * 4 + 3 * 17 + 16 * 4 + 3 * 9 + 8 * 4)

    def test_one_changed_cell_is_one_difference(self):
        text = render(self.tables).replace('| TWO | RFF | 7.00 | 1063 | 2 | 12 |', '| TWO | RFF | 7.00 | 1063 | 2 | 13 |')
        _, differences = mapcensus.diff_tables(self.tables, mapcensus.markdown_tables(text))
        self.assertEqual(differences, ["counts, row 1 (TWO), walls: measured '12', document '13'"])

    def test_missing_row_and_missing_table(self):
        document = mapcensus.markdown_tables(render(self.tables))
        document[0] = (document[0][0], document[0][1][:-1])
        del document[4]
        _, differences = mapcensus.diff_tables(self.tables, document)
        self.assertEqual(len(differences), 2)
        self.assertIn('3 rows measured, 2 in the document', differences[0])
        self.assertIn('bounds: no table with header', differences[1])

    def test_totals_text(self):
        text = mapcensus.totals_text(self.rows)
        self.assertTrue(text.startswith('3 maps; 5 sectors; 28 walls; 13 sprites; 2 xsector, 2 xwall and 4 xsprite '
                                        'records. Largest map by sectors, walls, sprites and bytes is '
                                        '`TWO`: 2 sectors, 12 walls, 5 sprites, 1,063 bytes.'))
        self.assertTrue(text.endswith('Largest in `BLOOD.RFF`: `TWO` (2 sectors, 12 walls, 5 sprites).'))
        self.rows.reverse()
        self.assertIn('is `cryptic/CPX.MAP`: 2 sectors', mapcensus.totals_text(self.rows))


class ClaimsTest(unittest.TestCase):
    def test_field_claims_compare_layout_range_and_count(self):
        record = blood_map.XWALL
        values = [record.make(owner_index=3, pan_x_speed=-18), record.make(owner_index=0, pan_x_speed=4)]
        table = []
        for bit, width, sign, field in record.rows:
            observed, nonzero = {'owner_index': ('0..3', 1), 'pan_x_speed': ('-18..4', 2)}.get(field, ('0..0', 0))
            table.append([str(bit), f'{bit // 8}.{bit % 8}', str(width), sign, f'`{field}`', observed, str(nonzero), ''])
        claims = mapcensus.Claims()
        mapcensus.field_claims(claims, 'xwall', record, values, table)
        self.assertEqual((claims.checked, claims.differences), (1 + 2 * len(record.rows), []))
        table[0][5] = '0..4'
        table[15][6] = '1'
        table[2][2] = '16'
        claims = mapcensus.Claims()
        mapcensus.field_claims(claims, 'xwall', record, values, table)
        self.assertEqual(len(claims.differences), 3)
        self.assertIn('xwall: layout', claims.differences[0])
        self.assertEqual(claims.differences[1], 'xwall.owner_index: observed range: measured 0..3, specification 0..4')
        self.assertEqual(claims.differences[2], 'xwall.pan_x_speed: non-zero records: measured 2, specification 1')


if __name__ == '__main__':
    unittest.main()
