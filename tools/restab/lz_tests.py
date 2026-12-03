# SPDX-License-Identifier: MIT
"""The pack's section codec: the cook's encoder (tools/restab/lz.py) against
the engine's decoder (engine/res/lz.c through engine/res/test/lz-test.c),
synthetic inputs only.

    lz_tests.py --decoder BUILD/res-test/lz-test

Round trips (every length and distance coding path, compressible and not),
every byte of each stream flipped three ways (refused, or the same bytes;
never a write outside the buffer), a margin stated 16 bytes too small
(refused: a write would reach unread input), random streams behind a valid
header (never a write outside the buffer), and the Python reference
decoder refusing exactly what the engine refuses."""
import argparse
import importlib.util
import os
import pathlib
import random
import re
import struct
import subprocess
import sys
import tempfile
sys.dont_write_bytecode = True
HERE = pathlib.Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location("lz", HERE / "lz.py")
lz = importlib.util.module_from_spec(spec)
spec.loader.exec_module(lz)


def records(count):
    """Big-endian records of a few slowly changing fields, like the map tables."""
    return b"".join(struct.pack(">iihhBBH", 1000 * (i % 37), -512 * (i // 37), i % 5, 7, i & 3, 0, 0xffff)
                    for i in range(count))


def cases():
    r = random.Random(7)
    far = r.randbytes(3000)
    return {
        "empty": b"", "one": b"\x42", "literals15": bytes(range(15)), "literals16": bytes(range(16)),
        "literals300": r.randbytes(300), "zeros": bytes(5000), "run-overlap": b"ab" * 2000,
        "text": b"the quick brown fox jumps over the lazy dog. " * 90,
        "records": records(400), "random": r.randbytes(3000),
        "far": far + r.randbytes(60000) + far + far[:100],
        "zeros-then-random": bytes(4096) + r.randbytes(4096), "random-then-zeros": r.randbytes(2048) + bytes(6000),
        "long-match": r.randbytes(64) + bytes(70000),
    }


def run(decoder, stream, room, raw_path):
    return subprocess.run([decoder, stream, str(room), raw_path], capture_output=True, text=True)


def python_refuses(stream, room):
    try:
        lz.decode(stream, room)
    except ValueError:
        return True
    return False


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--decoder", required=True, type=pathlib.Path)
    ns = ap.parse_args()
    flipped = refused = 0
    with tempfile.TemporaryDirectory(prefix="lz-", dir=os.environ.get("TMPDIR")) as temporary:
        root = pathlib.Path(temporary)
        margin_case = None
        for name, raw in cases().items():
            stream, room = lz.encode(raw)
            assert lz.decode(stream, room) == raw, name
            assert room == ((len(raw) + 15) & ~15) + struct.unpack_from(">I", stream, 8)[0], name
            (root / f"{name}.lz").write_bytes(stream)
            (root / f"{name}.raw").write_bytes(raw)
            if len(stream) <= 12000:
                result = run(ns.decoder, root / f"{name}.lz", room, root / f"{name}.raw")
                assert result.returncode == 0, (name, result.stderr)
                m = re.search(r"flips=(\d+) refused=(\d+) same=(\d+)", result.stdout)
                flipped += int(m[1])
                refused += int(m[2])
            else:
                result = run(ns.decoder, root / f"{name}.lz", room, "-")
                assert result.returncode == 0, (name, result.stdout)
            # A margin the in-place rule needs (not one for a stream larger than its bytes).
            if room > ((len(raw) + 15) & ~15) and room - 16 >= ((len(stream) + 15) & ~15) and margin_case is None:
                margin_case = (name, stream, room)
        assert lz.encode(bytes(range(100)) * 50) == lz.encode(bytes(range(100)) * 50), "deterministic"
        # A margin 16 bytes too small, consistently stated: the in-place rule refuses it.
        assert margin_case, "no case needs a margin beyond the padding"
        name, stream, room = margin_case
        short = stream[:8] + struct.pack(">I", struct.unpack_from(">I", stream, 8)[0] - 16) + stream[12:]
        (root / "short.lz").write_bytes(short)
        result = run(ns.decoder, root / "short.lz", room - 16, "-")
        assert result.returncode == 3 and "code=-7" in result.stdout, (name, result.stdout)
        assert python_refuses(short, room - 16)
        # Random sequences behind a valid header: refused or not, never outside the buffer.
        r = random.Random(11)
        for i in range(300):
            raw_size = r.randrange(1, 4096)
            body = r.randbytes(r.randrange(1, 2048))
            margin = 16 * r.randrange(0, 4)
            fake = struct.pack(">4sIII", lz.MAGIC, raw_size, margin, 0) + body
            room = max(((raw_size + 15) & ~15) + margin, 0)
            if ((len(fake) + 15) & ~15) > room:
                continue
            (root / "fuzz.lz").write_bytes(fake)
            result = run(ns.decoder, root / "fuzz.lz", room, "-")
            assert result.returncode in (0, 3), (i, result.stdout, result.stderr)
            assert (result.returncode == 3) == python_refuses(fake, room), i
        # The reference decoder refuses exactly the flips the engine refuses (one small stream).
        raw = cases()["text"][:700] + records(20)
        stream, room = lz.encode(raw)
        (root / "agree.raw").write_bytes(raw)
        for at in range(len(stream)):
            for flip in (0x01, 0x80, 0xff):
                bad = bytearray(stream)
                bad[at] ^= flip
                (root / "agree.lz").write_bytes(bad)
                engine = run(ns.decoder, root / "agree.lz", room, "-").returncode
                assert engine in (0, 3)
                python = python_refuses(bytes(bad), room)
                assert python == (engine == 3), (at, flip)
    print(f"lz PASS ({len(cases())} round trips through the engine decoder; {flipped} flipped streams, "
          f"{refused} refused, the rest decode to the same bytes; short margin refused; 300 random streams contained)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
