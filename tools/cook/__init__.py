# SPDX-License-Identifier: MIT
"""build64 cook: source readers and native writers (docs/architecture.md section 5).

Generic Build readers: src_art, src_pal, src_tables, src_kvx, src_grp (GRP and
layered files), src_voc, src_anm, build_map (records; the plain MAP v7 file).
Blood front end: the blood package (RFF archive, SFX, INI, Blood's own tables).
Shadow Warrior front end: the shadow package (three games, cart sizing).
"""
import os
import pathlib

# The work root (docs/BUILDING.md): data, caches, fixtures and evidence.
WORK = pathlib.Path(os.environ.get("B64_WORK", pathlib.Path.home() / "work/build64"))
DATA = WORK / "data/blood"        # the registered extract
FIXTURES = WORK / "fixtures"      # the oracle fixtures
CONTENT = pathlib.Path(os.environ.get("B64_CONTENT", WORK / "content"))   # the cook's caches
