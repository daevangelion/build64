# SPDX-License-Identifier: MIT
"""Readers for the player's Duke Nukem 3D data (dirty-side spec tooling).

GRP archive, ART tiles, Build v7 maps and the CON scripts' tokens, read from
$B64_WORK/data/duke (DUKE3D.GRP; the loose CON files take precedence over the
archive's, as the game loads them). Shared by test/oracle/duke/*.py. Nothing
here writes data or derived output into the repository.
"""
import os
import re
import struct
import subprocess

WORK = os.environ.get("B64_WORK", os.path.expanduser("~/work/build64"))
DATA = os.path.join(WORK, "data", "duke")
FIX = os.path.join(WORK, "fixtures", "duke")


def run_job(lines, outdir, name, vault_dir):
    """Run one oracle job (test/oracle/duke/USAGE.txt) with the build in the vault
    directory `vault_dir` (relative to $HOME, e.g. .build64-dirty/notes/<Name>/oracle-duke).
    Returns (ok, aborted): ok False when the job failed or the game ended the process."""
    os.makedirs(outdir, exist_ok=True)
    job = os.path.join(outdir, "job.txt")
    with open(job, "w") as f:
        f.write("out %s\n" % outdir)
        f.write("".join(l + "\n" for l in lines))
    r = subprocess.run(["podman", "unshare", "env", "B64_WORK=%s" % WORK, "sh",
                        os.path.join(os.path.expanduser("~"), vault_dir, "run-job.sh"), job,
                        "%s-%d" % (name, os.getpid())], capture_output=True, text=True)
    if os.path.exists(os.path.join(outdir, "FAILED.txt")):
        raise RuntimeError("job %s failed:\n%s%s" % (name, r.stdout, r.stderr))
    aborted = os.path.exists(os.path.join(outdir, "ABORTED.txt"))
    return not r.returncode and not aborted, aborted


def vault_build_info(vault_dir):
    """The lines of BUILD.txt of an oracle build in the vault."""
    r = subprocess.run(["podman", "unshare", "cat", os.path.join(os.path.expanduser("~"), vault_dir, "BUILD.txt")],
                       capture_output=True, text=True)
    return [l for l in r.stdout.splitlines() if l.strip()]


def sha256_file(path):
    import hashlib
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()


class Grp:
    """A Ken Silverman GRP: 16-byte header, count x (12-byte name, u32 size), data."""

    def __init__(self, path=None):
        self.path = path or os.path.join(DATA, "DUKE3D.GRP")
        with open(self.path, "rb") as f:
            head = f.read(16)
            if head[:12] != b"KenSilverman":
                raise ValueError("not a GRP: " + self.path)
            n = struct.unpack("<I", head[12:16])[0]
            table = f.read(16 * n)
        self.entries = {}
        self.order = []
        off = 16 + 16 * n
        for i in range(n):
            name = table[16 * i:16 * i + 12].rstrip(b"\0").decode("ascii").upper()
            size = struct.unpack("<I", table[16 * i + 12:16 * i + 16])[0]
            self.entries[name] = (off, size)
            self.order.append(name)
            off += size

    def names(self, ext=None):
        return [n for n in self.order if ext is None or n.endswith("." + ext.upper())]

    def read(self, name):
        off, size = self.entries[name.upper()]
        with open(self.path, "rb") as f:
            f.seek(off)
            return f.read(size)


def read_file(name, grp=None):
    """A game file as the game loads it: a loose copy in DATA first, else the GRP's."""
    loose = os.path.join(DATA, name.upper())
    if os.path.exists(loose):
        with open(loose, "rb") as f:
            return f.read()
    return (grp or Grp()).read(name)


class Art:
    """All tiles of the TILESnnn.ART files: sizes, picanm and pixel offsets."""

    def __init__(self, grp=None):
        grp = grp or Grp()
        self.sx, self.sy, self.picanm, self.src = {}, {}, {}, {}
        for name in sorted(grp.names("ART")):
            b = grp.read(name)
            ver, _n, start, end = struct.unpack_from("<4i", b, 0)
            if ver != 1:
                raise ValueError(name)
            cnt = end - start + 1
            xs = struct.unpack_from("<%dh" % cnt, b, 16)
            ys = struct.unpack_from("<%dh" % cnt, b, 16 + 2 * cnt)
            an = struct.unpack_from("<%dI" % cnt, b, 16 + 4 * cnt)
            pos = 16 + 8 * cnt
            for k in range(cnt):
                t = start + k
                self.sx[t], self.sy[t], self.picanm[t] = xs[k], ys[k], an[k]
                self.src[t] = (name, pos)
                pos += xs[k] * ys[k]

    def size(self, t):
        return self.sx.get(t, 0), self.sy.get(t, 0)

    def offsets(self, t):
        a = self.picanm.get(t, 0)
        return struct.unpack("b", bytes([(a >> 8) & 255]))[0], struct.unpack("b", bytes([(a >> 16) & 255]))[0]

    def anim(self, t):
        """(frames, type, speed) from picanm: type 0 none, 1 oscillate, 2 forward, 3 backward."""
        a = self.picanm.get(t, 0)
        return a & 63, (a >> 6) & 3, (a >> 24) & 15

    def pixels(self, t, grp=None):
        """Column-major palette indices, or b'' for an empty tile."""
        name, pos = self.src[t]
        w, h = self.size(t)
        return (grp or Grp()).read(name)[pos:pos + w * h]


