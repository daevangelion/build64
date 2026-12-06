# Duke Nukem 3D view

What Duke Nukem 3D's picture (D30) needs from the engine: the camera, the
stacked rooms of its maps, mirrors, view screens and security cameras, the
sector effectors the view must honour, the sky, the sprite pass, palettes
and screen effects, and the 2D layer (status bar, mini HUD, weapon,
overlays, messages). Generic drawing rules are in `build-render.md`, the
mirror and linked-surface mechanism in `docs/design/render.md` 3, Blood's
view layer in `blood-view.md` and Shadow Warrior's in `sw-view.md`; this
document states what Duke needs and what differs. Fonts and front-end
screens are `duke-ui.md`; the static-list rule is `duke-static.md`.
Written by SpecDuke2 (dirty side) from the game reference, the engine the
game was released with, the player's data and the oracle.

Tags as in `docs/PROVENANCE.md` 6. `[data]` claims are printed by
`test/oracle/duke/view.py` (`survey`, `sky`, `tiles`, `palettes`);
`[oracle pic/<set>/<pose>]` names a picture fixture of section 14. "The
game" is Duke Nukem 3D's game code (`game/duke`), "the engine" build64's.
Paragraphs headed "Proposal" are interface design for the port, not
statements about the original. Tiles are named by number with a plain
description; a *sector effector* (SE) is a sprite of tile 1, its *type* its
`lotag`, its *match* its `hitag`.

## 0. Conventions and what is new

- Angles 0..2047, 0 = +x, 512 = +y (y down). z grows downward, 16 z units
  per xy unit; "one z step" is 256 z. `horiz` is the game's pitch: 100
  level, larger looks up, passed to the engine unchanged and clamped by the
  game to -99..299 before drawing [static].
- The clock `totalclock` counts 1/120 s; one simulation tick is 4 clock
  units (30 ticks per second; the game's constant is 120 / 26 rounded
  down) [static]. Times below are in clock units where the view reads the
  clock, in ticks where the simulation counts.
- A frame is drawn in this order [static]: (1) the border and fill outside
  the view window when it changed, (2) the floor-over-floor view (section 2.3;
  never drawn with the shipped data), (3) at most one mirror (section 3),
  (4) the frame's own view, (5) sprites through the game's sprite pass
  (section 8), (6) the 2D layer (section 11) with the screen tint
  (section 9). View screens draw into their tile inside step (4)'s
  preparation (section 4), before the world is drawn.

| Need | The engine today | New for Duke |
|---|---|---|
| surfaces showing an empty tile draw nothing | empty tile format | tile 560 made 0 x 0 at start (1) |
| overlapping sectors | flood by portals, `updatesectorz` | nothing new; the camera's sector comes from the game (2) |
| mirrors | link surface 2 from the cook, Blood's tile 504 | the cook's mirror rule for 560 (3.1); one mirror per frame, chosen by the game (3.2); the viewer's sprite shows in it (3.3) |
| view screens | tile views (`sw-view.md` 5.4, 64 x 64) | 96 x 96 tile view of a camera sprite, every 12th drawn frame (4) |
| full-screen camera view | none | the frame's camera at a camera sprite with an overlay (4.3) |
| sky | `pskybits`, `parallaxtype`, `pskyoff`, horizon scale from the pack | Duke's offsets per sky tile and its horizon scale rule (6) |
| moving cloud ceilings | none | per-frame ceiling panning override (6.3) |
| base palettes | Blood's palettes 0..4 | normal, water, slime (9) |
| screen tint | `tint_*` | Duke's fade rule (9.3) |
| field of view | fixed | widened while the player is shrunk (5.4) |
| screen tilt | `tilt` | the game's roll value (5.5) |

## 1. Tiles that draw nothing

At program start the game sets tile 560 (the mirror tile, 10 x 10 in the
ART file [data]) to 0 x 0 [static]. Tile 13 (the floor-over-floor tile) is
0 x 0 in the ART files [data]. A wall, floor, ceiling or sprite showing one
of them draws nothing: the original leaves whatever earlier steps put in
those pixels and still treats a floor, ceiling or one-sided wall as closing
the view [static]. The cook carries both empty.

Recommendation, as `sw-view.md` 1: the engine draws nothing and writes no
depth for them; what shows is the mirror picture drawn before, else the
frame's clear colour.

## 2. Stacked rooms

### 2.1 Overlapping sectors

Duke's maps put rooms over rooms by letting sectors overlap in x and y at
different heights, joined to the rest of the map only through two-sided
walls, so that the engine's flood from the camera's sector never reaches
two overlapping sectors in one view [static]. [data] 1,836 of the 14,680
sectors of the 41 maps share floor area with another sector, in 30 maps
(`view.py survey`, column `stacked`: an inner point of the sector lies inside
another sector); `E4L9` has 534, `E2L11` 171, `E3L8` 118, `E3L10` 110.

