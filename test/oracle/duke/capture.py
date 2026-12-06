#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Duke Nukem 3D oracle captures (dirty side only; enters the vault through
`podman unshare`). Layouts: docs/specs/duke-oracle-fixtures.md.

  capture.py list                   capture sets
  capture.py gen <set>...           make a set's replay packets with the oracle's
                                    autopilot (inputs/<set>-p<n>.txt; done once, then frozen)
  capture.py sweep                  map-start sweep of every map -> manifest/mapstart.json
  capture.py <set>... | all         capture into $B64_WORK/fixtures/duke
  capture.py verify [<set>...]      two fresh captures per set, every file compared
  capture.py check                  re-read every fixture the manifests name; negative control

Scratch: $B64_ORACLE_TMP (default $B64_WORK/tmp/oracle-duke), removed after each
capture. B64_FIXTURES_DUKE redirects the output tree.
"""
import hashlib
import json
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
WORK = os.environ.get("B64_WORK", os.path.expanduser("~/work/build64"))
DATA = os.path.join(WORK, "data", "duke")
FIX = os.environ.get("B64_FIXTURES_DUKE", os.path.join(WORK, "fixtures", "duke"))
TMP = os.environ.get("B64_ORACLE_TMP", os.path.join(WORK, "tmp", "oracle-duke"))
# a private build (build.sh's B64_DUKE_VAULT_DIR and B64_DUKE_PATCHES) captures the same way
VAULT_DIR = "~/" + os.environ.get("B64_DUKE_VAULT_DIR", ".build64-dirty/oracle-duke")
PATCH_DIR = os.environ.get("B64_DUKE_PATCHES", os.path.join(HERE, "..", "patches", "duke"))
VAULT_RUN = VAULT_DIR + "/run-job.sh"
PROBES = 20000
PROBE_SEED = 1

# Sets: map (episode, level), players, game mode (ud.m_coop), autopilot seed, ticks.
SETS = {
    "e1l1": dict(map=(1, 1), players=1, seed=1, ticks=601, why="episode 1 level 1 (Hollywood Holocaust), single player"),
    "e1l2": dict(map=(1, 2), players=1, seed=2, ticks=601, why="episode 1 level 2 (Red Light District), single player"),
    "e2l1": dict(map=(2, 1), players=1, seed=3, ticks=601, why="episode 2 level 1 (Spaceport), single player"),
    "dm": dict(map=(2, 11), players=2, mode=0, seed=4, ticks=601,
               why="dukematch, two players on episode 2 level 11 (Lunatic Fringe), the game's fake-multiplayer defaults"),
    "long": dict(map=(1, 1), players=1, seed=5, ticks=10000, restart=1, long=True,
                 why="episode 1 level 1, single player, 10,000 ticks; a dead player restarts the map as the game does"),
}
SNAP_EVERY_LONG = 1000

TRACE_PLAYER_FIELDS = 72
TRACE_GLOBAL_FIELDS = 16
SPRITE_BLOCK = 120
SECTOR_BYTES = 40
WALL_BYTES = 32
SPRITE_BYTES = 44
FNV_INIT = 14695981039346656037
FNV_PRIME = 1099511628211
MASK64 = (1 << 64) - 1

PROBE_FUNCS = ("inside", "updatesector", "updatesectorz", "getzsofslope", "getceilzofslope", "getflorzofslope",
               "nextsectorneighborz", "getzrange", "clipmove", "pushmove", "hitscan", "cansee", "neartag", "ksqrt",
               "getangle", "rotatepoint", "krand", "mulscale", "divscale", "scale", "dmulscale", "setsprite",
               "dragpoint", "spritelists", "clipinsidebox", "alignflorslope")


def die(msg):
    sys.stderr.write("capture.py: %s\n" % msg)
    sys.exit(1)


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()


def fnv(data, h=FNV_INIT):
    # FNV-1a 64 over a byte string (blocks of 8 for speed are not needed: traces are small)
    for c in data:
        h = ((h ^ c) * FNV_PRIME) & MASK64
    return h


def vault(cmd, env=None):
    full = ["podman", "unshare"]
    if env:
        full += ["env"] + ["%s=%s" % kv for kv in sorted(env.items())]
    full += ["sh", "-c", cmd]
    r = subprocess.run(full, capture_output=True, text=True)
    if r.returncode:
        die("vault command failed: %s\n%s%s" % (cmd, r.stdout, r.stderr))
    return r.stdout


def run_job(lines, outdir, name, limit=600):
    """Run one job; `limit` (seconds) kills the job's process group after that long."""
    os.makedirs(outdir, exist_ok=True)
    job = os.path.join(outdir, "job.txt")
    with open(job, "w") as f:
        f.write("out %s\n" % outdir)
        f.write("".join(l + "\n" for l in lines))
    vault("timeout -s KILL %d sh %s %s %s-%d" % (limit, VAULT_RUN, job, name, os.getpid()), env={"B64_WORK": WORK})
    for bad in ("FAILED.txt", "ABORTED.txt"):
        p = os.path.join(outdir, bad)
        if os.path.exists(p):
            die("job %s: %s: %s" % (name, bad, open(p).read().strip()))


def map_lines(s):
    out = []
    if s.get("restart"):
        out.append("restart 1")
    if s["players"] > 1:
        out.append("players %d %d" % (s["players"], s.get("mode", 0)))
    out.append("map %d %d" % s["map"])
    return out


