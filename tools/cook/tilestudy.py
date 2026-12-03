# SPDX-License-Identifier: MIT
"""Tile format study over the whole data extract (docs/formats/sizing-tiles.md).

    python3 -m tools.cook.tilestudy --out DIR [--limits 3,4,5,6,8,5/4] [--recommend 4]
                                    [--design global] [--sheets 4,5,6,8] [--jobs N]

Runs tilefmt.analyse on every tile of the Blood set and on every Cryptic
Passage tile that differs from it, under the base palette and each PLU at
shade 0, then prints for each storage design and error limit the split by
chosen format, cart bytes, palette-swap behaviour and TMEM piece counts. A
limit written P/R uses P for the palette formats and R for the intensity
ramps. --sheets writes contact sheets (source beside every encoding) for
those limits. Everything written is derived from game data: DIR must be
outside the repository.
"""
import argparse
from collections import Counter
from dataclasses import dataclass, replace
import hashlib
import json
import multiprocessing
import os
from pathlib import Path
import sys

import numpy as np

from . import DATA, rdp, tilefmt, tilescale
from .blood.source import Extract

DEFAULT_ROOT = str(DATA)
FORMATS = rdp.ORDER
INTENSITY_FIRST = ("I4", "IA4", "I8", "IA8", "CI4", "CI8")   # the architecture outline's order of preference
PIECE_BUCKETS = ((1, 1), (2, 2), (3, 4), (5, 8), (9, 16), (17, 10 ** 6))
_LOOKUPS = None
_PAIRS = True


@dataclass(frozen=True)
class Design:
    """How the tile store keeps colours (tilefmt variants)."""
    name: str
    title: str
    variants: frozenset
    ramps: int          # lookups whose ramp colours a ramp tile carries; 0 = every lookup


DESIGNS = {
    "store": Design("store", "the tile store as built: CI4 as 16 source indices and CI8 as source indices, "
                    "every lookup one resident 256-entry palette; no ramps", frozenset(("index", "raw")), 0),
    "own": Design("own", "own palettes: a CI4/CI8 palette or a ramp per tile (and per palette swap in use)",
                  tilefmt.OWN_PALETTES, 1),
    "global": Design("global", "the tile store with ramps: as \"store\", and a ramp tile carries a ramp per lookup",
                     tilefmt.GLOBAL_PALETTE, 0),
}


class Limit:
    """Error limit for the palette formats and, optionally tighter, for ramps."""

    def __init__(self, text):
        self.text = str(text)
        parts = [float(v) for v in self.text.split("/")]
        self.palette, self.ramp = parts[0], parts[-1]

    def __str__(self):
        return self.text

    def of(self, fmt):
        return self.palette if rdp.FORMATS[fmt].indexed else self.ramp


def lookups_of(extract):
    c = extract.colours()
    return {k: tilefmt.Lookup(c.shade0(k)) for k in sorted(c.lookups)}


def tile_jobs(extract):
    """(set, tile): the Blood set, then Cryptic Passage tiles that differ."""
    blood, cryptic = extract.tileset("blood"), extract.tileset("cryptic")
    jobs = [("blood", t) for t in blood]
    for t in cryptic:
        b = blood.get(t.num)
        if b is None or b.pixels.shape != t.pixels.shape or not np.array_equal(b.pixels, t.pixels):
            jobs.append(("cryptic", t))
    return jobs


def _init(root, pairs):
    global _LOOKUPS, _PAIRS
    _LOOKUPS = lookups_of(Extract(root))
    _PAIRS = pairs


