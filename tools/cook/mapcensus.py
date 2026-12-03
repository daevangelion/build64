# SPDX-License-Identifier: MIT
"""Recompute docs/formats/src-map-census.md from the cook's map reader and
compare it with the committed document, cell by cell; then check the
data claims of src-map.md, src-seq.md and src-qav.md that a reader can
measure (field ranges and non-zero counts of every bit-field table, the
totals, the loop winding counts, the stale-field counts).

    python3 -m tools.cook.mapcensus [--root DIR] [--docs DIR] [--print]

Exit status 1 when any number differs. The differences go to the
specification's owner; the measurement wins.
"""
import argparse
import pathlib
import re
import sys
from collections import Counter

from . import DATA, blood_map, blood_qav, blood_seq
from .blood.source import Extract
from .build_map import STAT_PARALLAX, STAT_SLOPED, WALL_MASKED, WALL_ONE_WAY
from .strict import SourceError

STATNUMS = (0, 3, 4, 6, 10, 11, 12, 16)
COUNT_COLUMNS = (['bytes', 'sectors', 'walls', 'sprites', 'xsector', 'xwall', 'xsprite']
                 + [f'st {n}' for n in STATNUMS])
TILE_COLUMNS = ['world tiles', 'sprite tiles', 'union', 'sky tiles', 'sloped sect', 'parallax sect',
                '2-sided walls', 'masked', 'one-way', 'max walls/sect', 'loops', 'max loops/sect',
                'max spr/sect', 'face spr', 'wall spr', 'floor spr']
TILE_SUMMED = {'sloped sect', 'parallax sect', '2-sided walls', 'masked', 'one-way', 'loops',
               'face spr', 'wall spr', 'floor spr'}
BOUND_COLUMNS = ['x min', 'x max', 'y min', 'y max', 'x extent', 'y extent', 'z min', 'z max']
BOUND_LOWEST = {'x min', 'y min', 'z min'}


def measure(name, source, data, m):
    """One map's census row as a dict of column -> value."""
    bmap = m.map
    sectors, walls, sprites = bmap.sectors, bmap.walls, bmap.sprites
    row = {'map': name, 'src': source, 'ver': f'{m.version >> 8}.{m.version & 255:02d}', 'bytes': len(data),
           'sectors': len(sectors), 'walls': len(walls), 'sprites': len(sprites),
           'xsector': sum(x is not None for x in m.xsectors), 'xwall': sum(x is not None for x in m.xwalls),
           'xsprite': sum(x is not None for x in m.xsprites)}
    stat = Counter(sprite.statnum for sprite in sprites)
    unknown = set(stat) - set(STATNUMS)
    if unknown:
        raise SourceError(f'{name}: statnum values {sorted(unknown)} are not in the census')
    for n in STATNUMS:
        row[f'st {n}'] = stat[n]

    world = {s.ceilingpicnum for s in sectors} | {s.floorpicnum for s in sectors} | {w.picnum for w in walls}
    world |= {w.overpicnum for w in walls if w.nextwall >= 0 and w.cstat & (WALL_MASKED | WALL_ONE_WAY)}
    sprite_tiles = {sprite.picnum for sprite in sprites}
    bases = [s.ceilingpicnum for s in sectors if s.ceilingstat & STAT_PARALLAX]
    bases += [s.floorpicnum for s in sectors if s.floorstat & STAT_PARALLAX]
    loops = [len(bmap.loops(i)) for i in range(len(sectors))]
    per_sector = Counter(sprite.sectnum for sprite in sprites)
    align = Counter((sprite.cstat >> 4) & 3 for sprite in sprites)
    row.update({
        'world tiles': len(world), 'sprite tiles': len(sprite_tiles), 'union': len(world | sprite_tiles),
        'sky tiles': len({base + offset for base in bases for offset in m.sky}),
        'sloped sect': sum(bool((s.ceilingstat & STAT_SLOPED and s.ceilingheinum)
                                or (s.floorstat & STAT_SLOPED and s.floorheinum)) for s in sectors),
        'parallax sect': sum(bool((s.ceilingstat | s.floorstat) & STAT_PARALLAX) for s in sectors),
        '2-sided walls': sum(w.nextwall >= 0 for w in walls),
        'masked': sum(w.nextwall >= 0 and bool(w.cstat & WALL_MASKED) for w in walls),
        'one-way': sum(w.nextwall >= 0 and bool(w.cstat & WALL_ONE_WAY) for w in walls),
        'max walls/sect': max((s.wallnum for s in sectors), default=0),
        'loops': sum(loops), 'max loops/sect': max(loops, default=0),
        'max spr/sect': max(per_sector.values(), default=0),
        'face spr': align[0], 'wall spr': align[1], 'floor spr': align[2],
    })
    xs, ys = [w.x for w in walls], [w.y for w in walls]
    zs = [s.ceilingz for s in sectors] + [s.floorz for s in sectors]
    row.update({'x min': min(xs), 'x max': max(xs), 'y min': min(ys), 'y max': max(ys),
                'x extent': max(xs) - min(xs), 'y extent': max(ys) - min(ys), 'z min': min(zs), 'z max': max(zs)})
    return row


