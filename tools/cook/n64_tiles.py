# SPDX-License-Identifier: MIT
"""Native tile store writer (docs/formats/n64-tiles.md).

Every tile number has up to two cooked versions:

  sprite   the tile at its source size, cut into pieces: full-width row
           strips that fit TMEM, every piece one cart DMA of at most 4 KiB
           straight into a tile cache slot. Drawn by sprites (and by the 2D
           layer), which do not repeat.
  surface  for tiles the maps draw on repeating surfaces (walls, masked
           walls, floors, ceilings, sky): one piece that fits TMEM in one
           load, power-of-two sides, so the RDP wraps it and a surface is
           drawn as whole polygons. The period the surface shows (width
           resampled to the next power of two, height padded to the next
           power of two with its last row) is reduced by area averaging
           (tilescale) until it fits the format's TMEM share.

Formats on the cart:

  CI8  texels are the source palette indices; drawn through one of the
       resident lookup palettes (section TPAL), so a palette swap costs
       nothing per tile. Up to 2 KiB of texels per load.
  CI4  16 entries, each a source palette index (the medoid of a cluster of
       tilefmt's CI4 fit); every piece starts with the 16-byte index map,
       and the cart builds the 16-colour palette of any swap from TPAL.
       Up to 2 KiB of texels per load.
  I4, IA4  (surface versions only) intensity drawn through a two-colour
       ramp in the combiner; the ramp ends are two source palette indices,
       so the cart takes their colours from TPAL and a palette swap costs
       nothing. No palette load; up to 4 KiB of texels per load.

A sprite version is CI4 when its error is within the limit, else CI8 (D12).
A sprite version with transparent texels carries in every piece's head the
piece's rectangle: the box of its opaque texels, one texel wider each side
(the filter's reach), within the piece's rows; the renderer draws that
rectangle instead of the whole piece (n64-tiles.md 2).
A surface version is the candidate (I4/IA4, CI4, CI8 at the largest size
each fits) with the least error measured against the full period at its
source resolution, so the reduction counts in the error.
"""
import hashlib
import pickle
import struct
from dataclasses import dataclass

import numpy as np

from . import colour, rdp, tilefmt

VERSION = 7
TEXEL_VERSION = 6        # of the cooked texels and entries (part of the cache key): version 7 added the piece rectangles
REVISION = 1             # of the cooking rules (part of the cache key, not of the format)
FMT_NONE, FMT_CI8, FMT_CI4, FMT_EMPTY, FMT_I4, FMT_IA4 = 0, 1, 2, 3, 4, 5
FMT_NAMES = {FMT_NONE: "none", FMT_CI8: "CI8", FMT_CI4: "CI4", FMT_EMPTY: "empty", FMT_I4: "I4", FMT_IA4: "IA4"}
FMT_CODES = {name: code for code, name in FMT_NAMES.items()}
EMPTY = object()         # directory entry of a stored tile with no opaque texel
FLAG_MASKED = 1          # the tile has transparent texels (source index 255)
FLAG_WRAPS = 2           # a surface version: one piece, power-of-two sides
FLAG_SECOND = 4          # the tile has a second entry (its surface version) in the second table
FLAG_POINT = 8           # drawn point sampled: no one colour its transparent texels take hides them under the filter
PIECE_BYTES = 4096       # one DMA
HEAD = 16                # bytes before a piece's rows: CI4 index map; CI8 with transparent texels, their colour
RECT_HEAD = 32           # CI4 sprite version with transparent texels: index map, rectangle, 8 bytes 0
RECT = struct.Struct(">4H")   # a piece's rectangle: x0, y0, x1, y1 (cooked texels; rows of the whole tile)
RECT_AT = {FMT_CI8: 8, FMT_CI4: 16}   # its offset in the head
MARGIN = 1               # texels kept around the opaque ones: the filter mixes a texel with its neighbours
ENTRY = struct.Struct(">IHBB")
SECOND = struct.Struct(">HHIHBB")
SECOND_SKY_FIRST = 1     # second-entry row bit: the sky draws the tile's first entry (its sprite version)
SECOND_HALF = 2          # second-entry row bit, half-resolution directories only: the entry is a halved version
HALF_KEEP = 32           # half-resolution set (n64-tiles.md 6): a tile at most this wide and high keeps its size
DIR_HEADER = struct.Struct(">4sIII")
PAL_HEADER = struct.Struct(">4sIII")
ERROR_LIMIT = 4.0
TRANSPARENT = 255
RAMP_CANDIDATES = 6      # palette indices tried for each ramp end
LOST = 50.0              # error of an opaque texel the reduction makes transparent
SHIFT_WEIGHT = 2.0       # a shift of the tile's mean colour counts this much more than texel error:
                         # a large surface changing hue shows more than blur
