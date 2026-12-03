# SPDX-License-Identifier: MIT
"""Tile format stage of the cook (docs/architecture.md section 5 "Tiles",
D12): fit every candidate RDP encoding to an 8-bit paletted tile, measure
its error, and choose the cheapest one within a limit.

Candidates
  I4, I8          opaque tiles: intensity drawn through a two-colour ramp
  IA4, IA8        tiles with transparent texels: 3 or 4 bits of intensity
                  plus alpha from source index 255
  CI4, CI8        RGBA5551 palettes; a transparent texel is a palette entry
                  with alpha 0. Each comes in two storage variants: a
                  palette of the tile's own ("kmeans", "palette"), or
                  entries that are source palette indices so that every
                  lookup is one global 256-entry palette ("index", "raw")

A ramp is colour = lo + (hi - lo) * I in the colour combiner (rdp.ramp8).
Two ramp variants are fitted: "ramp2" (free lo and hi) and "ramp1" (lo is
black, so the tile can be drawn as texel * vertex colour in one cycle).

An encoding is a function of the source palette index only (no dither), so
all fitting works on the tile's index histogram. A palette swap (PLU) reuses
the tile's texels: it refits only the ramp colours or the palette, or, for
"index" and "raw", reads the swap's own global palette.

Error: CIE76 distance (colour.py) between the source colour and the 5-bit
colour the RDP shows, over the opaque pixels of the tile: mean, 95th and
99th percentile and maximum. The tile's error is tile_error(stats).
"""
from dataclasses import dataclass, field

import numpy as np

from . import colour, rdp

TRANSPARENT = 255
RAMP_ITERATIONS = 8
KMEANS_ITERATIONS = 24
# tile_error = max(mean, p95 / P95_RATIO, p99 / P99_RATIO)
P95_RATIO = 2.0
P99_RATIO = 3.0


def _aim(rgb):
    """8-bit combiner value to aim at for a source colour. The framebuffer
    keeps the top 5 bits (truncation) and shows them replicated, so the
    nearest shown colour to c is round(c * 31 / 255): aim at 8 times that,
    plus half a step."""
    return np.asarray(rgb, np.float64) * (248.0 / 255.0) + 4.0


def tile_error(stats):
    """One number per (tile, encoding): the mean error, unless the 95th
    percentile exceeds twice or the 99th three times that."""
    mean, p95, p99, _ = stats
    return max(mean, p95 / P95_RATIO, p99 / P99_RATIO)


class Lookup:
    """Displayed colour of every source index under one palette swap."""

    def __init__(self, rgb):
        self.rgb = np.asarray(rgb, np.uint8).reshape(256, 3)
        self.lab = colour.srgb_to_lab(self.rgb)
        self.rgb5 = colour.to5(self.rgb)                                  # as an RGBA5551 palette entry
        self.shown_lab = colour.srgb_to_lab(colour.from5(self.rgb5))     # and as the RDP shows that entry


# What a variant stores besides texels (Fit.side_bytes):
#   ramp2, ramp1  two RGB8 ramp colours per lookup (ramp1: lo is black)
#   kmeans        CI4 with a free 16-entry RGBA5551 palette per lookup
#   index         CI4 whose 16 entries are source palette indices: one 16-byte map, any lookup is
#                 16 reads of a global 256-entry palette
#   palette       CI8 with the tile's own colours renumbered: an RGBA5551 palette per lookup
#   raw           CI8 holding the source indices unchanged: nothing, the palette is global
OWN_PALETTES = frozenset(("ramp2", "ramp1", "kmeans", "palette"))
GLOBAL_PALETTE = frozenset(("ramp2", "ramp1", "index", "raw"))


@dataclass(eq=False)
class Fit:
    fmt: str
    variant: str                  # ramp2, ramp1, kmeans, index, palette, raw
    codes: np.ndarray             # (256,) texel code of each source index
    entries: int                  # palette entries stored (CI), else 0
    alpha: bool = False           # the tile has transparent texels
    clear: int = 0                # CI: the texel code of a transparent texel
    sources: np.ndarray = None    # index: source palette index of each of the 16 entries
    params: dict = field(default_factory=dict)   # lookup -> (lo, hi) or palette[entries, 3] of 5-bit values
    stats: dict = field(default_factory=dict)    # lookup -> (mean, p95, p99, max)

    def error(self, lookups=(0,)):
        return max(tile_error(self.stats[k]) for k in lookups)

    def side_bytes(self, lookups=1):
        """Cart bytes besides texels when the tile is stored for that many lookups."""
        return {"ramp2": 8 * lookups, "ramp1": 8 * lookups, "kmeans": 32 * lookups, "index": 16,
                "palette": 2 * self.entries * lookups, "raw": 0}[self.variant]

    def shown(self, lookup):
        """(256, 3) uint8: colour displayed for each source index."""
        if rdp.FORMATS[self.fmt].indexed:
            return colour.from5(self.params[lookup])[self.codes]
        lo, hi = self.params[lookup]
        return colour.from5(rdp.framebuffer5(rdp.ramp8(lo, hi, rdp.intensity8(self.fmt))))[self.codes]


