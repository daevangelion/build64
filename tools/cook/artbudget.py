# SPDX-License-Identifier: MIT
"""Art budget of the whole-game tile store: its bytes and TMEM pieces split
by what the tiles are used for, the same at reduced resolution, and the
opacity masks split the same way.

    python3 -m tools.cook.artbudget --out DIR [--data EXTRACT] [--fixtures DIR]
                                    [--cache DIR] [--sheets] [--jobs N]

The store is rebuilt with the pack cook's own rules (n64_pack.cook with
--tiles all: n64_map.Usage over every map, n64_tiles.Store). A tile's use
comes from data only: the maps (surfaces, sky, placed sprites by status
list), every SEQ and QAV, the front end's tables (n64_ui), the HUD tiles
docs/specs/blood-view.md section 5 names, and the sprites live in the
oracle's key records (fixtures, docs/specs/oracle-fixtures.md 13, 14),
which show what the game creates during play. Tiles the game names only in
its code and that no oracle record shows stay "unreferenced": that class is
an upper bound of the unreachable tiles.

Everything written to DIR is derived from game data: DIR must be outside
the repository.
"""
import argparse
from collections import Counter, defaultdict
import hashlib
import json
import multiprocessing
import os
import pathlib
import sys

import numpy as np

from . import CONTENT, DATA as _DATA, FIXTURES as _FIXTURES
from . import blood_map, blood_qav, blood_seq, n64_map, n64_masks, n64_tiles, n64_ui, tilefmt, tilescale
from .blood import fire
from .blood import tiles as blood_tiles
from .blood.source import Extract

DATA = str(_DATA)
FIXTURES = str(_FIXTURES)
CACHE = str(CONTENT / f"tiles-v{n64_tiles.TEXEL_VERSION}")
TILESETS = ("blood", "cryptic")
CLASSES = ("world", "sky", "actor", "pickup", "decor", "effect", "weapon/HUD", "font/menu", "PC 2D only", "unreferenced")
WORLD_SPRITES = ("actor", "pickup", "decor", "effect")
TABLE_ORDER = ("actor", "weapon/HUD", "font/menu", "pickup", "decor", "effect", "PC 2D only")
WEAPON_QAVS = 256            # QAV ids below: the first-person weapons; from 256: the PC game's help, credits and menu
                             # animations, which the cart's front end (n64_ui) does not draw
NEAR = 256.0                 # map units: a nominal closest view of a surface or sprite (about the player's own width)
# Status lists of sprites in the map files (src-map.md 11): 6 monsters, 3 things picked up; the rest scenery,
# destructible objects, traps. Lists the game fills during play hold what it creates: counted as effects.
STAT_ACTOR, STAT_PICKUP, MAP_STATS = 6, 3, (0, 3, 4, 6, 10, 11, 12, 16)
ACTOR_SEQ_BLOCK = 16          # SEQ ids from 16 * 256: one block of 256 per monster or player kind; below: effects, things
# HUD and view-layer tiles of blood-view.md 5.2-5.5 (status bar, digits, gauges, keys, inventory, overlays, border).
HUD_TILES = ([2200, 2201, 2173, 2202, 2207, 2208, 2209, 2260, 2229, 2569, 2564, 2566, 2568, 2560, 2559, 2319, 2101,
              2344, 2346, 2347, 2358, 253] + list(range(2190, 2200)) + list(range(2240, 2250))
             + list(range(2230, 2240)) + list(range(2250, 2260)) + list(range(2220, 2226)))
