# Licensing

- Everything outside `game/` and `test/oracle/patches/` is MIT licensed
  (`LICENSE`).
- `game/blood/` is derived from NBlood's game code (`source/blood`),
  copyright (C) 2010-2019 EDuke32 developers and contributors and (C) 2019
  Nuke.YKT, under the GNU General Public License version 2
  (`game/blood/LICENSE`). `test/oracle/patches/` are patches to NBlood
  under the same licence.
- `game/sw/` is derived from the Shadow Warrior source code released by
  3D Realms Entertainment in 2005 under the GNU General Public License
  version 2 (`game/sw/LICENSE`); each file names the source file it comes
  from. Files written from this repository's specifications say so on
  their second line. `test/oracle/patches/sw/` are patches to that source
  under the same licence.
- `game/duke/` is derived from the Duke Nukem 3D game source released by
  3D Realms Entertainment in 2003 under the GNU General Public License
  version 2 (`game/duke/LICENSE`). `test/oracle/patches/duke/` are reference
  build patches; see `docs/PROVENANCE.md`.
- The engine is not derived from Ken Silverman's Build engine or from any
  port of it. It implements the Build world model and programming
  interface from specifications (`docs/PROVENANCE.md`). "Build" is Ken
  Silverman's engine; this project is not affiliated with him.
- No original game data is in this repository. Players supply their own
  copy; the cook tools convert it locally.
- The published shareware ROM contains data of Blood shareware v1.11
  (Monolith Productions, 1997), redistributed free of charge under the
  shareware's terms together with its original, unmodified installer
  (`docs/formats/src-sw-installer.md`). The ROM links libdragon
  (Unlicense) from the fork named in `docs/BUILDING.md`.
- The published Shadow Warrior shareware ROM contains data of Shadow
  Warrior shareware 1.2 (3D Realms Entertainment, 1997), redistributed free
  of charge together with its original, unmodified archive `3dsw12.zip`
  and its `LICENSE.TXT` (`docs/formats/src-sw-shareware.md`).
- The Duke Nukem 3D shareware ROM uses data from Duke Nukem 3D shareware
  v1.3d (3D Realms Entertainment, 1996). The free release bundle retains
  the original, unmodified `3dduke13.zip` and its `LICENSE.TXT`
  (`docs/formats/src-duke-shareware.md`).
- `tools/cook/blood/shareware.py` decodes PKWARE DCL streams following the
  public format description and Mark Adler's `blast.c` (zlib contrib,
  Copyright (C) 2003, 2012, 2013 Mark Adler, zlib licence).
- ROMs that carry MIDI songs (the Blood and Shadow Warrior shareware carts,
  Duke Nukem 3D) contain instrument samples cooked from the FluidR3_GM
  SoundFont, Copyright (C) Frank Wen 2000-2002, 2008 and Toby Smithe 2008,
  under the MIT licence; its full text and source are in
  `docs/formats/n64-midi.md` 1 and travel with every published ROM.
- History note: the project's unpublished development history (commit
  `ea40c2f`) contained, in `tools/cook/n64_adpcm.c`, a VADPCM decoder
  derived from libdragon's `decode.c` (Mozilla Public License 2.0). It was
  removed in `7e7ef61` and is in no published revision.
- Blood is a trademark of its owner. This project is not affiliated with
  or endorsed by Monolith Productions, Atari, Warner Bros. or Nightdive
  Studios.
- Shadow Warrior, Twin Dragon and Wanton Destruction are trademarks of
  their owners. This project is not affiliated with or endorsed by 3D
  Realms, Apogee, Devolver Digital, Wylde Productions or Sunstorm
  Interactive.

See `docs/PROVENANCE.md`.