Nothing is drawn through a floor or ceiling: every opening between two
stacked rooms is a two-sided wall, a teleporter (section 2.2) or a lift
that moves the player [static]. The engine's existing flood draws these
maps unchanged, provided the start sector is the one the game gives
(the camera's sector, section 5.1) and a lookup by point uses z
(`updatesectorz`) where a sector must be found [static].

### 2.2 Water and teleporters

Water is two stacked sector groups, the surface (sector `lotag` 1) above
and the water (`lotag` 2) below, joined by SE type 7 pairs with the same
match; the simulation moves the player between them (`duke-sim.md`)
[static]. [data] 666 sectors of `lotag` 2 in 24 maps; 616 SE of type 7 in
34 maps. The view does not see through the surface: the surface's floor and
the water's ceiling are ordinary surfaces [static]. While the camera's
sector has `lotag` 2 the base palette is the water palette (section 9.2).

### 2.3 Floor over floor (SE types 40 to 45): not drawn

The game reference contains a floor-over-floor view: when the camera's
sector holds an SE of type 42 to 45 whose `ang` is 512, and tile 13 was
drawn in the previous frame, it draws the sector of a partner SE (types 40
and 41 with the same match) displaced by the partners' offset, with the
floors (or ceilings) of the sectors holding an SE of type 42 (43) moved
beyond the camera and shown as tile 13 for that view [static]. With the
shipped data it never runs [data]: no floor or ceiling of the 41 maps shows
tile 13, and the only SE of these types is one of type 43 in `E4L3`
(sprite 360, sector 131) with `ang` 1536 and no type 40 or 41 partner.

**Recommendation.** No floor-over-floor view for Duke: `over_side` =
`GAME_OVER_NONE` every frame. A user map that uses it would need the
overlap view of `sw-view.md` 3.6 with these rules; not in scope.

## 3. Mirrors

### 3.1 Set-up at map start

At map start the game makes a mirror of every wall whose over-picture is
560 with `cstat` bit 5 (one-way masked) set and a sector behind it
(`nextsector` >= 0) whose ceiling is not already 560 [static]:

- the sector behind gets floor and ceiling picture 560, and after all walls
  are processed, every wall of that sector gets picture and over-picture
  560 [static];
- the wall and the sector behind are recorded as mirror k (wall order,
  at most 64: a 65th ends the game with an error) [static];
- a second wall onto an already recorded sector behind is not a mirror
  [static].

[data] 12 mirrors in 8 maps (`E1L1`, `E1L2`, `E2L6`, `E2L7` 2 each;
`E3L11`, `E4L1`, `E4L2`, `E4L6` 1 each). All values are in the tick-0
world.

**Cook rule.** A wall is a mirror (link surface 2) when, in the map file,
its over-picture is 560, `cstat` bit 5 is set and `nextsector` >= 0, and no
earlier wall (lower index) is already a mirror into the same sector. The
sector behind is never drawn by the main flood: the flood stops at the
mirror wall although the wall is two-sided, as for Shadow Warrior's
(`sw-view.md` 5.2).

### 3.2 Which mirror is drawn

Per drawn frame, only when tile 560 was drawn in the previous frame (the
original's "tile seen" bit, cleared each time it is tested) [static]:

1. Of all mirrors of the map, the one whose wall's first point is nearest
   the camera by |dx| + |dy| (the first on a tie) is chosen [static].
2. If that wall's over-picture is still 560 the reflection is drawn: camera
   reflected in the wall's line, flood forced to start in the sector behind
   the wall (the reflected camera stands there or beyond it), global
   visibility 3/4 of the frame's
   (`(v >> 1) + (v >> 2)`), the sprite pass with the reflected camera, the
   picture flipped left to right [static].
3. If the nearest mirror is broken (its over-picture changed, 3.4), no
   mirror is drawn that frame, even when another, intact mirror is visible
   [static].

At most one mirror per frame; the original draws it over the whole screen
before the frame's own view, which paints over it everywhere except where
tile 560 draws nothing [static].

**Contract.** The engine draws at most one mirror view per frame, the one
the game names (Proposal: `game_view_t.mirror` = mirror index or -1, 3.5),
when the frame's own view sees that wall from its front; the reflection's
visibility is 3/4 of the frame's. The engine's existing mirror path
(`docs/design/render.md` 3: flood from the mirror wall's own sector, the
room side, scissored to the wall's columns) draws the same picture as the
original's start behind the wall, because the box behind draws nothing.
The previous-frame test is the
original's way of knowing a mirror is visible; the engine's own flood
knows, so the port drops the one-frame lag.

### 3.3 Sprites in the reflection

In the mirror's sprite pass the game [static]:

- shows the viewer's own player sprite (it is hidden only in the frame's
  own view), and the viewer's burning flames;
- flips left to right (sets `cstat` bit 2) every sprite that has a CON
  actor but no current action;
- uses the reflected camera for every angle-based picture rule (section 8).

The game needs `pass` = `GAME_VIEW_MIRROR` in `game_view_sprites` (exists).

### 3.4 Breaking a mirror

A shot or explosion that hits a mirror wall (over-picture 560) gives it
over-picture 70 (the broken mirror, 64 x 128 [data]), clears its `cstat`
bit 4, spawns glass and plays the glass sound [static]. The wall then draws
tile 70 as a masked wall and its mirror is never drawn again (3.2 step 2).
The cook's mirror list is unchanged; the game's mirror choice uses the
live over-picture.
[oracle pic/e1l1/mirror, mirror-broken]: before the rocket hit on wall
355 the pose shows the reflected room; after it the wall's over-picture is
70 (`mirror-broken.view`) and the pose shows the broken-mirror picture and
the glass, with no reflection.

### 3.5 Proposal

`game_view_t` gains `int32_t mirror;` (index into the cook's mirror list,
-1 none), filled by `game_view` with the 3.2 rule (nearest, intact). Blood
and Shadow Warrior set -1 meaning "every visible mirror", their current
behaviour; Duke sets -1 when it wants none. The engine draws only the named
one. The reflection's visibility is `(v >> 1) + (v >> 2)` of the frame's
`visibility`.

## 4. View screens and security cameras

### 4.1 Pieces

- **Cameras**: sprites of tiles 621 to 625 (all become 621 at spawn) [static].
  [data] 207 in 33 maps. The simulation sweeps a camera's angle by 8 per
  tick back and forth when its `hitag` > 0 (`duke-sim.md`); a shot destroys
  it when the CON option makes cameras shootable (state *static*) [static].
- **View screens**: sprites of tiles 502 and 499 (96 x 96 [data]), on a
  status list of their own [static]. [data] 137 in 32 maps.
- Using a view screen (the open key) picks the first camera, in the
  order of the game's list of actors, whose `lotag` equals the screen's
  `hitag` and which is not in use (`yvel` 0); the camera's `yvel` becomes
  1, the screen's owner becomes that camera and its `yvel` 1, and the player
  looks through it from the next tick on (4.3) [static]. Using it again
  returns to the player [static]. [oracle pic/e1l1/camera.view]: on `E1L1`
  the screen 608 (`hitag` 317) picked camera 536, the last of the seven
  cameras with `lotag` 317 in sprite order; the open key pressed in the
  first tick after the map start was not taken, the one pressed two ticks
  later was, and the player stood at the camera one tick after that.

### 4.2 The screen's picture (render to tile)

At most one view screen at a time is *active*: the simulation makes a
screen active when the screen has been used (its `yvel` is 1) and the
nearest player is within 2048 (3D distance, z divided by 16) [static]
[oracle pic/e1l1/screen-near.view: screen 608 active, owner 536]. Per
drawn frame [static]:

- A frame counter on the active screen counts drawn frames; on every 12th
  (counter reaching 11, then reset to 0) and only while the viewer is
  within 2048 of the screen (2D-plus-z distance as above) and the screen
  has an owner camera, the game draws the owner camera's view into a
  run-time tile of the screen tile's size (96 x 96): camera at the camera
  sprite's x, y, z and sector, angle its `ang`, `horiz` = 100 + the camera
  sprite's `shade`, the sprite pass with that camera; the picture is stored
  in the tile's column order. While the player is looking through a camera
  (4.3) the owner is switched to that camera. [oracle
  pic/e1l1/screen-near.view, screen-drawn.view, screen-tile.tile]: the
  counter stood at 8 after the 32 frames of the two camera pictures (32 mod
  12) with no screen tile yet; the 16 frames of the `screen` picture took it
  to 0 (24 mod 12) and drew the tile on the way: 96 x 96, the camera's view
  of the corridor, which the `screen` picture shows on the screen sprite.
- In the sprite pass of every view, **every** view-screen sprite (not only
  the active one) shows the run-time tile once it has been drawn; while the
  owner camera is destroyed every view screen shows tile 351 (static noise,
  68 x 68 [data]) instead, x-flipped and y-flipped at random each frame,
  with `xrepeat` and `yrepeat` + 8 [static].
- The original's tile view runs with the mirror flag of the sprite pass
  set (3.3): the viewer's sprite shows, actors without an action are
  flipped [static].

**Mapping.** The engine's tile views (`sw-view.md` 5.4,
`game_tile_view_t`) fit: one tile view `{tile = the run-time tile, x, y, z,
ang, horiz, sect}` every 12th drawn frame. Duke's screen is 96 x 96 where
Shadow Warrior's TV is 128 x 128 drawn at 64 x 64; drawing Duke's at 64 x
64 and showing it on the 96 x 96 sprite is the same reduction
(Recommendation). The run-time tile number is the port's choice (the
reference build's is 9211, the fifth from the top of its 9216-tile table
[oracle pic/e1l1/screen-drawn.view]);
the game swaps the screens' `picnum` to it in the sprite pass. Until the
engine has tile views (`B64_TILE_VIEWS` off), the screen shows its own ART
picture.

