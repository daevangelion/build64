# SPDX-License-Identifier: MIT
"""Sound effect size table (docs/formats/sizing-tiles.md, "Sound"): cart
bytes of every referenced effect sample as 8-bit PCM and as VADPCM, per
rate class, against the cart budget row (docs/architecture.md 4.3).

    python3 -m tools.cook.sndsize [--root DIR]

Sizes are exact arithmetic on the sample counts: both encodings are
fixed-rate. VADPCM is the 4-bit ADPCM considered because the mixer of the
pinned SDK plays it from compressed frames (libdragon fork ef443550,
include/mixer.h WAVEFORM_FORMAT_VADPCM, src/audio/wav64_vadpcm_internal.h):
a frame is 16 samples in 1 + 2 * bits bytes for 4, 3 or 2 residual bits,
predicted from a per-sample codebook. IMA ADPCM (exactly 4 bits per sample)
would be 11 % smaller than 4-bit VADPCM and needs a decoder the SDK does
not have.
"""
import argparse
import sys

from . import DATA
from .blood import snd
from .blood.source import Extract
from .rdp import pad

DEFAULT_ROOT = str(DATA)
BUDGET = 12 * 2 ** 20
RECORD = 16            # per-sample header assumed: rate, length, loop start, flags
CODEBOOK = 128         # VADPCM: 4 predictors of order 2, 16 bytes each
FRAME = 16


def pcm8(samples):
    return pad(RECORD + samples)


def vadpcm(samples, bits):
    return pad(RECORD + CODEBOOK + -(-samples // FRAME) * (1 + 2 * bits))


def halve(samples):
    return (samples + 1) // 2


def classes(extract):
    """{rate: [sample count per RAW]}; a RAW played at two rates is stored
    once and counted at its lower rate (src-sound.md section 4)."""
    fx = extract.effects()
    lowest = {}
    for (name, rate) in fx.samples():
        lowest[name] = min(rate, lowest.get(name, rate))
    sizes = {e.name: e.size for e in extract.rff("SOUNDS.RFF").of_type("RAW")}
    out = {}
    for name, rate in lowest.items():
        out.setdefault(rate, []).append(sizes[name])
    return out, fx


def rows(extract):
    by_rate, fx = classes(extract)
    archive = extract.rff("SOUNDS.RFF")
    table = []
    for rate in sorted(by_rate):
        n = by_rate[rate]
        table.append((f"{rate} Hz", len(n), sum(n), sum(n) / rate, sum(map(pcm8, n)),
                      *(sum(vadpcm(s, b) for s in n) for b in (4, 3, 2))))
    high = by_rate.get(22050, [])
    table.append(("22050 Hz stored at 11025", len(high), sum(map(halve, high)), sum(high) / 22050,
                  sum(pcm8(halve(s)) for s in high), *(sum(vadpcm(halve(s), b) for s in high) for b in (4, 3, 2))))
    wavs = [snd.parse_wav(archive.body(e), e.name) for e in archive.of_type("WAV")]
    table.append(("WAV (LOGO, GT)", len(wavs), sum(len(w.samples) for w in wavs),
                  sum(len(w.samples) / w.rate for w in wavs), sum(pcm8(len(w.samples)) for w in wavs),
                  *(sum(vadpcm(len(w.samples), b) for w in wavs) for b in (4, 3, 2))))
    drop = [e.size for e in fx.unreferenced]
    table.append(("unreferenced RAW (dropped)", len(drop), sum(drop), sum(drop) / 11025, sum(map(pcm8, drop)),
                  *(sum(vadpcm(s, b) for s in drop) for b in (4, 3, 2))))
    return table


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--root", default=DEFAULT_ROOT)
    ns = ap.parse_args(argv)
    table = rows(Extract(ns.root))
    head = ("class", "samples", "sample count", "seconds", "PCM 8-bit", "VADPCM 4-bit", "VADPCM 3-bit", "VADPCM 2-bit")
    text = [[r[0], f"{r[1]:,}", f"{r[2]:,}", f"{r[3]:,.1f}"] + [f"{v:,}" for v in r[4:]] for r in table]
    width = [max(len(head[i]), *(len(t[i]) for t in text)) for i in range(len(head))]
    print("  ".join(h.rjust(w) for h, w in zip(head, width)))
    for t in text:
        print("  ".join(v.rjust(w) for v, w in zip(t, width)))
    low, high, down = table[0], table[1], table[2]
    print(f"\nbudget row 'effects': {BUDGET:,} bytes (12 MiB); MiB and share of the row:")
    plans = (("source rates", [low[i] + high[i] for i in range(4, 8)]),
             ("22,050 Hz class stored at 11,025 Hz", [low[i] + down[i] for i in range(4, 8)]))
    for name, sizes in plans:
        print(f"  {name}: " + "; ".join(
            f"{label} {size:,} = {size / 2 ** 20:.2f} MiB ({100.0 * size / BUDGET:.0f}%)"
            for label, size in zip(head[4:], sizes)))
    print(f"\nper sample: {RECORD} bytes of header, {CODEBOOK} bytes of VADPCM codebook, padded to 16; "
          f"a VADPCM frame is {FRAME} samples in 9 / 7 / 5 bytes")
    return 0


if __name__ == "__main__":
    sys.exit(main())
