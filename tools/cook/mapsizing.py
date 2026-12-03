# SPDX-License-Identifier: MIT
"""Sizing of the `map` pool (docs/architecture.md 4.1) for every map of a
Blood data extract: what the pool would hold at the map's own counts.

    python3 -m tools.cook.mapsizing [--root DIR] [model options] [--check DOC]

Prints the tables of docs/formats/sizing-maps.md (Markdown). `--check`
regenerates them with the default model and compares them with the
document. The model (what is counted, at what size) is `Model` below; each
option changes one assumption.
"""
import argparse
import pathlib
import sys
from collections import namedtuple

from . import DATA, blood_map, triangulate
from .blood.source import Extract
from .build_map import SECTOR, SPRITE, WALL
from .mapcensus import diff_tables, markdown_tables

ROW_KIB = 448                   # architecture 4.1, row "map"
ROW_BYTES = ROW_KIB * 1024
MAXSTATUS = 1024                # docs/specs/build-world.md, Limits
LINK_BYTES = 8                  # per sprite slot: prev/next in the sector list and in the status list, int16 each

Model = namedtuple('Model', 'sprite_pool sprite_growth xsprite_growth xlayout fans neighbours wall_sector')
DEFAULT = Model(
    sprite_pool=4096,           # architecture D14: the sprite pool is 4096 whatever the map holds
    sprite_growth=512,          # used when sprite_pool is 0: slots beyond the file's sprites
    xsprite_growth=576,         # extension records for sprites created during play (n64_map.XSPRITE_GROWTH)
    xlayout='unpacked',         # extension records as structs of ordinary integers; 'packed' = the file's bit layout
    fans=False,                 # True: one-loop sectors that a fan covers store the fan's first wall only
    neighbours=True,            # per-sector list of the distinct sectors behind its walls
    wall_sector=True,           # owning sector of every wall
)

XSIZES = {
    'packed': (blood_map.XSECTOR.size, blood_map.XWALL.size, blood_map.XSPRITE.size),
    'unpacked': (blood_map.XSECTOR.unpacked_size(), blood_map.XWALL.unpacked_size(),
                 blood_map.XSPRITE.unpacked_size()),
}


