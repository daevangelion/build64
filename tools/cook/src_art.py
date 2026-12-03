# SPDX-License-Identifier: MIT
"""Build ART tile file reader (docs/formats/src-art.md). Generic Build."""
from dataclasses import dataclass
import re

import numpy as np

from .strict import Cursor, need

TRANSPARENT = 255
ANIM_NONE, ANIM_OSCILLATE, ANIM_FORWARD, ANIM_BACKWARD = range(4)
FILE_NAME = re.compile(r"^tiles(\d{3})\.art$", re.I)


@dataclass(frozen=True)
class Picanm:
    raw: int
    num: int       # frames after the first
    type: int      # ANIM_*
    xofs: int      # signed pixels
    yofs: int
    speed: int
    view: int      # bits 28-30 (game-defined)
    reg: int       # bit 31


def picanm(word):
    signed = lambda v: v - 256 if v >= 128 else v
    return Picanm(word, word & 63, (word >> 6) & 3, signed((word >> 8) & 255), signed((word >> 16) & 255),
                  (word >> 24) & 15, (word >> 28) & 7, word >> 31)


@dataclass(frozen=True, eq=False)
class Tile:
    num: int
    width: int
    height: int
    anim: Picanm
    pixels: np.ndarray  # (height, width) uint8, row-major, palette indices


@dataclass(frozen=True, eq=False)
class ArtFile:
    start: int
    end: int       # inclusive
    slots: tuple   # Tile or None (absent) for start..end
    pixel_bytes: int


def parse(data, label="art"):
    c = Cursor(data, label)
    c.need(c.i32() == 1, "version is not 1")
    c.i32()  # numtiles: junk, ignored (src-art.md section 2)
    start, end = c.i32(), c.i32()
    c.need(0 <= start <= end, "bad tile range")
    n = end - start + 1
    widths = np.frombuffer(c.take(2 * n), "<i2").astype(int)
    heights = np.frombuffer(c.take(2 * n), "<i2").astype(int)
    words = np.frombuffer(c.take(4 * n), "<u4")
    c.need(widths.min() >= 0 and heights.min() >= 0, "negative tile dimension")
    slots, total = [], 0
    for i in range(n):
        w, h = int(widths[i]), int(heights[i])
        if w * h == 0:
            slots.append(None)
            continue
        # column-major on disk: byte x*h + y
        pixels = np.frombuffer(c.take(w * h), np.uint8).reshape(w, h).T.copy()
        pixels.setflags(write=False)
        slots.append(Tile(start + i, w, h, picanm(int(words[i])), pixels))
        total += w * h
    c.end()
    return ArtFile(start, end, tuple(slots), total)


def build(start, tiles, count=None, numtiles=0):
    """Write an ART file (tests). tiles: {num: (pixels[h, w], picanm word)}."""
    count = count or (max(tiles) - start + 1 if tiles else 1)
    widths = np.zeros(count, "<i2")
    heights = np.zeros(count, "<i2")
    words = np.zeros(count, "<u4")
    body = []
    for num in sorted(tiles):
        pixels, word = tiles[num]
        pixels = np.asarray(pixels, np.uint8)
        heights[num - start], widths[num - start] = pixels.shape
        words[num - start] = word
        body.append(pixels.T.tobytes())
    head = np.array([1, numtiles, start, start + count - 1], "<i4").tobytes()
    return head + widths.tobytes() + heights.tobytes() + words.tobytes() + b"".join(body)


class TileSet:
    """Tiles by number from ART files applied in file-number order; a later
    file replaces an earlier one wherever their ranges overlap."""

    def __init__(self, files):
        self.files = list(files)
        self.tiles = {}
        for art in self.files:
            for num in range(art.start, art.end + 1):
                self.tiles.pop(num, None)
            for tile in art.slots:
                if tile is not None:
                    self.tiles[tile.num] = tile

    def __len__(self):
        return len(self.tiles)

    def __iter__(self):
        return (self.tiles[n] for n in sorted(self.tiles))

    def get(self, num):
        return self.tiles.get(num)

    @property
    def pixels(self):
        return sum(t.width * t.height for t in self.tiles.values())


def file_number(name):
    m = FILE_NAME.match(name)
    need(m is not None, "not an ART file name", name)
    return int(m.group(1))
