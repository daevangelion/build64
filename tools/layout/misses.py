#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Where a traced frame's cache misses come from (tools/layout/README.md).

usage: misses.py MAP ELF XTRACE [--log ENGINE_LOG] [--top N] [--sets]

XTRACE is the cache-trace ares's B64_XTRACE stream of chosen frames: I-lines
entered (virtual, 32-byte) and cached data accesses (physical 16-byte line
| 2, | 1 for a write) in program order, 0xffffffff before each frame. Each
frame starts with cold caches (as the anneal models them). Three models of
each cache: the VR4300's (16 KiB I, 8 KiB D, direct mapped; the D-cache
write-back), a fully associative LRU cache of the same size (what no
placement can beat by much: its misses are compulsory plus capacity), and
first touches (compulsory). Conflict misses = direct-mapped minus LRU.

Phases are entered at the first line of their function (flood, collect,
sort, submit, through_openings, the 2D layer, frame end; the game tick when
the trace starts there) and last until the next; inside submit the item
kind is the surface function last entered. Misses on the lines of the audio
and I/O pumps (engine/snd, engine/io, plat/n64/snd) count as "pump"
whatever the phase. Each direct-mapped re-miss names the line that evicted
it: the pairs (victim function <- evicting function) are what a placement
must separate. --sets prints the I-cache misses by set (colour) and phase.
"""
import argparse
import bisect
import collections
import importlib.util
import os
import re
import struct
import subprocess

HERE = os.path.dirname(os.path.abspath(__file__))
_spec = importlib.util.spec_from_file_location("hotcheck", os.path.join(HERE, "../../test/run/hot-check.py"))
hc = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(hc)
GCCPREFIX = os.environ.get("N64_GCCPREFIX", os.path.join(os.path.expanduser("~"), "sdks/mips64-toolchain"))
NM = os.environ.get("NM", os.path.join(GCCPREFIX, "bin/mips64-elf-nm"))
PHASES = {"b64_play_tick": "tick", "b64_render_frame": "setup", "flood": "flood", "collect": "collect", "sort": "sort",
          "submit": "submit", "through_openings": "openings", "b64_draw2d_begin": "2d", "b64_gpu_frame_end": "end"}
KINDS = {"r_wall_surface": "wall", "r_flat_surface": "flat", "r_sprite_surface": "sprite", "r_sky_surface": "sky"}
PUMP = re.compile(r"/(engine/snd/|engine/io/|plat/n64/snd\.o)")


class Cache:
    """Direct-mapped and fully associative LRU models of one cache, per phase."""

    def __init__(self, shift, wb):
        self.shift, self.wb = shift, wb
        self.dm, self.dirty, self.lru = [None] * 512, [0] * 512, collections.OrderedDict()
        self.seen, self.evictor = set(), {}
        self.c = collections.Counter()      # (model, phase) -> misses
        self.pairs = collections.Counter()  # (victim, evictor) names -> re-misses
        self.sets = collections.Counter()   # (set, phase) -> misses
        self.lines = collections.defaultdict(set)  # phase -> distinct lines

    def access(self, a, write, phase, name):
        l = a >> self.shift
        s = l & 511
        self.lines[phase].add(l)
        if l not in self.seen:
            self.seen.add(l)
            self.c["first", phase] += 1
        if l in self.lru:
            self.lru.move_to_end(l)
        else:
            self.c["lru", phase] += 1
            self.lru[l] = 1
            if len(self.lru) > 512:
                self.lru.popitem(last=False)
        old = self.dm[s]
        if old != l:
            self.c["dm", phase] += 1
            self.sets[s, phase] += 1
            if old is not None:
                if self.wb and self.dirty[s]:
                    self.c["wb", phase] += 1
                self.evictor[old] = (name(l << self.shift), phase)
            if l in self.evictor:
                ev = self.evictor.pop(l)
                self.pairs[name(a), ev[0]] += 1
                self.c["conflict-remiss", phase] += 1
            self.dm[s] = l
            self.dirty[s] = 0
        if write:
            self.dirty[s] = 1


class Names:
    def __init__(self, entries):
        self.t = sorted(entries)
        self.k = [e[0] for e in self.t]

    def __call__(self, a):
        i = bisect.bisect_right(self.k, a) - 1
        best, j = None, i
        while j >= 0 and j > i - 64:
            e = self.t[j]
            if e[0] <= a < e[0] + max(e[1], 1) and (best is None or e[1] < best[1]):
                best = e
            j -= 1
        return best[2] if best else "?%05x" % ((a & 0x1fffffff) >> 10 << 10)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("map")
    ap.add_argument("elf")
    ap.add_argument("xtrace")
    ap.add_argument("--log")
    ap.add_argument("--top", type=int, default=25)
    ap.add_argument("--sets", action="store_true")
    ns = ap.parse_args()
    _, secs = hc.text_sections(open(ns.map).read())
    code = []
    first = {}
    pump = set()
    for name, addr, size, path in secs:
        a = addr & 0xffffffff
        fn = name.replace(".text.", "").replace("unlikely.", "u.")
        if name == ".text":
            fn = path.rsplit("/", 1)[-1]
        code.append((a, size, fn))
        base = fn.split(".")[0]
        if base in PHASES and (base.startswith("b64") or "/engine/render/" in path):
            first[a & ~31] = ("phase", PHASES[base])
        if base in KINDS:
            first[a & ~31] = ("kind", KINDS[base])
        if PUMP.search(path):
            for l in range(a >> 5, (a + size + 31) >> 5):
                pump.add(l)
    cname = Names(code)
    objs = []
    nm = subprocess.run([NM, "-S", ns.elf], capture_output=True, text=True, check=True).stdout
    for line in nm.splitlines():
        p = line.split()
        if len(p) >= 4 and p[2] in "bBdDrRgGsSvV":
            objs.append((int(p[0], 16) & 0x1fffffff, int(p[1], 16), p[3]))
    if ns.log:
        for line in open(ns.log, errors="replace"):
            m = re.match(r"pool: (\w+) base=([0-9a-f]+) size=(\d+)", line)
            if m and m[1] != "image":
                base, size = int(m[2], 16) & 0x1fffffff, int(m[3])
                if m[1] == "stack":
                    for k in range(0, size, 1024):
                        objs.append((base + k, 1024, "stack@%05x" % (base + k)))
                else:
                    objs.append((base, size, "pool:" + m[1]))
    dname = Names(sorted(set(objs)))
    data = open(ns.xtrace, "rb").read()
    frames = []
    for (r,) in struct.iter_unpack("<I", data[:len(data) // 4 * 4]):
        if r == 0xffffffff:
            frames.append(dict(I=Cache(5, False), D=Cache(4, True), phase="pre", kind="", n=collections.Counter()))
            continue
        f = frames[-1]
        if r & 2:
            ph = f["phase"] + ("/" + f["kind"] if f["phase"] == "submit" and f["kind"] else "")
            f["D"].access(r & 0x1ffffff0, r & 1, ph, lambda a: dname(a & 0x1fffffff))
            continue
        hit = first.get(r)
        if hit:
            if hit[0] == "phase":
                f["phase"] = hit[1]
                f["kind"] = ""
            else:
                f["kind"] = hit[1]
            f["n"][hit[1]] += 1
        ph = f["phase"] + ("/" + f["kind"] if f["phase"] == "submit" and f["kind"] else "")
        if (r >> 5) in pump:
            ph = "pump"
        f["I"].access(r, 0, ph, cname)
    tot = {"I": collections.Counter(), "D": collections.Counter()}
    for i, f in enumerate(frames):
        print("frame %d: entries %s" % (i, " ".join("%s %d" % kv for kv in sorted(f["n"].items()))))
        for c in ("I", "D"):
            k = f[c]
            tot[c].update(k.c)
            phases = sorted({p for _, p in k.c}, key=lambda p: -k.c["dm", p])
            dm, lru, fst = (sum(v for (m, _), v in k.c.items() if m == x) for x in ("dm", "lru", "first"))
            wb = sum(v for (m, _), v in k.c.items() if m == "wb")
            print(" %s: direct-mapped %d%s, LRU %d, first touches %d (lines %d = %d KB), conflict %d" % (
                c, dm, " (+%d write-backs)" % wb if c == "D" else "", lru, fst, len(k.seen),
                len(k.seen) << k.shift >> 10, dm - lru))
            print("   %-16s %7s %7s %7s %7s %6s" % ("phase", "dm", "lru", "first", "confl", "KB"))
            for p in phases:
                print("   %-16s %7d %7d %7d %7d %6d" % (p, k.c["dm", p], k.c["lru", p], k.c["first", p],
                                                       k.c["dm", p] - k.c["lru", p], len(k.lines[p]) << k.shift >> 10))
            print("   re-misses by (victim <- evictor):")
            for (v, e), n in k.pairs.most_common(ns.top):
                print("   %7d %-32s <- %s" % (n, v, e))
            if ns.sets and c == "I":
                row = collections.Counter()
                for (s, p), n in k.sets.items():
                    row[s >> 5] += n
                print("   misses per 1 KiB of I-cache colour: " + " ".join("%d" % row[b] for b in range(16)))


if __name__ == "__main__":
    main()
