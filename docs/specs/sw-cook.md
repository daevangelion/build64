# Shadow Warrior: what the cook does to the picture data

Scope: the transforms the cook applies to Shadow Warrior's maps, tiles and
voxel models (D28) so that the engine draws what the game drew, in answer
to GameSW's questions S4, S6, S7 and S8 of 2026-12-05. The view rules they
serve are in `sw-view.md`; the data facts the game sets at map start are in
`sw-data.md`. Written by SpecSwView (dirty side) from the game reference,
the engine the game was released with, the player's data and the oracle.
Tags as in `docs/PROVENANCE.md` 6; `[data]` claims are printed by
`test/oracle/sw/view.py survey` and `view.py shift`.

Map names below are `game:FILE`: `sw` Shadow Warrior (`SW.GRP`), `td` Twin
Dragon's own 16 maps (`dragon/`), `wt` Wanton Destruction (`WT.GRP`, its 32
maps). 76 map files in all, every one version 7 [data].

## 1. Summary

| # | Transform | Why | Section |
|---|---|---|---|
| 1 | shift the marked sector groups at map load | the game's map start moves them; tick 0 holds the moved world | 2 |
| 2 | sprites with alignment 48 in the file become face sprites | the original's map loader does so | 3 |
| 3 | tile 340 and tiles 6000 to 6007 are empty (0 x 0); tiles 2356 and 2357 are carried empty | the game empties them at map start; openings and mirrors draw nothing | 4 |
| 4 | voxel models numbered by distinct file (59), vertical rows by the pivot rule | 68 script numbers exceed the engine's 64; the original places models by their pivot | 5 |
| 5 | link entries for plain mirrors and for window mirrors | the engine draws reflections and windows from the link table | 6 |
| 6 | sky fields per map from the sky marker; horizon scale 8192 | the game sets them at map start | 7 |
| 7 | the parental-lock table as a small resource, if the option is offered | the swaps are a game setting | 8 |

## 2. The sector-group shift at map load (S4)

Some maps are built with a level drawn somewhere else on the map and moved
over another level at map start, so that two sector groups overlap in x and
y at different heights. The cook applies the move; the game does not.

**Markers.** A sprite of tile 2307 with status 0 in the map file and
`hitag` 202 is a *base* marker, `hitag` 203 an *offset* marker; its
`lotag` (0 to 31) is its slot [static]. Of two markers with the same slot,
the one with the lower sprite index counts (the game walks the sprites from
the highest index down and the later one replaces the earlier) [static].
No map has two in one slot [data].

**Rule** [static]. Walk the slots 0 to 31 in ascending order with a
*current base slot*, initially 0:

1. An empty slot is skipped. A base marker makes its slot the current base
   slot.
2. An offset marker: d = (position of the marker in the current base slot)
   - (position of the offset marker), x and y only, taken from the
   positions as they are at that moment (earlier steps may have moved
   either). The current base slot need not hold a base marker: at slot 0 it
   is whatever marker slot 0 holds (`sw:$WOODS` and `wt:$WOODS` have an
   offset marker in slot 0, which then moves its own group by 0).
3. The group is every sector reached from the offset marker's sector
   through `nextsector` of their walls (breadth first, each sector once).
   Every wall point of the group moves by d, and every sprite whose
   `sectnum` is in the group, the markers included.
4. If the map's start sector is in the group, the start x and y move by d.

Then every marker is deleted by the game (section 2.2). Sectors, sprite
sectors, `nextwall`, `nextsector`, heights and z are not changed.

**Data** [data]. 37 map files have markers (14 `sw`, 7 `td`, 16 `wt`),
58 groups. The start sector is in a moved group in 9 groups. Example
`sw:$BULLET`: base slot 0 (sprite 487), offset slot 1 (sprite 32), d =
(-18944, 38912), 4 sectors (first 149), 52 walls, 39 sprites, start not
moved. `sw:$HIDTEMP` has two offset markers in one group (443 sectors, the
whole map with the start): the group moves twice, and applying the rule a
second time to the result would move it again. On every other map a second
application moves nothing.

**Which file holds what.**

| Source | Group positions | Markers |
|---|---|---|
| map file | as built (not shifted) | present, status 0 |
| cooked map pack | shifted by this rule (walls, sprites, start) | present, status 0, at their shifted positions |
| oracle snapshot `snap/<set>/<run>-t0.snap` and trace record 0 | shifted, and every other map-start change applied | deleted (their slots on the free list or reused) |

