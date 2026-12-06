# Provenance rules

build64 is a new Nintendo 64 engine for games made with Ken Silverman's
Build engine, starting with Blood (Monolith, 1997). It plays content cooked
from the player's own copy of the game. The engine contains no Build engine
code and no code from any Build port; it is written from specifications
behind a Chinese wall. The game logic is a separate, separately licensed
tree ported from an open implementation.

## 1. Licences

| Tree | Licence | Notes |
|---|---|---|
| everything outside `game/` and `test/oracle/patches/` | MIT (`LICENSE`) | engine, platform layers, cook tools, tests, docs |
| `game/blood/` | GPL-2.0-only (`game/blood/LICENSE`) | C99 port of NBlood's game code (`source/blood`), itself a reconstruction of Blood 1.21 |
| `game/sw/` | GPL-2.0-only (`game/sw/LICENSE`) | C99 port of Shadow Warrior's game code, the 3D Realms GPL-2.0 release of 2005 (section 5) |
| `test/oracle/patches/` | GPL-2.0-only | patches against NBlood (top level) and the Shadow Warrior source (`sw/`) that add the trace exporters; applied in the vault. A few hunks touch engine files of those trees (timer, frame output, sprite lists); their context lines keep those files' licence |
| game data | not distributed | players supply their own copy; the cook converts it locally |

A ROM that links `game/blood/` is a combined work under GPL-2.0. The engine
files stay MIT and can be linked with a different game tree.

SPDX line required in every source file (C, headers, `.S`, `.ld`, `.def`,
Python, shell, makefiles): first line, or second after `#!`.
`SPDX-License-Identifier: MIT` outside `game/`;
`SPDX-License-Identifier: GPL-2.0-only` in `game/blood/`, followed by a
comment line `Derived from NBlood <file> at <commit>; see
game/blood/LICENSE.` Exempt: Markdown, licence texts, `.gitignore`, data
files with no comment syntax.

## 2. Sides

| Side | Who | May read | May write |
|---|---|---|---|
| Dirty | Main (orchestrator), spec writers, oracle operators | everything, including the vault | `docs/formats/src-*`, `docs/specs/`, `test/oracle/`, `tools/wall/`, `tools/provcheck/`, `docs/PROVENANCE.md`, `docs/provenance-incidents.md`, `docs/architecture.md`, `AGENTS.md`, `README.md`, `NOTICE.md`, fixtures |
| Clean | every agent that writes `engine/`, `plat/`, `include/`, `tools/cook/`, `tools/routec/`, `tools/restab/`, `test/run/`, `test/scenes/`, `docs/formats/n64-*`, `docs/formats/sizing-*`, `docs/design/`, `Makefile` | section 4 | everything outside the dirty-side paths and `game/` |
| Game | every agent that writes `game/blood/` | section 4, plus the game reference (section 5) | `game/blood/` only |

An agent is on one side for its whole life. A dirty agent never edits a
clean or game path, including "small fixes". A game agent never edits
`engine/`, `plat/`, `include/` or `tools/`: it has read GPL code, and the
engine must stay free of it. It asks the header owner for interface
changes. Main is dirty: it writes briefs, docs and wall tooling, and no
engine, cook or game code.

## 3. Forbidden to the clean and game sides

Never open, search for, download, run a disassembler on, copy, paraphrase
or translate:

- The vault (`~/.build64-dirty`) and anything a dirty agent says outside a
  committed spec or a brief.
- Ken Silverman's Build engine source (`ENGINE.C`, `BUILD.C`, `A.ASM`,
  `CACHE1D.C`, `GAME.C` and the rest of his release) and his tools' source.
- Every engine derived from it, and the engine directories of every port:
  `source/build` and other non-game directories of NBlood, NotBlood,
  EDuke32, Rednukem, PCExhumed, VoidSW; Raze; JFBuild, jfduke3d, jfsw;
  Chocolate Duke3D; xDuke; Duke3D for other consoles; BuildGDX and its
  games; Ion Fury's engine; the Duke Nukem 3D and Shadow Warrior game
  source releases (GPL, but full of engine knowledge the engine side does
  not need). One exception: game agents that write `game/sw/` read the
  Shadow Warrior game sources in `ref/sw-game` (section 5), as Blood's game
  agents read `ref/nblood-game`, and game agents that write `game/duke/`
  read the Duke Nukem 3D game sources in `ref/duke-game`.
- Articles and books that reproduce Build engine code (code walk-throughs
  of the renderer or of collision). Their facts reach the clean side only
  through `docs/specs/`.
- The Blood executables and their relatives: `BLOOD.EXE`, the Fresh Supply
  executable and its `.kpf` archives, any disassembly, decompilation,
  symbol list or memory dump made from them, and the leaked Blood alpha
  source.
- Transfusion, ZBlood, BloodCM and other Blood remakes.

The game side's one exception is section 5.

## 4. Allowed to the clean and game sides

- `docs/formats/`, `docs/specs/`, `docs/architecture.md`, this file.
- The data extract `$B64_WORK/data/blood/` (read-only: `*.RFF`,
  `*.ART`, `*.DAT`, `blood.ini`, CD audio tracks, Cryptic Passage maps and
  art). It holds no program code. Inspecting the data files directly is
  allowed and encouraged; report contradictions with a spec to Main.
- The shareware extract `$B64_WORK/data/blood-sw/` (Blood shareware
  v1.11 from its public installer, unpacked by Main without running it;
  read-only: `BLOOD.RFF`, `SOUNDS.RFF`, `GUI.RFF`, `SHARE000.ART`, `*.DAT`,
  `BLOOD.INI`, the three `*.DEM` recordings, the text files). The
  executables were deleted at extraction; the installer itself
  (`docs/formats/src-sw-installer.md`) is in cold storage and is not for
  the clean or game sides, except through the cook's unpacker, which skips
  its executables undecoded. Same rules as the full extract.
