# SPDX-License-Identifier: MIT
"""MIDI music cook (architecture D31): pack sections 26 (MIDD: the song
directory, the song records and their Standard MIDI Files) and 27 (MIDB:
the instrument bank's samples), docs/formats/n64-midi.md.

    python3 -m tools.cook.n64_midi --data DIR [--soundfont SF2] [--report JSON]
    python3 -m tools.cook.n64_midi --data DIR --extract DIR

Instruments come from FluidR3_GM (Frank Wen, MIT licence; the Debian package
fluid-soundfont-gm 3.1-6, fetched and checked by SHA-256 by
tools/cook/soundfont.py; see docs/formats/n64-midi.md 1). For each song the
cook finds the presets and
zones its notes play (General MIDI: melodic channels use bank 0, channel 10
the drum kit of its program in bank 128, else kit 0), keeps one zone per
key (the velocity layer most of the song's notes hit; right samples of
stereo pairs are left out, left ones play centred), at most K samples per
melodic preset (the keys of a dropped sample go to the kept sample whose
root is nearest), and resamples each sample with a windowed sinc to the
lowest rate at which the song's lowest note still plays at step 1 on the
11,025 Hz output (capped by the level's rate). A looped sample keeps at
most A seconds before its loop: a longer attack gets a new loop of whole
periods of its root pitch at A seconds, chosen for the smallest seam error
and crossfaded; a loop is resampled to whole frames, so the stored rate is
adjusted to keep the pitch exact. An unlooped sample keeps at most U
seconds, faded over its last 10 ms. A song takes the first level of
LEVELS whose RAM set (song record, stripped SMF, samples) fits the song row
(SONG_ROW_BYTES, architecture 4.1); a sample is stored once per (sample,
level, rate).

The SMF is stripped of what the engine does not read (aftertouch, system
exclusive, meta events other than tempo and end of track, controllers other
than 6, 7, 10, 11, 38, 64, 100, 101, 120, 121, 123); delta times are kept.
With `extended` (Duke Nukem 3D's songs, sections(..., extended=True)) the
extended controllers of docs/specs/duke-data.md 9.3 are resolved here for
the General MIDI device: a track that 110/111 excludes keeps only its tempo
events; on a track holding a 112 the 112s become its program changes (its
own are dropped), likewise 113 for controller 7. The loop controllers
116-119 are not rendered (the song repeats from its start at its end).
Without it (Blood, Shadow Warrior) controllers 110-119 are dropped like any
other the engine does not read.
"""
import argparse
import json
import math
import struct
from collections import Counter, defaultdict
from pathlib import Path

import numpy as np

from . import n64_snd, sf2, smf, soundfont
from .strict import need

ID_MIDD, ID_MIDB = 26, 27
OUTPUT_RATE = 11025
SONG_ROW_BYTES = 64 * 1024          # architecture 4.1: the song row, carved from the tile row
BITS = 4
FRAME_BYTES = 9
MIDD_HEADER = struct.Struct(">4s7I")         # "MIDD", version, codec, bits, songs, buffer bytes, rate, 0
SONG_ENTRY = struct.Struct(">12sIIIHHI")     # name, blob offset, blob bytes, load bytes, samples, 0, 0
MIDS_HEADER = struct.Struct(">4sHHHHIIHH8x")  # "MIDS", version, programs, regions, samples, SMF offset, SMF bytes,
#                                               tracks, division
TRACK = struct.Struct(">II")                 # a track's events: offset from the record's start, bytes
PROGRAM = struct.Struct(">BBHHH")            # kind (0 melodic, 1 kit), program, first region, regions, 0
REGION = struct.Struct(">BBBBhBbHBB6H")     # keys lo hi, sample, root, tune, scale, pan, attenuation, class, flags,
#                                              delay attack hold decay (ms), sustain (cB), release (ms)
SAMPLE = struct.Struct(">IIIIhhI")           # MIDB offset, buffer offset, samples, loop start, h1, h2, rate Q8
NO_LOOP = 0xFFFFFFFF
VERSION = 1
# (rate cap Hz, attack before the loop s, unlooped length s, samples per melodic preset)
LEVELS = ((11025, 0.30, 0.50, 6), (11025, 0.20, 0.35, 4), (8000, 0.15, 0.30, 3), (6000, 0.10, 0.25, 2),
          (5000, 0.07, 0.20, 2), (4000, 0.05, 0.15, 1), (3000, 0.04, 0.12, 1))