### 4.3 Looking through a camera

While the player looks through a camera the frame's camera is the camera
sprite's x, y, z and sector, angle its `ang`, `horiz` = 100 + its `shade`,
no interpolation, no weapon, no crosshair; the simulation moves the player
to the camera every tick and the player sprite is not hidden in that view
[static]. The 2D layer shows the camera overlay: corner tiles 2482 and
2483 (36 x 29 [data]) at (24, 33), (294, 34), (22, 163) turned a quarter
and y-flipped, (300, 163) turned a quarter, and the light 2484 at (46, 32)
when `totalclock` bit 4 is set; or, when the camera is destroyed, tile 351
tiled over the screen at 64-unit steps (x 0..393, y 0..199) with random
flips changing every 8 clock units [static]. All 320 x 200 units,
`rotatesprite` stat 2 (centred), clipped to the view window [static].
[oracle pic/e1l1/camera-hud]: the camera's view with the four corners, the
"REC" light and the status bar.

### 4.4 Demo cameras (SE type 27)

During demo recording or playback only, an SE of type 27 near the player
takes the view: camera at the SE's x, y, z - 4 z steps and sector, angle
interpolated between the previous and current `ang`, `horiz` from its
`yvel` clamped as -100 below 0 and 300 above 199 [static]. In normal play
these SE do nothing [static]. [data] 168 in 36 maps. The front end does
not record demos; the three demo files are played behind the menus only if
`duke-ui.md` decides so, and then this rule applies.

## 5. Camera assembly, per drawn frame

### 5.1 Position

All [static]; game-side, the engine receives the result in `game_view_t`.

1. Interpolation between the last two ticks by the frame's fraction
   (16.16) for x, y, z, angle (shortest way) and `horiz + horizoff`; none
   while paused or on a crane.
2. Angle += the look-aside value (`look_ang`).
3. z += the interpolated bob offset, unless the third-person view is on
   (5.3).
4. Earthquake (counter > 0 and the player on the ground): z += 256 when the
   counter is even, -256 when odd; angle += 8 when counter bit 1 is clear,
   unchanged when it is set.
5. Player sprite `pal` 1: z -= 18 z steps.
6. Clamp z to the sector's slope-corrected ceiling + 4 z steps and floor -
   4 z steps (after a clamp to the player's stored ceiling and floor
   heights unless standing on a sprite bridge).
7. `horiz` clamped to -99..299.
8. Sector: the player's current sector (or its local prediction in
   multiplayer).

### 5.2 Visibility

The frame's global visibility is the player's `visibility` value [static].

- The simulation sets it to 0 (no distance shading: the muzzle flash) and
  a global *flash end* to the clock + 32 at every shot of a firing weapon;
  the lightning SE (type 28) toggles it between 0 and the level's constant
  [static]. [oracle pic/e1l1/shot-24.view, shot-25.view]: with fire held
  from the map start the pistol fired in tick 25 (the weapon is raised
  first): visibility 0, flash end 128 at clock 100.
- The sprite pass sets it to -127 and the flash end to the clock + 32
  whenever an explosion sprite (tile 1890) is drawn [static].