Check against the oracle [oracle `snap/swbullet/walk-t0`,
`snap/wtwhirl/walk-t0`]: in `swbullet` the 52 walls the rule moves equal
the tick-0 snapshot (12 other walls differ, all in sectors 420, 423 and 424,
which map start moves for its own reasons); in `wtwhirl` 58 of 58 (the other
differences lie in sectors 253 to 262 and 415). Every moved sprite still
live at tick 0 with the same picture equals the snapshot; the one exception
in each set is the offset marker's slot, deleted and reused by tick 0.
`tdwhirl` and `dmtank` have no markers [data].

### 2.1 Why the cook

The engine's map pack carries geometry the cook derives from positions
(the linked-surface displacements of section 6, the polygons, the static
tile set); positions moved later at run time would leave them stale, and a
shift of whole groups through the engine's moved-wall path would mark
hundreds of sectors as changed for the rest of the map. Polygons are
unaffected (a translation of a whole group keeps every triangulation).

### 2.2 The game's part

On a cooked pack the game's map start must **not** move anything: it still
takes the markers off status 0 and deletes them exactly as before (same
order, so the free list at tick 0 is the oracle's: `sw-oracle-fixtures.md`
6), but applies no displacement to walls, sprites or players. Running the
original move a second time is not a no-op (`sw:$HIDTEMP`).

## 3. Sprites with alignment 48 (S7)

The original's map loader clears `cstat` bits 4 and 5 of every sprite whose
alignment bits are both set (alignment 48 becomes face alignment 0); no
other bit changes [static]. The cook does the same. [data] 10 map sprites
have alignment 48: `sw:$HIDTEMP` 1, `sw:$OUTPOST` 6, `sw:TANK` 3.
[oracle `snap/dmtank/duel-t0`] `sw:TANK` sprites 73 and 75 have `cstat` 305
in the file and 24833 at tick 0 (305 - 48, plus two bits the game sets);
no live sprite of the snapshot has alignment 48. The two faults GameSW saw
at `tank.map`'s map start are hitscans meeting these sprites before the
rule; with the rule the engine's queries never see alignment 48 on a real
sprite (`sw-view.md` 7.4).

## 4. Tiles that draw nothing (S4, S6)

| Tile | In the ART files | At run time | Cook |
|---|---|---|---|
| 2356, 2357 (openings) | 0 x 0 in all three games [data] | unchanged | carry as empty; every map that names 341 or 342 needs them in its tile set (the game turns those into 2356 and 2357 at map start, `sw-view.md` 3.1) |
| 340 (mirror) | 128 x 128 [data] | made 0 x 0 at every map start [static] | empty in every Shadow Warrior tile set. [data] 159 wall over-pictures and 8 wall pictures name it; outside mirror walls and the sectors behind them it is named 69 times, all invisible in the original |
| 6000 to 6007 (mirror labels) | absent in `sw` and `wt`; 6000 is 0 x 0 in `td` [data] | 0 x 0, given to mirror walls and to the sectors behind them at map start [static] | empty entries, in the tile set of every map with a mirror (6000 + k for its k-th mirror, section 6) |
| 3830 to 3837 (camera screens) | 128 x 128 [data] | 0 x 0 at map start when a TV camera uses it, 128 x 128 once the camera has drawn into it [static] | carry the ART pictures (`sw-view.md` 5.4) |

"Empty" is the store's empty format (`B64_TILE_EMPTY`): a surface, wall or
sprite showing it draws nothing and writes no depth.

## 5. Voxel models (S7)

The cook already turns `SWVOXFIL.TXT` (lines `tile number file`, `#`
comments) into the model section of `docs/formats/n64-models.md`
(`tools/cook/shadow`). Two changes:

**Numbering.** The script gives 68 voxel numbers (0 to 67) for 59 distinct
KVX files: `OLDKEY.KVX`, `TECHKEY.KVX` and `KEYCARD.KVX` are listed four
times each under different numbers [data]. The engine refuses a model
section with more than 64 model numbers (`n64-models.md` 2). The game never
uses a voxel number other than through the tile [static] (`sw-view.md`
7.1), so the cook numbers the models itself: model k = the k-th distinct
file (names compared in upper case) in the order of first appearance in the
script (0 to 58), and every tile row names its file's model. The script is
the same file in all three games [data].

**Vertical rows.** The original places a model by its pivot, not by its
middle [static]: with `t = 4 * yrepeat` z units per voxel and `zpivot` the
KVX header's value / 256 (voxels), voxel row Z (0 at the top) of an entry
at height z with y offset yo (`sw-view.md` 7.1) lies at

