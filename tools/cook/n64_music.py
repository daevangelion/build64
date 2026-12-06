# SPDX-License-Identifier: MIT
"""M4 music cook: pack sections 7 (MUSD, the music directory) and 8 (MUSB,
the tracks) from the CD tracks blood02.ogg ... blood09.ogg
(docs/formats/src-sound.md section 6). Layouts are the M4 sound-format
contract between the cook and engine/snd; the codec is B64A of
tools/cook/n64_snd.py (directory codec field 2).

    python3 -m tools.cook.n64_music --data DIR [--bits 4|3] [--rate HZ]
        [--report JSON] [--cache DIR]
    python3 -m tools.cook.n64_music --data DIR --quality OUTDIR

Each Ogg file is decoded by ffmpeg to mono signed 16-bit at --rate (ffmpeg's
own downmix and resampler) and encoded whole. The engine streams a track's
frames in pieces of 4 x 1008 = 4032 bytes from its frames offset; 1008 is a
multiple of both frame sizes (112 x 9, 144 x 7), so a piece never splits a
frame.

Defaults: 4-bit residuals at 11,025 Hz (DEFAULT_BITS, DEFAULT_RATES), the
engine's output rate: the mixer plays it at step 1, and anything above
5.5 kHz would be lost at the output anyway (docs/formats/n64-music.md
section 1); 16,000 Hz is the rate used when --bits 3 is asked for.

--quality cooks every candidate of CANDIDATES, reports its bytes against the
14 MiB music row, and measures 30 s excerpts of tracks 3, 5 and 7 (from 60 s)
against the same-rate mono reference and against a 32 kHz mono reference
(the decoded excerpt resampled to 32 kHz by ffmpeg). Excerpt WAVs go to
OUTDIR/music/, numbers to OUTDIR/quality.json and quality.txt ("music").
"""
import argparse
import json
import struct
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import numpy as np

from . import n64_snd
from .blood.source import Extract
from .strict import need

ID_MUSD, ID_MUSB = 7, 8
TRACKS = tuple(range(2, 10))
PIECE = 4 * 1008
MUSIC_BUDGET = 14 * 2 ** 20        # docs/architecture.md 4.3, music row
DEFAULT_BITS = 4
DEFAULT_RATES = {4: 11025, 3: 16000}
HEADER = struct.Struct(">4s7I")    # "MUSD", version, codec, bits, rate, T, piece bytes, 0
ENTRY = struct.Struct(">4I")       # CD track, offset in MUSB, samples, frames offset

CANDIDATES = ((4, 11025), (4, 13000), (3, 16000), (3, 17000))     # (bits, rate)
EXCERPT_TRACKS, START, LENGTH, MARGIN, REF_RATE = (3, 5, 7), 60, 30, 1, 32000


def ffmpeg_pcm(data, args):
    run = subprocess.run(["ffmpeg", "-v", "error", *args, "-f", "s16le", "pipe:1"], input=data,
                         capture_output=True)
    need(run.returncode == 0, "ffmpeg failed", run.stderr.decode(errors="replace").strip())
    return np.frombuffer(run.stdout, "<i2").astype(np.int16)


def track_pcm(ogg, rate):
    """Ogg bytes -> mono int16 at `rate`, by ffmpeg."""
    return ffmpeg_pcm(ogg, ["-i", "pipe:0", "-ac", "1", "-ar", str(rate)])


def resample(pcm, src, dst):
    return ffmpeg_pcm(np.ascontiguousarray(pcm, "<i2").tobytes(),
                      ["-f", "s16le", "-ar", str(src), "-ac", "1", "-i", "pipe:0", "-ar", str(dst)])


def oggs(extract, tracks=TRACKS):
    return {t: extract.file(f"blood{t:02d}.ogg") for t in tracks}


def decode_tracks(ogg, rate, workers):
    with ThreadPoolExecutor(min(workers, len(ogg))) as pool:
        return dict(zip(ogg, pool.map(lambda t: track_pcm(ogg[t], rate), ogg)))