def measure(job):
    name, num, pixels = job
    counts = np.bincount(pixels.ravel(), minlength=256)
    h, w = pixels.shape
    opaque = pixels != 255
    ys, xs = np.nonzero(opaque)
    bbox = (int(xs.min()), int(ys.min()), int(xs.max()) + 1, int(ys.max()) + 1) if len(xs) else (0, 0, 0, 0)
    pack = lambda fits: [dict(fmt=f.fmt, variant=f.variant, entries=f.entries,
                              stats=[[round(v, 4) for v in f.stats[k]] for k in sorted(f.stats)]) for f in fits]
    keys = sorted(_LOOKUPS)
    pairs = {str(k): pack(tilefmt.analyse(counts, {0: _LOOKUPS[0], k: _LOOKUPS[k]}, fit_with=(0, k)))
             for k in keys[1:]} if _PAIRS else {}
    return dict(set=name, num=num, w=w, h=h, alpha=bool(counts[255]), opaque=int(opaque.sum()),
                colours=int(np.count_nonzero(counts[:255])), bbox=bbox,
                sha=hashlib.sha1(f"{w}x{h}:".encode() + pixels.tobytes()).hexdigest(),
                fits=pack(tilefmt.analyse(counts, _LOOKUPS)),
                joint=pack(tilefmt.analyse(counts, _LOOKUPS, fit_with=tuple(keys))), pairs=pairs)


def fits_of(rec, which="fits", packed=None):
    """which: "fits" = texels fitted under the base palette; "joint" = texels
    fitted under every lookup together. packed: one entry of rec["pairs"]
    (stats 0 = base palette, 1 = that PLU)."""
    packed = rec[which] if packed is None else packed
    keys = range(len(packed[0]["stats"])) if packed else ()
    return [tilefmt.Fit(f["fmt"], f["variant"], None, f["entries"], rec["alpha"],
                        stats={k: tuple(f["stats"][k]) for k in keys}) for f in packed]


def one_format(fits, fmt, design, lookups=(0,)):
    """Best allowed variant of one format regardless of the limit, or None."""
    same = [f for f in fits if f.fmt == fmt and f.variant in design.variants]
    return min(same, key=lambda f: f.error(lookups)) if same else None


def split(records, limit, design, lookups=(0,), which="fits", formats=FORMATS):
    """Chosen Fit per record (None for a tile with no opaque pixel)."""
    return [tilefmt.choose(fits_of(r, which), limit.palette, lookups, formats, limit.ramp, design.variants)
            if r[which] else None for r in records]


def uniform(records, fmt, design):
    """Every tile in one format (its best variant), whatever the error."""
    return [one_format(fits_of(r), fmt, design) if r["fits"] else None for r in records]


def tile_bytes(r, f, design, overlap=0):
    return tilefmt.cart_bytes(f, r["w"], r["h"], overlap, design.ramps)


def total_bytes(records, chosen, design, overlap=0, only=None):
    return sum(tile_bytes(r, f, design, overlap) for r, f in zip(records, chosen)
               if f and (only is None or r["set"] == only))


def total_pieces(records, chosen):
    return sum(rdp.pieces(f.fmt, r["w"], r["h"]) for r, f in zip(records, chosen) if f)


def counts_text(chosen):
    count = Counter(f.fmt for f in chosen if f)
    return ", ".join(f"{fmt} {count.get(fmt, 0):,}" for fmt in FORMATS)


def mib(size):
    return size / 2 ** 20


def bucket(n):
    for i, (low, high) in enumerate(PIECE_BUCKETS):
        if low <= n <= high:
            return i


def pow2(v):
    return v & (v - 1) == 0


class Out:
    def __init__(self, path):
        self.path = Path(path)
        self.file = open(path, "w")

    def __call__(self, text=""):
        print(text)
        self.file.write(text + "\n")

    def table(self, head, rows):
        rows = [[f"{v:,}" if isinstance(v, int) else f"{v:.2f}" if isinstance(v, float) else str(v) for v in r]
                for r in rows]
        width = [max(len(str(h)), *(len(r[i]) for r in rows)) if rows else len(str(h)) for i, h in enumerate(head)]
        self("  " + "  ".join(str(h).rjust(width[i]) for i, h in enumerate(head)))
        for r in rows:
            self("  " + "  ".join(r[i].rjust(width[i]) for i in range(len(head))))


