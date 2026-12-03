# SPDX-License-Identifier: MIT
"""Blood sound sources: SFX records, RAW samples, WAV, MID and the timbre
bank of sounds.rff (docs/formats/src-sound.md)."""
from dataclasses import dataclass

from ..strict import Cursor, need

RATES = ((0, 4, 11025), (5, 8, 22050), (9, 12, 44100))


def rate_of(fmt):
    for low, high, rate in RATES:
        if low <= fmt <= high:
            return rate
    return 11025


@dataclass(frozen=True)
class Sfx:
    rel_vol: int
    pitch: int        # 16.16 playback-rate multiplier
    pitch_range: int
    format: int
    loop_start: int   # samples from the start, -1 = no loop
    raw_name: str     # lower case; may be empty

    @property
    def rate(self):
        return rate_of(self.format)

    @property
    def hz(self):
        return (self.pitch * self.rate) >> 16


def parse_sfx(data, label="sfx"):
    c = Cursor(data, label)
    rel_vol, pitch, pitch_range, fmt, loop_start = c.unpack("5i")
    text = bytes(c.take(c.left()))
    c.end()
    need(text.endswith(b"\0") and b"\0" not in text[:-1], f"{label}: name is not one NUL-terminated string", text)
    name = text[:-1]
    need(all(0x21 <= b <= 0x7E for b in name) and name == name.lower(),
         f"{label}: name is not lower-case printable ASCII", text)
    need(loop_start >= -1, f"{label}: bad loop start", loop_start)
    return Sfx(rel_vol, pitch, pitch_range, fmt, loop_start, name.decode("ascii"))


def build_sfx(rel_vol, pitch, pitch_range, fmt, loop_start, raw_name):
    return (b"".join(v.to_bytes(4, "little", signed=True) for v in (rel_vol, pitch, pitch_range, fmt, loop_start))
            + raw_name.encode("ascii") + b"\0")


@dataclass(frozen=True)
class Wave:
    rate: int
    samples: bytes   # unsigned 8-bit mono


def parse_wav(data, label="wav"):
    """The one RIFF layout the archive holds: 16-byte fmt chunk, PCM, mono, 8-bit, then data."""
    c = Cursor(data, label)
    c.need(bytes(c.take(4)) == b"RIFF", "not RIFF")
    c.need(c.u32() == len(data) - 8, "RIFF size is not the resource size")
    c.need(bytes(c.take(8)) == b"WAVEfmt ", "not WAVE/fmt")
    c.need(c.u32() == 16, "fmt chunk is not 16 bytes")
    tag, channels, rate, byte_rate, align, bits = c.unpack("HHIIHH")
    c.need((tag, channels, bits, align) == (1, 1, 8, 1) and byte_rate == rate, "not 8-bit mono PCM")
    c.need(bytes(c.take(4)) == b"data", "no data chunk after fmt")
    size = c.u32()
    samples = bytes(c.take(size))
    c.end()
    return Wave(rate, samples)


def build_wav(rate, samples):
    body = (b"WAVEfmt " + (16).to_bytes(4, "little") + (1).to_bytes(2, "little") + (1).to_bytes(2, "little")
            + rate.to_bytes(4, "little") + rate.to_bytes(4, "little") + (1).to_bytes(2, "little")
            + (8).to_bytes(2, "little") + b"data" + len(samples).to_bytes(4, "little") + bytes(samples))
    return b"RIFF" + len(body).to_bytes(4, "little") + body


@dataclass(frozen=True)
class Midi:
    format: int
    tracks: int
    division: int
    track_bytes: tuple


def parse_mid(data, label="mid"):
    """Standard MIDI file framing only (big-endian chunks); events are not decoded."""
    c = Cursor(data, label)
    c.need(bytes(c.take(4)) == b"MThd", "not MThd")
    c.need(int.from_bytes(c.take(4), "big") == 6, "header length is not 6")
    fmt, tracks, division = (int.from_bytes(c.take(2), "big") for _ in range(3))
    sizes = []
    for _ in range(tracks):
        c.need(bytes(c.take(4)) == b"MTrk", "not MTrk")
        sizes.append(int.from_bytes(c.take(4), "big"))
        c.take(sizes[-1])
    c.end()
    return Midi(fmt, tracks, division, tuple(sizes))


def build_mid(tracks, fmt=1, division=480):
    out = b"MThd" + (6).to_bytes(4, "big") + fmt.to_bytes(2, "big") + len(tracks).to_bytes(2, "big") \
        + division.to_bytes(2, "big")
    return out + b"".join(b"MTrk" + len(t).to_bytes(4, "big") + bytes(t) for t in tracks)


def parse_tmb(data, label="tmb"):
    """256 FM patches of 13 bytes (128 melodic, 128 percussion)."""
    need(len(data) == 256 * 13, f"{label}: expected 3328 bytes", len(data))
    return [bytes(data[i * 13:(i + 1) * 13]) for i in range(256)]


@dataclass(frozen=True)
class Effect:
    id: int
    label: str         # the SFX resource name (author's label)
    sfx: Sfx
    raw: object        # the RAW archive entry, or None when the link dangles


@dataclass(frozen=True, eq=False)
class Effects:
    effects: dict      # id -> Effect
    dangling: tuple    # ids whose sample does not exist
    unreferenced: tuple  # RAW entries no record names
    orphans: tuple     # SFX records found in archive gaps (no directory entry)

    def samples(self):
        """{(RAW name, rate): [ids]}: one playable sample per pair."""
        out = {}
        for ident in sorted(self.effects):
            e = self.effects[ident]
            if e.raw is not None:
                out.setdefault((e.raw.name, e.sfx.rate), []).append(ident)
        return out


def load_effects(archive):
    """Resolve every SFX id of sounds.rff to its RAW (src-sound.md section 2)
    and explain the archive's gaps as SFX records without a directory entry."""
    effects, used = {}, set()
    raws = {e.name: e for e in archive.of_type("RAW")}
    need(len(raws) == len(archive.of_type("RAW")), f"{archive.label}: RAW names repeat")
    for entry in archive.of_type("SFX"):
        need(entry.has_id, f"{archive.label}: SFX without an id", entry.name)
        record = parse_sfx(archive.body(entry), f"{archive.label} SFX {entry.id}")
        raw = raws.get(record.raw_name.upper())
        if raw is not None:
            used.add(raw.name)
        effects[entry.id] = Effect(entry.id, entry.name, record, raw)
    orphans = tuple(parse_sfx(archive.raw(offset, size), f"{archive.label} gap at {offset}")
                    for offset, size in archive.gaps)
    return Effects(effects, tuple(sorted(i for i, e in effects.items() if e.raw is None)),
                   tuple(e for e in archive.of_type("RAW") if e.name not in used), orphans)
