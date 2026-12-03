# SPDX-License-Identifier: MIT
# Ported from MIT tr64 fee7054.
"""The SDK prefix's manifest names the pinned libdragon (plat/n64/build_sdk.py;
tiny3d is not linked, architecture D4, so a tiny3d_rev in an older manifest
is ignored). Fails closed even with PYTHONOPTIMIZE set."""
import json
import pathlib
import sys
path, dragon = sys.argv[1:]
manifest = json.loads(pathlib.Path(path).read_text())
if manifest.get("libdragon_rev") != dragon:
    raise SystemExit("sdk-check FAIL: manifest revision mismatch")
print(f"sdk-check PASS libdragon={dragon}")