def population(out, records):
    out("\n--- population ---")
    alpha = [r for r in records if r["alpha"]]
    empty = [r for r in records if not r["fits"]]
    out(f"  tiles {len(records):,}; source pixels {sum(r['w'] * r['h'] for r in records):,}; opaque pixels "
        f"{sum(r['opaque'] for r in records):,}; tiles with transparent texels {len(alpha):,}; "
        f"with no opaque texel {len(empty):,} {[r['num'] for r in empty]}")
    share = [1 - r["opaque"] / (r["w"] * r["h"]) for r in alpha]
    edges = (0.01, 0.10, 0.50, 1.01)
    out("  tiles with transparency by transparent share: " + ", ".join(
        f"{int(lo * 100)}-{min(100, int(e * 100))}%: {sum(lo < s <= e for s in share):,}"
        for lo, e in zip((0.0,) + edges[:-1], edges)))
    rows = []
    for name, sel in (("all", records), ("no transparent texel", [r for r in records if not r["alpha"]]),
                      ("with transparent texels", alpha)):
        rows.append([name, len(sel), sum(not pow2(r["w"]) for r in sel), sum(not pow2(r["h"]) for r in sel),
                     sum(not pow2(r["w"]) and not pow2(r["h"]) for r in sel),
                     sum(pow2(r["w"]) and pow2(r["h"]) for r in sel)])
    out("  dimensions that are not a power of two:")
    out.table(["tiles", "n", "width not 2^k", "height not 2^k", "neither", "both 2^k"], rows)
    few = sum(r["colours"] <= 16 - r["alpha"] for r in records if r["fits"])
    hist = [sum(lo < r["colours"] <= hi for r in records) for lo, hi in ((0, 15), (15, 32), (32, 64), (64, 128), (128, 255))]
    out(f"  tiles whose opaque texels use at most 16 colours (15 with transparency), exact in CI4: {few:,}; "
        f"colours per tile 1-15 / 16-32 / 33-64 / 65-128 / 129+: {hist}")


