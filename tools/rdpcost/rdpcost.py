#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""RDP time estimate of captured frames (captured by tools/rdpcost/capture.sh).

    rdpcost.py CAPTURE [--name NAME] [--log ENGINE-LOG] [--json OUT]

CAPTURE is the file the capture ares writes (B64_RDPCAP, capture.patch):
every RDP command byte of the chosen frames with the CPU COUNT (46.875 MHz)
at which each chunk reached the RDP. Per frame the commands are walked once:
triangles are rasterised from their edge coefficients (four sub-scanlines a
line, the scissor applied), rectangles counted, loads and syncs costed, and
the result priced under three models (LOW, MID, HIGH; constants below, each
with its source). The chunks are then replayed in arrival order on one RDP
(a chunk starts when it has arrived and the last one is done) to find when
the RDP would finish against the CPU's frame.
With --log, each frame is matched to the engine log's frame lines (play-over:
every cart frame over 50 ms, play-worst/-counts: the run's worst) by its texture
and palette uploads, which gives its tick and its emulated frame time.
"""
import argparse
import json
import math
import re
import struct
import sys

RCP_HZ = 62.5e6       # [doc n64brew RDP/Pipeline; Programming Manual NU6-06-0030-001G "RCP 62.5 MHz"]
COUNT_HZ = 46.875e6   # CPU COUNT register: half the 93.75 MHz VR4300 clock [n64]
SCREEN_PX = 320 * 240

# Cycles per pixel by cycle type: 1-cycle 1, 2-cycle 2, copy and fill 4 16-bit
# pixels a cycle [doc Programming Manual 12.1 Table 1, n64brew RDP/Pipeline].
CPP = {0: 1.0, 1: 2.0, 2: 0.25, 3: 0.25}
DEAD_PER_ROW = 1      # one dead pipeline cycle at the end of every line of a primitive [doc n64brew RDP/Pipeline]
ABOVE_SCISSOR_ROW = 1  # a line above the scissor costs one cycle; left, right, below are free [doc n64brew RDP/Commands, Set Scissor]
SYNC = {0x26: 25, 0x27: 50, 0x28: 33, 0x29: 50}  # load, pipe, tile exact [doc n64brew RDP/Commands]; full: [EST] as pipe
CMD_WORD = 1          # a command word costs one pipeline cycle (attribute setters, NOP) [doc n64brew RDP/Pipeline]

# Memory models. B_* bytes per RCP cycle; L cycles per access stream.
#   peak RDRAM 500 MB/s [doc Programming Manual 1.x "RDRAM 250 MHz (9-bit bytes at 500 M/sec)"] = 8 B a cycle.
#   MID: 3 B a cycle for read-modify-write spans [EST from Programming Manual 12.1: z-buffered 1-cycle pixels
#        stall at MI and are balanced at two cycles (6 B a pixel: Z read + Z write + colour write)].
#   HIGH: MID plus one RDRAM access latency per stream per span and per load line, 27 cycles
#        [EST: ares charges the CPU 40 VR4300 cycles (427 ns) per cache-line transfer; 427 ns = 27 RCP cycles]
#        and 5% of the bandwidth to the VI scanout, CPU misses and RSP DMA [EST: VI 320x240x2 B at 60 Hz =
#        9.2 MB/s, 1.8% of 500 MB/s; CPU ~18k 16 B transfers a ~40 ms frame = 7 MB/s; RSP command and vertex DMA].
MODELS = {
    "low":  dict(b_rmw=8.0, b_seq=8.0, lat=0, load_lat=0),
    "mid":  dict(b_rmw=3.0, b_seq=8.0, lat=0, load_lat=27),
    "high": dict(b_rmw=3.0 * 0.95, b_seq=8.0 * 0.95, lat=27, load_lat=27),
}
TEXEL_BYTES = {0: 0.5, 1: 1, 2: 2, 3: 4}


def s32(v):
    return v - (1 << 32) if v & 0x80000000 else v


def sx(v, bits):
    return v - (1 << bits) if v & (1 << (bits - 1)) else v


def read_capture(path):
    """[{frame, t0, t1, chunks: [(count, bytes)]}] from a capture file."""
    data = open(path, "rb").read()
    frames, cur, i = [], None, 0
    while i + 12 <= len(data):
        tag, a, b = struct.unpack_from("<III", data, i)
        i += 12
        if tag == 0xFFFFFFF0:
            cur = dict(frame=a, t0=b, t1=None, chunks=[])
            frames.append(cur)
        elif tag == 0xFFFFFFF1:
            cur["t1"] = b
        elif tag == 0xFFFFFFF2:
            n = (a + 7) // 8 * 8
            cur["chunks"].append((b, data[i:i + n]))
            i += n
        else:
            raise SystemExit(f"rdpcost: bad record {tag:#x} at {i - 12}")
    return frames


class Frame:
    """Walks one frame's commands and keeps the counts each model prices."""

    def __init__(self):
        self.mode = dict(cycle=0, zcmp=0, zupd=0, read=0, atomic=0)
        self.sc = (0, 0, 320, 240)
        self.tex_size = 2
        self.c = dict(tris=0, rects=0, fills=0, rows=0, rows_above=0, px=0, words=0, cmd_bytes=0,
                      load_block=0, load_tile=0, load_tlut=0, load_bytes=0, load_lines=0, tlut_entries=0,
                      syncs={k: 0 for k in SYNC}, atomic_prims=0)
        self.passes = {}   # (cycle, zcmp, zupd, read, kind) -> pixels
        self.prims = []    # per primitive: (cycle, zcmp, zupd, read, [row pixels], above rows) -- priced per model
        self.loads = []    # (kind, bytes, lines, entries)
        self.events = []   # per chunk: index range of prims and loads, sync cycles, words

    def mode_key(self, kind):
        m = self.mode
        return (m["cycle"], m["zcmp"], m["zupd"], m["read"], kind)

    def add_rows(self, rows, above, kind):
        m = self.mode
        px = sum(rows)
        self.c["px"] += px
        self.c["rows"] += len(rows)
        self.c["rows_above"] += above
        k = self.mode_key(kind)
        self.passes[k] = self.passes.get(k, 0) + px
        self.prims.append((m["cycle"], m["zcmp"], m["zupd"], m["read"], rows, above, m["atomic"]))
        if m["atomic"]:
            self.c["atomic_prims"] += 1

    def triangle(self, w, shade, tex, z):
        w0, w1, w2, w3 = w[0], w[1], w[2], w[3]
        yl = sx((w0 >> 32) & 0x3FFF, 14) / 4.0
        ym = sx((w0 >> 16) & 0x3FFF, 14) / 4.0
        yh = sx(w0 & 0x3FFF, 14) / 4.0
        xl, dxl = s32((w1 >> 32) & 0xFFFFFFFF) / 65536.0, s32(w1 & 0xFFFFFFFF) / 65536.0
        xh, dxh = s32((w2 >> 32) & 0xFFFFFFFF) / 65536.0, s32(w2 & 0xFFFFFFFF) / 65536.0
        xm, dxm = s32((w3 >> 32) & 0xFFFFFFFF) / 65536.0, s32(w3 & 0xFFFFFFFF) / 65536.0
        x0, y0, x1, y1 = self.sc
        base = math.floor(yh)
        rows, above = [], 0
        ystart = int(math.floor(yh))
        yend = int(math.ceil(yl))
        for y in range(ystart, yend):
            if y < y0:
                above += 1
                continue
            if y >= y1:
                break
            lo, hi = None, None
            for k in range(4):
                ys = y + k * 0.25
                if ys < yh or ys >= yl:
                    continue
                a = xh + dxh * (ys - base)
                b = (xm + dxm * (ys - base)) if ys < ym else (xl + dxl * (ys - ym))
                l, r = (a, b) if a < b else (b, a)
                if r - l <= 0:
                    continue
                lo = l if lo is None or l < lo else lo
                hi = r if hi is None or r > hi else hi
            if lo is None:
                continue
            n = min(math.ceil(hi), x1) - max(math.floor(lo), x0)
            if n > 0:
                rows.append(n)
        self.c["tris"] += 1
        self.add_rows(rows, above, "tri")

    def rect(self, w0, kind):
        xr = ((w0 >> 44) & 0xFFF) / 4.0
        yb = ((w0 >> 32) & 0xFFF) / 4.0
        xlft = ((w0 >> 12) & 0xFFF) / 4.0
        ytop = (w0 & 0xFFF) / 4.0
        x0, y0, x1, y1 = self.sc
        if self.mode["cycle"] >= 2:   # copy and fill: inclusive lower-right [doc n64brew RDP/Commands]
            xa, xb, ya, yb2 = math.floor(xlft), math.floor(xr) + 1, math.floor(ytop), math.floor(yb) + 1
        else:
            xa, xb, ya, yb2 = math.floor(xlft), math.ceil(xr), math.floor(ytop), math.ceil(yb)
        above = max(0, min(yb2, y0) - ya)
        ya, yb2 = max(ya, y0), min(yb2, y1)
        n = min(xb, x1) - max(xa, x0)
        rows = [n] * max(0, yb2 - ya) if n > 0 else []
        self.c["rects" if kind == "rect" else "fills"] += 1
        self.add_rows(rows, above, kind)

    def walk(self, buf):
        """One chunk: returns its event record."""
        ev = dict(p0=len(self.prims), l0=len(self.loads), sync=0, words=0, bytes=len(buf))
        words = struct.unpack(f">{len(buf) // 8}Q", buf[:len(buf) // 8 * 8])
        i, n = 0, len(words)
        self.c["cmd_bytes"] += len(buf)
        while i < n:
            w0 = words[i]
            op = (w0 >> 56) & 0x3F
            if 0x08 <= op <= 0x0F:
                shade, tex, z = op & 4, op & 2, op & 1
                size = 4 + (8 if shade else 0) + (8 if tex else 0) + (2 if z else 0)
                if i + size > n:
                    break
                self.triangle(words[i:i + 4], shade, tex, z)
            elif op in (0x24, 0x25):
                size = 2
                self.rect(w0, "rect")
            elif op == 0x36:
                size = 1
                self.rect(w0, "fill")
            else:
                size = 1
                if op in SYNC:
                    self.c["syncs"][op] += 1
                    ev["sync"] += SYNC[op]
                elif op == 0x2F:
                    self.mode = dict(cycle=(w0 >> 52) & 3, zcmp=(w0 >> 4) & 1, zupd=(w0 >> 5) & 1,
                                     read=(w0 >> 6) & 1, atomic=(w0 >> 55) & 1)
                elif op == 0x2D:
                    self.sc = (((w0 >> 44) & 0xFFF) // 4, ((w0 >> 32) & 0xFFF) // 4,
                               (((w0 >> 12) & 0xFFF) + 3) // 4, ((w0 & 0xFFF) + 3) // 4)
                elif op == 0x3D:
                    self.tex_size = (w0 >> 51) & 3
                elif op == 0x33:   # load block: sh - sl + 1 texels
                    sl, shi = (w0 >> 44) & 0xFFF, (w0 >> 12) & 0xFFF
                    b = (shi - sl + 1) * TEXEL_BYTES[self.tex_size]
                    self.loads.append(("block", b, 1, 0))
                    self.c["load_block"] += 1
                    self.c["load_bytes"] += b
                    self.c["load_lines"] += 1
                elif op == 0x34:   # load tile: 10.2 rectangle
                    sl, tl = (w0 >> 44) & 0xFFF, (w0 >> 32) & 0xFFF
                    shi, th = (w0 >> 12) & 0xFFF, w0 & 0xFFF
                    wdt, hgt = (shi - sl) // 4 + 1, (th - tl) // 4 + 1
                    b = wdt * hgt * TEXEL_BYTES[self.tex_size]
                    self.loads.append(("tile", b, hgt, 0))
                    self.c["load_tile"] += 1
                    self.c["load_bytes"] += b
                    self.c["load_lines"] += hgt
                elif op == 0x30:   # load TLUT: 16-bit entries, each written four times
                    sl, shi = (w0 >> 44) & 0xFFF, (w0 >> 12) & 0xFFF
                    e = (shi - sl) // 4 + 1
                    self.loads.append(("tlut", e * 2, 1, e))
                    self.c["load_tlut"] += 1
                    self.c["tlut_entries"] += e
                    self.c["load_bytes"] += e * 2
            ev["words"] += size
            self.c["words"] += size
            i += size
        ev["p1"], ev["l1"] = len(self.prims), len(self.loads)
        self.events.append(ev)
        return ev


def prim_cost(p, m):
    """Cycles of one primitive under model m, split into parts."""
    cycle, zcmp, zupd, read, rows, above, atomic = p
    cpp = CPP[cycle]
    if cycle >= 2:   # fill / copy: 64-bit writes straight to RDRAM, sequential
        bpp_w, streams, b = 2, 1, m["b_seq"]
        bz = br = 0
    else:
        bz = 2 * zcmp + 2 * zupd
        br = 2 * read
        bpp_w = 2 + bz + br
        streams = 1 + zcmp + zupd + read
        b = m["b_rmw"] if (zcmp or read) else m["b_seq"]
    out = dict(pipe=0.0, mem_z=0.0, mem_read=0.0, mem_other=0.0, rows=0.0)
    for n in rows:
        pipe = n * cpp
        mem = n * bpp_w / b + streams * m["lat"]
        out["pipe"] += pipe
        out["rows"] += DEAD_PER_ROW if cycle < 2 else 0
        extra = mem - pipe
        if extra > 0:
            lat = min(extra, streams * m["lat"])
            out["rows"] += lat
            rest = extra - lat
            tot = bz + br + 2
            out["mem_z"] += rest * bz / tot
            out["mem_read"] += rest * br / tot
            out["mem_other"] += rest * 2 / tot
    out["rows"] += above * ABOVE_SCISSOR_ROW + (35 if atomic else 0)   # atomic: 30-40 null cycles [doc Programming Manual 13]
    return out


def load_cost(ld, m):
    kind, b, lines, entries = ld
    if kind == "tlut":   # one TMEM word (the entry four times) a cycle [EST]
        return max(entries, b / m["b_seq"]) + m["load_lat"]
    if kind == "tile":   # one RDRAM access per line [EST]
        return b / m["b_seq"] + m["load_lat"] * (lines if m["lat"] else 1)
    return b / m["b_seq"] + m["load_lat"]   # block: one long line, largest transfers [doc Programming Manual 14 Load Block]


def price(fr, m):
    parts = dict(pipe=0.0, mem_z=0.0, mem_read=0.0, mem_other=0.0, rows=0.0, loads=0.0, syncs=0.0, words=0.0)
    chunk = []
    for ev in fr.events:
        cyc = 0.0
        for p in fr.prims[ev["p0"]:ev["p1"]]:
            for k, v in prim_cost(p, m).items():
                parts[k] += v
                cyc += v
        for ld in fr.loads[ev["l0"]:ev["l1"]]:
            v = load_cost(ld, m)
            parts["loads"] += v
            cyc += v
        parts["syncs"] += ev["sync"]
        # Command fetch: every word is a pipeline cycle; the RDP's DMA of the bytes overlaps it.
        w = max(ev["words"] * CMD_WORD, ev["bytes"] / m["b_seq"])
        parts["words"] += w
        cyc += ev["sync"] + w
        chunk.append(cyc)
    return parts, chunk


def replay(frame, chunk):
    """Finish time (us from frame start) of one RDP that runs chunks in arrival order, its busy time, the
    last arrival and the most RDP work queued when a chunk arrives (the RSP and then the CPU block once
    that exceeds rdpq's buffers; not modelled)."""
    t0 = frame["t0"]
    done, busy, last, backlog = 0.0, 0.0, 0.0, 0.0
    for (cnt, _), cyc in zip(frame["chunks"], chunk):
        at = ((cnt - t0) & 0xFFFFFFFF) / COUNT_HZ * 1e6
        dur = cyc / RCP_HZ * 1e6
        backlog = max(backlog, done - at)
        done = max(done, at) + dur
        busy += dur
        last = at
    return done, busy, last, backlog


def analyse(frame):
    fr = Frame()
    for _, buf in frame["chunks"]:
        fr.walk(buf)
    res = dict(frame=frame["frame"], counts=fr.c, models={})
    res["cpu_span_us"] = ((frame["t1"] - frame["t0"]) & 0xFFFFFFFF) / COUNT_HZ * 1e6 if frame["t1"] is not None else None
    # RDRAM bytes the RDP moves: span reads and writes, texture loads, command fetch (doubled: the RSP
    # writes the triangles it sets up to RDRAM before the RDP reads them).
    span = 0
    for cycle, zcmp, zupd, read, rows, _, _ in fr.prims:
        span += sum(rows) * (2 if cycle >= 2 else 2 + 2 * zcmp + 2 * zupd + 2 * read)
    res["rdram_bytes"] = dict(span=span, loads=fr.c["load_bytes"], commands=2 * fr.c["cmd_bytes"])
    passes = {}
    for (cyc, zc, zu, rd, kind), px in fr.passes.items():
        name = {3: "fill", 2: "copy"}.get(cyc) or (f"{kind} {'2cyc' if cyc else '1cyc'} " +
                                                    ("z" + ("rw" if zu else "r") if zc else ("zw" if zu else "noz")) +
                                                    (" blend" if rd else ""))
        passes[name] = passes.get(name, 0) + px
    res["passes"] = dict(sorted(passes.items(), key=lambda kv: -kv[1]))
    for name, m in MODELS.items():
        parts, chunk = price(fr, m)
        done, busy, last, backlog = replay(frame, chunk)
        res["models"][name] = dict(total_ms=sum(parts.values()) / RCP_HZ * 1e3,
                                   parts_ms={k: v / RCP_HZ * 1e3 for k, v in parts.items()},
                                   finish_ms=done / 1e3, busy_ms=busy / 1e3, last_arrival_ms=last / 1e3,
                                   backlog_ms=backlog / 1e3)
    return res


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("capture")
    ap.add_argument("--name", default="")
    ap.add_argument("--log", help="the run's engine log (frame lines to match)")
    ap.add_argument("--json")
    ns = ap.parse_args()
    frames = read_capture(ns.capture)
    if not frames:
        sys.exit("rdpcost: no frame in the capture")
    logged = log_frames(ns.log) if ns.log else []
    out = []
    for f in frames:
        r = analyse(f)
        c = r["counts"]
        r["name"] = ns.name
        r["log"] = [d for d in logged if d.get("uploads") == c["load_block"] + c["load_tile"]
                    and d.get("palettes") == c["load_tlut"] and abs(d["tick"] - r["frame"]) <= 3]
        out.append(r)
        print(f"{ns.name} frame {r['frame']}: cpu span {r['cpu_span_us'] or 0:.0f} us; chunks {len(f['chunks'])}, "
              f"cmd {c['cmd_bytes']} B; tris {c['tris']} rects {c['rects']} fills {c['fills']}; "
              f"px {c['px']} ({c['px'] / SCREEN_PX:.2f} screens) rows {c['rows']} (px/row {c['px'] / max(1, c['rows']):.1f}, "
              f"px/tri-ish {c['px'] / max(1, c['tris'] + c['rects'] + c['fills']):.0f}) above {c['rows_above']}; "
              f"loads block {c['load_block']} tile {c['load_tile']} tlut {c['load_tlut']} ({c['load_bytes']} B, "
              f"{c['tlut_entries']} entries); syncs " + " ".join(f"{k:#x}:{v}" for k, v in c["syncs"].items()) +
              f"; atomic prims {c['atomic_prims']}")
        if ns.log:
            print("  log: " + ("; ".join(f"tick {d['tick']} frame_us {d['frame_us']} ({d['tag']})" for d in r["log"])
                               or "no frame line with these uploads"))
        print("  passes: " + ", ".join(f"{k} {v}" for k, v in r["passes"].items()))
        rb = r["rdram_bytes"]
        last = r["models"]["mid"]["last_arrival_ms"]
        print(f"  RDRAM by the RDP: span {rb['span']} loads {rb['loads']} commands {rb['commands']} B = "
              f"{sum(rb.values()) / 1e6 / max(last, 1e-3) * 1e3:.0f} MB/s over the CPU frame ({last:.2f} ms), "
              f"{sum(rb.values()) / max(last, 1e-3) / 500e3 * 100:.0f}% of the 500 MB/s peak")
        for name, m in r["models"].items():
            parts = " ".join(f"{k} {v:.2f}" for k, v in m["parts_ms"].items())
            print(f"  {name:4s}: RDP {m['total_ms']:.2f} ms ({parts}); replay finish {m['finish_ms']:.2f} ms, "
                  f"last chunk arrives {m['last_arrival_ms']:.2f} ms, most queued {m['backlog_ms']:.2f} ms")
    if ns.json:
        with open(ns.json, "w") as fh:
            json.dump(out, fh, indent=1)


def log_frames(path):
    """Frame lines of an engine log: tick, frame_us, uploads, palettes."""
    out, worst = [], None
    for line in open(path, errors="replace"):
        tag = line.split(":", 1)[0]
        if tag not in ("play-over", "play-worst", "play-worst-counts"):
            continue
        d = {k: int(v) for k, v in re.findall(r"(\w+)=(\d+)", line)}
        if tag == "play-worst":
            worst = dict(d, tag=tag)
        elif tag == "play-worst-counts":
            if worst:
                out.append(dict(worst, **d))
        else:
            out.append(dict(d, tag=tag))
    return out


if __name__ == "__main__":
    main()
