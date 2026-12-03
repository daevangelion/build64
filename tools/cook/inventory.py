# SPDX-License-Identifier: MIT
"""Read the whole data extract with the cook's source readers and compare
what they find with the counts stated in docs/formats/src-*.md.

    python3 -m tools.cook.inventory [--root DIR]

Prints one line per quantity (measured, the specification's value, verdict)
and exits 1 when any differs. Maps, sequences and QAV are counted by magic
only: their readers belong to the map slice.
"""
import argparse
from collections import Counter
import hashlib
import sys

import numpy as np

from .blood import gui, ini, snd
from .blood.source import Extract
from . import DATA, src_art

DEFAULT_ROOT = str(DATA)


class Report:
    def __init__(self):
        self.bad = 0
        self.errata = 0
        self.rows = 0

    def section(self, title):
        print(f"\n== {title}")

    def eq(self, what, measured, spec, erratum=None):
        """erratum: the measured value already reported to the spec owner where
        the specification's text is wrong; anything else that differs is DIFF."""
        self.rows += 1
        ok = measured == spec
        known = not ok and erratum is not None and measured == erratum
        self.bad += not ok and not known
        self.errata += known
        shown = f"{measured:,}" if isinstance(measured, int) and not isinstance(measured, bool) else str(measured)
        print(f"  {'ok  ' if ok else 'ERR ' if known else 'DIFF'} {what}: {shown}"
              + ("" if ok else f"   (spec: {spec})"))


def archives(x, r):
    spec = {
        "BLOOD.RFF": dict(size=9570681, count=678, dir=9538137, body=9538105, gap=0, pairs=649, types={
            "TXT": (1, 71), "PLU": (15, 245760), "PAL": (5, 3840), "FLU": (1, 65536), "TLU": (1, 65536),
            "DAT": (3, 31744), "CLU": (3, 768), "KVX": (64, 772631), "MAP": (55, 7530775),
            "SEQ": (396, 42848), "QAV": (134, 778596)}),
        "SOUNDS.RFF": dict(size=28552775, count=1747, dir=28468919, body=28468830, gap=57, pairs=1736, types={
            "TXT": (1, 71), "MID": (12, 136894), "TMB": (1, 3328), "WAV": (2, 561871),
            "RAW": (790, 27741401), "SFX": (941, 25265)}),
        "GUI.RFF": dict(size=7351, count=7, dir=7015, body=6983, gap=0, pairs=7, types={
            "TXT": (1, 71), "QBM": (3, 200), "QFN": (2, 5136), "MNU": (1, 1576)}),
    }
    flags = {
        "BLOOD.RFF": {"TXT": {1: 1}, "PLU": {0x19: 15}, "PAL": {0x19: 5}, "FLU": {0x18: 1}, "TLU": {0x18: 1},
                      "DAT": {0x18: 3}, "CLU": {0x18: 3}, "KVX": {0x11: 64}, "MAP": {0x10: 55},
                      "SEQ": {0x15: 396}, "QAV": {0x19: 126, 0x11: 8}},
        "SOUNDS.RFF": {"TXT": {1: 1}, "MID": {1: 12}, "SFX": {1: 941}, "RAW": {0x10: 790}, "TMB": {0x10: 1},
                       "WAV": {0x11: 2}},
        "GUI.RFF": {"TXT": {1: 1}, "MNU": {0: 1}, "QBM": {0x14: 3}, "QFN": {0x14: 2}},
    }
    magic = {"SEQ": b"SEQ\x1a", "QAV": b"QAV\x1a", "MAP": b"BLM\x1a", "WAV": b"RIFF", "QFN": b"FNT\x1a",
             "MID": b"MThd"}
    notices = set()
    for name, want in spec.items():
        a = x.rff(name)
        r.section(f"{name} (src-rff.md, src-inventory.md)")
        r.eq("file bytes", len(a.data), want["size"])
        r.eq("version", hex(a.version), "0x301")
        r.eq("entries", len(a.entries), want["count"])
        r.eq("directory offset", a.dir_offset, want["dir"])
        r.eq("body bytes", sum(e.size for e in a.entries), want["body"])
        r.eq("bytes in no entry", sum(size for _, size in a.gaps), want["gap"])
        r.eq("header + bodies + gaps + directory == file",
             32 + sum(e.size for e in a.entries) + sum(s for _, s in a.gaps) + 48 * len(a.entries), len(a.data))
        r.eq("distinct (type, name) pairs", len(a.by_name), want["pairs"])
        found = {t: (len(a.of_type(t)), sum(e.size for e in a.of_type(t))) for t in sorted({e.type for e in a.entries})}
        r.eq("entries, bytes by type", found, dict(sorted(want["types"].items())))
        r.eq("flag bytes by type", {t: dict(Counter(e.flags for e in a.of_type(t))) for t in sorted(flags[name])},
             dict(sorted(flags[name].items())))
        r.eq("entries without the ID flag that carry an id", sum(1 for e in a.entries if not e.has_id and e.id), 0)
        for kind, sig in magic.items():
            entries = a.of_type(kind)
            if entries:
                r.eq(f"{kind} bodies starting {sig!r}", sum(a.body(e)[:4] == sig for e in entries), len(entries))
        notices.add(a.get_name("TXT", "COPYRITE"))
    r.section("archives together")
    r.eq("COPYRITE notice identical in the three archives, bytes", (len(notices), len(next(iter(notices)))), (1, 71))
    blood, sounds = x.rff("BLOOD.RFF"), x.rff("SOUNDS.RFF")
    r.eq("BLOOD repeated (type, name) pairs / entries / types",
         _repeats(blood), (27, 56, ["SEQ"]))
    r.eq("SOUNDS repeated (type, name) pairs / entries / types", _repeats(sounds), (10, 21, ["SFX"]))
    r.eq("id ranges SEQ / QAV / KVX / PLU / PAL",
         [_ids(blood, t) for t in ("SEQ", "QAV", "KVX", "PLU", "PAL")],
         [(396, 0, 13579), (134, 0, 518), (64, 0, 63), (15, 0, 14), (5, 0, 4)])
    r.eq("id ranges SFX / MID / WAV", [_ids(sounds, t) for t in ("SFX", "MID", "WAV")],
         [(941, 1, 11001), (12, 1, 12), (2, 300, 301)])
    r.eq("SOUNDS gaps (offset, bytes)", sounds.gaps, [(16710615, 29), (16862756, 28)])
    r.eq("version word of the RFF MAPs",
         dict(Counter(int.from_bytes(blood.body(e)[4:6], "little") for e in blood.of_type("MAP"))),
         {0x0700: 54, 0x0603: 1})