def read_info(path):
    info = {"pl": {}}
    for line in open(path):
        w = line.split()
        if not w:
            continue
        if w[0] == "player":
            p = int(w[1])
            d = {}
            d["x"], d["y"], d["z"] = int(w[3]), int(w[4]), int(w[5])
            k = 6
            while k < len(w):
                d[w[k]] = int(w[k + 1])
                k += 2
            info["pl"][p] = d
        elif w[0] == "bounds":
            info["bounds"] = [int(v) for v in w[1:5]]
        elif w[0] == "mapfile":
            info["mapfile"] = w[1]
        else:
            info[w[0]] = int(w[1])
    return info


def draws_from_17(seed, limit=10 ** 7):
    """How many krand() steps take the generator from 17 (the value the game's
    map start sets) to `seed`; None past `limit`."""
    s, want = 17, seed & 0xffffffff
    for n in range(limit + 1):
        if s == want:
            return n
        s = (s * 27584621 + 1) & 0xffffffff
    return None


def input_path(name, p):
    return os.path.join(HERE, "inputs", "%s-p%d.txt" % (name, p))


def packet_lines(path):
    out = []
    for line in open(path):
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        v = [int(x) for x in line.split()]
        if len(v) != 6:
            die("%s: bad packet line %r" % (path, line))
        out += [tuple(v[1:])] * v[0]
    return out


# ---------------------------------------------------------------- readers

class Rd:
    def __init__(self, data, what):
        self.d, self.o, self.what = data, 0, what

    def take(self, n):
        if self.o + n > len(self.d):
            die("%s: truncated at %d" % (self.what, self.o))
        b = self.d[self.o:self.o + n]
        self.o += n
        return b

    def i32(self):
        return struct.unpack("<i", self.take(4))[0]

    def u64(self):
        return struct.unpack("<Q", self.take(8))[0]

    def i32s(self, n):
        return list(struct.unpack("<%di" % n, self.take(4 * n)))


