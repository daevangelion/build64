# SPDX-License-Identifier: MIT
"""M4 music cook: the MUSD/MUSB layout of the sound-format contract on
synthetic tracks (B64A), and the ffmpeg path on synthetic Ogg files."""
import inspect
import json
import pathlib
import shutil
import struct
import subprocess
import tempfile
import unittest
from unittest import mock

import numpy as np

from tools.cook import n64_music, n64_snd
from tools.cook.tests import test_n64_snd

HAVE_FFMPEG = shutil.which("ffmpeg") is not None


def tracks(rate):
    out = {}
    for t in (2, 3, 4, 5, 6, 7, 8, 9):
        n = rate // 4 + 37 * t                       # lengths that are not whole frames
        x = np.arange(n)
        out[t] = (9000 * np.sin(2 * np.pi * (110 * t) * x / rate)
                  + 3000 * np.sin(2 * np.pi * 1700 * x / rate)).astype(np.int16)
    return out


class MusdTest(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory(prefix="n64music-")
        self.cache = pathlib.Path(self._tmp.name)

    def tearDown(self):
        self._tmp.cleanup()

    def check(self, bits, rate=13000):
        pcms = tracks(rate)
        parts, report, encoded = n64_music.build(pcms, bits, rate, self.cache, 2)
        musd, musb = parts[7], parts[8]
        self.assertEqual(struct.unpack_from(">4s7I", musd), (b"MUSD", 1, 2, bits, rate, 8, 4032, 0))
        self.assertEqual(len(musd), 32 + 16 * 8)
        head, entries = n64_music.read_musd(musd)
        self.assertEqual(head["piece"] % (1 + 2 * bits), 0)
        self.assertEqual(head["piece"] % 16, 0)
        self.assertEqual([e[0] for e in entries], [2, 3, 4, 5, 6, 7, 8, 9])
        at = 0
        for track, offset, samples, frames_offset in entries:
            enc = encoded[track]
            self.assertEqual((offset, offset % 16), (at, 0))
            self.assertEqual(samples, len(pcms[track]))
            self.assertEqual(frames_offset, 0)
            frames = -(-samples // 16) * (1 + 2 * bits)
            self.assertEqual(musb[offset:offset + frames], enc.frames)
            out = n64_snd.decode(enc, bits, self.cache)[:samples]
            self.assertGreater(n64_snd.snr_db(pcms[track], out), 25 if bits == 4 else 18)
            at += n64_snd.pad(frames)
        self.assertEqual(len(musb), at)
        self.assertEqual(report["totals"]["sum"], len(musd) + len(musb))
        self.assertEqual(report["totals"]["budget"], 14680064)
        self.assertEqual(report["frames_per_piece"], 4032 // (1 + 2 * bits))

    def test_4bit(self):
        self.check(4)

    def test_3bit(self):
        self.check(3, 16000)

    def test_rejects_other_tracks(self):
        with self.assertRaises(ValueError):
            n64_music.build({10: np.zeros(100, np.int16)}, 4, 13000, self.cache, 1)

    def test_shipping_defaults(self):
        """n64_pack calls sections(extract_dir) with no other arguments: 4-bit, 11,025 Hz."""
        params = inspect.signature(n64_music.sections).parameters
        self.assertEqual(params["bits"].default, 4)
        self.assertEqual(n64_music.DEFAULT_RATES[params["bits"].default], 11025)
        self.assertIsNone(params["rate"].default)


@unittest.skipUnless(HAVE_FFMPEG, "ffmpeg not installed")
class OggTest(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory(prefix="n64music-")
        self.temp = pathlib.Path(self._tmp.name)

    def tearDown(self):
        self._tmp.cleanup()

    def oggs(self, data):
        """blood02..09.ogg: stereo 44.1 kHz, 22050 + 441 * t samples; left and right differ."""
        data.mkdir(parents=True, exist_ok=True)
        for t in range(2, 10):
            x = np.arange(22050 + 441 * t) / 44100
            pcm = np.stack([8000 * np.sin(2 * np.pi * 200 * t * x), 8000 * np.sin(2 * np.pi * 150 * t * x)], 1)
            raw = pcm.astype("<i2").tobytes()
            body = (b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 1, 2, 44100, 44100 * 4, 4, 16)
                    + b"data" + struct.pack("<I", len(raw)) + raw)
            (self.temp / "in.wav").write_bytes(b"RIFF" + struct.pack("<I", len(body)) + body)
            subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", str(self.temp / "in.wav"), "-c:a", "libvorbis",
                            str(data / f"blood{t:02d}.ogg")], check=True, capture_output=True)
        return data

    def test_cook_decodes_each_ogg_to_mono_at_the_rate(self):
        data = self.oggs(self.temp / "data")
        parts, report = n64_music.cook(data, 4, 16000, self.temp / "cache", 2)
        head, entries = n64_music.read_musd(parts[7])
        self.assertEqual((head["rate"], head["tracks"]), (16000, 8))
        for track, _, samples, _ in entries:
            # one mono channel at 16 kHz (stereo would be twice as long); the
            # Vorbis round trip itself changes the length (-128 to +897 samples
            # measured), so the yardstick is the same file decoded at 44.1 kHz
            native = len(n64_music.track_pcm((data / f"blood{track:02d}.ogg").read_bytes(), 44100))
            self.assertLess(abs(samples - native * 16000 / 44100), 2)
        self.assertEqual([r["track"] for r in report["tracks"]], list(range(2, 10)))

    def pack(self, *args):
        data = self.temp / "data"
        if not (data / "SOUNDS.RFF").exists():
            test_n64_snd.extract_dir(data)
            self.oggs(data)
        out, report = self.temp / "out" / "snd.pack", self.temp / "out" / "snd.json"
        with mock.patch("sys.stdout"):
            n64_snd.main(["--data", str(data), "--music", "--pack", str(out), "--report", str(report),
                          "--cache", str(self.temp / "cache"), *args])
        blob = out.read_bytes()
        end, rows = n64_snd._restab().parse(blob[:struct.unpack_from(">I", blob, 12)[0]])
        self.assertEqual((end, [r[0] for r in rows]), (len(blob), [5, 6, 7, 8]))
        sections = {r[0]: blob[r[1]:r[1] + r[2]] for r in rows}
        return sections, json.loads(report.read_text())

    def test_pack_cli_with_music(self):
        sections, doc = self.pack()
        self.assertEqual(struct.unpack_from(">3I", sections[5], 8)[:2], (2, 4))
        self.assertEqual(struct.unpack_from(">3I", sections[7], 8), (2, 4, 11025))
        self.assertEqual(doc["music"]["tracks"][0]["track"], 2)
        sections, _ = self.pack("--bits", "3", "--music-bits", "3", "--music-rate", "13000")
        self.assertEqual(struct.unpack_from(">3I", sections[7], 8), (2, 3, 13000))
        self.assertEqual(struct.unpack_from(">2I", sections[5], 8), (2, 3))


if __name__ == "__main__":
    unittest.main()
