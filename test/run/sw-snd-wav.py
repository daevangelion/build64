#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Rebuild a host scene's audio output from its voice log and compare it
with the WAV, frame for frame (test/run/sw-snd.sh).

    sw-snd-wav.py --pack PACK --log engine.log --wav out.wav

The host run sets B64_SND_VOICELOG: engine/snd/snd.c logs each SNDN voice's
first mixed frame with its gains and step (`snd-vstart`), each change of
levels or pitch (`snd-vset`), each stop or steal (`snd-vend`), and the
music's starts, stops, pauses and test seeks (`snd-mstart`, `snd-mstop`,
`snd-mpause`, `snd-mseek`: a seek made before the track's first mixed frame
starts it there, decoder history 0), with the output frame each takes
effect at. The model is the mixer's
arithmetic (docs/formats/n64-snd.md 6): a voice's source position advances
by its step (16.16) per output frame, from 0 at its first frame, and plays
sample position >> 16 (a loop repeats the whole sample); a frame is the sum
over voices of sample x gain, >> 13, clamped, per channel. Samples and
music tracks are decoded from the pack (tools/cook/n64_snd.py's decoder).

Prints the frames compared and fails on the first difference."""
import argparse
import re
import struct
import sys
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tools.cook import n64_snd  # noqa: E402

ID_SNDN, ID_SFXB, ID_MUSD, ID_MUSB = 5, 6, 7, 8


def sections(path):
    restab = n64_snd._restab()
    data = Path(path).read_bytes()
    size = struct.unpack_from(">I", data, 12)[0]
    end, rows = restab.parse(data[:size])
    return {row[0]: restab.section(data, row) for row in rows}


def decoded(blob, offset, samples, bits):
    fb = n64_snd.frame_bytes(bits)
    frames = blob[offset:offset + -(-samples // 16) * fb]
    return n64_snd.decode(n64_snd.Encoded(samples, frames), bits)[:samples].astype(np.int64)


def wav(path):
    data = Path(path).read_bytes()
    if data[:4] != b"RIFF" or data[8:16] != b"WAVEfmt ":
        raise SystemExit("sw-snd-wav: not a WAV")
    channels, rate = struct.unpack_from("<HI", data, 22)
    at = data.index(b"data", 36)
    n = struct.unpack_from("<I", data, at + 4)[0]
    if channels != 2 or rate != 11025:
        raise SystemExit("sw-snd-wav: not 11,025 Hz stereo")
    return np.frombuffer(data, "<i2", n // 2, at + 8).reshape(-1, 2).astype(np.int64)


def events(log, prefix):
    out = []
    for line in re.findall(rf"^{prefix}: (.*)$", log, re.M):
        out.append({k: int(v) for k, v in re.findall(r"(\w+)=(-?\d+)", line)})
    return out


def positions(segments, length):
    """Per output frame (from the voice's first) the source position >> 16:
    segments [(from frame, step)], each step from its frame on."""
    steps = np.zeros(length, np.int64)
    for i, (at, step) in enumerate(segments):
        stop = segments[i + 1][0] if i + 1 < len(segments) else length
        steps[at:stop] = step
    pos = np.concatenate(([0], np.cumsum(steps)[:-1]))
    return pos >> 16


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--pack", required=True)
    ap.add_argument("--log", required=True)
    ap.add_argument("--wav", required=True)
    ns = ap.parse_args()
    sec = sections(ns.pack)
    log = Path(ns.log).read_text(errors="replace")
    out = wav(ns.wav)
    total = len(out)
    left = np.zeros(total, np.int64)
    right = np.zeros(total, np.int64)
    head, names, samples = n64_snd.read_sndn(sec[ID_SNDN])
    bits, sfxb = head["bits"], sec[ID_SFXB]
    starts = events(log, "snd-vstart")
    sets = events(log, "snd-vset")
    ends = {e["handle"]: e["frame"] for e in events(log, "snd-vend")}
    voices = 0
    for v in starts:
        h, s, f0 = v["handle"], v["sample"], v["frame"]
        offset, stored, rate, shift, source = samples[s]
        x = decoded(sfxb, offset, stored, bits)
        stop = min(ends.get(h, total), total)
        if stop <= f0:
            continue
        length = stop - f0
        steps, gains = [(0, v["step"])], [(0, v["gl"], v["gr"])]
        for e in sets:
            if e["handle"] == h and f0 <= e["frame"] < stop:
                steps.append((e["frame"] - f0, e["step"]))
                gains.append((e["frame"] - f0, e["gl"], e["gr"]))
        idx = positions(steps, length)
        if v["loop"]:
            idx %= stored
        else:
            n = int(np.searchsorted(idx, stored))   # positions only grow: the first past the end
            idx = idx[:n]
            length = n
        y = x[idx]
        gl = np.zeros(length, np.int64)
        gr = np.zeros(length, np.int64)
        for i, (at, a, b) in enumerate(gains):
            until = gains[i + 1][0] if i + 1 < len(gains) else length
            gl[at:until] = a
            gr[at:until] = b
        left[f0:f0 + length] += y * gl
        right[f0:f0 + length] += y * gr
        voices += 1
    tracks = 0
    if ID_MUSD in sec:
        musd, musb = sec[ID_MUSD], sec[ID_MUSB]
        mbits, count = struct.unpack_from(">I", musd, 12)[0], struct.unpack_from(">I", musd, 20)[0]
        table = {t: (o, n) for t, o, n, _ in (struct.unpack_from(">4I", musd, 32 + 16 * i) for i in range(count))}
        timeline = sorted([(e["frame"], 0, "start", e) for e in events(log, "snd-mstart")] +
                          [(e["frame"], 1, "stop", e) for e in events(log, "snd-mstop")] +
                          [(e["frame"], 2, "pause", e) for e in events(log, "snd-mpause")], key=lambda r: (r[0], r[1]))
        seeks = events(log, "snd-mseek")
        fb = n64_snd.frame_bytes(mbits)
        playing, at_frame, pos, paused, x, gain, boundary = None, 0, 0, False, None, 0, 0

        def run(until):
            nonlocal pos
            if playing is None or paused or until <= at_frame:
                return
            n = min(until - at_frame, len(x) - pos)
            left[at_frame:at_frame + n] += x[pos:pos + n] * gain
            right[at_frame:at_frame + n] += x[pos:pos + n] * gain
            pos += n
        for frame, _, kind, e in timeline:
            frame = min(frame, total)
            run(frame)
            at_frame = frame
            if kind == "start":
                offset, n = table[e["track"]]
                # a seek between the request (after the last stop or start) and the first mixed frame
                first = [s["sample"] for s in seeks if boundary <= s["frame"] <= frame]
                skip = first[-1] if first else 0
                x = decoded(musb, offset + (skip // 16) * fb, n - skip, mbits)
                pos, playing, paused, gain = 0, e["track"], False, e["gain"]
                boundary = frame + 1
                tracks += 1
            elif kind == "stop":
                playing, boundary = None, frame
            else:
                paused = bool(e["paused"])
        run(total)
    model = np.stack([np.clip(left >> 13, -32768, 32767), np.clip(right >> 13, -32768, 32767)], axis=1)
    bad = np.flatnonzero((model != out).any(axis=1))
    if len(bad):
        f = int(bad[0])
        raise SystemExit(f"sw-snd-wav: FAIL at frame {f} of {total}: model {model[f].tolist()} wav {out[f].tolist()} "
                         f"({len(bad)} frames differ)")
    loud = int(np.count_nonzero(out.any(axis=1)))
    print(f"sw-snd-wav: PASS {total} frames equal to the model ({voices} voices, {tracks} music starts, "
          f"{loud} non-silent frames)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