def read_trace(data, what, every=1):
    """Parse a whole trace; recompute every record's state hash from the
    accumulated tables (every `every`-th record and the last one when
    every > 1). Returns (header, records)."""
    r = Rd(data, what)
    if r.take(4) != b"B64T":
        die("%s: not a trace" % what)
    ver, ns, nw, npf, sb, nrec, ni, ng = r.i32s(8)
    if ver != 3 or sb != SPRITE_BLOCK or npf % TRACE_PLAYER_FIELDS or ni != 5 * (npf // TRACE_PLAYER_FIELDS) \
            or ng != TRACE_GLOBAL_FIELDS:
        die("%s: trace header %r" % (what, (ver, ns, nw, npf, sb, nrec, ni, ng)))
    np_ = npf // TRACE_PLAYER_FIELDS
    sprites, sectors, walls = {}, [None] * ns, [None] * nw
    recs = []
    for k in range(nrec):
        tick = r.i32()
        if tick != k:
            die("%s: record %d has tick %d" % (what, k, tick))
        inputs = [tuple(r.i32s(5)) for _ in range(np_)]
        pl = r.take(4 * npf)
        gl = r.take(4 * ng)
        live = r.i32()
        for _ in range(r.i32()):
            blk = r.take(SPRITE_BLOCK)
            sprites[struct.unpack_from("<i", blk)[0]] = blk
        for _ in range(r.i32()):
            idx = r.i32()
            if idx not in sprites:
                die("%s: record %d removes sprite %d that is not live" % (what, k, idx))
            del sprites[idx]
        for _ in range(r.i32()):
            idx = r.i32()
            sectors[idx] = r.take(SECTOR_BYTES)
        for _ in range(r.i32()):
            idx = r.i32()
            walls[idx] = r.take(WALL_BYTES)
        sh, wh, gh = r.u64(), r.u64(), r.u64()
        if len(sprites) != live or None in sectors or None in walls:
            die("%s: record %d: %d live sprites listed, %d counted" % (what, k, len(sprites), live))
        if k % every == 0 or k == nrec - 1:
            full = struct.pack("<i", tick) + pl + gl + struct.pack("<i", live) + b"".join(
                sprites[i] for i in sorted(sprites)) + b"".join(sectors) + b"".join(walls)
            if fnv(full) != sh:
                die("%s: record %d state hash does not match its contents" % (what, k))
        g = struct.unpack("<%di" % ng, gl)
        recs.append(dict(tick=tick, inputs=inputs, live=live, hash=sh, world=wh, game=gh,
                         krand_calls=g[0] & 0xffffffff, randomseed=g[1], lockclock=g[3],
                         top=max(sprites) if sprites else -1,
                         players=[struct.unpack_from("<%di" % TRACE_PLAYER_FIELDS, pl, 4 * TRACE_PLAYER_FIELDS * p)
                                  for p in range(np_)],
                         sprites=dict(sprites) if k in (0, 300, 600) else None,
                         sectors=list(sectors) if k in (0, 300, 600) else None,
                         walls=list(walls) if k in (0, 300, 600) else None))
    if r.o != len(data):
        die("%s: %d bytes after the last record" % (what, len(data) - r.o))
    return dict(version=ver, numsectors=ns, numwalls=nw, players=np_, records=nrec), recs


def read_snap(data, what):
    """Parse a snapshot completely; walk its sprite lists. Returns a dict."""
    r = Rd(data, what)
    if r.take(4) != b"B64S" or r.i32() != 1:
        die("%s: not a snapshot" % what)
    (tick, ns, nw, live, maxsect, maxwall, pool, maxstat, ntiles, seed, kc, clock, gx, gy, cbt, _, _, _) = r.i32s(18)
    sectors = [r.take(SECTOR_BYTES) for _ in range(ns)]
    walls = [r.take(WALL_BYTES) for _ in range(nw)]
    spr = [r.take(SPRITE_BYTES) for _ in range(pool)]
    hsect = struct.unpack("<%dh" % (maxsect + 1), r.take(2 * (maxsect + 1)))
    hstat = struct.unpack("<%dh" % (maxstat + 1), r.take(2 * (maxstat + 1)))
    lists = [struct.unpack("<%dh" % pool, r.take(2 * pool)) for _ in range(4)]
    r.take(8 * ntiles)
    statnum = [struct.unpack_from("<h", s, 26)[0] for s in spr]
    sectnum = [struct.unpack_from("<h", s, 24)[0] for s in spr]
    seen = 0
    for st in range(maxstat + 1):
        i, prev, n = hstat[st], -1, 0
        while i >= 0:
            if lists[2][i] != prev or (st < maxstat and statnum[i] != st) or n > pool:
                die("%s: status list %d broken at sprite %d" % (what, st, i))
            prev, i, n = i, lists[3][i], n + 1
        if st < maxstat:
            seen += n
    if seen != live:
        die("%s: %d sprites on the status lists, %d live" % (what, seen, live))
    for sc in range(ns):
        i, prev, n = hsect[sc], -1, 0
        while i >= 0:
            if lists[0][i] != prev or sectnum[i] != sc or n > pool:
                die("%s: sector list %d broken at sprite %d" % (what, sc, i))
            prev, i, n = i, lists[1][i], n + 1
    if r.take(4) != b"DKG1":
        die("%s: no game section" % what)
    np_, npf, ng, sb = r.i32s(4)
    if npf != TRACE_PLAYER_FIELDS or ng != TRACE_GLOBAL_FIELDS or sb != SPRITE_BLOCK:
        die("%s: game section header" % what)
    pl = r.take(4 * npf * np_)
    gl = r.take(4 * ng)
    nl = r.i32()
    blocks = [r.take(SPRITE_BLOCK) for _ in range(nl)]
    rest = r.d[r.o:]
    # the game tables (PutGame): parsed for their sizes
    g = Rd(rest, what + " game tables")
    na = g.i32()
    for _ in range(na):
        _, kind, index, field, _, _ = struct.unpack("<hhiiii", g.take(20))
        if kind not in (0, 1) or index < 0 or index >= (ns if kind == 0 else nw) \
                or field not in ((4, 8) if kind == 0 else (0, 4)):
            die("%s: moving surface target %r" % (what, (kind, index, field)))
    nc = g.i32(); g.take(12 * nc)
    nw2 = g.i32(); g.take(6 * nw2)
    qa, _ = g.i32s(2); g.take(2 * min(qa, 1024))
    nf = g.i32(); g.take(2 * nf * nf)
    g.take(8 * 2048)
    if g.o != len(rest) or nl != live:
        die("%s: game section size" % what)
    return dict(tick=tick, numsectors=ns, numwalls=nw, live=live, pool=pool, tiles=ntiles, randomseed=seed,
                krand_calls=kc & 0xffffffff, totalclock=clock, sectors=sectors, walls=walls,
                blocks={struct.unpack_from("<i", b)[0]: b for b in blocks}, players=pl, globals=gl, tables=rest)


def read_probe(data, what):
    r = Rd(data, what)
    if r.take(4) != b"B64P" or r.i32() != 1:
        die("%s: not a probe file" % what)
    fn, tick, ns, nw, ni, no, n, _ = r.i32s(8)
    if len(data) != 40 + 4 * (ni + no) * n:
        die("%s: size %d for %d records of %d values" % (what, len(data), n, ni + no))
    return dict(function=fn, tick=tick, records=n, inputs=ni, outputs=no)


# ---------------------------------------------------------------- pictures

def write_png(path, w, h, pix, rgb):
    """Indexed 8-bit PNG of a frame buffer and its palette (fixed zlib level: reproducible)."""
    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)
    raw = b"".join(b"\0" + pix[y * w:(y + 1) * w] for y in range(h))
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 3, 0, 0, 0)) +
                chunk(b"PLTE", rgb) + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def read_png(path):
    d = open(path, "rb").read()
    if d[:8] != b"\x89PNG\r\n\x1a\n":
        die("%s: not a PNG" % path)
    o, idat, w = 8, b"", 0
    while o < len(d):
        n = struct.unpack(">I", d[o:o + 4])[0]
        t, body = d[o + 4:o + 8], d[o + 8:o + 8 + n]
        if zlib.crc32(t + body) & 0xffffffff != struct.unpack(">I", d[o + 8 + n:o + 12 + n])[0]:
            die("%s: chunk CRC" % path)
        if t == b"IHDR":
            w, h = struct.unpack(">II", body[:8])
        elif t == b"IDAT":
            idat += body
        o += 12 + n
    raw = zlib.decompress(idat)
    if len(raw) != (w + 1) * h:
        die("%s: image size" % path)
    pix = b"".join(raw[y * (w + 1) + 1:(y + 1) * (w + 1)] for y in range(h))
    return w, h, pix