STEP_LIMIT = 5.9           # the mixer's steps stay below 6 (engine/snd/sndint.h STEP_MAX)
MIN_LOOP_OUT = 128         # stored loop at least this many samples (fewer ops per mix)
BEND_MARGIN = 200          # cents of pitch bend the rate allows for on a channel that bends
KEPT_CC = {6, 7, 10, 11, 38, 64, 100, 101, 120, 121, 123}


# ---------------------------------------------------------------- songs

GM_DEVICES = (0, 127)        # duke-data.md 9.3: General MIDI is device 0, 127 every device


def track_plays(events):
    """duke-data.md 9.3 track selection, from the track's events in order:
    a 110 naming General MIDI (0 or 127) includes the track; a first 110
    naming another device excludes it unless such an include follows; a 111
    naming General MIDI excludes it; a track with neither plays."""
    first110, include, exclude = None, False, False
    for e in events:
        if e.status >> 4 != 0xB or e.status >= 0xF0:
            continue
        if e.data[0] == 110:
            first110 = e.data[1] if first110 is None else first110
            include |= e.data[1] in GM_DEVICES
        elif e.data[0] == 111 and e.data[1] in GM_DEVICES:
            exclude = True
    return not exclude and (include or first110 is None)


def strip_smf(song, extended=False):
    """The song re-written with the events the engine reads only (module
    docstring), delta times kept, running status used; a track excluded by
    110/111 (`extended`) keeps its tempo events only."""
    out = bytearray(struct.pack(">4sIHHH", b"MThd", 6, song.format, song.ntracks, song.division))
    by_track = defaultdict(list)
    for e in song.events:
        by_track[e.track].append(e)
    for t in range(song.ntracks):
        body, last, running = bytearray(), 0, 0
        events = sorted(by_track[t], key=lambda e: e.order)
        plays = track_plays(events) if extended else True
        cc = {e.data[0] for e in events if e.status >> 4 == 0xB and e.status < 0xF0} if extended else set()
        for e in events:
            kind, status, data = e.status >> 4, e.status, e.data
            if e.status == 0xFF:
                if e.data[0] != 0x51:
                    continue
                ev = b"\xff\x51\x03" + e.data[1:4]
                running = 0
            else:
                if not plays or e.status >= 0xF0 or kind in (0xA, 0xD):
                    continue
                if kind == 0xC and 112 in cc or kind == 0xB and data[0] == 7 and 113 in cc:
                    continue
                if kind == 0xB and data[0] == 112 and extended:
                    status, data = 0xC0 | (e.status & 15), data[1:2]
                elif kind == 0xB and data[0] == 113 and extended:
                    data = bytes([7, data[1]])
                elif kind == 0xB and data[0] not in KEPT_CC:
                    continue
                ev = (b"" if status == running else bytes([status])) + data
                running = status
            body += _vlq(e.tick - last) + ev
            last = e.tick
        body += _vlq(song.track_end[t] - last) + b"\xff\x2f\x00"
        out += struct.pack(">4sI", b"MTrk", len(body)) + body
    return bytes(out)


def _vlq(n):
    out = [n & 0x7F]
    n >>= 7
    while n:
        out.append(0x80 | (n & 0x7F))
        n >>= 7
    return bytes(reversed(out))


def preset_of(font, channel, program):
    if channel == 9:
        return (128, program) if font.has(128, program) else (128, 0)
    return (0, program) if font.has(0, program) else (0, 0)


def bending_channels(song):
    return {e.status & 15 for e in song.events if e.status >> 4 == 0xE and e.status < 0xF0}


class Region:
    """A kept zone: the SF2 region and the keys it plays in this song."""

    def __init__(self, src, keys):
        self.src, self.keys = src, keys

    @property
    def root(self):
        r = self.src.value(sf2.ROOT_KEY)
        return self.src.sample.pitch if r < 0 else r

    def tune(self):
        v = self.src.value
        return v(sf2.COARSE_TUNE) * 100 + v(sf2.FINE_TUNE) + self.src.sample.correction

    def cents(self, key):
        """Pitch of `key` against the sample's recorded pitch, in cents."""
        return (key - self.root) * self.src.value(sf2.SCALE_TUNING) + self.tune()