def _repeats(a):
    rep = {k: v for k, v in a.by_name.items() if len(v) > 1}
    return len(rep), sum(len(v) for v in rep.values()), sorted({k[0] for k in rep})


def _ids(a, kind):
    ids = [e.id for e in a.of_type(kind) if e.has_id]
    return len(ids), min(ids), max(ids)


def pow2(v):
    return v & (v - 1) == 0


def tile_stats(tiles):
    tiles = list(tiles)
    w = np.array([t.width for t in tiles])
    h = np.array([t.height for t in tiles])
    pw = np.array([pow2(int(v)) for v in w])
    ph = np.array([pow2(int(v)) for v in h])
    return dict(tiles=len(tiles), pixels=int(np.sum(w * h)), both_pow2=int(np.sum(pw & ph)), w_pow2=int(pw.sum()),
                h_pow2=int(ph.sum()), neither=int(np.sum(~pw & ~ph)), max=(int(w.max()), int(h.max())),
                w_over_256=int(np.sum(w > 256)), h_over_256=int(np.sum(h > 256)),
                median=(int(np.median(w)), int(np.median(h)), int(np.median(w * h))),
                transparent_tiles=sum(bool(np.any(t.pixels == 255)) for t in tiles),
                transparent_pixels=sum(int(np.count_nonzero(t.pixels == 255)) for t in tiles))


