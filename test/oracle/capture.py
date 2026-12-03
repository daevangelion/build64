#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Oracle capture driver (dirty side). Writes job files, runs the oracle in
the vault (podman unshare), and exports what it wrote to the fixture tree
through fixed layouts and key allowlists: numbers and pictures only.

  capture.py list                 capture sets
  capture.py <set> [...]          capture sets into the fixture tree
  capture.py all                  every set
  capture.py verify <set> [...]   capture each set twice into scratch and
                                  compare every file hash (must be identical)

Environment: B64_WORK (default ~/work/build64), B64_FIXTURES (default
$B64_WORK/fixtures), B64_ORACLE_TMP (default $B64_WORK/tmp/oracle), B64_DATA
(default $B64_WORK/data/blood).
Fixture layouts: docs/specs/oracle-fixtures.md.
"""
import hashlib
import json
import os
import pathlib
import shutil
import struct
import subprocess
import sys
import time
import zlib

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import b64fix  # noqa: E402

WORK = pathlib.Path(os.environ.get("B64_WORK", pathlib.Path.home() / "work" / "build64"))
FIX = pathlib.Path(os.environ.get("B64_FIXTURES", WORK / "fixtures"))
TMP = pathlib.Path(os.environ.get("B64_ORACLE_TMP", WORK / "tmp" / "oracle"))
DATA = pathlib.Path(os.environ.get("B64_DATA", WORK / "data" / "blood"))
ENV = dict(
    line.split("=", 1) for line in (HERE / "oracle.env").read_text().splitlines()
    if line and not line.startswith("#")
)
ENV = {k: v.strip('"') for k, v in ENV.items()}
SIZES = ((320, 200), (640, 480))
PROBE_CALLS = 20000
# Sprite pool of every capture (decision D16: the cart runs 2048; 4096 is the
# 1.21 value). B64_SPRITE_POOL=4096 captures at the original size instead.
SPRITE_POOL = int(os.environ.get("B64_SPRITE_POOL", "2048"))

# Capture sets. `sims`: scripted runs (input file, ticks, snapshot ticks with
# probes, trace). `poses`: camera poses rendered at tick 0 of a fresh map.
SETS = {
    "e1m1": dict(
        map="E1M1", cryptic=0, poses="poses/e1m1.txt",
        sims=[
            dict(name="walk", input="inputs/e1m1-walk.txt", ticks=600, snaps=(0, 300, 600), trace=True),
            dict(name="move", input="inputs/e1m1-move.txt", ticks=600, snaps=(), trace=True),
            dict(name="act", input="inputs/e1m1-act.txt", ticks=600, snaps=(), trace=True),
        ]),
    # most sloped sectors relative to its size in the base game, and water
    "e2m7": dict(
        map="E2M7", cryptic=0, poses="poses/e2m7.txt",
        sims=[dict(name="start", input=None, ticks=0, snaps=(0,), trace=False)]),
    # most sectors (986) and most sloped sectors (300) of all maps in the data extract
    "cp09": dict(
        map="CP09", cryptic=1, poses="poses/cp09.txt",
        sims=[dict(name="start", input=None, ticks=0, snaps=(0,), trace=False)]),
    # wall mirrors (poses requested by the renderer side); snapshot only, no probes
    "e1m3": dict(
        map="E1M3", cryptic=0, poses="poses/e1m3.txt",
        sims=[dict(name="start", input=None, ticks=0, snaps=(0,), trace=False, probes=False)]),
    "dm1": dict(
        map="DM1", cryptic=0, poses="poses/dm1.txt",
        sims=[dict(name="start", input=None, ticks=0, snaps=(0,), trace=False, probes=False)]),
    "e2m6": dict(
        map="E2M6", cryptic=0, poses="poses/e2m6.txt",
        sims=[dict(name="start", input=None, ticks=0, snaps=(0,), trace=False, probes=False)]),
    # pickups drawn as voxel models (poses from the render spec owner); pictures only
    "e1m4": dict(
        map="E1M4", cryptic=0, poses="poses/e1m4.txt", sims=[],
        note="voxel models on: the oracle's defaults (detail level 4, voxels enabled)"),
}

# Allowlists: the only keys that leave the vault side in text form.
POSE_KEYS = ("tick", "width", "height", "x", "y", "z", "ang_q16", "horiz_q16", "sect",
             "viewingrange", "yxaspect", "visibility")
INFO_KEYS = ("numsectors", "numwalls", "numsprites", "map_crc", "skill", "vanilla", "autoaim",
             "weaponswitch", "compat", "spritepool")
INPUT_COLUMNS = 12


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


def vault(script, **env):
    """Run a shell line inside the vault namespace."""
    prefix = " ".join("%s=%s" % kv for kv in env.items())
    return subprocess.run(["podman", "unshare", "sh", "-c", (prefix + " " + script).strip()],
                          capture_output=True, text=True)


def run_job(job, name, cryptic):
    t0 = time.monotonic()
    r = vault('sh "$HOME/%s/run-job.sh" "%s" "%s"' % (ENV["ORACLE_VAULT_DIR"], job, name),
              B64_CRYPTIC=cryptic, B64_DATA=DATA)
    if r.returncode:
        raise SystemExit("capture: oracle job %s failed\n%s" % (job, r.stderr[-2000:]))
    return time.monotonic() - t0


def read_kv(path, allowed):
    """key value lines -> {key: int}, allowlisted keys only, integers only."""
    out = {}
    for line in path.read_text().splitlines():
        parts = line.split()
        if len(parts) == 2 and parts[0] in allowed:
            out[parts[0]] = int(parts[1])
    missing = [k for k in allowed if k not in out]
    if missing:
        raise SystemExit("capture: %s lacks %s" % (path, missing))
    return out


def read_poses(path):
    """[name, x, y, z, ang, horiz, sect, tick] per line; tick is optional (default 0)."""
    poses = []
    for line in path.read_text().splitlines():
        line = line.split("#")[0].split()
        if not line:
            continue
        if len(line) == 7:
            line.append("0")
        if len(line) != 8 or not line[0].replace("-", "").replace("_", "").isalnum() or int(line[7]) < 0:
            raise SystemExit("capture: bad pose line in %s: %s" % (path, line))
        poses.append(line)
    return poses


def check_input(path):
    """The input format is 12 integers per line; anything else is rejected."""
    ticks = 0
    for line in path.read_text().splitlines():
        line = line.split("#")[0].split()
        if not line:
            continue
        vals = [int(v) for v in line]
        if len(vals) != INPUT_COLUMNS or vals[0] < 1:
            raise SystemExit("capture: bad input line in %s" % path)
        ticks += vals[0]
    return ticks


def write_png(path, w, h, pix, pal):
    """8-bit indexed PNG: the oracle's frame and its 256-colour palette, exact."""
    if len(pix) != w * h or len(pal) != 768:
        raise SystemExit("capture: picture size mismatch for %s" % path)

    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data))
    raw = b"".join(b"\0" + pix[y * w:(y + 1) * w] for y in range(h))
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 3, 0, 0, 0))
                     + chunk(b"PLTE", pal) + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def data_hashes(cryptic):
    """SHA-256 of the data files a capture depends on."""
    names = sorted(p for p in DATA.iterdir() if p.is_file() and p.suffix.lower() in (".rff", ".art", ".dat", ".ini"))
    if cryptic:
        names += sorted(p for p in (DATA / "cryptic").iterdir() if p.is_file() and p.suffix.lower() in
                        (".map", ".art", ".ini"))
    return {str(p.relative_to(DATA)): sha256(p) for p in names}


