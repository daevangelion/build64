# SPDX-License-Identifier: MIT
"""M4 sound-effect cook: pack sections 5 (SFXT, the resident effect table)
and 6 (SFXB, every stored sample) from sounds.rff in B64A, our fixed-filter
ADPCM (tools/cook/n64_adpcm.c; table codec field 2), with 4- or 3-bit
residuals. Layouts are the M4 sound-format contract between the cook and
engine/snd; source formats are docs/formats/src-sound.md.

    python3 -m tools.cook.n64_snd --data DIR [--bits 4|3]
        [--pack OUT [--music [--music-bits 4|3] [--music-rate HZ]]]
        [--report JSON] [--cache DIR]
    python3 -m tools.cook.n64_snd --data DIR --quality OUTDIR

n64_adpcm.c is built with `cc -O2 -std=c99` into the cache directory and
called through ctypes; it encodes, and decodes on the host for the loop
states and the quality measurements. Encoded samples are cached under the
cache directory keyed by (tool hash, input hash, options).

The engine mixes at 11,025 Hz: a sample that every record plays at 22,050 Hz
is low-passed and stored at 11,025 Hz (sample entry rate shift 1, loop starts
halved); a sample any record plays at 11,025 Hz is stored as it is.

--pack writes a sound-only pack (tools/restab/restab.py build()): SFXT and
SFXB, plus MUSD and MUSB from tools/cook/n64_music.py when --music is given;
the music bits and rate default to n64_music's chosen candidate
(DEFAULT_BITS, DEFAULT_RATES).

--quality measures the 6 loudest and the 6 most sibilant referenced samples
at 4 and 3 bits against the source PCM, writes source and decoded WAVs under
OUTDIR/sfx/ and the numbers to OUTDIR/quality.json and OUTDIR/quality.txt
(section "sfx").
"""
import argparse
import ctypes
import hashlib
import importlib.util
import json
import os
import struct
import subprocess
import sys
import threading
from concurrent.futures import ThreadPoolExecutor
from dataclasses import dataclass
from pathlib import Path

import numpy as np

from . import CONTENT, DATA, blood_qav, blood_seq
from .blood.source import Extract
from .rdp import pad
from .strict import need

ROOT = Path(__file__).resolve().parents[2]
SOURCE = Path(__file__).with_name("n64_adpcm.c")
DEFAULT_DATA = str(DATA)
CACHE = Path(os.environ.get("B64_SND_CACHE", CONTENT / "snd-codec"))
WORKERS = min(8, os.cpu_count() or 1)

CACHE_FORMAT = 2           # layout of a cache entry
FRAME = 16                 # samples per frame
CODEC = 2                  # B64A, the table's codec field
BITS = (4, 3)

ID_SFXT, ID_SFXB = 5, 6
NONE = 0xFFFF
EFFECTS_BUDGET = 15 * 2 ** 20      # docs/architecture.md 4.3, effects row
RESIDENT_BUDGET = 40 * 1024
RESIDENT_MAX = 4032                # largest resident span: one 4 KiB-class piece
RESIDENT_RULE = ("candidates: samples of the SFX ids that QAV frames (sound > 0) or SEQ frames (play_sound "
                 "bit, the header's sound) play, with a 16-padded span <= 4032 bytes; ranked by the number "
                 "of QAV and SEQ resources that play them (descending), then span (ascending), then first "
                 "SFX id; taken in rank order while the sum of spans stays <= 40 KiB")

SFXT_HEADER = struct.Struct(">4s7I")   # "SFXT", version, codec, bits, E, S, L, resident bytes
SFXT_VERSION = 2
EFFECT = struct.Struct(">HHHHIHH")     # id, sample, base rate, relVol, pitch, loop, 0
SAMPLE = struct.Struct(">IIIBBH")      # offset, frames offset (0), stored samples, rate shift, 0, flags
LOOP = struct.Struct(">4I16s")         # loop start, 0, 0, 0, decoder state
RESIDENT = 1

# Storage rate (the engine mixes at 11,025 Hz): a sample whose every record
# plays it at 22,050 Hz is stored at half rate (rate shift 1), low-passed
# below the output's Nyquist frequency by HALF_FIR; samples any record plays
# at 11,025 Hz keep their rate (shift 0).
OUTPUT_RATE = 11025
HALF_TAPS, HALF_CUT, HALF_BETA = 95, 5125.0, 5.65     # Kaiser-windowed sinc at 22,050 Hz, ~60 dB stop band