def tables(rows):
    """The census document's six tables as {header tuple: list of rows},
    every cell a string."""
    def worst(columns, summed, lowest=()):
        out = []
        for column in columns:
            values = [row[column] for row in rows]
            best = min(values) if column in lowest else max(values)
            names = ', '.join(row['map'] for row in rows if row[column] == best)
            out.append([column, str(best), names, str(sum(values)) if column in summed else ''])
        return out

    head_counts = ('map', 'src', 'ver', *COUNT_COLUMNS)
    head_worst = ('column', 'worst', 'map', 'sum over all maps')
    return [
        ('counts', head_counts, [[str(row[c]) for c in head_counts] for row in rows]),
        ('worst counts', head_worst, worst(COUNT_COLUMNS, set(COUNT_COLUMNS))),
        ('tiles', ('map', *TILE_COLUMNS), [[str(row[c]) for c in ('map', *TILE_COLUMNS)] for row in rows]),
        ('worst tiles', head_worst, worst(TILE_COLUMNS, TILE_SUMMED)),
        ('bounds', ('map', *BOUND_COLUMNS), [[str(row[c]) for c in ('map', *BOUND_COLUMNS)] for row in rows]),
        ('extremes', head_worst, worst(BOUND_COLUMNS, set(), BOUND_LOWEST)),
    ]


def markdown_tables(text):
    """Every pipe table of a Markdown text as (header tuple, rows)."""
    out, block = [], []
    for line in text.splitlines() + ['']:
        if line.startswith('|'):
            block.append([cell.strip() for cell in line.strip().strip('|').split('|')])
            continue
        if len(block) >= 2:
            out.append((tuple(block[0]), block[2:]))
        block = []
    return out


def diff_tables(mine, document):
    """Compare the regenerated tables with the document's, in order: tables
    with the same header are matched in sequence. Returns (cells compared,
    list of differences)."""
    differences, cells = [], 0
    pool = list(document)
    for title, header, rows in mine:
        match = next((i for i, (head, _) in enumerate(pool) if head == header), None)
        if match is None:
            differences.append(f'{title}: no table with header {header} in the document')
            continue
        _, theirs = pool.pop(match)
        if len(theirs) != len(rows):
            differences.append(f'{title}: {len(rows)} rows measured, {len(theirs)} in the document')
        for index, (a, b) in enumerate(zip(rows, theirs)):
            for column, x, y in zip(header, a, b + [''] * (len(a) - len(b))):
                cells += 1
                if x != y:
                    differences.append(f'{title}, row {index + 1} ({a[0]}), {column}: measured {x!r}, document {y!r}')
    return cells, differences