def oracle_info():
    """Commit, patch hashes, flags and binary hash of the vault build; refuses a stale build."""
    build = vault('cat "$HOME/%s/BUILD.txt"; sha256sum < "$HOME/%s/nblood/nblood"'
                  % (ENV["ORACLE_VAULT_DIR"], ENV["ORACLE_VAULT_DIR"])).stdout.splitlines()
    oracle = {"project": ENV["ORACLE_PROJECT"], "commit": ENV["ORACLE_COMMIT"], "patches": {},
              "flags": ENV["ORACLE_MAKE_FLAGS"]}
    for line in build:
        parts = line.split()
        if parts[:1] == ["commit"] and parts[1] != ENV["ORACLE_COMMIT"]:
            raise SystemExit("capture: the vault build is not at the pinned commit")
        if parts[:1] == ["patch"]:
            oracle["patches"][parts[1]] = parts[2]
        if parts[:1] == ["compiler"]:
            oracle["compiler"] = parts[1]
        if len(parts) == 2 and parts[1] == "-":
            oracle["binary_sha256"] = parts[0]
    for p in sorted((HERE / "patches").glob("*.patch")):
        if oracle["patches"].get(p.name) != sha256(p):
            raise SystemExit("capture: the vault build does not match %s; run build.sh" % p.name)
    return oracle