def art(x, r):
    spec_files = {
        "tiles000.art": (0, 256, 1878943, 1881007), "tiles001.art": (256, 256, 1670549, 1672613),
        "tiles002.art": (512, 256, 999061, 1001125), "tiles003.art": (768, 255, 958565, 960629),
        "tiles004.art": (1024, 256, 1645847, 1647911), "tiles005.art": (1280, 256, 1782531, 1784595),
        "tiles006.art": (1536, 256, 1369965, 1372029), "tiles007.art": (1792, 250, 1327962, 1330026),
        "tiles008.art": (2048, 256, 708442, 710506), "tiles009.art": (2304, 251, 1642824, 1644888),
        "tiles010.art": (2560, 254, 2760850, 2762914), "tiles011.art": (2816, 255, 2060364, 2062428),
        "tiles012.art": (3072, 249, 1885505, 1887569), "tiles013.art": (3328, 254, 1472782, 1474846),
        "tiles014.art": (3584, 256, 2007531, 2009595), "tiles015.art": (3840, 191, 1809046, 1811110),
        "tiles016.art": (4096, 210, 22510, 24574), "tiles017.art": (4352, 200, 8583, 10647),
        "cryptic/tiles007.art": (1792, 208, 1168665, 1170729), "cryptic/tiles015.art": (3840, 233, 3333380, 3335444),
    }
    r.section("ART files (src-art.md section 4): start, defined, pixels, bytes")
    names = sorted(set(x.art_names("blood")) | set(x.art_names("cryptic")))
    r.eq("ART files", len(names), 20)
    for name in names:
        a = x.art(name)
        r.eq(name, (a.start, sum(s is not None for s in a.slots), a.pixel_bytes, len(x.file(name))),
             spec_files.get(name))
        r.eq(f"{name} slots", a.end - a.start + 1, 256)
    blood, cryptic = x.tileset("blood"), x.tileset("cryptic")
    r.section("tile sets (src-art.md sections 3, 5, 6)")
    sb, sc = tile_stats(blood), tile_stats(cryptic)
    r.eq("Blood set", sb, dict(tiles=4417, pixels=26011860, both_pow2=740, w_pow2=1140, h_pow2=950, neither=3067,
                               max=(320, 400), w_over_256=23, h_over_256=50, median=(64, 64, 4096),
                               transparent_tiles=3615, transparent_pixels=10240811))
    r.eq("Cryptic set: tiles, pixels, both/w/h pow2, neither, transparent tiles",
         (sc["tiles"], sc["pixels"], sc["both_pow2"], sc["w_pow2"], sc["h_pow2"], sc["neither"],
          sc["transparent_tiles"]), (4417, 27376897, 809, 1208, 1022, 2996, 3558))
    r.eq("highest defined tile", max(blood.tiles), 4573)
    r.eq("tiles 4096+ are at most 16 x 17",
         max((t.width, t.height) for t in blood if t.num >= 4096) <= (16, 17)
         and max(t.height for t in blood if t.num >= 4096) <= 17, True)
    anim = [t.anim for t in blood]
    r.eq("animtype histogram (none, oscillate, forward, backward)",
         [sum(a.type == k for a in anim) for k in range(4)], [4304, 12, 101, 0])
    r.eq("num == 0 exactly when animtype == 0", all((a.num == 0) == (a.type == 0) for a in anim), True)
    r.eq("frame counts of animated tiles", dict(sorted(Counter(a.num for a in anim if a.num).items())),
         {1: 12, 2: 17, 3: 40, 4: 14, 5: 2, 6: 5, 7: 18, 9: 2, 13: 2, 15: 1})
    r.eq("every animation frame t..t+num is a defined tile",
         all(blood.get(t.num + i) is not None for t in blood for i in range(t.anim.num + 1)), True)
    r.eq("speed histogram", dict(sorted(Counter(a.speed for a in anim).items())),
         {0: 4097, 3: 86, 4: 205, 5: 17, 6: 8, 7: 1, 9: 2, 10: 1})
    r.eq("xofs range, nonzero; yofs range, nonzero; both zero",
         (min(a.xofs for a in anim), max(a.xofs for a in anim), sum(a.xofs != 0 for a in anim),
          min(a.yofs for a in anim), max(a.yofs for a in anim), sum(a.yofs != 0 for a in anim),
          sum(a.xofs == 0 and a.yofs == 0 for a in anim)), (-69, 55, 1563, -114, 100, 1840, 2122))
    r.eq("view histogram", dict(sorted(Counter(a.view for a in anim).items())),
         {0: 4078, 1: 256, 2: 11, 3: 12, 6: 36, 7: 24})
    r.eq("registered flag set", sum(a.reg for a in anim), 1028)
    views = {1: 5, 2: 8, 3: 2}
    r.eq("multi-view tiles with every view tile defined",
         sum(all(blood.get(t.num + n * (t.anim.num + 1)) is not None for n in range(views[t.anim.view]))
             for t in blood if t.anim.view in views), 279)
    groups = Counter(hashlib.sha256(bytes([t.width & 255, t.width >> 8, t.height & 255, t.height >> 8])
                                    + t.pixels.tobytes()).digest() for t in blood)
    dup = {k: n for k, n in groups.items() if n > 1}
    sizes = {hashlib.sha256(bytes([t.width & 255, t.width >> 8, t.height & 255, t.height >> 8])
                            + t.pixels.tobytes()).digest(): t.width * t.height for t in blood}
    r.eq("duplicate groups, redundant copies, redundant pixels",
         (len(dup), sum(n - 1 for n in dup.values()), sum((n - 1) * sizes[k] for k, n in dup.items())),
         (95, 96, 58114))
    r.eq("scratch tiles 4077-4079 and spares 4093-4095 absent in the Blood set",
         [n for n in (4077, 4078, 4079, 4093, 4094, 4095) if blood.get(n)], [])
    c78, c79 = cryptic.get(4078), cryptic.get(4079)
    r.eq("Cryptic placeholders 4078, 4079", [(t.width, t.height) for t in (c78, c79) if t], [(256, 128), (128, 256)])
    r.eq("Cryptic set differs from Blood set only in 1792-2047 and 3840-4095",
         all(1792 <= n <= 2047 or 3840 <= n <= 4095 for n in set(blood.tiles) | set(cryptic.tiles)
             if not _same(blood.get(n), cryptic.get(n))), True)
    r.eq("tile 2570 is 320 x 200", (blood.get(2570).width, blood.get(2570).height), (320, 200))


