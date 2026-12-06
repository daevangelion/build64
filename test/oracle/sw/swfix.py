# SPDX-License-Identifier: MIT
"""Readers for the Shadow Warrior oracle fixtures (layouts: test/oracle/README.md,
section "Shadow Warrior"). Every reader parses its file to the last byte and
raises ValueError on any inconsistency."""
import ctypes
import hashlib
import os
import struct
import subprocess

FNV_INIT = 14695981039346656037
FNV_PRIME = 1099511628211
MASK64 = (1 << 64) - 1

PLAYER_FIELDS = (
    "x", "y", "z", "ang", "sectnum", "horiz", "horizbase", "horizoff",
    "xvect", "yvect", "jump_speed", "jump_count", "z_speed", "hiz", "loz",
    "lo_sect", "hi_sect", "lo_sprite", "hi_sprite", "flags", "flags2",
    "health", "max_health", "armor", "wpn_flags", "weapon", "weapon_type",
    "wpn_first_type", "inventory_num", "key_mask", "kills", "dive_tics",
    "sprite", "bob_z",
) + tuple("ammo%d" % i for i in range(14))
assert len(PLAYER_FIELDS) == 48
INPUT_FIELDS = ("vel", "svel", "angvel", "aimvel", "bits")


def _fnv_py(data, h=FNV_INIT):
    for b in data:
        h = ((h ^ b) * FNV_PRIME) & MASK64
    return h


_FNV_C = b"""#include <stdint.h>
uint64_t fnv(const unsigned char *p, long n, uint64_t h)
{ for (long i = 0; i < n; i++) { h ^= p[i]; h *= 1099511628211ULL; } return h; }
"""


def _fnv_lib():
    """The same function compiled once with the host C compiler (a pure-Python
    loop takes minutes per trace); None when no compiler is available."""
    tmp = os.environ.get("B64_ORACLE_TMP") or os.path.join(
        os.environ.get("B64_WORK", os.path.expanduser("~/work/build64")), "tmp", "oracle-sw")
    so = os.path.join(tmp, "fnv-%s.so" % hashlib.sha256(_FNV_C).hexdigest()[:12])
    try:
        if not os.path.exists(so):
            os.makedirs(tmp, exist_ok=True)
            src = so[:-3] + ".c"
            with open(src, "wb") as f:
                f.write(_FNV_C)
            subprocess.run(["cc", "-O2", "-shared", "-fPIC", "-o", so + ".new", src], check=True,
                           capture_output=True)
            os.replace(so + ".new", so)
        lib = ctypes.CDLL(so)
        lib.fnv.restype = ctypes.c_uint64
        lib.fnv.argtypes = (ctypes.c_char_p, ctypes.c_long, ctypes.c_uint64)
    except (OSError, subprocess.CalledProcessError):
        return None
    if lib.fnv(b"build64", 7, FNV_INIT) != _fnv_py(b"build64"):
        return None
    return lib


_LIB = _fnv_lib()


def fnv(data, h=FNV_INIT):
    """FNV-1a 64 of data, continuing from h."""
    if _LIB is not None:
        return _LIB.fnv(bytes(data), len(data), h)
    return _fnv_py(data, h)


class Reader:
    def __init__(self, data, name):
        self.d, self.p, self.name = data, 0, name

    def take(self, n):
        if self.p + n > len(self.d):
            raise ValueError("%s: truncated at byte %d" % (self.name, self.p))
        b = self.d[self.p:self.p + n]
        self.p += n
        return b

    def i32(self):
        return struct.unpack("<i", self.take(4))[0]

    def u32(self):
        return struct.unpack("<I", self.take(4))[0]

    def u64(self):
        return struct.unpack("<Q", self.take(8))[0]

    def ints(self, n):
        return list(struct.unpack("<%di" % n, self.take(4 * n)))

    def end(self):
        if self.p != len(self.d):
            raise ValueError("%s: %d trailing bytes" % (self.name, len(self.d) - self.p))