CLOCK_NOTE = ("totalclock is pinned to the tick clock: it reads 4*n while tick n+1 is processed and when "
              "anything is captured after n ticks; the wall clock is never read")
SOUND_NOTE = "off (no device); the view-only random generator is not exported"


class Capture:
    def __init__(self, name, fix):
        self.name, self.cfg, self.fix = name, SETS[name], fix
        self.key = name
        self.raw = TMP / "raw" / name
        self.jobs = TMP / "jobs" / name
        for d in (self.raw, self.jobs):
            shutil.rmtree(d, ignore_errors=True)
            d.mkdir(parents=True)
        self.files = []
        self.captures = []
        self.times = {}

    def out(self, rel, data=None, src=None):
        path = self.fix / rel
        path.parent.mkdir(parents=True, exist_ok=True)
        if src is not None:
            shutil.copyfile(src, path)
        else:
            path.write_bytes(data)
        entry = {"path": rel, "bytes": path.stat().st_size, "sha256": sha256(path)}
        self.files.append(entry)
        return entry

    def job(self, name, lines):
        path = self.jobs / (name + ".job")
        head = ["out %s" % self.raw, "vanilla 0", "skill 2", "spritepool %d" % SPRITE_POOL,
                "map %s" % self.cfg["map"]]
        path.write_text("\n".join(head + lines) + "\n")
        self.times[name] = run_job(path, "%s-%s" % (self.name, name), self.cfg["cryptic"])

    def sim(self, sim):
        name, lines, files = sim["name"], [], []
        inp = None
        if sim["input"]:
            src = HERE / sim["input"]
            if check_input(src) < sim["ticks"]:
                raise SystemExit("capture: %s is shorter than %d ticks" % (src, sim["ticks"]))
            inp = self.out("input/%s" % src.name, src=src)
            lines.append("input %s" % src)
        lines.append("info %s" % name)
        if sim["trace"]:
            lines.append("trace %s" % name)
        at = 0
        for i, tick in enumerate(sorted(set(sim["snaps"]) | {sim["ticks"]})):
            if tick > at:
                lines.append("run %d" % (tick - at))
                at = tick
            if tick in sim["snaps"]:
                tag = "%s-t%d" % (name, tick)
                lines.append("snapshot %s" % tag)
                if sim.get("probes", True):
                    lines.append("probe %s %d %d" % (tag, PROBE_CALLS, 1000 + i))
        if sim["trace"]:
            lines.append("endtrace")
        self.job(name, lines)

        info = read_kv(self.raw / (name + ".info"), INFO_KEYS)
        if (info["spritepool"], info["vanilla"], info["skill"]) != (SPRITE_POOL, 0, 2):
            raise SystemExit("capture: the oracle did not run with the requested settings")
        peaks = None
        for tick in sim["snaps"]:
            tag = "%s-t%d" % (name, tick)
            snap = b64fix.Snapshot((self.raw / (tag + ".snap")).read_bytes())
            bad = snap.check()
            if bad or snap.header["tick"] != tick:
                raise SystemExit("capture: snapshot %s: %s" % (tag, bad))
            files.append(self.out("snap/%s/%s.snap" % (self.key, tag), src=self.raw / (tag + ".snap")))
            for fid, (func, _, _) in sorted(b64fix.PROBE_FUNCS.items()) if sim.get("probes", True) else ():
                src = self.raw / ("%s.%s.probe" % (tag, func))
                probe = b64fix.Probe(src.read_bytes())
                if probe.func != fid or probe.count != PROBE_CALLS or probe.tick != tick:
                    raise SystemExit("capture: probe %s" % src)
                files.append(self.out("api/%s/%s-%s.probe" % (func, self.key, tag), src=src))
        if sim["trace"]:
            src = self.raw / (name + ".trace")
            trace = b64fix.Trace(src.read_bytes(), keep=False)
            if trace.hash_errors or trace.count != sim["ticks"] + 1:
                raise SystemExit("capture: trace %s does not verify" % src)
            files.append(self.out("trace/%s/%s.trace" % (self.key, name), src=src))
            peaks = {"live_sprites": trace.peak_live,
                     "per_statnum": {str(k): v for k, v in sorted(trace.peak_stat.items())}}
        self.captures.append({"kind": "sim", "name": name, "map": self.cfg["map"], "ticks": sim["ticks"],
                              "input": inp, "state": info, "peaks": peaks, "files": files})

    def pics(self):
        poses = read_poses(HERE / self.cfg["poses"])
        ticks = sorted({int(p[7]) for p in poses})
        for tick in ticks:  # one run per tick: idle input up to the tick, then the pictures
            lines = ["run %d" % tick] if tick else []
            for w, h in SIZES:
                for p in poses:
                    if int(p[7]) == tick:
                        lines.append("pic %s-%dx%d %d %d %s" % (p[0], w, h, w, h, " ".join(p[1:7])))
            self.job("pics" if not tick else "pics-t%d" % tick, lines)
        files, rows, palettes = {t: [] for t in ticks}, [], {}
        for p in poses:
            for w, h in SIZES:
                tag = "%s-%dx%d" % (p[0], w, h)
                rec = read_kv(self.raw / (tag + ".pose"), POSE_KEYS)
                if (rec["width"], rec["height"], rec["tick"]) != (w, h, int(p[7])):
                    raise SystemExit("capture: picture %s has the wrong size" % tag)
                pal = (self.raw / (tag + ".rgb")).read_bytes()
                pix = (self.raw / (tag + ".pix")).read_bytes()
                if len(set(pix)) < 8:
                    raise SystemExit("capture: picture %s is nearly a flat colour" % tag)
                palname = "palette-%s.rgb" % hashlib.sha256(pal).hexdigest()[:8]
                palettes[palname] = pal
                rel = "pic/%s/%s.png" % (self.key, tag)
                (self.fix / rel).parent.mkdir(parents=True, exist_ok=True)
                write_png(self.fix / rel, w, h, pix, pal)
                files[int(p[7])].append(self.out(rel, src=None, data=(self.fix / rel).read_bytes()))
                rows.append([tag + ".png"] + [str(rec[k]) for k in POSE_KEYS] + [palname])
        table = "# build64 oracle pose records; docs/specs/oracle-fixtures.md section 6\n"
        if self.cfg.get("note"):
            table += "# %s\n" % self.cfg["note"]
        table += " ".join(["file"] + list(POSE_KEYS) + ["palette"]) + "\n"
        table += "".join(" ".join(r) + "\n" for r in rows)
        files[ticks[0]].append(self.out("pic/%s/poses.txt" % self.key, data=table.encode()))
        for palname, pal in sorted(palettes.items()):
            files[ticks[0]].append(self.out("pic/%s/%s" % (self.key, palname), data=pal))
        for tick in ticks:
            self.captures.append({"kind": "pictures", "map": self.cfg["map"], "tick": tick, "files": files[tick]})

    def manifest(self):
        manifest = {
            "format": 1,
            "set": self.name,
            "oracle": oracle_info(),
            "settings": {"vanilla": 0, "noone_extensions": 0, "skill": 2, "game": "single player",
                         "cryptic_passage": self.cfg["cryptic"], "probe_calls": PROBE_CALLS,
                         "sprite_pool": SPRITE_POOL, "clock": CLOCK_NOTE, "sound": SOUND_NOTE},
            "data": data_hashes(self.cfg["cryptic"]),
            "captures": self.captures,
        }
        path = self.fix / "manifest" / (self.name + ".json")
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(json.dumps(manifest, indent=1, sort_keys=True) + "\n")

    def run(self):
        t0 = time.monotonic()
        for sub in ("snap", "pic"):
            shutil.rmtree(self.fix / sub / self.key, ignore_errors=True)
        for f in self.fix.glob("trace/%s/*.trace" % self.key):  # play-session files in there are not ours
            f.unlink()
        for f in self.fix.glob("api/*/%s-*.probe" % self.key):
            f.unlink()
        self.pics()
        for sim in self.cfg["sims"]:
            self.sim(sim)
        self.manifest()
        shutil.rmtree(self.raw, ignore_errors=True)
        shutil.rmtree(self.jobs, ignore_errors=True)
        total = sum(f["bytes"] for f in self.files)
        print("%s: %d files, %d bytes, %.1f s (oracle jobs: %s)" % (
            self.name, len(self.files), total, time.monotonic() - t0,
            ", ".join("%s %.1f s" % kv for kv in self.times.items())))


