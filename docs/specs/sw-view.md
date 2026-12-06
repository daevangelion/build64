# Shadow Warrior view

What Shadow Warrior's picture (D28) needs from the engine, in answer to
GameSW's questions S4 to S8 of 2026-12-05: openings between overlapping
levels and the view behind them, water surfaces, mirrors, windows and TV
cameras, voxel models and the sky. Generic drawing rules are in
`build-render.md`, the linked-surface and mirror mechanism in
`docs/design/render.md` 3 and `n64-map.md` 3, Blood's view layer in
`blood-view.md`; this document states what differs. The cook's part is in
`sw-cook.md`. Written by SpecSwView (dirty side) from the game reference,
the engine the game was released with, the player's data and the oracle.

Tags as in `docs/PROVENANCE.md` 6. `[data]` claims are printed by
`test/oracle/sw/view.py survey`; `[oracle pic/<set>/<pose>]` names a
picture fixture of section 9 (its `.view` file holds the values the game's
view code computed for it). "The game" is Shadow Warrior's game code
(`game/sw`), "the engine" build64's. Paragraphs headed "Proposal" are
interface design for the port, not statements about the original.

## 0. Conventions and what is new

- Angles 0..2047, 0 = +x, 512 = +y (y down). z grows downward, 16 z units
  per xy unit; "256 z" is one *z step* below. `horiz` is the game's pitch:
  100 level, larger looks up, range -99..299 [static].
- Map names `game:FILE` as in `sw-cook.md`. Sprite markers are sprites of
  tile 2307; a marker's kind is its `hitag`, its *match* its `lotag`.
- The original draws a frame in this order [static]: (1) the overlap view
  (section 3), (2) every mirror, window and TV camera seen in the previous
  frame (section 5), (3) the frame's own view with the surface overrides of
  section 4, (4) sprites, (5) the 2D layer. Each later step paints over the
  earlier ones except where it draws nothing.

| Need | The engine today | New |
|---|---|---|
| surfaces showing an empty tile draw nothing | empty tile format | the tiles of `sw-cook.md` 4 |
| a view behind openings | per-surface links from the cook, displaced camera, drawn first | one view per frame chosen by the game, far surfaces moved, `game_view_t` fields (3.6) |
| water and other surface overrides | none | per-frame surface overrides (4.4) |
| plain mirrors | link surface 2 | flood stops at the two-sided mirror wall; the viewer's own sprite shows (5.2) |
| windows | none | link surface 3, unflipped, forced start sector (5.3) |
| TV cameras | none | render to tile, or the still picture (5.4) |
| which view the sprite hook serves | none | `game_view_t.pass` (3.6) |
| voxel models | `eng_tile_model`, impostors | the cook's numbering and rows (`sw-cook.md` 5); the game's marking rules (7) |
| sky | `pskybits`, `parallaxtype`, `pskyoff` from the pack | horizon scale (6), type 1 checked |

## 1. Tiles that draw nothing

Tiles 2356 and 2357 are 0 x 0 in the ART files of all three games [data].
At every map start the game makes tile 340 and tiles 6000 to 6007 0 x 0 as
well, and the screen tile of every TV camera (3830 to 3837) 0 x 0 until the
camera first draws into it [static]. A wall, floor, ceiling or sprite
showing one of them draws nothing: the original leaves whatever earlier
steps put in those pixels, and still treats a floor, ceiling or one-sided
wall as closing the view behind it [static]. A parallaxed floor or ceiling
with such a tile shows no sky. The cook carries them empty (`sw-cook.md` 4).

Recommendation: the engine draws nothing and writes no depth for them; what
shows there is the overlap view or the mirror picture drawn before, else the
frame's clear colour (the original shows stale pixels).

## 2. Overlapping levels (S4)