def read_pose(path):
    out = {}
    for line in open(path):
        w = line.split()
        if len(w) == 2:
            out[w[0]] = w[1] if w[0] == "kind" else int(w[1])
    return out


# ---------------------------------------------------------------- generation

def gen(name):
    s = SETS[name]
    os.makedirs(TMP, exist_ok=True)
    tmp = tempfile.mkdtemp(dir=TMP, prefix="gen-%s-" % name)
    job = map_lines(s) + ["autopilot %d %d" % ((1 << s["players"]) - 1, s["seed"]), "record rec",
                          "run %d" % s["ticks"], "endrecord", "info end"]
    run_job(job, tmp, "duke-gen", limit=1800)
    os.makedirs(os.path.join(HERE, "inputs"), exist_ok=True)
    for p in range(s["players"]):
        src = os.path.join(tmp, "rec-p%d.txt" % p)
        lines = open(src).read().splitlines()
        with open(input_path(name, p), "w") as f:
            f.write("# %s, player %d: replay packets (count fvel svel avel horz bits), made by the oracle's\n"
                    "# autopilot (seed %d) and frozen; test/oracle/duke/capture.py gen %s\n" % (name, p, s["seed"], name))
            f.write("".join(l + "\n" for l in lines if not l.startswith("#")))
    i = read_info(os.path.join(tmp, "end.info"))
    print("%s: %d ticks; end: %s; exits %d, restarts %d" % (
        name, s["ticks"], ", ".join("p%d health %d frags %d kills %d" % (p, d["health"], d["frags"], d["kills"])
                                     for p, d in sorted(i["pl"].items())), i["level_exits_ignored"], i["restarts"]))
    shutil.rmtree(tmp)


# ---------------------------------------------------------------- capture

def oracle_build():
    txt = vault("cat %s/BUILD.txt" % VAULT_DIR)
    b = {"patches": {}, "submodules": {}}
    for line in txt.splitlines():
        w = line.split(None, 1)
        if len(w) < 2:
            continue
        if w[0] == "patch":
            n, h = w[1].split()
            b["patches"][n] = h
        elif w[0] == "submodule":
            n, h = w[1].split()
            b["submodules"][n] = h
        else:
            b[w[0]] = w[1]
    for n, h in b["patches"].items():
        p = os.path.join(PATCH_DIR, n)
        if not os.path.exists(p) or sha256_file(p) != h:
            die("the vault build used patch %s %s, which is not this tree's: rebuild (test/oracle/duke/build.sh)" % (n, h))
    mine = sorted(f for f in os.listdir(PATCH_DIR) if f.endswith(".patch"))
    if mine != sorted(b["patches"]):
        die("the vault build's patch set differs from this tree's: rebuild")
    return b


DATA_FILES = ("DUKE3D.GRP",)
_data_hash = {}


def data_files():
    out = {}
    for f in DATA_FILES:
        p = os.path.join(DATA, f)
        if p not in _data_hash:
            _data_hash[p] = sha256_file(p)
        out[f] = dict(bytes=os.path.getsize(p), sha256=_data_hash[p])
    return out


INFO_KEYS = ("gametype", "plutopak", "byteversion", "volume", "level", "mapcrc", "mapbytes", "numsectors",
             "numwalls", "live_sprites", "top_live_index", "free_head", "skill", "players", "coop", "monsters_off",
             "respawn_monsters", "respawn_items", "respawn_inventory", "marker", "ffire", "god", "player_sprites",
             "spritepool", "maxsprites", "maxsectors", "maxwalls", "maxtiles", "randomseed")


class Put:
    def __init__(self, dest):
        self.dest, self.files = dest, []

    def __call__(self, src, rel, data=None):
        dst = os.path.join(self.dest, rel)
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        if data is None:
            shutil.copyfile(src, dst)
        else:
            with open(dst, "wb") as f:
                f.write(data)
        self.files.append(dict(path=rel, bytes=os.path.getsize(dst), sha256=sha256_file(dst)))
        return dst


def snap_ticks(s):
    if s.get("long"):
        return list(range(0, s["ticks"] + 1, SNAP_EVERY_LONG))
    return [0, 300, 600]


def packets_lines(s, name):
    out = ["packets %s" % input_path(name, 0)]
    out += ["packetsp %d %s" % (p, input_path(name, p)) for p in range(1, s["players"])]
    return out


def compare_snap_record(name, sh, rec, t):
    if sh["tick"] != t or sh["live"] != rec["live"] or sh["randomseed"] != rec["randomseed"] \
            or sh["krand_calls"] != rec["krand_calls"]:
        die("%s: snapshot t%d disagrees with trace record %d" % (name, t, t))
    if rec["sprites"] is not None:
        if sh["sectors"] != rec["sectors"] or sh["walls"] != rec["walls"] or sh["blocks"] != rec["sprites"]:
            die("%s: snapshot t%d tables disagree with trace record %d" % (name, t, t))