def read_trace(data, name="trace"):
    """Parse a version-2 B64T trace, rebuild the state record by record and
    check every record's state hash. Returns (header, records); each record is a
    dict with tick, inputs (list per player), players (list of field dicts),
    krand_calls, randomseed, live, sprites (index -> 64-byte block), sectors,
    walls, hash, world, changed, removed."""
    r = Reader(data, name)
    if r.take(4) != b"B64T":
        raise ValueError("%s: not a trace" % name)
    version, nsec, nwal, np, sblk, nrec, ni = r.ints(7)
    if version != 2 or sblk != 64 or np % 48 or ni % 5 or np // 48 != ni // 5 or np == 0:
        raise ValueError("%s: bad header %r" % (name, (version, nsec, nwal, np, sblk, nrec, ni)))
    nplayers = np // 48
    hdr = dict(version=version, numsectors=nsec, numwalls=nwal, players=nplayers, records=nrec)
    sprites = {}
    secbuf, walbuf = bytearray(12 * nsec), bytearray(8 * nwal)
    recs = []
    for k in range(nrec):
        tick = r.i32()
        if tick != (recs[0]["tick"] + k if recs else tick):
            raise ValueError("%s: record %d has tick %d" % (name, k, tick))
        inp = r.ints(ni)
        pl_bytes = r.take(np * 4 + 8)
        pl = list(struct.unpack("<%di" % np, pl_bytes[:np * 4]))
        kc, seed = struct.unpack("<Ii", pl_bytes[np * 4:])
        live = r.i32()
        c = r.i32()
        if c < 0 or c > 65536:
            raise ValueError("%s: record %d changed count %d" % (name, k, c))
        changed = []
        for _ in range(c):
            blk = r.take(64)
            idx = struct.unpack_from("<i", blk)[0]
            if changed and idx <= changed[-1]:
                raise ValueError("%s: record %d sprites not ascending" % (name, k))
            changed.append(idx)
            sprites[idx] = blk
        d = r.i32()
        removed = r.ints(d) if d else []
        if removed != sorted(removed) or set(removed) & set(changed):
            raise ValueError("%s: record %d removed list" % (name, k))
        for idx in removed:
            if idx not in sprites:
                raise ValueError("%s: record %d removes absent sprite %d" % (name, k, idx))
            del sprites[idx]
        s = r.i32()
        if k == 0 and s != nsec:
            raise ValueError("%s: record 0 lists %d of %d sectors" % (name, s, nsec))
        for _ in range(s):
            idx, cz, fz = r.ints(3)
            ch, fh = struct.unpack("<hh", r.take(4))
            if not 0 <= idx < nsec:
                raise ValueError("%s: sector %d" % (name, idx))
            struct.pack_into("<iihh", secbuf, 12 * idx, cz, fz, ch, fh)
        w = r.i32()
        if k == 0 and w != nwal:
            raise ValueError("%s: record 0 lists %d of %d walls" % (name, w, nwal))
        for _ in range(w):
            idx, x, y = r.ints(3)
            if not 0 <= idx < nwal:
                raise ValueError("%s: wall %d" % (name, idx))
            struct.pack_into("<ii", walbuf, 8 * idx, x, y)
        h = r.u64()
        world = r.u64()
        if len(sprites) != live:
            raise ValueError("%s: record %d holds %d sprites, says %d" % (name, k, len(sprites), live))
        full = bytearray(struct.pack("<i", tick))
        full += pl_bytes
        full += struct.pack("<i", live)
        full += b"".join(sprites[idx] for idx in sorted(sprites))
        full += secbuf
        full += walbuf
        if fnv(full) != h:
            raise ValueError("%s: record %d (tick %d) hash mismatch" % (name, k, tick))
        players = [dict(zip(PLAYER_FIELDS, pl[48 * p:48 * p + 48])) for p in range(nplayers)]
        inputs = [dict(zip(INPUT_FIELDS, inp[5 * p:5 * p + 5])) for p in range(nplayers)]
        recs.append(dict(tick=tick, inputs=inputs, players=players, krand_calls=kc, randomseed=seed,
                         live=live, hash=h, world=world, changed=changed, removed=removed))
    r.end()
    return hdr, recs


