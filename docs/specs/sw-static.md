# Shadow Warrior static sectors (rule S)

Which of Shadow Warrior's sectors (D28) never change what the engine draws
from them, so that the cook may give them static lists (architecture D25,
`docs/formats/n64-pack.md` 7), in place of the estimate `sw-data.md` 8
promised. Blood's rule is rule B (`tools/cook/n64_lists.py`); this is
Shadow Warrior's, **rule S**, for all three games (`sw`, `td`, `wt`, 76 map
files). Written by SpecSwStatic (dirty side) from the game reference and new
oracle measurements.

Tags as in `docs/PROVENANCE.md` 6. `[data]` claims are printed by
`test/oracle/sw/static.py survey` and `rule`; `[oracle static]` names the
fixtures of section 4, made by `static.py measure` with oracle patch
`test/oracle/patches/sw/0030-sw-oracle-static.patch`. Map names are
`game:FILE` as in `sw-cook.md`. A *marker* is a sprite of tile 2307; its
*kind* is its `hitag`, its *match* its `lotag` (as in `sw-view.md`).
"Changes" means a change after map start: the tick-0 world (the cooked map
with the game's map-start changes applied) is the base.

## 1. What changes during play

What the engine draws from a sector: its floor and ceiling (`floorz`,
`ceilingz`, `floorheinum`, `ceilingheinum`, picture, shade, `pal`, the drawn
`floorstat`/`ceilingstat` bits 0-8, panning, `visibility`) and its walls
(points `x`, `y`, `picnum`, `overpicnum`, `shade`, `pal`, the drawn `cstat`
bits 1-5 and 7-9, panning, `xrepeat`/`yrepeat`). Tags, `extra` and the
game's own stat bits are not drawn. A wall point is shared: moving a point
changes the walls of every sector that meets there.

The game changes these through the mechanisms below, each named in the map
by a marker kind, a sector `lotag` or a wall `lotag` or picture [static].
Almost all of them are started by a *match*: a switch, trigger sector, shot
target or track event fires every effect whose marker carries the same
match value; some run by themselves from map start (sector objects on
tracks, timed lifts, lights, panning, sine waves).

| Mechanism | Named by | What changes |
|---|---|---|
| sector objects (vehicles, trains, boats, moving platforms, spinning rooms) | two bound markers, kinds 500 + 5k and 501 + 5k (k = 0..19); the sectors inside their box move as one object along a track or under a player | every point of those sectors (points on the object's outer loop move with the sectors around them), their floor heights (track height changes, bobbing, sinking), floor slopes and floor picture and shade when the object sinks |
| lifts and z-doors | marker kind 92 in the sector | the floor or ceiling height of the marker's sector |
| spikes | marker kind 106 | the floor or ceiling slope and height of the marker's sector |
| rotating doors | marker kind 143 (pivot: kind 144) | every point of the marker's sector, rotated about the pivot; points shared with other sectors move with them |
| sliding doors | marker kind 145 | the points of the walls of the marker's sector whose `lotag` is 220 to 223 (left, right, up, down): a one-sided such wall moves its own points and those of the wall stored just before it (index - 1, which may be in another sector), a two-sided one moves its two points together with every wall joined there |
| wall movers | marker kind 103 or 104 | every wall whose first point is at the marker's x, y: its point, its picture and shade, and the picture and shade of the wall before it in its loop |
| changers | marker kind 146 | the marker's sector's floor or ceiling: picture, height, slope, shade, `pal`, and the sector's `visibility` |
| exploding floors and ceilings | marker kind 57 | the marker's sector: its ceiling drops to the floor at map start and returns, with slopes, when the match fires |
| copies | marker kind 58 (destination; source kind 59) | the destination sector's heights, slopes, pictures, shades, `pal`, panning, stat, `visibility`, and every wall of its first loop, including the far side of its two-sided walls |
| lights | marker kind 108 or 109 | shade (and `pal` unless the marker's `extra` bit 11) of the marker's sector's floor, ceiling and walls; with `extra` bit 10 also the far side of its two-sided walls |
| floor and ceiling panning | marker kind 19 (floor) or 21 (ceiling) | the panning of the marker's sector |
| wall panning | marker kind 23 | the panning of the first wall a level ray from the marker along its `ang` hits (found at map start) |
| sine-wave floors and ceilings | sector `lotag` 400-419 (floor), 420-439 (ceiling), 440-459 (both) | heights and slopes of those sectors |
| sine-wave walls | wall `lotag` 300 or 301, up to the wall of `lotag` 302 or 303 along `point2` | the points of those walls, with every wall joined there |
| breakable walls | wall `lotag` 307 in the map; at map start also every wall whose picture, or masked (`cstat` bit 4) over-picture, is in the break table of section 2 | picture or over-picture, `cstat` drawn bits; for a broken over-picture or a wall with a `hitag`, also the far side |
| overlap view (`sw-view.md` 3.2) | markers kind 110 and 111 | in the overlap view only: floor or ceiling height, slope and picture of the marker's sector |
| surface overrides (`sw-view.md` 4.2) | marker kind 136 | picture and drawn stat bits of the marker's sector's floor or ceiling, in the frame's own view |
| floors drawn flat (`sw-view.md` 4.3) | marker kind 99 | the slope bit of the marker's sector's floor, in every view |

Not table changes [static]: animated tiles and the lava tile the game
rewrites (tile contents, `sw-sim.md` 5), TV-camera screens (a tile,
`sw-view.md` 5.4), night vision and the other palette fades (the whole
screen, `sw-sim.md` 4.3), mirrors (set up at map start, in the tick-0
world). Sprites are never listed.

## 2. Rule S (cook rule)

Input: the map as the cook holds it, after the sector-group shift of
`sw-cook.md` 2 (walls, sprites and markers at their shifted positions).
Every test reads only sector, wall and sprite fields of that map; markers
are read whatever their `statnum`. Output: three bits per sector.

| Bit | Meaning | The sector is marked by |
|---|---|---|
| **listed** | nothing the engine draws from it changes after map start; the cook may give it static lists | no clause |
| **geometry-still** | its outline and heights never change (texture, shade or `pal` may) | no clause of group G |
| **heights-still** | its floor and ceiling heights and slopes never change; the upper and lower parts of a neighbour's two-sided walls facing it may be listed | no clause with an H |

Clauses. "Its points" are the first points of the walls named; a clause
that names points also marks, through clause D, every sector that owns a
wall `dragpoint` moves with them.

| Clause | Group | Marks |
|---|---|---|
| O sector objects | G, H | for k = 0..19, each pairing of a marker of kind 500 + 5k (x0, y0) with one of kind 501 + 5k (x1, y1): every sector all of whose wall points satisfy x0 < x < x1 and y0 < y < y1; its points |
| V lifts | G, H | the sector of every marker of kind 92 |
| K spikes | G, H | the sector of every marker of kind 106 |
| C changers | G, H | the sector of every marker of kind 146 |
| E exploding floors and ceilings | G, H | the sector of every marker of kind 57 |
| R rotating doors | G | the sector of every marker of kind 143; its points |
| L sliding doors | G | the sector of every marker of kind 145; for each of that sector's walls with `lotag` 220-223: if one-sided, the sector owning the wall at index - 1; if two-sided, the wall's two points (its own and its `point2`'s) |
| M wall movers | G | every sector owning a wall whose `x`, `y` equal a marker of kind 103 or 104 |
| Y copies | G, H for the destination | the sector of every marker of kind 58, and every sector across the two-sided walls of its first loop (from `wallptr` along `point2` back to `wallptr`; group G but not H for those) |
| S sine waves | G, H for floors | every sector of `lotag` 400-459; every sector owning a wall of `lotag` 300 or 301, and the points of that wall and the walls after it along `point2` up to (not including) the first wall of `lotag` + 2 |
| F overlap view and flat floors | G, H | the sector of every marker of kind 110, 111 or 99 |
| D moved points | G | every sector owning a wall that the engine's three-argument `dragpoint` (`build-collision.md` 10) moves when it moves a point named by O, R, L or S |
| G lights | - | the sector of every marker of kind 108 or 109; if the marker's `extra` has bit 10 (1024), also every sector across its two-sided walls |
| P floor and ceiling panning | - | the sector of every marker of kind 19 or 21 |
| N wall panning | - | for every marker of kind 23: its sector and every sector a level ray from (x, y) along its `ang` (Build angle, 2048 per turn) enters through two-sided walls, up to the first one-sided wall |
| U surface overrides | - | the sector of every marker of kind 136 |
| W breakable walls | - | every sector owning a wall with `lotag` 307, a picture in the break table, or `cstat` bit 4 and an over-picture in the break table; also the sector across such a wall when it is the over-picture case or the wall's `hitag` > 0 |

Break table (pictures) [static]: 1, 60, 82, 253, 254, 282, 283, 297, 299,
318, 486, 487, 628, 630, 633, 634, 637, 640, 641, 665, 742, 743, 750, 2667,
2676, 2677, 2687, 2688, 2732, 2769, 2777, 2778, 2801, 2804, 2807, 2810,
3336, 3337, 3350-3353, 3385, 3389, 3393, 3397, 3401, 3405, 3409, 3413,
4885, 4887, 4890-4897, 4902, 4917, 4970, 5078, 5080, 5083, 5086, 5089.

Clause N's ray, as the fixtures settle it [oracle `static/*/*.rule`, all 76
maps, SwCook5 2026-12-06]: within each sector the ray takes the first wall it
hits beyond the point where it entered that sector; a hit on either end point
of a wall counts as a hit on that wall; the marker's height is ignored (the
ray is level in x and y only); a marker standing exactly on a wall (as on
`$DOZER`) enters the sector across that wall at once.

The rule is conservative by design: it marks what a mechanism *can* change,
whether or not a given play fires it (a sector object nobody drives, a lift
behind a locked door, a light that only flickers when switched). Every
clause reads only the map; nothing depends on play.

The reference implementation is `rule_s` in `test/oracle/sw/static.py`
(dirty side; the clean cook implements the table above, and the fixtures of
section 4 give its expected output per sector).

### 2.1 Which bit the cook uses for lists

Blood's rule B lists a sector when its geometry never changes and relies on
the lists' texture hash to drop lists whose pictures or shades change. In
Shadow Warrior shades change continuously in many sectors (lights flicker
from map start, section 3), so lists of such sectors would be cooked, read
and then dropped. Recommendation: the cook lists sectors with **listed** = 1
and writes the per-sector bits of its rule table as rule B's: bit 0 "may be
baked" = listed, bit 1 "heights never move" = heights-still. If the engine
instead reads the key fields (picture, shade, `pal`, panning, stat bits)
live for every draw, **geometry-still** may replace listed (section 3 gives
both shares).

The overlap view's far surfaces (clause F, kinds 110 and 111) change only
inside the overlap view, which the engine draws from the game's
`over_sects` (`sw-view.md` 3.6). An engine that draws those sectors without
lists in the overlap pass only could keep their lists for the frame's own
view; section 3 gives the share this would add.

## 3. Measured coverage

All 76 map files (28 `sw`, 16 `td`, 32 `wt`), three runs each at skill 3
(section 4): `idle` 3,600 ticks of zero input, `sweep` 3,600 ticks with
every match, lift, door and breakable wall fired three times, `draw`
pictures from every view and override marker [oracle static]. No sweep job
had to leave anything out on any map. A sector *changed* when any drawn
field of it or of one of its walls changed in any run.

**Misses: 0 on every map** for each of the three bits: no changed sector
is listed, no sector whose geometry changed is geometry-still, no sector
whose heights or slopes changed is heights-still [oracle static].

| Game | Maps | Sectors | Listed by rule S | Never changed | Geometry-still by rule S | Geometry never changed | Heights-still by rule S | Heights never changed |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| `sw` | 28 | 10,977 | 6,374 (58.1%) | 6,763 (61.6%) | 8,015 (73.0%) | 8,739 (79.6%) | 8,490 (77.3%) | 9,202 (83.8%) |
| `td` | 16 | 9,641 | 8,260 (85.7%) | 8,406 (87.2%) | 8,624 (89.5%) | 8,781 (91.1%) | 8,797 (91.2%) | 8,900 (92.3%) |
| `wt` | 32 | 14,315 | 9,475 (66.2%) | 10,016 (70.0%) | 11,107 (77.6%) | 11,959 (83.5%) | 11,664 (81.5%) | 12,448 (87.0%) |
| all | 76 | 34,933 | 24,109 (69.0%) | 25,185 (72.1%) | 27,746 (79.4%) | 29,479 (84.4%) | 28,951 (82.9%) | 30,550 (87.5%) |

Rule S lists 95.7% of the sectors that never changed; the rest are
sectors a mechanism could change that these runs did not (section 2: the
rule marks what can change). Lowest listed shares: `wt:$DMSHRIN` and
`wt:WDDM03` 18.2% (44 sectors), `sw:$DOZER` and `wt:$DOZER` 23.8%,
`sw:$BATH` 29.8%, `sw:$SHRINE` 30.4%; highest `sw:SHOTGUN` 98.8%,
`td:TANK` 98.7% [oracle static].

Against Blood's 97% (D25): Blood's figure counts geometry only, over
campaign play. In Shadow Warrior's `idle` runs alone, 1.6% of all sectors
change geometry (`sw` 2.8%, `td` 0.4%, `wt` 1.5%), a figure like Blood's,
but 9.4% change shade from map start on (lights; `sw` 17.0%) and 11.1%
change something. With the sweep, 11.5% change geometry and 24.5% change
something; the pictures move or override 4.6% (overlap view, overrides,
flat floors) [oracle static]. The rule's share is set by what can change,
so it is the sweep's that it tracks.

Per clause [oracle static] (a sector counts once per clause that marks it;
"only" = marked by no other clause):

| Clause | Sectors marked | Of them changed | Marked by it only | Of those never changed |
|---|---:|---:|---:|---:|
| O sector objects | 1,081 | 518 | 0 | 0 |
| V lifts | 1,857 | 1,811 | 1,440 | 46 |
| K spikes | 85 | 81 | 40 | 4 |
| R rotating doors | 231 | 227 | 0 | 0 |
| L sliding doors | 237 | 236 | 188 | 1 |
| M wall movers | 211 | 210 | 57 | 1 |
| C changers | 195 | 195 | 0 | 0 |
| E exploding floors and ceilings | 494 | 482 | 413 | 12 |
| Y copies | 1,381 | 1,120 | 753 | 261 |
| S sine waves | 97 | 97 | 31 | 0 |
| F overlap view, flat floors | 1,712 | 1,667 | 1,172 | 44 |
| D moved points | 1,648 | 1,026 | 167 | 53 |
| G lights | 4,037 | 3,984 | 2,516 | 53 |
| P floor and ceiling panning | 166 | 124 | 75 | 0 |
| N wall panning | 138 | 58 | 18 | 12 |
| U surface overrides | 63 | 63 | 2 | 0 |
| W breakable walls | 1,283 | 1,263 | 830 | 20 |

Of the 217 sector-object boxes clause O forms, 91 saw no change to any of
their sectors in any run; they hold 410 of O's unchanged sectors [oracle
static]. 221 of Y's 261 unchanged sectors are the ones across a copy
destination (marked for the far side of its walls), whose walls these runs
left as they were; 40 are destinations [oracle static].

**Negative controls** (`static.py check`): leaving out any one clause
misses changed sectors (count: sectors missed, once per bit): O 521, V
4,529, K 136, R 558, L 413, M 178, C 22, E 1,312, Y 1,278, S 180, F 3,949,
D 287, G 2,463, P 75, N 6, U 2, W 810 [oracle static]. Every clause is
needed.

If the engine drew the overlap view's far surfaces (`over_sects`) without
lists in the overlap pass only (2.1), 1,166 more sectors (3.3%) could be
listed: those marked by clause F alone for a kind-110 or 111 marker whose
tables changed only inside pictures [oracle static].

Clause survey of the map files [data] (`static.py survey`; sectors marked,
maps where the clause marks any):

| Clause | `sw` | `td` | `wt` |
|---|---:|---:|---:|
| O | 448 (20) | 73 (6) | 560 (22) |
| V | 813 (27) | 237 (15) | 807 (26) |
| K | 47 (10) | 1 (1) | 37 (8) |
| R | 94 (12) | 20 (11) | 117 (18) |
| L | 81 (24) | 53 (9) | 103 (24) |
| M | 103 (9) | 18 (1) | 90 (7) |
| C | 115 (11) | 0 (0) | 80 (10) |
| E | 163 (25) | 189 (13) | 142 (22) |
| Y | 603 (17) | 186 (8) | 592 (18) |
| S | 46 (16) | 10 (3) | 41 (11) |
| F | 694 (13) | 227 (5) | 791 (16) |
| D | 683 (21) | 132 (14) | 833 (25) |
| G | 2,258 (23) | 122 (5) | 1,657 (22) |
| P | 114 (10) | 0 (0) | 52 (9) |
| N | 84 (9) | 0 (0) | 54 (7) |
| U | 36 (7) | 6 (1) | 21 (5) |
| W | 320 (18) | 297 (11) | 666 (22) |

Two map files have more than one bound marker of one kind (`wt:$DMWOODS`
and `wt:WDDM02`, three of kind 530 each); clause O pairs every one with
every partner [data].

## 4. Fixtures

`$B64_WORK/fixtures/sw/static/`, made by `test/oracle/sw/static.py
measure` on the oracle with patch 0030 (`static.py` names the patch's job
commands in its header; `check` re-reads everything, `verify` measures
again and compares byte for byte). A `$` in a map file name is written `_`.

| Path | Content |
|---|---|
| `static/<game>/<FILE>.changes` | every sector and wall whose drawn fields changed, per run (below) |
| `static/<game>/<FILE>.rule` | rule S on the map: per sector `index listed geometry-still heights-still clauses` (1 = the bit holds; clauses = the letters of section 2 that mark it, `-` none) |
| `manifest/static.json` | the oracle build (commit, patches with SHA-256, flags, compiler, binary SHA-256), skill, ticks, picture size, per map: counts, the sweep's jobs and left-out items, the `.changes` file's size and SHA-256 |

**Runs** (each from a fresh map start at skill 3, single player):

- `idle`: 3,600 ticks of zero input; the sector objects, timed lifts,
  lights, panning and waves run on their own, monsters act.
- `sweep`: at ticks 0, 1,200 and 2,400 the oracle fires, through the
  game's own functions, every match value the map's sprites, sectors and
  walls use (as a switch would, toggling), operates the lifts, spikes,
  rotating and sliding doors of every sector with no player (so locks do
  not hold), and breaks every breakable wall as an explosion would (without
  the debris); 3,600 ticks in all. Four jobs: everything at once, then
  matches, operated sectors and broken walls each alone (effects fired
  together can block or undo each other); a job the game ends itself is
  split in halves down to single items, which are left out and named in the
  header.
- `draw`: from every sector holding a marker of kind 99, 110-115, 120, 121
  or 136, pictures (patch 0010) at the marker's x, y, halfway between
  floor and ceiling, at angles 0, 512, 1024, 1536 and pitches -99, 100,
  299, and one from the player's eye; the tables are compared with the
  map-start tables at the start of every `drawrooms` call of those
  pictures (the overlap view's far surfaces, the overrides and the flat
  floors are set before and restored after their draw), and once more
  after the last picture.

**`.changes` layout**, text. Header lines start with `#`: `# build64
sw-static changes: game <g> map <FILE>.MAP sectors <n> walls <n>`, then one
`# run <run> ...` line per run (ticks or pictures; for `sweep` also jobs,
matches fired, walls broken, left-out items). Then one line per changed
element and run, `<run> s <sector> <mask> <first>` or `<run> w <wall> <mask>
<first>`: mask in hex, the OR of every change seen; first = ticks done when
it was first seen (for `draw`: 0 during a draw, 1 only after the last).

| Sector mask bit | Field | Wall mask bit | Field |
|---|---|---|---|
| 0x1, 0x2 | `ceilingz`, `floorz` | 0x1, 0x2 | `x`, `y` |
| 0x4, 0x8 | `ceilingheinum`, `floorheinum` | 0x4 | `picnum` |
| 0x10, 0x20 | ceiling, floor picture | 0x8 | `overpicnum` |
| 0x40, 0x80 | ceiling, floor shade | 0x10 | `shade` |
| 0x100, 0x200 | ceiling, floor `pal` | 0x20 | `pal` |
| 0x400, 0x800 | ceiling, floor stat bits 0, 2-8 | 0x40 | `cstat` bits 1-5, 7-9 |
| 0x1000, 0x2000 | ceiling, floor panning | 0x80 | panning |
| 0x4000 | `visibility` | 0x100 | `xrepeat`, `yrepeat` |
| 0x8000, 0x10000 | ceiling, floor stat bit 1 (slope) | 0x200 | `point2`, `nextwall`, `nextsector` |
| 0x20000 | not drawn: tags, `extra`, stat bits 9-15 | 0x400 | not drawn: tags, `extra`, `cstat` bits 0, 6, 10-15 |
| 0x40000 | `wallptr`, `wallnum` | | |

Categories used in section 3: geometry = sector bits 0x1-0x8, 0x8000,
0x10000 and wall bits 0x1, 0x2; texture = sector 0x10, 0x20, 0x400-0x2000
and wall 0x4, 0x8, 0x40-0x100; shade = sector 0x40, 0x80, 0x4000 and wall
0x10; pal = sector 0x100, 0x200 and wall 0x20. A wall's change counts for
the sector that owns it. Bits 0x20000, 0x40000 (sector) and 0x200, 0x400
(wall) are recorded but not drawn.