def capture_set(name, dest, build):
    """Capture one set into the fixture tree `dest`; returns its manifest."""
    s = SETS[name]
    n, ticks, long_ = s["players"], s["ticks"], s.get("long", False)
    for p in range(n):
        if not os.path.exists(input_path(name, p)):
            die("%s: no packets %s (run: capture.py gen %s)" % (name, input_path(name, p), name))
    os.makedirs(TMP, exist_ok=True)
    tmp = tempfile.mkdtemp(dir=TMP, prefix="cap-%s-" % name)
    put = Put(dest)
    sticks = snap_ticks(s)

    # A: the play run with snapshots, trace (or hash lines), packet recording
    a = os.path.join(tmp, "a")
    job = map_lines(s) + ["info start"] + packets_lines(s, name) + ["record rec", ("hashes" if long_ else "trace") + " play"]
    done = 0
    for t in sticks:
        if t > done:
            job.append("run %d" % (t - done))
            done = t
        job.append("snapshot play-t%d" % t)
    if ticks > done:
        job.append("run %d" % (ticks - done))
    job += ["endtrace", "endrecord", "info end"]
    run_job(job, a, "duke-cap", limit=3600)
    # B: the replay of the packets alone, no snapshots: the same trace
    b = os.path.join(tmp, "b")
    job = map_lines(s) + packets_lines(s, name) + [("hashes" if long_ else "trace") + " play", "run %d" % ticks, "endtrace"]
    run_job(job, b, "duke-replay", limit=3600)
    ext = ".hashes" if long_ else ".trace"
    if open(os.path.join(a, "play" + ext), "rb").read() != open(os.path.join(b, "play" + ext), "rb").read():
        die("%s: the replay without snapshots does not reproduce the run" % name)
    for p in range(n):
        if packet_lines(os.path.join(a, "rec-p%d.txt" % p)) != packet_lines(input_path(name, p))[:ticks]:
            die("%s: the packets consumed are not the input file's (player %d)" % (name, p))

    i0 = read_info(os.path.join(a, "start.info"))
    i1 = read_info(os.path.join(a, "end.info"))
    hash_lines = open(os.path.join(a, "play.hashes")).read().splitlines()
    if len(hash_lines) != ticks + 1:
        die("%s: %d hash lines" % (name, len(hash_lines)))
    recs = None
    if not long_:
        hdr, recs = read_trace(open(os.path.join(a, "play.trace"), "rb").read(), name, every=50)
        if hdr["records"] != ticks + 1 or hdr["players"] != n:
            die("%s: trace header %r" % (name, hdr))
        for k, r in enumerate(recs):
            if hash_lines[k] != "%d %016x %016x %016x" % (k, r["hash"], r["world"], r["game"]):
                die("%s: hash line %d disagrees with the trace" % (name, k))
        for p in range(n):
            pk = packet_lines(input_path(name, p))
            as_trace = [tuple(v[:4]) + (struct.unpack("<i", struct.pack("<I", v[4]))[0],) for v in pk[:ticks]]
            if [recs[k + 1]["inputs"][p] for k in range(ticks)] != as_trace:
                die("%s: the trace inputs of player %d are not the packet file's" % (name, p))
    snaps = {}
    for t in sticks:
        sh = read_snap(open(os.path.join(a, "play-t%d.snap" % t), "rb").read(), "%s t%d" % (name, t))
        if recs is not None:
            compare_snap_record(name, sh, recs[t], t)
        elif sh["tick"] != t:
            die("%s: snapshot t%d has tick %d" % (name, t, sh["tick"]))
        snaps[t] = sh

    for p in range(n):
        put(input_path(name, p), "input/%s-p%d.txt" % (name, p))
    for t in sticks:
        put(os.path.join(a, "play-t%d.snap" % t), "snap/%s/play-t%d.snap" % (name, t))
    if not long_:
        put(os.path.join(a, "play.trace"), "trace/%s/play.trace" % name)
    put(os.path.join(a, "play.hashes"), "trace/%s/play.hashes" % name)

    capture = dict(kind="play", ticks=ticks, records=ticks + 1,
                   input=[dict(path="input/%s-p%d.txt" % (name, p), sha256=sha256_file(input_path(name, p)))
                          for p in range(n)],
                   start=dict({k: i0[k] for k in INFO_KEYS}, krand_draws_after_seed_17=draws_from_17(i0["randomseed"])),
                   start_players=[dict(x=i0["pl"][p]["x"], y=i0["pl"][p]["y"], z=i0["pl"][p]["z"], ang=i0["pl"][p]["ang"],
                                       sect=i0["pl"][p]["sect"], sprite=i0["pl"][p]["sprite"]) for p in range(n)],
                   end=dict(level_exits_ignored=i1["level_exits_ignored"], first_exit_tick=i1["first_exit_tick"],
                            restarts=i1["restarts"], first_restart_tick=i1["first_restart_tick"],
                            krand_calls=i1["krand_calls"], randomseed=i1["randomseed"], lockclock=i1["lockclock"],
                            players=[dict(health=i1["pl"][p]["health"], dead=i1["pl"][p]["dead"],
                                          frags=i1["pl"][p]["frags"], kills=i1["pl"][p]["kills"],
                                          weapon=i1["pl"][p]["weapon"]) for p in range(n)],
                            last_hashes=hash_lines[-1].split()[1:]),
                   peaks=dict(live_sprites=i1["live_peak"], top_live_index=i1["top_live_index_peak"]))

    if not long_:
        # probes at tick 0
        pr = os.path.join(tmp, "p")
        run_job(map_lines(s) + ["probe t0 %d %d" % (PROBES, PROBE_SEED)], pr, "duke-probe")
        for fn in PROBE_FUNCS:
            src = os.path.join(pr, "t0.%s.probe" % fn)
            h = read_probe(open(src, "rb").read(), "%s %s" % (name, fn))
            if h["records"] != PROBES or h["tick"] != 0:
                die("%s: probe %s header %r" % (name, fn, h))
            put(src, "api/%s/t0.%s.probe" % (name, fn))
        capture["probes"] = dict(tick=0, records=PROBES, seed=PROBE_SEED, functions=list(PROBE_FUNCS))
        capture["pictures"] = pictures(name, s, tmp, put, i0)
        capture["saveload"] = saveload(name, s, tmp, put, hash_lines)
    capture["files"] = put.files
    shutil.rmtree(tmp)
    return capture