def _ramp_colours(fmt, lo, hi):
    shown = colour.from5(rdp.framebuffer5(rdp.ramp8(lo, hi, rdp.intensity8(fmt))))
    return shown, colour.srgb_to_lab(shown)


def _ramp_solve(target, w, t, black):
    """Least-squares ramp ends for fixed intensities t (RGB space)."""
    if black:
        sbb = float(np.sum(w * t * t))
        hi = (w * t) @ target / sbb if sbb > 0 else np.zeros(3)
        lo = np.zeros(3)
    else:
        a = 1.0 - t
        saa, sab, sbb = float(np.sum(w * a * a)), float(np.sum(w * a * t)), float(np.sum(w * t * t))
        det = saa * sbb - sab * sab
        if det <= 1e-9 * max(saa * sbb, 1e-30):
            lo = hi = w @ target / w.sum()            # one level in use: a flat colour
        else:
            ra, rb = (w * a) @ target, (w * t) @ target
            lo, hi = (sbb * ra - sab * rb) / det, (saa * rb - sab * ra) / det
    return np.clip(np.rint(lo), 0, 255).astype(np.int32), np.clip(np.rint(hi), 0, 255).astype(np.int32)


def _ramp_fit(fmt, rgbs, labs, w, black):
    """([(lo, hi) per lookup], level of each colour): alternate nearest-level
    assignment (CIELAB, summed over the lookups that share the texels) and
    least-squares ends per lookup (RGB); keep the best pass. The start is
    the principal axis of the first lookup's colours."""
    t = rdp.intensity8(fmt) / 256.0
    targets = [_aim(rgb) for rgb in rgbs]
    mean = w @ targets[0] / w.sum()
    x = targets[0] - mean
    _, vectors = np.linalg.eigh((x * w[:, None]).T @ x)
    axis = vectors[:, -1]
    if axis.sum() < 0:
        axis = -axis
    along = x @ axis
    lo = np.zeros(3, np.int32) if black else np.clip(np.rint(mean + axis * along.min()), 0, 255).astype(np.int32)
    hi = np.clip(np.rint(mean + axis * along.max()), 0, 255).astype(np.int32)
    ends = [(lo, hi)]
    if len(targets) > 1:
        first = np.argmin(colour.delta_e(labs[0][:, None, :], _ramp_colours(fmt, lo, hi)[1][None, :, :]), axis=1)
        ends += [_ramp_solve(target, w, t[first], black) for target in targets[1:]]
    best = None
    for _ in range(RAMP_ITERATIONS):
        total = 0.0
        for lab, (lo, hi) in zip(labs, ends):
            total = total + np.sum((lab[:, None, :] - _ramp_colours(fmt, lo, hi)[1][None, :, :]) ** 2, axis=2)
        assign = np.argmin(total, axis=1)
        score = float(w @ total[np.arange(len(w)), assign])
        if best is not None and score >= best[0]:
            break
        best = (score, ends, assign)
        ends = [_ramp_solve(target, w, t[assign], black) for target in targets]
    return best[1], best[2]


def _kmeans(lab, w, k):
    """Weighted k-means in CIELAB, farthest-point start; returns cluster of each colour."""
    n = len(w)
    if n <= k:
        return np.arange(n)
    centres = [int(np.argmax(w))]
    d2 = np.sum((lab - lab[centres[0]]) ** 2, axis=1)
    for _ in range(k - 1):
        centres.append(int(np.argmax(d2 * w)))
        d2 = np.minimum(d2, np.sum((lab - lab[centres[-1]]) ** 2, axis=1))
    centroid = lab[centres].copy()
    assign = None
    for _ in range(KMEANS_ITERATIONS):
        new = np.argmin(np.sum((lab[:, None, :] - centroid[None, :, :]) ** 2, axis=2), axis=1)
        if assign is not None and np.array_equal(new, assign):
            break
        assign = new
        for j in range(k):
            members = assign == j
            if members.any():
                centroid[j] = w[members] @ lab[members] / w[members].sum()
    return assign


def _cluster_palette(lab, w, assign, k):
    """5-bit palette entry of each cluster: its weighted CIELAB centroid."""
    centroid = np.zeros((k, 3))
    for j in range(k):
        members = assign == j
        if members.any():
            centroid[j] = w[members] @ lab[members] / w[members].sum()
    return colour.to5(colour.lab_to_srgb(centroid))