FOCAL = 160.0                 # screen columns per unit of slope at 320 wide, 90 degrees (build-render.md)
# Budgets compared: per class "half" (stored size halved in each direction), "capN" (halved, at most twice,
# only until the tile needs at most N pieces), "drop"; a class not named is kept as stored.
NEVER_DRAWN = {"PC 2D only": "drop", "unreferenced": "drop"}
SCENARIOS = (
    ("A as stored", {}),
    ("B without tiles nothing draws", NEVER_DRAWN),
    ("C B, actors and effects half, decor at most 2 pieces", {**NEVER_DRAWN, "actor": "half", "effect": "half", "decor": "cap2"}),
    ("D B, actors, decor and effects half", {**NEVER_DRAWN, "actor": "half", "effect": "half", "decor": "half"}),
    ("E B, actors, decor and effects at most 2 pieces", {**NEVER_DRAWN, "actor": "cap2", "effect": "cap2", "decor": "cap2"}),
    ("F B, actors, decor and effects at most 1 piece", {**NEVER_DRAWN, "actor": "cap1", "effect": "cap1", "decor": "cap1"}),
    ("G every class half", {name: "half" for name in CLASSES}),
)
SPRITE = np.dtype([("index", "<i4"), ("x", "<i4"), ("y", "<i4"), ("z", "<i4"), ("cstat", "<u2"), ("picnum", "<i2"),
                   ("shade", "i1"), ("pal", "u1"), ("clipdist", "u1"), ("filler", "u1"), ("xrepeat", "u1"),
                   ("yrepeat", "u1"), ("xoffset", "i1"), ("yoffset", "i1"), ("sectnum", "<i2"), ("statnum", "<i2"),
                   ("ang", "<i2"), ("owner", "<i2"), ("xvel", "<i2"), ("yvel", "<i2"), ("zvel", "<i2"),
                   ("lotag", "<i2"), ("hitag", "<i2"), ("extra", "<i2"), ("velocity", "<i4", 3), ("health", "<i4")])
CSTAT_HITSCAN, CSTAT_INVISIBLE = 0x100, 0x8000
HIDDEN_SHARE, HIDDEN_SAMPLES = 0.99, 50   # a sprite kind the game hides: this share of at least this many oracle samples


def key_records(path):
    """(tick, player fields, sprite blocks) of every record of a key-record
    file (oracle-fixtures.md 13): each record is complete on its own."""
    data = pathlib.Path(path).read_bytes()
    if data[:4] != b"B64K":
        raise ValueError(f"{path}: not a key-record file")
    np_fields, block, records = (int(v) for v in np.frombuffer(data, "<i4", 3, 16))
    if block != SPRITE.itemsize:
        raise ValueError(f"{path}: sprite block of {block} bytes")
    at = 32
    for _ in range(records):
        tick = int(np.frombuffer(data, "<i4", 1, at)[0])
        player = np.frombuffer(data, "<i4", np_fields, at + 48)
        at += 48 + 4 * np_fields + 8 + 4
        count = int(np.frombuffer(data, "<i4", 1, at)[0])
        sprites = np.frombuffer(data, SPRITE, count, at + 4)
        at += 4 + count * block
        for size in (4, 16, 12):
            at += 4 + size * int(np.frombuffer(data, "<i4", 1, at)[0])
        at += 8
        yield tick, player, sprites
    if at != len(data):
        raise ValueError(f"{path}: {len(data) - at} bytes after the last record")


def oracle_samples(fixtures):
    """Per tile set, the live sprites of every oracle key record:
    structured rows with the distance to the player's sprite."""
    out = {name: [] for name in TILESETS}
    files = 0
    for path in sorted(pathlib.Path(fixtures, "trace").glob("*/*.k300")):
        tileset = "cryptic" if path.parent.name.startswith("cp") else "blood"
        files += 1
        for _, player, sprites in key_records(path):
            keep = sprites[sprites["index"] != player[41]]
            dist = np.hypot(keep["x"] - float(player[0]), keep["y"] - float(player[1]))
            out[tileset].append((keep, dist))
    return {name: (np.concatenate([s for s, _ in rows]), np.concatenate([d for _, d in rows])) if rows
            else (np.zeros(0, SPRITE), np.zeros(0)) for name, rows in out.items()}, files