def song_plan(font, song, k_max, cache):
    """{(kind, program): [Region]} for one song: one zone per used key, at
    most k_max samples per melodic preset; drum kits keep the zones of
    their used keys."""
    hits = defaultdict(Counter)       # (kind, program, preset) -> Counter((key, zone index))
    for _, ch, key, vel, prog, _ in song.notes():
        preset = preset_of(font, ch, prog)
        regs = cache.setdefault(preset, font.regions(*preset))
        zone = next((i for i, r in enumerate(regs) if r.keys[0] <= key <= r.keys[1] and r.vels[0] <= vel <= r.vels[1]
                     and not r.sample.kind & sf2.RIGHT), None)
        if zone is not None:
            hits[(int(ch == 9), prog, preset)][(key, zone)] += 1
    plan = {}
    for (kind, prog, preset), counter in sorted(hits.items()):
        regs = cache[preset]
        per_key = {}
        for (key, zone), n in counter.items():
            best = per_key.get(key)
            if best is None or n > best[1]:
                per_key[key] = (zone, n)
        if kind:
            zones = defaultdict(list)
            for key, (zone, _) in per_key.items():
                zones[zone].append(key)
            plan[(kind, prog)] = [Region(regs[z], sorted(keys)) for z, keys in sorted(zones.items())]
            continue
        weight = Counter()
        for key, (zone, n) in per_key.items():
            weight[regs[zone].sample.index] += counter[(key, zone)]
        keep = {s for s, _ in weight.most_common(k_max)}
        zones = defaultdict(list)
        for key, (zone, _) in per_key.items():
            if regs[zone].sample.index not in keep:
                cands = [(abs(Region(r, []).root - key), i) for i, r in enumerate(regs)
                         if r.sample.index in keep and not r.sample.kind & sf2.RIGHT]
                zone = min(cands)[1]
            zones[zone].append(key)
        plan[(kind, prog)] = [Region(regs[z], sorted(keys)) for z, keys in sorted(zones.items())]
    return plan


def key_ranges(kind, regions):
    """[(lo, hi, region)]: drum zones cover their used keys only (adjacent
    keys of one zone joined); melodic ones split 0..127 between used keys
    at the midpoints."""
    if kind:
        out = []
        for k, r in sorted((k, r) for r in regions for k in r.keys):
            if out and out[-1][2] is r and out[-1][1] + 1 == k:
                out[-1] = (out[-1][0], k, r)
            else:
                out.append((k, k, r))
        return out
    owner = sorted((k, r) for r in regions for k in r.keys)
    out = []
    for i, (k, r) in enumerate(owner):
        lo = 0 if i == 0 else (owner[i - 1][0] + k) // 2 + 1
        hi = 127 if i == len(owner) - 1 else (k + owner[i + 1][0]) // 2
        if out and out[-1][2] is r and out[-1][1] + 1 == lo:
            out[-1] = (out[-1][0], hi, r)
        else:
            out.append((lo, hi, r))
    return out


# ---------------------------------------------------------------- samples

def _sinc_resample(x, positions, ratio):
    """x (float) at fractional `positions` with a Kaiser-windowed sinc low-
    passed below min(1, ratio) of the source Nyquist rate."""
    scale = min(1.0, ratio)
    fc = 0.5 * scale * 0.92
    half = int(math.ceil(12 / scale))
    base = np.floor(positions).astype(np.int64)
    out = np.zeros(len(positions))
    xp = np.concatenate([np.zeros(half + 1), x, np.zeros(half + 1)])
    for j in range(-half + 1, half + 1):
        idx = base + j
        d = positions - idx
        w = 2 * fc * np.sinc(2 * fc * d) * np.kaiser(2 * half + 1, 8.0)[np.clip(np.round(d + half).astype(int), 0,
                                                                                2 * half)]
        out += w * xp[np.clip(idx + half + 1, 0, len(xp) - 1)]
    return out


