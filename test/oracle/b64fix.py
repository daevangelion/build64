#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Readers for the oracle fixture files, written from
docs/specs/oracle-fixtures.md (dirty-side tooling; the clean side parses the
fixtures from that document, not from this file)."""
import struct

FNV_INIT = 14695981039346656037
FNV_PRIME = 1099511628211
MASK64 = (1 << 64) - 1

SECTOR_FMT = "<hhiiHHhhbBBBhhbBBBBBhhh"  # 40 bytes
SECTOR_KEYS = (
    "wallptr", "wallnum", "ceilingz", "floorz", "ceilingstat", "floorstat", "ceilingpicnum",
    "ceilingheinum", "ceilingshade", "ceilingpal", "ceilingxpanning", "ceilingypanning",
    "floorpicnum", "floorheinum", "floorshade", "floorpal", "floorxpanning", "floorypanning",
    "visibility", "filler", "lotag", "hitag", "extra",
)
WALL_FMT = "<iihhhHhhbBBBBBhhh"  # 32 bytes
WALL_KEYS = (
    "x", "y", "point2", "nextwall", "nextsector", "cstat", "picnum", "overpicnum", "shade", "pal",
    "xrepeat", "yrepeat", "xpanning", "ypanning", "lotag", "hitag", "extra",
)
SPRITE_FMT = "<iiiHhbBBBBBbbhhhhhhhhhh"  # 44 bytes
SPRITE_KEYS = (
    "x", "y", "z", "cstat", "picnum", "shade", "pal", "clipdist", "filler", "xrepeat", "yrepeat",
    "xoffset", "yoffset", "sectnum", "statnum", "ang", "owner", "xvel", "yvel", "zvel", "lotag",
    "hitag", "extra",
)
assert struct.calcsize(SECTOR_FMT) == 40 and struct.calcsize(WALL_FMT) == 32 and struct.calcsize(SPRITE_FMT) == 44

SNAP_HEADER_KEYS = (
    "version", "tick", "numsectors", "numwalls", "numsprites", "maxsectors", "maxwalls", "maxsprites",
    "maxstatus", "numtiles", "randomseed", "wrandomseed", "totalclock", "hitscangoal_x", "hitscangoal_y",
    "clipmoveboxtracenum", "compat", "reserved0", "reserved1",
)

PLAYER_KEYS = (
    "x", "y", "z", "ang_q16", "sectnum", "vx", "vy", "vz", "view_z", "view_zvel", "weapon_z", "weapon_zvel",
    "look_q16", "horiz_q16", "slopehoriz_q16", "posture", "health", "weapon", "next_weapon", "weapon_state",
    "weapon_timer", "weapon_anim", "weapon_ammo_type",
    "ammo0", "ammo1", "ammo2", "ammo3", "ammo4", "ammo5", "ammo6", "ammo7", "ammo8", "ammo9", "ammo10", "ammo11",
    "has_weapon_mask", "armor0", "armor1", "armor2", "underwater", "cant_jump", "sprite", "throw_power",
    "fuse_time", "weapon_callback", "bob_phase", "sway_phase", "running",
)
INPUT_KEYS = ("forward", "strafe", "turn", "look", "jump", "crouch", "fire", "altfire", "use", "weapon", "run")


def player_count(nplayer):
    """Players in a trace or key-record file from its header's player-field count (48 per player, 1-8)."""
    n, rest = divmod(nplayer, len(PLAYER_KEYS))
    return n if not rest and 1 <= n <= 8 else 0


