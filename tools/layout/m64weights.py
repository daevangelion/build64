#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""The anneal's per-section miss weights from a console's PC samples
(tools/layout/README.md, "Weighting by the cart's samples").

  m64weights.py stall MAP LOG...          -> stdout: "ENTRY ms" per hot.ld entry
      the I-fetch stall a frame of each .text section in the draw, mean over
      the logs (tools/rcpprof/rcp.py parse: TAG-pcs-ROUTE.log of the build
      whose linker MAP is given): the samples on word 0 of a 32-byte line
      beyond the mean of words 1-7 (a fetch miss stalls the sample on the
      line's first word); not for sections of one line or the loops that
      wait for the RSP, RDP or VI (WAITS), whose samples pile up on a few
      words whatever the cache does
  m64weights.py weights STALL LAYDIR MISSES -> LAYDIR/weights.txt ("index weight")
      MISSES: place.c's PLACE_SECTIONS output for LAYDIR (modelled misses a
      frame per section); a section's weight is its stall per modelled miss
      over the mean of every section's, held within [LOW, HIGH]; sections
      with under MIN_STALL ms or MIN_MISSES misses a frame keep weight 1

The model counts every miss alike; the cart's samples say where its misses
cost the frame time (the traced frames are not the frames the console ran),
so the anneal is steered toward the sections whose stall the model
under-counts.
"""
import collections
import os
import pathlib
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import layout  # noqa: E402

LOW, HIGH = 0.25, 4.0
MIN_STALL, MIN_MISSES = 0.005, 2.0
WAITS = re.compile(r"\.text\.(rspq_syncpoint_\w+|__rsp_check_assert|__rspq_deferred_poll|rspq_next_buffer|rspq_wait|"
                   r"b64_gpu_rsp_\w+|display_\w+|kirq_wait|wait_ms|get_ticks|sys_profile_ticks)\)")


def weights(stall, misses, mean=None):
    """{section: weight} for sections in both maps with enough of each;
    mean: the cost of a modelled miss, ms (default: over those sections)."""
    both = [s for s in stall if s in misses and stall[s] >= MIN_STALL and misses[s] >= MIN_MISSES]
    if not both:
        return {}
    if mean is None:
        mean = sum(stall[s] for s in both) / sum(misses[s] for s in both)
    return {s: min(HIGH, max(LOW, stall[s] / misses[s] / mean)) for s in both}


def stall(mapf, logs):
    base, secs = layout.hc.text_sections(open(mapf).read())
    secs = sorted((s[1] & 0xffffffff, s[2], layout.entry_of(s[0], s[3])) for s in secs
                  if s[2] > 32 and not WAITS.search(layout.entry_of(s[0], s[3])))
    starts = [s[0] for s in secs]
    total = collections.Counter()
    for log in logs:
        text = pathlib.Path(log).read_text(errors="replace")
        h = dict(re.findall(r"(\w+)=(\S+)", re.search(r"^pc-profile: .*$", text, re.M)[0]))
        ms = int(h["period_us"]) / 1000 / int(h["last"])
        words = collections.defaultdict(lambda: [0] * 8)
        for line in re.findall(r"^pc-sample:((?: [0-9a-f]{8})+)$", text, re.M):
            for x in line.split():
                v = int(x, 16)
                if v & 1:
                    continue   # outside the draw
                pc = v & ~3
                j = layout.bisect.bisect_right(starts, pc) - 1
                if j >= 0 and pc < secs[j][0] + secs[j][1]:
                    words[secs[j][2]][(pc >> 2) & 7] += 1
        for e, w in words.items():
            total[e] += max(0.0, w[0] - sum(w[1:]) / 7) * ms / len(logs)
    return total


def main(argv):
    if len(argv) >= 4 and argv[1] == "stall":
        for e, ms in sorted(stall(argv[2], argv[3:]).items(), key=lambda kv: -kv[1]):
            if ms > 0:
                print("%s %.4f" % (e, ms))
    elif len(argv) == 5 and argv[1] == "weights":
        s = {}
        for line in open(argv[2]):
            e, ms = line.split()
            s[e] = float(ms)
        names = {}
        for line in open(os.path.join(argv[3], "entries.txt")):
            f = line.split()
            names[int(f[0])] = f[3]
        m = {}
        for line in open(argv[4]):
            u, n = line.split()
            m[names[int(u)]] = float(n)
        w = weights(s, m)
        index = {e: u for u, e in names.items()}
        with open(os.path.join(argv[3], "weights.txt"), "w") as f:
            for e, x in sorted(w.items(), key=lambda kv: index[kv[0]]):
                f.write("%d %.4f\n" % (index[e], x))
        print("m64weights: %d sections weighted, %d above 1, %d at %g, %d at %g" %
              (len(w), sum(1 for x in w.values() if x > 1), sum(1 for x in w.values() if x == HIGH), HIGH,
               sum(1 for x in w.values() if x == LOW), LOW))
    else:
        raise SystemExit(__doc__)


if __name__ == "__main__":
    main(sys.argv)