- The oracle fixtures `$B64_WORK/fixtures/`: numeric traces, recorded
  call inputs and outputs, and pictures measured from the running oracle.
- libdragon (fork `https://github.com/daevangelion/libdragon`, branch
  `tlbcode`), tiny3d (`https://github.com/daevangelion/tiny3d`) and their
  documentation; public Nintendo 64 hardware documentation.
- Our own MIT code in tr64 (`https://github.com/daevangelion/tr64`), hl64
  (`https://github.com/daevangelion/hl64`) and ac3n64, except their
  `game/` trees and their tools that
  exist only for that game's content. A file that takes code from them
  names the source revision in its header.
- Public interface names of the Build API (the names of the map structures'
  fields and of the functions a Build game calls) as they appear in
  `docs/specs/`. They are the interface between engine and game and are
  used unchanged so the game code ports mechanically. Everything behind the
  interface is this project's own.

## 5. The game reference

`$B64_WORK/ref/nblood-game/` holds NBlood's `source/blood` directory
at one pinned commit, prepared by a dirty agent, with every file that is
not game code under GPL-2.0 removed (list in `ref/nblood-game/MANIFEST`).
Game agents port from it into `game/blood/`. Clean agents never open it.
Game agents never open the rest of the NBlood tree: what an engine function
does is defined by `docs/specs/`, not by NBlood's `source/build`.

`$B64_WORK/ref/sw-game/` holds the Shadow Warrior game sources (the GPL-2.0
3D Realms release of 2005 as maintained in jonof/jfsw, pinned at befcdd0;
vault copy `~/.build64-dirty/sw/jfsw`), `src/` only, with the editor stub, PC
startup, console and config files removed (`ref/sw-game/MANIFEST`,
`excluded.txt`). Game agents port from it into `game/sw/`. Clean agents never
open it. Nobody opens the fork's jfbuild, jfmact or jfaudiolib, or any other
port of the game (VoidSW, SWP, Raze and the eduke32-based trees).

`$B64_WORK/ref/duke-game/` holds the Duke Nukem 3D game sources (the GPL-2.0
3D Realms release of 2003 as maintained in jonof/jfduke3d, pinned at
55c5f95; vault copy `~/.build64-dirty/duke/jfduke3d`), `src/` only, with the
editor stub, PC startup, GRP scanning, console, config and version files
removed (`ref/duke-game/MANIFEST`, `excluded.txt`). Game agents port from it
into `game/duke/`. Clean agents never open it. Nobody opens the fork's
jfbuild, jfmact or jfaudiolib, or any other port of the game (EDuke32,
Rednukem, Chocolate Duke3D, xDuke, Raze, the console versions).

## 6. What a spec may contain

Specs state layouts, units, value ranges, orderings, rounding rules, state
machines and measured behaviour in prose, tables and formulas. They do not
contain original code, pseudo-code that follows the original's control
flow, or its internal names (public interface names per section 4 are
allowed). Every factual claim carries one tag:

| Tag | Meaning |
|---|---|
| `[data]` | checked by parsing the player's data files; the checking script is in the vault or in `test/oracle/` |
| `[oracle <capture>]` | measured from the running oracle |
| `[doc <source>]` | taken from public documentation written for users of the engine or the formats (for example the author's own format and API notes); name the document |
| `[static]` | read from source on the dirty side; not yet confirmed by data or oracle |
| `[n64]` | a rule of the Nintendo 64 hardware from public documentation |

A `[static]` claim that the clean side must implement is to be backed by a
fixture as soon as the oracle can produce one. Measurements override specs.
A clean or game agent that finds a contradiction reports it to Main; the
spec owner updates the spec.

## 7. Enforcement

1. **Permission barrier.** The vault is owned by a sub-uid (100000), mode
   0700. Every tool running as the login user gets `EACCES`. The only way
   in is `podman unshare`, which appears only in dirty-side briefs.
2. **Data split.** Executables and third-party source never leave the
   vault. The data extract and the game reference are produced by
   dirty-side scripts.
3. **Transcript audit.** Before a clean or game agent's commits are merged,
   `tools/wall/audit.py` scans that agent's transcript, including nested
   agents, for vault paths, user-namespace entry, forbidden project names
   and URLs, executable names and disassembler use (and, for clean agents,
   the game reference). A hit means the work is not merged until Main has
   recorded a disposition in `docs/provenance-incidents.md`; a real
   exposure means the slice is re-issued to a fresh agent.
4. **Repository check.** `make provcheck` fails on a missing or wrong SPDX
   line, a game-data-derived file, a file over 256 KiB, or a forbidden
   project name outside this file, `AGENTS.md` and `tools/wall/`. It must
   pass before every commit.

Limit of the guarantee: all agents run as one Unix user on one host with
network access. Steps 1-2 stop accidents; step 3 keeps a deliberate
crossing out of the tree.

## 8. Never committed

Anything that came from the game or was derived from it: data files,
cooked packs, textures, sounds, screenshots of game content, oracle traces
and fixtures, ROMs, ELFs. They live under `$B64_WORK/` (bulk and cold
copies in cold storage). Test inputs in the repository are
synthetic. Exception: a spec may carry short tables of measured numbers
(worked examples and test vectors per section 6); they are part of the
specification, not fixtures.

## 9. Commits

Author and committer `daevangelion
<150335908+daevangelion@users.noreply.github.com>`. `git commit -- <own
paths>` only; never `git add -A`; no rebase, reset, stash or push.