def sprite_block(blk):
    """Fields of a 64-byte trace sprite block."""
    v = struct.unpack("<iiiihhbBBBBBbbhhhhhhhhhhiiii", blk)
    keys = ("index", "x", "y", "z", "cstat", "picnum", "shade", "pal", "clipdist", "filler",
            "xrepeat", "yrepeat", "xoffset", "yoffset", "sectnum", "statnum", "ang", "owner",
            "xvel", "yvel", "zvel", "lotag", "hitag", "extra", "xchange", "ychange", "zchange", "health")
    return dict(zip(keys, v))


SNAP_HEADER = ("version", "tick", "numsectors", "numwalls", "live", "maxsectors", "maxwalls",
               "pool", "maxstatus", "tiles", "randomseed", "krand_calls", "totalclock",
               "hitscangoalx", "hitscangoaly", "clipmoveboxtracenum", "compat", "reserved0", "reserved1")


def read_snap(data, name="snap"):
    """Parse a B64S snapshot; walk every sprite list. Returns the header dict
    and the live sprite indices."""
    r = Reader(data, name)
    if r.take(4) != b"B64S":
        raise ValueError("%s: not a snapshot" % name)
    h = dict(zip(SNAP_HEADER, r.ints(19)))
    if h["version"] != 1:
        raise ValueError("%s: version %d" % (name, h["version"]))
    ns, nw, P, MS, MST, T = h["numsectors"], h["numwalls"], h["pool"], h["maxsectors"], h["maxstatus"], h["tiles"]
    sec = r.take(40 * ns)
    wal = r.take(32 * nw)
    spr = r.take(44 * P)
    hss = struct.unpack("<%dh" % (MS + 1), r.take(2 * (MS + 1)))
    hst = struct.unpack("<%dh" % (MST + 1), r.take(2 * (MST + 1)))
    pse, nse, pst, nst = (struct.unpack("<%dh" % P, r.take(2 * P)) for _ in range(4))
    r.take(8 * T)
    r.end()
    statnum = [struct.unpack_from("<h", spr, 44 * i + 26)[0] for i in range(P)]
    sectnum = [struct.unpack_from("<h", spr, 44 * i + 24)[0] for i in range(P)]
    live = [i for i in range(P) if 0 <= statnum[i] < MST]
    if len(live) != h["live"]:
        raise ValueError("%s: %d live sprites, header %d" % (name, len(live), h["live"]))
    seen = set()
    for n in range(MST + 1):
        i, prev = hst[n], -1
        while i >= 0:
            if i in seen or i >= P:
                raise ValueError("%s: status list %d broken at %d" % (name, n, i))
            seen.add(i)
            if n < MST and statnum[i] != n:
                raise ValueError("%s: sprite %d on status list %d has statnum %d" % (name, i, n, statnum[i]))
            prev, i = i, nst[i]
    if len(seen) != P:
        raise ValueError("%s: status lists hold %d of %d slots" % (name, len(seen), P))
    seen = set()
    for s in range(ns):
        i = hss[s]
        while i >= 0:
            if i in seen or sectnum[i] != s:
                raise ValueError("%s: sector list %d broken at %d" % (name, s, i))
            seen.add(i)
            i = nse[i]
    if seen != set(live):
        raise ValueError("%s: sector lists do not hold exactly the live sprites" % name)
    return h, live


def read_lines(path, columns):
    """Run-length text input (`count` + columns-1 integers per line, `#` comments).
    Returns the per-tick list of tuples."""
    out = []
    with open(path) as f:
        for n, line in enumerate(f, 1):
            s = line.strip()
            if not s or s.startswith("#"):
                continue
            v = [int(t) for t in s.split()]
            if len(v) != columns or v[0] < 1:
                raise ValueError("%s:%d: bad line" % (path, n))
            out.extend([tuple(v[1:])] * v[0])
    return out
