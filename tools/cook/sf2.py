# SPDX-License-Identifier: MIT
"""SoundFont 2.01 reader (the public SoundFont 2.01 Technical Specification,
E-mu/Creative 1998): the RIFF 'sfbk' form, its 16-bit sample pool and the
preset, instrument and sample hydra. `regions(bank, program)` resolves a
preset into the instrument zones it plays, with the preset level's
generators added to the instrument level's as section 9.4 of the
specification says. Used by tools/cook/n64_midi.py.
"""
import struct
from dataclasses import dataclass, field

import numpy as np

from .strict import need

# Generator numbers (specification section 8.1.2).
START, END, STARTLOOP, ENDLOOP, START_COARSE = 0, 1, 2, 3, 4
END_COARSE, PAN = 12, 17
DELAY_VOL, ATTACK_VOL, HOLD_VOL, DECAY_VOL, SUSTAIN_VOL, RELEASE_VOL = 33, 34, 35, 36, 37, 38
INSTRUMENT, KEY_RANGE, VEL_RANGE, STARTLOOP_COARSE = 41, 43, 44, 45
ATTENUATION, ENDLOOP_COARSE, COARSE_TUNE, FINE_TUNE, SAMPLE_ID, SAMPLE_MODES = 48, 50, 51, 52, 53, 54
SCALE_TUNING, EXCLUSIVE_CLASS, ROOT_KEY = 56, 57, 58
RANGES = (KEY_RANGE, VEL_RANGE)
# Generators the preset level may not carry (section 8.1.3: "instrument
# level only"); a preset generator of these is ignored.
INSTRUMENT_ONLY = {START, END, STARTLOOP, ENDLOOP, START_COARSE, END_COARSE, STARTLOOP_COARSE, ENDLOOP_COARSE,
                   46, 47, SAMPLE_MODES, EXCLUSIVE_CLASS, ROOT_KEY}
DEFAULTS = {DELAY_VOL: -12000, ATTACK_VOL: -12000, HOLD_VOL: -12000, DECAY_VOL: -12000, SUSTAIN_VOL: 0,
            RELEASE_VOL: -12000, SCALE_TUNING: 100, ROOT_KEY: -1, 8: 13500}
SIGNED = {START, END, STARTLOOP, ENDLOOP, START_COARSE, END_COARSE, STARTLOOP_COARSE, ENDLOOP_COARSE, PAN,
          COARSE_TUNE, FINE_TUNE, DELAY_VOL, ATTACK_VOL, HOLD_VOL, DECAY_VOL, RELEASE_VOL, 39, 40}
MONO, RIGHT, LEFT, LINKED, ROM = 1, 2, 4, 8, 0x8000


@dataclass(frozen=True)
class Sample:
    index: int
    name: str
    start: int
    end: int
    loop_start: int
    loop_end: int
    rate: int
    pitch: int        # original MIDI key
    correction: int   # cents
    link: int
    kind: int


@dataclass
class Region:
    """One instrument zone as a preset plays it: key and velocity ranges
    (both levels intersected) and the summed generator values."""
    keys: tuple
    vels: tuple
    sample: Sample
    gen: dict = field(default_factory=dict)

    def value(self, number):
        return self.gen.get(number, DEFAULTS.get(number, 0))


def _chunks(data, start, end, label):
    out = []
    pos = start
    while pos < end:
        need(pos + 8 <= end, f"{label}: truncated chunk header", pos)
        ident, size = struct.unpack_from("<4sI", data, pos)
        need(pos + 8 + size <= end, f"{label}: chunk past its parent", ident, size)
        out.append((ident, pos + 8, size))
        pos += 8 + size + (size & 1)
    return out


def _records(body, size, fmt):
    rec = struct.Struct(fmt)
    need(len(body) % rec.size == 0 and len(body) >= rec.size, "hydra chunk is not whole records", size)
    return [rec.unpack_from(body, i) for i in range(0, len(body), rec.size)]


def _name(raw):
    return raw.split(b"\0", 1)[0].decode("latin-1").strip()


