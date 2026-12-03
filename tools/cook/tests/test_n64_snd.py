# SPDX-License-Identifier: MIT
"""M4 sound cook: B64A on synthetic signals, the SFXT/SFXB layout of the
sound-format contract, and the CLI pack. Synthetic data only."""
import inspect
import json
import pathlib
import struct
import tempfile
import unittest
from unittest import mock

import numpy as np

from tools.cook import blood_qav, blood_seq, n64_snd
from tools.cook.blood import rff, snd

N = 4000


def signals():
    t = np.arange(N)
    rng = np.random.default_rng(64)
    return {
        "sine": (12000 * np.sin(2 * np.pi * 440 * t / 11025)).astype(np.int16),
        "noise": rng.integers(-8000, 8000, N).astype(np.int16),
        "silence": np.zeros(N, np.int16),
        "square": np.where((t // 25) % 2, 32767, -32768).astype(np.int16),
    }


# bits -> {signal: SNR floor dB}, 3-5 dB under the measured values (4-bit
# 52.7/23.5/23.3, 3-bit 43.8/16.8/18.1).
FLOORS = {
    4: {"sine": 48, "noise": 19, "square": 19},
    3: {"sine": 40, "noise": 13, "square": 14},
}


def b64a_reference(frame, bits):
    """The contract's decoder formula, written out in Python for one frame."""
    filters = ((0, 0), (60, 0), (115, -52), (98, -55), (122, -60))
    k0, k1 = filters[frame[0] >> 4]
    shift, top = frame[0] & 15, 12 if bits == 4 else 13
    word = int.from_bytes(frame[1:], "big")
    width = 8 * (len(frame) - 1)
    out, h1, h2 = [], 0, 0
    for i in range(16):
        r = (word >> (width - bits * (i + 1))) & ((1 << bits) - 1)
        r -= (1 << bits) if r >= 1 << (bits - 1) else 0
        x = ((r * (1 << top)) >> shift) + ((h1 * k0 + h2 * k1 + 32) >> 6)
        x = max(-32768, min(32767, x))
        out.append(x)
        h2, h1 = h1, x
    return out


class CacheCase(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory(prefix="n64snd-")
        self.cache = pathlib.Path(self._tmp.name)

    def tearDown(self):
        self._tmp.cleanup()

    def roundtrip(self, pcm, bits):
        enc = n64_snd.encode(pcm, bits, self.cache)
        return enc, n64_snd.decode(enc, bits, self.cache)


class CodecTest(CacheCase):
    def check_codec(self, bits):
        for name, pcm in signals().items():
            enc, out = self.roundtrip(pcm, bits)
            self.assertEqual(len(enc.frames), -(-N // 16) * (1 + 2 * bits))
            self.assertEqual(len(out), -(-N // 16) * 16)
            out = out[:N]
            if name == "silence":
                self.assertFalse(out.any(), f"{name} b{bits}")
                continue
            snr = n64_snd.snr_db(pcm, out)
            self.assertGreaterEqual(snr, FLOORS[bits][name], f"{name} b{bits}: {snr:.1f} dB")

    def test_4bit(self):
        self.check_codec(4)

    def test_3bit(self):
        self.check_codec(3)

    def test_frames_follow_the_contract_formula(self):
        pcm = signals()["sine"][:999]
        for bits in (4, 3):
            enc, out = self.roundtrip(pcm, bits)
            fb = 1 + 2 * bits
            self.assertEqual(len(enc.frames), 63 * fb)
            for f in range(63):
                frame = enc.frames[f * fb:(f + 1) * fb]
                self.assertLessEqual(frame[0] >> 4, 4)
                self.assertLessEqual(frame[0] & 15, 12 if bits == 4 else 13)
            # frame 0 starts from zero history: the formula alone reproduces it
            self.assertEqual(b64a_reference(enc.frames[:fb], bits), out[:16].tolist())

    def test_hand_frames_and_packing(self):
        lib = n64_snd.library(self.cache)
        # 3-bit: residual i at bits 47-3i..45-3i; residuals 3,-4,0,1,-1,2,-2,0 x2, filter 0, shift 13 -> x = r
        res = [3, -4, 0, 1, -1, 2, -2, 0] * 2
        word = 0
        for r in res:
            word = word << 3 | (r & 7)
        frame = bytes([0x0D]) + word.to_bytes(6, "big")
        out = np.empty(16, np.int16)
        self.assertEqual(lib.b64a_decode(frame, 1, 3, out.ctypes.data), 16)
        self.assertEqual(out.tolist(), res)
        self.assertEqual(b64a_reference(frame, 3), res)
        # 4-bit: filter 2, shift 3, nibbles MSB first
        frame = bytes([0x23]) + bytes.fromhex("7f80192ae3c45d6b")
        self.assertEqual(lib.b64a_decode(frame, 1, 4, out.ctypes.data), 16)
        self.assertEqual(out.tolist(), b64a_reference(frame, 4))
        # filter 5 and shift 13 (4-bit) are outside the format
        for bad, bits in ((bytes([0x50]) + bytes(8), 4), (bytes([0x0D]) + bytes(8), 4), (bytes([0x0E]) + bytes(6), 3)):
            self.assertEqual(lib.b64a_decode(bad, 1, bits, out.ctypes.data), -1)

    def test_state_at(self):
        dec = np.arange(64, dtype=np.int16)
        self.assertEqual(n64_snd.state_at(dec, 0), bytes(16))
        self.assertEqual(n64_snd.state_at(dec, 1), struct.pack(">hh", 15, 14) + bytes(12))
        self.assertEqual(n64_snd.state_at(dec, 2), struct.pack(">hh", 31, 30) + bytes(12))

    def test_cache_hit_returns_the_same_frames(self):
        pcm = signals()["noise"]
        first = n64_snd.encode(pcm, 4, self.cache)
        self.assertEqual(len(list(self.cache.glob("enc/*/*.b64e"))), 1)
        self.assertEqual(n64_snd.encode(pcm, 4, self.cache), first)
        self.assertNotEqual(n64_snd.encode(pcm, 3, self.cache), first)
        self.assertEqual(len(list(self.cache.glob("enc/*/*.b64e"))), 2)


def record(ident, raw, rate=11025, loop=-1, rel_vol=80, pitch=65536):
    return n64_snd.Record(ident, f"L{ident}", rate, rel_vol, pitch, loop, raw, (raw or "gone").lower())


def ramp(n, step=3):
    return bytes((128 + 100 * np.sin(np.arange(n) * step / 50.0)).astype(np.uint8))


RAWS = {"A": ramp(1000), "B": ramp(700, 7), "C": ramp(333, 5)}
RECORDS = [
    record(9, "A", rate=22050),            # the second rate of RAW A
    record(5, "B", loop=20),               # loop inside frame 1
    record(7, None, loop=100),             # dangling, looped
    record(3, "A"),
    record(2, "C", loop=0, rel_vol=350, pitch=98304),
]
REFS = {5: {("QAV", 1)}, 3: {("SEQ", 2), ("QAV", 4)}, 9: {("QAV", 4)}, 7: {("QAV", 6)}}


class TableTest(CacheCase):
    def check_table(self, bits):
        parts, report, stored = n64_snd.build(RECORDS, RAWS, REFS, bits, self.cache, 2)
        sfxt, sfxb = parts[5], parts[6]
        self.assertEqual(len(sfxt) % 16, 0)
        self.assertEqual(len(sfxb) % 16, 0)
        head, effects, samples, lengths, loops = n64_snd.read_sfxt(sfxt)
        self.assertEqual(sfxt[:4], b"SFXT")
        self.assertEqual(struct.unpack_from(">7I", sfxt, 4)[:6], (2, 2, bits, 5, 3, 2))
        # effects: every record, ids strictly increasing
        self.assertEqual([e[0] for e in effects], [2, 3, 5, 7, 9])
        by_id = {e[0]: e for e in effects}
        self.assertEqual(by_id[7][1], 0xFFFF)                       # dangling: no sample
        self.assertEqual(by_id[7][5], 0xFFFF)                       # ... and no loop
        self.assertEqual(report["dangling"], [{"id": 7, "label": "L7", "raw_name": "gone", "loop_start": 100}])
        self.assertEqual(by_id[3][1], by_id[9][1])                  # one sample, two rates
        self.assertEqual((by_id[3][2], by_id[9][2]), (11025, 22050))
        self.assertEqual(report["two_rate_samples"], {"A": [[3, 11025], [9, 22050]]})
        self.assertEqual(by_id[2][2:5], (11025, 350, 98304))
        self.assertEqual((by_id[3][5], by_id[9][5]), (0xFFFF, 0xFFFF))
        self.assertTrue(all(e[6] == 0 for e in effects))
        # samples: 16-aligned spans in SFXB, resident first (A: 2 resources, then B: 1, C none)
        index = {name: s.index for name, s in stored.items()}
        self.assertEqual(index, {"A": 0, "B": 1, "C": 2})
        at = 0
        for name in ("A", "B", "C"):
            offset, frames_offset, count, shift, npred, flags = samples[index[name]]
            enc = stored[name].encoded
            self.assertEqual((offset, offset % 16), (at, 0))
            # every sample has a record at 11,025 Hz (A also one at 22,050): stored at its rate
            self.assertEqual((frames_offset, shift, npred), (0, 0, 0))
            self.assertEqual(count, len(RAWS[name]))
            self.assertEqual(flags, 1 if name in ("A", "B") else 0)
            self.assertEqual(lengths[index[name]], len(RAWS[name]))
            span = n64_snd.pad(-(-count // 16) * (1 + 2 * bits))
            self.assertEqual(sfxb[offset:offset + len(enc.frames)], enc.frames)
            self.assertFalse(any(sfxb[offset + len(enc.frames):offset + span]))
            # the stored sample decodes back to its source
            out = n64_snd.decode(enc, bits, self.cache)[:len(RAWS[name])]
            self.assertGreater(n64_snd.snr_db(n64_snd.raw_pcm(RAWS[name]), out), 12)
            at += span
        self.assertEqual(len(sfxb), at)
        self.assertEqual(head["resident"], stored["A"].encoded.span + stored["B"].encoded.span)
        self.assertEqual(report["resident"]["count"], 2)
        self.assertEqual([c["raw"] for c in report["resident"]["candidates"]], ["A", "B"])
        # loops, in record id order: C at 0, B at 20 with the state before frame 1
        self.assertEqual((by_id[2][5], by_id[5][5]), (0, 1))
        loop_b, loop_c = loops[1], loops[0]
        dec_b = n64_snd.decode(stored["B"].encoded, bits, self.cache)
        self.assertEqual(loop_b[0], 20)
        self.assertEqual(loop_b[4], struct.pack(">hh", dec_b[15], dec_b[14]) + bytes(12))
        self.assertEqual(loop_b[1:4], (0, 0, 0))
        self.assertEqual((loop_c[0], loop_c[4]), (0, bytes(16)))
        self.assertEqual(report["totals"]["sum"], len(sfxt) + len(sfxb))
        self.assertEqual(report["totals"]["budget"], 15728640)

    def test_table_4bit(self):
        self.check_table(4)

    def test_table_3bit(self):
        self.check_table(3)

    def test_resident_rule_stops_at_the_budget_and_skips_large_spans(self):
        raws = {f"R{i}": ramp(400 + 200 * i) for i in range(4)}
        raws["BIG"] = ramp(9000)
        records = [record(10 + i, f"R{i}") for i in range(4)] + [record(20, "BIG")]
        refs = {10: {("QAV", 1)}, 11: {("QAV", 1), ("QAV", 2)}, 12: {("QAV", 3)}, 13: {("SEQ", 1)},
                20: {("QAV", 1), ("QAV", 2), ("QAV", 3)}}
        spans = {n: n64_snd.encode(n64_snd.raw_pcm(raws[n]), 4, self.cache).span for n in raws}
        with mock.patch.object(n64_snd, "RESIDENT_BUDGET", spans["R1"] + spans["R0"] + 16):
            _, report, stored = n64_snd.build(records, raws, refs, 4, self.cache, 2)
        rows = {c["raw"]: c for c in report["resident"]["candidates"]}
        self.assertEqual([c["raw"] for c in report["resident"]["candidates"]], ["BIG", "R1", "R0", "R2", "R3"])
        self.assertEqual((rows["BIG"]["taken"], rows["BIG"]["why"]), (False, "span > 4032"))
        self.assertEqual([rows[n]["taken"] for n in ("R1", "R0", "R2", "R3")], [True, True, False, False])
        self.assertEqual(rows["R3"]["why"], "40 KiB reached")
        self.assertEqual((stored["R1"].index, stored["R0"].index), (0, 1))
        self.assertEqual(report["resident"]["bytes"], spans["R1"] + spans["R0"])

    def test_two_loops_of_one_sample_keep_their_own_start_and_state(self):
        raws = {"A": ramp(1000)}
        records = [record(1, "A", loop=20), record(2, "A", loop=40), record(3, "A", loop=20)]
        parts, report, stored = n64_snd.build(records, raws, {}, 4, self.cache, 2)
        _, effects, _, _, loops = n64_snd.read_sfxt(parts[5])
        dec = n64_snd.decode(stored["A"].encoded, 4, self.cache)
        self.assertEqual([e[5] for e in effects], [0, 1, 0])
        self.assertEqual([(l[0], l[4]) for l in loops],
                         [(20, struct.pack(">hh", dec[15], dec[14]) + bytes(12)),
                          (40, struct.pack(">hh", dec[31], dec[30]) + bytes(12))])
        self.assertEqual(report["loops"], 2)

    def test_22050_hz_sample_is_stored_at_half_rate(self):
        raws = {"H": ramp(1001), "L": ramp(500)}
        records = [record(1, "H", rate=22050, loop=101), record(2, "H", rate=22050), record(3, "L", rate=11025)]
        parts, report, stored = n64_snd.build(records, raws, {}, 4, self.cache, 2)
        _, effects, samples, lengths, loops = n64_snd.read_sfxt(parts[5])
        h, low = samples[stored["H"].index], samples[stored["L"].index]
        self.assertEqual((h[2], h[3]), (501, 1))                    # ceil(1001 / 2) samples, shift 1
        self.assertEqual((low[2], low[3]), (500, 0))
        self.assertEqual(lengths[stored["H"].index], 1001)          # the source length stays the RAW's
        self.assertEqual([e[2] for e in effects], [22050, 22050, 11025])   # entries keep the record's rate
        self.assertEqual(report["half_rate_samples"], 1)
        dec = n64_snd.decode(stored["H"].encoded, 4, self.cache)
        self.assertEqual((loops[0][0], loops[0][4]), (50, struct.pack(">hh", dec[47], dec[46]) + bytes(12)))
        half = n64_snd.half_rate(n64_snd.raw_pcm(raws["H"]))
        self.assertGreater(n64_snd.snr_db(half, dec[:501]), 12)

    def test_half_rate_filter(self):
        t = np.arange(22050)
        self.assertTrue(np.all(n64_snd.half_rate(np.full(400, 1000, np.int16))[30:-30] == 1000))   # unity at DC
        for hz, low, high in ((1000, -0.1, 0.1), (3000, -0.5, 0.5), (8000, -200, -50), (10000, -200, -50)):
            x = (10000 * np.sin(2 * np.pi * hz * t / 22050)).astype(np.int16)
            y = n64_snd.half_rate(x)[200:-200]
            gain = 20 * np.log10(n64_snd.rms(y) / n64_snd.rms(x[400:-400]))
            self.assertTrue(low < gain < high, (hz, gain))
        self.assertEqual(len(n64_snd.half_rate(np.zeros(7, np.int16))), 4)


def extract_dir(root):
    """A data extract with sounds.rff (3 RAWs, 5 SFX records) and BLOOD.RFF
    (one QAV and one SEQ that play sounds)."""
    root = pathlib.Path(root)
    root.mkdir(parents=True)
    sound = [("RAW", name, None, rff.FLAG_CRYPT, body) for name, body in RAWS.items()]
    for r in RECORDS:
        fmt = 5 if r.rate == 22050 else 1
        sound.append(("SFX", r.label, r.id, 0, snd.build_sfx(r.rel_vol, r.pitch, 0, fmt, r.loop_start,
                                                             r.raw_name)))
    (root / "SOUNDS.RFF").write_bytes(rff.build(sound))
    layers = tuple(blood_qav.Layer(0, 0, 0, 0, 0, 0, 0, 0) for _ in range(8))
    qav = blood_qav.encode(blood_qav.Qav(4, 8, 0, 0, [blood_qav.Frame(0, 3, 0, layers), blood_qav.Frame(0, 5, 0, layers)],
                                         b"\0\0", bytes(8)))
    seq = blood_seq.encode(blood_seq.Seq(0x0300, 4, 3, 0, [blood_seq.FRAME.make(tile=1, play_sound=1)], b""))
    (root / "BLOOD.RFF").write_bytes(rff.build([("QAV", "GUN", 1, 0, qav), ("SEQ", "DOOR", 2, 0, seq)]))
    return root


class ExtractTest(unittest.TestCase):
    def test_shipping_defaults(self):
        """n64_pack calls sections(extract_dir) with no other arguments."""
        params = inspect.signature(n64_snd.sections).parameters
        self.assertEqual(params["bits"].default, 4)
        self.assertEqual(params["cache"].default, n64_snd.CACHE)

    def test_sections_and_pack_cli(self):
        with tempfile.TemporaryDirectory() as temp:
            temp = pathlib.Path(temp)
            data = extract_dir(temp / "data")
            parts = n64_snd.sections(data, cache=temp / "cache", workers=2)
            self.assertEqual(sorted(parts), [5, 6])
            head, effects, samples, _, _ = n64_snd.read_sfxt(parts[5])
            self.assertEqual((head["codec"], head["bits"]), (2, 4))
            self.assertEqual((head["effects"], head["samples"], head["loops"]), (5, 3, 2))
            # QAV 1 plays 3 and 5, SEQ 2 plays 3: A (2 resources) then B (1) are resident
            self.assertEqual([s[5] for s in samples], [1, 1, 0])
            pack, report = temp / "out" / "snd.pack", temp / "out" / "snd.json"
            with mock.patch("sys.stdout"):
                n64_snd.main(["--data", str(data), "--bits", "3", "--pack", str(pack),
                              "--report", str(report), "--cache", str(temp / "cache")])
            restab = n64_snd._restab()
            blob = pack.read_bytes()
            table_bytes = struct.unpack_from(">I", blob, 12)[0]
            end, rows = restab.parse(blob[:table_bytes])
            self.assertEqual(end, len(blob))
            self.assertEqual([r[0] for r in rows], [5, 6])
            sfxt = blob[rows[0][1]:rows[0][1] + rows[0][2]]
            self.assertEqual(struct.unpack_from(">4s3I", sfxt), (b"SFXT", 2, 2, 3))
            doc = json.loads(report.read_text())
            self.assertEqual(doc["sfx"]["bits"], 3)
            self.assertEqual(doc["pack"]["sections"], {"5": rows[0][2], "6": rows[1][2]})
            with self.assertRaises(SystemExit), mock.patch("sys.stderr"):
                n64_snd.main(["--data", str(data), "--codec", "1"])


if __name__ == "__main__":
    unittest.main()
