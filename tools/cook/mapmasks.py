# SPDX-License-Identifier: MIT
"""Per map: bytes of the opacity masks that must be resident for the tiles
a hit scan can land on in the map as stored (docs/architecture.md, open
issue O1): the tiles of the placed sprites, with their animation frames
and view families, and the tiles of the masked and one-way parts of
two-sided walls, with their animation frames. Encodings and sizes are
those of tilemask.py; a tile with no transparent texel needs no mask.

    python3 -m tools.cook.mapmasks [--root DIR]

Not included: tiles the game puts on sprites and walls during play
(sequences, spawned objects); they need the game's tables.
"""
import argparse
import sys

from . import DATA, blood_map, tilemask
from .blood import tiles as btiles
from .blood.source import Extract
from .build_map import WALL_MASKED, WALL_ONE_WAY


def mask_tiles(bmap, tileset):
    """Tile numbers whose opacity the map as stored can ask for."""
    out = set()
    for picnum in {sprite.picnum for sprite in bmap.sprites}:
        out |= btiles.family(tileset, picnum)
    walls = {w.overpicnum for w in bmap.walls if w.nextwall >= 0 and w.cstat & (WALL_MASKED | WALL_ONE_WAY)}
    for picnum in walls:
        out |= btiles.family(tileset, picnum, views=False)
    return out


def measure(bmap, tileset):
    """{'tiles': tiles in the set, 'masked': those with a transparent
    texel, encoding: bytes of their masks}."""
    numbers = mask_tiles(bmap, tileset)
    out = {'tiles': len(numbers), 'masked': 0, **dict.fromkeys(tilemask.ENCODINGS, 0)}
    for number in numbers:
        sizes = tilemask.sizes(tileset.get(number).pixels)
        out['masked'] += sizes['bitmap'] > 0
        for name in tilemask.ENCODINGS:
            out[name] += sizes[name]
    return out


def summary(rows):
    """Per column: (min, median, max, map of the max) over (name, row)."""
    out = {}
    for column in rows[0][1]:
        values = sorted((row[column], name) for name, row in rows)
        out[column] = (values[0][0], values[len(values) // 2][0], values[-1][0], values[-1][1])
    return out


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    parser.add_argument('--root', default=str(DATA))
    args = parser.parse_args(argv)
    extract = Extract(args.root)
    rows = []
    for name, source, data in blood_map.all_maps(extract):
        tileset = extract.tileset('cryptic' if source == 'CP' else 'blood')
        rows.append((name, measure(blood_map.read(data, name).map, tileset)))
    columns = list(rows[0][1])
    print('| map | ' + ' | '.join(columns) + ' |')
    print('|---|' + '---:|' * len(columns))
    for name, row in rows:
        print(f'| {name} | ' + ' | '.join(str(row[c]) for c in columns) + ' |')
    print('\n| column | min | median | max | worst map | max KiB |')
    print('|---|---:|---:|---:|---|---:|')
    for column, (low, middle, high, worst) in summary(rows).items():
        size = f'{high / 1024:.1f}' if column in tilemask.ENCODINGS else ''
        print(f'| {column} | {low} | {middle} | {high} | {worst} | {size} |')
    return 0


if __name__ == '__main__':
    sys.exit(main())