PROBE_FUNCS = {
    1: ("inside", ("x", "y", "sectnum"), ("ret",)),
    2: ("updatesector", ("x", "y", "sectnum"), ("sectnum",)),
    3: ("updatesectorz", ("x", "y", "z", "sectnum"), ("sectnum",)),
    4: ("getzsofslope", ("sectnum", "x", "y"), ("ceilz", "florz")),
    5: ("getceilzofslope", ("sectnum", "x", "y"), ("ret",)),
    6: ("getflorzofslope", ("sectnum", "x", "y"), ("ret",)),
    7: ("nextsectorneighborz", ("sectnum", "refz", "topbottom", "direction"), ("ret",)),
    8: ("getzrange", ("x", "y", "z", "sectnum", "walldist", "cliptype"), ("ceilz", "ceilhit", "florz", "florhit")),
    9: ("clipmove", ("x", "y", "z", "sectnum", "xvect", "yvect", "walldist", "ceildist", "flordist", "cliptype",
                     "clipmoveboxtracenum"), ("x", "y", "z", "sectnum", "ret")),
    10: ("pushmove", ("x", "y", "z", "sectnum", "walldist", "ceildist", "flordist", "cliptype"),
         ("x", "y", "z", "sectnum", "ret")),
    11: ("hitscan", ("x", "y", "z", "sectnum", "vx", "vy", "vz", "cliptype", "hitscangoal_x", "hitscangoal_y"),
         ("ret", "hitsect", "hitwall", "hitsprite", "hitx", "hity", "hitz")),
    12: ("cansee", ("x1", "y1", "z1", "sect1", "x2", "y2", "z2", "sect2"), ("ret",)),
    13: ("neartag", ("x", "y", "z", "sectnum", "ang", "neartagrange", "tagsearch"),
         ("neartagsector", "neartagwall", "neartagsprite", "neartaghitdist")),
    14: ("ksqrt", ("num",), ("ret",)),
    15: ("getangle", ("xvect", "yvect"), ("ret",)),
    16: ("rotatepoint", ("pivot_x", "pivot_y", "x", "y", "daang"), ("x2", "y2")),
    17: ("krand", ("randomseed",), ("ret", "randomseed")),
    18: ("wrand", ("wrandomseed",), ("ret", "wrandomseed")),
    19: ("mulscale", ("a", "b", "shift"), ("ret",)),
    20: ("divscale", ("a", "b", "shift"), ("ret",)),
    21: ("scale", ("a", "b", "c"), ("ret",)),
    22: ("dmulscale", ("a", "b", "c", "d", "shift"), ("ret",)),
}


def fnv1a64(data, h=FNV_INIT):
    for b in data:
        h = ((h ^ b) * FNV_PRIME) & MASK64
    return h