POSE_SIZES = ((320, 200), (640, 480))


def pictures(name, s, tmp, put, i0):
    """Player-eye pictures at ticks 0, 300, 600 (both sizes) and four posed
    pictures at tick 0 around player 0's start (320x200), in one job of their own."""
    v = os.path.join(tmp, "v")
    st = i0["pl"][0]
    job = map_lines(s) + packets_lines(s, name)
    shots = []
    for t in (0, 300, 600):
        if t:
            job.append("run 300")
        for w, h in POSE_SIZES:
            nm = "player-t%d-%dx%d" % (t, w, h)
            job.append("picplayer %s %d %d" % (nm, w, h))
            shots.append((nm, t))
        if t == 0:
            for k in range(4):
                nm = "pose%d-t0-320x200" % k
                job.append("pic %s 320 200 %d %d f%d %d 100 %d" % (nm, st["x"], st["y"], 40 << 8,
                                                                     (st["ang"] + 512 * k) & 2047, st["sect"]))
                shots.append((nm, 0))
    run_job(job, v, "duke-pic")
    out = []
    for nm, t in shots:
        pose = read_pose(os.path.join(v, nm + ".pose"))
        w, h = pose["width"], pose["height"]
        pix = open(os.path.join(v, nm + ".pix"), "rb").read()
        rgb = open(os.path.join(v, nm + ".rgb"), "rb").read()
        if len(pix) != w * h or len(rgb) != 768 or pose["tick"] != t:
            die("%s: picture %s size" % (name, nm))
        # a pose may face a wall up close: only an (almost) blank frame is an error
        if len(set(pix)) < 4:
            die("%s: picture %s is blank (%d colours)" % (name, nm, len(set(pix))))
        png = os.path.join(v, nm + ".png")
        write_png(png, w, h, pix, rgb)
        put(png, "pose/%s/%s.png" % (name, nm))
        put(os.path.join(v, nm + ".pose"), "pose/%s/%s.pose" % (name, nm))
        out.append(dict(name=nm, tick=t, width=w, height=h, colours=len(set(pix))))
    return out


def saveload(name, s, tmp, put, hash_lines):
    """The game's save at tick 300 of the play run (the run continues to the end
    unchanged), its load over a fresh map start in both modes and the runs that
    follow, compared line by line with the play run's hashes."""
    w = os.path.join(tmp, "s")
    ticks = s["ticks"]
    job = map_lines(s) + packets_lines(s, name) + ["hashes withsave", "run 300", "savegame s300",
                                                    "snapshot save-t300", "run %d" % (ticks - 300), "endhashes"]
    run_job(job, w, "duke-save")
    if open(os.path.join(w, "withsave.hashes")).read().splitlines() != hash_lines:
        die("%s: saving changed the run" % name)
    put(os.path.join(w, "s300.sav"), "saveload/%s/s300.sav" % name)
    put(os.path.join(w, "s300.savx"), "saveload/%s/s300.savx" % name)
    out = dict(tick=300, savx={k: v for k, v in read_info(os.path.join(w, "s300.savx")).items() if k != "pl"})
    if s["players"] > 1:
        out["load"] = "refused by the game: a save of %d players in a one-machine session" % s["players"]
        return out
    for mode in ("exact", "game"):
        d = os.path.join(tmp, "l" + mode)
        os.makedirs(d, exist_ok=True)
        shutil.copyfile(os.path.join(w, "s300.sav"), os.path.join(d, "s300.sav"))
        shutil.copyfile(os.path.join(w, "s300.savx"), os.path.join(d, "s300.savx"))
        job = map_lines(s) + packets_lines(s, name) + ["loadgame s300 %s" % mode, "snapshot load-t300",
                                                        "hashes load", "run %d" % (ticks - 300), "endhashes"]
        run_job(job, d, "duke-load")
        got = open(os.path.join(d, "load.hashes")).read().splitlines()
        want = hash_lines[300:]
        if len(got) != len(want):
            die("%s: load %s: %d hash lines" % (name, mode, len(got)))
        cols = {}
        for col, label in ((1, "state"), (2, "world"), (3, "game")):
            diff = [k for k in range(len(want)) if got[k].split()[col] != want[k].split()[col]]
            cols[label] = dict(equal=len(want) - len(diff), first_differing_tick=(300 + diff[0]) if diff else None)
        sa = read_snap(open(os.path.join(w, "save-t300.snap"), "rb").read(), "save snap")
        sb = read_snap(open(os.path.join(d, "load-t300.snap"), "rb").read(), "load snap")
        same = dict(world=sa["sectors"] == sb["sectors"] and sa["walls"] == sb["walls"],
                    sprites=sa["blocks"] == sb["blocks"], players=sa["players"] == sb["players"],
                    globals=sa["globals"] == sb["globals"], tables=sa["tables"] == sb["tables"],
                    tile_count=sa["tiles"] == sb["tiles"])
        put(os.path.join(d, "load.hashes"), "saveload/%s/load-%s.hashes" % (name, mode))
        put(os.path.join(d, "load-t300.snap"), "saveload/%s/load-%s-t300.snap" % (name, mode))
        out[mode] = dict(hashes_vs_play=cols, snapshot_vs_save=same)
    put(os.path.join(w, "save-t300.snap"), "saveload/%s/save-t300.snap" % name)
    return out