At map load whole sector groups are moved so that two levels overlap in x
and y at different heights; the cook applies the move (`sw-cook.md` 2) and
the map pack, the tick-0 snapshots and trace record 0 all hold the moved
world [oracle snap/swbullet/walk-t0]. Two sectors can therefore contain the
same (x, y): finding a sector needs z (`updatesectorz`), and `inside` alone
answers for both [data].

## 3. Openings and the overlap view (S4, S5)

### 3.1 Opening surfaces, set up at map start

The game's map start, in this order [static]; the results are in the tick-0
snapshot:

1. Every wall whose picture is 341 gets 2356, every wall with 342 gets 2357.
2. Markers with kind 120 ("view through the ceiling"), 121 ("view through
   the floor") and 110 to 115 ("level 1" to "level 6") are put on the game's
   list of view markers. Two markers of kind 120 (or 121) with the same match
   end the game with an error. A sector holding one of these markers is a
   *marked* sector.
3. In every marked sector: a ceiling showing 341 gets 2356 and its parallax
   bit (`ceilingstat` bit 0) set; a floor likewise; a ceiling or floor
   showing 342 gets 2357 (no parallax change). Unmarked sectors keep 341 and
   342, which then draw as the ordinary 64 x 64 tiles [data].

A floor or ceiling showing 2356 is an *opening*. [data] Over the 76 map
files: 90 marker pairs (kinds 120 and 121 with the same match), in 33
files; 6 pairs have different positions for the two markers after the
shift (`sw:$BATH` match 3, `sw:$HIDTEMP` 8 and 9, `td:$SHORE` 7 and 8,
`wt:$HIDTEMP` 1), the others share x and y. Floors and ceilings showing
341 lie in marked sectors except one parallaxed ceiling in each `$NEWMINE`
(`sw`, `wt`) and one floor and one ceiling in each `$WOODS` (`sw`, `wt`):
those stay 341.

### 3.2 The game's choice of the overlap view, per drawn frame

All game-side [static]; the engine receives the result (3.6). The camera
is the frame's (x, y, z, angle, horiz, sector).

1. **Which.** If the camera's sector holds a level-1 marker (kind 110) whose
   `ang` is not 1536, its match m gives a *ceiling view* (the other level is
   above); of several, the first on the game's marker list. Otherwise, if it
   holds a level-2 marker (kind 111) whose `ang` is not 1536, its match gives
   a *floor view* (the other level is below).
   Otherwise there is no overlap view. The original also draws it only when
   tile 2356 was drawn in the previous frame (or a sector carrying a surface
   override of section 4 was); the port need not keep that one-frame lag
   (3.4).
2. **Camera.** Let A be the marker of kind 120 and match m and B the one of
   kind 121 and match m for a ceiling view; swapped (A of kind 121, B of
   120) for a floor view. The view's camera is (x, y) + (B - A) in x and y;
   z, angle and horiz are the frame's.
3. **Start sector.** The sectors that contain the new (x, y) (`inside`) and
   hold a marker of kind 110 to 115 with match m. With exactly two, the one
   with the larger `floorz` is the *lower*, the other the *upper*; the view
   starts in the upper one for a ceiling view, the lower one for a floor
   view. The game tests the two sectors it found last time first, then every
   sector from the highest index down; with more than two it repeats with x
   - 1. With fewer than two the original's start sector is undefined (the
   oracle draws from sector 0: `wt:$HIDTEMP` match 1 from both sides, where
   the far marker's place has a single marked sector); recommendation: no
   overlap view then.
4. **Far surfaces.** For a ceiling view, let F = the `floorz` of B's sector
   and d = |z - F| >> 8 (integer z steps). Every sector holding a marker of
   kind 111 with match m has, for this view only, its floor at
   `F + (d / 128 + 1) * 32768` (integer division), slope 0, and picture 2357
   unless it already shows 2356. For a floor view, F = the `ceilingz` of B's
   sector and every sector holding a marker of kind 110 with match m has its
   ceiling at `F - (d / 128 + 1) * 32768`, slope 0, picture 2357 unless 2356.
   The moved height is a whole number of 128-texel wall repeats from F, so
   the far walls' textures do not shift; it puts the camera inside the far
   level, whose near surfaces then draw nothing. The original restores the
   values after the view.
5. If B is missing (a match with only one of the two markers: `sw:$PLAX1`
   matches 6 and 7 [data]), the original's camera stays where it is and the
   heights come from an unrelated marker's sector; recommendation: no
   overlap view.

Worked examples [oracle pic/bullet/water-above, water-below; pic/tdtank/
shaft-up, shaft-down]:

| Pose (camera z, sector) | View | Match | Start | F | New height | Sectors moved |
|---|---|---|---|---|---|---|
| bullet water-above (1536, 238) | floor | 2 | 149 | 15360 (ceiling of 149) | -17408 | 149 (2356 kept), 478, 480 (to 2357) |
| bullet water-below (40000, 149) | ceiling | 1 | 238 | 16384 (floor of 238) | 49152 | 238 (2356 kept) and 10 others to 2357 |
| tdtank shaft-up (-14848, 249) | ceiling | 4 | 146 | -53248 (floor of 146) | 12288 | 146 (2356 kept) and 8 others |
| tdtank shaft-down (-68096, 146) | floor | 4 | 249 | -57344 (ceiling of 249) | -90112 | 6 openings kept, 4 others |

The displacement is 0 in all four (the shift of `sw-cook.md` 2 already put
the levels one over the other).

### 3.3 Drawing (contract)

1. The overlap view, when the game gives one: flood from the given start
   sector (forced: no search, the camera need not be inside it), camera
   displaced as given, with the far-surface changes of 3.2 step 4 applied to
   this view only, and none of section 4's overrides. Sprites through
   `game_view_sprites` with `pass` = overlap.
2. Depth cleared; mirrors, windows (section 5).
3. The frame's own view with section 4's overrides. Openings (2356), the
   moved far surfaces' 2357 and every other empty tile draw nothing (section
   1), so the overlap view stays visible there; a translucent override
   (section 4) blends over it.