def totals_text(rows):
    """Section 5 of the census document, regenerated."""
    def total(column):
        return f'{sum(row[column] for row in rows):,}'

    top = max(rows, key=lambda row: row['sectors'])
    archive = max((row for row in rows if row['src'] == 'RFF'), key=lambda row: row['sectors'])
    for column in ('walls', 'sprites', 'bytes'):
        if max(rows, key=lambda row: row[column]) is not top:
            raise AssertionError('the largest map differs by column; section 5 needs new wording')
    top_name = f'`cryptic/{top["map"]}.MAP`' if top['src'] == 'CP' else f'`{top["map"]}`'
    return (f'{len(rows)} maps; {total("sectors")} sectors; {total("walls")} walls; {total("sprites")} sprites; '
            f'{total("xsector")} xsector, {total("xwall")} xwall and {total("xsprite")} xsprite records. '
            f'Largest map by sectors, walls, sprites and bytes is {top_name}: '
            f'{top["sectors"]:,} sectors, {top["walls"]:,} walls, {top["sprites"]:,} sprites, {top["bytes"]:,} bytes. '
            f'Largest in `BLOOD.RFF`: `{archive["map"]}` ({archive["sectors"]:,} sectors, {archive["walls"]:,} walls, '
            f'{archive["sprites"]:,} sprites).')


class Claims:
    """Numbers stated in a specification against the measured ones."""

    def __init__(self):
        self.checked = 0
        self.differences = []

    def eq(self, what, measured, stated):
        self.checked += 1
        if measured != stated:
            self.differences.append(f'{what}: measured {measured}, specification {stated}')


def field_claims(claims, what, record, records, table):
    """A bit-field table of a specification (rows: bit, byte.bit, width,
    sign, field, observed, nonzero, meaning) against the layout the reader
    uses and the values it decoded."""
    rows = [(int(r[0]), int(r[2]), r[3], r[4].strip('`')) for r in table]
    claims.eq(f'{what}: layout', tuple(rows), record.rows)
    for position, (field, cells) in enumerate(zip(record.fields, table)):
        values = [r[position] for r in records]
        claims.eq(f'{what}.{field}: observed range', f'{min(values)}..{max(values)}', cells[5])
        claims.eq(f'{what}.{field}: non-zero records', sum(v != 0 for v in values), int(cells[6]))