FRINGE_LIMIT = 12.0      # of a filtered outline (_bleed); above it the tile is drawn point sampled. Chosen by
                         # eye on E1M1, E2M7, CP09 cut-outs against per-texel bleeding: from about 12 thin bright
                         # parts (candles, flames, a 1-texel red rim) show a dull rim
# Neighbours the RDP's three-texel filter mixes a texel with: the four beside it and the two on its rising diagonal.
FILTER_NEIGHBOURS = ((0, 1), (0, -1), (1, 0), (-1, 0), (1, -1), (-1, 1))
# A sky tile is a star field (n64-tiles.md 2) when it has at least STARS isolated highlights: texels of mean
# channel above STAR_BRIGHT whose 24 neighbours (5x5) average below STAR_DARK. Measured over the 112 sky tiles of
# both sets: the Cryptic Passage star sky (4037-4052) has 13 to 28, every cloud and mountain sky at most 3.
STARS, STAR_BRIGHT, STAR_DARK = 8, 40.0, 12.0


@dataclass(eq=False)
class Cooked:
    fmt: int
    flags: int
    width: int           # cooked size
    height: int
    src_width: int
    src_height: int
    average: int         # RGBA5551 of the opaque texels, lookup 0, shade 0
    pieces: list         # bytes, each a multiple of 16
    error: float
    rows: int            # rows per piece
    ramp: tuple = None   # I4/IA4: (lo, hi) source palette indices of the ramp ends
    fringe: float = 0.0  # CI with transparent texels: error of the filtered outline (_bleed)


def pow2_at_least(n):
    p = 1
    while p < n:
        p *= 2
    return p


def star_field(pixels, base):
    """Whether a sky tile is a star field: sparse single bright texels on a
    dark ground, which a surface version's area reduction dims to a fraction
    and the bilinear filter spreads. Such a tile keeps its sprite version
    (source size, in pieces) and is drawn point sampled, as the original
    draws its texels. base: (256, 3) palette."""
    px = np.asarray(pixels, np.uint8)
    lum = np.asarray(base, np.float64)[px].mean(axis=2)
    lum[px == TRANSPARENT] = 0.0
    padded = np.pad(lum, 2, mode="wrap")
    h, w = lum.shape
    around = sum(padded[dy:dy + h, dx:dx + w] for dy in range(5) for dx in range(5)) - lum
    return int(np.count_nonzero((lum > STAR_BRIGHT) & (around / 24.0 < STAR_DARK))) >= STARS


def is_pow2(n):
    return n > 0 and n & (n - 1) == 0