[oracle pic/bullet/water-above] shows the pool's floor through the water
surface tile 780 drawn reverse-translucent over the floor view.

### 3.4 Against Blood's linked surfaces

| | Blood | Shadow Warrior |
|---|---|---|
| what opens | a floor or ceiling with tile 504 and a marker pair, listed by the cook | every opening (tile 2356) seen in the frame |
| how many views | one per visible linked surface (at most four) | at most one per frame, chosen from the camera's sector |
| displacement | partner marker minus own marker, x, y and z | B - A in x and y; z 0 |
| start sector | the link's target | chosen per frame (3.2 step 3), forced |
| far level | drawn as it is | its near surfaces moved below or above the camera and not drawn (3.2 step 4) |
| scissor | the opening sector's columns, its side of the horizon | the original draws the whole screen; the engine may scissor to the columns of the visible openings of the view's side, since its own view covers every other pixel |

The engine draws the overlap view only if an opening of the view's side is
visible in the frame (its own flood knows), which replaces the original's
previous-frame test.

### 3.5 Sprites in the overlap view

In the overlap view the game copies each drawn sprite that stands in a
sector with an opening and comes near it (its top less than 10 z steps
below an opening ceiling, or its bottom less than 10 z steps above an
opening floor) into the sector across, found with `updatesectorz` at that
height; before the frame it does the same for the actors in sectors with a
surface override [static]. The original inserts these copies
as real sprites and deletes them after the frame; the port appends them to
the list in `game_view_sprites` instead (section 8).

### 3.6 Proposal: what the game hands the engine per frame

Added to `game_view_t` (`include/b64/game.h`), filled by `game_view`:

```
int32_t over_sect;        /* start sector of the overlap view, -1 none */
int32_t over_x, over_y;   /* its camera; z, angle, horiz, visibility: the frame's */
int32_t over_side;        /* 0 ceiling view (openings in ceilings), 1 floor view */
int32_t over_z;           /* height of the far surfaces in that view */
int32_t over_count;       /* sectors whose floor (side 0) or ceiling (side 1) is at over_z, */
const int16_t *over_sects;/* flat and not drawn, in the overlap view only; game memory valid until the frame ends */
int32_t surf_count;       /* section 4.4 */
const game_surface_t *surfs;
int32_t pass;             /* set by the engine before each game_view_sprites call: */
                          /* GAME_VIEW_MAIN, _OVERLAP, _LINK, _MIRROR, _WINDOW, _TILE */
```

Blood sets `over_sect` -1 and `surf_count` 0.

## 4. Surface overrides (S4)

### 4.1 Override markers

A marker of kind 136 names a surface to show differently in the frame's own
view [static]: its sector's ceiling when its `clipdist` is 0, floor when 1;
picture = its `lotag`; *code* = the high byte of its `zvel` (0..3). At map
start the game sets bit 15 of that surface's stat (the game's own "blocks
the game's hitscan through the opening") when the code is 0 or 1, or when
the marker's `extra` bit 6 is set (simulation state, in the tick-0
snapshot), and keeps the marker on its own list.

[data] 63 override markers in 13 map files; every one sits on a surface
that was 341 in the file (2356 and parallaxed at run time): picture 780
(water) with code 3 or 2, 4721 with code 2, 5760 (Twin Dragon only) with
code 2, 65 with code 1.

### 4.2 Effect, frame's own view only

For each override marker [static]: the surface shows the marker's picture,
its stat gains `code << 7` (bits 7 and 8: 1 masked, 2 translucent, 3
translucent with the other weights, `build-render.md` 3.2) and loses the
parallax bit. Not in the overlap view or in mirror, window or TV views. Bits
7 and 8 on floors and ceilings: `build-render.md` 3.2 and 5.3 (the
reference engine of Shadow Warrior uses them the same way [static]).

The original changes the table for the draw and then restores only the
picture and the old stat with the parallax bit cleared: after the first
drawn frame the surface's parallax bit stays clear [oracle pic/bullet/*:
`now_stat 0` on sectors 149 and 238, 1 in the tick-0 snapshot]. The oracle's
simulation never draws, so its traces keep the bit; the port must not clear
it in the simulation (section 8).

### 4.3 Sloped floors drawn flat

A marker of kind 99 makes its sector's floor draw without its slope (stat
bit 1 cleared) in every view of the frame [static]. [data] 11 in 5 map files
(`sw:$AUTO`, `sw:$SHRINE`, `sw:$VOLCANO`, `sw:$WHIRL`, `wt:$SHRINE`; 1, 2,
5, 1, 2).

### 4.4 Proposal

```
typedef struct {
  int16_t sector;
  uint8_t ceiling;      /* 0 floor, 1 ceiling */
  uint8_t views;        /* 1: the frame's own view only (4.2); 2: every view (4.3) */
  int16_t picnum;       /* -1: keep */
  uint16_t stat_set, stat_clear; /* drawn with (stat & ~stat_clear) | stat_set */
} game_surface_t;
```

Overrides: views 1, picnum = marker `lotag`, `stat_set = code << 7`,
`stat_clear = 1`. Flat floors: views 2, picnum -1, `stat_clear = 2`. The
engine applies them to what it draws and never writes the world tables.

## 5. Mirrors, windows and TV cameras (S6)

### 5.1 Set-up at map start