def spec_claims(extract, maps, docs):
    """The measurable data claims of src-map.md, src-seq.md, src-qav.md."""
    claims = Claims()
    bit_head = ('bit', 'byte.bit', 'width', 'sign', 'field', 'observed', 'nonzero', 'meaning')
    map_tables = [rows for head, rows in markdown_tables((docs / 'src-map.md').read_text()) if head == bit_head]
    claims.eq('src-map.md: bit-field tables', len(map_tables), 3)
    kinds = (('xsector', blood_map.XSECTOR, [x for m in maps for x in m.xsectors if x is not None]),
             ('xwall', blood_map.XWALL, [x for m in maps for x in m.xwalls if x is not None]),
             ('xsprite', blood_map.XSPRITE, [x for m in maps for x in m.xsprites if x is not None]))
    for (what, record, records), table in zip(kinds, map_tables):
        field_claims(claims, what, record, records, table)

    # src-map.md section 8.6: loops and winding.
    wind = Counter()
    for m in maps:
        for sectnum in range(len(m.map.sectors)):
            loops = m.map.loops(sectnum)
            areas = [m.map.loop_area2(loop) for loop in loops]
            largest = max(areas, key=abs)
            wind['loops'] += len(loops)
            wind['largest positive' if largest > 0 else 'largest zero' if largest == 0 else 'largest negative'] += 1
            rest = list(areas)
            rest.remove(largest)
            wind['other negative'] += sum(a < 0 for a in rest)
            wind['other positive'] += sum(a > 0 for a in rest)
            wind['several outer'] += sum(a > 0 for a in areas) > 1
            wind['several loops'] += len(loops) > 1
            wind['most loops'] = max(wind['most loops'], len(loops))
            wind['broken index run'] += sum(not m.map.loop_is_contiguous(loop) for loop in loops)
    for what, stated in (('loops', 24901), ('largest positive', 22325), ('largest zero', 22), ('largest negative', 1),
                         ('other negative', 2462), ('other positive', 91), ('several outer', 56),
                         ('several loops', 1477), ('most loops', 24)):
        claims.eq(f'src-map.md 8.6: {what}', wind[what], stated)

    # Sections 8.3, 9.3, 9.4: stale fields; section 12: irregular records.
    stale = Counter()
    for m in maps:
        stale['xvel differs'] += sum(s.xvel != i for i, s in enumerate(m.map.sprites))
        stale['markers'] += sum(s.statnum == blood_map.MARKER_STATNUM for s in m.map.sprites)
        links, orphans = blood_map.marker_links(m)
        stale['marker orphans'] += len(orphans)
        stale['sectors with two markers in a slot'] += sum(len(slot) > 1 for slots in links.values() for slot in slots)
        stale['owner outside markers'] += sum(s.statnum != blood_map.MARKER_STATNUM and s.owner != -1
                                              for s in m.map.sprites)
        stale['xsector owner_index differs'] += sum(x is not None and x.owner_index != i for i, x in enumerate(m.xsectors))
        stale['xwall owner_index differs'] += sum(x is not None and x.owner_index != i for i, x in enumerate(m.xwalls))
        stale['xsprite owner_index differs'] += sum(x is not None and x.owner_index != i for i, x in enumerate(m.xsprites))
        for extra in (m.xsectors, m.xwalls, m.xsprites):
            stale['progress differs'] += sum(x is not None and x.progress != x.state << 16 for x in extra)
        stale['nextwall not reciprocal'] += sum(kind == 'nextwall not reciprocal' for kind, _ in m.irregular)
        stale['nextsector does not own nextwall'] += sum(kind == 'nextsector does not own nextwall' for kind, _ in m.irregular)
        stale['wallnum 2'] += sum(s.wallnum == 2 for s in m.map.sectors)
        stale['ceilingz == floorz'] += sum(s.ceilingz == s.floorz for s in m.map.sectors)
        stale['ceilingz > floorz'] += sum(s.ceilingz > s.floorz for s in m.map.sectors)
        stale['version 6.03'] += m.version == 0x0603
        stale['header in clear'] += not m.header_obfuscated
    for what, stated in (('xvel differs', 478), ('markers', 1461), ('marker orphans', 0),
                         ('sectors with two markers in a slot', 0), ('owner outside markers', 0),
                         ('xsector owner_index differs', 0), ('xwall owner_index differs', 0),
                         ('xsprite owner_index differs', 449), ('progress differs', 15),
                         ('nextwall not reciprocal', 1), ('nextsector does not own nextwall', 1), ('wallnum 2', 1),
                         ('ceilingz == floorz', 879), ('ceilingz > floorz', 0), ('version 6.03', 1),
                         ('header in clear', 1)):
        claims.eq(f'src-map.md: {what}', stale[what], stated)

    # src-seq.md.
    seqs = [(ident, data, blood_seq.read(data, f'SEQ {ident}')) for ident, _name, data in blood_seq.all_seqs(extract)]
    frames = [frame for _, _, seq in seqs for frame in seq.frames]
    seq_tables = [rows for head, rows in markdown_tables((docs / 'src-seq.md').read_text()) if head == bit_head]
    claims.eq('src-seq.md: bit-field tables', len(seq_tables), 1)
    field_claims(claims, 'seq frame', blood_seq.FRAME, frames, seq_tables[0])
    claims.eq('src-seq.md: resources', len(seqs), 396)
    claims.eq('src-seq.md: distinct ids', len({ident for ident, _, _ in seqs}), 396)
    claims.eq('src-seq.md: bytes', sum(len(data) for _, data, _ in seqs), 42848)
    claims.eq('src-seq.md: frames', len(frames), 4507)
    claims.eq('src-seq.md: distinct tiles', len({blood_seq.tile(frame) for frame in frames}), 958)
    claims.eq('src-seq.md: flags', sorted(Counter(seq.flags for _, _, seq in seqs).items()), [(0, 270), (1, 82), (2, 44)])
    claims.eq('src-seq.md: with a slack record', sum(bool(seq.slack) for _, _, seq in seqs), 57)
    claims.eq('src-seq.md: most frames', max(len(seq.frames) for _, _, seq in seqs), 117)
    claims.eq('src-seq.md: resources re-encode to the same bytes',
              sum(blood_seq.encode(seq) == data for _, data, seq in seqs), 396)

    # src-qav.md.
    qavs = [(data, blood_qav.read(data, f'QAV {ident}')) for ident, _name, data in blood_qav.all_qavs(extract)]
    qframes = [frame for _, qav in qavs for frame in qav.frames]
    used = [layer for frame in qframes for _, layer in blood_qav.used_layers(frame)]
    claims.eq('src-qav.md: resources', len(qavs), 134)
    claims.eq('src-qav.md: bytes', sum(len(data) for data, _ in qavs), 778596)
    claims.eq('src-qav.md: frames', len(qframes), 3793)
    claims.eq('src-qav.md: used layers', len(used), 13713)
    claims.eq('src-qav.md: empty layer slots', 8 * len(qframes) - len(used), 16631)
    claims.eq('src-qav.md: distinct tiles', len({layer.picnum for layer in used}), 442)
    claims.eq('src-qav.md: most tiles in one resource', max(len(blood_qav.tiles(qav)) for _, qav in qavs), 123)
    claims.eq('src-qav.md: stat values', sorted({layer.stat for layer in used}),
              [0, 1, 4, 5, 33, 37, 256, 257, 260, 289, 293])
    claims.eq('src-qav.md: frames without a used layer', sum(not blood_qav.used_layers(f) for f in qframes), 16)
    claims.eq('src-qav.md: frame_count range', (min(len(q.frames) for _, q in qavs), max(len(q.frames) for _, q in qavs)),
              (1, 1160))
    claims.eq('src-qav.md: resources re-encode to the same bytes',
              sum(blood_qav.encode(qav) == data for data, qav in qavs), 134)
    return claims


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    parser.add_argument('--root', default=str(DATA))
    parser.add_argument('--docs', default=str(pathlib.Path(__file__).resolve().parents[2] / 'docs' / 'formats'))
    parser.add_argument('--print', action='store_true', help='print the regenerated tables')
    args = parser.parse_args(argv)
    docs = pathlib.Path(args.docs)
    extract = Extract(args.root)

    rows, maps, same = [], [], 0
    for name, source, data in blood_map.all_maps(extract):
        m = blood_map.read(data, name)
        same += blood_map.encode(m) == data
        maps.append(m)
        rows.append(measure(name, source, data, m))
    print(f'maps read: {len(rows)} ({sum(row["bytes"] for row in rows):,} bytes), '
          f'{same} re-encode to the same bytes')

    mine = tables(rows)
    if args.print:
        for title, header, body in mine:
            print(f'\n{title}\n| ' + ' | '.join(header) + ' |')
            for row in body:
                print('| ' + ' | '.join(row) + ' |')
    text = (docs / 'src-map-census.md').read_text()
    cells, differences = diff_tables(mine, markdown_tables(text))
    section5 = ' '.join(text.split('## 5. Totals', 1)[-1].split())
    cells += 1
    if section5 != totals_text(rows):
        differences.append(f'section 5: measured {totals_text(rows)!r}, document {section5!r}')
    if same != len(rows):
        differences.append(f'{len(rows) - same} maps do not re-encode to the same bytes')
    print(f'census: {cells} cells compared with src-map-census.md, {len(differences)} differences')

    claims = spec_claims(extract, maps, docs)
    print(f'specification claims: {claims.checked} checked, {len(claims.differences)} differences')
    for line in differences + claims.differences:
        print('  DIFF ' + line)
    return 1 if differences or claims.differences else 0


if __name__ == '__main__':
    sys.exit(main())