def _medoids(labs, shown_labs, w, assign):
    """Clusters whose palette entry is one of their own colours. cost[i, m]
    is the squared error of showing colour i as colour m's palette entry,
    summed over the lookups that share the texels. Returns (cluster of each
    colour, the colour that is each cluster's entry)."""
    cost = 0.0
    for lab, shown in zip(labs, shown_labs):
        cost = cost + np.sum((lab[:, None, :] - shown[None, :, :]) ** 2, axis=2)
    heads = None
    for _ in range(KMEANS_ITERATIONS):
        new = []
        for j in np.unique(assign):
            members = np.nonzero(assign == j)[0]
            new.append(int(members[np.argmin(w[members] @ cost[np.ix_(members, members)])]))
        if heads is not None and new == heads:
            break
        heads = new
        assign = np.argmin(cost[:, heads], axis=1)
    return assign, np.array(heads)


def analyse(counts, lookups, fit_with=(0,), weights=(1.0, 0.5)):
    """Fit every applicable encoding to a tile.

    counts: (256,) pixels per source index. lookups: {id: Lookup}. The
    texels are fitted to the lookups in `fit_with` together (the palette
    swaps the tile is drawn with); every other lookup reuses those texels
    and refits only its ramp colours or palette (variants "index" and "raw"
    have nothing to refit: their palette is the lookup itself). Returns a
    list of Fit, or [] for a tile with no opaque pixel.
    """
    counts = np.asarray(counts, np.int64)
    present = np.nonzero(counts[:TRANSPARENT])[0]
    if not len(present):
        return []
    alpha = int(counts[TRANSPARENT] > 0)
    w = counts[present].astype(np.float64)
    rgbs = [lookups[key].rgb[present] for key in fit_with]
    labs = [lookups[key].lab[present] for key in fit_with]
    fits = []

    def finish(fit, assign, shown_lab_of):
        for key, look in lookups.items():
            err = colour.delta_e(look.lab[present], shown_lab_of(key, look)[assign])
            fit.stats[key] = colour.weighted_stats(err, w)
        fits.append(fit)

    for fmt in (("IA4", "IA8") if alpha else ("I4", "I8")):
        t = rdp.intensity8(fmt) / 256.0
        for black in (False, True):
            ends, assign = _ramp_fit(fmt, rgbs, labs, w, black)
            codes = np.zeros(256, np.uint8)
            codes[present] = assign
            fit = Fit(fmt, "ramp1" if black else "ramp2", codes, 0, alpha)

            def ramp_lab(key, look, fit=fit, assign=assign, fitted=dict(zip(fit_with, ends)), black=black,
                         fmt=fmt, t=t):
                fit.params[key] = fitted[key] if key in fitted else _ramp_solve(
                    _aim(look.rgb[present]), w, t[assign], black)
                return _ramp_colours(fmt, *fit.params[key])[1]

            finish(fit, assign, ramp_lab)

    k = 16 - alpha
    feature = np.concatenate(labs, axis=1)
    shown_labs = [lookups[key].shown_lab[present] for key in fit_with]
    for power in (weights if len(present) > k else weights[:1]):
        clusters = _kmeans(feature, w ** power, k)
        # settle on the palette actually shown, then let each colour take its nearest entry
        total = 0.0
        for lab in labs:
            shown = colour.srgb_to_lab(colour.from5(_cluster_palette(lab, w, clusters, k)))
            total = total + np.sum((lab[:, None, :] - shown[None, :, :]) ** 2, axis=2)
        assign = np.argmin(total, axis=1)
        codes = np.zeros(256, np.uint8)
        codes[present] = assign + alpha
        fit = Fit("CI4", "kmeans", codes, 16, alpha)

        def ci4_lab(key, look, fit=fit, assign=assign):
            pal = _cluster_palette(look.lab[present], w, assign, k)
            fit.params[key] = np.concatenate((np.zeros((alpha, 3), np.int32), pal))
            return colour.srgb_to_lab(colour.from5(pal))

        finish(fit, assign, ci4_lab)

        assign, heads = _medoids(labs, shown_labs, w, clusters)
        codes = np.zeros(256, np.uint8)
        codes[present] = assign + alpha
        sources = np.full(16, present[heads[0]], np.uint8)
        sources[alpha:alpha + len(heads)] = present[heads]
        if alpha:
            sources[0] = TRANSPARENT
        fit = Fit("CI4", "index", codes, 16, alpha, sources=sources)

        def index_lab(key, look, fit=fit, heads=heads):
            fit.params[key] = look.rgb5[fit.sources].copy()
            if alpha:
                fit.params[key][0] = 0
            return look.shown_lab[present[heads]]

        finish(fit, assign, index_lab)

    codes = np.zeros(256, np.uint8)
    codes[present] = np.arange(len(present)) + alpha
    fit = Fit("CI8", "palette", codes, len(present) + alpha, alpha)

    def ci8_lab(key, look, fit=fit):
        fit.params[key] = np.concatenate((np.zeros((alpha, 3), np.int32), look.rgb5[present]))
        return look.shown_lab[present]

    finish(fit, np.arange(len(present)), ci8_lab)
    fit = Fit("CI8", "raw", np.arange(256, dtype=np.uint8), 0, alpha, clear=TRANSPARENT)

    def raw_lab(key, look, fit=fit):
        fit.params[key] = look.rgb5
        return look.shown_lab[present]

    finish(fit, np.arange(len(present)), raw_lab)
    return fits


