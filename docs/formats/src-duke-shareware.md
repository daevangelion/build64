# The Duke Nukem 3D shareware archive

The Duke shareware cart uses the original 3D Realms v1.3d archive, not an
extract of Atomic Edition.

| Input | Bytes | SHA-256 |
|---|---:|---|
| [`3dduke13.zip`](https://www.classicdosgames.com/files/games/apogee/3dduke13.zip) | 5,924,374 | `c67efd179022bc6d9bde54f404c707cbcbdc15423c20be72e277bc2bdddf3d0e` |
| `DN3DSW13.SHR` | 5,848,108 | `a6c010e735a8f8d910807d41985f16379583cd9d81f14a1e4634f30d04b881e4` |
| `DUKE3D.GRP` | 11,035,779 | `f943d0c2e2a0803a644a2107c81ea897dec87596d9dd1a6a432131ad6f5818d6` |

The outer ZIP contains `LICENSE.TXT`, `INSTALL.EXE`, `DN3DSW13.SHR` and
`FILE_ID.DIZ`. The `.SHR` is itself a self-extracting ZIP; the build reads
its `DUKE3D.GRP` without running the installer. The GRP has six maps
(`E1L1` through `E1L6`), seven MIDI files and no ANM movies. The CON files
are compiled at cook time from the GRP. The episode data also names maps
the archive does not contain; only maps actually present are cooked.

## Distribution

`LICENSE.TXT` §3(B) permits free online distribution of the original
shareware; §3(C) requires retention of the original files without
modification, and §7(D) restricts modification of the game. The Duke
shareware release follows the same policy as Shadow Warrior: the cooked
ROM is bundled free of charge with the entire unmodified `3dduke13.zip`,
the distribution and source notice, and the FluidR3_GM soundfont licence.
No Atomic Edition data or user maps are included.
