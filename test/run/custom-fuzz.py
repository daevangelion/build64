#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Fuzz tests of a custom map's readers (docs/specs/net-custommaps.md 5,
7 item 1): corrupt, truncated and oversized inputs; a refusal is the
normal outcome, any other exception is a crash and an input that runs
longer than --hang seconds a hang (both kept with their traceback).

    test/run/custom-fuzz.py seeds OUT --rom ROM [--fixture DIR]
    test/run/custom-fuzz.py run map|art|blob --rom ROM --dir DIR [--seconds S] [--seed N]
    test/run/custom-fuzz.py run cart --dir DIR --fuzzer BIN --limits "D M R T B" [--seconds S]

`seeds` writes DIR/map, DIR/art, DIR/blob and DIR/cart (the cooked
overlays, the cart check's corpus) from the player's data and the
fixture of test/run/net_custom_fixture.py: never committed (game data).

Targets:
  map   the map file through n64_custom.read_map and the whole cook
        against the cart's pack (n64_custom.cook: game rules, tile rules,
        triangulation, the map and record sections, the overlay);
  art   ART files through read_art_files, then cooked with the fixture
        map (their tiles through the cart's tile steps);
  blob  the art blob through blob_read and read_art_files;
  cart  the cart loader's check of a slot (engine/res/test/overlay-fuzz.c,
        libFuzzer; the harness fixes the hashes).
