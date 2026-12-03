# SPDX-License-Identifier: MIT
"""Contact sheets for the art budget: a tile at its source size beside the
same tile stored at 1/2 and 1/4 size, every picture shown at one size on
the sheet (a source texel on SCALE x SCALE pixels) as the cart's bilinear
filter would enlarge it. Game data: written outside the repository only
(artbudget refuses a path inside it)."""
import numpy as np
from PIL import Image, ImageDraw

from . import artbudget, n64_tiles, tilescale

CROP = 96          # source texels shown per side at most
SCALE = 2
TEXT = 30
BACK = ((58, 62, 92), (78, 82, 112))


def _shown(pixels, lookup, size, how):
    """RGB picture of size (w, h) of a paletted tile over the checker."""
    pixels = np.asarray(pixels, np.uint8)
    opaque = (pixels != 255).astype(np.float32)
    rgb = lookup.rgb[pixels].astype(np.float32) * opaque[..., None]
    cover = np.asarray(Image.fromarray(opaque, "F").resize(size, how), np.float32)
    planes = [np.asarray(Image.fromarray(np.ascontiguousarray(rgb[..., c]), "F").resize(size, how), np.float32)
              for c in range(3)]
    colour = np.stack(planes, axis=-1) / np.maximum(cover, 1e-6)[..., None]
    yy, xx = np.mgrid[0:size[1], 0:size[0]]
    back = np.where((((yy // 8) + (xx // 8)) & 1)[..., None] == 0, BACK[0], BACK[1])
    return Image.fromarray(np.where((cover >= 0.5)[..., None], np.clip(colour, 0, 255), back).astype(np.uint8), "RGB")


def _row(sheet, draw, top, row, lookup):
    c = row["cooked"]
    surface = row["version"] == "surface"
    source = n64_tiles.surface_period(row["pixels"]) if surface else np.asarray(row["pixels"], np.uint8)
    h, w = source.shape
    y0, x0 = max(0, (h - CROP) // 2), max(0, (w - CROP) // 2)
    box = (x0 * SCALE, y0 * SCALE, min(w, x0 + CROP) * SCALE, min(h, y0 + CROP) * SCALE)
    size = (w * SCALE, h * SCALE)
    stored = source if (c.height, c.width) == source.shape else tilescale.resample(source, lookup, c.width, c.height)
    cells = [("source, point", _shown(source, lookup, size, Image.NEAREST)),
             (f"stored {c.width}x{c.height}, filtered\n+{row['reduced'][0]['mean']:.1f}",
              _shown(stored, lookup, size, Image.BILINEAR))]
    for index, name in ((1, "1/2"), (2, "1/4")):
        red = row["reduced"][index]
        ws, hs = c.width, c.height
        for _ in range(index):
            ws, hs = artbudget.half_size(ws), artbudget.half_size(hs)
        small = tilescale.resample(source, lookup, ws, hs)
        cells.append((f"{name}: {ws}x{hs} {red['fmt']} {red['pieces']} pc\n+{red['mean']:.1f} p95 {red['p95']:.1f}",
                      _shown(small, lookup, size, Image.BILINEAR)))
    draw.text((4, top + 4), f"{row['set']}\ntile {row['num']}\n{c.src_width}x{c.src_height}\n{len(c.pieces)} pc\n"
              f"{artbudget.cooked_bytes(c):,} B\n{n64_tiles.FMT_NAMES[c.fmt]}",
              fill=(255, 255, 255))
    for i, (label, image) in enumerate(cells):
        left = 84 + i * (CROP * SCALE + 8)
        sheet.paste(image.crop(box), (left, top))
        draw.text((left, top + CROP * SCALE + 2), label, fill=(255, 255, 0) if i >= 2 else (200, 200, 200))


def write(outdir, rows, looks, out, per_group=12, per_page=4, least=1024):
    outdir.mkdir(parents=True, exist_ok=True)
    out(f"\n--- contact sheets: {outdir} ---")
    for name in artbudget.CLASSES:
        sel = sorted((r for r in rows if r["class"] == name and r["cooked"].width * r["cooked"].height >= least),
                     key=lambda r: (-r["reduced"][1]["mean"], r["num"]))
        if not sel:
            continue
        mid = max(0, len(sel) // 2 - per_group // 2)
        big = sorted(sel, key=lambda r: (-len(r["cooked"].pieces), r["num"]))[:per_group]
        for group, items in (("worst", sel[:per_group]), ("typical", sel[mid:mid + per_group]), ("largest", big)):
            for page in range(0, len(items), per_page):
                part = items[page:page + per_page]
                sheet = Image.new("RGB", (84 + 4 * (CROP * SCALE + 8), len(part) * (CROP * SCALE + TEXT + 6)), (24, 24, 24))
                draw = ImageDraw.Draw(sheet)
                for n, row in enumerate(part):
                    _row(sheet, draw, n * (CROP * SCALE + TEXT + 6) + 2, row, looks[0])
                path = outdir / f"{name.replace('/', '-').replace(' ', '-')}-{group}-{page // per_page + 1}.png"
                sheet.save(path)
                out(f"  {path.name}: " + " ".join(str(r["num"]) for r in part))