SECTOR = struct.Struct("<hhiiHHhhbBBBhhbBBBBBhhh")
SECTOR_F = ("wallptr wallnum ceilingz floorz ceilingstat floorstat ceilingpicnum ceilingheinum ceilingshade "
            "ceilingpal ceilingxpanning ceilingypanning floorpicnum floorheinum floorshade floorpal floorxpanning "
            "floorypanning visibility filler lotag hitag extra").split()
WALL = struct.Struct("<iihhhHhhbBBBBBhhh")
WALL_F = "x y point2 nextwall nextsector cstat picnum overpicnum shade pal xrepeat yrepeat xpanning ypanning lotag hitag extra".split()
SPRITE = struct.Struct("<iiiHhbBBBBBbbhhhhhhhhhh")
SPRITE_F = ("x y z cstat picnum shade pal clipdist filler xrepeat yrepeat xoffset yoffset sectnum statnum ang owner "
            "xvel yvel zvel lotag hitag extra").split()


class Rec(dict):
    __getattr__ = dict.__getitem__


class Map:
    """A Build v7 map file."""

    def __init__(self, data, name=""):
        self.name = name
        ver, self.x, self.y, self.z, self.ang, self.sect = struct.unpack_from("<iiiihh", data, 0)
        if ver != 7:
            raise ValueError("map version %d" % ver)
        p = 20
        (ns,) = struct.unpack_from("<H", data, p); p += 2
        self.sectors = [Rec(zip(SECTOR_F, SECTOR.unpack_from(data, p + 40 * i))) for i in range(ns)]
        p += 40 * ns
        (nw,) = struct.unpack_from("<H", data, p); p += 2
        self.walls = [Rec(zip(WALL_F, WALL.unpack_from(data, p + 32 * i))) for i in range(nw)]
        p += 32 * nw
        (nsp,) = struct.unpack_from("<H", data, p); p += 2
        self.sprites = [Rec(zip(SPRITE_F, SPRITE.unpack_from(data, p + 44 * i))) for i in range(nsp)]
        self.wallsect = [0] * nw
        for s, sec in enumerate(self.sectors):
            for w in range(sec.wallptr, sec.wallptr + sec.wallnum):
                self.wallsect[w] = s


def maps(grp=None):
    """Every map of the archive, in archive order: [(name, Map)]."""
    grp = grp or Grp()
    return [(n, Map(grp.read(n), n)) for n in grp.names("MAP")]


_TOKEN = re.compile(r"//[^\n]*|/\*.*?\*/|\S+", re.S)


def con_tokens(name="GAME.CON", grp=None, seen=None):
    """The CON script's tokens with `include` expanded, comments dropped: [(file, token)]."""
    grp = grp or Grp()
    seen = seen if seen is not None else set()
    text = read_file(name, grp).decode("latin-1")
    out = []
    toks = [t for t in _TOKEN.findall(text) if not t.startswith(("//", "/*"))]
    i = 0
    while i < len(toks):
        if toks[i].lower() == "include" and i + 1 < len(toks):
            inc = toks[i + 1].upper()
            if inc not in seen:
                seen.add(inc)
                out += con_tokens(inc, grp, seen)
            i += 2
            continue
        out.append((name.upper(), toks[i]))
        i += 1
    return out


def con_lines(name="GAME.CON", grp=None, seen=None):
    """The CON script's lines with `include` expanded and comments removed: [(file, line)]."""
    grp = grp or Grp()
    seen = seen if seen is not None else set()
    text = read_file(name, grp).decode("latin-1")
    text = re.sub(r"/\*.*?\*/", lambda m: "\n" * m.group(0).count("\n"), text, flags=re.S)
    out = []
    for line in text.splitlines():
        line = line.split("//", 1)[0]
        parts = line.split()
        if len(parts) >= 2 and parts[0].lower() == "include":
            inc = parts[1].upper()
            if inc not in seen:
                seen.add(inc)
                out += con_lines(inc, grp, seen)
            continue
        out.append((name.upper(), line))
    return out


def con_defines(grp=None):
    """`define NAME value` over the whole script: {NAME: int}."""
    toks = [t for _, t in con_tokens(grp=grp)]
    d = {}
    for i, t in enumerate(toks):
        if t.lower() == "define" and i + 2 < len(toks):
            try:
                d[toks[i + 1]] = int(toks[i + 2])
            except ValueError:
                pass
    return d