class Snapshot:
    def __init__(self, data):
        if data[:4] != b"B64S":
            raise ValueError("not a snapshot")
        vals = struct.unpack_from("<19i", data, 4)
        self.header = dict(zip(SNAP_HEADER_KEYS, vals))
        self.header["wrandomseed"] &= 0xFFFFFFFF
        h = self.header
        if h["version"] != 1:
            raise ValueError("snapshot version")
        off = 80
        self.sectors = [struct.unpack_from(SECTOR_FMT, data, off + 40 * i) for i in range(h["numsectors"])]
        off += 40 * h["numsectors"]
        self.walls = [struct.unpack_from(WALL_FMT, data, off + 32 * i) for i in range(h["numwalls"])]
        off += 32 * h["numwalls"]
        self.sprites = [struct.unpack_from(SPRITE_FMT, data, off + 44 * i) for i in range(h["maxsprites"])]
        off += 44 * h["maxsprites"]

        def shorts(n):
            nonlocal off
            v = struct.unpack_from("<%dh" % n, data, off)
            off += 2 * n
            return v
        self.headspritesect = shorts(h["maxsectors"] + 1)
        self.headspritestat = shorts(h["maxstatus"] + 1)
        self.prevspritesect = shorts(h["maxsprites"])
        self.nextspritesect = shorts(h["maxsprites"])
        self.prevspritestat = shorts(h["maxsprites"])
        self.nextspritestat = shorts(h["maxsprites"])
        self.tiles = [struct.unpack_from("<hhbbBB", data, off + 8 * i) for i in range(h["numtiles"])]
        off += 8 * h["numtiles"]
        if off != len(data):
            raise ValueError("snapshot size: parsed %d of %d bytes" % (off, len(data)))

    def sector(self, i):
        return dict(zip(SECTOR_KEYS, self.sectors[i]))

    def wall(self, i):
        return dict(zip(WALL_KEYS, self.walls[i]))

    def sprite(self, i):
        return dict(zip(SPRITE_KEYS, self.sprites[i]))

    def live(self):
        ms = self.header["maxstatus"]
        return [i for i, s in enumerate(self.sprites) if 0 <= s[14] < ms]

    def check(self):
        """Structural checks; returns a list of problems. The lists are singly
        linked through next (-1 ends); prev of a list's head is its tail,
        prev of every other member is its predecessor."""
        h, bad = self.header, []
        if len(self.live()) != h["numsprites"]:
            bad.append("numsprites does not match the live count")

        def walk(what, heads, count, prevs, nexts, field):
            seen = set()
            for n in range(count):
                i, prev, members = heads[n], -1, []
                while i >= 0:
                    if i in seen or self.sprites[i][field] != n or (prev >= 0 and prevs[i] != prev):
                        bad.append("%s list %d broken at sprite %d" % (what, n, i))
                        break
                    seen.add(i)
                    members.append(i)
                    prev, i = i, nexts[i]
                if members and prevs[members[0]] != members[-1]:
                    bad.append("%s list %d: prev of head is not the tail" % (what, n))
            return seen

        live = set(self.live())
        if walk("sector", self.headspritesect, h["numsectors"], self.prevspritesect, self.nextspritesect, 13) != live:
            bad.append("sector lists do not cover exactly the live sprites")
        stat = walk("status", self.headspritestat, h["maxstatus"] + 1, self.prevspritestat, self.nextspritestat, 14)
        if stat != set(range(h["maxsprites"])):
            bad.append("status lists (including the free list) do not cover every sprite index")
        for i in range(h["maxsprites"]):
            if i not in live and (self.sprites[i][14] != h["maxstatus"] or self.sprites[i][13] != -1):
                bad.append("free sprite %d has statnum/sectnum other than maxstatus/-1" % i)
                break
        for s in range(h["numsectors"]):
            wp, wn = self.sectors[s][0], self.sectors[s][1]
            if wp < 0 or wn < 1 or wp + wn > h["numwalls"]:
                bad.append("sector %d wall range" % s)
        return bad


class Probe:
    def __init__(self, data):
        if data[:4] != b"B64P":
            raise ValueError("not a probe file")
        (self.version, self.func, self.tick, self.numsectors, self.numwalls, self.nin, self.nout, self.count,
         _) = struct.unpack_from("<9i", data, 4)
        if self.version != 1 or self.func not in PROBE_FUNCS:
            raise ValueError("probe version/function")
        self.name, self.in_keys, self.out_keys = PROBE_FUNCS[self.func]
        if (self.nin, self.nout) != (len(self.in_keys), len(self.out_keys)):
            raise ValueError("probe column counts")
        n = self.nin + self.nout
        if len(data) != 40 + 4 * n * self.count:
            raise ValueError("probe size")
        flat = struct.unpack_from("<%di" % (n * self.count), data, 40)
        self.records = [(flat[i * n:i * n + self.nin], flat[i * n + self.nin:(i + 1) * n]) for i in range(self.count)]