def make_loop(x, start, attack_max, root, rate):
    """(loop start, loop length) of a new loop of whole periods of `root`
    at about attack_max seconds, inside x, best seam, or None."""
    f0 = 440.0 * 2 ** ((root - 69) / 12)
    period = rate / f0
    m = max(1, round(0.04 * rate / period))
    length0 = period * m
    s0 = start + int(attack_max * rate)
    win = int(min(max(period, 16), 128))
    best = None
    for length in range(max(8, int(length0) - 2), int(length0) + 3):
        for s in range(max(start + win, s0 - int(period // 2)), s0 + int(period // 2) + 1):
            if s + length > len(x):
                break
            a, b = x[s + length - win:s + length], x[s - win:s]
            cost = float(np.sum((a - b) ** 2)) / (1e-9 + float(np.sum(b * b)) + float(np.sum(a * a)))
            if best is None or cost < best[0]:
                best = (cost, s, length)
    if best is None:
        return None
    return best[1], best[2]


def build_sample(font, region, level, rate_hz):
    """(pcm int16, loop start or None, rate Q8): one stored sample."""
    rate_cap, attack_max, unlooped_max, _ = level
    start, end, ls, le = font.span(region)
    src = region.sample.rate
    x = font.pool[start:end].astype(np.float64)
    mode = region.value(sf2.SAMPLE_MODES) & 3
    looped = mode in (1, 3) and start <= ls < le <= end and le - ls >= 8
    if looped:
        ls, le = ls - start, le - start
        root = region.value(sf2.ROOT_KEY)
        root = region.sample.pitch if root < 0 else root
        if ls > attack_max * src:
            made = make_loop(x, 0, attack_max, root, src)
            if made:
                ls, length = made
                fade = min(length // 2, 64)
                w = np.linspace(0, 1, fade, endpoint=False)
                seg = x[ls + length - fade:ls + length].copy()
                x[ls + length - fade:ls + length] = seg * (1 - w) + x[ls - fade:ls] * w
                le = ls + length
        length = le - ls
        ratio0 = rate_hz / src
        k = max(1, math.ceil(MIN_LOOP_OUT / (length * ratio0)))
        loop_out = max(16, int(round(k * length * ratio0 / 16)) * 16)
        ratio = loop_out / (k * length)
        attack_out = int(math.ceil(ls * ratio / 16)) * 16
        body = x[ls:le]
        reps = k + 4 + int(math.ceil(40 / max(1, length * ratio)))
        ext = np.concatenate([x[:ls], np.tile(body, reps)])
        pos = ls + (np.arange(attack_out + loop_out) - attack_out) / ratio
        y = _sinc_resample(ext, pos, ratio)
        return np.clip(np.round(y), -32768, 32767).astype(np.int16), attack_out, int(round(src * ratio * 256))
    keep = min(end - start, int(unlooped_max * src))
    x = x[:keep]
    if keep < end - start:
        fade = min(keep, int(0.01 * src))
        x[keep - fade:] *= np.linspace(1, 0, fade)
    ratio = rate_hz / src
    n = max(1, int(math.ceil(keep * ratio)))
    y = _sinc_resample(x, np.arange(n) / ratio, ratio)
    return np.clip(np.round(y), -32768, 32767).astype(np.int16), None, int(round(rate_hz * 256))


def target_rate(region, uses, level, bend):
    """Stored rate in Hz: the lowest used note at step 1 (no output
    bandwidth lost on it), at most the source rate and the level's cap,
    and the highest used note below STEP_LIMIT."""
    src = region.sample.rate
    lo = min(uses) - bend
    hi = max(uses) + bend
    rate = min(float(src), float(level[0]), OUTPUT_RATE / 2 ** (lo / 1200))
    rate = min(rate, STEP_LIMIT * OUTPUT_RATE / 2 ** (hi / 1200))
    # down to a quarter-semitone grid, so songs share a sample more often
    return max(OUTPUT_RATE * 2 ** (math.floor(48 * math.log2(rate / OUTPUT_RATE)) / 48), 500.0)


# ---------------------------------------------------------------- the cook

class Cook:
    def __init__(self, font, cache=n64_snd.CACHE, extended=False):
        self.font, self.cache, self.zones, self.extended = font, cache, {}, extended
        self.samples = {}       # (sample index, zone key, level index, rate) -> (frames, samples, loop, h1, h2, q8)

    def song_layout(self, name, song, level_index):
        level = LEVELS[level_index]
        plan = song_plan(self.font, song, level[3], self.zones)
        uses = defaultdict(list)          # id(region src) -> cents of each key it plays
        srcs = {}
        for regions in plan.values():
            for r in regions:
                key = (r.src.sample.index, id(r.src))
                srcs[key] = r
                uses[key] += [r.cents(k) for k in r.keys]
        return plan, srcs, uses

    def stored(self, region, uses, level_index, bend):
        level = LEVELS[level_index]
        rate = target_rate(region.src, uses, level, bend)
        span = self.font.span(region.src)
        key = (span, region.src.value(sf2.SAMPLE_MODES) & 3, region.root, level_index, round(rate, 1))
        if key not in self.samples:
            pcm, loop, q8 = build_sample(self.font, region.src, level, rate)
            enc = n64_snd.encode(pcm, BITS, self.cache)
            h1 = h2 = 0
            if loop:
                dec = n64_snd.decode(enc, BITS, self.cache)
                h1, h2 = int(dec[loop - 1]), int(dec[loop - 2])
            self.samples[key] = (enc, loop, h1, h2, q8, pcm)
        return key

    def song(self, name, data):
        """(record bytes, [sample keys], load bytes, level index, report row)."""
        # the instruments and notes are those the stripped file plays (the
        # General MIDI tracks, 112's programs)
        stripped = strip_smf(smf.Song(data, name), self.extended)
        song = smf.Song(stripped, name + " (stripped)")
        for li in range(len(LEVELS)):
            plan, srcs, uses = self.song_layout(name, song, li)
            bend = BEND_MARGIN if bending_channels(song) else 0
            keys, local = [], {}
            for key, r in srcs.items():
                sk = self.stored(r, uses[key], li, bend)
                if sk not in local:
                    local[sk] = len(keys)
                    keys.append(sk)
            programs, regions = [], []
            for (kind, prog), regs in sorted(plan.items()):
                ranges = key_ranges(kind, regs)
                programs.append(PROGRAM.pack(kind, prog, len(regions), len(ranges), 0))
                for lo, hi, r in ranges:
                    regions.append(self.region_bytes(lo, hi, r, local[self.stored(r, uses[(r.src.sample.index,
                                                                                            id(r.src))], li, bend)]))
            need(len(keys) < 256 and len(regions) < 65536, "song has too many samples or regions", name)
            head = (MIDS_HEADER.size + PROGRAM.size * len(programs) + REGION.size * len(regions) +
                    SAMPLE.size * len(keys) + TRACK.size * song.ntracks)
            smf_off = _pad(head)
            blob_bytes = _pad(smf_off + len(stripped))
            at, offsets = blob_bytes, []
            for k in keys:
                offsets.append(at)
                at += _pad(len(self.samples[k][0].frames))
            if at <= SONG_ROW_BYTES or li == len(LEVELS) - 1:
                break
        need(at <= SONG_ROW_BYTES, f"song {name} needs {at} bytes of the {SONG_ROW_BYTES}-byte song row at every level")
        sample_rows = []
        for k, off in zip(keys, offsets):
            enc, loop, h1, h2, q8, _ = self.samples[k]
            sample_rows.append((k, off, enc.samples, NO_LOOP if loop is None else loop, h1, h2, q8))
        need(song.ntracks <= 32, "song has more than 32 tracks", name)
        tracks, pos = b"", 14
        while len(tracks) < TRACK.size * song.ntracks:
            size = struct.unpack_from(">I", stripped, pos + 4)[0]
            tracks += TRACK.pack(smf_off + pos + 8, size)
            pos += 8 + size
        head = (MIDS_HEADER.pack(b"MIDS", VERSION, len(programs), len(regions), len(keys), smf_off, len(stripped),
                                 song.ntracks, song.division) + b"".join(programs) + b"".join(regions))
        report = {"name": name, "level": li, "programs": len(programs), "regions": len(regions), "samples": len(keys),
                  "smf_bytes": len(data), "smf_stripped": len(stripped), "load_bytes": at,
                  "seconds": round(song.seconds()(song.end_tick()), 3), "notes": len(song.notes())}
        return head, sample_rows, tracks, smf_off, stripped, blob_bytes, at, report

    def region_bytes(self, lo, hi, r, sample):
        v = r.src.value

        def ms(tc):
            return min(65535, int(round(1000 * 2 ** (v(tc) / 1200))))
        pan = max(-64, min(63, int(round(v(sf2.PAN) * 64 / 500))))
        if r.src.sample.kind & sf2.LEFT:
            pan = 0
        flags = 1 if (v(sf2.SAMPLE_MODES) & 3) in (1, 3) else 0
        scale = max(0, min(255, v(sf2.SCALE_TUNING)))
        return REGION.pack(lo, hi, sample, r.root, int(r.tune()), scale, pan, max(0, min(1440, v(sf2.ATTENUATION))),
                           max(0, min(255, v(sf2.EXCLUSIVE_CLASS))), flags, ms(sf2.DELAY_VOL), ms(sf2.ATTACK_VOL),
                           ms(sf2.HOLD_VOL), ms(sf2.DECAY_VOL), max(0, min(1440, v(sf2.SUSTAIN_VOL))),
                           ms(sf2.RELEASE_VOL))


def _pad(n):
    return (n + 15) & ~15


def song_name(name):
    """Directory key: upper case, a trailing .MID removed, at most 12 bytes."""
    n = name.upper()
    if n.endswith(".MID"):
        n = n[:-4]
    need(0 < len(n) <= 12 and all(0x21 <= ord(c) < 0x7F for c in n), "song name", name)
    return n


def build(songs, font, cache=n64_snd.CACHE, extended=False):
    """{name: SMF bytes} -> ({26: MIDD, 27: MIDB}, report)."""
    cook = Cook(font, cache, extended)
    rows, names = [], sorted({song_name(n): n for n in songs}.items())
    need(len(names) == len(songs), "two songs with one directory name")
    for key, name in names:
        rows.append((key,) + cook.song(name, songs[name]))
    midb, sample_at = bytearray(), {}
    for row in rows:
        for k, *_ in row[2]:
            if k not in sample_at:
                sample_at[k] = len(midb)
                midb += cook.samples[k][0].blob()
    entries, blobs, report_rows, buffer = b"", bytearray(), [], 0
    first = MIDD_HEADER.size + SONG_ENTRY.size * len(rows)
    first += (-first) & 15
    for key, head, sample_rows, tracks, smf_off, stripped, blob_bytes, load, rep in rows:
        table = b"".join(SAMPLE.pack(sample_at[k], off, n, loop, h1, h2, q8) for k, off, n, loop, h1, h2, q8 in sample_rows)
        blob = head + table + tracks
        blob += bytes(smf_off - len(blob)) + stripped
        blob += bytes(blob_bytes - len(blob))
        offset = first + len(blobs)
        blobs += blob
        entries += SONG_ENTRY.pack(key.encode(), offset, blob_bytes, load, len(sample_rows), 0, 0)
        buffer = max(buffer, load)
        report_rows.append(rep)
    midd = MIDD_HEADER.pack(b"MIDD", VERSION, n64_snd.CODEC, BITS, len(rows), buffer, OUTPUT_RATE, 0) + entries
    midd += bytes(first - len(midd)) + blobs
    need(_pad(MIDD_HEADER.size + SONG_ENTRY.size * len(rows)) <= buffer, "song directory larger than the song row")
    report = {"songs": report_rows, "samples": len(sample_at), "midd": len(midd), "midb": len(midb),
              "bank_bytes": sum(_pad(len(cook.samples[k][0].frames)) for k in sample_at),
              "buffer": buffer, "song_row": SONG_ROW_BYTES}
    return {ID_MIDD: bytes(midd), ID_MIDB: bytes(midb)}, report


def blood_songs(extract):
    """Blood: the MID resources of SOUNDS.RFF by name (src-sound.md 5)."""
    if not extract.has("SOUNDS.RFF"):
        return {}
    archive = extract.rff("SOUNDS.RFF")
    return {e.name: archive.body(e) for e in archive.of_type("MID")}


def sections(songs, sf2_path=None, cache=n64_snd.CACHE, extended=False):
    """{26: MIDD, 27: MIDB} and the report; {} and None without songs.
    sf2_path: the soundfont (default: tools/cook/soundfont.py's, fetched
    when absent); extended: the songs' extended controllers (module
    docstring; Duke Nukem 3D)."""
    if not songs:
        return {}, None
    font = sf2.SoundFont(soundfont.path(sf2_path).read_bytes(), soundfont.NAME)
    return build(songs, font, cache, extended)


def main(argv=None):
    from .blood.source import Extract
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--data", required=True, help="Blood data extract (SOUNDS.RFF)")
    ap.add_argument("--soundfont")
    ap.add_argument("--report")
    ap.add_argument("--extract", type=Path, help="write the data's songs as NAME.MID here instead of cooking")
    ns = ap.parse_args(argv)
    songs = blood_songs(Extract(ns.data))
    if ns.extract:
        ns.extract.mkdir(parents=True, exist_ok=True)
        for name, data in songs.items():
            (ns.extract / f"{name}.MID").write_bytes(data)
        return 0
    parts, report = sections(songs, ns.soundfont)
    text = json.dumps(report, indent=1)
    if ns.report:
        Path(ns.report).write_text(text + "\n")
    print(text)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
