# Licensing

- Everything outside `game/` and `test/oracle/patches/` is MIT licensed
  (`LICENSE`).
- `game/blood/` is derived from NBlood's game code (`source/blood`),
  copyright (C) 2010-2019 EDuke32 developers and contributors and (C) 2019
  Nuke.YKT, under the GNU General Public License version 2
  (`game/blood/LICENSE`). `test/oracle/patches/` are patches to NBlood
  under the same licence.
- The engine is not derived from Ken Silverman's Build engine or from any
  port of it. It implements the Build world model and programming
  interface from specifications (`docs/PROVENANCE.md`). "Build" is Ken
  Silverman's engine; this project is not affiliated with him.
- No Blood code or data is in this repository. Players supply their own
  copy; the cook tools convert it locally.
- The published shareware ROM contains data of Blood shareware v1.11
  (Monolith Productions, 1997), redistributed free of charge under the
  shareware's terms together with its original, unmodified installer
  (`docs/formats/src-sw-installer.md`). The ROM links libdragon
  (Unlicense) from the fork named in `docs/BUILDING.md`.
- `tools/cook/blood/shareware.py` decodes PKWARE DCL streams following the
  public format description and Mark Adler's `blast.c` (zlib contrib,
  Copyright (C) 2003, 2012, 2013 Mark Adler, zlib licence).
- History note: the project's unpublished development history (commit
  `ea40c2f`) contained, in `tools/cook/n64_adpcm.c`, a VADPCM decoder
  derived from libdragon's `decode.c` (Mozilla Public License 2.0). It was
  removed in `7e7ef61` and is in no published revision.
- Blood is a trademark of its owner. This project is not affiliated with
  or endorsed by Monolith Productions, Atari, Warner Bros. or Nightdive
  Studios.

See `docs/PROVENANCE.md`.