class Trace:
    """Reconstructs the full state at every record and checks every hash.
    With key_every=N, self.keyframes holds a complete, self-contained record
    (hash checked) for every record whose tick is a multiple of N."""

    def __init__(self, data, keep=True, check_hashes=True, key_every=0):
        if data[:4] != b"B64T":
            raise ValueError("not a trace")
        (self.version, self.numsectors, self.numwalls, self.nplayer, self.spritebytes, self.count,
         _) = struct.unpack_from("<7i", data, 4)
        if self.version != 1 or not player_count(self.nplayer) or self.spritebytes != 64:
            raise ValueError("trace version/layout")
        self.players = player_count(self.nplayer)
        off = 32
        sprites, sectors, walls = {}, {}, {}
        self.records = []
        self.hash_errors = []
        self.keyframes = []
        # peak number of live sprites, and per status list, over all records
        self.peak_live = 0
        self.peak_stat = {}
        stat_of, stat_count = {}, {}
        for r in range(self.count):
            tick, = struct.unpack_from("<i", data, off)
            inp = struct.unpack_from("<11i", data, off + 4)
            head = data[off:off + 48]
            off += 48
            pblock = data[off:off + 4 * self.nplayer + 8]
            player = struct.unpack_from("<%di" % self.nplayer, data, off)
            off += 4 * self.nplayer
            wseed, kseed = struct.unpack_from("<Ii", data, off)
            off += 8
            nlive, nchg = struct.unpack_from("<ii", data, off)
            off += 8
            for _ in range(nchg):
                idx, = struct.unpack_from("<i", data, off)
                sprites[idx] = data[off:off + 64]
                stat, = struct.unpack_from("<h", data, off + 30)
                if stat_of.get(idx) != stat:
                    if idx in stat_of:
                        stat_count[stat_of[idx]] -= 1
                    stat_of[idx] = stat
                    stat_count[stat] = stat_count.get(stat, 0) + 1
                off += 64
            nrem, = struct.unpack_from("<i", data, off)
            off += 4
            for _ in range(nrem):
                idx, = struct.unpack_from("<i", data, off)
                del sprites[idx]
                stat_count[stat_of.pop(idx)] -= 1
                off += 4
            self.peak_live = max(self.peak_live, len(sprites))
            for stat, n in stat_count.items():
                if n > self.peak_stat.get(stat, 0):
                    self.peak_stat[stat] = n
            nsec, = struct.unpack_from("<i", data, off)
            off += 4
            for _ in range(nsec):
                idx, = struct.unpack_from("<i", data, off)
                sectors[idx] = data[off + 4:off + 16]
                off += 16
            nwal, = struct.unpack_from("<i", data, off)
            off += 4
            for _ in range(nwal):
                idx, = struct.unpack_from("<i", data, off)
                walls[idx] = data[off + 4:off + 12]
                off += 12
            want, = struct.unpack_from("<Q", data, off)
            off += 8
            if len(sprites) != nlive or len(sectors) != self.numsectors or len(walls) != self.numwalls:
                raise ValueError("trace record %d: reconstructed counts differ" % r)
            key = key_every and tick % key_every == 0
            if check_hashes or key:
                full = struct.pack("<i", tick) + pblock + struct.pack("<i", nlive)
                full += b"".join(sprites[i] for i in sorted(sprites))
                full += b"".join(sectors[i] for i in range(self.numsectors))
                full += b"".join(walls[i] for i in range(self.numwalls))
                if fnv1a64(full) != want:
                    self.hash_errors.append(r)
            if key:
                self.keyframes.append(b"".join(
                    [head, pblock, struct.pack("<ii", nlive, nlive)] + [sprites[i] for i in sorted(sprites)]
                    + [struct.pack("<ii", 0, self.numsectors)]
                    + [struct.pack("<i", i) + sectors[i] for i in range(self.numsectors)]
                    + [struct.pack("<i", self.numwalls)]
                    + [struct.pack("<i", i) + walls[i] for i in range(self.numwalls)]
                    + [struct.pack("<Q", want)]))
            rec = {
                "tick": tick, "input": dict(zip(INPUT_KEYS, inp)), "player": dict(zip(PLAYER_KEYS, player)),
                "players": [dict(zip(PLAYER_KEYS, player[n * len(PLAYER_KEYS):(n + 1) * len(PLAYER_KEYS)]))
                            for n in range(self.players)],
                "wrandomseed": wseed, "randomseed": kseed, "numsprites": nlive, "hash": want,
                "changed": nchg, "removed": nrem, "sectors_changed": nsec, "walls_changed": nwal,
            }
            if keep:
                rec["sprites"] = dict(sprites)
            self.records.append(rec)
        if off != len(data):
            raise ValueError("trace size: parsed %d of %d bytes" % (off, len(data)))
        self.final_sprites, self.final_sectors, self.final_walls = sprites, sectors, walls

    def keyframe_file(self, interval):
        """The key-record file (docs/specs/oracle-fixtures.md section 13) of this trace."""
        head = b"B64K" + struct.pack("<7i", 1, self.numsectors, self.numwalls, self.nplayer, self.spritebytes,
                                     len(self.keyframes), interval)
        return head + b"".join(self.keyframes)

    @staticmethod
    def sprite_fields(block):
        idx, = struct.unpack_from("<i", block, 0)
        d = dict(zip(SPRITE_KEYS, struct.unpack_from(SPRITE_FMT, block, 4)))
        d["index"] = idx
        d["vx"], d["vy"], d["vz"], d["health"] = struct.unpack_from("<4i", block, 48)
        return d