def manifest(name, capture, build):
    s = SETS[name]
    return dict(set=name, why=s["why"], game="Duke Nukem 3D: Atomic Edition 1.5 (DUKE3D.GRP)",
                oracle=dict(project=build["project"], commit=build["commit"], submodules=build["submodules"],
                            patches=build["patches"], flags=build["flags"], cflags=build["cflags"],
                            compiler=build["compiler"], binary_sha256=build["binary"]),
                data=data_files(),
                settings=dict(tick_rate=30, totalclock="4 x ticks since the last map start, restart or load",
                              skill=capture["start"]["skill"], players=s["players"], mode=s.get("mode", 0),
                              sprite_pool=4096, sound="off", messages="off", autoaim=1, mouse_aiming=0,
                              weapon_switch=3, auto_run=0, char="unsigned", restart=s.get("restart", 0),
                              autopilot_seed=s["seed"]),
                map=dict(episode=s["map"][0], level=s["map"][1]),
                captures=[capture])


def do_capture(names, dest):
    build = oracle_build()
    os.makedirs(os.path.join(dest, "manifest"), exist_ok=True)
    for name in names:
        cap = capture_set(name, dest, build)
        with open(os.path.join(dest, "manifest", name + ".json"), "w") as f:
            json.dump(manifest(name, cap, build), f, indent=1, sort_keys=True)
            f.write("\n")
        e = cap["end"]
        print("%s: %d records, %d files, last state hash %s, live peak %d, top index %d, exits %d, restarts %d" % (
            name, cap["records"], len(cap["files"]), e["last_hashes"][0], cap["peaks"]["live_sprites"],
            cap["peaks"]["top_live_index"], e["level_exits_ignored"], e["restarts"]), flush=True)


# ---------------------------------------------------------------- map-start sweep

def all_maps():
    # Atomic Edition: E1 L1-L8, E2-E4 L1-L11 (episode 1's L9-L11 are absent from this GRP)
    return [(1, l) for l in range(1, 9)] + [(e, l) for e in (2, 3, 4) for l in range(1, 12)]


def sweep(dest):
    build = oracle_build()
    os.makedirs(TMP, exist_ok=True)
    tmp = tempfile.mkdtemp(dir=TMP, prefix="sweep-")
    maps = []
    for e, l in all_maps():
        row = {"episode": e, "level": l}
        for players in (1, 2):
            d = os.path.join(tmp, "e%dl%d-%d" % (e, l, players))
            job = (["players 2 0"] if players == 2 else []) + ["map %d %d" % (e, l), "info t0", "hashes idle",
                                                                 "run 300", "endhashes", "info t300"]
            run_job(job, d, "duke-sweep")
            i0, i1 = read_info(os.path.join(d, "t0.info")), read_info(os.path.join(d, "t300.info"))
            key = "single" if players == 1 else "dukematch2"
            row["mapfile"] = i0["mapfile"]
            row[key] = dict(numsectors=i0["numsectors"], numwalls=i0["numwalls"], live_t0=i0["live_sprites"],
                            randomseed_t0=i0["randomseed"], krand_draws_after_seed_17=draws_from_17(i0["randomseed"]),
                            top_live_index_t0=i0["top_live_index"], free_head_t0=i0["free_head"],
                            player_starts=i0["player_sprites"], mapcrc=i0["mapcrc"], mapbytes=i0["mapbytes"],
                            idle300=dict(live_peak=i1["live_peak"], top_live_index_peak=i1["top_live_index_peak"],
                                         live_t300=i1["live_sprites"],
                                         last_hashes=open(os.path.join(d, "idle.hashes")).read().split()[-3:]))
        maps.append(row)
        print("E%dL%d %s: %d sectors, %d walls, %d live (top %d), %d starts" % (
            e, l, row["mapfile"], row["single"]["numsectors"], row["single"]["numwalls"], row["single"]["live_t0"],
            row["single"]["top_live_index_t0"], row["dukematch2"]["player_starts"]), flush=True)
    shutil.rmtree(tmp)
    out = dict(what="map start of every map, single player and two-player dukematch (fake multiplayer "
                    "defaults), then 300 idle ticks (all-zero packets)",
               oracle=dict(commit=build["commit"], patches=build["patches"], binary_sha256=build["binary"]),
               data=data_files(), sprite_pool=4096, maps=maps,
               peaks=dict(live_t0=max(m["single"]["live_t0"] for m in maps),
                          top_live_index_t0=max(max(m["single"]["top_live_index_t0"], m["dukematch2"]["top_live_index_t0"])
                                                for m in maps),
                          live_idle300=max(max(m["single"]["idle300"]["live_peak"], m["dukematch2"]["idle300"]["live_peak"])
                                           for m in maps),
                          top_live_index_idle300=max(max(m["single"]["idle300"]["top_live_index_peak"],
                                                         m["dukematch2"]["idle300"]["top_live_index_peak"]) for m in maps)))
    os.makedirs(os.path.join(dest, "manifest"), exist_ok=True)
    with open(os.path.join(dest, "manifest", "mapstart.json"), "w") as f:
        json.dump(out, f, indent=1, sort_keys=True)
        f.write("\n")
    print("sweep: %d maps; peaks %r" % (len(maps), out["peaks"]))


