# SPDX-License-Identifier: MIT
"""Contact sheets for the tile format study: the source tile beside every
candidate encoding, with its error, for the worst and the typical tiles of
each chosen format. The pictures are game data: they are written outside
the repository only (tilestudy refuses a path inside it)."""
import numpy as np
from PIL import Image, ImageDraw

from . import colour, rdp, tilefmt

CELL = 128
TEXT = 36
LABEL = 76
# 4-bit ramps in both variants; the 8-bit ramp in the chosen variant, else the two-colour one
COLUMNS = (("4", "ramp2"), ("4", "ramp1"), ("CI4", None), ("8", "ramp2"), ("CI8", None))
BACK = ((58, 62, 92), (78, 82, 112))


def _window(error_map):
    """Top-left of the CELL x CELL window with the most error (16-texel steps)."""
    h, w = error_map.shape
    if h <= CELL and w <= CELL:
        return 0, 0
    integral = np.pad(np.cumsum(np.cumsum(error_map, axis=0), axis=1), ((1, 0), (1, 0)))
    best, where = -1.0, (0, 0)
    for y in range(0, max(1, h - CELL + 1), 16):
        for x in range(0, max(1, w - CELL + 1), 16):
            y1, x1 = min(h, y + CELL), min(w, x + CELL)
            total = integral[y1, x1] - integral[y, x1] - integral[y1, x] + integral[y, x]
            if total > best:
                best, where = total, (y, x)
    return where


def _cell(rgba, origin):
    y, x = origin
    part = rgba[y:y + CELL, x:x + CELL]
    h, w = part.shape[:2]
    scale = max(1, min(CELL // w, CELL // h, 4))
    part = np.repeat(np.repeat(part, scale, axis=0), scale, axis=1)
    h, w = part.shape[:2]
    yy, xx = np.mgrid[0:h, 0:w]
    back = np.where((((yy // 8) + (xx // 8)) & 1)[..., None] == 0, BACK[0], BACK[1]).astype(np.uint8)
    a = part[..., 3:4] > 0
    return Image.fromarray(np.where(a, part[..., :3], back).astype(np.uint8), "RGB")


def _row(draw, sheet, top, name, tile, record, chosen, lookup, variants):
    pixels = tile.pixels
    counts = np.bincount(pixels.ravel(), minlength=256)
    fits = [f for f in tilefmt.analyse(counts, {0: lookup}) if f.variant in variants]
    pick = next(f for f in fits if f.fmt == chosen.fmt and f.variant == chosen.variant)
    err = np.zeros(256)
    err[:255] = colour.delta_e(lookup.lab[:255], colour.srgb_to_lab(pick.shown(0)[:255]))
    origin = _window(err[pixels])
    tag = f"{record['num']}{'c' if name == 'cryptic' else ''}"
    crop = "" if max(pixels.shape) <= CELL else f"\ncrop {origin[1]},{origin[0]}"
    draw.text((4, top + 4), f"tile {tag}\n{record['w']}x{record['h']}\n{record['colours']} col{crop}", fill=(255, 255, 255))
    sheet.paste(_cell(tilefmt.picture(pixels, lookup), origin), (LABEL, top))
    draw.text((LABEL, top + CELL + 2), "source", fill=(255, 255, 255))
    for i, (kind, variant) in enumerate(COLUMNS):
        if variant:
            fmt = ("IA" if record["alpha"] else "I") + kind
            if kind == "8" and chosen.fmt == fmt:
                variant = chosen.variant
            fit = next((f for f in fits if f.fmt == fmt and f.variant == variant), None)
            if fit is None:            # the storage design has no ramps
                continue
        else:
            fit = min((f for f in fits if f.fmt == kind), key=lambda f: f.error())
        left = LABEL + (i + 1) * (CELL + 8)
        codes, opaque = tilefmt.encode(pixels, fit)
        sheet.paste(_cell(tilefmt.decode(fit, 0, codes, opaque), origin), (left, top))
        s = fit.stats[0]
        mine = fit.fmt == chosen.fmt and (fit.variant == chosen.variant or not variant)
        ink = (255, 255, 0) if mine else (200, 200, 200)
        short = {"ramp2": " 2col", "ramp1": " 1col"}.get(fit.variant, "")
        draw.text((left, top + CELL + 2), f"{'* ' if mine else ''}{fit.fmt}{short} err {fit.error():.1f}\n"
                  f"m {s[0]:.1f} p95 {s[1]:.1f} p99 {s[2]:.1f}", fill=ink)
        if mine:
            draw.rectangle((left - 2, top - 2, left + CELL + 1, top + CELL + 1), outline=(255, 255, 0))


def write(outdir, extract, jobs, records, chosen, limit, out, variants, only=None, tag="", per_group=40, per_page=8):
    from .tilestudy import lookups_of
    outdir.mkdir(parents=True, exist_ok=True)
    lookup = lookups_of(extract)[0]
    out(f"\n--- contact sheets for limit {limit}{tag}: {outdir} ---")
    for fmt in only or rdp.ORDER:
        sel = sorted((i for i, f in enumerate(chosen) if f and f.fmt == fmt),
                     key=lambda i: (-chosen[i].error(), records[i]["num"]))
        if not sel:
            continue
        mid = max(0, len(sel) // 2 - per_group // 2)
        for group, items in (("worst", sel[:per_group]), ("typical", sel[mid:mid + per_group])):
            for page in range(0, len(items), per_page):
                rows = items[page:page + per_page]
                sheet = Image.new("RGB", (LABEL + (len(COLUMNS) + 1) * (CELL + 8), len(rows) * (CELL + TEXT)), (24, 24, 24))
                draw = ImageDraw.Draw(sheet)
                for n, i in enumerate(rows):
                    _row(draw, sheet, n * (CELL + TEXT) + 2, jobs[i][0], jobs[i][1], records[i], chosen[i], lookup,
                         variants)
                path = outdir / f"{fmt}{tag}-{group}-{page // per_page + 1}.png"
                sheet.save(path)
                out(f"  {path.name}: tiles " + " ".join(str(records[i]["num"]) for i in rows))