class Uses:
    """What the data says about one tile set's tiles."""

    def __init__(self, tiles):
        self.tiles = tiles
        self.usage = n64_map.Usage()            # as the pack cook: repeat, sky, sprites, pals
        self.sets = {name: set() for name in CLASSES}
        self.placed = {}                        # tile -> class of the sprites showing it in the maps or the oracle
        self.replaced = set()                   # Cryptic Passage: tiles that differ from the base game's
        self.hit = set()                        # tiles on a sprite with the hit-scan flag, or on a masked wall
        self.repeats = defaultdict(list)        # tile -> (xrepeat, yrepeat) of sprites showing it
        self.near = defaultdict(list)           # tile -> (distance, xrepeat) samples from the oracle
        self.walls = []                         # (tile, map units per source texel along the wall)

    def family(self, num):
        return blood_tiles.family(self.tiles, int(num))

    def add(self, name, num, views=True):
        fam = self.family(num) if views else set(n64_map.animation_frames(self.tiles, int(num))) & set(self.tiles.tiles)
        self.sets[name] |= fam
        return fam

    def sprite(self, statnum, record):
        name = ("actor" if statnum == STAT_ACTOR else "pickup" if statnum == STAT_PICKUP
                else "decor" if statnum in MAP_STATS else "effect")
        fam = self.add(name, record["picnum"])
        if record["cstat"] & CSTAT_HITSCAN:
            self.hit |= fam
        for num in fam:
            self.repeats[num].append((int(record["xrepeat"]), int(record["yrepeat"])))
            old = self.placed.get(num)
            if old is None or WORLD_SPRITES.index(name) < WORLD_SPRITES.index(old):
                self.placed[num] = name
        return fam

    def of(self, num):
        """The class of a tile's sprite version: the first that names it. A
        Cryptic Passage tile that replaces a base tile is what its own maps
        make of it: the sequences and animations were made for the base art."""
        if num in self.replaced and num in self.placed:
            return self.placed[num]
        for name in TABLE_ORDER:
            if num in self.sets[name]:
                return name
        return "unreferenced"


def hidden_kinds(samples):
    """(statnum, type) of map sprites the game never shows: logic objects it
    marks invisible (link points, markers, generators). From the oracle's
    records, where the game has already set that bit."""
    seen = Counter()
    hidden = Counter()
    for sprites, _ in samples.values():
        kinds = np.stack((sprites["statnum"], sprites["lotag"]), axis=1)
        rows, inverse = np.unique(kinds, axis=0, return_inverse=True)
        total = np.bincount(inverse.ravel(), minlength=len(rows))
        gone = np.bincount(inverse.ravel(), weights=(sprites["cstat"] & CSTAT_INVISIBLE) != 0, minlength=len(rows))
        for (stat, kind), n, g in zip(rows.tolist(), total.tolist(), gone.tolist()):
            seen[stat, kind] += n
            hidden[stat, kind] += int(g)
    return {k for k, n in seen.items() if n >= HIDDEN_SAMPLES and hidden[k] >= HIDDEN_SHARE * n}


def gather(extract, fixtures):
    uses = {name: Uses(extract.tileset(name)) for name in TILESETS}
    base = uses["blood"].tiles
    uses["cryptic"].replaced = {
        num for num, tile in uses["cryptic"].tiles.tiles.items()
        if base.get(num) is None or base.get(num).pixels.shape != tile.pixels.shape
        or not np.array_equal(base.get(num).pixels, tile.pixels)}
    samples, files = oracle_samples(fixtures) if fixtures else ({n: (np.zeros(0, SPRITE), np.zeros(0)) for n in TILESETS}, 0)
    hidden = hidden_kinds(samples)
    for name, source, data in blood_map.all_maps(extract):
        u = uses["cryptic" if source == "CP" else "blood"]
        m = blood_map.read(data, name)
        u.usage.merge(n64_map.Usage().scan(m, u.tiles.tiles))
        for w in m.map.walls:
            if w.nextsector >= 0 and w.cstat & (16 | 32):
                u.hit |= u.add("world", w.overpicnum, views=False)
            end = m.map.walls[w.point2]
            if w.xrepeat:
                u.walls.append((w.picnum, float(np.hypot(end.x - w.x, end.y - w.y)) / (8.0 * w.xrepeat)))
        for p in m.map.sprites:
            if not p.cstat & CSTAT_INVISIBLE and (p.statnum, p.lotag) not in hidden:
                u.sprite(p.statnum, {"picnum": p.picnum, "cstat": p.cstat, "xrepeat": p.xrepeat, "yrepeat": p.yrepeat})
    seqs = [(ident, blood_seq.read(data, name)) for ident, name, data in blood_seq.all_seqs(extract)]
    qavs = [(ident, blood_qav.read(data, name)) for ident, name, data in blood_qav.all_qavs(extract)]
    for name, u in uses.items():
        u.sets["world"] = set(u.usage.repeat)
        u.sets["sky"] = set(u.usage.sky)
        for ident, seq in seqs:
            for num in blood_seq.tiles(seq):
                u.add("actor" if ident >> 8 >= ACTOR_SEQ_BLOCK else "effect", num)
        for ident, qav in qavs:
            for num in blood_qav.tiles(qav):
                u.add("weapon/HUD" if ident < WEAPON_QAVS else "PC 2D only", num, views=False)
        for num in HUD_TILES:
            u.add("weapon/HUD", num, views=False)
        for first, _ in n64_ui.FONTS:
            u.sets["font/menu"] |= {n for n in range(first, first + n64_ui.GLYPHS) if u.tiles.get(n) is not None}
        for tile, *_ in n64_ui.LOOK_PICTURES.values():
            u.add("font/menu", tile, views=False)
        sprites, dist = samples[name]
        seen = sprites[(sprites["cstat"] & CSTAT_INVISIBLE) == 0]
        seen_dist = dist[(sprites["cstat"] & CSTAT_INVISIBLE) == 0]
        rows = np.unique(seen[["picnum", "statnum", "cstat", "xrepeat", "yrepeat"]])
        for row in rows:
            u.sprite(int(row["statnum"]), row)
        order = np.argsort(seen["picnum"], kind="stable")
        pics, starts = np.unique(seen["picnum"][order], return_index=True)
        for pic, group in zip(pics, np.split(order, starts[1:])):
            pairs = list(zip(seen_dist[group].tolist(), seen["xrepeat"][group].tolist()))
            for num in u.family(pic):
                u.near[num].extend(pairs)
    return uses, files