- After each drawn frame the view moves it back towards the level's
  constant: while the clock is before the flash end and it is more than 8
  away, by a quarter of the difference (rounded towards minus infinity);
  once the clock has passed the flash end, at once [static]. [oracle
  pic/e1l1/shot-after.view]: the 16 frames of the `shot` picture, with the
  burning wreck of the level's opening in view, left visibility 32 (= -127
  + (639 >> 2)) and flash end 132: the explosion set -127 in every frame
  and each frame's relaxation step followed.
  [oracle pic/e1l1/nodraw-35.view, nodraw-after.view]: with no frame drawn
  the player's value was still 0 ten ticks after the shot (clock 140, past
  the flash end 128); the first drawn frame after that restored 512 at once.

The level constant is the CON's start-up value, 512 in this data [oracle
pic/e1l1/start.view]; mirrors use 3/4 of the frame's value (3.2).

### 5.3 Third person

With the third-person option the camera is pulled back from the eye along
the view direction (x, y by the angle, z by `(horiz - 100) * 128`) by a
fraction that grows by 1024/65536 per clock unit up to 1, cut short by a
`hitscan` against walls (minus a margin) and sprites; the player's own
sprite is drawn with translucency [static]. View-only state: the pull-back
fraction and its clock.

### 5.4 Field of view

The game sets the engine's horizontal scale each frame from the player
sprite's `yrepeat` r: `viewingrange` = (1 << 22) / (r + 28) (65536 at the
normal r = 36), `yxaspect` unchanged [static]. A shrunk player (smaller r)
sees a wider field. Proposal: `game_view_t.fov_q16` = that value / 65536 in
16.16, 1.0 = the engine's 90 degrees.

### 5.5 Screen tilt

