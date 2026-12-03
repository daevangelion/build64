#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Assemble an emulated-time capture (tools/video/capture.patch, ARES_CAPTURE_DIR)
into an MP4 that plays at the console's own pace (tools/video/README.md).

    assemble.py CAPTURE_DIR -o OUT.mp4 [--start S] [--duration D] [--scale N]

Video: one output frame per VI field (59.83 Hz on an NTSC console), each the
picture that field showed: the frame the game presented last, black while the
VI is off. Output frame k covers [k, k + 1) field periods after power-on on
the emulated clock and shows the field being scanned at its middle, so a frame
the game presented lasts exactly the fields it was on screen, and the frame
rate is the VI's own (a rational of the video clock). Pictures are the
framebuffer the VI reads (320x240 RGBA5551 for Blood), scaled N times
(default 3) nearest-neighbour, H.264.
Audio: the AI's samples from its last DAC rate change (the game's 11,025 Hz
request: before it the AI output only silence, which is checked), the
output's first sample the one at the output's start on the DAC's true clock
(the system clock over the sample period), declared at the nearest integer
rate; the drift that rounding gives by the output's end is printed. AAC at
48 kHz.
--start and --duration (emulated seconds after power-on) cut a window: both
streams start at --start.
"""
import argparse
import fractions
import os
import pathlib
import statistics
import subprocess
import sys
import tempfile
import wave

import numpy as np


def read_fields(path):
    lines = path.read_text(encoding="ascii").splitlines()
    head = dict(word.split("=") for word in lines[0].split()[1:])
    frames, fields = {}, []
    for line in lines[1:]:
        words = line.split()
        if len(words) == 3 and words[0] == "field":
            fields.append((int(words[1]), int(words[2])))
        elif len(words) == 7 and words[0] == "frame":
            frames[int(words[1])] = (int(words[2]), int(words[3]), int(words[4]), int(words[5]))
        # A trailing partial line (the emulator stopped mid-write) is ignored.
    return int(head["video_hz"]), int(head["system_hz"]), frames, fields


def to_rgb(raw, offset, width, height, depth):
    if depth == 2:
        px = np.frombuffer(raw, ">u2", width * height, offset).reshape(height, width)
        channels = [((px >> shift) & 31).astype(np.uint8) for shift in (11, 6, 1)]
        return np.dstack([(c << 3) | (c >> 2) for c in channels])
    px = np.frombuffer(raw, np.uint8, width * height * 4, offset).reshape(height, width, 4)
    return np.ascontiguousarray(px[:, :, :3])


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("capture", type=pathlib.Path)
    ap.add_argument("-o", "--output", type=pathlib.Path, required=True)
    ap.add_argument("--start", type=float, default=0.0)
    ap.add_argument("--duration", type=float)
    ap.add_argument("--scale", type=int, default=3)
    ap.add_argument("--crf", type=int, default=18)
    ns = ap.parse_args()
    video_hz, system_hz, frames, fields = read_fields(ns.capture / "fields.txt")
    if not frames:
        raise SystemExit("assemble: the capture has no frames")
    sizes = {(w, h) for _, w, h, _ in frames.values()}
    if len(sizes) != 1:
        raise SystemExit(f"assemble: frames of several sizes {sorted(sizes)}")
    width, height = sizes.pop()
    # The field period (video clocks) from consecutive active fields.
    period = statistics.median(b[0] - a[0] for a, b in zip(fields, fields[1:]) if a[1] >= 0 and b[1] >= 0)
    rate = fractions.Fraction(video_hz, period)
    first = max(0, int(fractions.Fraction(ns.start) * rate))
    end_field = int(fractions.Fraction(fields[-1][0], period))
    last = end_field if ns.duration is None else min(end_field, first + int(fractions.Fraction(ns.duration) * rate))
    if last <= first:
        raise SystemExit("assemble: the window holds no field")
    start = fractions.Fraction(first) / rate      # seconds after power-on of the first output frame
    duration = fractions.Fraction(last - first) / rate

    # Audio: the last rate segment, after silence.
    rates = [tuple(int(w) for w in line.split()[1:]) for line in (ns.capture / "audio.txt").read_text().splitlines()
             if len(line.split()) == 5]
    index, clocks, sample_period, nominal = rates[-1]
    raw_audio = np.fromfile(ns.capture / "audio.raw", dtype="<i2")
    if np.any(raw_audio[:index * 2]):
        raise SystemExit("assemble: sound before the AI's last rate change")
    true_rate = fractions.Fraction(system_hz, sample_period)
    declared = round(true_rate)
    audio_start = fractions.Fraction(clocks, system_hz)
    samples = raw_audio[index * 2:].reshape(-1, 2)
    count = round(duration * declared)
    offset = round((start - audio_start) * true_rate)  # the segment's sample at the window's start
    out = np.zeros((count, 2), dtype="<i2")
    lo, hi = max(0, offset), min(len(samples), offset + count)
    if hi > lo:
        out[lo - offset:hi - offset] = samples[lo:hi]
    drift_ms = float(abs(true_rate - declared) / true_rate * duration * 1000)

    ns.output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=os.environ.get("TMPDIR")) as temp:
        wav = pathlib.Path(temp) / "audio.wav"
        with wave.open(str(wav), "wb") as w:
            w.setnchannels(2); w.setsampwidth(2); w.setframerate(declared); w.writeframes(out.tobytes())
        scaled = f"{width * ns.scale}:{height * ns.scale}"
        cmd = ["ffmpeg", "-hide_banner", "-loglevel", "error", "-y",
               "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", f"{width}x{height}",
               "-framerate", f"{rate.numerator}/{rate.denominator}", "-i", "pipe:0", "-i", str(wav),
               "-vf", f"scale={scaled}:flags=neighbor:out_color_matrix=bt709:out_range=tv,format=yuv420p",
               "-c:v", "libx264", "-preset", "slow", "-crf", str(ns.crf),
               "-colorspace", "bt709", "-color_primaries", "bt709", "-color_trc", "bt709",
               "-c:a", "aac", "-b:a", "160k", "-ar", "48000", "-movflags", "+faststart", str(ns.output)]
        ffmpeg = subprocess.Popen(cmd, stdin=subprocess.PIPE)
        raw = (ns.capture / "frames.bin").read_bytes()
        black = np.zeros((height, width, 3), np.uint8).tobytes()
        cursor, shown, cache, presented = 0, None, (None, black), set()
        for k in range(first, last):
            middle = fractions.Fraction(2 * k + 1, 2) * period
            while cursor < len(fields) and fields[cursor][0] <= middle:
                cursor += 1
            shown = fields[cursor][1] if cursor < len(fields) else fields[-1][1]
            if shown != cache[0]:
                cache = (shown, black if shown < 0 else to_rgb(raw, frames[shown][0], width, height, frames[shown][3]).tobytes())
            if shown >= 0:
                presented.add(shown)
            ffmpeg.stdin.write(cache[1])
        ffmpeg.stdin.close()
        if ffmpeg.wait():
            raise SystemExit(f"assemble: ffmpeg failed ({ffmpeg.returncode})")
    print(f"assemble: {ns.output} fields={last - first} field_hz={float(rate):.4f} start_s={float(start):.3f} "
          f"duration_s={float(duration):.3f} frames_shown={len(presented)} size={width}x{height}x{ns.scale} "
          f"audio_hz={float(true_rate):.3f} declared={declared} audio_start_s={float(audio_start):.3f} "
          f"drift_ms_max={drift_ms:.2f}", file=sys.stderr)


if __name__ == "__main__":
    main()