def pad16(n):
    """Sections are padded to a multiple of 16 bytes (architecture 4.4)."""
    return -(-n // 16) * 16


def shape(m):
    """What the model needs from a map besides its counts: triangles per
    sector, which sectors a fan covers, neighbour list lengths."""
    bmap = m.map
    triangles, fan = [], []
    for sectnum in range(len(bmap.sectors)):
        points, point2 = triangulate.outline(bmap, sectnum)
        triangles.append(len(triangulate.triangulate(points, point2).triangles))
        fan.append(triangulate.fan_apex(points, point2) is not None)
    neighbours = [len({w.nextsector for w in bmap.walls[s.wallptr:s.wallptr + s.wallnum] if w.nextsector >= 0})
                  for s in bmap.sectors]
    return {'triangles': triangles, 'fan': fan, 'neighbours': neighbours,
            'wide': max((s.wallnum for s in bmap.sectors), default=0) > 256}


def measure(m, shp, model=DEFAULT):
    """Bytes of every part of the map pool for map `m` under `model`, as an
    ordered dict; the last entry is 'total'."""
    bmap = m.map
    sectors, walls, sprites = len(bmap.sectors), len(bmap.walls), len(bmap.sprites)
    xcounts = [sum(x is not None for x in extra) for extra in (m.xsectors, m.xwalls, m.xsprites)]
    pool = model.sprite_pool or sprites + model.sprite_growth
    if pool < sprites:
        raise ValueError(f'{m.label}: {sprites} sprites do not fit a pool of {pool}')
    xpool = min(xcounts[2] + model.xsprite_growth, pool)
    xsector, xwall, xsprite = XSIZES[model.xlayout]
    index = 2 if shp['wide'] else 1
    stored = sum(n for n, fan in zip(shp['triangles'], shp['fan']) if not (model.fans and fan))
    out = {
        'sectors': pad16(SECTOR.size * sectors),
        'walls': pad16(WALL.size * walls),
        'sprites': pad16(SPRITE.size * pool),
        # head per sector (+1), head per status number (+ the free list), links per sprite slot
        'sprite lists': pad16(2 * (sectors + 1)) + pad16(2 * (MAXSTATUS + 1)) + pad16(LINK_BYTES * pool),
        # show2dsector, gotsector, show2dwall, show2dsprite: one bit per record
        'bit arrays': 2 * pad16(-(-sectors // 8)) + pad16(-(-walls // 8)) + pad16(-(-pool // 8)),
        'xsector': pad16(xsector * xcounts[0]),
        'xwall': pad16(xwall * xcounts[1]),
        'xsprite': pad16(xsprite * xpool),
        # plain: first triangle per sector (+1), three wall indices per triangle;
        # fans: first triangle and count-or-fan-wall per sector, indices for the other sectors only
        'triangulation': pad16((4 * sectors) if model.fans else 2 * (sectors + 1)) + pad16(3 * index * stored),
        'neighbour lists': (pad16(2 * (sectors + 1)) + pad16(2 * sum(shp['neighbours']))) if model.neighbours else 0,
        'wall sectors': pad16(2 * walls) if model.wall_sector else 0,
    }
    out['total'] = sum(out.values())
    return out


def kib(n):
    return f'{n / 1024:.1f}'


def table(header, rows):
    lines = ['| ' + ' | '.join(header) + ' |', '|' + '|'.join('---' if i == 0 else '---:' for i in range(len(header))) + '|']
    lines += ['| ' + ' | '.join(str(c) for c in row) + ' |' for row in rows]
    return '\n'.join(lines)


def update_document(text, tables):
    """`text` with every pipe table whose header is that of a regenerated
    table replaced by it (in order); other lines are kept."""
    pending = [(tuple(header), rows) for _, header, rows in tables]
    out, block = [], []
    for line in text.split('\n') + [None]:
        if line is not None and line.startswith('|'):
            block.append(line)
            continue
        if block:
            header = tuple(cell.strip() for cell in block[0].strip().strip('|').split('|'))
            match = next((i for i, (head, _) in enumerate(pending) if head == header), None)
            out.append('\n'.join(block) if match is None else table(*pending.pop(match)))
            block = []
        if line is not None:
            out.append(line)
    if pending:
        raise ValueError(f'the document has no table with header {pending[0][0]}')
    return '\n'.join(out)


# The model the sizing document proposes: extension records in the file's
# bit layout, no adjacency tables (both can be derived from the wall table).
PROPOSED = DEFAULT._replace(xlayout='packed', neighbours=False, wall_sector=False)
SCENARIOS = (
    ('A: the default model', DEFAULT),
    ('B: A with extension records in the file\'s bit layout', DEFAULT._replace(xlayout='packed')),
    ('C: B without the two adjacency tables (proposed)', PROPOSED),
    ('D: C with implicit fans', PROPOSED._replace(fans=True)),
    ('E: C with no extension records for created sprites', PROPOSED._replace(xsprite_growth=0)),
    ('F: C with extension records for 1024 created sprites', PROPOSED._replace(xsprite_growth=1024)),
    ('G: C with a sprite pool of 2048', PROPOSED._replace(sprite_pool=2048)),
    ('H: C with a sprite pool of the file\'s sprites + 1024', PROPOSED._replace(sprite_pool=0, sprite_growth=1024)),
    ('I: C with a sprite pool of the file\'s sprites + 512', PROPOSED._replace(sprite_pool=0, sprite_growth=512)),
)


def report(maps, model=DEFAULT):
    """The document's tables as (title, header, rows) with string cells.
    `maps` is a list of (name, BloodMap, shape)."""
    sized = [(name, m, shp, measure(m, shp, model)) for name, m, shp in maps]
    out = []

    header = ('map', 'sectors + walls', 'sprites', 'lists + bits', 'extension', 'triangles', 'triangulation',
              'adjacency', 'total', 'KiB', 'KiB over 448', 'proposed KiB')
    rows = []
    for name, m, shp, size in sized:
        rows.append([name, size['sectors'] + size['walls'], size['sprites'], size['sprite lists'] + size['bit arrays'],
                     size['xsector'] + size['xwall'] + size['xsprite'], sum(shp['triangles']), size['triangulation'],
                     size['neighbour lists'] + size['wall sectors'], size['total'], kib(size['total']),
                     kib(size['total'] - ROW_BYTES), kib(measure(m, shp, PROPOSED)['total'])])
    out.append(('per map', header, [[str(c) for c in row] for row in rows]))

    parts = [key for key in sized[0][3] if key != 'total']
    worst = sorted(sized, key=lambda item: -item[3]['total'])[:8]
    out.append(('worst maps', ('worst map', *parts, 'total', 'total KiB'),
                [[name] + [str(size[part]) for part in parts + ['total']] + [kib(size['total'])]
                 for name, _, _, size in worst]))

    header = ('scenario', 'worst map', 'bytes', 'KiB', 'second', 'second KiB', 'maps over 448 KiB', 'smallest map KiB')
    rows = []
    for title, scenario in SCENARIOS:
        totals = sorted(((measure(m, shp, scenario)['total'], name) for name, m, shp in maps), reverse=True)
        rows.append([title, totals[0][1], str(totals[0][0]), kib(totals[0][0]), totals[1][1], kib(totals[1][0]),
                     str(sum(total > ROW_BYTES for total, _ in totals)), kib(totals[-1][0])])
    out.append(('scenarios', header, rows))

    tris = [n for _, _, shp in maps for n in shp['triangles']]
    fans = [n for _, _, shp in maps for n, fan in zip(shp['triangles'], shp['fan']) if fan]
    plain = sum(measure(m, shp, DEFAULT)['triangulation'] for _, m, shp in maps)
    compact = sum(measure(m, shp, DEFAULT._replace(fans=True))['triangulation'] for _, m, shp in maps)
    most = max(maps, key=lambda item: sum(item[2]['triangles']))
    out.append(('triangulation', ('quantity', 'value'), [
        ['sectors', str(len(tris))], ['triangles', str(sum(tris))],
        ['sectors without a triangle', str(sum(n == 0 for n in tris))],
        ['most triangles in one sector', str(max(tris))],
        ['most triangles in one map', f'{sum(most[2]["triangles"])} ({most[0]})'],
        ['one-loop sectors that a fan covers', str(len(fans))], ['triangles in those sectors', str(sum(fans))],
        ['maps with a sector of more than 256 walls', str(sum(shp['wide'] for _, _, shp in maps))],
        ['bytes, all maps, plain', str(plain)], ['bytes, all maps, implicit fans', str(compact)],
    ]))
    return out


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    parser.add_argument('--root', default=str(DATA))
    parser.add_argument('--sprite-pool', type=int, default=DEFAULT.sprite_pool,
                        help='sprite slots; 0 = the file\'s sprites + --sprite-growth')
    parser.add_argument('--sprite-growth', type=int, default=DEFAULT.sprite_growth)
    parser.add_argument('--xsprite-growth', type=int, default=DEFAULT.xsprite_growth)
    parser.add_argument('--xlayout', choices=sorted(XSIZES), default=DEFAULT.xlayout)
    parser.add_argument('--fans', action='store_true')
    parser.add_argument('--no-neighbours', action='store_true')
    parser.add_argument('--no-wall-sector', action='store_true')
    parser.add_argument('--check', help='compare the default model\'s tables with this document')
    parser.add_argument('--update', help='rewrite the default model\'s tables in this document')
    args = parser.parse_args(argv)
    model = Model(args.sprite_pool, args.sprite_growth, args.xsprite_growth, args.xlayout, args.fans,
                  not args.no_neighbours, not args.no_wall_sector)

    maps = []
    for name, _source, data in blood_map.all_maps(Extract(args.root)):
        m = blood_map.read(data, name)
        maps.append((name, m, shape(m)))
    if args.update:
        path = pathlib.Path(args.update)
        path.write_text(update_document(path.read_text(), report(maps, DEFAULT)))
        print(f'sizing: tables of {args.update} regenerated')
        return 0
    if args.check:
        mine = report(maps, DEFAULT)
        cells, differences = diff_tables(mine, markdown_tables(pathlib.Path(args.check).read_text()))
        print(f'sizing: {cells} cells compared with {args.check}, {len(differences)} differences')
        for line in differences:
            print('  DIFF ' + line)
        return 1 if differences else 0
    print(f'model: {model}')
    print(f'extension record bytes (xsector, xwall, xsprite): packed {XSIZES["packed"]}, unpacked {XSIZES["unpacked"]}')
    for title, header, rows in report(maps, model):
        print(f'\n### {title}\n\n' + table(header, rows))
    return 0


if __name__ == '__main__':
    sys.exit(main())