def tree_hashes(root):
    return {str(p.relative_to(root)): sha256(p) for p in sorted(root.rglob("*")) if p.is_file()}


def verify(names):
    ok = True
    for name in names:
        trees = []
        for n in (1, 2):
            root = TMP / "verify" / ("run%d" % n)
            shutil.rmtree(root, ignore_errors=True)
            Capture(name, root).run()
            trees.append(tree_hashes(root))
        same = trees[0] == trees[1]
        ok &= same
        digest = hashlib.sha256(json.dumps(trees[0], sort_keys=True).encode()).hexdigest()
        digest2 = hashlib.sha256(json.dumps(trees[1], sort_keys=True).encode()).hexdigest()
        print("verify %s: run1 %s run2 %s -> %s (%d files)" % (
            name, digest[:16], digest2[:16], "IDENTICAL" if same else "DIFFERENT", len(trees[0])))
        for path in sorted(set(trees[0]) | set(trees[1])):
            if trees[0].get(path) != trees[1].get(path):
                print("  differs: %s" % path)
        live = tree_hashes(FIX)
        stale = [p for p, h in trees[0].items() if p in live and live[p] != h]
        missing = [p for p in trees[0] if p not in live]
        print("verify %s: fixture tree %s" % (name, "matches" if not stale and not missing else
                                              "differs (%d changed, %d missing)" % (len(stale), len(missing))))
    shutil.rmtree(TMP / "verify", ignore_errors=True)
    return ok


def main(argv):
    if not argv or argv[0] in ("-h", "--help"):
        print(__doc__)
        return 2
    if argv[0] == "list":
        for name, cfg in SETS.items():
            print(name, cfg["map"], "sims:", ",".join(s["name"] for s in cfg["sims"]), "poses:", cfg["poses"])
        return 0
    if argv[0] == "verify":
        return 0 if verify(argv[1:] or list(SETS)) else 1
    names = list(SETS) if argv == ["all"] else argv
    for name in names:
        if name not in SETS:
            raise SystemExit("capture: unknown set %s (try `list`)" % name)
    for name in names:
        Capture(name, FIX).run()
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