The cook finds mirrors in the map file (`sw-cook.md` 6). At map start the
game gives mirror k (wall order; the game holds 8, its debug build stops at
7; [data] at most 5 in a map) these values [static], all in the tick-0
snapshot: the mirror wall's picture and over-picture 6000 + k; the sector
behind it (its `nextsector`): floor and ceiling picture 6000 + k, floor
parallaxed, every wall picture and over-picture 340. A wall that has
over-picture 340, `cstat` bit 5 and a sector behind whose floor is already
parallaxed is not a mirror; it gets the over-picture of that sector's
ceiling picture. [oracle pic/bullet/*.view] `$BULLET` mirror 0 is wall 381
(sector behind 70), mirror 1 wall 1604 (TV camera 122, screen sprite 140,
tile 3831).

The mirror wall is two-sided with `cstat` bit 5: the original does not see
through it and draws its over-picture as a solid wall, which is empty
(6000 + k), so the reflection painted before stays [static].

### 5.2 Plain mirrors (wall `lotag` other than 306)

As Blood's (`docs/design/render.md` 3, link surface 2): the camera reflected
in the wall's line, the view flipped left to right. Differences:

- The engine's main flood must stop at the mirror wall although it has a
  sector behind it (the cook lists it as a mirror; the sector behind is never
  drawn).
- The viewer's own sprite **is** drawn in a mirror's view (the game shows
  it at the viewer's eye position and angle), unlike Blood's; the game needs
  `pass` = mirror in `game_view_sprites` to do it [static].
- The original draws every mirror whose tile it drew in the previous frame,
  each over the whole screen, the lowest number last; the engine's per-mirror
  scissor is better and acceptable.

Fixture [oracle pic/bullet/mirror].

### 5.3 Windows (magic mirror, camera `extra` bit 6 clear)

The view through the wall is another place [static]: camera = the frame's
camera displaced by (camera sprite - wall midpoint) in x and y, z, angle and
horiz unchanged, not flipped, flood forced to start in the camera sprite's
sector (the camera need not be inside it). The cook gives each a link of
surface 3 with the displacement and the start sector (`sw-cook.md` 6).
[data] 16 windows (`sw` 5, `wt` 11); every window camera is a marker sprite
(tile 2307). Fixture [oracle pic/shrine/window] (`sw:$SHRINE` wall 1628,
camera in sector 477).

### 5.4 TV cameras (magic mirror, camera `extra` bit 6 set)

The camera draws into its screen tile, which a wall sprite of that tile in
front of the mirror wall shows [static]:

- Screen: tile 3830 + j of the sprite whose `hitag` equals the wall's
  `hitag`; 128 x 128.
- Camera: the camera sprite's position and sector (searched as for the
  frame); angle: its `ang`, or, when its `extra` bit 7 is set, an angle
  that moves 4 units per drawn frame (on alternate game ticks) back and
  forth until it is `yvel` units from `ang`; horiz: the high byte of its
  `zvel`, clamped to -99..299, or 100 when 0. In multiplayer, with `extra`
  bit 5 set, it shows the other players' views in turn, changing every 300
  clock units (2.5 s).
- When: the mirror wall's or the screen's tile was drawn in the previous
  frame; the Manhattan distance to the viewer from the mirror wall's first
  point (when the wall's tile was drawn), else from the screen sprite, is
  below 8000; and either this is every 16th drawn frame or the viewer has
  not moved since the last tick and the game's every-fourth-tick phase is 0.
- The picture is rotated into the tile's column order (tiles are stored by
  column).

[data] 10 TV cameras: `sw:$BULLET` 1, `sw:$REFINER` 1, `sw:$SHRINE` 3 and
the same in `wt`. Fixture [oracle pic/bullet/tvcam] (drawn in the last of
16 passes).

**Proposal.** Render to texture: `game_view_t` gains up to 2 tile views
per frame `{tile, x, y, z, ang, horiz, sect}` decided by the game's rule;
the engine draws each at 64 x 64 into an off-screen RDRAM colour buffer
and uses it as the tile's texture until the next one ([n64] the RDP's
colour image and texture image may be any 16-bit RDRAM buffer). Cost,
estimated, not measured: one extra small view every 16 frames, about the
CPU cost of a mirror view of a small room (a few ms, a spike in that frame
only), 8 KiB per camera of colour buffer, and texture loads in pieces
(TMEM holds 4 KiB). Until it exists, the still: the screen sprite shows the
tile's ART picture (static noise, [data] 24 colours), no camera work, no
memory. The original's screen is empty until the camera first draws.

### 5.5 Not in this source

GameSW's note of magic mirrors spawning monsters: the game reference keeps
a spawn-spot field per mirror and puts kind-1001 markers on a list, but no
code reads them; magic mirrors only draw [static].

## 6. Skies (S8)

Per map, set by the game at map start [static] (the cook writes them,
`sw-cook.md` 7): `pskybits` from the sky marker (kind 46, `lotag`), else
0; every `pskyoff` 0, so the base tile T repeats 2^pskybits times per turn
(`N = W * 2^pskybits` texels per 2048 angle units, W the tile width);
`parallaxtype` 1; vertical offset 0; horizon scale 8192 (65536 = 1).
[oracle pic/*/poses.txt] `pskybits` 1 in `sw:$BULLET` and `sw:$SHRINE`, 0
in `td:$TANK`; scale 8192, type 1 in all.