- centred sprite (`cstat` bit 7): `z - yo * t + (Z - zpivot) * t`;
- otherwise: `z - yo * t + (Z - 2 * zpivot) * t`.

So the cook writes the record's centred row as `zpivot * 16` and its
not-centred row as `2 * zpivot * 16` (both rounded), in place of `zsiz * 8`
and `(zsiz / 2 + zpivot) * 16`. They agree with Blood's rule whenever
`zpivot = zsiz / 2`; [data] 12 of the 59 Shadow Warrior models differ
(`MEDKIT SHOTGUN SHTGAMMO NITEVIS RAILGUN UZISIDE SHADOW MINE MINE2 MINE3
SWITCH3A SWITCH3B`, by 0.5 to 2 voxels), and 2,559 of 2,604 `sw` map
sprites with a voxel tile are not centred. Horizontal placement (pivot
column on the position) is Blood's.

## 6. Mirror and window links (S6)

A wall is a mirror when, in the map file, its `overpicnum` is 340, `cstat`
bit 5 is set, `nextsector` is a sector, and that sector's floor is not
parallaxed (`floorstat` bit 0 clear) [static]. Mirror k (0, 1, ... in
ascending wall order) gets tile 6000 + k at run time. A mirror whose wall
`lotag` is 306 is *magic*: its camera is the sprite with `hitag` 1000 and
`lotag` equal to the wall's `hitag` (exactly one in every map [data]); the
camera's `extra` bit 6 set makes it a TV camera, clear a window.

| Kind | Link entry (`n64-map.md` 3) |
|---|---|
| plain | surface 2, `sector` = the wall's own sector, `target` = the wall, displacement 0 (as Blood's) |
| window | **new** surface 3: `sector` = the wall's own sector, `target` = the wall, displacement (dx, dy, 0) with dx = camera x - mx, dy = camera y - my, where (mx, my) is the wall's midpoint, each coordinate the sum of the two ends divided by 2 and truncated toward zero; the u16 after the surface field holds the camera's `sectnum` (the view's forced start sector) |
| TV camera | none (the game draws it, `sw-view.md` 5.4) |

Positions are those after section 2. [data] 43 mirrors in 23 map files:
`sw` 16 (6 plain, 5 windows, 5 TV), `td` 2 plain, `wt` 25 (9 plain, 11
windows, 5 TV); at most 5 in one map (`$SHRINE`), within the game's limit
of 7. Window example [data] `sw:$SHRINE` wall 1628 (mirror 2): camera
sprite 1342 in sector 477, displacement (11008, 35136).

## 7. Sky fields (S8)

Per map, for the core header [static]:

- `pskybits` = the `lotag` of the map's sky marker (tile 2307, `hitag` 46),
  else 0. Every `pskyoff` entry 0. `parallaxtype` 1.
- Horizon scale 8192 (65536 = 1), or the marker's `ang` when that is above
  2048. **New header field** (Blood: 65536).

[data] 48 of the 76 map files have a sky marker (two in `$RUSH` of `sw` and
`wt`, with equal values): `lotag` 1 in 39, 2 in `sw:$PLAX1`, `sw:$REFINER`,
`sw:$SEABASE`, `td:$NEWMINE`, `wt:$REFINER`, `wt:$SEABASE`, 0 in
`td:$GARDEN`, `td:$REFINER`, `td:$WHIRL`; `ang` is 1536 or 384, never above
2048, so the scale is 8192 in every map. Measured: `sw-view.md` 6. This
replaces `sw-data.md` 1's "one tile per panorama" for maps with a marker.

The game keeps the scale it last set across maps (a marker with `ang` above
2048 would change it for the rest of the session); no shipped map does it,
so the cook writes the map's own value.

## 8. Parental lock (S7)

`SWPLOCK.TXT` (the same file in all three games [data]): 296 lines `tile
replacement`; 257 replacements are 6145 (no such tile: the sprite is not
drawn), 39 name another tile. It applies only when the game's parental-lock
option is on, which is off by default [static]; it is a setting, not a cook
transform. If the port offers the option, the cook writes the table as a
resource (u16 pairs, ascending tile) and adds the replacement tiles of every
listed wall, floor and ceiling tile a map names to that map's tile set (the
game swaps wall and sector pictures in the world tables when the option is
switched).

## 9. Fixtures

- `fixtures/sw/snap/*/…-t0.snap` and trace record 0: the shifted world
  (section 2).
- `fixtures/sw/pic/` (`sw-view.md` 9): pictures of openings, mirrors, a
  window, a TV camera, voxels and the sky.