class Keyframes:
    """Reader of a key-record file: complete records at a fixed tick interval."""

    def __init__(self, data):
        if data[:4] != b"B64K":
            raise ValueError("not a key-record file")
        (self.version, self.numsectors, self.numwalls, self.nplayer, self.spritebytes, self.count,
         self.interval) = struct.unpack_from("<7i", data, 4)
        if self.version != 1 or not player_count(self.nplayer) or self.spritebytes != 64 or self.interval < 1:
            raise ValueError("key-record version/layout")
        off = 32
        self.records = []
        self.hash_errors = []
        for r in range(self.count):
            tick, = struct.unpack_from("<i", data, off)
            off += 48
            pblock = data[off:off + 4 * self.nplayer + 8]
            off += 4 * self.nplayer + 8
            nlive, nchg = struct.unpack_from("<ii", data, off)
            off += 8
            blocks = data[off:off + 64 * nchg]
            index = [struct.unpack_from("<i", blocks, 64 * k)[0] for k in range(nchg)]
            off += 64 * nchg
            nrem, nsec = struct.unpack_from("<ii", data, off)
            off += 8
            sect = data[off:off + 16 * nsec]
            off += 16 * nsec
            nwal, = struct.unpack_from("<i", data, off)
            off += 4
            wal = data[off:off + 12 * nwal]
            off += 12 * nwal
            want, = struct.unpack_from("<Q", data, off)
            off += 8
            if (nchg != nlive or nrem != 0 or nsec != self.numsectors or nwal != self.numwalls
                    or index != sorted(set(index)) or tick != r * self.interval
                    or any(struct.unpack_from("<i", sect, 16 * k)[0] != k for k in range(nsec))
                    or any(struct.unpack_from("<i", wal, 12 * k)[0] != k for k in range(nwal))):
                raise ValueError("key record %d is not a complete record" % r)
            full = struct.pack("<i", tick) + pblock + struct.pack("<i", nlive) + blocks
            full += b"".join(sect[16 * k + 4:16 * k + 16] for k in range(nsec))
            full += b"".join(wal[12 * k + 4:12 * k + 12] for k in range(nwal))
            if fnv1a64(full) != want:
                self.hash_errors.append(r)
            self.records.append({"tick": tick, "numsprites": nlive, "hash": want})
        if off != len(data):
            raise ValueError("key-record size: parsed %d of %d bytes" % (off, len(data)))


def read_hashes(text):
    """A per-tick hash file -> list of (tick, hash); ticks must count up from 0."""
    out = []
    for n, line in enumerate(text.splitlines()):
        parts = line.split()
        if len(parts) != 2 or int(parts[0]) != n or len(parts[1]) != 16:
            raise ValueError("hash file line %d" % (n + 1))
        out.append((n, int(parts[1], 16)))
    return out