def size_code(cooked, source):
    """0: the source size; a power of two: log2(cooked size) + 1; else
    0x80 + k: the source size halved k times, rounding up (a sprite version
    stored reduced, n64-tiles.md 1)."""
    if cooked == source:
        return 0
    if is_pow2(cooked):
        return cooked.bit_length()
    size = source
    for k in range(1, 8):
        size = max(1, (size + 1) // 2)
        if size == cooked:
            return 0x80 + k
    raise ValueError(f"cooked size {cooked} of source size {source} has no code")


def piece_rows(fmt, width, head=0):
    """Rows per piece: the texels fit the TMEM half a palette format may use
    and the piece (head + texels) is one DMA."""
    name = FMT_NAMES[fmt]
    pitch = rdp.pitch(name, width)
    rows = min(rdp.FORMATS[name].tmem, PIECE_BYTES - head) // pitch
    if rows < 1:
        raise ValueError(f"a {width}-texel {name} row does not fit one piece")
    return rows


def _column_errors(err):
    """tilefmt.tile_error of every column of err (rows equally weighted), as
    colour.weighted_stats picks its percentiles."""
    n = len(err)
    e = np.sort(err, axis=0)

    def pick(q):
        return e[min(n - 1, int(np.searchsorted(np.arange(1, n + 1), q * n - 1e-9)))]

    return np.maximum(e.mean(axis=0), np.maximum(pick(0.95) / tilefmt.P95_RATIO, pick(0.99) / tilefmt.P99_RATIO))


def _bleed(opaque, shown, looks, pals, wrap):
    """(source index, error): the one colour the transparent texels of a CI
    tile take, which the RDP's filter mixes into the outline (n64-tiles.md
    3). opaque: (h, w) of the cooked texels; shown: {pal: (h, w, 3) CIELAB
    of every texel as drawn}; wrap: a surface version, whose neighbours wrap
    around. The filter mixes a texel with FILTER_NEIGHBOURS and the alpha
    compare keeps pixels at least half opaque, so a transparent texel next
    to opaque ones gives the outline at most half of its colour; the colour
    it should give is the mean of those neighbours. The error is
    tilefmt.tile_error of half the CIE76 distance over those texels, under
    the worst lookup; the index is the one with the least error."""
    h, w = opaque.shape
    count = np.zeros((h, w))
    total = {pal: np.zeros((h, w, 3)) for pal in pals}
    padded = np.pad(opaque, 1)
    for dy, dx in FILTER_NEIGHBOURS:
        if wrap:
            ok = np.roll(opaque, (-dy, -dx), (0, 1))
        else:
            ok = padded[1 + dy:1 + dy + h, 1 + dx:1 + dx + w]
        count += ok
        for pal in pals:
            lab = np.roll(shown[pal], (-dy, -dx), (0, 1))
            total[pal] += np.where(ok[..., None], lab, 0.0)
    edge = ~opaque & (count > 0)
    if not edge.any():
        return 0, 0.0
    worst = None
    for pal in pals:
        wanted = total[pal][edge] / count[edge][:, None]
        err = _column_errors(colour.delta_e(wanted[:, None, :], looks[pal].shown_lab[None, :TRANSPARENT, :]) / 2)
        worst = err if worst is None else np.maximum(worst, err)
    best = int(np.argmin(worst))
    return best, float(worst[best])


def _medoids(fit, present, w, look):
    """Source index per CI4 entry: the member of each cluster that is
    closest (weighted CIELAB) to the others. Entry 0 is 255 when the tile
    has transparent texels (code 0), until _transparent gives it their
    colour."""
    index_map = np.zeros(16, np.uint8)
    codes = fit.codes[present]
    first = None
    for code in range(16):
        members = np.nonzero(codes == code)[0]
        if not len(members):
            continue
        lab = look.lab[present[members]]
        cost = (np.sum((lab[:, None, :] - lab[None, :, :]) ** 2, axis=2) * w[members][:, None]).sum(axis=0)
        index_map[code] = present[members[int(np.argmin(cost))]]
        if first is None:
            first = index_map[code]
    for code in range(16):
        if not np.any(codes == code):
            index_map[code] = first
    if fit.alpha:
        index_map[0] = TRANSPARENT
    return index_map


def _shown(look, indices):
    return colour.srgb_to_lab(colour.from5(colour.to5(look.rgb[indices])))


def _transparent(fmt, index_map, texels, looks, pals, wrap):
    """(head, flags, fringe error) of a CI tile with transparent texels
    (CI4: code 0; CI8: index 255). The head names the colour they take
    under the filter (_bleed): CI4, entry 0 of the index map; CI8, the
    head's first byte. FLAG_POINT when that colour leaves a fringe above
    FRINGE_LIMIT."""
    drawn = index_map[texels] if fmt == FMT_CI4 else texels
    opaque = texels != (0 if fmt == FMT_CI4 else TRANSPARENT)
    bleed, fringe = _bleed(opaque, {pal: looks[pal].shown_lab[drawn] for pal in pals}, looks, pals, wrap)
    if fmt == FMT_CI4:
        index_map = index_map.copy()
        index_map[0] = bleed
        head = index_map.tobytes()
    else:
        head = bytes((bleed,)) + bytes(HEAD - 1)
    return head, FLAG_MASKED | (FLAG_POINT if fringe > FRINGE_LIMIT else 0), fringe


def piece_rects(opaque, rows):
    """RECT bytes of each piece of `rows` rows of a sprite version whose
    opaque texels are `opaque` (h, w): the box of the piece's opaque texels
    widened by MARGIN, clipped to the tile's columns and the piece's rows;
    all zero for a piece with none (it draws nothing). Outside the box every
    texel the filter reads for a pixel is transparent, so the pixels it
    leaves out are pixels the alpha compare drops."""
    h, w = opaque.shape
    out = []
    for top in range(0, h, rows):
        bottom = min(h, top + rows)
        ys, xs = np.nonzero(opaque[top:bottom])
        if not len(ys):
            out.append(RECT.pack(0, 0, 0, 0))
            continue
        out.append(RECT.pack(max(0, int(xs.min()) - MARGIN), max(top, top + int(ys.min()) - MARGIN),
                             min(w, int(xs.max()) + 1 + MARGIN), min(bottom, top + int(ys.max()) + 1 + MARGIN)))
    return out


def _ci4(pixels, present, weight, looks, pals, error_of):
    """(error, codes image, index map) of the best CI4 fit, or None."""
    counts = np.bincount(pixels.ravel(), minlength=256)
    fits = tilefmt.analyse(counts, {pal: looks[pal] for pal in pals}, fit_with=(0,))
    best = None
    for fit in fits:
        if fit.fmt != "CI4":
            continue
        index_map = _medoids(fit, present, weight, looks[0])
        err = error_of(index_map[fit.codes[present]])
        if best is None or err < best[0]:
            best = (err, fit, index_map)
    if best is None:
        return None
    return best[0], best[1].codes[pixels], best[2]


def _histogram(pixels, looks):
    counts = np.bincount(pixels.ravel(), minlength=256)
    present = np.nonzero(counts[:TRANSPARENT])[0]
    weight = counts[present].astype(np.float64)
    if not len(present):
        return counts, present, weight, 0
    mean = weight @ looks[0].rgb[present].astype(np.float64) / weight.sum()
    return counts, present, weight, int(colour.rgba5551(colour.to5(mean)))


def cook_tile(pixels, looks, pals=(0,), limit=ERROR_LIMIT):
    """The sprite version. pixels: (h, w) source indices. looks: {pal:
    tilefmt.Lookup}. pals: the palette swaps the tile is known to be drawn
    with (0 always judged). Returns Cooked, or None for a tile with no
    opaque texel."""
    pixels = np.asarray(pixels, np.uint8)
    h, w = pixels.shape
    counts, present, weight, average = _histogram(pixels, looks)
    if not len(present):
        return None
    pals = tuple(sorted(set(pals) | {0}))
    masked = bool(counts[TRANSPARENT])

    def error_of(shown_index):
        worst = 0.0
        for pal in pals:
            err = colour.delta_e(looks[pal].lab[present], _shown(looks[pal], shown_index))
            worst = max(worst, tilefmt.tile_error(colour.weighted_stats(err, weight)))
        return worst

    floor = error_of(present)                       # CI8: only the 5-bit channels
    fmt, texels, head, error, index_map = FMT_CI8, pixels, b"", floor, None
    if len(present) > 1 or masked:
        best = _ci4(pixels, present, weight, looks, pals, error_of)
        if best and best[0] <= max(limit, floor + 1e-9):
            error, texels, index_map = best
            fmt, head = FMT_CI4, index_map.tobytes()
    else:
        # one colour: a CI4 tile with that single entry
        index_map = np.full(16, present[0], np.uint8)
        fmt, texels, head = FMT_CI4, np.zeros_like(pixels), index_map.tobytes()
    flags, fringe = 0, 0.0
    if masked:
        head, flags, fringe = _transparent(fmt, index_map, texels, looks, pals, False)
    heads = [head] * -(-h // piece_rows(fmt, w, len(head)))
    if masked:
        # the piece's rectangle after the index map (CI4) or in the CI8 head's free bytes
        size = RECT_HEAD if fmt == FMT_CI4 else HEAD
        at = RECT_AT[fmt]
        heads = [(head[:at] + rect + bytes(size))[:size]
                 for rect in piece_rects(texels != (0 if fmt == FMT_CI4 else TRANSPARENT), piece_rows(fmt, w, size))]
    rows = piece_rows(fmt, w, len(heads[0]))
    pieces = []
    for k, top in enumerate(range(0, h, rows)):
        body = heads[k] + rdp.pack(FMT_NAMES[fmt], texels[top:top + rows])
        pieces.append(body + bytes(-len(body) % 16))
        assert len(pieces[-1]) <= PIECE_BYTES
    return Cooked(fmt, flags, w, h, w, h, average, pieces, error, rows, fringe=fringe)


def surface_period(pixels):
    """What a repeating surface shows over one period of the tile: the width
    resampled to the next power of two (nearest texel; the renderer scales u
    by cooked / source width), the height padded to the next power of two
    with the last row (rows past the picture show its last row; the renderer
    scales v by cooked height / P(tilesizy))."""
    pixels = np.asarray(pixels, np.uint8)
    h, w = pixels.shape
    wide, high = pow2_at_least(w), pow2_at_least(h)
    if wide != w:
        pixels = pixels[:, (np.arange(wide) * w) // wide]
    if high != h:
        pixels = np.concatenate([pixels, np.repeat(pixels[-1:], high - h, axis=0)])
    return pixels


def surface_size(name, width, height):
    """Largest power-of-two size within width x height whose texels fit the
    format's share of TMEM in one load; of equal texel counts, the one
    reduced least in its more reduced direction."""
    best = None
    w = width
    while w >= 1:
        h = height
        while h >= 1 and rdp.pitch(name, w) * h > rdp.FORMATS[name].tmem:
            h //= 2
        if h >= 1:
            key = (w * h, -max(width // w, height // h))
            if best is None or key > best[0]:
                best = (key, w, h)
        w //= 2
    return best[1], best[2]


def _ramp(name, counts, looks, pals):
    """(error over the tile's colours, lo, hi, code of each source index):
    a two-colour ramp whose ends are source palette indices, so any lookup
    gives its colours. tilefmt's free fit under lookup 0 picks the
    neighbourhood; every pair of the nearest indices is tried."""
    present = np.nonzero(counts[:TRANSPARENT])[0]
    w = counts[present].astype(np.float64)
    base = looks[0]
    ends, _ = tilefmt._ramp_fit(name, [base.rgb[present]], [base.lab[present]], w, False)
    shown8 = colour.from5(base.rgb5[:TRANSPARENT]).astype(np.float64)
    levels = rdp.intensity8(name)

    def near(c):
        return np.argsort(np.sum((shown8 - np.asarray(c, np.float64)) ** 2, axis=1))[:RAMP_CANDIDATES]

    best = None
    for lo in near(ends[0][0]):
        for hi in near(ends[0][1]):
            total, shown = 0.0, []
            for pal in pals:
                look = looks[pal]
                ramp = colour.from5(rdp.framebuffer5(rdp.ramp8(colour.from5(look.rgb5[lo]).astype(np.int32),
                                                               colour.from5(look.rgb5[hi]).astype(np.int32), levels)))
                lab = colour.srgb_to_lab(ramp)
                total = total + np.sum((look.lab[present][:, None, :] - lab[None, :, :]) ** 2, axis=2)
                shown.append(lab)
            code = np.argmin(total, axis=1)
            err = max(tilefmt.tile_error(colour.weighted_stats(colour.delta_e(looks[pal].lab[present], lab[code]), w))
                      + SHIFT_WEIGHT * float(colour.delta_e(w @ looks[pal].lab[present], w @ lab[code]) / w.sum())
                      for pal, lab in zip(pals, shown))
            if best is None or err < best[0]:
                codes = np.zeros(256, np.uint8)
                codes[present] = code
                best = (err, int(lo), int(hi), codes)
    return best


def _period_error(period, small, shown_lab, looks, pals):
    """Error of drawing `small` (texel colours shown_lab[pal]: (h, w, 3);
    NaN where transparent) over the period at its full size, point sampled:
    CIE76 per opaque texel of the period, LOST where it became transparent,
    plus SHIFT_WEIGHT times the CIE76 shift of the mean colour."""
    high, wide = period.shape
    h, w = small.shape
    rows, cols = (np.arange(high) * h) // high, (np.arange(wide) * w) // wide
    opaque = period != TRANSPARENT
    worst = 0.0
    for pal in pals:
        up = shown_lab[pal][rows][:, cols][opaque]
        err = colour.delta_e(looks[pal].lab[period[opaque]], np.nan_to_num(up))
        err = np.where(np.isnan(up[:, 0]), LOST, err)
        kept = ~np.isnan(up[:, 0])
        shift = float(colour.delta_e(looks[pal].lab[period[opaque]][kept].mean(axis=0), up[kept].mean(axis=0))) if kept.any() else LOST
        worst = max(worst, tilefmt.tile_error(colour.weighted_stats(err, np.ones(len(err)))) + SHIFT_WEIGHT * shift)
    return worst


def cook_surface(pixels, looks, pals=(0,), intensity=True):
    """The surface version: Cooked with FLAG_WRAPS and one piece, or None for
    a tile with no opaque texel. intensity=False leaves out I4/IA4 (the
    cart measurement of their cost against CI4)."""
    from . import tilescale
    source = np.asarray(pixels, np.uint8)
    src_h, src_w = source.shape
    counts, present, weight, average = _histogram(source, looks)
    if not len(present):
        return None
    pals = tuple(sorted(set(pals) | {0}))
    masked = bool(counts[TRANSPARENT])
    period = surface_period(source)
    high, wide = period.shape
    candidates = []
    for name in (("IA4" if masked else "I4"),) * intensity + ("CI4", "CI8"):
        w, h = surface_size(name, wide, high)
        small = period if (w, h) == (wide, high) else tilescale.resample(period, looks[0], w, h)
        scounts, spresent, sweight, _ = _histogram(small, looks)
        if not len(spresent):
            continue
        clear = small == TRANSPARENT
        shown, head, ramp, index_map = {}, b"", None, None
        flags, fringe = FLAG_WRAPS | (FLAG_MASKED if clear.any() else 0), 0.0
        if name == "CI8":
            texels = small
            for pal in pals:
                shown[pal] = looks[pal].shown_lab[small]
        elif name == "CI4":
            def error_of(shown_index, spresent=spresent, sweight=sweight):
                worst = 0.0
                for pal in pals:
                    err = colour.delta_e(looks[pal].lab[spresent], _shown(looks[pal], shown_index))
                    worst = max(worst, tilefmt.tile_error(colour.weighted_stats(err, sweight)))
                return worst
            if len(spresent) > 1 or clear.any():
                best = _ci4(small, spresent, sweight, looks, pals, error_of)
                if best is None:
                    continue
                _, texels, index_map = best
            else:
                index_map = np.full(16, spresent[0], np.uint8)
                texels = np.zeros_like(small)
            head = index_map.tobytes()
            for pal in pals:
                shown[pal] = looks[pal].shown_lab[index_map[texels]]
        else:
            _, lo, hi, codes = _ramp(name, scounts, looks, pals)
            fit = tilefmt.Fit(name, "ramp2", codes, 0, bool(clear.any()))
            texels = None
            packed = tilefmt.texels(small, fit)
            levels = rdp.intensity8(name)
            for pal in pals:
                look = looks[pal]
                ramp8 = rdp.ramp8(colour.from5(look.rgb5[lo]).astype(np.int32), colour.from5(look.rgb5[hi]).astype(np.int32),
                                  levels)
                shown[pal] = colour.srgb_to_lab(colour.from5(rdp.framebuffer5(ramp8)))[codes[small]]
            ramp = (lo, hi)
        if texels is not None and clear.any():
            head, extra, fringe = _transparent(FMT_CODES[name], index_map, texels, looks, pals, True)
            flags |= extra
        for pal in pals:
            shown[pal] = np.where(clear[..., None], np.nan, shown[pal])
        error = _period_error(period, small, shown, looks, pals)
        body = head + (packed if texels is None else rdp.pack(name, texels))
        body += bytes(-len(body) % 16)
        assert len(body) <= PIECE_BYTES
        candidates.append((error, len(candidates), FMT_CODES[name], w, h, body, ramp, flags, fringe))
    error, _, fmt, w, h, body, ramp, flags, fringe = min(candidates, key=lambda c: (round(c[0], 2), c[1]))
    return Cooked(fmt, flags, w, h, src_w, src_h, average, [body], error, h, ramp, fringe)


def tile_key(pixels, pals, limit, surface):
    """surface: 0 sprite version, 1 surface version, 2 surface version without intensity formats."""
    h = hashlib.sha256()
    h.update(struct.pack("<IIHHddB", TEXEL_VERSION, REVISION, pixels.shape[1], pixels.shape[0], limit, FRINGE_LIMIT, surface))
    h.update(bytes(sorted(set(pals) | {0})))
    h.update(np.ascontiguousarray(pixels).tobytes())
    return h.hexdigest()


class Store:
    """Accumulates cooked tiles; identical tiles share their pieces."""

    def __init__(self, looks, limit=ERROR_LIMIT, cache=None, intensity=True):
        self.looks = looks
        self.limit = limit
        self.intensity = intensity    # surface versions may be I4/IA4
        self.cache = cache            # directory for per-tile results, or None
        self.blob = bytearray()
        self.offsets = {}             # tile key -> (offset, Cooked)
        self.stats = {"tiles": 0, "shared": 0, "pieces": 0, "CI8": 0, "CI4": 0, "I4": 0, "IA4": 0, "empty": 0,
                      "surfaces": 0, "worst_error": 0.0}

    def _cook(self, key, pixels, pals, surface):
        path = self.cache / key[:2] / key if self.cache else None
        if path and path.is_file():
            return pickle.loads(path.read_bytes())
        if surface:
            cooked = cook_surface(pixels, self.looks, pals, self.intensity)
        else:
            cooked = cook_tile(pixels, self.looks, pals, self.limit)
        if path:
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(pickle.dumps(cooked))
        return cooked

    def add(self, pixels, pals=(0,), surface=False):
        """The sprite version, or with surface the surface version: (offset,
        Cooked), or None for a tile that draws nothing."""
        key = tile_key(np.asarray(pixels, np.uint8), pals, self.limit, (2 - self.intensity) if surface else 0)
        if key in self.offsets:
            self.stats["shared"] += 1
            return self.offsets[key]
        cooked = self._cook(key, pixels, pals, surface)
        if cooked is None:
            self.stats["empty"] += 1
            self.offsets[key] = None
            return None
        offset = len(self.blob)
        for piece in cooked.pieces:
            self.blob += piece
        self.stats["tiles"] += 1
        self.stats["surfaces"] += bool(surface)
        self.stats["pieces"] += len(cooked.pieces)
        self.stats[FMT_NAMES[cooked.fmt]] += 1
        if not surface:
            self.stats["worst_error"] = max(self.stats["worst_error"], cooked.error)
        self.offsets[key] = (offset, cooked)
        return self.offsets[key]

    def probe(self, pixels, pals=(0,), surface=False):
        """A version's Cooked (through the cache) without adding it to the
        store, or None."""
        key = tile_key(np.asarray(pixels, np.uint8), pals, self.limit, (2 - self.intensity) if surface else 0)
        return self._cook(key, pixels, pals, surface)

    def texels(self):
        return bytes(self.blob) or bytes(16)


def _entry(item, flags=0):
    """word, the 16-bit field (CI: average colour; I4/IA4: ramp ends), size codes."""
    offset, c = item
    assert offset % 16 == 0 and offset // 16 < 1 << 24
    middle = c.ramp[0] << 8 | c.ramp[1] if c.ramp else c.average
    return (c.fmt << 28 | (c.flags | flags) << 24 | offset // 16, middle,
            size_code(c.width, c.src_width), size_code(c.height, c.src_height))


def directory(count, entries, store_bytes, seconds=None, point=(), sky_first=(), halved=None):
    """entries: {tile number: (offset, Cooked) or EMPTY}, each tile's first
    version (its sprite version when it has one). seconds: {tile number:
    (offset, Cooked)}, the surface version of a tile that also has a sprite
    version. point: tile numbers drawn point sampled besides those cooked
    so (the frames of an animation one of whose frames is). The TDIR
    section. sky_first: tiles with a second entry whose sky draws the first
    entry (a large sky tile at source size, n64-tiles.md 2). halved: a
    half-resolution directory (n64-tiles.md 6): (tile numbers whose first
    entry, tile numbers whose second entry is a halved version); their
    second rows set SECOND_HALF and the HALF bitmap follows the table."""
    seconds = seconds or {}
    half_first, half_second = halved if halved is not None else ((), ())
    out = bytearray(DIR_HEADER.pack(b"B64T", VERSION, count, store_bytes))
    for num in range(count):
        item = entries.get(num)
        if item is None:
            out += ENTRY.pack(0, 0, 0, 0)
            continue
        if item is EMPTY:
            out += ENTRY.pack(FMT_EMPTY << 28, 0, 0, 0)
            continue
        out += ENTRY.pack(*_entry(item, (FLAG_SECOND if num in seconds else 0) | (FLAG_POINT if num in point else 0)))
    out += struct.pack(">II", len(seconds), 0)
    for num in sorted(seconds):
        assert entries.get(num) not in (None, EMPTY), num
        out += SECOND.pack(num, (SECOND_SKY_FIRST if num in sky_first else 0) | (SECOND_HALF if num in half_second else 0),
                           *_entry(seconds[num], FLAG_POINT if num in point else 0))
    if halved is not None:
        bits = bytearray((count + 7) // 8)
        for num in half_first:
            bits[num >> 3] |= 1 << (num & 7)
        out += bits
    return bytes(out) + bytes(-len(out) % 16)


def metadata(count, tiles):
    """The TMET section: tilesiz and picanm of every tile number in the
    layouts include/b64/build.h binds (vec2_16_t, picanm_t)."""
    sizes, anims = bytearray(), bytearray()
    for num in range(count):
        tile = tiles.get(num)
        if tile is None:
            sizes += bytes(4)
            anims += bytes(5)
            continue
        a = tile.anim
        sizes += struct.pack(">hh", tile.width, tile.height)
        anims += struct.pack(">BbbBB", a.num, a.xofs, a.yofs, a.speed | a.type << 6, a.raw >> 28)
    head = struct.pack(">4sIII", b"B64I", VERSION, count, 0)
    sizes += bytes(-len(sizes) % 16)
    out = head + bytes(sizes) + bytes(anims)
    return out + bytes(-len(out) % 16)


def brightness(colours, pal, weights):
    """(64, 3) uint8: the vertex colour of each shade level of lookup `pal`
    (n64-tiles.md 3). Per channel, the mean colour of row s over the source
    indices weighted by how often the stored tiles use them, relative to
    row 0 (the TLUT's colours), times 248: the dithered 5-bit frame buffer
    shows a combiner output v as v * 255 / 248."""
    rows = np.asarray(colours.lookups[pal])
    w = np.asarray(weights, np.float64).copy()
    w[TRANSPARENT] = 0.0
    if w.sum() <= 0:
        w[:TRANSPARENT] = 1.0
    base = colours.base.astype(np.float64)
    zero = w @ base[rows[0]]
    out = np.zeros((len(rows), 3))
    for s, row in enumerate(rows):
        out[s] = np.where(zero > 0, (w @ base[row]) / np.where(zero > 0, zero, 1.0), 1.0)
    return np.clip(np.rint(out * 248.0), 0, 255).astype(np.uint8)


# Base palettes (blood-view.md 4.1, 4.2) cooked as TLUT variants, in variant
# order. Any other base palette draws variant 0: unchanged when it equals
# palette 0 (4, INVULN1), else under a blended rectangle fitted to it
# (blood-view.md 4.4; 2, BEAST, which play does not reach).
BASE_VARIANTS = (0, 1, 3)
BASE_IDS = 16


def base_rectangle(base, target):
    """((R, G, B, A), RMS error), A 1..255: the colour C and alpha a for which
    (1 - a/255) base + a/255 C is nearest `target` (least squares over
    entries 0..254, C clamped to 0..255)."""
    b = np.asarray(base[:TRANSPARENT], np.float64)
    t = np.asarray(target[:TRANSPARENT], np.float64)
    best = None
    for a in range(1, 256):
        k = a / 255.0
        c = np.clip(np.rint((t - (1 - k) * b).mean(axis=0) / k), 0, 255)
        err = float(np.sqrt((((1 - k) * b + k * c - t) ** 2).mean()))
        if best is None or err < best[1]:
            best = ((int(c[0]), int(c[1]), int(c[2]), a), err)
    return best


def palettes(colours, weights, count=16, bases=BASE_VARIANTS, pal_weights=None):
    """The TPAL section (n64-tiles.md 3): per base palette id the variant it
    draws and the rectangle blended over it (alpha 0: none), per lookup the
    colour its shade table ends in and the vertex colour of each of its 64
    shade levels (brightness), then per base palette variant and lookup the
    RGBA5551 colour of every index at shade 0 (index 255: alpha 0): base
    palette[lookup row 0[index]]. weights: (256,) how often the stored
    tiles use each source index. pal_weights: {pal: (256,)} the weights of
    a lookup's brightness in place of `weights` (Shadow Warrior: the tiles
    the maps draw with that pal; n64-tiles.md 3)."""
    assert bases[0] == 0 and len(set(bases)) == len(bases) and all(0 <= b < BASE_IDS for b in bases)
    out = bytearray(PAL_HEADER.pack(b"B64P", VERSION, count, len(bases)))
    out += bytes(bases.index(b) if b in bases else 0 for b in range(BASE_IDS))
    for b in range(BASE_IDS):
        if b in bases or b not in colours.palette_ids or np.array_equal(colours.base_of(b), colours.base_of(0)):
            out += bytes(4)
        else:
            out += bytes(base_rectangle(colours.base_of(0), colours.base_of(b))[0])
    fades, tables, levels = bytearray(), bytearray(), bytearray()
    for base in bases:
        shown = colours.base_of(base)
        for pal in range(count):
            source = pal if pal in colours.lookups else 0
            words = colour.rgba5551(colour.to5(shown[colours.lookups[source][0]])).astype(">u2")
            words[TRANSPARENT] &= 0xFFFE
            tables += words.tobytes()
    for pal in range(count):
        source = pal if pal in colours.lookups else 0
        last = colours.base[colours.lookups[source][-1]].astype(np.float64)
        fades += bytes(int(v) for v in np.rint(last[:TRANSPARENT].mean(axis=0))) + b"\xff"
        rgb = brightness(colours, source, (pal_weights or {}).get(source, weights))
        assert len(rgb) == 64
        levels += np.concatenate((rgb, np.full((64, 1), 255, np.uint8)), axis=1).tobytes()
    out += fades + levels + tables
    assert len(out) == 16 + 5 * BASE_IDS + 4 * count + 256 * count + 512 * count * len(bases)
    return bytes(out)
