# SPDX-License-Identifier: MIT
"""The MIDI music's instrument source (architecture D31,
docs/formats/n64-midi.md 1): FluidR3_GM.sf2 from the Debian package
fluid-soundfont-gm 3.1-6, fetched once and checked by SHA-256, and its
licence (MIT) as a text file for the published ROM zips. Standard library
only: the CI workflows fetch it before the cook's venv exists.

    python3 -m tools.cook.soundfont --fetch
        the checked soundfont in B64_SOUNDFONT_DIR (default
        $B64_CONTENT/soundfont, else $B64_WORK/content/soundfont), fetched
        when absent; prints its path
    python3 -m tools.cook.soundfont --license OUT
        write FluidR3_GM-LICENSE.txt (copyright, MIT text, source, hashes)
"""
import argparse
import hashlib
import io
import lzma
import os
import pathlib
import sys
import tarfile
import urllib.request

from . import CONTENT
from .strict import need

URL = "http://deb.debian.org/debian/pool/main/f/fluid-soundfont/fluid-soundfont-gm_3.1-6_all.deb"
DEB_SHA256 = "9965fbcc6acee17d6f72b685d28c7f968ec64eba14645445b476d5c6cc2eee4c"
MEMBER = "./usr/share/sounds/sf2/FluidR3_GM.sf2"
SHA256 = "74594e8f4250680adf590507a306655a299935343583256f3b722c48a1bc1cb0"
NAME = "FluidR3_GM.sf2"
DIR = pathlib.Path(os.environ.get("B64_SOUNDFONT_DIR", CONTENT / "soundfont"))
LICENSE_NAME = "FluidR3_GM-LICENSE.txt"
LICENSE = f"""\
The MIDI music of this ROM plays instrument samples cooked by build64
(tools/cook/n64_midi.py) from the Fluid (R3) General MIDI SoundFont,
FluidR3_GM.sf2, under the MIT licence below.

Copyright 2000-2002, 2008 Frank Wen <getfrank@gmail.com>
Copyright 2008 Toby Smithe

Permission is hereby granted, free of charge, to any person obtaining a
copy of this software and associated documentation files (the
"Software"), to deal in the Software without restriction, including
without limitation the rights to use, copy, modify, merge, publish,
distribute, sublicense, and/or sell copies of the Software, and to permit
persons to whom the Software is furnished to do so, subject to the
following conditions:

The above copyright notice and this permission notice shall be included
in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS
OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN
NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM,
DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR
OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE
USE OR OTHER DEALINGS IN THE SOFTWARE.

Source: the Debian package fluid-soundfont-gm 3.1-6,
{URL}
(SHA-256 {DEB_SHA256}),
file {MEMBER[2:]} (SHA-256 {SHA256}).
"""


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


def path(given=None):
    """The checked FluidR3_GM.sf2: `given`, else DIR's copy, else fetched
    from URL (the .deb is an ar archive whose data.tar.xz holds the file)."""
    out = pathlib.Path(given) if given else DIR / NAME
    if out.exists():
        need(sha256(out) == SHA256, "soundfont is not FluidR3_GM.sf2 of fluid-soundfont-gm 3.1-6", out)
        return out
    need(not given, "soundfont not found", out)
    out.parent.mkdir(parents=True, exist_ok=True)
    deb = out.with_name("fluid-soundfont-gm.deb")
    print(f"soundfont: fetching {URL}", flush=True)
    with urllib.request.urlopen(URL) as r, open(deb, "wb") as f:
        while block := r.read(1 << 20):
            f.write(block)
    need(sha256(deb) == DEB_SHA256, "fetched package has the wrong SHA-256", deb)
    data = deb.read_bytes()
    need(data[:8] == b"!<arch>\n", "package is not an ar archive")
    pos, member = 8, None
    while pos + 60 <= len(data):
        name, size = data[pos:pos + 16].decode().strip().rstrip("/"), int(data[pos + 48:pos + 58])
        if name.startswith("data.tar"):
            member = data[pos + 60:pos + 60 + size]
        pos += 60 + size + (size & 1)
    need(member is not None, "package has no data.tar")
    with tarfile.open(fileobj=io.BytesIO(lzma.decompress(member))) as tar:
        blob = tar.extractfile(MEMBER).read()
    temp = out.with_name(out.name + ".tmp")
    temp.write_bytes(blob)
    deb.unlink()
    need(sha256(temp) == SHA256, "extracted soundfont has the wrong SHA-256")
    os.replace(temp, out)
    return out


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--fetch", action="store_true")
    ap.add_argument("--license", type=pathlib.Path, metavar="OUT")
    ns = ap.parse_args(argv)
    if not (ns.fetch or ns.license):
        ap.error("--fetch or --license")
    if ns.fetch:
        print(path())
    if ns.license:
        ns.license.write_text(LICENSE)
    return 0


if __name__ == "__main__":
    sys.exit(main())
