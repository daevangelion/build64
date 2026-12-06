# SPDX-License-Identifier: MIT
"""Standard MIDI File reader (the MIDI Manufacturers Association's MIDI 1.0
Detailed Specification, "Standard MIDI Files 1.0"): formats 0 and 1, delta
times, running status, meta and system exclusive events, the tempo map.
The cook's view of a song (tools/cook/n64_midi.py: which instruments and
notes it plays) and the reference the engine's timing is checked against
(test/run/midi-check.py). Independent of engine/snd/midi.c.
"""
import struct
from dataclasses import dataclass

from .strict import need

DEFAULT_TEMPO = 500000      # microseconds per quarter note: 120 beats per minute


@dataclass(frozen=True)
class Event:
    tick: int          # absolute, in the file's division
    track: int
    order: int         # position in its track
    status: int        # 0x80..0xEF channel, 0xFF meta, 0xF0/0xF7 system exclusive
    data: bytes        # channel: its data bytes; meta: type then body; sysex: body


def _vlq(data, pos, end):
    value = 0
    for _ in range(4):
        need(pos < end, "variable-length quantity past the track end")
        b = data[pos]
        pos += 1
        value = (value << 7) | (b & 0x7F)
        if not b & 0x80:
            return value, pos
    raise ValueError("variable-length quantity longer than 4 bytes")


DATA_BYTES = {0x8: 2, 0x9: 2, 0xA: 2, 0xB: 2, 0xC: 1, 0xD: 1, 0xE: 2}


class Song:
    def __init__(self, data, label="smf"):
        data = bytes(data)
        need(data[:4] == b"MThd", f"{label}: no MThd")
        length, self.format, self.ntracks, self.division = struct.unpack_from(">IHHH", data, 4)
        need(length >= 6 and self.format in (0, 1), f"{label}: format {self.format} (0 and 1 are read)")
        need(self.format == 1 or self.ntracks == 1, f"{label}: format 0 with {self.ntracks} tracks")
        need(self.division != 0, f"{label}: division 0")
        pos, self.events, self.track_end = 8 + length, [], []
        for t in range(self.ntracks):
            while True:
                need(pos + 8 <= len(data), f"{label}: track {t} missing")
                ident, size = struct.unpack_from(">4sI", data, pos)
                pos += 8
                if ident == b"MTrk":
                    break
                pos += size        # an unknown chunk is skipped (the specification's rule)
            end = pos + size
            need(end <= len(data), f"{label}: track {t} past the file")
            self.track_end.append(self._track(data, pos, end, t, label))
            pos = end

    def _track(self, data, pos, end, t, label):
        tick, running, order = 0, 0, 0
        while pos < end:
            delta, pos = _vlq(data, pos, end)
            tick += delta
            need(pos < end, f"{label}: track {t} ends inside an event")
            b = data[pos]
            if b == 0xFF:
                need(pos + 2 <= end, f"{label}: meta past track end")
                kind = data[pos + 1]
                n, p = _vlq(data, pos + 2, end)
                need(p + n <= end, f"{label}: meta past track end")
                self.events.append(Event(tick, t, order, 0xFF, bytes([kind]) + data[p:p + n]))
                pos = p + n
                if kind == 0x2F:
                    return tick
            elif b in (0xF0, 0xF7):
                n, p = _vlq(data, pos + 1, end)
                need(p + n <= end, f"{label}: sysex past track end")
                self.events.append(Event(tick, t, order, b, data[p:p + n]))
                pos, running = p + n, 0
            else:
                if b & 0x80:
                    need(b < 0xF0, f"{label}: system message {b:#x} in a file")
                    running, pos = b, pos + 1
                need(running, f"{label}: running status without a status")
                k = DATA_BYTES[running >> 4]
                need(pos + k <= end, f"{label}: channel event past track end")
                self.events.append(Event(tick, t, order, running, data[pos:pos + k]))
                pos += k
            order += 1
        return tick          # no End of Track: the track ends at its last event

    def ordered(self):
        """Events in time order; at equal ticks by track, then in track order."""
        return sorted(self.events, key=lambda e: (e.tick, e.track, e.order))

    def end_tick(self):
        return max(self.track_end, default=0)

    def seconds(self):
        """tick -> seconds through the tempo map (meta 0x51 from any track)."""
        if self.division & 0x8000:
            fps = 256 - (self.division >> 8)
            fps = 29.97 if fps == 29 else fps
            per = fps * (self.division & 0xFF)
            return lambda tick: tick / per
        tempos = [(e.tick, int.from_bytes(e.data[1:4], "big")) for e in self.ordered()
                  if e.status == 0xFF and e.data[0] == 0x51 and len(e.data) == 4]
        marks, at, sec, tempo = [], 0, 0.0, DEFAULT_TEMPO
        for tick, new in tempos:
            sec += (tick - at) * tempo / (1e6 * self.division)
            at, tempo = tick, new
            marks.append((at, sec, tempo))
        division = self.division

        def convert(tick):
            base, s, t = 0, 0.0, DEFAULT_TEMPO
            for m in marks:
                if m[0] > tick:
                    break
                base, s, t = m
            return s + (tick - base) * t / (1e6 * division)
        return convert

    def notes(self):
        """[(seconds, channel, key, velocity, program, bank)] of every note-on,
        with the channel's program and bank select (controller 0) at that
        time."""
        conv, program, bank, out = self.seconds(), [0] * 16, [0] * 16, []
        for e in self.ordered():
            if e.status >= 0xF0:
                continue
            ch, kind = e.status & 15, e.status >> 4
            if kind == 0xC:
                program[ch] = e.data[0] & 0x7F
            elif kind == 0xB and e.data[0] == 0:
                bank[ch] = e.data[1] & 0x7F
            elif kind == 0x9 and e.data[1]:
                out.append((conv(e.tick), ch, e.data[0] & 0x7F, e.data[1] & 0x7F, program[ch], bank[ch]))
        return out
