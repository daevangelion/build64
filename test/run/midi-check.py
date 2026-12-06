#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""D31 proof: a song rendered by the engine's host build against its
Standard MIDI File, by numbers (no listening).

    midi-check.py --make-tempo OUT.mid
        write the synthetic test song TEMPO (format 1, division 96, three
        tracks, tempo 120 -> 150 -> 80 beats per minute, running status,
        note-offs both as 0x80 and as velocity 0; 13.2 s)
    midi-check.py --notes NOTES --wav WAV --smf FILE [--name NAME] [--rate HZ]
        check a host run made with B64_SND_NOTES=NOTES and B64_SND_WAV=WAV

Checks (each a PASS or FAIL line; exit 1 on any FAIL):
  notes   every note-on of the file whose time falls inside the WAV is
          logged by the engine at frame song_start + round(seconds x rate)
          (+ the loop's frame for later passes), within 1 frame, with its
          channel, key and velocity, and no other note-on is logged
  tempo   (last - first logged note) / (last - first reference note) is
          within 1 % of 1
  length  a loop (when the run reaches the song's end): the loop's frame
          minus the song's start, against the file's length, within 1 %
  onsets  the WAV's onset strength (positive spectral flux of log
          magnitudes, 512-sample Hann windows every 5 ms) taken at the
          reference note times shifted by -100..+100 ms is largest within
          +-15 ms, and there at least 1.15 times its mean 40 ms either side
          (the notes are heard where the file puts them)
The tool's own falsification: the same run checked against another song's
file must FAIL (test/run/midi.sh does it).
"""
import argparse
import pathlib
import re
import struct
import sys
import wave

import numpy as np

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tools.cook import smf  # noqa: E402


def vlq(n):
    out = [n & 0x7F]
    n >>= 7
    while n:
        out.append(0x80 | (n & 0x7F))
        n >>= 7
    return bytes(reversed(out))


def make_tempo():
    """The synthetic song (module docstring)."""
    def track(events):
        body, last = bytearray(), 0
        for tick, data in events:
            body += vlq(tick - last) + data
            last = tick
        body += vlq(0) + b"\xff\x2f\x00"
        return b"MTrk" + struct.pack(">I", len(body)) + body
    t0 = [(0, b"\xff\x51\x03" + (500000).to_bytes(3, "big")), (0, b"\xff\x58\x04\x04\x02\x18\x08"),
          (768, b"\xff\x51\x03" + (400000).to_bytes(3, "big")), (1536, b"\xff\x51\x03" + (750000).to_bytes(3, "big")),
          (2304, b"\xff\x01\x03end")]
    t1, t2 = [(0, b"\xc0\x00"), (0, b"\xb0\x07\x64")], [(0, b"\xb9\x07\x7f")]
    keys = [60, 64, 67, 72, 67, 64]
    first = True
    for i, tick in enumerate(range(0, 2304, 48)):
        k = keys[i % len(keys)]
        on = bytes([0x90, k, 80 + i % 40]) if first else bytes([k, 80 + i % 40])
        first = False
        t1.append((tick, on))
        t1.append((tick + 40, bytes([k, 0])))          # running status, velocity 0
    for tick in range(0, 2304, 96):
        t2.append((tick, bytes([0x99, 36 if tick % 192 == 0 else 38, 110])))
        t2.append((tick + 24, bytes([0x89, 36 if tick % 192 == 0 else 38, 64])))
    t1.sort(key=lambda e: e[0])
    t2.sort(key=lambda e: e[0])
    return b"MThd" + struct.pack(">IHHH", 6, 1, 3, 96) + track(t0) + track(t1) + track(t2)


def read_notes(path):
    text = pathlib.Path(path).read_text()
    start = [int(m[2]) for m in re.finditer(r"^snd-song: name=(\S+) frame=(\d+)", text, re.M)]
    loops = [int(m[1]) for m in re.finditer(r"^snd-song-loop: frame=(\d+)", text, re.M)]
    notes = [tuple(int(m[i]) for i in (4, 1, 2, 3)) for m in
             re.finditer(r"^snd-note: ch=(\d+) key=(\d+) vel=(\d+) frame=(\d+)", text, re.M)]
    if len(start) != 1:
        raise SystemExit(f"midi-check: {len(start)} song starts in {path} (one expected)")
    return start[0], loops, sorted(notes)


def read_wav(path):
    with wave.open(str(path)) as w:
        rate, n, ch = w.getframerate(), w.getnframes(), w.getnchannels()
        x = np.frombuffer(w.readframes(n), "<i2").reshape(-1, ch).astype(np.float64).mean(axis=1)
    return rate, x


def onset_lag(x, rate, frames, hop_s=0.005, win=512, span_s=0.1, side_s=0.04):
    """(best lag s, contrast): module docstring."""
    hop = max(1, int(round(hop_s * rate)))
    n = (len(x) - win) // hop
    idx = np.arange(win)[None, :] + hop * np.arange(n)[:, None]
    mag = np.log1p(np.abs(np.fft.rfft(x[idx] * np.hanning(win), axis=1)) / 64)
    flux = np.maximum(np.diff(mag, axis=0, prepend=mag[:1]), 0).sum(axis=1)

    def score(shift):
        v = [flux[i - 1:i + 3].max() for i in (int(round((f + shift - win // 2) / hop)) for f in frames)
             if 2 <= i < n - 2]
        return float(np.mean(v)) if v else 0.0
    lags = list(range(-int(span_s / hop_s), int(span_s / hop_s) + 1))
    scores = [score(l * hop) for l in lags]
    best = int(np.argmax(scores))
    side = int(round(side_s * rate))
    base = (score(lags[best] * hop + side) + score(lags[best] * hop - side)) / 2
    return lags[best] * hop / rate, scores[best] / (base + 1e-9)


def check(ns):
    ok = True

    def verdict(name, good, text):
        nonlocal ok
        ok &= good
        print(f"midi-check {name} {'PASS' if good else 'FAIL'}: {text}")
    rate = ns.rate
    start, loops, logged = read_notes(ns.notes)
    wav_rate, x = read_wav(ns.wav)
    if wav_rate != rate:
        raise SystemExit(f"midi-check: WAV at {wav_rate} Hz, expected {rate}")
    song = smf.Song(pathlib.Path(ns.smf).read_bytes(), ns.smf)
    seconds = song.seconds()(song.end_tick())
    ref_notes = song.notes()
    # Notes within 2 frames of the WAV's end are left out on both sides (the
    # engine floors its 16.16 frame times, the reference rounds).
    end_frame = len(x) - 2
    passes = [start] + loops
    ref = []
    for k, base in enumerate(passes):
        limit = passes[k + 1] if k + 1 < len(passes) else end_frame
        for sec, ch, key, vel, _, _ in ref_notes:
            f = base + int(round(sec * rate))
            if f < limit and f < end_frame:
                ref.append((f, ch, key, vel))
    ref.sort()
    eng = [n for n in logged if n[0] < end_frame]
    # Pair by order of (frame, channel, key): equal-frame notes sort alike.
    same = len(ref) == len(eng)
    worst, wrong = 0, 0
    for a, b in zip(ref, eng):
        worst = max(worst, abs(a[0] - b[0]))
        wrong += a[1:] != b[1:]
    verdict("notes", same and worst <= 1 and not wrong,
            f"{len(eng)} logged, {len(ref)} in the file over {end_frame} frames; worst {worst} frames, "
            f"{wrong} with another channel, key or velocity")
    if len(ref) >= 2 and len(eng) >= 2:
        r = (eng[-1][0] - eng[0][0]) / max(1, ref[-1][0] - ref[0][0])
        verdict("tempo", abs(r - 1) <= 0.01, f"span ratio {r:.6f}")
    else:
        verdict("tempo", False, "fewer than two notes")
    if loops:
        got = (loops[0] - start) / rate
        verdict("length", abs(got / seconds - 1) <= 0.01,
                f"loop after {got:.4f} s, file {seconds:.4f} s ({100 * (got / seconds - 1):+.4f} %)")
    else:
        print(f"midi-check length n/a: the run ({end_frame / rate:.1f} s) ends before the song ({seconds:.1f} s)")
    lag, contrast = onset_lag(x, rate, [f for f, *_ in ref])
    verdict("onsets", abs(lag) <= 0.015 and contrast >= 1.15,
            f"best lag {1000 * lag:+.1f} ms, strength {contrast:.2f} x 40 ms either side")
    return 0 if ok else 1


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--make-tempo", type=pathlib.Path)
    ap.add_argument("--notes")
    ap.add_argument("--wav")
    ap.add_argument("--smf")
    ap.add_argument("--rate", type=int, default=11025)
    ns = ap.parse_args()
    if ns.make_tempo:
        ns.make_tempo.write_bytes(make_tempo())
        return 0
    if not (ns.notes and ns.wav and ns.smf):
        ap.error("--notes, --wav and --smf are required")
    return check(ns)


if __name__ == "__main__":
    sys.exit(main())