The picture (`build-render.md` 4.2 with these values) [oracle pic/bullet/
sky-h100, -h200, -h299, by `view.py sky`]:

- Column: the direction's angle is the view angle plus the pixel column's
  own angle `atan((x - W/2) / (W/2))` (W the screen width, 90 degrees
  across), then `X = angle * N / 2048`, texel column `(X + xpanning) mod W`.
- Row: on 320 x 200, one texel per screen row; texel row
  `tilesizy / 2 + ypanning * P / 256 + (y - h + 1)` for screen row y (P the
  power of two at or above `tilesizy`), with the sky's horizon row
  `h = M + ((H - M) * 8192 >> 16)`, H the world's horizon row (= horiz on
  320 x 200) and M the screen's middle row. The sky moves one eighth as far
  as the world when looking up or down. At 640 x 480 a texel is 2.4 rows,
  the same factor by which one `horiz` unit moves the world. Rows outside
  the tile are not sky.
- Shade: lookup row 2 of the surface's `pal` (`shade` 0, visibility 512).
- Check: the prediction equals the picture at 47,802 of 64,000 pixels at
  `horiz` 299 on 320 x 200 (5,559 with scale 65536; 38,832 with columns
  linear in x) and at 222,795 of 307,200 on 640 x 480 (27,775; 185,541);
  at `horiz` 200: 31,196 (16,097) and 145,211 (77,373). The rest of each
  picture is world in front of the sky.

Run time: nothing changes the sky during play; a saved game restores the
same values [static]. So no `game_view_t` field is needed; the engine reads
the pack's values (the scale is a new header field). The "sky z offsets"
(500 z steps by default, a kind-90 marker changes them; none in the data
[data]) are a collision rule of the game (heights found under a parallaxed
floor or over a parallaxed ceiling are moved by them), not drawing.

## 7. Voxels (S7)

### 7.1 Which sprites, and how the game marks them

In the game's sprite pass [static]: when the game's voxel option is on
(the default; the oracle's pictures have it on), every list entry whose
tile has a model gets `picnum` = the model and alignment 48; with the
option off only tile 764 does. The angle is the sprite's own (no spin), and
flips and the x offset are ignored by the original's model drawing; its
height uses the y offset of the sprite's own tile (from `picanm`) plus the
entry's `yoffset`. For the engine (`build-render.md` 6.7, `n64-models.md`
3) the game therefore sets `picnum = eng_tile_model(tile)`, alignment 48,
clears the flip bits and `xoffset`, and adds the tile's y offset to
`yoffset`, as Blood's view code does. Model numbers are the cook's
(`sw-cook.md` 5), never the script's.

Vertical placement is by the model's pivot (`sw-cook.md` 5); the cook
encodes it in the model rows, so the engine's drawing is unchanged.
Fixtures [oracle pic/bullet/voxel-key, voxel-shotgun]: tiles 1769
(`OLDKEY.KVX`) and 1794 (`SHOTGUN.KVX`, `zpivot` 14.5 of 30), both not
centred.