class SoundFont:
    def __init__(self, data, label="sf2"):
        self.label = label
        data = bytes(data)
        need(data[:4] == b"RIFF" and data[8:12] == b"sfbk", f"{label}: not a RIFF sfbk form")
        size = struct.unpack_from("<I", data, 4)[0]
        need(8 + size <= len(data), f"{label}: RIFF size past the file")
        lists = {}
        for ident, pos, n in _chunks(data, 12, 8 + size, label):
            need(ident == b"LIST", f"{label}: top-level chunk {ident!r} is not a LIST")
            lists[data[pos:pos + 4]] = _chunks(data, pos + 4, pos + n, label)
        need({b"INFO", b"sdta", b"pdta"} <= set(lists), f"{label}: missing INFO, sdta or pdta")
        info = {i: data[p:p + n] for i, p, n in lists[b"INFO"]}
        need(b"ifil" in info, f"{label}: no ifil")
        self.version = struct.unpack("<HH", info[b"ifil"])
        need(self.version[0] == 2, f"{label}: not a version 2 SoundFont", self.version)
        self.name = _name(info.get(b"INAM", b""))
        smpl = [(p, n) for i, p, n in lists[b"sdta"] if i == b"smpl"]
        need(len(smpl) == 1, f"{label}: no smpl chunk")
        p, n = smpl[0]
        self.pool = np.frombuffer(data, "<i2", n // 2, p).astype(np.int16)
        hydra = {i: data[p:p + n] for i, p, n in lists[b"pdta"]}
        for want in (b"phdr", b"pbag", b"pmod", b"pgen", b"inst", b"ibag", b"imod", b"igen", b"shdr"):
            need(want in hydra, f"{label}: pdta lacks {want!r}")
        self.phdr = _records(hydra[b"phdr"], 0, "<20sHHHIII")
        self.pbag = _records(hydra[b"pbag"], 0, "<HH")
        self.pgen = _records(hydra[b"pgen"], 0, "<HH")
        self.inst = _records(hydra[b"inst"], 0, "<20sH")
        self.ibag = _records(hydra[b"ibag"], 0, "<HH")
        self.igen = _records(hydra[b"igen"], 0, "<HH")
        shdr = _records(hydra[b"shdr"], 0, "<20sIIIIIBbHH")
        self.samples = [Sample(i, _name(r[0]), r[1], r[2], r[3], r[4], r[5], r[6], r[7], r[8], r[9])
                        for i, r in enumerate(shdr[:-1])]
        for s in self.samples:
            need(0 <= s.start <= s.end <= len(self.pool), f"{label}: sample {s.name} outside the pool")
        self.presets = {(r[2], r[1]): i for i, r in enumerate(self.phdr[:-1])}

    def _zones(self, bags, gens, first, last):
        """[(generators {number: raw u16})] of bags first..last-1."""
        out = []
        for b in range(first, last):
            g0, g1 = bags[b][0], bags[b + 1][0]
            out.append({gens[g][0]: gens[g][1] for g in range(g0, g1)})
        return out

    @staticmethod
    def _value(number, raw):
        if number in RANGES:
            return (raw & 0xFF, raw >> 8)
        return raw - 0x10000 if number in SIGNED and raw >= 0x8000 else raw

    def _split(self, zones, terminal):
        """(global zone or {}, [local zones with the terminal generator])."""
        glob = {}
        if zones and terminal not in zones[0]:
            glob, zones = zones[0], zones[1:]
        return glob, [z for z in zones if terminal in z]

    def has(self, bank, program):
        return (bank, program) in self.presets

    def regions(self, bank, program):
        """The preset's regions, in zone order."""
        p = self.presets[(bank, program)]
        pz = self._zones(self.pbag, self.pgen, self.phdr[p][3], self.phdr[p + 1][3])
        pglob, plocal = self._split(pz, INSTRUMENT)
        out = []
        for zone in plocal:
            pg = {**pglob, **zone}
            i = pg[INSTRUMENT]
            iz = self._zones(self.ibag, self.igen, self.inst[i][1], self.inst[i + 1][1])
            iglob, ilocal = self._split(iz, SAMPLE_ID)
            for z in ilocal:
                ig = {**iglob, **z}
                gen = {n: self._value(n, raw) for n, raw in ig.items() if n not in RANGES}
                for n, raw in pg.items():
                    if n in RANGES or n == INSTRUMENT or n in INSTRUMENT_ONLY:
                        continue
                    gen[n] = gen.get(n, DEFAULTS.get(n, 0)) + self._value(n, raw)
                keys, vels = (0, 127), (0, 127)
                for gens in (ig, pg):
                    if KEY_RANGE in gens:
                        lo, hi = self._value(KEY_RANGE, gens[KEY_RANGE])
                        keys = (max(keys[0], lo), min(keys[1], hi))
                    if VEL_RANGE in gens:
                        lo, hi = self._value(VEL_RANGE, gens[VEL_RANGE])
                        vels = (max(vels[0], lo), min(vels[1], hi))
                if keys[0] > keys[1] or vels[0] > vels[1]:
                    continue
                out.append(Region(keys, vels, self.samples[gen[SAMPLE_ID]], gen))
        return out

    def span(self, region):
        """(start, end, loop start, loop end) of a region in the pool, with
        its address offset generators applied."""
        s, v = region.sample, region.value
        start = s.start + v(START) + 32768 * v(START_COARSE)
        end = s.end + v(END) + 32768 * v(END_COARSE)
        ls = s.loop_start + v(STARTLOOP) + 32768 * v(STARTLOOP_COARSE)
        le = s.loop_end + v(ENDLOOP) + 32768 * v(ENDLOOP_COARSE)
        return start, end, ls, le