# ---------------------------------------------------------------- verify, check

def tree_files(root, sub):
    out = {}
    for s in sub:
        base = os.path.join(root, s)
        for dp, _, fs in os.walk(base):
            for f in fs:
                p = os.path.join(dp, f)
                out[os.path.relpath(p, root)] = sha256_file(p)
    return out


def set_dirs(names):
    out = ["manifest"]
    for n in names:
        out += ["snap/%s" % n, "trace/%s" % n, "api/%s" % n, "pose/%s" % n, "saveload/%s" % n]
    return out


def verify(names):
    os.makedirs(TMP, exist_ok=True)
    trees = []
    for k in range(2):
        t = tempfile.mkdtemp(dir=TMP, prefix="verify%d-" % k)
        do_capture(names, t)
        trees.append(t)
    a, b = (tree_files(t, set_dirs(names) + ["input"]) for t in trees)
    if a != b:
        bad = sorted(set(a) ^ set(b) | {k for k in set(a) & set(b) if a[k] != b[k]})
        die("verify: the two captures differ: %s" % ", ".join(bad[:20]))
    # and the fixture tree itself
    c = tree_files(FIX, set_dirs(names) + ["input"])
    want = {k: v for k, v in a.items() if not k.startswith("manifest/mapstart")}
    have = {k: v for k, v in c.items() if k in want}
    if want != have:
        bad = sorted(k for k in want if have.get(k) != want[k])
        die("verify: the fixture tree differs from fresh captures: %s" % ", ".join(bad[:20]))
    for t in trees:
        shutil.rmtree(t)
    print("verify: %d files, two fresh captures and the fixture tree identical" % len(a))


def check_file(rel, path):
    data = open(path, "rb").read()
    if rel.endswith(".trace"):
        read_trace(data, rel)
    elif rel.endswith(".snap"):
        read_snap(data, rel)
    elif rel.endswith(".probe"):
        read_probe(data, rel)
    elif rel.endswith(".png"):
        read_png(path)


def check(root=FIX, quiet=False):
    # this script's manifests only (other Duke oracle scripts share the directory)
    mans = sorted(n + ".json" for n in SETS if os.path.exists(os.path.join(root, "manifest", n + ".json")))
    n = 0
    for m in mans:
        man = json.load(open(os.path.join(root, "manifest", m)))
        for cap in man["captures"]:
            for fe in cap["files"]:
                p = os.path.join(root, fe["path"])
                if not os.path.exists(p) or os.path.getsize(p) != fe["bytes"] or sha256_file(p) != fe["sha256"]:
                    die("check: %s differs from manifest %s" % (fe["path"], m))
                check_file(fe["path"], p)
                n += 1
    if not quiet:
        print("check: %d files from %d manifests read and verified" % (n, len(mans)))
    return n


def negative_control():
    """A copy of one trace with one byte changed must fail the trace reader."""
    src = None
    for n in ("e1l1", "e1l2", "e2l1", "dm"):
        p = os.path.join(FIX, "trace", n, "play.trace")
        if os.path.exists(p):
            src = p
            break
    if not src:
        return
    data = bytearray(open(src, "rb").read())
    data[len(data) // 2] ^= 1
    r = subprocess.run([sys.executable, "-c", "import sys; sys.path.insert(0, %r); import capture; "
                        "capture.read_trace(open(%r, 'rb').read(), 'flipped')" % (HERE, "/dev/stdin")],
                       input=bytes(data), capture_output=True)
    if r.returncode == 0:
        die("check: negative control: a trace with one flipped byte was accepted")
    print("check: negative control caught (%s)" % r.stderr.decode().strip().splitlines()[-1])


def main(argv):
    if not argv or argv[0] in ("-h", "--help"):
        print(__doc__)
        return
    cmd = argv[0]
    if cmd == "list":
        for k, s in SETS.items():
            print("%-6s E%dL%d %d player(s) %6d ticks  %s" % (k, s["map"][0], s["map"][1], s["players"], s["ticks"], s["why"]))
    elif cmd == "gen":
        for n in argv[1:] or list(SETS):
            gen(n)
    elif cmd == "sweep":
        sweep(FIX)
    elif cmd == "verify":
        verify(argv[1:] or list(SETS))
    elif cmd == "check":
        check()
        negative_control()
    else:
        names = list(SETS) if argv == ["all"] else argv
        for n in names:
            if n not in SETS:
                die("unknown set %s" % n)
        do_capture(names, FIX)


if __name__ == "__main__":
    main(sys.argv[1:])