### 7.2 Parental lock

`SWPLOCK.TXT` swaps applied by the game when its parental-lock option is
on (off by default): sprites in the sprite pass (replacement 6145: not
drawn), walls and sectors in the world tables when the option changes
[static]. A setting; the cook's part is `sw-cook.md` 8.

### 7.3 Sprites with alignment 48

None exist at run time: the loader rule of `sw-cook.md` 3 clears them in
the map, and the game sets alignment 48 only on list entries of the sprite
pass. In the original's engine `hitscan`, `getzrange` and `clipmove` skip
a sprite with alignment 48 (they handle alignments 0, 16 and 32 only)
[static]; with the loader rule the engine never meets one in a query
[oracle `snap/dmtank/duel-t0`: no live sprite with alignment 48].

## 8. The game's through-opening queries, and view code that writes state

**Game-side.** The game's wrappers of `hitscan`, `cansee`, `getzrange` and
the game's own point version of `getzrange` (the last is game code
throughout) stay in `game/sw` [static]. Engine calls per call:

| Wrapper | Callers in the game | Engine calls |
|---|---:|---|
| hitscan through openings | 18 | `hitscan` once, or twice (through a teleport wall, through a sector-warp floor, or through an opening: then `getzsofslope` and `updatesectorz` 12 z steps beyond the hit); a teleport adds the game's own position change |
| line of sight | 55 | `cansee` once when neither end's sector holds a level marker (kinds 110 to 115); else `getangle`, `ksqrt`, `scale`, `hitscan` once, `getzsofslope`, at most one `updatesectorz`, then `cansee` at most once |
| height range | 5 | `getzrange` once; in a sector with an opening, `updatesectorz` 2 z steps beyond the found height and `getzrange` a second time |
| point height range | 6 | the same with the game's point version |

Each also walks sprite lists of sectors and the game's status lists
(`headspritesect`, `headspritestat`, `nextspritesect`, `nextspritestat`).
The clip masks they pass use wall `cstat` bits 14 and 15 and sprite `cstat`
bit 14 (shifted by 16) as the game's own blocking bits; the engine's
queries must test the mask against `cstat` bit for bit [static].

**View code that writes the world** [static]; the oracle never draws, so
its traces contain none of these, and the port keeps all of them out of
simulation state:

| What | Original | Port |
|---|---|---|
| surface overrides | parallax bit of the surface cleared from the first frame on (4.2) | view-only (4.4) |
| far surfaces of the overlap view | moved and restored around the view | view-only (3.6) |
| flat floors | slope bit cleared and restored | view-only (4.4) |
| sprite copies through openings | real sprites inserted and deleted each frame (free-list order restored) | list entries in `game_view_sprites` |
| TV camera turn | stored in the camera sprite's `xvel`, changed per drawn frame | game view state |
| mirror walls, tile sizes | over-picture and tile sizes rewritten with the same values | none |

## 9. Picture fixtures

`$B64_WORK/fixtures/sw/pic/<set>/`, made by `test/oracle/sw/view.py pics`
with the oracle's job commands `pic` and `picplayer`
(`test/oracle/patches/sw/0010-sw-oracle-pictures.patch`,
`test/oracle/sw/USAGE.txt`); manifest `manifest/pic.json` (oracle build and
patch hashes, data hashes, every file's size and SHA-256).

- `<pose>-<W>x<H>.png`, `palette-<id>.rgb`, `poses.txt`: OF 6's layouts,
  with SW's own columns `ang` (0..2047) and `horiz` (100 level) in place of
  OF 6's 16.16 values. 320 x 200 and 640 x 480; `viewingrange` 65536,
  `yxaspect` 65536 and 78643.
- What is drawn: the game's 3D view of a frame (overlap view, mirrors,
  windows, TV cameras, the overrides, sprites through the game's sprite
  pass) without the 2D layer, from the posed camera at tick 0, at the end of
  the tick (no interpolation), `totalclock` 0. Each picture is drawn 16
  times over a frame cleared to colour 0 and the last one kept, because the
  view code uses what the previous frame drew and TV cameras redraw every
  16th frame; pixels no step drew stay 0.