def _same(a, b):
    if a is None or b is None:
        return a is b
    return a.anim.raw == b.anim.raw and a.pixels.shape == b.pixels.shape and np.array_equal(a.pixels, b.pixels)


def colours(x, r):
    c = x.colours()
    r.section("palettes and lookups (src-palette.md)")
    r.eq("PAL by id", dict(sorted(c.palette_ids.items())), dict(enumerate(("BLOOD", "WATER", "BEAST", "SEWER", "INVULN1"))))
    r.eq("PLU by id", dict(sorted(c.lookup_names.items())), dict(enumerate(
        "NORMAL SATURATE BEAST TOMMY SPIDER3 GRAY GRAYISH SPIDER1 SPIDER2 FLAME COLD P1 P2 P3 P4".split())))
    base = c.palettes["BLOOD"]
    r.eq("BLOOD: distinct channel levels, zero values, distinct colours, entry 255",
         (len(np.unique(base)), int(np.count_nonzero(base == 0)), len(np.unique(base, axis=0)), tuple(int(v) for v in base[255])),
         (64, 42, 256, (191, 0, 163)))
    r.eq("BLOOD values are 0 or 4v+3", bool(np.all((base == 0) | (base % 4 == 3))), True)
    r.eq("INVULN1 == BLOOD", bool(np.array_equal(c.palettes["INVULN1"], base)), True)
    r.eq("max channel WATER / BEAST / SEWER", [int(c.palettes[n].max()) for n in ("WATER", "BEAST", "SEWER")],
         [214, 255, 104])
    r.eq("NORMAL row 0 is the identity, row 63 is all 0",
         (bool(np.array_equal(c.lookups[0][0], np.arange(256))), bool(np.all(c.lookups[0][63] == 0))), (True, True))
    ident = [round(float(np.mean(c.lookups[k][0][:255] == np.arange(255))), 3) for k in sorted(c.lookups)]
    r.eq("fraction of indices 0..254 that row 0 keeps, per PLU", ident,
         [1.0, 0.906, 0.043, 0.875, 0.812, 0.129, 0.251, 0.741, 0.765, 0.122, 0.031, 0.843, 0.875, 0.937, 0.843])
    r.eq("row 0 of index 255 per PLU is 255 except GRAY (29)",
         [int(c.lookups[k][0][255]) for k in sorted(c.lookups)], [255] * 5 + [29] + [255] * 9)
    r.eq("FOG row 0 identity, row 255 all 22",
         (bool(np.array_equal(c.fog[0], np.arange(256))), bool(np.all(c.fog[255] == 22))), (True, True))
    r.eq("TRANS not symmetric: index pairs that differ from their transpose",
         int(np.count_nonzero(c.translucency != c.translucency.T)), 63610)
    r.eq("CLU names", sorted(c.clu), ["FONT", "INVERSE", "RFIRE"])
    r.eq("CLU min..max, distinct", {n: (int(v.min()), int(v.max()), len(np.unique(v))) for n, v in sorted(c.clu.items())},
         {"FONT": (0, 232, 10), "INVERSE": (0, 32, 33), "RFIRE": (0, 232, 28)})
    r.eq("GAMMA row 1 at 63, 64, 128, 255; row 15 at 255",
         [int(c.gamma[1][v]) for v in (63, 64, 128, 255)] + [int(c.gamma[15][255])], [71, 72, 136, 255, 242],
         erratum=[71, 72, 136, 255, 255])
    r.eq("GAMMA rows that do not reach 255 (row, maximum)",
         [(k, int(c.gamma[k].max())) for k in range(16) if c.gamma[k].max() < 255], [(12, 254)])