def rebuild(extract, uses, cache, limit=n64_tiles.ERROR_LIMIT):
    """The whole-game store as n64_pack.cook builds it: rows of (tile set,
    tile, version "sprite"/"surface", Cooked, new to the store, pals,
    pixels) and the store."""
    colours = extract.colours()
    looks = {pal: tilefmt.Lookup(colours.shade0(pal)) for pal in colours.lookups}
    store = n64_tiles.Store(looks, limit, pathlib.Path(cache) if cache else None)
    rows = []
    for name in TILESETS:
        u = uses[name]
        tiles, usage = u.tiles.tiles, u.usage
        stars = {num for num in usage.sky - usage.repeat if n64_tiles.star_field(tiles[num].pixels, colours.base)}
        surfaces = (usage.repeat | usage.sky) - stars
        for num in sorted(tiles):
            pals = sorted(p for p in usage.pals.get(num, {0}) if p in looks)
            pixels = fire.frames(extract, 1)[0] if num == fire.TILE else tiles[num].pixels
            surface = num in surfaces
            sprite = not surface or num in usage.sprites
            versions = [("surface", True)] if not sprite else [("sprite", False)] + ([("surface", True)] if surface else [])
            for version, as_surface in versions:
                before = store.stats["tiles"]
                item = store.add(pixels, pals, surface=as_surface)
                if item is None:
                    break
                rows.append(dict(set=name, num=num, version=version, cooked=item[1],
                                 new=store.stats["tiles"] > before, pals=tuple(pals), pixels=pixels))
    return rows, store, looks


def class_of(uses, row):
    u = uses[row["set"]]
    if row["version"] == "surface":
        return "world" if row["num"] in u.usage.repeat else "sky"
    name = u.of(row["num"])
    if name == "unreferenced" and row["num"] in u.usage.sky:
        return "sky"            # a star-field sky keeps only its sprite version
    return name


def cooked_bytes(cooked):
    return sum(len(p) for p in cooked.pieces)