- `<pose>-<W>x<H>.view`: text, what the game's view code computed in the
  last pass: `overlap side <ceiling|floor> match m found f camera x y z sect
  s moved n`, then n lines `moved <sector> <floor|ceiling> <old z> -> <new
  z> pic <old> -> <new> heinum <old> -> <new>` (or `overlap none`); one line
  per mirror (wall, sector behind, magic, camera sprite, screen sprite and
  tile, seen in the previous frame, camera position, angle, TV); one line
  per override marker (sector, surface, picture, stat bits, the surface's
  picture and stat after drawing).

| Set | Game, map | Poses |
|---|---|---|
| `bullet` | `sw` level 1 (`$BULLET`) | `start` (the player at tick 0), `water-above`, `water-below`, `mirror`, `tvcam`, `voxel-key`, `voxel-shotgun`, `sky-h100`, `sky-h200`, `sky-h299` |
| `tdtank` | `td` level 6 (`$TANK` of `dragon/`) | `shaft-up`, `shaft-down` |
| `shrine` | `sw` level 3 (`$SHRINE`) | `window` |

26 pictures, 1.1 MB. Two captures are identical file for file; the
oracle with the patch reproduces `trace/swbullet/walk.trace` byte for byte.

The world each set was drawn from: `snap/<set>/pic-t0.snap` (`bullet`,
`tdtank`, `shrine`), OF 5's `B64S` layout as in `sw-oracle-fixtures.md` 6,
taken in the same job right after the map start and before the first
picture (drawing changes the tables, 4.2), named in `manifest/pic.json`.
`snap/bullet/pic-t0.snap` equals `snap/swbullet/walk-t0.snap` byte for byte
[oracle].

## 10. Open points

1. **Overlap view without two sectors** (3.2 steps 3 and 5): the original's
   start sector is undefined or unrelated. Options: no view (recommended),
   or draw from the camera's own sector. Affects `wt:$HIDTEMP` match 1 and
   `sw:$PLAX1` matches 6 and 7.
2. **TV cameras** (5.4): render to texture at 64 x 64 (proposal, cost
   estimated only) or the still. Needs the engine owner's choice.
3. **Mirror flood at the two-sided wall** (5.2): whether the engine's
   mirror path already stops at a two-sided mirror wall (Blood's E2M4 wall
   3838 is one) is for the engine owner to confirm; the spec requires it.
4. The vertical model rule (`sw-cook.md` 5) is `[static]`: no fixture
   isolates a model whose pivot is off its middle by more than half a voxel
   (`voxel-shotgun` is 0.5).

## 11. Crosshair

Main, 2026-12-06 (GitHub issue #2). All facts [static] unless marked.

- Tile 2326, shade 10, pal 0, zoom 65536, drawn after the world and the
  weapon. The point given is the tile's **top-left corner** (corner placement,
  no picanm offset), so the mark sits down and right of the centre by its
  own size; scaled like every 320x200 element, not clipped to the status bar.
- The point is the centre of the view window, in 320x200 units: x = (left +
  right) / 2 and y = (top + bottom) / 2 of the window, recomputed when the
  window changes size and at level start. It does not follow the look
  value or auto-aim (an auto-aim crosshair exists in the source but is
  compiled out).
- Not drawn when: the option is off; the view is from outside the player
  (third-person or a camera); the full-screen map is up; a demo or camera
  test runs.
- The original's option defaults to **on**.
- N64 (user, 2026-12-06): one front-end row, CROSSHAIR OFF/ON, shared by
  both games, default from the game's declaration (SW on, Blood off, as
  each original). The mark is drawn alpha-blended at 50% over the view, in
  place of the original's opaque draw, so it never hides a distant target.
  It is a view-layer element: SCREEN EDGE does not move it.
