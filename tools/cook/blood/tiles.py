# SPDX-License-Identifier: MIT
"""Blood's reading of the ART animation word: which tile numbers a tile
number stands for once animation frames and sprite views are followed
(docs/formats/src-art.md sections 3.2 and 3.3)."""
from .. import src_art

VIEWS = {1: 5, 2: 8, 3: 2}     # view type -> tiles of a view family; other types are a single view


def frames(tile):
    """Tile numbers of one animation: t..t+num, or t-num..t when it runs backward."""
    n = tile.anim.num
    if tile.anim.type == src_art.ANIM_BACKWARD:
        return range(tile.num - n, tile.num + 1)
    return range(tile.num, tile.num + n + 1)


def family(tiles, num, views=True):
    """Every defined tile number that drawing tile `num` can show: its
    animation frames and, for a sprite, the frames of each view (the n-th
    view starts at t + n * (num + 1)). tiles: src_art.TileSet."""
    base = tiles.get(num)
    if base is None:
        return set()
    stride = base.anim.num + 1
    count = VIEWS.get(base.anim.view, 1) if views else 1
    out = set()
    for view in range(count):
        for frame in frames(base):
            if tiles.get(frame + view * stride) is not None:
                out.add(frame + view * stride)
    return out