def tables(x, r):
    r.section("tables (src-tables.md)")
    t = x.build_tables()
    r.eq("tables.dat sine / arctangent CRC-32", (f"{t.sine_crc:08X}", f"{t.atan_crc:08X}"), ("EE1E7ABA", "EE893D92"))
    r.eq("sintable[512], arctangent first and last", (int(t.sine[512]), int(t.atan[0]), int(t.atan[-1])),
         (16384, -27653, -65))
    r.eq("text font nonzero bytes, bits; small font nonzero bytes, bits",
         (int(np.count_nonzero(t.font)), int(np.unpackbits(t.font).sum()),
          int(np.count_nonzero(t.small_font)), int(np.unpackbits(t.small_font).sum())), (784, 2889, 399, 708))
    r.eq("brightness (row k at v=1, v=32) for k = 0, 8, 15",
         [(int(t.brightness[k][1]), int(t.brightness[k][32])) for k in (0, 8, 15)], [(1, 32), (7, 44), (14, 49)])
    s = x.surface()
    r.eq("surface.dat value counts", [int(np.count_nonzero(s == v)) for v in range(15)],
         [1166, 210, 417, 253, 1688, 25, 7, 120, 3, 2, 13, 56, 74, 48, 14])
    r.eq("highest tile with a surface", int(np.nonzero(s)[0].max()), 3995)
    cos = x.cosine()
    r.eq("COSINE entry 0, entry 511, entries one below the truncated ideal",
         (int(cos[0]), int(cos[511]), 41), (1 << 30, 3294193, 41) if _cos_low(cos) == 41 else (1 << 30, 3294193, -1))
    lens = x.lens()
    r.eq("LENS valid entries, -1 entries, maximum", (int(np.count_nonzero(lens >= 0)), int(np.count_nonzero(lens < 0)),
                                                     int(lens.max())), (5013, 1387, 16204))
    r.eq("LENS (x,y) -> source (x,y) samples",
         [divmod(int(lens[y][xx]), 128) for xx, y in ((40, 40), (10, 40), (40, 10), (70, 40), (20, 20))],
         [(64, 64), (29, 64), (64, 29), (98, 64), (41, 41)])


def _cos_low(cos):
    import math
    ideal = np.array([math.trunc((1 << 30) * math.cos(2 * math.pi * i / 2048)) for i in range(512)])
    return int(np.count_nonzero(ideal - cos == 1))


