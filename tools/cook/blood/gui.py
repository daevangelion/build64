# SPDX-License-Identifier: MIT
"""GUI.RFF resource types: QBM bitmaps and QFN bitmap fonts
(docs/formats/src-inventory.md section 4). Unused by gameplay; read so that
every byte of the archive is accounted for.

Also the colour QFN fonts of the shareware's BLOOD.RFF (ids 0..4), from
which the game builds font tiles 4096 + 96 id + (c - 32) when the ART
lacks them. Layout measured on the five shareware fonts (no spec covers
it): byte 6 is 2 (the GUI fonts' 0); u16 at 8 the pixel bytes after the
glyph table; byte 0x0F the baseline b; the 256 glyph records at 0x20 as
in the GUI fonts (u32 offset, u8 w, u8 h, u8 advance, i8 top relative to
the baseline); the pixels at 0x820 are palette indices, one byte each,
column-major (pixel (x, y) at offset + x h + y), 255 transparent, offsets
the running sum of w h. Tile of glyph c (the game's rule): max(w,
advance) wide, max(b + top + h, 1) high, filled with 255, the glyph at
column 0, row b + top."""
from dataclasses import dataclass

import numpy as np

from ..strict import Cursor, need

FONT_TILE_BASE, FONT_TILES = 4096, 96       # font n: tiles 4096 + 96 n + (c - 32), c = 32..127


@dataclass(frozen=True, eq=False)
class Bitmap:
    type: int
    transparent: int
    pixels: np.ndarray   # (height, width) palette indices, row-major
    unknown: tuple       # header words at 8 and 10, and the trailing byte


def parse_qbm(data, label="qbm"):
    c = Cursor(data, label)
    kind, transparent, width, height, row_bytes, u8, u10 = c.unpack("BBHHHHH")
    c.need(row_bytes == width, "bytes per row differs from the width")
    pixels = np.frombuffer(bytes(c.take(row_bytes * height)), np.uint8).reshape(height, width)
    tail = c.u8()
    c.end()
    return Bitmap(kind, transparent, pixels, (u8, u10, tail))


@dataclass(frozen=True, eq=False)
class Font:
    baseline: int
    glyphs: dict         # code -> (pixels[h, w] of 0/1, advance, top)
    unknown: bytes       # header bytes 0x10-0x13


def parse_qfn(data, label="qfn"):
    c = Cursor(data, label)
    c.need(bytes(c.take(4)) == b"FNT\x1a", "signature is not FNT\\x1a")
    c.need(bytes(c.take(4)) == b"\x00\x01\x00\x00", "version is not 00 01")
    pixel_bytes = c.u16()
    c.need(not any(c.take(5)), "header bytes 0x0a-0x0e are not zero")
    baseline = c.u8()
    unknown = bytes(c.take(4))
    c.need(not any(c.take(12)), "header bytes 0x14-0x1f are not zero")
    records = [c.unpack("IBBBb") for _ in range(256)]
    pixels = bytes(c.take(pixel_bytes))
    c.end()
    glyphs, pos = {}, 0
    for code, (offset, w, h, advance, top) in enumerate(records):
        if w * h == 0:
            c.need(offset == 0 or offset == pos, f"empty glyph {code} has a stray offset")
            glyphs[code] = (np.zeros((0, 0), np.uint8), advance, top)
            continue
        col = (h + 7) // 8
        c.need(offset == pos, f"glyph {code} is not at the running pixel offset")
        raw = np.frombuffer(pixels[pos:pos + w * col], np.uint8).reshape(w, col)
        c.need(raw.size == w * col, f"glyph {code} runs past the pixel area")
        bits = np.unpackbits(raw, axis=1, bitorder="little")[:, :h].T   # LSB = top row; columns stored first
        glyphs[code] = (bits.copy(), advance, top)
        pos += w * col
    c.need(pos == pixel_bytes, "glyphs do not cover the pixel area exactly")
    return Font(baseline, glyphs, unknown)


def colour_font_tiles(data, label="qfn"):
    """{glyph index c - 32: pixels[h, w]} for c = 32..127 of a colour QFN."""
    c = Cursor(data, label)
    c.need(bytes(c.take(4)) == b"FNT\x1a", "signature is not FNT\\x1a")
    c.need(bytes(c.take(4)) == b"\x00\x01\x02\x00", "version is not 00 01, type 2")
    pixel_bytes = c.u16()
    c.take(5)     # 0x0a..0x0e: 0, first and last character, 0 (measured, unused)
    baseline = c.u8()
    c.take(4)     # 0x10..0x13: 0xff, space, cell width and height (measured, unused)
    c.need(not any(c.take(12)), "header bytes 0x14-0x1f are not zero")
    records = [c.unpack("IBBBb") for _ in range(256)]
    pixels = bytes(c.take(pixel_bytes))
    c.end()
    out, pos = {}, 0
    for code, (offset, w, h, advance, top) in enumerate(records):
        if w * h:
            c.need(offset == pos, f"glyph {code} is not at the running pixel offset")
            pos += w * h
        if not 32 <= code < 32 + FONT_TILES or not (w * h or advance):
            continue
        row = baseline + top
        c.need(row >= 0, f"glyph {code} starts above its tile")
        tile = np.full((max(row + h, 1), max(w, advance)), 255, np.uint8)
        if w * h:
            tile[row:row + h, :w] = np.frombuffer(pixels[offset:offset + w * h], np.uint8).reshape(w, h).T
        tile.setflags(write=False)
        out[code - 32] = tile
    c.need(pos == pixel_bytes, "glyphs do not cover the pixel area exactly")
    return out


def font_tiles(archive):
    """{tile number: pixels} of every colour QFN of BLOOD.RFF (font id n:
    tiles FONT_TILE_BASE + 96 n + glyph)."""
    out = {}
    for e in archive.of_type("QFN"):
        need(e.has_id and 0 <= e.id < 5, "QFN font id outside 0..4", e.name, e.id)
        for glyph, pixels in colour_font_tiles(archive.body(e), f"QFN {e.name}").items():
            out[FONT_TILE_BASE + FONT_TILES * e.id + glyph] = pixels
    return out