The player's roll value (`rotscrnang`, set by hard landings, damage, death,
the tilt keys; decays by half plus one per tick) rotates the 3D view about
the view window's centre when the tilt option is on (default on) [static].
The original renders the view into a square tile and draws it rotated with
scale `(8 cos a' + 5 sin a') / 2` (a' = the angle folded into 0..256), so
the rotated picture still covers the window [static]. Mapping: `tilt`
(exists, `blood-view.md` 1.5).

## 6. Sky

### 6.1 Values at map start

For every sector with a parallaxed ceiling, in sector order, the game sets
the sky from that sector's ceiling picture; the last one wins [static]:

- `pskybits` 3 (8 sections per turn), every `pskyoff` 0, then for the
  picture: 80 (moon sky) sections 1, 2, 4, 6 get 2, 3, 2, 1; 84 (orbit)
  sections 2, 5, 6, 7 get 4, 1, 2, 3; 89 (city) sections 0..7 get 1, 2, 1,
  3, 4, 0, 2, 3 [static].
- horizon scale (`parallaxyscale`, 65536 = 1): 65536 when the picture is 78
  (ocean clouds), 17408 when it is 89, else 32768; but once 65536 has been
  set it stays 65536 until a new game starts (the new-game code sets 0)
  [static]. A saved game stores and restores it [static].
- `parallaxtype` 0 [static]. A map with no parallaxed ceiling keeps the
  previous map's offsets [static].

`pskyoff` applies to every parallaxed surface of the map, whatever its
picture: a surface showing picture T draws section k from tile T +
`pskyoff[k]` [static].

[data] (`view.py sky`) per map, last parallaxed ceiling picture, tile size,
offsets, scale in a new game: `E1L1`, `E1L2`, `E3L1`-`E3L5`, `E3L7`-`E3L9`,
`E3L11`, `E4L2`-`E4L7` 89 (128 x 300), offsets 1, 2, 1, 3, 4, 0, 2, 3,
scale 17408; `E1L3`-`E1L6`, `E3L10`, `E4L10` 95 (128 x 400), 0s, 32768;
`E1L7`, `E2L1`-`E2L5`, `E2L9`, `E2L10` 84, offsets 0, 0, 4, 0, 0, 1, 2, 3,
32768; `E1L8`, `E2L6`-`E2L8` 80, offsets 0, 2, 3, 0, 2, 0, 1, 0, 32768;
`E2L11` 1082 (64 x 64), 0s, 32768; `E4L1`, `E4L8`, `E4L11` 99 (256 x 400),
0s, 32768; `E4L9` 94 (64 x 400) with ocean clouds (78) also present: scale
65536; `E3L6` none. Maps with several sky pictures: `E4L1` (79, 98, 99,
815), `E4L9` (78, 94), `E4L11` (84, 99): the other pictures draw with the
last one's offsets (all 0 in these three) [data].

Consequence of the sticky scale: in an episode-4 game that reaches `E4L9`
(by the normal exit or a saved game), `E4L10` and `E4L11` draw their sky
at scale 65536 instead of 32768 [static]. [oracle pic/e4l9/*.view]: 65536
on `E4L9`, 65536 on `E4L10` entered after it as after a level exit (job
command `nextmap`), 32768 on `E4L10` in a new game; [oracle
pic/e1l1/start.view, e2l1/start.view]: `E1L1` 17408 with offsets 1, 2, 1,
3, 4, 0, 2, 3; `E2L1` 32768 with offsets 0, 0, 4, 0, 0, 1, 2, 3.
Recommendation: reproduce it (the game holds the value and hands it to the
engine per map, 6.4).

### 6.2 Drawing

`build-render.md` 4.2 with these values, the same rule `sw-view.md` 6
measured for Shadow Warrior (columns by the pixel's angle, `N = W *
2^pskybits` texels per turn, the sky's horizon row `M + ((H - M) *
scale >> 16)`) [static]. [oracle pic/e1l1/sky-h100, -h200, -h299, by
`view.py skyshift`]: between `horiz` 100 and 200 the sky moves down 26
rows at 320 x 200 and 63 at 640 x 480, between 100 and 299 52 and 126
(predicted with scale 17408: 26.6, 63.8, 52.9, 126.9; at 640 x 480 one
`horiz` unit is 2.4 rows).

### 6.3 Moving clouds

The sectors whose ceiling is parallaxed and shows picture 79 (cloudy sky)
are recorded at map start (at most 127) [static]. [data] 35, all in `E4L1`.
In each drawn frame, at most once per 7 clock units, the view adds `cos(a)
>> 9` and `sin(a) >> 9` of the viewer's angle a (sine table of amplitude
16384) to two running offsets and sets those sectors' ceiling x and y
panning to the offsets >> 6 [static]. The clouds drift in the direction the
viewer faces, at most half a panning unit per step. [oracle
pic/e4l1/clouds-*.view]: the offsets went from 0, 0 to 31, -1 with the 16
frames of one picture (one step: the clock does not move between them) and
to 62, -2 with the next picture 8 ticks later; all 35 sectors' ceiling
panning became 0, 255 after the first step. [oracle static]: the `draw`
run of `duke-static.md` 4 saw these 35 sectors change and no other.

This writes sector panning from the view (section 12). Proposal: a surface
override with panning, `game_surface_t` gains `int16_t xpan, ypan;` and a
flag bit for "panning given"; the game fills one entry per cloud sector,
`views` = `GAME_SURFACE_ALL`; the offsets are view state of the game.

### 6.4 Proposal

The cook writes per map the values a new game reaches (6.1), and the game
gives the engine the live values each frame (`game_view_t.sky_scale`,
`sky_off[8]`, `sky_bits`), since the scale depends on the game's history.
Blood and Shadow Warrior leave them 0 = "the pack's".

## 7. Sector effectors and the view

All SE types present in the data and what the view takes from them [data
SE counts by `view.py survey`; rules static]:

| Type | Count (maps) | Effect | View |
|---:|---:|---|---|
| 0, 1 | 168 (25), 86 (25) | rotating sector about a pivot (1) | geometry, from the tables; interpolated |
| 2 | 64 (13) | earthquake: slope and points move, quake counter | camera shake (5.1 step 4) |
| 3, 4 | 210 (16), 560 (34) | flickering lights | shade and `pal` from the tables |
| 6, 14 | 6 (3), 2 (1) | subway engine and cars | geometry, interpolated |
| 7 | 616 (34) | teleporter, water transition | none; palette by sector (9.2) |
| 8, 9 | 318 (25), 2 (1) | lights following a door | shades from the tables |
| 10, 11 | 284 (36), 135 (24) | door auto-close, swinging door | geometry |
| 12 | 499 (20) | light switch | shades |
| 13 | 360 (32) | explosive ceiling or floor | heights, parallax bit and picture from the tables |
| 15 | 82 (20) | sliding door | geometry |
| 17 | 28 (8) | elevator transport | heights, interpolated |
| 18, 20, 23 | 20 (1), 36 (10), 30 (5) | incremental lift, bridge, one-way teleporter | geometry, panning |
| 24, 34 | 407 (22), 1 (1) | conveyor | floor panning |
| 25 | 34 (11) | piston | height, interpolated |
| 27 | 168 (36) | demo camera | the view during demos (4.4); its sprite is drawn as tile 11 or 12 while recording, never otherwise |
| 28 | 7 (2) | lightning | visibility flashes (5.2), lightning sprites shown and hidden |
| 29 | 59 (10) | waves | floor height and slope |
| 30 | 21 (7) | two-way train | geometry |
| 31, 32 | 317 (34), 399 (34) | floor or ceiling that drops or rises | heights |
| 33 | 77 (12) | debris during quakes | none |
| 36 | 35 (7) | shooter | none |
| 43 | 1 (1) | floor over floor | never drawn (2.3) |
| 128 | 1 (1) | glass breakage in progress | wall `cstat`, over-picture |
| 166 | 1 (1) | unknown type: no code handles it | none |

SE sprites themselves are never drawn (every SE is made invisible at spawn
and the sprite pass hides type 27 outside recording) [static].

**Interpolation.** Moving sectors register their floor or ceiling height
(types 17, 25 and the operated doors and lifts) and the walls of moving
sectors (types 0, 6, 14, 30, 11, 15, 2, 26, 16 and the sliding doors) for
interpolation: the view moves those values to `old + (new - old) *
fraction` for the draw and restores them [static]. Game-side view state;
the engine sees the interpolated values in the tables only if the game
writes them for the frame. Proposal: as Blood's port does today (the
game's own interpolation around `game_view`), no engine change.

## 8. The sprite pass (game-side)

In `game_view_sprites` the game, for each list entry, in order [static]:

1. **Shade.** Every sprite that is not wall-aligned, not a live enemy, not
   a player and not one of the listed exceptions (neon signs, blood pools
   with shade 127, bullet holes and cracks which get shade 16, ...) takes
   its sector's ceiling shade when the ceiling is parallaxed, else its floor
   shade, clamped to -127..127.
2. **Hidden.** Sprites hidden in this view: the viewer's own player sprite
   in the frame's own view (shown in mirrors, tile views, third person and
   multiplayer views of others), sprites in a sector whose floor shows 560
   (behind mirrors), effect sprites while parental lock is on, respawn
   markers when the option is off, SE sprites, sprites made 0 x 0.
3. **Interpolation** of the drawn position between ticks for moving
   sprites; a player sprite is drawn at its interpolated eye height plus
   40 z steps.
4. **Picture by angle.** For a sprite with a CON actor and a current
   action, the picture is the action's first frame + the frame counter x
   the action's view count + a view index chosen by the view type: 2 (two
   views by the camera's angle), 3 and 4 (four views and their flips by the
   camera's angle), 5 (five views and flips by the direction from the
   camera to the sprite), 7 (seven views and flips, the same direction,
   steps of 170 angle units), 8 (eight views by the camera's angle, no
   flips), other values one view; then while the resulting tile is empty it
   steps back by the view count. A handful of tiles (chairs, rockets,
   recon cars, cameras, rats, the player's water ripple) choose their own
   views by the same arithmetic.
5. **Shadows** (option, default on): a live enemy, a player or an actor
   of status list 13 standing within 8 z steps of the floor below a viewer
   above that floor gets an extra entry: the same picture at the floor
   height, `yrepeat` / 8, shade 127, `pal` 4, translucent.
6. **Night vision** (the night-vision item switched on): those actors get
   `pal` 6 and shade 0.
7. **Palette by sector**: most sprites take their sector's floor `pal`
   when it is non-zero.
8. **View screens** (4.2), **explosions** (shade -127, the visibility flash
   of 5.2), fire sprites on the floor, and the multiplayer weapon icon above
   other players (option).

These rules need from the engine only what the hook gives: the view's
camera (x, y, angle), the pass, append capacity (shadows and weapon icons
add up to two per sprite), and `cstat` bit 15 to hide. Random numbers in
the pass (view-screen static flips) come from the C library's generator,
not the simulation's [static]; the port uses a view-only generator.

The pass writes simulation state in the original (section 12).

## 9. Palettes and screen effects

### 9.1 Resources

`PALETTE.DAT` (82,690 bytes): the base palette (768 bytes, 6-bit channels),
a count of 32 shade rows, the shade table and the translucency table
[data]. `LOOKUP.DAT` (10,266 bytes): 25 lookups, every `pal` from 1 to 25
(stored in the order 1, 2, 6, 7, 8, 3, 4, 5, 9, 10, 12, 13, 15, 16, 18, 19,
11, 14, 17, 20, 21, 22, 23, 24, 25), then five whole palettes: water,
slime, title, the 3D Realms logo's, the ending's [data]. Mean colour
(8-bit) of the 256 entries: base (126.8, 99.4,
79.6), water (125.8, 97.4, 101.9), slime (126.8, 117.6, 77.6) [data].
The game zeroes entry 255 of the base, water and slime palettes [static].

### 9.2 Which base palette

The player's palette is chosen by the simulation at defined moments
(entering a sector, using a screen, toggling night vision, loading)
[static]: night vision on: slime palette; else the sector's ceiling picture
200, 201 or 202 (slime): slime palette; else sector `lotag` 2: water
palette; else the base palette. [data] slime ceilings: 19 sectors in 6
maps. The value is part of the player state (saved) [static].

N64: exact TLUT variants for base, water and slime, as `blood-view.md` 4.4
recommends for Blood's base palettes; a blended rectangle is a poor
substitute (best single-alpha fits: water colour (116, 78, 255) alpha
24/256, RMS 11.9 against 16.9 uncorrected; slime (127, 255, 53) alpha
20/256, RMS 11.1 against 14.5 [data]). Proposal: `game_view_t.palette`
values for Duke: 0 base, 1 water, 5 slime (a new id; 2..4 stay Blood's).

### 9.3 Screen tint

Each drawn frame, after the 2D layer, the whole screen's palette is moved
towards a colour [static]:

- **Fade from the simulation**: while the player's fade counter (set to 32,
  48 or 63 by pickups, damage, shrinking, explosions, lightning; set by the
  CON's `palfrom`; decreased by 1 per tick, down to -1) is >= 0 and no
  spit is on the screen: colour (r, g, b) = the player's fade colour
  (0..63 each), amount f = the counter.
- **Spit** (spit counter > 0): colour (0, 64, 0), f = counter / 2.
- Displayed colour per channel: `c + ((4 * min(63, t) - c) * f) >> 6`,
  c the 8-bit palette colour after brightness, t the tint channel
  (6-bit) [static].
- When neither applies the plain palette is restored [static].

Mapping: `tint_r/g/b` = 4 x min(63, t), `tint_a` = 4 x f (f <= 63), drawn
over 3D and 2D (exists).

### 9.4 Other full-screen effects

- Help screens (F1): tile 3280 or 2445 (320 x 200 [data]) drawn over
  everything, then the tint [static].
- Low detail: the original renders at half resolution into a tile and
  scales it; not needed on N64.

## 10. Parental lock

With the parental-lock option on [static]: listed decorations, nude and
gore sprites are not drawn (8 step 2); at map start walls showing the
first pin-up picture (1280) show the blank screen (1293) instead and the
other two (1281, 1282) the broken screen (268); blood splats are hidden.
Default off [static]. A setting; the exact sprite lists are game code.

## 11. The 2D layer

All positions in the original's 320 x 200 units through `rotatesprite`
(`blood-view.md` 5.1 for the coordinate and stat rules) [static]. The view
window and the HUD depend on the screen-size option s (default 8) [static]:
[oracle pic/e1l1/hud-s0, hud-s4, hud-s8, hud-s12] show the four layouts
from the start of `E1L1` (`.pose`: the view window 0..319 x 0..199 for 0
and 4, 0..319 x 0..166 for 8, 8..311 x 4..162 for 12: the window's bottom
row is the status bar's top row 166, which the bar then covers).

| s | HUD | View window (320 x 200 units) |
|---|---|---|
| 0 | none | the whole screen |
| 4 | mini HUD (11.2) | the whole screen |
| 8 | status bar (11.1) | rows 0..166, the last one under the bar (the bar is 34 rows from row 166) [oracle pic/e1l1/hud-s8.pose] |
| 8 + k | status bar and a border | inset by k columns x 2 and k rows each side, filled with tile 1141 shade 8 and framed by tiles 3250 and 3251 |

In multiplayer (not co-operative) frag bars (tile 2465, 320 x 8 [data], one
row per four players) take the top rows [static].

### 11.1 Status bar (s >= 8)

Tile 2462 (320 x 34, [data]) drawn with its top-left at (0, 166), shade 4,
opaque [static]. On it, with the bar's top S = 166 [static]:

| Element | Tiles | Position | Rule |
|---|---|---|---|
| health | 2472-2481 digits (7 x 10, "1" 4 x 10 [data]) | centred on x 32, top y S + 17 | digits drawn left to right, each advancing its width + 1; shade -16 |
| armour | same | centred on x 64, y S + 17 | |
| current weapon's ammo | same | centred on x 208, y S + 17 | not for the boot |
| weapon list | 3010-3021 (3 x 5 font [data]) | from (96, S + 16): three rows 6 units apart, columns at +0, +39, +70 | weapon number in pal 7, ammo / maximum, the current weapon brighter, missing weapons darker |
| keys | 2471 (11 x 5) | (275, S + 16) pal 23, (288, S + 16) pal 21, (281, S + 23) pal 0 | one per key card held |
| inventory item | icons 2460-2470 | top-left (231, S + 13) | with "%" at (262, S + 24), the amount at (254, S + 28), ON/OFF at (258 or 254, S + 14), AUTO at (249, S + 14) |
| kills (dukematch) | 2458 and digits | (278, S + 6); number centred on 287, y S + 17 | instead of the keys |

The original redraws only changed parts of the bar (its frame buffer is
kept); the port redraws the bar every frame.

### 11.2 Mini HUD (s = 4)

Tiles 30 (health box, 31 x 26), 31 (ammo box), 33 (inventory box, 42 x 28)
[data] at top-left (5, 172), (37, 172), (69, 170), `pal` 21; health
centred on x 20, ammo on x 53, both at y 183; the inventory icon at (73,
179), its amount at (96, 194), "%" at (104, 190), ON/OFF at (100 or 96,
180), AUTO at (91, 180) [static].

### 11.3 Inventory bar

For 52 ticks after the selection changes, the icons of the items held
(first aid, steroids, holoduke, jet pack, night vision, scuba, boots, in
that order) are drawn in a row centred on x 160 (22 units apart), at y 154
with the status bar or 172 without, with an arrow (tile 20) under the
selected one [static].

### 11.4 Weapon layer

The game draws the weapon with `rotatesprite` stat 2 (scaled, clipped to
the view window), in the view's 320 x 200 space [static]:

- Base position: x offset `70 - sin(sway / 2 + 512) / 1536 - 58 -
  weapon_ang`, y offset `80 - weapon_pos^2` minus a bob of `|sin(sway /
  2)| >> 10` (`|sin(4 sway)| >> 9` when shrunk) minus 8 x the hard-landing
  counter; minus `look_ang / 2` in x and plus `|look_ang| / 9` in y. These
  values are the player's (simulation state) [static].
- Per weapon a fixed set of tiles and positions keyed by the weapon's
  frame counter (`kickback_pic`): pistol 2524.., shotgun 2613.., chain gun
  2536.., rocket launcher 2544.., pipe bomb 2573.., detonator 2570..,
  shrinker and expander 2556.. (the glow pulses with a view-side angle),
  devastator 2510.., freezer 2548.., trip bomb 2563.., boot 2521; while
  shrunk, two fists 1640 swing instead [static].
- `pal` of the weapon: 1 when the player sprite has `pal` 1, else the
  camera sector's floor `pal`; shade: the player sprite's shade capped at
  24 [static].
- The chain gun, freezer and shrinker shake by the C library's random
  generator while firing [static]: view-only randomness.
- Not drawn while looking through a camera, in third person, while dead,
  or while one of the full-screen hand animations runs (punch 1640,
  knuckles 2324, tip 2576, key card 2563 and 2568, each with its own
  position rule) [static].
- After the weapon: the spit drops (tile 1637) while the spit counter
  runs [static].

### 11.5 Overlays and text, in drawing order

| Element | Rule |
|---|---|
| camera overlay | 4.3, instead of the weapon |
| scuba mask | tile 2581 (117 x 29) at (43, 200 - 8 - 29) and its mirror image at (277, same), y 200 - 29 without the status bar; `pal` 1 or the sector's floor `pal` [static] |
| moving clouds | 6.3 (a world change, made here in the original) |
| 2D map | overhead map modes; not specified here |
| HUD | 11.1-11.3 |
| quotes | 11.6 |
| crosshair | tile 2523 (9 x 9) centred at (160 - `look_ang` / 2, 100), stat 2 + 1 (translucent), option, default off [static] |
| "GAME PAUSED" | menu font, centred on (160, 100) [static] |
| level statistics | option (default off): "Time: m:ss", "Kills: n/m" (n only at skill 4), "Secrets: n/m" in the mini font at x 1, y 182, 188, 194 with the status bar, 6 lower without [static] |
| tint | 9.3 |

N64: the crosshair is the shared front-end row CROSSHAIR OFF/ON
(`sw-view.md` 11), default off for Duke as in the original; drawn
alpha-blended at 50%. Its x moves with `look_ang` in the original
[static]; recommendation: keep that.

### 11.6 Quotes

Two kinds [static]:

- **The game's quote** (`fta_quotes`, numbered texts from the CON's
  `definequote` and the game's built-in ones): one at a time per player,
  shown for 100 ticks after it is set (a new quote replaces it, except that
  quotes 115 and 116 hold until they expire); drawn centred on x 160 at
  y 0 (8, 16 or 24 lower under dukematch frag bars), in the game font,
  opaque while more than 4 ticks remain, translucent for 2 more, more
  translucent for the last 2. Off when the messages option is off.
- **User quotes** (chat, system lines): a stack of up to 4 lines above y
  155 (192 without the status bar), 8 units apart, the newest at the
  bottom, each shown for 180 ticks with the same fade.

Fonts: `duke-ui.md`.

### 11.7 Mapping 320 x 200 to 320 x 240

As `blood-view.md` 5.6: view layer (weapon, crosshair, camera overlay,
scuba mask, spit) scaled 1.2 vertically; HUD (status bar, mini HUD,
inventory bar, numbers, text) 1:1 and anchored to the bottom (y + 40) or
top. The original's status-bar scale option (1/8..8/8, default 8/8) is not
offered [static: default 8].

## 12. View code that writes state

The oracle never draws, so its traces contain none of these; the port
keeps all of them out of simulation state [static]:

| What | Original | Port |
|---|---|---|
| player `visibility` and the flash end | the view relaxes the value back to the level's constant after a flash and sets -127 and the flash end for drawn explosions; the simulation sets 0 and the flash end at every shot | view state; the simulation's field keeps the value the simulation wrote (in the oracle it stays 0 after the first shot until lightning resets it: [oracle pic/e1l1/nodraw-35.view]) |
| actors' displayed picture (`dispicnum` of the actor record) | written by the sprite pass; a negative value delays the first shadow by that many frames; the effect sprite of a player copies it | view state (the record field keeps the simulation's value) |
| player sprite `yoffset` | the sprite pass sets it from the player's height above the floor | view-only offset on the list entry |
| cloud ceiling panning | 6.3 | surface override (6.3) |
| view screen frame counter and owner | the active screen's actor counter counts drawn frames; the owner switches to the viewed camera | view state |
| tile "seen" bits (560, 13) | tested and cleared per frame | none (3.2) |
| moving-sector interpolation | values changed and restored around the draw | game's own around `game_view` |

## 13. Proposal summary for the clean side

| Field or change | Section |
|---|---|
| `game_view_t.mirror` (index or -1; Duke chooses one, others -1 = all) | 3.5 |
| mirror cook rule for 560 (over-picture, `cstat` bit 5, first wall per sector) | 3.1 |
| reflection visibility 3/4 for Duke's mirror view | 3.2 |
| tile view for view screens: 96 x 96 tile shown, drawn at 64 x 64 | 4.2 |
| `game_view_t.fov_q16` | 5.4 |
| live sky values `sky_bits`, `sky_off[8]`, `sky_scale` | 6.4 |
| panning in `game_surface_t` | 6.3 |
| palette id 5 = slime; TLUT variants for water and slime | 9.2 |
| no floor-over-floor view | 2.3 |

## 14. Picture fixtures

`$B64_WORK/fixtures/duke/pic/<set>/`, made by `test/oracle/duke/view.py
pics` (`verify` captures again and compares every file; `skyshift` prints
6.2's numbers) with oracle patch
`test/oracle/patches/duke/0010-duke-oracle-view.patch` on top of the base
oracle (`duke-oracle-fixtures.md`; `pic` and `picplayer` are the base's);
manifest `manifest/pic.json` (oracle build, patch and binary hashes, the
GRP's hash, every file's size and SHA-256). Skill 3, god mode.

Job commands of patch 0010 (in its header): `place` (player 0 put at a
pose, at rest), `pic2d` (the whole frame from player 0's view: 3D view and
the 2D layer, with the screen size given, drawn 16 times over a cleared
frame, the last kept), `viewstate` (the `.view` file below), `hitwall` (the
game's wall hit by player 0), `nextmap` (the next level entered as after a
level exit, no new game), `dumptile`.

Files: `<pose>-<W>x<H>.png` (the frame through its palette),
`-tinted.png` (through the palette after the screen tint, `pic2d` only),
`.rgb` (the palette, 256 x 8-bit RGB), `.pose`; `<name>.view`, text, one
value per line: player position, angle, `horiz`, `look_ang`, sector,
`newowner`; every mirror (wall, sector behind, over-picture, `cstat`,
|dx| + |dy| from the player) and the nearest one; `pskybits`,
`parallaxyscale`, `parallaxtype`, `pskyoff`; the cloud sectors with their
ceiling panning and the running offsets; the active view screen with its
counter, owner and `yvel`; the run-time screen tile's size and state;
`ud.camerasprite`; the frame and player visibility, the level constant, the
flash end and the clock; the player's palette, fade colour and counter,
spit counter, roll, the quake counter; `viewingrange`, `yxaspect`, the
player sprite's `yrepeat`, the screen size. `screen-tile.tile`: `w h` and
the tile's bytes.

| Set | Map | Pictures and states |
|---|---|---|
| `e1l1` | `E1L1` | `start` (player's view, 320 x 200 and 640 x 480; `start.view`), `hud-s0`, `-s4`, `-s8`, `-s12`, `sky-h100`, `-h200`, `-h299` at the start (scale 17408), `mirror` and `mirror-broken` (wall 355, before and after a rocket hit; `.view` of each), `camera` and `camera-hud` (looking through camera 536 from screen 608; `open-1`, `camera.view`), `screen` (the screen showing the camera's tile; `screen-before`, `-near`, `-drawn.view`, `screen-tile.tile`), `shot` (`shot-24`, `-25`, `-after.view`), `nodraw` (`nodraw-35`, `-after.view`) |
| `e2l1` | `E2L1` | `sky-h299` (scale 32768; `start.view`) |
| `e4l9` | `E4L9`, `E4L10` | `e4l9.view`, `e4l10-after-e4l9.view` and picture, `e4l10-new-game.view` and picture |
| `e4l1` | `E4L1` | `clouds-a`, `clouds-b` (8 ticks apart; `clouds-0`, `-1`, `-2.view`) |

112 files, 1.3 MB; a second capture is identical file for file [oracle].

## 15. Open points

1. **Mirror choice** (3.2): the engine's mirror path draws every visible
   mirror; Duke's original draws the nearest intact one only. Following
   the original needs `game_view_t.mirror`; drawing every visible mirror
   is a visible difference only in the four maps with two mirrors.
2. **Tile views** (4.2): render to texture (`B64_TILE_VIEWS`) or the
   still picture; the engine owner decides, as for Shadow Warrior.
3. **Sticky sky scale** (6.1): reproduce (recommended) or use the per-map
   value.
4. **Demo cameras** (4.4): needed only if the front end plays the demos.

**Main's rulings (2026-12-06):**
- `game_view_t.mirror` (the nearest intact mirror only) is approved for the
  engine owner.
- In-world view screens show their art still, as SW's TV cameras do (the
  render-to-tile cost ruled out there). Using a screen switches the main
  view to the chosen camera with its overlay, drawn as an ordinary view.
- Sky: live per-map values with the sticky scale reproduced; cloud panning
  through the surface overrides is approved for the engine owner.
- Demo cameras: not needed (no demos, `duke-ui.md`).