SILENT_RMS = 256.0         # quality: a 20 ms segment below one 8-bit step RMS is silent
SEGMENT_SECONDS = 0.02
SEGMENT_CLAMP = (-10.0, 60.0)


# ---------------------------------------------------------------- codec

def frame_bytes(bits):
    need(bits in BITS, "residual bits must be 4 or 3", bits)
    return 1 + 2 * bits


def _half_fir():
    n = np.arange(HALF_TAPS) - (HALF_TAPS - 1) / 2
    fc = HALF_CUT / (2 * OUTPUT_RATE)
    h = 2 * fc * np.sinc(2 * fc * n) * np.kaiser(HALF_TAPS, HALF_BETA)
    q = np.round(h / h.sum() * 32768).astype(np.int64)
    q[HALF_TAPS // 2] += 32768 - q.sum()          # unity gain at DC, exactly
    return q


HALF_FIR = _half_fir()


def half_rate(pcm):
    """int16 PCM at 22,050 Hz -> int16 at 11,025 Hz: the integer FIR above
    (Q15, centred), then every second sample; ceil(n / 2) samples."""
    x = np.asarray(pcm, np.int64)
    y = np.convolve(x, HALF_FIR)[HALF_TAPS // 2:HALF_TAPS // 2 + len(x):2]
    return np.clip((y + 16384) >> 15, -32768, 32767).astype(np.int16)


@dataclass(frozen=True)
class Encoded:
    samples: int       # input samples
    frames: bytes      # ceil(samples / 16) frames

    @property
    def span(self):
        return pad(len(self.frames))

    def blob(self):
        """The stored form: frames, padded to 16."""
        return self.frames + bytes(self.span - len(self.frames))


_lock = threading.Lock()
_libs = {}


def _sha(data):
    return hashlib.sha256(data).hexdigest()


def library(cache=CACHE):
    """n64_adpcm.c built for this host into the cache, loaded with ctypes."""
    cache = Path(cache)
    with _lock:
        if cache in _libs:
            return _libs[cache]
        compiler = subprocess.run(["cc", "--version"], check=True, capture_output=True, text=True).stdout
        key = _sha(SOURCE.read_bytes() + compiler.encode())[:16]
        path = cache / "lib" / f"n64_adpcm-{key}.so"
        if not path.exists():
            path.parent.mkdir(parents=True, exist_ok=True)
            temp = path.with_name(f"{path.name}.{os.getpid()}.tmp")
            subprocess.run(["cc", "-O2", "-std=c99", "-Wall", "-Wextra", "-Werror", "-shared", "-fPIC",
                            str(SOURCE), "-o", str(temp)], check=True)
            os.replace(temp, path)
        lib = ctypes.CDLL(str(path))
        lib.b64a_encode.argtypes = (ctypes.c_void_p, ctypes.c_long, ctypes.c_int, ctypes.c_void_p)
        lib.b64a_decode.argtypes = (ctypes.c_void_p, ctypes.c_long, ctypes.c_int, ctypes.c_void_p)
        for f in (lib.b64a_encode, lib.b64a_decode):
            f.restype = ctypes.c_long
        _libs[cache] = lib
        return lib


def wav_bytes(pcm, rate):
    """16-bit mono RIFF WAV."""
    data = np.ascontiguousarray(pcm, "<i2").tobytes()
    body = (b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 1, 1, rate, rate * 2, 2, 16)
            + b"data" + struct.pack("<I", len(data)) + data)
    return b"RIFF" + struct.pack("<I", len(body)) + body


ENTRY = struct.Struct(">4sII")     # cache entry: "B64E", samples, frame bytes


def encode(pcm, bits, cache=CACHE):
    """Encode int16 mono PCM; cached by (tool hash, input hash, options)."""
    fb = frame_bytes(bits)
    pcm = np.ascontiguousarray(pcm, "<i2")
    key = _sha(json.dumps({"format": CACHE_FORMAT, "bits": bits, "tool": _sha(SOURCE.read_bytes()),
                           "input": _sha(pcm.tobytes())}, sort_keys=True).encode())
    path = Path(cache) / "enc" / key[:2] / f"{key}.b64e"
    size = -(-len(pcm) // FRAME) * fb
    if path.exists():
        data = path.read_bytes()
        magic, samples, stored = ENTRY.unpack_from(data)
        need(magic == b"B64E" and samples == len(pcm) and stored == size and len(data) == ENTRY.size + size,
             "corrupt cache entry", path)
        return Encoded(samples, data[ENTRY.size:])
    out = ctypes.create_string_buffer(size)
    got = library(cache).b64a_encode(np.ascontiguousarray(pcm, np.int16).ctypes.data, len(pcm), bits, out)
    need(got == size, "b64a_encode failed", got)
    enc = Encoded(len(pcm), out.raw)
    path.parent.mkdir(parents=True, exist_ok=True)
    temp = path.with_name(f"{path.name}.{os.getpid()}.{threading.get_ident()}.tmp")
    temp.write_bytes(ENTRY.pack(b"B64E", enc.samples, len(enc.frames)) + enc.frames)
    os.replace(temp, path)
    return enc


def decode(enc, bits, cache=CACHE):
    """All frames decoded: ceil(samples / 16) * 16 int16 samples."""
    frames = len(enc.frames) // frame_bytes(bits)
    need(len(enc.frames) == frames * frame_bytes(bits), "partial frame")
    out = np.empty(frames * FRAME, np.int16)
    got = library(cache).b64a_decode(enc.frames, frames, bits, out.ctypes.data)
    need(got == len(out), "undecodable frame", -1 - got)
    return out


def state_at(decoded, frame):
    """16-byte decoder state at the start of `frame`: int16 h1, h2, zeros."""
    h1 = int(decoded[FRAME * frame - 1]) if frame else 0
    h2 = int(decoded[FRAME * frame - 2]) if frame else 0
    return struct.pack(">hh", h1, h2) + bytes(12)


# ---------------------------------------------------------------- source

@dataclass(frozen=True)
class Record:
    id: int
    label: str
    rate: int          # 11025 or 22050, from the record's format
    rel_vol: int
    pitch: int         # 16.16
    loop_start: int    # -1 = none
    raw: object        # RAW name, None when the link dangles
    raw_name: str      # the name the record asks for


def raw_pcm(body):
    """8-bit unsigned -> int16 as (b - 128) << 8."""
    return ((np.frombuffer(bytes(body), np.uint8).astype(np.int16) - 128) << 8).astype(np.int16)


def source(extract):
    """(records, {RAW name: bytes}, unreferenced RAW names, orphan count) of sounds.rff."""
    fx = extract.effects()
    archive = extract.rff("SOUNDS.RFF")
    records = [Record(i, e.label, e.sfx.rate, e.sfx.rel_vol, e.sfx.pitch, e.sfx.loop_start,
                      e.raw.name if e.raw is not None else None, e.sfx.raw_name)
               for i, e in sorted(fx.effects.items())]
    raws = {e.raw.name: archive.body(e.raw) for e in fx.effects.values() if e.raw is not None}
    return records, raws, [e.name for e in fx.unreferenced], len(fx.orphans)


def references(extract):
    """{SFX id: {("QAV"|"SEQ", resource id)}} for the sounds QAV and SEQ frames play."""
    out = {}
    for ident, name, data in blood_qav.all_qavs(extract):
        for frame in blood_qav.read(data, name).frames:
            if frame.sound > 0:
                out.setdefault(frame.sound, set()).add(("QAV", ident))
    for ident, name, data in blood_seq.all_seqs(extract):
        seq = blood_seq.read(data, name)
        if seq.sound > 0 and any(f.play_sound for f in seq.frames):
            out.setdefault(seq.sound, set()).add(("SEQ", ident))
    return out


# ---------------------------------------------------------------- SFXT / SFXB

@dataclass
class Stored:
    name: str
    index: int
    rate: int          # the lowest rate of its records
    shift: int         # stored at rate >> shift (1: every record plays it at 22,050 Hz)
    ids: list
    encoded: Encoded
    resident: bool


def build(records, raws, refs, bits, cache=CACHE, workers=WORKERS):
    """-> ({5: SFXT, 6: SFXB}, report, {RAW name: Stored})."""
    frame_bytes(bits)
    records = sorted(records, key=lambda r: r.id)
    need(all(0 <= r.id <= 0xFFFF for r in records) and len({r.id for r in records}) == len(records),
         "SFX ids must be unique 16-bit values")
    for r in records:
        need(r.rate in (11025, 22050) and 0 <= r.rel_vol <= 0xFFFF and 0 <= r.pitch <= 0xFFFFFFFF,
             "SFX record outside the table's fields", r.id)
    by_id = {r.id: r for r in records}
    users = {}
    for r in records:
        if r.raw is not None:
            users.setdefault(r.raw, []).append(r)

    names = list(users)
    shifts = {n: 1 if min(r.rate for r in users[n]) == 2 * OUTPUT_RATE else 0 for n in names}

    def stored_pcm(name):
        pcm = raw_pcm(raws[name])
        return half_rate(pcm) if shifts[name] else pcm

    with ThreadPoolExecutor(workers) as pool:
        encoded = dict(zip(names, pool.map(lambda n: encode(stored_pcm(n), bits, cache), names)))

    # Resident rule.
    plays = {}
    for sfx_id, resources in refs.items():
        r = by_id.get(sfx_id)
        if r is not None and r.raw is not None:
            plays.setdefault(r.raw, set()).update(resources)
    first = {name: rs[0].id for name, rs in users.items()}
    ranked = sorted(plays, key=lambda n: (-len(plays[n]), encoded[n].span, first[n]))
    chosen, total, candidates, full = [], 0, [], False
    for name in ranked:
        span = encoded[name].span
        row = {"raw": name, "ids": sorted({i for i in (r.id for r in users[name]) if i in refs}),
               "resources": len(plays[name]), "span": span}
        if span > RESIDENT_MAX:
            row.update(taken=False, why=f"span > {RESIDENT_MAX}")
        elif full or total + span > RESIDENT_BUDGET:
            full = True
            row.update(taken=False, why="40 KiB reached")
        else:
            chosen.append(name)
            total += span
            row["taken"] = True
        candidates.append(row)

    order = chosen + sorted((n for n in names if n not in chosen), key=lambda n: first[n])
    need(len(order) < NONE, "too many samples for 16-bit indices")
    stored, offsets, sfxb = {}, {}, bytearray()
    for index, name in enumerate(order):
        enc = encoded[name]
        stored[name] = Stored(name, index, min(r.rate for r in users[name]), shifts[name], [r.id for r in users[name]],
                              enc, name in chosen)
        offsets[name] = len(sfxb)
        sfxb += enc.blob()

    # Loop starts in stored samples.
    loops, loop_index, decoded = [], {}, {}
    for r in records:
        if r.raw is None or r.loop_start < 0 or (r.raw, r.loop_start) in loop_index:
            continue
        s = stored[r.raw]
        start = r.loop_start >> s.shift
        need(start < s.encoded.samples, "loop start past the end of its sample", r.id, r.loop_start)
        if r.raw not in decoded:
            decoded[r.raw] = decode(s.encoded, bits, cache)
        loop_index[(r.raw, r.loop_start)] = len(loops)
        loops.append(LOOP.pack(start, 0, 0, 0, state_at(decoded[r.raw], start // FRAME)))
    need(len(loops) < NONE, "too many loops")

    effects = b"".join(EFFECT.pack(r.id, stored[r.raw].index if r.raw else NONE, r.rate, r.rel_vol, r.pitch,
                                   loop_index[(r.raw, r.loop_start)] if r.raw and r.loop_start >= 0 else NONE, 0)
                       for r in records)
    samples = b"".join(SAMPLE.pack(offsets[n], 0, encoded[n].samples, shifts[n], 0, RESIDENT if n in chosen else 0)
                       for n in order)
    lengths = struct.pack(f">{len(order)}I", *(len(raws[n]) for n in order))
    lengths += bytes(pad(len(lengths)) - len(lengths))
    sfxt = (SFXT_HEADER.pack(b"SFXT", SFXT_VERSION, CODEC, bits, len(records), len(order), len(loops), total)
            + effects + samples + lengths + b"".join(loops))
    sfxt += bytes(pad(len(sfxt)) - len(sfxt))
    sfxb = bytes(sfxb) if sfxb else bytes(16)

    rates = {}
    for name, rs in users.items():
        if len({r.rate for r in rs}) > 1:
            rates[name] = [[r.id, r.rate] for r in rs]
    report = {
        "codec": CODEC, "codec_name": "B64A", "bits": bits, "frame_bytes": frame_bytes(bits),
        "effects": len(records), "samples": len(order), "loops": len(loops),
        "half_rate_samples": sum(shifts[n] for n in order),
        "dangling": [{"id": r.id, "label": r.label, "raw_name": r.raw_name, "loop_start": r.loop_start}
                     for r in records if r.raw is None],
        "shared_samples": sum(1 for rs in users.values() if len(rs) > 1),
        "two_rate_samples": rates,
        "resident": {"rule": RESIDENT_RULE, "budget": RESIDENT_BUDGET, "max_span": RESIDENT_MAX,
                     "candidates": candidates, "count": len(chosen), "bytes": total,
                     "sfxb_range": [0, total]},
        "source_bytes": sum(len(raws[n]) for n in order),
        "totals": {"sfxt": len(sfxt), "sfxb": len(sfxb), "sum": len(sfxt) + len(sfxb),
                   "budget": EFFECTS_BUDGET, "share": (len(sfxt) + len(sfxb)) / EFFECTS_BUDGET},
    }
    return {ID_SFXT: sfxt, ID_SFXB: sfxb}, report, stored


def read_sfxt(sfxt):
    """The table as the engine reads it: (header dict, effects, samples, source bytes, loops)."""
    magic, version, codec, bits, e, s, l, resident = SFXT_HEADER.unpack_from(sfxt)
    need(magic == b"SFXT" and version == SFXT_VERSION, f"not SFXT version {SFXT_VERSION}")
    at = SFXT_HEADER.size
    effects = [EFFECT.unpack_from(sfxt, at + EFFECT.size * i) for i in range(e)]
    at += EFFECT.size * e
    samples = [SAMPLE.unpack_from(sfxt, at + SAMPLE.size * i) for i in range(s)]
    at += SAMPLE.size * s
    lengths = list(struct.unpack_from(f">{s}I", sfxt, at))
    at += pad(4 * s)
    loops = [LOOP.unpack_from(sfxt, at + LOOP.size * i) for i in range(l)]
    at += LOOP.size * l
    need(len(sfxt) == pad(at), "SFXT size", len(sfxt), at)
    head = {"codec": codec, "bits": bits, "effects": e, "samples": s, "loops": l, "resident": resident}
    return head, effects, samples, lengths, loops


# ---------------------------------------------------------------- SNDN / SFXB

# The name-keyed sample directory (n64-snd.md 3.1) of a game whose effect table
# is its own code: its sample names, every distinct sample once. A sample above
# HALF_ABOVE Hz (the 22,050 Hz class) is low-passed and stored at half rate
# (shift 1); any other keeps its rate.
SNDN_HEADER = struct.Struct(">4s5I8x")   # "SNDN", version, codec, bits, S, N
SNDN_VERSION = 1
NAME_ROW = struct.Struct(">12sHH")     # name (upper case, zero padded), sample, 0
NAMED_SAMPLE = struct.Struct(">IIHBBI")  # offset in SFXB, stored samples, source rate, rate shift, 0, source samples
HALF_ABOVE = OUTPUT_RATE * 3 // 2


def _sample_key(pcm, rate):
    return _sha(np.ascontiguousarray(pcm, "<i2").tobytes() + struct.pack("<I", rate))


def named(names, bits, cache=CACHE, workers=WORKERS):
    """{NAME: (int16 PCM, rate)} -> ({5: SNDN, 6: SFXB}, report). Identical
    (PCM, rate) pairs are one sample; names sorted."""
    frame_bytes(bits)
    keys, index = [], {}
    for name in sorted(names):
        pcm, rate = names[name]
        need(0 < len(name.encode("ascii")) <= 12 and name == name.upper(), "sample name: upper-case 8.3", name)
        need(0 < rate <= 0xFFFF, "sample rate", name, rate)
        key = _sample_key(pcm, rate)
        if key not in index:
            index[key] = len(keys)
            keys.append((np.asarray(pcm, np.int16), rate))
    need(len(keys) < NONE, "too many samples for 16-bit indices")
    shifts = [1 if rate > HALF_ABOVE else 0 for _, rate in keys]
    with ThreadPoolExecutor(workers) as pool:
        encoded = list(pool.map(lambda i: encode(half_rate(keys[i][0]) if shifts[i] else keys[i][0], bits, cache),
                                range(len(keys))))
    sfxb, rows = bytearray(), b""
    for (pcm, rate), shift, enc in zip(keys, shifts, encoded):
        rows += NAMED_SAMPLE.pack(len(sfxb), enc.samples, rate, shift, 0, len(pcm))
        sfxb += enc.blob()
    name_rows = b"".join(NAME_ROW.pack(name.encode("ascii"), index[_sample_key(*names[name])], 0)
                         for name in sorted(names))
    sndn = SNDN_HEADER.pack(b"SNDN", SNDN_VERSION, CODEC, bits, len(keys), len(names)) + name_rows + rows
    sndn += bytes(pad(len(sndn)) - len(sndn))
    sfxb = bytes(sfxb) if sfxb else bytes(16)
    report = {"codec": CODEC, "codec_name": "B64A", "bits": bits, "frame_bytes": frame_bytes(bits),
              "names": len(names), "samples": len(keys), "half_rate_samples": sum(shifts),
              "totals": {"sndn": len(sndn), "sfxb": len(sfxb), "sum": len(sndn) + len(sfxb)}}
    return {ID_SFXT: sndn, ID_SFXB: sfxb}, report


def read_sndn(sndn):
    """(header dict, [(name, sample)], [(offset, stored, rate, shift, source samples)])."""
    magic, version, codec, bits, s, n = SNDN_HEADER.unpack_from(sndn)
    need(magic == b"SNDN" and version == SNDN_VERSION, "not SNDN version 1")
    at = SNDN_HEADER.size
    names = [NAME_ROW.unpack_from(sndn, at + NAME_ROW.size * i) for i in range(n)]
    at += NAME_ROW.size * n
    samples = [NAMED_SAMPLE.unpack_from(sndn, at + NAMED_SAMPLE.size * i) for i in range(s)]
    need(len(sndn) == pad(at + NAMED_SAMPLE.size * s), "SNDN size")
    return {"codec": codec, "bits": bits, "samples": s, "names": n}, \
        [(row[0].rstrip(b"\0").decode("ascii"), row[1]) for row in names], \
        [(o, st, r, sh, src) for o, st, r, sh, _, src in samples]


def cook(extract_dir, bits=4, cache=CACHE, workers=WORKERS):
    """-> ({5: SFXT, 6: SFXB}, report) for a data extract."""
    extract = Extract(extract_dir)
    records, raws, unreferenced, orphans = source(extract)
    sections_, report, _ = build(records, raws, references(extract), bits, cache, workers)
    report["unreferenced_raw"] = unreferenced
    report["orphan_records"] = orphans
    return sections_, report


def sections(extract_dir, bits=4, cache=CACHE, workers=WORKERS):
    """{5: SFXT bytes, 6: SFXB bytes}; `cook` also returns the report."""
    return cook(extract_dir, bits, cache, workers)[0]


def _restab():
    spec = importlib.util.spec_from_file_location("restab", ROOT / "tools/restab/restab.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


# ---------------------------------------------------------------- quality

def snr_db(reference, test):
    x = np.asarray(reference, np.float64)
    e = x - np.asarray(test, np.float64)
    signal, noise = float(np.dot(x, x)), float(np.dot(e, e))
    return None if noise == 0 else 10 * np.log10(max(signal, 1e-12) / noise)


def segmental_snr_db(reference, test, rate):
    """Mean of per-segment SNR over 20 ms segments, segments whose reference
    RMS is below one 8-bit step (256) skipped, each clamped to [-10, 60] dB."""
    n = max(1, int(round(SEGMENT_SECONDS * rate)))
    count = len(reference) // n
    if not count:
        return None
    x = np.asarray(reference[:count * n], np.float64).reshape(count, n)
    e = x - np.asarray(test[:count * n], np.float64).reshape(count, n)
    signal, noise = (x * x).sum(axis=1), (e * e).sum(axis=1)
    live = signal / n >= SILENT_RMS ** 2
    if not live.any():
        return None
    seg = 10 * np.log10(signal[live] / np.maximum(noise[live], 1e-12))
    return float(np.clip(seg, *SEGMENT_CLAMP).mean())


def high_share(pcm, rate, cut=4000.0):
    """Share of the energy above `cut` Hz (DC excluded)."""
    spectrum = np.abs(np.fft.rfft(np.asarray(pcm, np.float64))) ** 2
    freq = np.fft.rfftfreq(len(pcm), 1.0 / rate)
    total = spectrum[1:].sum()
    return float(spectrum[freq > cut].sum() / total) if total else 0.0


def rms(pcm):
    x = np.asarray(pcm, np.float64)
    return float(np.sqrt(np.dot(x, x) / len(x))) if len(x) else 0.0


def dbfs(value):
    return 20 * np.log10(max(value, 1e-9) / 32768.0)


def _round(v, digits=2):
    return None if v is None else round(float(v), digits)


def write_quality(outdir, key, section):
    """Set one section of OUTDIR/quality.json and rewrite quality.txt from all sections."""
    outdir = Path(outdir)
    outdir.mkdir(parents=True, exist_ok=True)
    path = outdir / "quality.json"
    doc = json.loads(path.read_text()) if path.exists() else {}
    doc[key] = section
    path.write_text(json.dumps(doc, indent=2) + "\n")
    text = []
    for name in ("sfx", "music"):
        if name in doc:
            text += doc[name]["text"] + [""]
    (outdir / "quality.txt").write_text("\n".join(text))


PICK = 6
MIN_SAMPLES, MIN_RMS = 2048, 1000.0


def quality(extract_dir, outdir, cache=CACHE, workers=WORKERS):
    extract = Extract(extract_dir)
    records, raws, _, _ = source(extract)
    refs = references(extract)
    users = {}
    for r in records:
        if r.raw is not None:
            users.setdefault(r.raw, []).append(r)
    measures = {}
    for name, rs in users.items():
        pcm = raw_pcm(raws[name])
        rate = min(r.rate for r in rs)
        measures[name] = (rms(pcm), high_share(pcm, rate), len(pcm), rate)
    loud = sorted(users, key=lambda n: (-measures[n][0], n))[:PICK]
    pool = [n for n in users if n not in loud and measures[n][2] >= MIN_SAMPLES and measures[n][0] >= MIN_RMS]
    sibilant = sorted(pool, key=lambda n: (-measures[n][1], n))[:PICK]
    picked = [(n, "loudest RMS") for n in loud] + [(n, "most energy above 4 kHz") for n in sibilant]

    wavdir = Path(outdir) / "sfx"
    wavdir.mkdir(parents=True, exist_ok=True)
    rows = {n: {"raw": n, "why": why, "ids": [r.id for r in users[n]], "rate": measures[n][3],
                "samples": measures[n][2], "rms_dbfs": _round(dbfs(measures[n][0])),
                "share_above_4khz": _round(measures[n][1], 3), "results": {}} for n, why in picked}
    for n, _ in picked:
        (wavdir / f"{n.lower()}_source.wav").write_bytes(wav_bytes(raw_pcm(raws[n]), measures[n][3]))
    configs = {}
    for bits in BITS:
        label = f"b{bits}"
        _, report, stored = build(records, raws, refs, bits, cache, workers)
        configs[label] = {"codec": CODEC, "codec_name": "B64A", "bits": bits, **report["totals"],
                          "resident_count": report["resident"]["count"],
                          "resident_bytes": report["resident"]["bytes"]}
        for n, _ in picked:
            s = stored[n]
            source_pcm = raw_pcm(raws[n])
            out = decode(s.encoded, bits, cache)[:len(source_pcm)]
            rows[n]["results"][label] = {"snr_db": _round(snr_db(source_pcm, out)),
                                         "segsnr_db": _round(segmental_snr_db(source_pcm, out, s.rate))}
            (wavdir / f"{n.lower()}_{label}.wav").write_bytes(wav_bytes(out, s.rate))
    means = {}
    for label in configs:
        values = [rows[n]["results"][label] for n, _ in picked]
        means[label] = {k: _round(np.mean([v[k] for v in values if v[k] is not None]))
                        for k in ("snr_db", "segsnr_db")}
    text = ["Effects (B64A): SNR / segmental SNR (dB) of the decoded sample against the source PCM "
            "((b - 128) << 8), 20 ms segments, silent (< 256 RMS) segments skipped, segments clamped "
            "to [-10, 60] dB. b4/b3 = residual bits.",
            f"Picked: the {PICK} loudest (RMS) referenced samples and the {PICK} with the largest energy "
            f"share above 4 kHz among the others with >= {MIN_SAMPLES} samples and RMS >= {MIN_RMS:.0f}.",
            "",
            f"{'sample':10} {'rate':>5} {'dBFS':>6} {'>4k':>5}  " + "  ".join(f"{c:>11}" for c in configs)]
    for n, _ in picked:
        row = rows[n]
        cells = [f"{row['results'][label]['snr_db']:5.1f}/{row['results'][label]['segsnr_db']:5.1f}"
                 for label in configs]
        text.append(f"{n:10} {row['rate']:5d} {row['rms_dbfs']:6.1f} {row['share_above_4khz']:5.2f}  "
                    + "  ".join(f"{c:>11}" for c in cells))
    text.append(f"{'mean':30}  " + "  ".join(f"{means[l]['snr_db']:5.1f}/{means[l]['segsnr_db']:5.1f}"
                                            .rjust(11) for l in configs))
    text += ["", "Effects totals (SFXT + SFXB against the 15 MiB row, 15,728,640 B):"]
    for label, c in configs.items():
        text.append(f"  B64A {c['bits']}-bit: SFXT {c['sfxt']:,} + SFXB {c['sfxb']:,} = "
                    f"{c['sum']:,} B ({100 * c['share']:.1f} %); resident {c['resident_count']} samples, "
                    f"{c['resident_bytes']:,} B")
    section = {"definitions": {"snr": "10 log10(sum x^2 / sum (x - y)^2) over the whole sample",
                               "segsnr": "mean per-segment SNR, 20 ms, skip reference RMS < 256, clamp [-10, 60] dB",
                               "source": "RAW bytes as (b - 128) << 8 at the record's rate (lowest of its records)"},
               "configs": configs, "rows": [rows[n] for n, _ in picked], "means": means, "text": text}
    write_quality(outdir, "sfx", section)
    return section


# ---------------------------------------------------------------- CLI

def _over(totals):
    return " OVER BUDGET" if totals["sum"] > totals["budget"] else ""


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--data", default=DEFAULT_DATA)
    ap.add_argument("--bits", type=int, choices=BITS, default=4)
    ap.add_argument("--pack", type=Path, help="write a sound-only pack (restab) here")
    ap.add_argument("--music", action="store_true", help="add MUSD/MUSB (n64_music) to --pack")
    ap.add_argument("--midi", action="store_true", help="add MIDD/MIDB (n64_midi: SOUNDS.RFF's songs) to --pack")
    ap.add_argument("--midi-song", action="append", default=[], metavar="NAME=SMF",
                    help="with --midi: one more song from a file (a test song, test/run/midi.sh)")
    ap.add_argument("--music-bits", type=int, choices=BITS, help="default: n64_music.DEFAULT_BITS")
    ap.add_argument("--music-rate", type=int, help="Hz (default: n64_music.DEFAULT_RATES by music bits)")
    ap.add_argument("--report", type=Path)
    ap.add_argument("--cache", type=Path, default=CACHE)
    ap.add_argument("--workers", type=int, default=WORKERS)
    ap.add_argument("--quality", type=Path, metavar="OUTDIR", help="measure effect quality instead of cooking")
    ns = ap.parse_args(argv)
    if (ns.music or ns.midi) and not ns.pack:
        ap.error("--music and --midi need --pack")
    if not ns.music and (ns.music_bits or ns.music_rate):
        ap.error("--music-bits/--music-rate need --music")
    if ns.quality:
        section = quality(ns.data, ns.quality, ns.cache, ns.workers)
        print("\n".join(section["text"]))
        return 0
    parts, report = cook(ns.data, ns.bits, ns.cache, ns.workers)
    out = {"sfx": report}
    if ns.music:
        from . import n64_music
        music_bits = ns.music_bits or n64_music.DEFAULT_BITS
        music_rate = ns.music_rate or n64_music.DEFAULT_RATES[music_bits]
        music, music_report = n64_music.cook(ns.data, music_bits, music_rate, ns.cache, ns.workers)
        parts.update(music)
        out["music"] = music_report
    if ns.midi:
        from . import n64_midi
        from .blood.source import Extract
        songs = n64_midi.blood_songs(Extract(ns.data))
        for spec in ns.midi_song:
            name, path = spec.split("=", 1)
            songs[name] = Path(path).read_bytes()
        midi, out["midi"] = n64_midi.sections(songs, cache=ns.cache)
        parts.update(midi)
    if ns.pack:
        restab = _restab()
        table, pack = restab.build(parts.items())
        restab.parse(table)
        ns.pack.parent.mkdir(parents=True, exist_ok=True)
        ns.pack.write_bytes(pack)
        out["pack"] = {"path": str(ns.pack), "bytes": len(pack), "table_bytes": len(table),
                       "sections": {str(k): len(v) for k, v in sorted(parts.items())}}
    if ns.report:
        ns.report.parent.mkdir(parents=True, exist_ok=True)
        ns.report.write_text(json.dumps(out, indent=2) + "\n")
    t, r = report["totals"], report["resident"]
    print(f"n64_snd: B64A {ns.bits}-bit: {report['effects']} effects "
          f"({len(report['dangling'])} dangling), {report['samples']} samples, {report['loops']} loops; "
          f"SFXT {t['sfxt']:,} B + SFXB {t['sfxb']:,} B = {t['sum']:,} B = {100 * t['share']:.1f} % of "
          f"{t['budget']:,}{_over(t)}; resident {r['count']} samples {r['bytes']:,} B")
    if ns.music:
        mr = out["music"]
        m = mr["totals"]
        print(f"n64_music: B64A {mr['bits']}-bit {mr['rate']} Hz: MUSD {m['musd']:,} B + "
              f"MUSB {m['musb']:,} B = {m['sum']:,} B = {100 * m['share']:.1f} % of {m['budget']:,}{_over(m)}")
    if ns.pack:
        print(f"pack: {ns.pack} {out['pack']['bytes']:,} B, sections {out['pack']['sections']}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