def build(pcms, bits, rate, cache=n64_snd.CACHE, workers=n64_snd.WORKERS, valid=TRACKS):
    """{track: int16 PCM at rate} -> ({7: MUSD, 8: MUSB}, report, {track: Encoded});
    `valid`: the CD track numbers the game has (Blood's TRACKS by default)."""
    tracks = sorted(pcms)
    need(tracks and all(t in valid for t in tracks), f"tracks must be CD tracks {min(valid)}..{max(valid)}", tracks)
    need(0 < rate <= 48000, "music rate", rate)
    fb = n64_snd.frame_bytes(bits)
    need(PIECE % fb == 0 and PIECE % 16 == 0, "piece is not whole frames")
    with ThreadPoolExecutor(min(workers, len(tracks))) as pool:
        encoded = dict(zip(tracks, pool.map(lambda t: n64_snd.encode(pcms[t], bits, cache), tracks)))
    musb, entries, rows = bytearray(), b"", []
    for t in tracks:
        e = encoded[t]
        entries += ENTRY.pack(t, len(musb), e.samples, 0)
        rows.append({"track": t, "offset": len(musb), "samples": e.samples, "seconds": round(e.samples / rate, 3),
                     "frames": len(e.frames) // fb, "pieces": -(-len(e.frames) // PIECE), "bytes": e.span})
        musb += e.blob()
    musd = HEADER.pack(b"MUSD", 1, n64_snd.CODEC, bits, rate, len(tracks), PIECE, 0) + entries
    report = {"codec": n64_snd.CODEC, "codec_name": "B64A", "bits": bits, "rate": rate,
              "frame_bytes": fb, "piece_bytes": PIECE, "frames_per_piece": PIECE // fb, "tracks": rows,
              "seconds": round(sum(e.samples for e in encoded.values()) / rate, 2),
              "totals": {"musd": len(musd), "musb": len(musb), "sum": len(musd) + len(musb),
                         "budget": MUSIC_BUDGET, "share": (len(musd) + len(musb)) / MUSIC_BUDGET}}
    return {ID_MUSD: musd, ID_MUSB: bytes(musb)}, report, encoded


def read_musd(musd):
    magic, version, codec, bits, rate, count, piece, zero = HEADER.unpack_from(musd)
    need(magic == b"MUSD" and version == 1 and zero == 0 and len(musd) == HEADER.size + ENTRY.size * count,
         "not MUSD version 1")
    entries = [ENTRY.unpack_from(musd, HEADER.size + ENTRY.size * i) for i in range(count)]
    return {"codec": codec, "bits": bits, "rate": rate, "tracks": count, "piece": piece}, entries


def cook(extract_dir, bits=DEFAULT_BITS, rate=None, cache=n64_snd.CACHE, workers=n64_snd.WORKERS, tracks=TRACKS):
    """-> ({7: MUSD, 8: MUSB}, report) for a data extract: the CD tracks
    `tracks` (a cart's: tools/cook/carts.py; the engine counts a track it
    lacks and stays silent)."""
    rate = rate or DEFAULT_RATES[bits]
    pcms = decode_tracks(oggs(Extract(extract_dir), tracks), rate, workers)
    parts, report, _ = build(pcms, bits, rate, cache, workers)
    return parts, report


def sections(extract_dir, bits=DEFAULT_BITS, rate=None, cache=n64_snd.CACHE, workers=n64_snd.WORKERS, tracks=TRACKS):
    """{7: MUSD bytes, 8: MUSB bytes}; `cook` also returns the report."""
    return cook(extract_dir, bits, rate, cache, workers, tracks)[0]


def _window(pcm, rate, before=0, after=0):
    return pcm[(START - before) * rate:(START + LENGTH + after) * rate]


def _to_ref(pcm, rate, lag=0):
    """Excerpt (with margins) resampled to the reference rate, margins cut."""
    up = resample(_window(pcm, rate, MARGIN, MARGIN), rate, REF_RATE)
    at = MARGIN * REF_RATE + lag
    out = up[at:at + LENGTH * REF_RATE]
    need(len(out) == LENGTH * REF_RATE, "short resampled excerpt", len(out))
    return out


def quality(extract_dir, outdir, cache=n64_snd.CACHE, workers=n64_snd.WORKERS):
    ogg = oggs(Extract(extract_dir))
    wavdir = Path(outdir) / "music"
    wavdir.mkdir(parents=True, exist_ok=True)
    ref32 = {t: _window(track_pcm(ogg[t], REF_RATE), REF_RATE) for t in EXCERPT_TRACKS}
    for t in EXCERPT_TRACKS:
        (wavdir / f"t{t}_ref_{REF_RATE}.wav").write_bytes(n64_snd.wav_bytes(ref32[t], REF_RATE))
    snr, seg = n64_snd.snr_db, n64_snd.segmental_snr_db
    r2 = n64_snd._round
    baselines, rows = {}, []
    for rate in sorted({c[1] for c in CANDIDATES}):
        pcms = decode_tracks(ogg, rate, workers)
        lags = {}
        for t in EXCERPT_TRACKS:
            (wavdir / f"t{t}_ref_{rate}.wav").write_bytes(n64_snd.wav_bytes(_window(pcms[t], rate), rate))
            lags[t] = {lag: snr(ref32[t], _to_ref(pcms[t], rate, lag)) for lag in range(-3, 4)}
        baselines[rate] = {f"t{t}": {"snr32_db": r2(lags[t][0]), "best_lag": max(lags[t], key=lags[t].get)}
                           for t in EXCERPT_TRACKS}
        for bits, r in CANDIDATES:
            if r != rate:
                continue
            _, report, encoded = build(pcms, bits, rate, cache, workers)
            row = {"codec": n64_snd.CODEC, "codec_name": "B64A", "bits": bits, "rate": rate,
                   **report["totals"], "excerpts": {}}
            for t in EXCERPT_TRACKS:
                out = n64_snd.decode(encoded[t], bits, cache)[:len(pcms[t])]
                same = _window(out, rate)
                ref = _window(pcms[t], rate)
                up = _to_ref(out, rate)
                row["excerpts"][f"t{t}"] = {"snr_db": r2(snr(ref, same)), "segsnr_db": r2(seg(ref, same, rate)),
                                            "snr32_db": r2(snr(ref32[t], up)),
                                            "segsnr32_db": r2(seg(ref32[t], up, REF_RATE))}
                (wavdir / f"t{t}_b{bits}_{rate}.wav").write_bytes(n64_snd.wav_bytes(same, rate))
            for k in ("snr_db", "segsnr_db", "snr32_db", "segsnr32_db"):
                row[f"mean_{k}"] = r2(np.mean([v[k] for v in row["excerpts"].values()]))
            rows.append(row)
    text = [f"Music: tracks 2-9 whole; quality over {LENGTH} s excerpts of tracks "
            f"{', '.join(map(str, EXCERPT_TRACKS))} from {START} s. 'same' = SNR / segmental SNR against "
            "the ffmpeg mono reference at the candidate's rate; '32k' = against an ffmpeg mono 32 kHz "
            "reference, decoded output resampled to 32 kHz by ffmpeg (bandwidth loss included). "
            "Budget: the 14 MiB music row (14,680,064 B).",
            "",
            f"{'candidate':18} {'MUSD+MUSB':>11} {'share':>6}  {'same t3/t5/t7':>17} {'mean':>11}  "
            f"{'32k t3/t5/t7':>17} {'mean':>11}"]
    for row in rows:
        ex = row["excerpts"]
        text.append(f"{row['codec_name']:6} {row['bits']}-bit {row['rate']:5d} {row['sum']:11,} "
                    f"{100 * row['share']:5.1f}%  "
                    + "/".join(f"{ex[f't{t}']['snr_db']:5.1f}" for t in EXCERPT_TRACKS)
                    + f" {row['mean_snr_db']:5.1f}/{row['mean_segsnr_db']:5.1f}  "
                    + "/".join(f"{ex[f't{t}']['snr32_db']:5.1f}" for t in EXCERPT_TRACKS)
                    + f" {row['mean_snr32_db']:5.1f}/{row['mean_segsnr32_db']:5.1f}")
    text += ["", "Ceiling, PCM at the rate (no codec) against the 32 kHz reference (SNR dB; best lag in "
             "samples at 32 kHz over -3..3):"]
    for rate, b in baselines.items():
        text.append(f"  {rate:5d} Hz: " + "  ".join(f"t{t} {b[f't{t}']['snr32_db']:5.1f} (lag {b[f't{t}']['best_lag']})"
                                                for t in EXCERPT_TRACKS))
    section = {"excerpt": {"tracks": list(EXCERPT_TRACKS), "start_s": START, "length_s": LENGTH,
                           "reference_rate": REF_RATE},
               "candidates": rows, "pcm_ceiling": {str(k): v for k, v in baselines.items()}, "text": text}
    n64_snd.write_quality(outdir, "music", section)
    return section


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--data", default=n64_snd.DEFAULT_DATA)
    ap.add_argument("--bits", type=int, choices=n64_snd.BITS, default=DEFAULT_BITS)
    ap.add_argument("--rate", type=int, help="Hz (default: DEFAULT_RATES by --bits)")
    ap.add_argument("--report", type=Path)
    ap.add_argument("--cache", type=Path, default=n64_snd.CACHE)
    ap.add_argument("--workers", type=int, default=n64_snd.WORKERS)
    ap.add_argument("--quality", type=Path, metavar="OUTDIR", help="measure the candidates instead of cooking")
    ns = ap.parse_args(argv)
    if ns.quality:
        section = quality(ns.data, ns.quality, ns.cache, ns.workers)
        print("\n".join(section["text"]))
        return 0
    rate = ns.rate or DEFAULT_RATES[ns.bits]
    _, report = cook(ns.data, ns.bits, rate, ns.cache, ns.workers)
    if ns.report:
        ns.report.parent.mkdir(parents=True, exist_ok=True)
        ns.report.write_text(json.dumps(report, indent=2) + "\n")
    t = report["totals"]
    print(f"n64_music: {report['codec_name']} {ns.bits}-bit {rate} Hz, {len(report['tracks'])} tracks, "
          f"{report['seconds']:,} s: MUSD {t['musd']:,} B + MUSB {t['musb']:,} B = {t['sum']:,} B = "
          f"{100 * t['share']:.1f} % of {t['budget']:,}{' OVER BUDGET' if t['sum'] > t['budget'] else ''}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