def half_size(n):
    return max(1, (n + 1) // 2)


# Names of the use classes in the pack cook's --art option.
ART_NAMES = {"world": "world", "sky": "sky", "actor": "actor", "pickup": "pickup", "decor": "decor",
             "effect": "effect", "weapon": "weapon/HUD", "front": "font/menu", "pc2d": "PC 2D only",
             "unreferenced": "unreferenced"}
MAX_SHIFT = 2                 # a tile is stored at 1/2 or 1/4 of its size at most
DROP = "drop"
ROWS = "rows"                 # --art CLASS=rows:N: the height alone halved once, when that brings it to N pieces


def parse_art(text):
    """--art CLASS=RULE[,CLASS=RULE...]: RULE is drop, or SCALE[:PIECES]
    with SCALE 1, 1/2 or 1/4 (the stored size of the class's tiles in each
    direction) and PIECES the most pieces a sprite version may have (it is
    halved further, to 1/4 at most, until it has no more), or rows:PIECES (a
    sprite version of more pieces has its height alone halved once when
    that leaves it at most PIECES, else it is kept as stored: pieces are
    whole rows). Returns {class: "drop", (halvings, pieces or 0) or ("rows",
    pieces)}."""
    rules = {}
    for item in filter(None, text.split(",")):
        name, _, rule = item.partition("=")
        if name not in ART_NAMES or not rule:
            raise ValueError(f"--art {item}: expected CLASS=RULE with CLASS one of {', '.join(ART_NAMES)}")
        if rule == DROP:
            rules[ART_NAMES[name]] = DROP
            continue
        scale, _, cap = rule.partition(":")
        if scale == ROWS:
            if not (cap.isdigit() and int(cap) > 0):
                raise ValueError(f"--art {item}: expected rows:PIECES")
            rules[ART_NAMES[name]] = (ROWS, int(cap))
            continue
        if scale not in ("1", "1/2", "1/4") or (cap and not (cap.isdigit() and int(cap) > 0)):
            raise ValueError(f"--art {item}: expected drop, rows:PIECES, or 1, 1/2 or 1/4, optionally :PIECES")
        rules[ART_NAMES[name]] = (("1", "1/2", "1/4").index(scale), int(cap or 0))
    return rules


class Plan:
    """The pack cook's --art option: which rule a tile's version falls under."""

    def __init__(self, extract, fixtures, rules):
        self.rules = rules
        self.uses, self.files = gather(extract, fixtures)
        self.counts = Counter()
        self.reduced = []         # the rows rule's tiles: [tile set, tile, width, height, pieces, pieces after]

    def rule(self, tileset, num, version):
        """None (as stored), "drop", or (halvings, pieces)."""
        if num == fire.TILE:
            return None           # rewritten by the game at run time
        return self.rules.get(self.use(tileset, num, version))

    def use(self, tileset, num, version):
        return class_of(self.uses, {"set": tileset, "num": num, "version": version})


def reduced(pixels, lookup, shift, size=None):
    """A tile's picture at 1/2^shift of size (w, h) (default: its own) in
    each direction, in the palette indices it already uses."""
    pixels = np.asarray(pixels, np.uint8)
    w, h = size or (pixels.shape[1], pixels.shape[0])
    for _ in range(shift):
        w, h = half_size(w), half_size(h)
    return pixels if (h, w) == pixels.shape else tilescale.resample(pixels, lookup, w, h)


_STATE = {}


def _init(data):
    colours = Extract(data).colours()
    _STATE["looks"] = {pal: tilefmt.Lookup(colours.shade0(pal)) for pal in colours.lookups}


def reduce_job(job):
    """One tile at 1/2 (and 1/4) of its stored size in each direction:
    bytes, pieces, format, and the error the reduction adds, measured
    against the source at its own size under bilinear enlargement."""
    version, pixels, pals, width, height = job
    looks = _STATE["looks"]
    source = n64_tiles.surface_period(pixels) if version == "surface" else np.asarray(pixels, np.uint8)
    out = []
    for shift in (0, 1, 2):
        w, h = width, height
        for _ in range(shift):
            w, h = half_size(w), half_size(h)
        small = source if (h, w) == source.shape else tilescale.resample(source, looks[0], w, h)
        stats, flips = (((0.0, 0.0, 0.0, 0.0), 0.0) if small is source
                        else tilescale.enlarge_error(source, small, looks[0]))
        if shift == 0:
            out.append(dict(w=w, h=h, mean=stats[0], p95=stats[1], flips=flips))
            continue
        cooked = (n64_tiles.cook_surface(small, looks, pals) if version == "surface"
                  else n64_tiles.cook_tile(small, looks, pals))
        if cooked is None:
            out.append(dict(w=w, h=h, bytes=0, pieces=0, fmt="empty", mean=stats[0], p95=stats[1], flips=flips))
        else:
            out.append(dict(w=cooked.width, h=cooked.height, bytes=cooked_bytes(cooked), pieces=len(cooked.pieces),
                            fmt=n64_tiles.FMT_NAMES[cooked.fmt], mean=stats[0], p95=stats[1], flips=flips))
    return out


def reductions(rows, data, jobs):
    work = [(r["version"], r["pixels"], r["pals"], r["cooked"].width, r["cooked"].height) for r in rows if r["new"]]
    if jobs <= 1:
        _init(data)
        return [reduce_job(job) for job in work]
    with multiprocessing.get_context("spawn").Pool(jobs, _init, (data,)) as pool:
        return pool.map(reduce_job, work, chunksize=8)


def mask_split(uses):
    """Distinct mask bitmaps as n64_masks stores them (Blood's first, then
    Cryptic Passage's new ones): (bytes, classes of the tiles sharing it,
    whether one of them is a hit-scan target seen in the data)."""
    seen = {}
    for name in TILESETS:
        u = uses[name]
        for num, tile in sorted(u.tiles.tiles.items()):
            mask = np.asarray(tile.pixels) == 255
            if not mask.any() or mask.all():
                continue
            bits = n64_masks.mask_bits(tile.pixels)
            entry = seen.setdefault(bits, [len(bits), set(), False])
            names = {u.of(num)}
            if num in u.usage.repeat:
                names.add("world")
            if num in u.usage.sky:
                names.add("sky")
            if len(names) > 1:
                names.discard("unreferenced")
            entry[1] |= names
            entry[2] = entry[2] or num in u.hit
    return list(seen.values())


def table(out, head, rows):
    text = [[f"{v:,}" if isinstance(v, int) else f"{v:.2f}" if isinstance(v, float) else str(v) for v in r] for r in rows]
    width = [max(len(str(h)), *(len(t[i]) for t in text)) if text else len(str(h)) for i, h in enumerate(head)]
    out("  " + "  ".join(str(h).rjust(width[i]) for i, h in enumerate(head)))
    for t in text:
        out("  " + "  ".join(t[i].rjust(width[i]) for i in range(len(head))))


def mib(n):
    return n / 2 ** 20


def _stored(r, rule):
    """(bytes, pieces) of a cooked tile under a scenario rule."""
    levels = [(cooked_bytes(r["cooked"]), len(r["cooked"].pieces))] + [(d["bytes"], d["pieces"]) for d in r["reduced"][1:]]
    if rule == "keep":
        return levels[0]
    if rule == "half":
        return levels[1]
    return next((level for level in levels if level[1] <= int(rule[3:])), levels[-1])


def scenarios(out, by):
    out("\n--- budgets (bytes, MB of 10^6 bytes, pieces; voxel model impostors not included) ---")
    body = []
    for title, rules in SCENARIOS:
        size = pieces = 0
        for name in CLASSES:
            if rules.get(name) != "drop":
                for r in by.get(name, []):
                    b, p = _stored(r, rules.get(name, "keep"))
                    size += b
                    pieces += p
        body.append([title, size, size / 1e6, pieces])
    table(out, ["budget", "bytes", "MB", "pieces"], body)


def report(out, uses, rows, store, reduced, files):
    out(f"whole-game tile store rebuilt: {store.stats['tiles']:,} cooked tiles, {store.stats['pieces']:,} pieces, "
        f"{len(store.blob):,} texel bytes (voxel model impostors not included); {store.stats['shared']:,} shared; "
        f"oracle key-record files read: {files}")
    new = [r for r in rows if r["new"]]
    for r, red in zip(new, reduced):
        r["reduced"] = red
    by = defaultdict(list)
    for r in new:
        by[r["class"]].append(r)
    out("\n--- store by use (a cooked tile is counted once, under its first owner) ---")
    body, total = [], Counter()
    for name in CLASSES:
        sel = by.get(name, [])
        b = sum(cooked_bytes(r["cooked"]) for r in sel)
        p = sum(len(r["cooked"].pieces) for r in sel)
        fmt = Counter(n64_tiles.FMT_NAMES[r["cooked"].fmt] for r in sel)
        h1b, h1p = sum(r["reduced"][1]["bytes"] for r in sel), sum(r["reduced"][1]["pieces"] for r in sel)
        h2b, h2p = sum(r["reduced"][2]["bytes"] for r in sel), sum(r["reduced"][2]["pieces"] for r in sel)
        add1 = sorted(r["reduced"][1]["mean"] for r in sel) or [0.0]
        add2 = sorted(r["reduced"][2]["mean"] for r in sel) or [0.0]
        multi = sum(len(r["cooked"].pieces) > 1 for r in sel)
        body.append([name, len(sel), fmt.get("CI4", 0), fmt.get("CI8", 0), fmt.get("I4", 0) + fmt.get("IA4", 0), b, mib(b),
                     p, multi, h1b, mib(h1b), h1p, add1[len(add1) // 2], add1[int(len(add1) * 0.9)],
                     h2b, mib(h2b), h2p, add2[len(add2) // 2]])
        for key, value in (("tiles", len(sel)), ("bytes", b), ("pieces", p), ("h1b", h1b), ("h1p", h1p), ("h2b", h2b),
                           ("h2p", h2p), ("multi", multi)):
            total[key] += value
    body.append(["total", total["tiles"], "", "", "", total["bytes"], mib(total["bytes"]), total["pieces"], total["multi"],
                 total["h1b"], mib(total["h1b"]), total["h1p"], "", "", total["h2b"], mib(total["h2b"]), total["h2p"], ""])
    table(out, ["class", "tiles", "CI4", "CI8", "I/IA4", "bytes", "MiB", "pieces", ">1 piece", "half bytes", "MiB",
                "pieces", "added med", "added p90", "quarter bytes", "MiB", "pieces", "added med"], body)
    out("  half / quarter: the stored size halved once / twice in each direction, recooked by the same rules; "
        "added: mean CIE76 against the source at its own size, bilinear enlargement, median and 90th percentile "
        "of the class's tiles")
    out("\n--- how large the sprites are drawn (320 wide, 90 degrees: a texel of a sprite at xrepeat r covers "
        "r * 40 / distance columns) ---")
    body = []
    near_bytes = near_saved = 0
    for name in WORLD_SPRITES:
        nums = {(r["set"], r["num"]) for r in by.get(name, [])}
        repeats = [x for s, n in nums for x, _ in uses[s].repeats.get(n, ())]
        pairs = [(d, x) for s, n in nums for d, x in uses[s].near.get(n, ())]
        for r in by.get(name, []):
            # stored at the size one texel per column needs at the nominal closest view, by the largest repeat in use
            seen = uses[r["set"]].repeats.get(r["num"])
            scale = min(1.0, max(max(pair) for pair in seen) * FOCAL / 4 / NEAR) if seen else 1.0
            near_bytes += cooked_bytes(r["cooked"])
            near_saved += int(cooked_bytes(r["cooked"]) * (1.0 - scale * scale))
        if not repeats or not pairs:
            body.append([name, len(nums), 0, "-", "-", "-", "-", "-", "-", "-"])
            continue
        d = np.array([p[0] for p in pairs])
        x = np.array([p[1] for p in pairs], float)
        close = d < 4096
        px = x[close] * (FOCAL / 4) / np.maximum(d[close], 1.0)
        body.append([name, len(nums), int(close.sum()), float(np.median(repeats)),
                     float(np.median(repeats)) * FOCAL / 4 / NEAR, float(np.median(d[close])), float(np.median(px)),
                     100.0 * float(np.mean(px > 0.5)), 100.0 * float(np.mean(px > 1.0)), 100.0 * float(np.mean(px > 2.0))])
    table(out, ["class", "tiles", "oracle samples < 4096 units", "median xrepeat", f"columns per texel at {NEAR:g} units",
                "median distance", "median columns per texel", "% samples > 0.5", "% > 1", "% > 2"], body)
    out(f"  sprites stored for one texel per column at {NEAR:g} units (largest repeat in the maps and the oracle): "
        f"{near_saved:,} of {near_bytes:,} bytes saved (estimate by area)")
    world = {(r["set"], r["num"]): r["cooked"] for r in by.get("world", [])}
    native, stored = [], []
    for name, u in uses.items():
        for num, units in u.walls:
            c = world.get((name, num)) or world.get(("blood", num))
            if c is not None:
                native.append(units)
                stored.append(units * n64_tiles.pow2_at_least(c.src_width) / c.width)
    if native:
        native, stored = np.array(native), np.array(stored)
        out(f"  walls ({len(native):,}): a source texel is {np.median(native):.1f} map units wide (median; 10th percentile "
            f"{np.percentile(native, 10):.1f}), a stored texel {np.median(stored):.1f}: {np.median(stored) * FOCAL / NEAR:.1f} "
            f"columns at {NEAR:g} units, one column at {np.median(stored) * FOCAL:,.0f} units; at half size one column "
            f"at {2 * np.median(stored) * FOCAL:,.0f} units")
    out("\n--- largest tiles by pieces, per class (set tile WxH format pieces -> pieces at half) ---")
    for name in CLASSES:
        sel = sorted(by.get(name, []), key=lambda r: (-len(r["cooked"].pieces), r["num"]))[:10]
        out(f"  {name}: " + "; ".join(
            f"{r['num']}{'c' if r['set'] == 'cryptic' else ''} {r['cooked'].src_width}x{r['cooked'].src_height} "
            f"{n64_tiles.FMT_NAMES[r['cooked'].fmt]} {len(r['cooked'].pieces)}->{r['reduced'][1]['pieces']}" for r in sel))
    scenarios(out, by)
    same = {num for num, tile in uses["cryptic"].tiles.tiles.items() if num not in uses["cryptic"].replaced}
    twice = [r for r in new if r["set"] == "cryptic" and r["num"] in same
             and uses["blood"].usage.pals.get(r["num"], {0}) != uses["cryptic"].usage.pals.get(r["num"], {0})
             and (r["version"] == "surface") == (r["num"] in uses["blood"].usage.repeat | uses["blood"].usage.sky)]
    out(f"  art identical in both tile sets cooked a second time because the two map sets use other palette swaps "
        f"with it: {len(twice):,} tiles, {sum(cooked_bytes(r['cooked']) for r in twice):,} bytes "
        f"({sum(cooked_bytes(r['cooked']) for r in twice if r['class'] == 'unreferenced'):,} of them unreferenced)")


def report_masks(out, uses):
    bitmaps = mask_split(uses)
    out(f"\n--- opacity masks: {len(bitmaps):,} distinct bitmaps, {sum(b[0] for b in bitmaps):,} bytes ---")
    order = ("actor", "pickup", "decor", "effect", "world", "sky", "weapon/HUD", "font/menu", "PC 2D only", "unreferenced")
    body = []
    for name in order:
        sel = [b for b in bitmaps if next(n for n in order if n in b[1]) == name]
        body.append([name, len(sel), sum(b[0] for b in sel), mib(sum(b[0] for b in sel)),
                     sum(b[0] for b in sel if b[2]), sum(b[0] for b in sel if not b[2])])
    body.append(["total", len(bitmaps), sum(b[0] for b in bitmaps), mib(sum(b[0] for b in bitmaps)),
                 sum(b[0] for b in bitmaps if b[2]), sum(b[0] for b in bitmaps if not b[2])])
    table(out, ["class (best of the tiles sharing a bitmap)", "bitmaps", "bytes", "MiB",
                "on a sprite with the hit-scan flag or a masked wall", "never seen as a hit-scan target"], body)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--data", default=DATA)
    ap.add_argument("--fixtures", default=FIXTURES)
    ap.add_argument("--cache", default=CACHE, help="the pack cook's per-tile cache (read and filled)")
    ap.add_argument("--out", required=True, type=pathlib.Path)
    ap.add_argument("--sheets", action="store_true", help="contact sheets of the worst and typical half-size tiles")
    ap.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 2) - 2))
    ns = ap.parse_args(argv)
    repo = pathlib.Path(__file__).resolve().parents[2]
    if repo in ns.out.resolve().parents or ns.out.resolve() == repo:
        sys.exit("artbudget: --out must be outside the repository (its output is derived from game data)")
    ns.out.mkdir(parents=True, exist_ok=True)
    extract = Extract(ns.data)
    uses, files = gather(extract, ns.fixtures)
    rows, store, looks = rebuild(extract, uses, ns.cache)
    for r in rows:
        r["class"] = class_of(uses, r)
    reduced = reductions(rows, ns.data, ns.jobs)
    log = open(ns.out / "artbudget.txt", "w")

    def out(text=""):
        print(text)
        log.write(text + "\n")
    report(out, uses, rows, store, reduced, files)
    report_masks(out, uses)
    listing = [dict(set=r["set"], tile=r["num"], version=r["version"], use=r["class"],
                    format=n64_tiles.FMT_NAMES[r["cooked"].fmt], width=r["cooked"].width, height=r["cooked"].height,
                    bytes=cooked_bytes(r["cooked"]), pieces=len(r["cooked"].pieces), reduced=r["reduced"][1:],
                    native_error=r["reduced"][0]) for r in rows if r["new"]]
    (ns.out / "artbudget.json").write_text(json.dumps(listing))
    out(f"\nper-tile table: {ns.out / 'artbudget.json'}; sha256 "
        f"{hashlib.sha256(json.dumps(listing, sort_keys=True).encode()).hexdigest()[:16]}")
    if ns.sheets:
        from . import artsheet
        artsheet.write(ns.out / "sheets", [r for r in rows if r["new"]], looks, out)
    log.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