def choose(fits, limit, lookups=(0,), formats=rdp.ORDER, ramp_limit=None, variants=OWN_PALETTES):
    """Cheapest encoding whose error is within the limit under every given
    lookup. CI8 is exact up to the 5-bit channels, so an encoding no worse
    than CI8 is always acceptable. Among ramps, the one-cycle "ramp1" wins
    when it is within the limit. ramp_limit, when given, is a separate
    (tighter) limit for the intensity formats. variants: the storage
    designs allowed (OWN_PALETTES or GLOBAL_PALETTE)."""
    fits = [f for f in fits if f.variant in variants]
    floor = min((f.error(lookups) for f in fits if f.fmt == "CI8"), default=0.0)
    for fmt in formats:
        own = limit if rdp.FORMATS[fmt].indexed or ramp_limit is None else ramp_limit
        bar = max(own, floor + 1e-9)
        ok = [f for f in fits if f.fmt == fmt and f.error(lookups) <= bar]
        if ok:
            return min(ok, key=lambda f: (f.variant != "ramp1", f.error(lookups)))
    return min(fits, key=lambda f: f.error(lookups))


def cart_bytes(fit, width, height, overlap=0, lookups=1):
    return rdp.pad(rdp.texel_bytes(fit.fmt, width, height, overlap) + fit.side_bytes(lookups))


def encode(pixels, fit):
    """Texel codes and opacity of a tile ((h, w) each) for rdp.pack. In IA
    formats a transparent texel next to an opaque one takes that texel's
    intensity, so filtering does not bleed a foreign level across the edge."""
    pixels = np.asarray(pixels, np.uint8)
    opaque = pixels != TRANSPARENT
    codes = fit.codes[pixels]
    if rdp.FORMATS[fit.fmt].indexed:
        return codes, opaque
    codes = np.where(opaque, codes, 0)
    filled = opaque.copy()
    for dy, dx in ((0, 1), (0, -1), (1, 0), (-1, 0)):
        src = np.roll(codes, (dy, dx), (0, 1))
        ok = np.roll(opaque, (dy, dx), (0, 1))
        if dy:
            ok[0 if dy > 0 else -1, :] = False
        if dx:
            ok[:, 0 if dx > 0 else -1] = False
        take = ok & ~filled
        codes = np.where(take, src, codes)
        filled |= take
    return codes, opaque


def texels(pixels, fit):
    """The tile's cooked texel rows (bytes) in its chosen format."""
    codes, opaque = encode(pixels, fit)
    return rdp.pack(fit.fmt, codes, opaque)


def decode(fit, lookup, codes, opaque):
    """RGBA8 picture the RDP shows for packed texels under one lookup (tests, sheets)."""
    if rdp.FORMATS[fit.fmt].indexed:
        table = colour.from5(fit.params[lookup])
    else:
        lo, hi = fit.params[lookup]
        table = colour.from5(rdp.framebuffer5(rdp.ramp8(lo, hi, rdp.intensity8(fit.fmt))))
    out = np.zeros(codes.shape + (4,), np.uint8)
    out[..., :3] = table[codes]
    if rdp.FORMATS[fit.fmt].indexed:
        opaque = codes != fit.clear if fit.alpha else np.ones(codes.shape, bool)
    out[..., 3] = np.where(opaque, 255, 0)
    out[~opaque, :3] = 0
    return out


def picture(pixels, lookup):
    """RGBA8 of the source tile under one lookup."""
    pixels = np.asarray(pixels, np.uint8)
    out = np.zeros(pixels.shape + (4,), np.uint8)
    out[..., :3] = lookup.rgb[pixels]
    out[..., 3] = np.where(pixels != TRANSPARENT, 255, 0)
    out[pixels == TRANSPARENT, :3] = 0
    return out
