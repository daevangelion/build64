# Duke Nukem 3D static sectors (rule D)

Which of Duke Nukem 3D's sectors (D30) never change what the engine draws
from them, so that the cook may give them static lists (architecture D25,
`docs/formats/n64-pack.md` 7). Blood's rule is rule B
(`tools/cook/n64_lists.py`), Shadow Warrior's rule S (`sw-static.md`); this
is Duke's, **rule D**, for the 41 maps of the Atomic Edition. Written by
SpecDuke2 (dirty side) from the game reference and oracle measurements.

Tags as in `docs/PROVENANCE.md` 6. `[data]` claims are printed by
`test/oracle/duke/static.py survey` and `rule`; `[oracle static]` names the
fixtures of section 4, made by `static.py measure` with oracle patch
`test/oracle/patches/duke/0030-duke-oracle-static.patch`. A *sector
effector* (SE) is a sprite of tile 1; its *type* is its `lotag`, its
*match* its `hitag`. "Changes" means a change after map start: the tick-0
world (the map file with the game's map-start changes applied) is the base.

## 1. What changes during play

What the engine draws from a sector is as in `sw-static.md` 1: floor and
ceiling heights, slopes, pictures, shades, `pal`, the drawn stat bits 0-8,
panning, `visibility`, and its walls' points, pictures, over-pictures,
shades, `pal`, drawn `cstat` bits 1-5 and 7-9, panning and repeats. Tags,
`extra` and the game's own bits are not drawn. A wall point is shared:
the engine's `dragpoint` moves every wall that meets there.

The game changes these through the mechanisms below [static]. Most are
started by a *match*: a switch, an activator, a master switch, an explosive
or a touched sector fires every effect with the same tag; some run by
themselves from map start (flickering lights, conveyors, waves, subways,
cyclers, electric bolts, force fields, flashing screens).

| Mechanism | Named by | What changes |
|---|---|---|
| rotating sectors, quakes, subways, swinging and sliding doors, reactors, escalators, trains | SE types 0, 2, 5, 6, 11, 14, 15, 16, 26, 30 in the sector | every point of the sector (moved with `dragpoint`, so points shared with neighbours move too); type 0 on a sector of `lotag` 30 also its floor height, types 2 (slope), 5 (ceiling, and the ceiling of its first neighbour with `hitag` 0 and `lotag` below 3), 16 (ceiling), 26 (floor) a height |
| extending bridges | SE type 20 | the two points of the sector nearest the SE (by the engine's approximate distance), moved with `dragpoint`; floor and ceiling panning |
| moving floors and ceilings | SE types 13 (explosive), 17 (transport lift), 18, 19, 21, 22, 25 (piston), 29 (waves), 31, 32, 35 | the sector's floor or ceiling height (29: also slope, aligned to its third wall's neighbour); 13 also the ceiling's parallax bit, picture and shade and the walls' shades |
| force shields | SE type 19 | its sector's ceiling; the walls of its sector with over-picture 230 and their far sides (over-picture and `cstat`); floor and ceiling shade and `pal` of the sectors holding an SE of type 0 with the same match |
| lights | SE types 3, 4 (flicker), 8, 9 (follow a door), 12 (switched) | the sector's floor and ceiling shade and `pal`, its walls' shades and `pal` except walls of `hitag` 1; types 3 and 4 also the far side of walls with `cstat` bit 1, types 8 and 9 the far side of every two-sided wall |
| conveyors | SE types 24, 34 | the sector's floor x panning |
| operated sectors (doors, lifts, platforms) | sector `lotag` (bits 14 and 15 cleared) 9, 16-22, 26, 29 | floor and ceiling heights; 9 (star doors) and 26 the points of single walls of the sector (not with `dragpoint`) |
| touch plates | sprite of tile 3 | its sector's floor height |
| cyclers | sprite of tile 7 (removed at map start) | its sector's floor and ceiling shade, its walls' shades except walls of `hitag` 1, and the far side of those walls with `cstat` bit 1 |
| electric bolts | sprites of tiles 634-637 | their sector's floor and ceiling shade, every few ticks |
| switches | walls showing a switch picture with a non-zero `lotag` | the wall's picture |
| breakable walls | walls showing a breakable picture (screens, vending machines, tech walls, wall lights, pin-ups) or over-picture (mirror 560, force fields 663-665 and 230, fan 407, glass 503, stained glass 510) | picture, over-picture, `cstat`; fan and glass also the far side; force fields animate their over-picture and panning from map start |
| ceiling lights | ceilings showing 120, 122, 124, 701, 703, 705 | the ceiling picture when shot |
| fan shadows | a fan sprite (407) in a sector whose floor shows 412 | the floor picture when the fan is shot |
| moving clouds (`duke-view.md` 6.3) | parallaxed ceilings showing 79 | ceiling panning, written by the view |

Not table changes [static]: animated tiles (tile contents), view screens
(a tile, `duke-view.md` 4), the palettes and tints (the whole screen),
mirrors (set up at map start, in the tick-0 world). Sprites are never
listed.

## 2. Rule D (cook rule)

Input: the map file as the cook holds it. Every test reads only sector,
wall and sprite fields of that map. Output: three bits per sector, as
`sw-static.md` 2.

| Bit | Meaning | The sector is marked by |
|---|---|---|
| **listed** | nothing the engine draws from it changes after map start; the cook may give it static lists | no clause |
| **geometry-still** | its outline and heights never change (texture, shade or `pal` may) | no clause of group G |
| **heights-still** | its floor and ceiling heights and slopes never change | no clause with an H |

Clauses. "Its points" are the first points of the walls named; a clause
that names points also marks, through clause D, every sector that owns a
wall `dragpoint` moves with them.

| Clause | Group | Marks |
|---|---|---|
| O SE moving points | G; H for types 2, 5, 16, 26, and type 0 in a sector of `lotag` 30 | the sector of every SE of type 0, 2, 5, 6, 11, 14, 15, 16, 26 or 30; all its points; for type 5 also the first neighbour (wall order) with `hitag` 0 and `lotag` below 3 (G, H) |
| B SE bridges | G | the sector of every SE of type 20; the first points of the two walls of that sector nearest the SE by the engine's approximate distance (`FindDistance2D`, `build-math.md`; ties by wall index) |
| V SE moving heights | G, H | the sector of every SE of type 13, 17, 18, 19, 21, 22, 25, 29, 31, 32 or 35 |
| X SE force shields | G, H for the SE's own sector | for every SE of type 19: also the sector across each wall of its sector with over-picture 230, and the sector of every SE of type 0 with the same match (G: neither) |
| S operated sectors | G, H | every sector whose `lotag` with bits 14 and 15 cleared is 9, 16, 17, 18, 19, 20, 21, 22, 26 or 29 |
| T touch plates | G, H | the sector of every sprite of tile 3 |
| D moved points | G | every sector owning a wall that the engine's three-argument `dragpoint` (`build-collision.md` 10) moves when it moves a point named by O or B |
| E SE lights | - | the sector of every SE of type 3, 4, 8, 9 or 12; for types 3 and 4 also the sector across each two-sided wall of its sector with `cstat` bit 1 (value 2); for types 8 and 9 the sector across each two-sided wall whose far wall's `hitag` is not 1 |
| C cyclers | - | the sector of every sprite of tile 7; also the sector across each two-sided wall of that sector with `cstat` bit 1 (value 2) and `hitag` other than 1 |
| L electric bolts | - | the sector of every sprite of tiles 634-637 |
| P SE panning | - | the sector of every SE of type 24 or 34 |
| W walls | - | every sector owning a wall that shows a switch picture with `lotag` != 0, a breakable picture, or a breakable over-picture; also the sector across a wall whose over-picture is 407, 503 or 510 |
| K ceiling lights | - | every sector whose ceiling shows 120, 122, 124, 701, 703 or 705 |
| F fan shadows | - | the sector of every sprite of tile 407 whose floor shows 412 |
| R moving clouds | - | every sector whose ceiling is parallaxed and shows 79 |

Switch pictures [static]: 130-141, 146-149, 162-171, 712, 713, 860-865,
1111, 1112, 1122, 1123, 1142, 1143. Breakable pictures [static]: 120, 122,
124, 263-275, 293, 297, 299, 301, 305-307, 701, 703, 705, 806, 867, 1212,
1215, 1280, 1289, 1298, 3370, 4120, 4123, 4125, 4127-4134, 4136, 4138,
4140, 4142, 4181. Breakable over-pictures [static]: 230, 407, 503, 510,
560, 663-665.

The rule is conservative by design: it marks what a mechanism *can*
change, whether or not a given play fires it. Every clause reads only the
map.

The reference implementation is `rule_d` in `test/oracle/duke/static.py`
(dirty side; the clean cook implements the table above, and the fixtures
of section 4 give its expected output per sector).

### 2.1 Which bit the cook uses for lists

As `sw-static.md` 2.1: flickering lights (SE type 4, [data] 560 in 34
maps), cyclers and bolts change shades from map start, so the cook lists
sectors with **listed** = 1 and writes the per-sector bits of its rule
table as rule B's (bit 0 "may be baked" = listed, bit 1 "heights never
move" = heights-still). An engine that reads picture, shade, `pal`,
panning and stat bits live for every draw may use **geometry-still**
instead (section 3 gives both shares).

## 3. Measured coverage

All 41 maps, three runs each at skill 3 with the player in god mode
(section 4): `idle` 3,600 ticks of zero input, `sweep` 3,600 ticks with
every match, operated sector, wall and ceiling fired three times, `draw`
one whole frame (3D view and 2D layer) from the start [oracle static]. A
sector *changed* when any drawn field of it or of one of its walls changed
in any run.

**Misses: 0 on every map** for each of the three bits: no changed sector
is listed, no sector whose geometry changed is geometry-still, no sector
whose heights or slopes changed is heights-still [oracle static].

| Maps | Sectors | Listed by rule D | Never changed | Geometry-still by rule D | Geometry never changed | Heights-still by rule D | Heights never changed |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 41 | 14,680 | 7,941 (54.1%) | 8,661 (59.0%) | 11,426 (77.8%) | 11,957 (81.5%) | 12,278 (83.6%) | 12,793 (87.1%) |

Rule D lists 91.7% of the sectors that never changed; the rest are
sectors a mechanism could change that these runs did not (mostly touch
plates, which need a player on them, and walls that can break or switch
but were not changed by this sweep's hit, section 4). Lowest listed shares:
`E2L7` 32.8%, `E1L6` and `E2L2` 36.7%, `E2L3` 37.8%; highest `E1L8` 100%
(8 sectors), `E3L9` 93.3% (15), `E2L11` 78.6%, `E4L9` 70.2% [oracle
static].

By run [oracle static]: `idle` changes 2,644 sectors (18.0%; geometry
2.5%, shade 11.0%): Duke's maps flicker and move from map start (SE type 4
lights, cyclers, conveyors, subways, force fields, flashing screens).
`sweep` changes 5,984 (40.8%; geometry 18.5%, shade 18.3%). `draw` changes
the 35 cloud sectors of `E4L1` (ceiling panning, `duke-view.md` 6.3) and
nothing else. Against Blood's 97% (D25): Duke's geometry changes are far
more common, and its shades change from map start in a tenth of all
sectors, so the **listed** share (54%) is what the cook gets; an engine
that reads textures and shades live would get **geometry-still** (78%).

Per clause [oracle static] (a sector counts once per clause that marks it;
"only" = marked by no other clause):

| Clause | Sectors marked | Of them changed | Marked by it only | Of those never changed |
|---|---:|---:|---:|---:|
| O SE moving points | 475 | 412 | 0 | 0 |
| B SE bridges | 36 | 36 | 0 | 0 |
| V SE moving heights | 1,113 | 1,092 | 834 | 21 |
| X SE force shields | 0 | 0 | 0 | 0 |
| S operated sectors | 806 | 798 | 669 | 8 |
| T touch plates | 393 | 142 | 245 | 243 |
| D moved points | 1,021 | 896 | 311 | 60 |
| E SE lights | 1,903 | 1,884 | 1,246 | 17 |
| C cyclers | 843 | 818 | 612 | 25 |
| L electric bolts | 39 | 27 | 16 | 12 |
| P SE panning | 402 | 402 | 321 | 0 |
| W walls | 1,254 | 987 | 847 | 264 |
| K ceiling lights | 160 | 160 | 42 | 0 |
| F fan shadows | 0 | 0 | 0 | 0 |
| R moving clouds | 35 | 35 | 35 | 0 |

**Negative controls** (`static.py check`): leaving out one clause misses
changed sectors (sectors missed, once per bit): O 1,305, B 108, V 2,928,
S 2,230, T 6, D 642, E 1,229, C 587, L 4, P 321, W 583, K 42, R 35 [oracle
static]. Clauses X and F mark no sector of these maps [data] (no SE of
type 19; no fan sprite over a floor showing 412), so their controls cannot
miss here; they follow the game's code [static] and matter only to user
maps.

The first measurement, with clause C marking only the cycler's own
sector, missed 18 sectors in 5 maps (`E1L7`, `E2L1`, `E2L2`, `E2L3`,
`E4L9`): wall shades on the far side of walls with `cstat` bit 1, which the
cycler also writes [oracle static]; the clause above includes them.

Clause survey of the map files [data] (`static.py survey`; sectors marked,
maps where the clause marks any):

| Clause | Sectors (maps) |
|---|---:|
| O SE moving points | 475 (36) |
| B SE bridges | 36 (10) |
| V SE moving heights | 1,113 (39) |
| X SE force shields | 0 (0) |
| S operated sectors | 806 (38) |
| T touch plates | 393 (39) |
| D moved points | 1,021 (37) |
| E SE lights | 1,903 (37) |
| C cyclers | 843 (32) |
| L electric bolts | 39 (9) |
| P SE panning | 402 (22) |
| W walls | 1,254 (38) |
| K ceiling lights | 160 (22) |
| F fan shadows | 0 (0) |
| R moving clouds | 35 (1) |

## 4. Fixtures

`$B64_WORK/fixtures/duke/static/`, made by `test/oracle/duke/static.py
measure` on the oracle with patch
`test/oracle/patches/duke/0030-duke-oracle-static.patch` (its header names
the job commands; `check` re-reads everything and runs the negative
controls, `verify` measures again and compares byte for byte).

| Path | Content |
|---|---|
| `static/<FILE>.changes` | every sector and wall whose drawn fields changed, per run (below) |
| `static/<FILE>.rule` | rule D on the map: per sector `index listed geometry-still heights-still clauses` (1 = the bit holds; clauses = the letters of section 2 that mark it, `-` none) |
| `manifest/static.json` | the oracle build (commit, patches with SHA-256, flags, compiler, binary SHA-256), the GRP's SHA-256, skill, ticks, picture size, per map: counts, the sweep's jobs and left-out items, the `.changes` file's size and SHA-256 |

**Runs** (each from a fresh map start at skill 3, single player, god
mode, so the player survives the monsters and the sweep's explosions):

- `idle`: 3,600 ticks of zero input; effectors, lights, cyclers,
  conveyors and force fields run on their own, monsters act.
- `sweep`: at ticks 0, 1,200 and 2,400 the oracle fires, through the
  game's own functions: every value 0..32767 used as a tag of a sprite, a
  wall or a sector, as a switch of that `lotag` would (the effectors of
  that match the switch code starts, the activators, force fields and
  master switches of that tag; values above 0 only) and as an explosive of
  that `hitag` detonating would (the effectors it starts); every sector
  operated as player 0 opening it, with the effectors a master switch in it
  starts and a force shield in it hit; every wall hit by a rocket at its
  midpoint, halfway up the sector across it; every ceiling hit; every fan
  sprite hit. 3,600 ticks in all. Four jobs: everything at once, then
  matches, sectors and walls each alone; a job the game ends itself is
  split in halves down to single items, which are left out and named in
  the header. On `E2L8` the combined job ended the game and is left out;
  the separate jobs ran (the walls range in three parts); no single item was
  left out on any map [oracle static].
- `draw`: after 30 ticks, one whole frame (`pic2d` of patch 0010: the 3D
  view and the 2D layer, 16 passes) from the player's start; the tables
  are compared with the tables at the start of every `drawrooms` call of
  the frame (the engine hook of patch 0001) and once more after it.

**`.changes` layout**, text, as `sw-static.md` 4: header lines start with
`#` (`# build64 duke-static changes: map <FILE>.MAP sectors <n> walls
<n>`, then one `# run <run> ...` line per run); then one line per changed
element and run, `<run> s <sector> <mask> <first>` or `<run> w <wall>
<mask> <first>`: mask in hex, the OR of every change seen; first = ticks
done when it was first seen (for `draw`: 0 during a draw, 1 only after
the last). The mask bits are `sw-static.md` 4's.

82 files, 1.1 MB. Two measurements give the same `.changes` files byte for
byte on all 41 maps [oracle static].