def baselines(out, records, design):
    out("\n--- single-format baselines ---")
    rows = []
    for fmt in ("CI8", "CI4"):
        sel = uniform(records, fmt, design)
        errs = sorted(f.error() for f in sel if f)
        rows.append([fmt, total_bytes(records, sel, design), mib(total_bytes(records, sel, design)),
                     sum(f.side_bytes() for f in sel if f), total_pieces(records, sel),
                     errs[len(errs) // 2], errs[int(len(errs) * 0.9)], errs[int(len(errs) * 0.99)], errs[-1]])
    out.table(["every tile", "cart bytes", "MiB", "palette bytes", "pieces", "median err", "p90 err", "p99 err",
               "max err"], rows)
    raw = sum(r["w"] * r["h"] for r in records)
    pitch8 = sum(rdp.texel_bytes("CI8", r["w"], r["h"]) for r in records)
    out(f"  source texels at one byte each: {raw:,}; the same rows at TMEM pitch (8-byte rows): {pitch8:,} "
        f"(+{100.0 * (pitch8 - raw) / raw:.2f}%)")
    stats = [f.stats[0] for f in uniform(records, "CI8", design) if f]
    out(f"  CI8 is the floor (5-bit channels only): mean of tile means {np.mean([s[0] for s in stats]):.2f}, "
        f"largest tile mean {max(s[0] for s in stats):.2f}, largest p95 {max(s[1] for s in stats):.2f}, "
        f"largest single-colour error {max(s[3] for s in stats):.2f}")


def report_limit(out, records, limit, all_keys, design):
    chosen = split(records, limit, design)
    out(f"\n=== {design.name}: error limit {limit} (palette formats {limit.palette:g}, ramps {limit.ramp:g}; "
        "base palette) ===")
    rows = []
    for fmt in FORMATS:
        sel = [(r, f) for r, f in zip(records, chosen) if f and f.fmt == fmt]
        errs = sorted(f.error() for _, f in sel)
        rows.append([fmt, len(sel), 100.0 * len(sel) / len(records), sum(r["w"] * r["h"] for r, _ in sel),
                     sum(tile_bytes(r, f, design) for r, f in sel),
                     sum(rdp.pieces(f.fmt, r["w"], r["h"]) for r, f in sel),
                     errs[len(errs) // 2] if errs else 0.0, errs[-1] if errs else 0.0,
                     sum(f.variant == "ramp1" for _, f in sel) if rdp.FORMATS[fmt].intensity else "-"])
    out.table(["format", "tiles", "%", "source px", "cart bytes", "pieces", "median err", "max err", "ramp1"], rows)
    total = total_bytes(records, chosen, design)
    out(f"  total {total:,} bytes ({mib(total):.2f} MiB): Blood set {total_bytes(records, chosen, design, only='blood'):,}, "
        f"Cryptic Passage replacements {total_bytes(records, chosen, design, only='cryptic'):,}; "
        f"{total_pieces(records, chosen):,} pieces")
    ramps = [(r, f) for r, f in zip(records, chosen) if f and rdp.FORMATS[f.fmt].intensity]
    if ramps:
        as_ci4 = [(r, one_format(fits_of(r), "CI4", design)) for r, _ in ramps]
        out(f"  the {len(ramps):,} ramp tiles against the same tiles in CI4: "
            f"{sum(tile_bytes(r, f, design) for r, f in ramps):,} bytes and "
            f"{sum(rdp.pieces(f.fmt, r['w'], r['h']) for r, f in ramps):,} pieces, instead of "
            f"{sum(tile_bytes(r, f, design) for r, f in as_ci4):,} bytes and "
            f"{sum(rdp.pieces(f.fmt, r['w'], r['h']) for r, f in as_ci4):,} pieces; "
            f"{sum(rdp.pieces(f.fmt, r['w'], r['h']) < rdp.pieces('CI4', r['w'], r['h']) for r, f in ramps):,} "
            f"of them need fewer pieces as a ramp; mean error {np.mean([f.error() for _, f in ramps]):.2f} "
            f"as ramps, {np.mean([f.error() for _, f in as_ci4]):.2f} as CI4")
        first = split(records, limit, design, formats=INTENSITY_FIRST)
        out(f"  with I8/IA8 preferred to CI4 (the outline's order): {counts_text(first)}; "
            f"{total_bytes(records, first, design):,} bytes ({mib(total_bytes(records, first, design)):.2f} MiB)")
    rows = []
    done = sum(f is not None for f in chosen)
    for k in all_keys[1:]:
        ok = sum(1 for r, f in zip(records, chosen) if f and f.error((k,)) <=
                 max(limit.of(f.fmt), one_format(fits_of(r), "CI8", design).error((k,)) + 1e-9))
        row = [k, ok, 100.0 * ok / done]
        if records[0]["pairs"]:
            both = [tilefmt.choose(fits_of(r, packed=r["pairs"][str(k)]), limit.palette, (0, 1), FORMATS, limit.ramp,
                                   design.variants) if r["fits"] else None for r in records]
            count = Counter(f.fmt for f in both if f)
            row += [count.get(fmt, 0) for fmt in FORMATS] + [mib(total_bytes(records, both, design))]
        rows.append(row)
    out("  per PLU: tiles whose base-palette choice stays within the limit under that PLU with the same texels; "
        "then the split and MiB if every tile shared its texels between the base palette and that PLU "
        "(texels fitted for the two together):")
    out.table(["PLU", "tiles", "%"] + ([f"{fmt} both" for fmt in FORMATS] + ["MiB both"] if records[0]["pairs"] else []),
              rows)
    for which, text in (("fits", "texels fitted under the base palette"),
                        ("joint", "texels fitted under all lookups together")):
        every = split(records, limit, design, tuple(all_keys), which)
        size = total_bytes(records, every, design)
        out(f"  if every tile had to pass under all {len(all_keys)} lookups, {text}: {counts_text(every)}; "
            f"{size:,} bytes ({mib(size):.2f} MiB)")
    return chosen, total


def tradeoff(out, records, limits, results, design):
    out(f"\n--- trade-off, {design.name} ---")
    b8 = total_bytes(records, uniform(records, "CI8", design), design)
    b4 = total_bytes(records, uniform(records, "CI4", design), design)
    rows = []
    for limit in limits:
        chosen, total = results[str(limit)]
        count = Counter(f.fmt for f in chosen if f)
        rows.append([str(limit)] + [count.get(fmt, 0) for fmt in FORMATS]
                    + [total, mib(total), 100.0 * total / b8, 100.0 * total / b4, total_pieces(records, chosen)])
    out.table(["limit"] + list(FORMATS) + ["cart bytes", "MiB", "% of all-CI8", "% of all-CI4", "pieces"], rows)
    out(f"  all-CI8 {b8:,} bytes ({mib(b8):.2f} MiB); all-CI4 {b4:,} bytes ({mib(b4):.2f} MiB)")


def report_pieces(out, records, chosen, title):
    out(f"\n--- TMEM pieces, {title} ---")
    head = ["format", "tiles"] + [f"{a}" if a == b else f"{a}-{b}" if b < 10 ** 6 else f"{a}+" for a, b in PIECE_BUCKETS] \
        + ["pieces", "max", "with 1 shared row"]
    rows = []
    for fmt in FORMATS + ("all",):
        sel = [(r, f) for r, f in zip(records, chosen) if f and (fmt == "all" or f.fmt == fmt)]
        if not sel:
            continue
        n = [rdp.pieces(f.fmt, r["w"], r["h"]) for r, f in sel]
        hist = Counter(bucket(v) for v in n)
        rows.append([fmt, len(sel)] + [hist.get(i, 0) for i in range(len(PIECE_BUCKETS))]
                    + [sum(n), max(n, default=0), sum(rdp.pieces(f.fmt, r["w"], r["h"], 1) for r, f in sel)])
    out.table(head, rows)


def extras(out, records, chosen, limit, design, tmem=3968):
    out(f"\n--- cook options measured at limit {limit}, {design.name} ---")
    sel = [(r, f) for r, f in zip(records, chosen) if f]
    total = total_bytes(records, chosen, design)
    tight = sum(((r["w"] * rdp.FORMATS[f.fmt].bpp + 7) // 8) * r["h"] for r, f in sel)
    texels = sum(rdp.texel_bytes(f.fmt, r["w"], r["h"]) for r, f in sel)
    side = sum(f.side_bytes(design.ramps) for _, f in sel)
    out(f"  texel rows {texels:,} bytes at TMEM pitch, {tight:,} if rows were byte-tight "
        f"(8-byte row padding costs {texels - tight:,}); palettes, index maps and ramp colours {side:,}; "
        f"padding to 16 {total - texels - side:,}")
    out(f"  one shared row at every piece seam (filtering across strips): "
        f"{total_bytes(records, chosen, design, overlap=1) - total:,} bytes more")
    crop = sum(rdp.pad(rdp.texel_bytes(f.fmt, r["bbox"][2] - r["bbox"][0], r["bbox"][3] - r["bbox"][1])
                       + f.side_bytes(design.ramps)) if r["alpha"] else tile_bytes(r, f, design) for r, f in sel)
    box = sum((r["bbox"][2] - r["bbox"][0]) * (r["bbox"][3] - r["bbox"][1]) for r, _ in sel if r["alpha"])
    full = sum(r["w"] * r["h"] for r, _ in sel if r["alpha"])
    out(f"  cropping tiles with transparency to the bounding box of their opaque texels keeps {box:,} of {full:,} "
        f"texels ({100.0 * box / full:.1f}%): {crop:,} bytes ({mib(crop):.2f} MiB), saves {total - crop:,}")
    seen, dup, copies = set(), 0, 0
    for r, f in sel:
        if r["sha"] in seen:
            dup += tile_bytes(r, f, design)
            copies += 1
        seen.add(r["sha"])
    out(f"  identical tiles (same size and texels): {copies:,} redundant copies, {dup:,} bytes if stored once")
    ci4 = [(r, f) for r, f in sel if f.fmt == "CI4"]
    now = sum(rdp.pieces("CI4", r["w"], r["h"]) for r, _ in ci4)
    then = sum(-(-r["h"] // (tmem // rdp.pitch("CI4", r["w"]))) for r, _ in ci4)
    out(f"  what-if (not verified on hardware): CI4 texels in {tmem} bytes of TMEM with the 16-entry TLUT in the "
        f"last 128: {then:,} CI4 pieces instead of {now:,}")
    mean = total / len(sel)
    out(f"  mean cooked tile {mean:,.0f} bytes; a 1,152 KiB tile cache holds about {1152 * 1024 / mean:,.0f} mean tiles")


def halved(size):
    return max(1, (size + 1) // 2)


def large_tiles(out, extract, jobs, records, chosen, threshold):
    out(f"\n--- downscale candidates: tiles needing more than {threshold} pieces in their chosen format ---")
    look = lookups_of(extract)[0]
    rows, lines = [], ["set,tile,w,h,format,pieces,cook_w,cook_h,pieces_after,added_mean,added_p95,coverage_flips"]
    for (name, tile), r, f in zip(jobs, records, chosen):
        if not f or rdp.pieces(f.fmt, r["w"], r["h"]) <= threshold:
            continue
        before = rdp.pieces(f.fmt, r["w"], r["h"])
        w, h = r["w"], r["h"]
        while rdp.pieces(f.fmt, w, h) > threshold and max(w, h) > 1:
            w, h = (halved(w), h) if w > h else (w, halved(h)) if h > w else (halved(w), halved(h))
        small = tilescale.resample(tile.pixels, look, w, h)
        stats, flips = tilescale.enlarge_error(tile.pixels, small, look)
        rows.append([name, r["num"], f"{r['w']}x{r['h']}", f.fmt, before, f"{w}x{h}", rdp.pieces(f.fmt, w, h),
                     stats[0], stats[1], 100.0 * flips])
        lines.append(f"{name},{r['num']},{r['w']},{r['h']},{f.fmt},{before},{w},{h},{rdp.pieces(f.fmt, w, h)},"
                     f"{stats[0]:.2f},{stats[1]:.2f},{flips:.4f}")
    out(f"  {len(rows):,} tiles ({Counter(r[3] for r in rows).most_common()}); cooked size = halve the longer side "
        f"until at most {threshold} pieces")
    if rows:
        added = sorted(r[7] for r in rows)
        out(f"  error added (mean CIE76 against the source at its own size, bilinear enlargement): "
            f"median {added[len(added) // 2]:.2f}, p90 {added[int(len(added) * 0.9)]:.2f}, max {added[-1]:.2f}")
        sizes = Counter((r[2], r[5]) for r in rows)
        out("  most common source size -> cooked size: "
            + ", ".join(f"{a} -> {b} ({n})" for (a, b), n in sizes.most_common(12)))
        out("  largest by piece count:")
        out.table(["set", "tile", "size", "format", "pieces", "cook", "pieces after", "added mean", "added p95",
                   "coverage flips %"], sorted(rows, key=lambda r: (-r[4], r[1]))[:30])
    out.path.with_name(f"downscale-over-{threshold}.csv").write_text("\n".join(lines) + "\n")


def worst(out, records, chosen, limit, count=12):
    out(f"\n--- worst accepted tiles per format at limit {limit} (err, mean, p95, p99, max) ---")
    for fmt in FORMATS:
        sel = sorted(((f.error(), r, f) for r, f in zip(records, chosen) if f and f.fmt == fmt),
                     key=lambda t: (-t[0], t[1]["num"]))[:count]
        out(f"  {fmt}: " + "; ".join(
            f"{r['num']}{'c' if r['set'] == 'cryptic' else ''} {r['w']}x{r['h']} "
            f"{e:.1f} ({f.stats[0][0]:.1f}, {f.stats[0][1]:.1f}, {f.stats[0][2]:.1f}, {f.stats[0][3]:.0f})"
            for e, r, f in sel))


def analyse_all(root, jobs_n, pairs=True, saved=None):
    """saved: a study.json of an earlier run; reused when it describes the same tiles."""
    extract = Extract(root)
    jobs = tile_jobs(extract)
    work = [(name, t.num, t.pixels) for name, t in jobs]
    if saved is not None and saved.exists():
        records = json.loads(saved.read_text())
        same = len(records) == len(work) and all(
            (r["set"], r["num"], r["sha"]) == (name, num, hashlib.sha1(
                f"{p.shape[1]}x{p.shape[0]}:".encode() + p.tobytes()).hexdigest())
            for r, (name, num, p) in zip(records, work))
        if same and bool(records[0]["pairs"]) == pairs:
            return extract, jobs, records
    if jobs_n <= 1:
        _init(root, pairs)
        records = [measure(job) for job in work]
    else:
        # spawn, not fork: a forked child of a process that has used threaded BLAS can hang
        with multiprocessing.get_context("spawn").Pool(jobs_n, _init, (str(root), pairs)) as pool:
            records = pool.map(measure, work, chunksize=16)
    return extract, jobs, records


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--root", default=DEFAULT_ROOT)
    ap.add_argument("--out", required=True, type=Path)
    ap.add_argument("--limits", default="3,4,5,6,8,5/4")
    ap.add_argument("--recommend", default="4", help="limit used for the option, TMEM and downscale tables")
    ap.add_argument("--design", default="store", choices=sorted(DESIGNS),
                    help="storage design used for the TMEM, option and downscale tables and the sheets")
    ap.add_argument("--sheets", default="", help="write contact sheets for these limits (comma list)")
    ap.add_argument("--pieces", type=int, default=4, help="downscale candidates need more pieces than this")
    ap.add_argument("--no-pairs", action="store_true", help="skip the base-plus-one-PLU shared-texel fits (faster)")
    ap.add_argument("--reuse", action="store_true",
                    help="reuse DIR/study.json of an earlier run of the same cook code and tiles instead of refitting")
    ap.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 2) - 2))
    ns = ap.parse_args(argv)
    if ns.pieces < 1:
        ap.error("--pieces must be at least 1")
    repo = Path(__file__).resolve().parents[2]
    if repo in ns.out.resolve().parents or ns.out.resolve() == repo:
        sys.exit("tilestudy: --out must be outside the repository (its output is derived from game data)")
    ns.out.mkdir(parents=True, exist_ok=True)
    limits = [Limit(v) for v in ns.limits.split(",")]
    extract, jobs, records = analyse_all(ns.root, ns.jobs, not ns.no_pairs, ns.out / "study.json" if ns.reuse else None)
    digest = hashlib.sha256(json.dumps(records, sort_keys=True).encode()).hexdigest()
    (ns.out / "study.json").write_text(json.dumps(records))
    out = Out(ns.out / "report.txt")
    all_keys = sorted(extract.colours().lookups)
    out(f"tile format study: {len(records):,} tiles "
        f"({sum(r['set'] == 'blood' for r in records):,} Blood set + {sum(r['set'] == 'cryptic' for r in records):,} "
        f"Cryptic Passage tiles that differ); results sha256 {digest}")
    out(f"error = max(mean, p95 / {tilefmt.P95_RATIO:g}, p99 / {tilefmt.P99_RATIO:g}) of CIE76 over opaque pixels, "
        "displayed colour 5 bits per channel")
    population(out, records)
    designs = {name: replace(d, ramps=d.ramps or len(all_keys)) for name, d in DESIGNS.items()}
    for design in designs.values():
        out(f"\n######## design \"{design.name}\": {design.title} ########")
        baselines(out, records, design)
        results = {str(limit): report_limit(out, records, limit, all_keys, design) for limit in limits}
        tradeoff(out, records, limits, results, design)
    design, pick = designs[ns.design], Limit(ns.recommend)
    chosen = split(records, pick, design)
    out(f"\n######## detail for design \"{design.name}\" at limit {pick} ########")
    report_pieces(out, records, chosen, f"choice at limit {pick}")
    report_pieces(out, records, uniform(records, "CI8", design), "every tile CI8")
    report_pieces(out, records, uniform(records, "CI4", design), "every tile CI4")
    extras(out, records, chosen, pick, design)
    large_tiles(out, extract, jobs, records, chosen, ns.pieces)
    out(f"  tiles needing more than 8 pieces: {sum(rdp.pieces(f.fmt, r['w'], r['h']) > 8 for r, f in zip(records, chosen) if f):,}; "
        f"more than 2: {sum(rdp.pieces(f.fmt, r['w'], r['h']) > 2 for r, f in zip(records, chosen) if f):,}")
    worst(out, records, chosen, pick)
    if ns.sheets:
        from . import tilesheet
        for limit in [Limit(v) for v in ns.sheets.split(",")]:
            folder = ns.out / f"sheets-{design.name}-limit-{str(limit).replace('/', '-ramp-')}"
            tilesheet.write(folder, extract, jobs, records, split(records, limit, design), limit, out, design.variants)
            # I8 and IA8 never win against CI4 on cost: show them where they would be used without CI4
            no_ci4 = split(records, limit, design, formats=("I4", "IA4", "I8", "IA8", "CI8"))
            tilesheet.write(folder, extract, jobs, records, no_ci4, limit, out, design.variants,
                            only=("I8", "IA8"), tag="-without-CI4")
    out.file.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