The Python targets mutate (bit flips, interesting values, truncation,
growth, splices, and for maps decoded fields re-encoded with the file's
check word fixed) and keep in DIR/<target>/corpus every input whose
outcome (the refusal's text without numbers) is new; DIR/<target>/crashes
holds the findings, DIR/<target>/stats.json the counts (cart: DIR/cart-run,
libFuzzer's own corpus and artifacts).
"""
import argparse
import json
import os
import pathlib
import random
import re
import signal
import subprocess
import sys
import time
import traceback
import zlib

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
sys.dont_write_bytecode = True
from tools.cook import DATA, blood_map, n64_custom as nc  # noqa: E402

INTERESTING16 = (0, 1, 2, 7, 8, 15, 16, 255, 256, 1023, 1024, 4095, 4096, 0x7fff, 0x8000, 0xffff)
INTERESTING32 = (0, 1, 0x7fffffff, 0x80000000, 0xffffffff, 0x10000, 0x400000, 0x1000000)
SEED_MAPS = ("bb1", "bb3", "dm1", "e1m1", "e1m2", "e2m8", "e3m5")


class Hang(Exception):
    pass


def _alarm(signum, frame):
    raise Hang()


# ---- seeds --------------------------------------------------------------------------------------------------------

def seeds(ns):
    from tools.cook.blood.source import Extract
    out = pathlib.Path(ns.out)
    for d in ("map", "art", "blob", "cart"):
        (out / d).mkdir(parents=True, exist_ok=True)
    ex = Extract(ns.data)
    fixture = pathlib.Path(ns.fixture)
    maps = {f"fz{name}": blood_map.encode(blood_map.load(ex, name)) for name in SEED_MAPS}
    maps["bbcustom"] = (fixture / "bbcustom.map").read_bytes()
    for name, data in maps.items():
        (out / "map" / f"{name}.map").write_bytes(data)
    arts = nc.art_dir_files(fixture / "art") + [("TILES021.ART", (fixture / "art" / "TILES020.ART").read_bytes())]
    for name, data in arts:
        (out / "art" / name).write_bytes(data)
    (out / "blob" / "fixture.blob").write_bytes(nc.blob_write(nc.art_dir_files(fixture / "art")))
    base = nc.base_of(ns.rom)
    colours = Extract(ns.data).colours()
    custom = nc.read_art_files(nc.art_dir_files(fixture / "art"))
    for name, data in maps.items():
        try:
            m = nc.read_map(data, name)
            image, _ = nc.cook(base, m, custom if name == "bbcustom" else {}, colours, name)
        except nc.Refused as error:
            print(f"custom-fuzz: seed {name} refused: {error}")
            continue
        (out / "cart" / f"{name}.ov").write_bytes(image[nc.SLOT_HEADER:])
    print(f"custom-fuzz: seeds in {out}")


# ---- mutation -----------------------------------------------------------------------------------------------------

def mutate_bytes(rng, data, others, limit):
    b = bytearray(data)
    for _ in range(rng.choice((1, 1, 2, 4, 8))):
        op = rng.randrange(9)
        if not b:
            b = bytearray(rng.randbytes(rng.randrange(1, 64)))
        at = rng.randrange(len(b))
        if op == 0:
            b[at] ^= 1 << rng.randrange(8)
        elif op == 1:
            b[at] = rng.choice((0, 1, 0x7f, 0x80, 0xff))
        elif op == 2 and at + 2 <= len(b):
            b[at:at + 2] = rng.choice(INTERESTING16).to_bytes(2, rng.choice(("little", "big")))
        elif op == 3 and at + 4 <= len(b):
            b[at:at + 4] = rng.choice(INTERESTING32).to_bytes(4, rng.choice(("little", "big")))
        elif op == 4:
            del b[rng.randrange(len(b)):]
        elif op == 5 and len(b) < limit:
            b += rng.randbytes(rng.randrange(1, 4096)) if rng.random() < 0.5 else b[at:at + rng.randrange(1, 4096)]
        elif op == 6:
            n = rng.randrange(1, 64)
            b[at:at + n] = bytes(n)
        elif op == 7 and others:
            o = rng.choice(others)
            if o:
                k = rng.randrange(len(o))
                b[at:at + 256] = o[k:k + 256]
        elif op == 8:
            n = rng.randrange(1, 32)
            b[at:at] = b[at:at + n]
    if rng.random() < 0.02 and len(b) < limit:
        b += bytes(limit + rng.randrange(-4, 64) - len(b))     # around the size limit
    return bytes(b[:limit + 64])


def fix_crc(data):
    return data[:-4] + zlib.crc32(data[:-4]).to_bytes(4, "little") if len(data) > 4 else data


def mutate_map_fields(rng, data):
    """A decoded field set to an interesting value, the map encoded again."""
    try:
        m = blood_map.read(data)
    except Exception:
        return None
    tables = [("sectors", m.map.sectors), ("walls", m.map.walls), ("sprites", m.map.sprites),
              ("xsectors", m.xsectors), ("xwalls", m.xwalls), ("xsprites", m.xsprites)]
    for _ in range(rng.choice((1, 1, 2, 3))):
        name, table = rng.choice(tables)
        index = [k for k, x in enumerate(table) if x is not None]
        if not index:
            continue
        k = rng.choice(index)
        rec = table[k]
        field = rng.choice(rec._fields)
        value = rng.choice((0, 1, -1, 2, 3, 4, 5, 8, 15, 18, 231, 604, 612, 614, 617, 710, 4096, 32767, -32768,
                            getattr(rec, field) + rng.choice((-1, 1)), rng.randrange(-40000, 70000)))
        try:
            table[k] = rec._replace(**{field: value})
        except Exception:
            continue
    if rng.random() < 0.1:
        m.header = m.header._replace(**{rng.choice(m.header._fields): rng.choice((0, 1, -1, 5, 8, 9, 4096, 0x7474614D))})
    try:
        return blood_map.encode(m)
    except Exception:
        return None


# ---- targets ------------------------------------------------------------------------------------------------------

class Target:
    def __init__(self, ns, kind):
        from tools.cook.blood.source import Extract
        self.kind = kind
        d = pathlib.Path(ns.dir)
        self.base = nc.base_of(ns.rom)
        self.colours = Extract(ns.data).colours()
        self.fixture_map = nc.read_map((d / "map" / "bbcustom.map").read_bytes(), "bbcustom")
        if kind == "map":
            self.seeds = [p.read_bytes() for p in sorted((d / "map").glob("*.map"))]
            self.limit = nc.MAP_MAX
        elif kind == "art":
            self.seeds = [p.read_bytes() for p in sorted((d / "art").glob("*.ART"))]
            self.limit = 1 << 20
        else:
            self.seeds = [p.read_bytes() for p in sorted((d / "blob").glob("*.blob"))]
            self.limit = 1 << 20

    def run(self, data):
        if self.kind == "map":
            m = nc.read_map(data, "fuzz")
            nc.cook(self.base, m, {}, self.colours, "fuzz")
        elif self.kind == "art":
            files = [("TILES020.ART", data)]
            custom = nc.read_art_files(files)
            nc.cook(self.base, self.fixture_map, custom, self.colours, "fuzz")
        else:
            nc.read_art_files(nc.blob_read(data))

    def mutate(self, rng, corpus):
        data = rng.choice(corpus)
        if self.kind == "map":
            if rng.random() < 0.3:
                out = mutate_map_fields(rng, data)
                if out is not None:
                    return out
            out = mutate_bytes(rng, data, corpus, self.limit)
            return fix_crc(out) if rng.random() < 0.9 else out
        return mutate_bytes(rng, data, corpus, self.limit)


def outcome(error):
    """The refusal's kind: its text without numbers, hex words and quoted names."""
    text = re.sub(r"'[^']*'|\[[^]]*\]", "#", str(error).replace("fuzz: ", ""))
    return re.sub(r"\b[0-9a-fA-Fx]*\d[0-9a-fA-Fx]*\b|\b[0-9a-f]{6,8}\b", "#", text)[:120]


def run_python(ns):
    d = pathlib.Path(ns.dir) / ns.target
    (d / "corpus").mkdir(parents=True, exist_ok=True)
    (d / "crashes").mkdir(exist_ok=True)
    t = Target(ns, ns.target)
    corpus = t.seeds + [p.read_bytes() for p in sorted((d / "corpus").iterdir())]
    seen = set()
    kept = 0
    rng = random.Random(ns.seed)
    stats = {"target": ns.target, "runs": 0, "refused": 0, "accepted": 0, "crashes": 0, "hangs": 0,
             "slowest_s": 0.0, "outcomes": 0}
    signal.signal(signal.SIGALRM, _alarm)
    end = time.monotonic() + ns.seconds
    last = 0.0
    while time.monotonic() < end:
        data = t.mutate(rng, corpus) if stats["runs"] >= len(t.seeds) else t.seeds[stats["runs"]]
        t0 = time.monotonic()
        signal.alarm(ns.hang)
        kind = None
        try:
            t.run(data)
            key = "accepted"
            stats["accepted"] += 1
        except nc.Refused as error:
            key = outcome(error)
            stats["refused"] += 1
        except Hang:
            kind, key = "hang", "hang"
            stats["hangs"] += 1
        except Exception:
            tb = traceback.format_exc()
            kind, key = "crash", "crash " + tb.strip().splitlines()[-1][:100]
            stats["crashes"] += 1
        finally:
            signal.alarm(0)
        took = time.monotonic() - t0
        stats["slowest_s"] = max(stats["slowest_s"], took)
        stats["runs"] += 1
        if kind:
            h = zlib.crc32(data)
            (d / "crashes" / f"{kind}-{h:08x}.bin").write_bytes(data)
            (d / "crashes" / f"{kind}-{h:08x}.txt").write_text(
                f"{key}\n{took:.1f} s\n" + (tb if kind == "crash" else ""))
        elif key not in seen and kept + len(data) <= ns.corpus_mb << 20:
            seen.add(key)
            kept += len(data)
            corpus.append(data)
            (d / "corpus" / f"{len(seen):05d}-{zlib.crc32(data):08x}").write_bytes(data)
        if time.monotonic() - last > 60:
            last = time.monotonic()
            stats["outcomes"] = len(seen)
            (d / "stats.json").write_text(json.dumps(stats, indent=1))
            print(f"custom-fuzz: {ns.target} {json.dumps(stats)}", flush=True)
    stats["outcomes"] = len(seen)
    stats["seconds"] = ns.seconds
    (d / "stats.json").write_text(json.dumps(stats, indent=1))
    print(f"custom-fuzz: {ns.target} done {json.dumps(stats)}", flush=True)
    return 1 if stats["crashes"] or stats["hangs"] else 0


def run_cart(ns):
    d = pathlib.Path(ns.dir) / "cart-run"
    corpus, crashes = d / "corpus", d / "crashes"
    corpus.mkdir(parents=True, exist_ok=True)
    crashes.mkdir(exist_ok=True)
    env = dict(os.environ, B64_FUZZ_LIMITS=ns.limits)
    cmd = [ns.fuzzer, f"-max_total_time={ns.seconds}", f"-timeout={ns.hang}", "-rss_limit_mb=2048",
           f"-artifact_prefix={crashes}/", "-print_final_stats=1", f"-seed={ns.seed}", str(corpus), str(pathlib.Path(ns.dir) / "cart")]
    print("custom-fuzz: " + " ".join(cmd), flush=True)
    return subprocess.run(cmd, env=env).returncode


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="command", required=True)
    s = sub.add_parser("seeds")
    s.add_argument("out")
    s.add_argument("--rom", required=True)
    s.add_argument("--fixture", required=True)
    s.add_argument("--data", type=pathlib.Path, default=DATA)
    r = sub.add_parser("run")
    r.add_argument("target", choices=("map", "art", "blob", "cart"))
    r.add_argument("--dir", required=True)
    r.add_argument("--rom")
    r.add_argument("--data", type=pathlib.Path, default=DATA)
    r.add_argument("--seconds", type=int, default=3600)
    r.add_argument("--hang", type=int, default=60, help="seconds an input may run")
    r.add_argument("--seed", type=int, default=1)
    r.add_argument("--corpus-mb", type=int, default=48, help="the kept corpus's size limit")
    r.add_argument("--fuzzer")
    r.add_argument("--limits", default="")
    ns = ap.parse_args()
    if ns.command == "seeds":
        return seeds(ns)
    if ns.target == "cart":
        return run_cart(ns)
    return run_python(ns)


if __name__ == "__main__":
    sys.exit(main())