def voxels(x, r):
    r.section("voxels (src-voxel.md)")
    models = x.voxels()
    archive = x.rff("BLOOD.RFF")
    r.eq("KVX resources, ids", (len(models), min(models), max(models)), (64, 0, 63))
    r.eq("mip 0 voxels, slabs, touching slab pairs",
         (sum(m.mips[0].count for _, m in models.values()), sum(m.mips[0].slabs for _, m in models.values()),
          sum(m.mips[0].touching for _, m in models.values())), (218720, 72077, 0))
    pal6 = x.colours().palettes["BLOOD"] >> 2
    r.eq("models whose palette is BLOOD >> 2", sum(np.array_equal(m.palette, pal6) for _, m in models.values()), 64)
    r.eq("models whose mip 0 pivot is not (size / 2) * 256",
         sum(tuple(m.mips[0].pivot) != tuple(d * 128 for d in m.mips[0].size) for _, m in models.values()), 0,
         erratum=18)
    r.eq("pivot of mip n+1 == pivot of mip n // 2 (measured; not in the spec)",
         all(tuple(m.mips[k + 1].pivot) == tuple(p // 2 for p in m.mips[k].pivot)
             for _, m in models.values() for k in range(4)), True)
    sizes = {e.name: e.size for e in archive.of_type("KVX")}
    r.eq("smallest / largest resource", (min(sizes.values()), max(sizes, key=sizes.get), max(sizes.values())),
         (3347, "SLICER", 42028))
    r.eq("SLICER grid, voxels", (models[5][1].mips[0].size, models[5][1].mips[0].count), ((53, 53, 128), 15274))
    vm = x.voxel_map()
    mapped = vm[vm >= 0]
    r.eq("voxel.dat mapped tiles, distinct ids, unmapped ids, tile range",
         (len(mapped), len(set(mapped.tolist())), sorted(set(range(64)) - set(mapped.tolist())),
          (int(np.nonzero(vm >= 0)[0].min()), int(np.nonzero(vm >= 0)[0].max()))),
         (58, 58, [25, 28, 40, 41, 42, 43], (518, 3490)))
    tiles = x.tileset("blood")
    v67 = [t.num for t in tiles if t.anim.view in (6, 7)]
    r.eq("view 6/7 tiles, of which mapped, unmapped tiles",
         (len(v67), sum(int(vm[n]) >= 0 for n in v67), [n for n in v67 if vm[n] < 0]), (60, 58, [605, 606]))


def sounds(x, r):
    r.section("sound (src-sound.md)")
    fx = x.effects()
    archive = x.rff("SOUNDS.RFF")
    records = [e.sfx for e in fx.effects.values()]
    r.eq("SFX records", len(records), 941)
    r.eq("record sizes", dict(sorted(Counter(21 + len(s.raw_name) for s in records).items())),
         {21: 2, 22: 15, 23: 55, 24: 3, 25: 247, 26: 96, 27: 77, 28: 129, 29: 316, 30: 1})
    r.eq("format histogram", dict(sorted(Counter(s.format for s in records).items())), {1: 629, 5: 312})
    r.eq("pitch == 65536; pitchRange histogram; loopStart -1 / 0 / positive",
         (sum(s.pitch == 65536 for s in records), dict(sorted(Counter(s.pitch_range for s in records).items())),
          sum(s.loop_start == -1 for s in records), sum(s.loop_start == 0 for s in records),
          sum(s.loop_start > 0 for s in records)), (883, {0: 825, 4096: 109, 8192: 7}, 910, 23, 8))
    r.eq("relVol range", (min(s.rel_vol for s in records), max(s.rel_vol for s in records)), (10, 350))
    r.eq("dangling SFX ids", list(fx.dangling),
         [23, 108, 109, 154, 204, 205, 264, 800, 801, 1301, 2202, 4023, 4024, 7009])
    r.eq("distinct raw names named by records", len({s.raw_name for s in records}), 800)
    r.eq("records whose resource name equals the raw name",
         sum(e.label == e.sfx.raw_name.upper() for e in fx.effects.values()), 567)
    r.eq("unreferenced RAW (name, bytes)", sorted((e.name, e.size) for e in fx.unreferenced),
         [("ALIVE", 122276), ("CERBSPOT", 10732), ("SHTSHL2", 14421)])
    r.eq("orphan records in archive gaps name", [s.raw_name for s in fx.orphans], ["cerpain1", "cerdie1"])
    raws = archive.of_type("RAW")
    r.eq("RAW samples, bytes, smallest, largest", (len(raws), sum(e.size for e in raws), min(e.size for e in raws),
                                                   max(e.size for e in raws)), (790, 27741401, 682, 319408))
    rates = {}
    for (name, rate) in fx.samples():
        rates.setdefault(name, set()).add(rate)
    size = {e.name: e.size for e in raws}
    two = sorted(n for n, v in rates.items() if len(v) > 1)
    r.eq("RAWs played at two rates (name, bytes)", [(n, size[n]) for n in two], [("3014", 91968), ("44", 14442)])
    low = [n for n, v in rates.items() if min(v) == 11025]
    high = [n for n, v in rates.items() if min(v) == 22050]
    r.eq("11,025 Hz class: RAWs, bytes (a two-rate RAW counts at the lower rate)",
         (len(low), sum(size[n] for n in low)), (520, 11244180))
    r.eq("22,050 Hz class: RAWs, bytes", (len(high), sum(size[n] for n in high)), (267, 16349792))
    shared = Counter(e.raw.name for e in fx.effects.values() if e.raw)
    r.eq("RAWs shared by 2-4 SFX ids, maximum sharing", (sum(n > 1 for n in shared.values()), max(shared.values())),
         (109, 4), erratum=(108, 4))
    looped = [e for e in fx.effects.values() if e.sfx.loop_start >= 0 and e.raw]
    r.eq("resolvable looped records, with loopStart inside the sample",
         (len(looped), sum(e.sfx.loop_start < e.raw.size for e in looped)), (29, 29))
    means = [float(np.frombuffer(archive.body(e), np.uint8).mean()) for e in raws]
    r.eq("RAWs with mean byte value in [120, 136]", sum(120 <= m <= 136 for m in means), 789)
    mids = {e.id: snd.parse_mid(archive.body(e), f"MID {e.name}") for e in archive.of_type("MID")}
    r.eq("MID: count, formats, divisions, tracks by id",
         (len(mids), sorted({m.format for m in mids.values()}), sorted({m.division for m in mids.values()}),
          [mids[i].tracks for i in sorted(mids)]), (12, [1], [480], [8, 9, 8, 9, 8, 8, 10, 9, 10, 11, 8, 10]))
    wavs = {e.name: snd.parse_wav(archive.body(e), f"WAV {e.name}") for e in archive.of_type("WAV")}
    r.eq("WAV (name, rate, data bytes)", sorted((n, w.rate, len(w.samples)) for n, w in wavs.items()),
         [("GT", 22050, 296320), ("LOGO", 11025, 265463)])
    tmb = snd.parse_tmb(archive.get_name("TMB", "GMTIMBRE"))
    r.eq("TMB non-zero patches", sum(any(p) for p in tmb), 253)


def gui_archive(x, r):
    r.section("GUI.RFF (src-inventory.md section 4)")
    a = x.rff("GUI.RFF")
    bitmaps = {e.name: gui.parse_qbm(a.body(e), f"QBM {e.name}") for e in a.of_type("QBM")}
    r.eq("QBM (name, width, height, type, transparent)",
         sorted((n, b.pixels.shape[1], b.pixels.shape[0], b.type, b.transparent) for n, b in bitmaps.items()),
         [("DNARROW", 5, 4, 1, 255), ("MOUSE1", 11, 11, 1, 255), ("UPARROW", 5, 4, 1, 255)])
    fonts = {e.name: gui.parse_qfn(a.body(e), f"QFN {e.name}") for e in a.of_type("QFN")}
    r.eq("QFN (name, baseline, non-empty glyphs, first, last)",
         sorted((n, f.baseline, sum(g[0].size > 0 for g in f.glyphs.values()),
                 min(k for k, g in f.glyphs.items() if g[0].size), max(k for k, g in f.glyphs.items() if g[0].size))
                for n, f in fonts.items()), [("FONT1", 6, 94, 33, 127), ("FONT2", 6, 94, 33, 127)])
    menu = ini.Ini(a.get_name("MNU", "MATT"), "MNU MATT")
    r.eq("MNU sections", [name for name, _ in menu.sections.values()],
         ["TEN", "DWANGO", "RTIME", "ENGAGE", "HEAT", "KALI", "MPATH"])


def game_tables(x, r):
    r.section("INI (src-ini.md)")
    want = {"blood": (592, 76, 61, 389, 67, [8, 9, 8, 9, 11, 9]), "cryptic": (180, 51, 17, 94, 19, [10, 4])}
    blood_rff, sounds_rff = x.rff("BLOOD.RFF"), x.rff("SOUNDS.RFF")
    levels = []
    for game in ("blood", "cryptic"):
        doc = x.ini(game)
        episodes, unused = x.game_table(game)
        c = doc.counts
        r.eq(f"{game}: lines, comments, sections, key lines, empty lines, maps per episode",
             (c["lines"], c["comments"], c["sections"], c["keys"], c["empty"], [len(e.levels) for e in episodes]),
             want[game], erratum=want[game][:4] + (want[game][4] - 1,) + want[game][5:])
        r.eq(f"{game}: bare lines, sections no episode names", (c["bare"], list(unused)), (0, []))
        r.eq(f"{game}: every line is a comment, section, key or empty",
             c["comments"] + c["sections"] + c["keys"] + c["empty"] + c["bare"], c["lines"])
        for e in episodes:
            for lv in e.levels:
                levels.append((game, lv))
                if game == "blood":
                    found = blood_rff.find_name("MAP", lv.name) is not None
                else:
                    found = x.has(f"cryptic/{lv.name}.map")
                if not found:
                    r.eq(f"{game}: map {lv.name} exists", False, True)
    b, _ = x.game_table("blood")
    r.eq("Blood episode titles", [e.title for e in b],
         ["The Way of All Flesh", "Even Death May Die", "Farewell to Arms", "Dead Reckoning", "BloodBath",
          "Post Mortem"])
    r.eq("Blood: BloodBathOnly episodes; CutSceneA level (0-based) of episode 4", ([e.number for e in b if e.bloodbath_only],
                                                                                  b[3].cutscene_a_level), ([5], 7))
    r.eq("maps in both INIs; with a Song; with a Track; with neither",
         (len(levels), sum(bool(lv.song) for _, lv in levels), sum(lv.track > 0 for _, lv in levels),
          sorted(lv.name.upper() for _, lv in levels if not lv.song and lv.track <= 0)),
         (68, 61, 62, ["E1M5", "E3M2", "E4M5", "E4M6", "E4M7", "E4M9"]))
    r.eq("every Song is a MID resource; every MID is named",
         ({lv.song.upper() for _, lv in levels if lv.song} == {e.name for e in sounds_rff.of_type("MID")}), True)
    r.eq("maps per CD track 2..9", [sum(lv.track == t for _, lv in levels) for t in range(2, 10)],
         [2, 5, 1, 10, 14, 9, 9, 12])
    r.eq("every Track has blood%02i.ogg", all(x.has(f"blood{lv.track:02d}.ogg") for _, lv in levels if lv.track > 0), True)
    r.eq("maps with neither EndingA nor EndingB", sum(lv.ending_a == -1 and lv.ending_b == -1 for _, lv in levels), 20,
         erratum=21)
    msgs = [(lv.name, len(lv.messages), sum(bool(m) for m in lv.messages.values())) for g, lv in levels if lv.messages]
    r.eq("Message keys: maps, keys, non-empty", (len(msgs), sum(m[1] for m in msgs), sum(m[2] for m in msgs)),
         (13, 34, 32))
    r.eq("e1m1: title, song, track, EndingA, EndingB, message numbers",
         (b[0].levels[0].title, b[0].levels[0].song, b[0].levels[0].track, b[0].levels[0].ending_a,
          b[0].levels[0].ending_b, sorted(b[0].levels[0].messages)),
         ("Cradle to Grave", "UNHOLY", 3, 2, 2, [1, 2, 3, 5, 6, 7, 8, 9, 11]))
    r.eq("RFF MAPs no INI names", sorted({e.name for e in blood_rff.of_type("MAP")}
                                         - {lv.name.upper() for g, lv in levels if g == "blood"}), ["BB9"])


def files(x, r):
    r.section("files of the extract (src-inventory.md section 1)")
    names = x.names()
    r.eq("files, bytes", (len(names), sum(len(x.file(n)) for n in names)), (51, 106187339))
    read = set(n.lower() for n in ("BLOOD.RFF", "sounds.rff", "GUI.RFF", "tables.dat", "surface.dat", "voxel.dat",
                                   "blood.ini", "cryptic/CRYPTIC.INI"))
    read |= {n for n in names if src_art.FILE_NAME.match(n.rsplit("/", 1)[-1])}
    rest = Counter(n.rsplit(".", 1)[-1] for n in names if n not in read)
    r.eq("files no reader of this slice opens, by extension", dict(sorted(rest.items())), {"map": 14, "ogg": 8, "ogv": 1})


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--root", default=DEFAULT_ROOT)
    ns = ap.parse_args(argv)
    x, r = Extract(ns.root), Report()
    for part in (files, archives, art, colours, tables, voxels, sounds, gui_archive, game_tables):
        part(x, r)
    print(f"\ninventory: {'MISMATCH' if r.bad else 'PASS'} ({r.rows} quantities: {r.rows - r.bad - r.errata} equal the "
          f"specifications, {r.errata} are reported specification errata, {r.bad} unexplained)")
    return 1 if r.bad else 0


if __name__ == "__main__":
    sys.exit(main())
