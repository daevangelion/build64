# Blood view layer

What Blood's own view code adds on top of the generic Build renderer, stated as behaviour the engine's renderer (`engine/`) or
the game port (`game/blood/`) has to provide. Generic Build drawing rules (walls, floors, sprite alignment types, the shade
and visibility formula, translucency levels, mirrors and stacked sectors) are in `build-render.md`; this document refers to it
as "build-render.md (section on ...)" and does not restate it.

Scope: Blood v1.21 behaviour. Left out on purpose: modern map extensions, widescreen HUD variants, hardware-renderer paths,
the multiplayer and capture-the-flag HUD (one-line mentions only), level statistics, frame-rate counters, console.

Tags (PROVENANCE.md section 6): `[data]` = checked by parsing the player's data files (script named; scripts are in the vault
notes directory `BloodView/`), `[static]` = read from the reference implementation, not yet confirmed by data or oracle,
`[oracle vr-e1m1]` = measured on posed oracle pictures of E1M1 (method in `build-render.md` section 12.2), `[n64]` =
Nintendo 64 hardware rule. Paragraphs headed "Recommendation" are design advice for the N64 port, not statements about the
original.

## 0. Conventions

- Angles 0..2047 (2048 = full turn, 0 = +x, 512 = +y, map y points down). z is 16 units per xy unit and grows downward. Game
  tick 30 Hz; the game clock counts 120 per second, 4 per tick ("clock ticks"). [static]
- `sin(a)`, `cos(a)`: the game's table, scale 2^30. It is the resource `COSINE.DAT` in `BLOOD.RFF`: 512 little-endian int32
  covering the first quadrant of cosine, mirrored for the rest; entry 0 = 2^30; the full table differs from round(2^30 x cos)
  by at most 1. [data c1_resources.py, c4_qav_view.py]
- `ms(n, a, b)` = (a x b) >> n with a 64-bit product and an arithmetic shift (rounds toward minus infinity). `lerp16(a, b, f)`
  = a + ms(16, b - a, f). `clamp(v, lo, hi)`. [static]
- View random numbers come from a generator separate from the simulation's (drawing must never advance the simulation
  generator). State s is 32-bit, initially 1. One step: if bit 31 of s is set, s = ((s << 1) xor 0x20000004) or 1, else s = s
  << 1; the output is s and 0x7FFF. `vrand(n)` = ms(15, output, n), range 0..n-1. `vrand2(n)` = ms(14, output, n) - n, range
  -n..n-1. [static]
- Map extension records ("X-records"): fields are packed least significant bit first; "bit k" means bit (k mod 8) of byte (k
  div 8); a field of several bits has its least significant bit at the lowest position. Field names are in
  `docs/formats/src-*`; this document gives meaning and bit position. The sector X-record is 60 bytes (480 bits defined), the
  wall X-record 24 bytes, the sprite X-record 56 bytes on disk of which 416 bits are defined. [data c3_e1m1.py: sizes 60/24/56
  in E1M1; the 14-bit field at bits 0..13 equals the owning sector, wall or sprite index in 8714 of 8714 sector and wall
  records of all 55 maps and 451 of 451 sprite records of E1M1]
- A sprite's `lotag` is Blood's object type, its `hitag` a flag word, and `statnum` its list class: 0 decoration, 1 effect, 2
  explosion, 3 item, 4 thing, 5 projectile, 6 active actor ("dude"), 7 inactive actor, 11 trap, 14 stuck flare. [static]

## 1. View position

### 1.1 Per-tick view state kept by the player code

The game code updates these once per tick for every player; the view only reads them. They are simulation state (they are part
of the reference's state checksum). [static]

Posture constants (human form; the beast form uses the same numbers): [static]

| Posture | Eye above sprite z | Weapon above sprite z | Pace walk/run | Bob v | Bob h | Sway v | Sway h |
|---|---|---|---|---|---|---|---|
| 0 standing | 0x1600 (5632) | 0x1200 (4608) | 14 / 17 | 24 | 16 | 32 | 80 |
| 1 swimming | 0x1400 (5120) | 0x1000 (4096) | 14 / 17 | 24 | 16 | 32 | 80 |
| 2 crouching | 0x0800 (2048) | 0x0600 (1536) | 22 / 28 | 24 | 16 | 16 | 40 |

The player sprite's `z` is the line "tile height / 2 + picanm y offset" of its picture (the reference point of a sprite with
`cstat` bit 128); see the extents rule in 2.6. [data c5_misc.py: E1M1 sprite 203 has z 21088, bottom 22528 = its sector's
`floorz`]

**View z and weapon z** are two damped springs following the sprite. Per tick, with `zv` the sprite's vertical velocity (16.16
z per tick), `E` the eye height and `W` the weapon height of the current posture: [static]

- view velocity = lerp16(view velocity, zv, 0x7000); d = sprite z - E - view z; view velocity += ms(16, d << 8, d > 0 ? 0xA000
  : 0x1800); view z += view velocity >> 8.
- weapon velocity = lerp16(weapon velocity, zv, 0x5000); d = sprite z - W - weapon z; weapon velocity += ms(16, d << 8, d > 0
  ? 0x8000 : 0x0C00); weapon z += weapon velocity >> 8.
- On spawn and teleport both are reset to sprite z - E and sprite z - W with zero velocity.

Worked example (sprite z steps down by 1024 with zv = 0): tick 1 velocity 163840, view z +640; tick 2 velocity 153600, +600
(total 1240, past the target); tick 3 velocity 81216, +317; the view peaks at +1695 on tick 5 and then returns slowly at the
weak constant (1637, 1547, ...). This overshoot is the landing dip. [static]

**Bob and sway.** State: bob strength `S` (0..60), bob phase `P`, sway phase `Q` (both 0..2047). Per tick, after movement:
[static]

1. S = max(S - 4, 0).
2. Not swimming, and the sprite X-record's height-above-floor field (bits 384..399, units of 256 z) is below 256: P = (P + 4 x
   pace) and 2047; Q = (Q + (4 x pace) / 2) and 2047; if S is below the cap (60 running, 30 walking) then S = min(S + v, cap),
   where v = (max(|vx|,|vy|) + (3 x min(|vx|,|vy|) >> 3)) >> 16 for the sprite's 16.16 xy velocity.
3. Swimming: P = (P + 17) and 2047; Q = (Q + 17) and 2047.
4. Outputs (bv, bh, sv, sh = posture bob/sway constants):
   - bob z = ms(30, bv x S, sin(2P)); when swimming bv x 10 replaces bv x S;
   - bob side = ms(30, bh x S, sin(P - 256));
   - sway y = ms(30, sv x S, sin(2Q));
   - sway x = ms(30, sh x S, sin(Q - 341)).

Worked numbers (standing): walking steady state S = 30, phase step 56 per tick, one vertical bob cycle every 18.3 ticks; |bob
z| up to 720 z units, |bob side| up to 480 (30 xy units after the >> 4 of 1.2), weapon sway up to 3 pixels vertically and 9
horizontally; first ticks from rest give bob z 242, 456, 617, 706, 712, 634. Running: S = 60, step 68, |bob z| 1440, side 960
(60 xy units), weapon 7 and 18 pixels. [data c4_qav_view.py, computed with the game's cosine table]

**Look and horizon.** The look value `L` is an integer in -60..60 (positive = up). Look-up and look-down keys change it by 4
per tick, the centre command moves it by 4 per tick toward 0, analogue look input is added and the result clamped. The horizon
offset `h` is ms(30, 120, sin(8L)) for L > 0, ms(30, 180, sin(8L)) for L < 0, 0 for L = 0: range -180..119. [static]

| L | -60 | -40 | -20 | -4 | 0 | 4 | 20 | 40 | 60 |
|---|---|---|---|---|---|---|---|---|---|
| h | -180 | -150 | -85 | -18 | 0 | 11 | 56 | 99 | 119 |

[data c4_qav_view.py, computed with the game's cosine table]

**Slope look** (an option; the reference's default is off): per tick, if the player is within 16 units (of 256 z) of the floor
and standing on a sector floor with `floorstat` bit 1 (sloped), take z1 = floor z under the player and z2 = floor z 64 units
ahead along the facing angle; if that point is in the same sector, slope offset = lerp16(slope offset, ((z1 - z2) << 16) >> 3,
0x4000). Otherwise slope offset = lerp16(slope offset, 0, 0x4000), snapped to 0 when its magnitude is below 4/65536. The slope
offset is a 16.16 horizon offset. [static]

**Effect counters** (all clamped at 0 from below): [static]

| Counter | Set by | Typical values | Per-tick change | Used in |
|---|---|---|---|---|
| recoil | firing: 20, 30 or 50 by weapon | 0..50 | -4 | 1.2 step 3 |
| flash | firing: 20..45; fire spray adds 5 up to 50 | 0..50 | -4 | 3.4 |
| explosion shake | each tick: sum over active explosions of (q << 16) / d2 | see 1.4 | recomputed every tick | 1.4 |
| quake | earthquake trigger: (strength << 16) / d2; a stomping boss adds 4 x damage | 0..unbounded | -4 | 1.4 |
| pain | damage taken: += damage >> 3 (damage in 1/16 health), cap 600 | 0..600 | -4 | 4.2 |
| pickup | item picked up: 30 | 0..30 | -4 | 4.2 |
| blind | spider bite: +64 or +128 up to 256; choking hand: + 4 x (difficulty + 2) per choke step up to 128; voodoo hit: 128 | 0..256 | -4 | 4.2 |
| choke | drowning with no air left: +4 per tick | 0..unbounded | 0 when not under water or air remains | 4.2 |

d2 = dx^2 + dy^2 + dz^2 + 0x40000 with dx, dy = xy difference >> 4 and dz = z difference >> 8 between the source and the
player sprite; q is the explosion's quake value: 80, 160, 240, 0, 0, 0, 60, 160 for explosion kinds 0..7. [static]

### 1.2 Camera assembly, per drawn frame

First-person camera, in this order. Inputs are the per-tick values of 1.1 (interpolated, 1.3). [static]

1. x, y = player sprite position; z = view z; ang = player angle; h = look horizon offset; side = bob side; bz = bob z; wx =
   sway x; wy = sway y; wd = weapon z - view z - 0xC00.
2. Shake (1.4): h += shake h; ang += shake ang; x += shake x; y += shake y; z += shake z; wx += shake wx; wy += shake wy.
3. Recoil kick: h += ms(30, 2^30 - cos(4 x recoil), 30): 5 for recoil 50, 2 for 30, 0 for 20 and below.
4. Horizontal bob: x -= ms(30, side, sin(ang)) >> 4; y += ms(30, side, cos(ang)) >> 4 (a sideways shift, to the right of the
   facing direction for positive values).
5. Vertical bob: z += bz.
6. If the slope-look option is on: h += slope offset.
7. Head pivot: z += 10 x h (integer part of h). Looking fully up moves the camera 1190 z units down, fully down 1800 up.
8. If the camera crossed a stacked-sector link, x, y, z and the sector are moved to the linked sector (mechanism:
   build-render.md, section on stacked sectors).
9. Delirium (1.5): ang += delirium turn.
10. Keep the camera inside its sector: with slope-aware floor and ceiling heights at (x, y): if z >= floor z then z = floor
    z - 128; if z <= ceiling z then z = ceiling z + 128.
11. h = clamp(h, -200, 200).
12. Draw the world with Build's `drawrooms` at (x, y, z, ang) in the player sprite's sector with horizon value **90 + h +
    delirium pitch**.

The default horizon centre Blood uses is **90**, not Build's 100: with h = 0 the horizon line is 10 rows above the middle of a
200-row view (the view looks slightly down). 100 exists only as a later option. [static]

Recommendation (N64): the horizon is a vertical shear of the projection, not a camera pitch. In a 320x240 view with square
pixels the horizon row is 120 + 1.2 x (90 + h - 100); how a horizon value maps to the projection is defined in build-render.md
(section on the view transform). [n64]

The weapon layer origin on the 320x200 virtual screen (section 5.4) is x = (wx >> 8) + 160, y = (wy >> 8) + 220 + (wd >> 7).
At rest: standing and swimming wd = 0x400 - 0xC00 = -2048, origin (160, 204); crouching wd = -2560, origin (160, 200). The
look value does not move the weapon. [static]

### 1.3 Interpolation between ticks

The original draws more often than 30 Hz and blends the previous tick's value toward the current one with f = clamp((clock -
clock of the current tick + 4) x 65536 / 4, 0, 65536): value = lerp16(previous, current, f); angles take the shortest arc.
Blended values: camera x, y, view z, weapon z delta, angle, look horizon, slope offset, bob z, bob side, sway x, sway y,
screen tilt, delirium turn and pitch; x, y, z and `ang` of every sprite the simulation moved in the tick; `floorz`,
`ceilingz`, `floorheinum` of moving sectors; x, y of moving wall points. [static]

Recommendation (N64): the port presents one frame per tick, so use f = 65536 everywhere (current values) and keep no
previous-tick copies. Nothing else depends on the blending. [n64]

### 1.4 Shake

Evaluated once per drawn frame with the view generator. For each of the two sources (explosion shake, quake) that is non-zero:
n = min(8 x value, 2000); shake h += vrand2(n >> 8); shake ang += vrand2(n >> 8); shake x += vrand2(n >> 4); shake y +=
vrand2(n >> 4); shake z += vrand2(n); shake wx += vrand2(n); shake wy += vrand2(n). All seven start at 0 each frame. [static]

Worked example: a kind-1 explosion (q = 160) 1024 xy units away: d2 = 64^2 + 0x40000 = 266240, value = (160 << 16) / 266240 =
39, n = 312: horizon and angle jitter +-1, position +-19 xy units, z +-312, weapon +-1 pixel. A quake value of 250 or more
saturates n at 2000: horizon and angle +-7, position +-125 units, z +-2000, weapon +-7 pixels. [static]

### 1.5 Tilt (roll), delirium

The view is rolled only by the delirium effect (delirium mushroom; in multiplayer also the "finish him" death). Per tick, with
T = 2 x game clock, time left `t` (clock ticks) and k = min(t, 512) / 512: [static]

- tilt = ms(30, sin(2T)/2 + sin(3T)/2, 170 x k) (range +-170 angle units, about +-30 degrees);
- turn = ms(30, sin(3T)/2 + sin(4T)/2, 170 x k), added to the view angle;
- pitch = ms(30, sin(4T)/2 + sin(5T)/2, 20 x k), added to the horizon. (When t < 512, k is applied by scaling the constants
  170 and 20 with ms(16, c, (t << 16) / 512) first.)
- When the effect is not active, turn and pitch are 0 and tilt moves 8 units per tick toward 0.

The original renders the tilted view into a square off-screen tile and draws it rotated by `tilt` with `rotatesprite`, zoomed
so that it covers the view; while delirious that draw is translucent over the previous frame's picture (about 2/3 new frame),
a motion blur. Net effect: the picture is rotated about the view centre by `tilt` in the rotation sense of 5.1, with no change
of scale. The sign of the roll is not confirmed by a capture. [static]

Recommendation (N64): roll the projection by tilt x 360/2048 degrees; the motion blur can be dropped. [n64]

### 1.6 Zoom, third person, death

- There is no zoom or field-of-view change in the first-person view of v1.21. A field-of-view setting is a later option; its
  default equals Build's standard view. [static]
- Third-person (chase) view: the camera is pulled back up to 1280 units behind the player along the view direction, less when
  a wall is in the way; the player's own sprite is then drawn translucent. Not needed on the N64. [static]
- Dead player: every tick the death timer rises by 4 and, unless the kneeling "finish him" sequence plays, the look horizon
  offset is forced to ms(16, 0x8000 - (cos(min(8 x timer, 1024)) >> 15), 120): 0, 17, 60, 102, 120 at timer 0, 32, 64, 96,
  128, then 120 (a 32-tick sweep to looking up). The view angle turns to face the killer's sprite. Eye height, bob and the
  springs keep running unchanged; the weapon layer is empty (no current weapon). [static]

### 1.7 View sizes and border

The original has one setting with these states: [static]

| State | 3D view (320x200 units) | 2D furniture |
|---|---|---|
| full, no HUD | 0..319 x 0..199 | none |
| full, mini HUD (the reference's default) | 0..319 x 0..199 | two corner panels and numbers (5.3) |
| full bar | 0..319 x 0..174 | status bar tile 2200 over rows 144..199 (5.2) |
| shrunk 1..4 | x 20k..319-20k, y floor(174k/16)..174-floor(174k/16), k = 1..4 | status bar plus border |

The border of the shrunk states is tile 253 (128x128) tiled over the screen outside the view, with a 3-pixel bevel: left and
top strips at shade 20 pal 0, right and bottom strips at shade 10 pal 1. [static]

Recommendation (N64): implement "full, mini HUD" and "full, no HUD" only; optionally "full bar". The shrunk states exist to
save fill on slow PCs and are not needed. [n64]

## 2. Sprite pass

Build hands the game the list of sprites that may be visible this frame as copies (`tsprite`); the game edits the copies and
may append new ones before they are drawn. On the N64 this is the `game_view` per-sprite override step. The rules below are
applied to each copy in the order of the subsections; "the sprite" means the copy, "the map sprite" the original it was copied
from. A rule that sets `xrepeat` to 0 hides the sprite. [static]

### 2.1 Hidden sprites

- The map sprite's detail byte (the byte after `clipdist` in the sprite record) is greater than the detail option (0..4,
  default 4), or the map sprite is in no sector: hidden. [static]
- All 55 maps of the data have the detail byte 0 on every sprite, so the detail rule never triggers with them. [data
  c5_misc.py]
- The viewing player's own sprite: `cstat` bit 15 (invisible) is set for the duration of the draw in first person, so the
  engine never lists it. [static]
- A choking hand (actor type 212) while it grips a player; respawn markers when the option is off (2.5); `xrepeat` 0 and the
  invisible bit as set by the simulation are honoured by the engine itself. [static]

### 2.2 Picture selection (picanm view types)

The view type is bits 28..30 of a tile's 32-bit `picanm` word (bit 31 is unrelated). Census of the 4417 non-empty tiles: type
0: 4078, type 1: 256, type 2: 11, type 3: 12, type 6: 36, type 7: 24; types 4 and 5 do not occur. [data c2_tiles.py]

Selection yields a group number n; the picture is then advanced n times by "animation frame count field (picanm bits 0..5) +
1", re-reading the field at each step. In the data every type-1 and type-2 tile has frame count 0, so the group pictures are
consecutive tiles (5 and 8 of them), and none of them is empty. [data c4_qav_view.py]

| Type | Meaning | Group number n | x-flip (`cstat` bit 2) |
|---|---|---|---|
| 0 | single view | switches only: sprite types 20 and 21 use n = 1 when the X-record state bit (bit 14) is set; sprite type 22 (combination switch) uses n = the X-record's first data word (bits 128..143, signed); otherwise 0. Requires an X-record. | unchanged |
| 1 | 5 views, mirrored | k from the octant rule; n = k if k <= 4, else 8 - k | cleared if k <= 4, set if k >= 5 |
| 2 | 8 views | n = k | unchanged |
| 3 | grounded / airborne | with an X-record: n = 1 if the simulation recorded no floor contact for it; without: n = 1 if the floor z under the sprite is greater than the sprite's bottom (2.6); else 0 | unchanged |
| 6 | voxel object | 0 (see 2.3) | unchanged |
| 7 | spinning voxel object | 0 (see 2.3) | unchanged |

[static]

Octant rule: let (dx, dy) = camera xy - sprite xy, rotated by the angle 128 - `ang` (x' = dx cos - dy sin, y' = dx sin + dy
cos, rounded to nearest). k is: 0 if x' >= 0, y' >= 0, |x'| >= |y'|; 1 if x' >= 0, y' >= 0, |x'| < |y'|; 2 if x' < 0, y' >=
0, |x'| < |y'|; 3 if x' < 0, y' >= 0, |x'| >= |y'|; 4 if x' < 0, y' < 0, |x'| >= |y'|; 5 if x' < 0, y' < 0, |x'| < |y'|; 6 if
x' >= 0, y' < 0, |x'| < |y'|; 7 otherwise. Equivalent closed form: k = floor(((bearing from the sprite to the camera - `ang` +
128) mod 2048) / 256), i.e. k = 0 when the sprite faces the camera, and k counts 45-degree steps of the camera going clockwise
on the map around the sprite (the +y direction is 512). [data c4_qav_view.py: the two forms agree on 22690 of 22690 sampled
directions away from the octant boundaries]

Worked examples, E1M1, camera at the player start (7658, 38271); tile 1745 is type 1 and tiles 1745..1749 are its five views
(sizes 35x31, 86x32, 135x29, 75x31, 36x31): [data c4_qav_view.py]

| Sprite | `ang` | Position | Bearing to camera | (bearing - ang + 128) mod 2048 | k | Tile | x-flip |
|---|---|---|---|---|---|---|---|
| 203 | 512 | (9856, 19968) | 551.0 | 167.0 | 0 | 1745 | no |
| 204 | 256 | (10496, 20096) | 562.5 | 434.5 | 1 | 1746 | no |
| 205 | 768 | (10240, 20224) | 558.3 | 1966.3 | 7 | 1746 | yes |

Tile animation inside a group (the engine's animated-tile rule, build-render.md section on tiles) uses Blood's clock and a
per-object phase: the frame counter is (game clock + phase) >> picanm speed, as unsigned 32-bit arithmetic, where the phase is
0 for walls, floors and ceilings and, for a sprite, the CRC-32 (the common reflected polynomial 0xEDB88320, initial value 0)
of the two bytes of the 16-bit value 32768 + sprite index, low byte first. Animated sprites therefore do not animate in step
with each other. [static]

With that rule sprite 0 has phase 2892075487 and sprite 1 3044712606. [data c5_misc.py]

### 2.3 Voxel types 6 and 7

`voxel.dat` is 4096 int16 (tile -> voxel model id, -1 = none). All 60 tiles of type 6 or 7 are below 4096; 58 have a model id
that exists as a `KVX` resource in `BLOOD.RFF` (64 such resources, ids 0..63); tiles 605 and 606 are type 6 with id -1. No
tile of another type has a model. [data c2_tiles.py]

With voxels on (detail option 4), a type 6/7 sprite whose `hitag` bit 4 (0x10, respawn pending) is clear is drawn as its voxel
model with flips and alignment bits cleared; type 7 models spin: model angle = (8 x clock) and 2047, one turn per 256 clock
ticks (2.13 s). [static] Placement, scale, axes and the oracle check: `build-render.md` section 6.7.

With voxels off the sprite is left untouched: the tile named by `picnum` is drawn as an ordinary sprite with its own `cstat`,
repeats and picanm offsets, group 0, no spin. **This is what the N64 engine draws.** [static]

### 2.4 Shade

For every listed sprite: [static]

    shade = clamp(sprite.shade + S + T(picnum after 2.2), -128, 127)
    S = ceilingshade + T(ceilingpicnum)   if ceilingstat bit 0 (parallax sky)
                                          and floorstat bit 15 is clear
      = floorshade + T(floorpicnum)       otherwise

of the sprite's sector, read after the lighting effects of section 3 were applied. T is a per-tile shade table loaded from an
optional file `SHADE.DAT`; the data has no such file and no such resource, so **T = 0 for every tile**. [data c1_resources.py]

`floorstat` bit 15 ("use the floor shade even under a sky") is set on 13 sectors in the 55 maps; 1970 sectors have a sky
ceiling. [data c5_misc.py]

Worked examples (E1M1): sprite 203 (shade -8) in sector 57 (`floorshade` 36, no sky) is drawn at shade 28; sprite 57 (shade
-8) in sector 38 (`floorshade` 12 plus the lighting wave) at 4 plus the wave; sprite 8 (shade -8) in sector 59 (`floorshade`
0) at -8. [data c5_misc.py]

Later rules override this value (table 2.5). An actor or thing whose X-record burn timer (bits 352..367) is non-zero flickers:
shade = clamp(shade - 16 - vrand(8), -128, 127), a new random value each frame. The flames on a burning actor are ordinary
effect sprites spawned by the simulation, not by the view. [static]

### 2.5 Flags, palette and per-class rules

Applied after the shade, in this order:

- `hitag` bit 4 (0x10) set and the map sprite's `owner` equal to 3: the sprite is a respawn marker: tile 2272 + 2 x (X-record
  bits 92..93), shade -128, `cstat` bits 1 and 9 cleared, `xrepeat` = `yrepeat` = 48 if respawn markers are enabled for its
  class (item and ammo respawn setting 2, weapon setting 3), else 0. [static]
- The marker tiles are 2272 (5x4) and 2274, 2276, 2278 (18x20, two-frame animations). [data c2_tiles.py]
- `hitag` bit 8 (0x100): add the smoke effect (table 2.7). `hitag` bit 10 (0x400): set `cstat` bit 2 (x-flip). `hitag` bit 11
  (0x800): set `cstat` bit 3 (y-flip). The simulation sets these at run time. [static]
- None of the three `hitag` bits is set on any sprite of the 55 maps as loaded. [data c5_misc.py]
- "Sector colour": if the sprite's sector has an X-record with the colour flag (bit 192) set, `pal` = the sector's `floorpal`
  (also when that is 0). Applies where the table says so. [static]
- 80 sectors in the 55 maps carry the colour flag, none in E1M1. [data c3_e1m1.py]

| `statnum` | Condition | Change |
|---|---|---|
| 0 | type 32 (candle), no X-record or state bit set | shade -128; add halo effect |
| 0 | type 32, state bit clear | shade -8 |
| 0 | type 30 (torch), no X-record or state bit set | `picnum` + 1; add torch flame effect |
| 0 | type 30, state bit clear | add smoke effect |
| 0 | other | sector colour |
| 3 | types 100..106 (keys) | shade -128; sector colour |
| 3 | other items | sector colour |
| 5 | type 302 (tesla, alternate fire) | `yrepeat` = 128; set `cstat` bit 5 (floor-aligned) |
| 5 | type 306 (tesla) | add tesla glow effect |
| 5 | type 300 (thrown knife) | add trail effect |
| 5 | types 301, 303 (flares) | add flare halo; type 301 also: ceiling glow if the sector ceiling is not a sky and (z - `ceilingz`) >> 8 < 64; floor glow if the floor is not a sky and (`floorz` - z) >> 8 < 64 |
| 6 | type 212 gripping a player | hidden |
| 6 | any | sector colour; if the viewer has beast vision: shade -128 |
| 6 | player sprite (types 231..238) with invisibility, viewer without beast vision | set `cstat` bit 1 (translucent); `pal` 5 |
| 6 | player sprite with invulnerability (and not the previous row) | shade -128; `pal` 5 |
| 6 | player sprite with reflective shots | add reflective ball effect |
| 6 | player sprite firing, not the viewer in first person | add muzzle flash effect |
| 6 | not the viewer's own sprite in first person, and floor z under the sprite >= camera z | add shadow |
| 11 | type 454 (circular saw) | with d1, d2 = the X-record's first and second data words (bits 128..143, 144..159): state bit set and d1 non-zero: tile 772, plus the blade effect if d2 non-zero; state clear: tile 773 if d1 non-zero else tile 656 |
| 4 | any | sector colour; add shadow if `hitag` bit 0 is set, floor z under the sprite >= camera z, and the sprite is either not of a thing type (400..435) or has no recorded floor contact |

[static]

- Player sprites carry `pal` 11 + (team and 3) from the simulation (the lookups `P1`..`P4`); in single player that is 11.
  [static]
- Actors of `statnum` 7 (inactive) get none of the `statnum` 6 rules, so no shadow. [static]
- Torch tiles in the maps are 560, 570, 550, 564, 554, 572 (lit picture = next tile); candles are tile 938. E1M1 has five
  type-30 torches (tile 570, no X-record, so always lit, drawn as tile 571 15x23) and no candle. [data c5_misc.py, c3_e1m1.py]
- Translucent or otherwise special-looking enemies (for example the phantasm) get their look from the `cstat`, `pal` and shade
  the simulation writes into the map sprite; the view pass adds nothing for them. [static]
- Blood trails, smoke puffs, sparks, splashes, gibs and shell casings are real sprites created by the simulation and need no
  view rule. [static]

### 2.6 Sprite extents

Used by the effects: for a sprite that is not floor-aligned (`cstat` bits 4..5 not equal to 2): with H = tile height, C =
floor(H / 2) + picanm y offset: top = z - (yrepeat << 2) x C; bottom = z + (yrepeat << 2) x (H - C). For a floor-aligned
sprite top = bottom = z. [static]

Example: E1M1 sprite 203: tile 1745 (35x31, y offset 1), `yrepeat` 24, z 21088: C = 16, top 19552, bottom 22528 (= the
sector's `floorz`). [data c5_misc.py]

### 2.7 Effect sprites

Each effect appends one sprite (the trail appends five) that starts as: position, `ang` and `owner` of the parent, sector of
the parent, `cstat` 128 (z is the picture's centre line), `xrepeat` = `yrepeat` = 64, shade 0, `pal` 0, sort class 32767
(2.8). Entries below list only what differs. "Detail" is the minimum value of the detail option (default 4). "Top" and
"bottom" are the parent's extents (2.6). Tile sizes: [data c2_tiles.py]; everything else in the table: [static].

| Effect | Detail | Tile (size, animation) | Position | Repeats | `cstat` added | Shade | `pal` |
|---|---|---|---|---|---|---|---|
| Shadow | 4 | parent's current tile | z = slope-aware floor z under the parent, then z -= (yrepeat << 2) x (H - C) of that tile, so the squashed picture stands on the floor | x = parent's; y = parent's >> 2 | 2 | 127 | 5 |
| Flare halo | 4 | 2427 (42x41) | parent | parent's | 2 | -128 | 2 |
| Ceiling glow | 4 | 624 (64x64, 2 frames) | x, y of parent; z = sector `ceilingz` | 64 | 106 (translucent, y-flip, floor-aligned, one-sided) | ((parent z - `ceilingz`) >> 8) - 64 | 2 |
| Floor glow | 4 | 624 | x, y of parent; z = sector `floorz` | n = (`floorz` - parent z) >> 8 for both | 98 (translucent, floor-aligned, one-sided) | n - 32 | 2 |
| Torch flame | 0 | 2101 (26x37, 14 frames) | z = top | both = parent tile width x parent `xrepeat` / 32 | - | -128 | 0 |
| Smoke | 0 | 672 (64x124, 4 frames) if the parent's type is an actor type (200..253), else 754 (16x125, 4 frames) | z = top | parent's | 2 | 8 | 0 |
| Halo (candle) | 4 | 626 (64x64, 2 frames) | z = top | 24 | 2 | 26 | 0 |
| Tesla glow | 1 | 2135 (45x45) | parent | parent's | 2 | -128 | 0 |
| Trail (5 copies, i = 0..4) | 4 | parent's tile | parent position moved 128 + 128 i units along direction (`ang` + 1024), or (`ang` + 512) if the parent is wall-aligned (`cstat` bit 4); sector found again for each copy | parent's | 2, and for i < 2 also 512 | max(parent shade - 16, -128) | 0 |
| Saw blade | 1 | 775 (60x64, 3 frames) | parent | x = parent's; y = 64 | 2 and 512 if detail > 1 | max(parent shade - 32, -128) | 0 |
| Reflective ball | 0 | 2089 (71x71) | parent | 64 | 2 | 26 | 0 |
| Muzzle flash (other players) | 0 | 2605 (25x21, view type 1) | 576 units ahead of the player along `ang` (standing; ms(28, 0x90, cos/sin)); z = player sprite z - 0xC00 (standing) | 64 | - | -128 | 0 |

Worked examples: the shadow of E1M1 sprite 203 (tile 1745, repeats 24, 24) has repeats 24, 6 and is lifted (6 << 2) x (31 -
16) = 360 z above the floor z; the flame on torch sprite 57 (tile 571 width 15, `xrepeat` 64) has repeats 30, 30 and sits at
the torch's top. [data c5_misc.py]

Notes: [static]

- Shadow: at shade 127 every lookup row is the darkest; the result is a black, translucent, quarter-height copy of the actor's
  current picture. It is omitted below detail 4, for the viewer's own sprite in first person, when the floor is above the
  camera, and for inactive actors. The parent's x-flip is not copied, so the shadow of a mirrored view (k = 5, 6, 7) is not
  mirrored.
- Floor glow: n is taken as an unsigned 8-bit value; with the condition of table 2.5 it is 0..63. The glow is smallest and
  brightest (shade -32) when the flare is at the floor and grows and dims with the flare's height (shade 31 at n = 63). A
  floor-aligned sprite of tile 624 at repeat r spans 16 r units.
- `cstat` bit 1 alone is the more transparent of Build's two translucency levels and bits 1 + 9 the more opaque one
  (build-render.md, section on translucency); in Blood's table the weights are 1/3 and 2/3 (4.1).
- Defined in the reference but never triggered in v1.21 single player: a low torch flame and low smoke (same as above at the
  parent's bottom), a large flame (tile 908), an orbiting-spark effect (tile 1720), flag sprites (tile 3558, capture the flag)
  and the weapon icon above other players (multiplayer option). They need no implementation.

### 2.8 Second pass and ordering

After all listed sprites were processed, the appended effect sprites alone get the picture selection of 2.2 for types 1 and 2
(the muzzle flash tile 2605 is type 1) using their own position and `ang`. They get no sector shade. [static]

Build sorts sprites back to front by depth and, at equal depth, by the sort class; effect sprites carry 32767 so that they
order after ordinary sprites at the same depth, which keeps a halo or flame in front of the object it belongs to. The
direction of that tie-break is not confirmed by a capture. [static]

Recommendation (N64): draw an effect sprite after its parent with a depth bias of a few units toward the camera (or with depth
compare "less or equal" and no depth write for the translucent ones). [n64]

## 3. Sector lighting, panning, scene brightness, generated tiles

### 3.1 Lighting wave

Decoded with the layout below, the wave type is <= 11 on every one of the 6798 sector X-records of the 55 maps, 3097 of them
have a non-zero amplitude, and the stored "applied offset" is 0 on all 101 of E1M1. [data c3_e1m1.py]

Sector X-record fields: [static]

| Bits | Width | Meaning |
|---|---|---|
| 14 | 1 | state (on/off) |
| 15..31 | 17 | busy: 0..65536, 65536 = fully on; set to state x 65536 at load |
| 110..117 | 8 signed | amplitude `A` (shade units; negative = brighter) |
| 118..125 | 8 | frequency `F` |
| 128..135 | 8 | phase `PH` |
| 136..139 | 4 | wave type `W` |
| 140 | 1 | always on |
| 141, 142, 143 | 1 each | apply to floor, to ceiling, to walls |
| 144..151 | 8 signed | offset currently applied (0 in every stored map record) |
| 192 | 1 | colour flag |
| 220..223, 412..415 | 4 each | alternate ceiling pal, alternate floor pal |

Only sectors whose amplitude is non-zero at level start take part. Once per drawn frame, before the world is drawn: [static]

1. Undo: if the applied offset `O` is non-zero, subtract it from `floorshade` (if the floor flag is set), `ceilingshade`
   (ceiling flag) and the `shade` of every wall of the sector (walls flag), and set O = 0.
2. If "always on" is set or busy is non-zero: a = A, or ms(16, A, busy) when "always on" is clear; b = (8 x PH + F x clock)
   and 2047; O = wave(W, b, a); add O to the same fields, each clamped to -128..127. (The undo does not know about the clamp;
   with the amplitudes in the data this does not matter.)
3. Colour flag: whenever step 1 removes a non-zero offset, and whenever step 2 applies a non-zero offset, the sector's
   `floorpal` is exchanged with the alternate floor pal (if the floor flag is set), `ceilingpal` with the alternate ceiling
   pal (ceiling flag), and afterwards each wall's `pal` is set to the sector's `floorpal` of that moment (walls flag). Net
   effect: while the applied offset is non-zero the sector shows the alternate floor and ceiling pals, while it is zero the
   original ones; the walls always show the floor's pal of the moment.

The clock is the 120 Hz game clock; one period of b is 2048 / F clock ticks (F = 5: 409.6 ticks, 3.41 s). A frequency of 0
freezes the wave at phase PH. [static]

Wave table (a = amplitude, b = 0..2047; `>>` is an arithmetic shift, so negative products round toward minus infinity):
[static]

| W | Shape | Offset |
|---|---|---|
| 0 | constant | a |
| 1 | square | (b >> 10) x a |
| 2 | triangle | (abs(128 - (b >> 3)) x a) >> 7 |
| 3 | rising saw | ((b >> 3) x a) >> 8 |
| 4 | falling saw | ((255 - (b >> 3)) x a) >> 8 |
| 5 | sine | (a + ms(30, a, sin(b))) >> 1 |
| 6 | flicker 1 | F1[b >> 5] x a |
| 7 | flicker 2 | (F2[b >> 5] x a) >> 2 |
| 8 | flicker 3 | (F3[b >> 5] x a) >> 2 |
| 9 | flicker 4 | (F4[b >> 4] x a) >> 2 |
| 10 | strobe | (ST[b >> 5] x a) >> 6 |
| 11 | one pulse | 0 if 4b > 2048, else (a - ms(30, a, cos(4b))) >> 1 |
| 12..15 | - | 0 |

The tables (index 0 first): [static]

- F1 (64): 0,0,1,0,1,1,1,1, 0,0,0,0,1,0,1,0, 1,1,0,1,0,0,1,1, 0,1,1,0,1,0,0,1, 0,0,1,1,0,1,1,1, 1,1,1,1,1,0,0,1,
  0,0,0,0,0,0,1,0, 1,1,0,0,1,1,0,1
- F2 (64): 1,2,4,2,3,4,3,2, 0,0,1,2,4,3,2,0, 2,1,0,1,0,2,3,4, 3,2,1,1,2,0,0,1, 1,2,3,4,4,3,2,1, 2,3,4,4,2,1,0,1,
  0,0,0,0,1,2,3,4, 3,2,1,2,3,4,3,2
- F3 (64): 4,4,4,4,3,4,4,4, 4,4,4,2,4,3,4,4, 4,4,2,1,3,3,3,4, 3,4,4,4,4,4,2,4, 4,4,3,4,4,4,4,4, 4,4,4,4,2,1,0,1,
  0,1,0,1,0,2,3,4, 4,4,4,4,4,4,3,4
- F4 (128): sixteen 0; then 4,0,0,3,0,1,0,1, 0,4,4,4,4,4,2,0; then 0,0,0,4,4,3,2,1, 0,0,0,0,0,0,0,1; then 0,0,0,0,0,2,1,2,
  1,2,1,2,1,4,3,2; then sixty-four 0
- ST (64): 64,64,64,48,36,27,20,15, 11,9,6,5,4,3,2,2, 1,1,1, then forty-five 0

Samples with a = 16 at b = 0, 256, ..., 1792: W1: 0,0,0,0,16,16,16,16; W2: 16,12,8,4,0,4,8,12; W3: 0,2,4,6,8,10,12,14; W4:
15,13,11,9,7,5,3,1; W5: 8,13,16,13,8,2,0,2; W11: 0,16,0,0,0,0,0,0. W5 with a = -16: -8, -14, -16, -14, -8, -3, 0, -3. [data
c4_qav_view.py, computed with the game's cosine table]

Use in the 55 maps (sectors with non-zero amplitude): W0 800, W1 6, W2 57, W3 10, W4 2, W5 436, W6 157, W7 1225, W8 294, W9
81, W10 8, W11 21. 1566 have always + floor + ceiling + walls, 1248 have floor + ceiling + walls without "always" (switched
lights); every other flag combination also occurs. [data c3_e1m1.py]

Worked example, E1M1 sector 64: amplitude -6, frequency 5, phase 0, wave 7, always on, floor + ceiling + walls, colour flag
clear; `floorshade` 8, `ceilingshade` 8. F2 values 0..4 give offsets 0, -2, -3, -5, -6 (note -6/4 and -18/4 round down to -2
and -5). Each table entry lasts 32 / 5 = 6.4 clock ticks; offsets by clock tick from 0: -2 (0..6), -3 (7..12), -6 (13..19), -3
(20..25), -5 (26..31), -6 (32..38), -5, -3, 0 (52..63), ...; one period is 409.6 clock ticks. Sampled at the 30 Hz ticks
(clock = 4n) the floor shade is 6, 6, 5, 5, 2, 5, 5, 3, 2, 2, 3, 3, 5, 8, 8, 8 for n = 0..15. Sprites in the sector take the
same offsets through 2.4. [data c3_e1m1.py, c4_qav_view.py]

Second example, E1M1 sector 70: amplitude -42, wave 0, "always" clear, state on: at level start busy = 65536, offset -42,
floor shade 49 - 42 = 7; when a switch turns the sector off, busy falls to 0 over the sector's transition time and the offset
follows ms(16, -42, busy). [static]

E1M1 has 50 lit sectors (28 of wave 7 at frequency 5, 20 of wave 0, 2 of wave 9), amplitudes -42..8. [data c3_e1m1.py]

Recommendation (N64): evaluate once per tick with clock = 4 x tick count. The wave writes into the live sector and wall
tables; to keep the simulation state independent of drawing, either apply the offset in the renderer when it reads the shade
or exclude the offset from the state hash. [n64]

### 3.2 Panning

Sector X-record: pan always (bit 152), pan floor (153), pan ceiling (154), pan speed `V` (bits 160..167), pan angle `PA` (bits
168..178), fractional accumulators: ceiling x 385..392, ceiling y 393..400, floor x 401..408, floor y 416..423. Wall X-record:
pan always (bit 110), x speed (bits 111..118, signed), y speed (bits 119..126, signed), fractions x 138..145, y 146..153,
state bit 14, busy 15..31. [static]

Panning is simulation work, once per 30 Hz tick, for sectors with V != 0 and walls with a non-zero speed at level start:
[static]

- A sector pans if "pan always" is set or busy is non-zero. ang = PA + 1024; speed = V << 10, multiplied by busy / 65536 (ms
  16) when "pan always" is clear and the low 16 bits of busy are non-zero.
- Floor (if flagged): if `floorstat` bit 6 (texture aligned to the first wall) is set, ang -= 512 (this change also carries
  into the ceiling step of the same tick). bx = floor(log2(tile width)) - (1 if `floorstat` bit 3, double-size texels, else
  0); by likewise from the height. X = (`floorxpanning` << 8) + fraction x + (ms(30, speed << 2, cos(ang)) >> bx); Y =
  (`floorypanning` << 8) + fraction y - (ms(30, speed << 2, sin(ang)) >> by). Store `floorxpanning` = (X >> 8) and 255,
  fraction x = X and 255, same for y.
- Ceiling (if flagged): the same with the ceiling fields and tile, using cos(-ang) and sin(-ang).
- A wall pans if "pan always" is set or busy is non-zero; speeds are (x speed << 10) and (y speed << 10), scaled by busy as
  above. X = (`xpanning` << 8) + fraction x + ((x speed << 12) >> bx); Y = (`ypanning` << 8) + fraction y + ((y speed <<
  12) >> by), with bx, by from the wall's `picnum`; stored as above.

In texture terms (panning units per build-render.md): a floor or ceiling moves V/16 texels per tick whatever the tile size,
which at the default 16 units per texel is **V world units per tick** along the pan angle; a wall moves 16 x (x speed) / 2^bx
panning units per tick horizontally and (y speed) / 16 texels per tick vertically. Which way the picture appears to flow is
left to the oracle. [static]

Worked example, E1M1 sectors 79 and 81: V = 4, PA = 0, always, floor only; floor tile 376 (32x32), `floorstat` 0. ang = 1024,
speed << 2 = 16384, cos = -2^30, sin = 0: X changes by -16384 >> 5 = -512 per tick, so `floorxpanning` decreases by exactly 2
per tick (mod 256), 0.25 texel = 4 world units per tick; `floorypanning` does not change. E1M1 has no panning walls; the 55
maps have 408 panning sectors and 616 panning walls. [data c3_e1m1.py, c4_qav_view.py]
[oracle vr-e1m1] Oracle snapshots of sector 81 at tick 0 and tick 8: `floorxpanning` 143 and 127, that is -2 per tick.

### 3.3 Sky, mirrors, stacked sectors

Blood uses Build's parallax sky with the sky tile table of the map header, wall mirrors, and sector-over-sector links (water
surfaces, stacked rooms). They exist in the first maps; the mechanism and the hooks are in build-render.md, not here. [static]

### 3.4 Scene brightness

Each frame the engine's global visibility value (the distance-darkening strength, build-render.md section on shade) is set to
[static]

    max(0, map visibility - 32 x flash - 32 x sum(explosion flash) - 256 x lights)

where map visibility is the map header's visibility field; flash is the viewer's flash counter (1.1); the sum runs over
explosion sprites (`statnum` 2) in sectors that were drawn, each contributing its X-record's third data word (bits 160..175;
40, 60, 80, 40, 80, 120, 40, 60 for explosion kinds 0..7); lights counts flare and tesla projectiles (types 301, 302, 303,
306) in drawn sectors. [static]

E1M1's map visibility is 800, so a muzzle flash of 25 or more, or any explosion in view, removes distance darkening entirely
there. [data c3_e1m1.py]

Blood adds no other depth cue in v1.21: the shade row is clamp((visibility term >> 8) + shade, 0, 63) over the 64 rows of a
lookup, as in generic Build. A fog lookup `FOG.FLU` (65536 bytes) exists in the archive for an optional fog mode that is off
by default; not needed. [static]

### 3.5 The generated fire tile (tile 2342)

Tile 2342 is a picture the game computes at run time: a cellular "rising heat" simulation whose cells are mapped to palette
indices and written over the tile's pixels. The cart will not run the generator; the cook pre-computes a looping frame
sequence (recipe at the end). This section defines the generator completely enough to reimplement it offline bit for bit.
[static]

Data facts: [data c6_fire.py, c7_wall664.py]

- Tile 2342 is 128x128, picanm offsets 0, no animation. Its ART pixels are a still placeholder (17 distinct indices, 7949 of
  16384 pixels index 0); four of its indices (156, 157, 181, 182) are never produced by the generator.
- The 55 maps use it on 107 walls (73 as `picnum`, 34 as `overpicnum` of masked or one-way walls) and on no floor, ceiling or
  sprite. E1M1 names it on walls 664, 751, 756 and 760.
- The heat-to-colour table is the resource `RFIRE.CLU` of `BLOOD.RFF`: 256 bytes, SHA-1
  a20e9aa53cc8986b1b6e87cfa51498a78957105f, 28 distinct palette indices. As runs "heat range -> palette index": 0..35 -> 0;
  36..39 -> 232; 40..47 -> 144; 48..53 -> 145; 54..59 -> 146; 60..66 -> 147; 67..68 -> 148; 69 -> 136; 70..72 -> 137; 73..76
  -> 138; 77..78 -> 139; 79..82 -> 208; 83 -> 209; 84..88 -> 180; 89..99 -> 154; 100..118 -> 183; 119..127 -> 155; 128 -> 214;
  129..145 -> 215; 146..157 -> 216; 158..167 -> 217; 168..179 -> 218; 180..196 -> 79; 197..212 -> 221; 213 -> 222; 214..238 ->
  223; 239..249 -> 30; 250..255 -> 31. The ramp runs black, dark red, orange, yellow, white through `BLOOD.PAL`.
- Cold cells map to index 0 (black in `BLOOD.PAL`), not to the transparent index 255: on a masked wall the area without flame
  is opaque black.

State: [static]

- Heat buffer `H`: 135 rows of 128 unsigned bytes, addressed by linear index p = 128 x row + column (17280 bytes), all 0 at
  program start. Rows 0..131 are simulated, rows 132..134 hold the current seed row, rows 0..127 are shown.
- Seed table `S`: 16 rows of 128 bytes, filled once at program start from the simulation random generator: for i = 0..15 and j
  = 0, 2, 4, ..., 126 in that order draw one value d and set S[i][j] = S[i][j + 1] = d and 255.
- The simulation generator has a 32-bit state g: one draw is g = (1103515245 x g + 12345) mod 2^32, value = (g >> 16) and
  0x7FFF. At program start g = 1, and the view initialisation draws 48 values before the fire is seeded, so the seed bytes
  come from draws 49..1072. This gives S[0][0..7] = 218, 218, 2, 2, 121, 121, 152, 152 and S[15][124..127] = 13, 13, 44, 44.
- Cooling table `C`, 1024 entries: C[i] = 0 for i <= 9, floor((i - 6) / 4) for i >= 10.
- The seed-row choice uses the view generator of section 0 (state 1 at program start). The fire shares that generator with
  shake and burn flicker, so in play its draws are interleaved with theirs. If nothing else has drawn, the first picks (output
  and 15) are 2, 4, 8, then 28 zeros, then 5, 10, 4, 13, ...; picks 101..132 are 11, 6, 12, 13, 10, 1, 2, 1, 2, 4, 13, 15, 11,
  6, 12, 13, 10, 1, 2, 1, 2, 1, 7, 14, 9, 7, 14, 12, 8, 5, 10, 1.
- Nothing else. The buffer is not part of the saved game and is not reset at level start.

One step: [static]

1. r = (one view-generator output) and 15; copy S[r] into each of rows 132, 133 and 134.
2. Every cell p = 0..16895 gets a new value computed from the old contents: a = H[p + 127] + H[p + 128] + H[p + 129] + H[p +
   256]; if H[p + 256] > 96 then a = (a + H[p + 255] + H[p + 256] + H[p + 257] + H[p + 384]) >> 1; new H[p] = C[a]. In words:
   the left, middle and right cell of the row below plus the cell two rows below; where that cell is hotter than 96, the same
   pattern one row further down is added (so the cell two rows below counts twice) and the sum is halved. Neighbours are taken
   by linear index with no edge handling: for column 0 the "left" cell p + 127 is column 127 of the cell's own row, for column
   127 the "right" cell p + 129 is column 0 two rows below. (The reference updates in place in increasing p; every cell read
   lies at a higher index than the cell written, so that equals the simultaneous update.)
3. All 16384 tile pixels are rewritten: pixel at column u, row v (row 0 on top) = `RFIRE.CLU`[H[128 v + u]] for v = 0..127.
   Flames therefore rise from the bottom edge of the tile.

When steps run: [static]

- Program start, once: buffer cleared, tables built, then 100 steps in a row. The ART placeholder is therefore never shown.
- In play: the engine keeps a per-tile "was drawn during the last frame" flag. After each presented frame, if the flag of tile
  2342 is set, then one step runs if the clock is at least 3 clock ticks past the clock of the previous step (or has gone
  backwards), and the flag is cleared either way. So: at most one step per presented frame, never more than 40 per second, and
  none while the tile is out of view (the fire freezes). With frames 4 clock ticks apart (30 frames/s) that is one step per
  frame, 30 steps/s; at 60 frames/s every second frame, 30 steps/s; at 40 or 120 frames/s, 40 steps/s.

Simulation of these rules with the data tables (c6_fire.py; the vectorised and the in-place form agree): [static]

- 4000 steps after start-up use 24 distinct palette indices. Shares: 0: 46.9%, 183: 10.4%, 154: 7.7%, 144: 4.2%, 147: 3.7%,
  146: 3.2%, 145: 3.2%, 180: 3.0%, 155: 2.6%, 208: 2.3%, 215: 2.3%, 138: 2.2%, 232: 2.1%, 137: 1.6%, 139: 1.1%, 148: 1.1%,
  216: 0.6%, 209: 0.6%, 136: 0.5%, and 217, 214, 218, 79, 221 below 0.3% each. Rows 0..33 are always index 0; the hottest cell
  seen is 208. Mean heat by row: 0.7 at row 32, 30.6 at row 56, 66.6 at row 80, 99.4 at row 104, 124.2 at row 127.
- [oracle vr-e1m1] The state after exactly the 100 start-up steps (zero buffer, seed table after 48 skipped draws, picks
  1..100 of the view generator, the step rule and colour table above) is what the oracle shows at tick 0, before any frame of
  play: on E1M1 wall 664 (tile rows 89..101, columns 48..71 in view) 47,328 of 47,328 pixels inside unambiguous texels equal
  the simulated tile at shade row 0, and on wall 760 (rows 98..113, columns 47..80) 42,588 of 42,588. With 99 steps the same
  pixels agree on 0.71 and 0.75, with 101 steps on 0.71 and 0.74. This confirms the buffer, seeding, step rule, colour table
  and start-up count for that part of the tile; rows 0..88 and 114..127 and the in-play stepping rate were not seen (the
  oracle's job path does not advance the fire). The earlier remark that index 154 filled 45% of that wall was a close-up of
  rows 89..101 only.
- Mean absolute RGB difference per channel between two frames (through `BLOOD.PAL`): 3.3 at a lag of 1 step (21% of pixels
  change), 5.7 at 2, 7.3 at 3, 8.3 at 4, 9.7 at 8, then flat at about 10 (41% of pixels differ) for every lag up to 1024: the
  picture has forgotten itself after about 8 steps.
- A frame depends only on the seed-row picks of the most recent steps: row v depends on at most the last 132 - v picks, so at
  most 132 picks matter; a single changed pick stopped affecting the visible rows after 82 steps.
- The best naturally matching frame pairs (i, i + L) among 3400 start frames differ by 7.6 (L = 16), 6.6 (32), 6.9 (64), 6.8
  (128), 6.8 (256), 4.8 (512): 1.5 to 2.3 times the step-to-step difference, so cutting a loop out of a free run leaves a
  visible seam.
- Repeating a fixed pick sequence of length L makes the frames exactly periodic with period L after a warm-up (62 or 63 steps
  were enough for L = 16..64). Inside such a loop the difference across the seam (3.2) equals the step-to-step difference
  (3.0..3.4): no seam.

Recommendation (cook recipe): [n64]

- Use the exactly periodic loop, not a cut or a cross-fade. Start from a zero buffer with the seed table above; run the 100
  start-up steps with picks 1..100 (optional: the result does not depend on them); then cycle the L picks 101..100 + L; after
  at least 132 cycle steps record L frames, frame j being the tile after a step that used cycle pick j. Check that frame j
  equals the frame L steps later.
- L = 32 (1.07 s at 30 steps/s) is the suggested length; L = 64 if the cart budget allows. Frames are 128x128 8-bit: 16 KiB
  each, 512 KiB for 32. In the L = 32 loop rows 0..47 are always index 0 (41 rows for L = 64), so only rows 48..127 need
  storing (10 KiB per frame). The loop uses 24 distinct indices, 8 more than a 4-bit texture allows; merging the 8 rarest
  (221, 79, 218, 214, 217, 216, 136, 209; 2.2% of the pixels) into their neighbours on the heat ramp gives 16 colours.
- Reference hashes from c6_fire.py (frames stored row by row, frame 0 first): L = 32: SHA-1 of all frames
  b085f2f4bcf5a7e6aeeef8e88e80e351fb9bf0b9, of frame 0 a64c6b53fc02cdff21842a50d70b77b71def5800; L = 64:
  4be1a26807525c2056609f2eb99ea65b77279a72 and a281dfec548d68cbc9c161132757bdf319c65441.
- Playback: frame index = tick count mod L, one frame per 30 Hz tick, which is the original's rate at 30 and at 60 frames/s.
  Advancing while the tile is out of view is not visible and saves the flag. The tile is drawn through the wall's own `pal`
  and shade like any other tile.

### 3.6 Other tiles written at run time

Found by searching the game sources (without the editor and the modern map extensions) for tile creation, tile pixel access
and render-to-tile calls: [static]

| Tile | Written with | Needed |
|---|---|---|
| 2342 | the fire picture (3.5) | yes, as a cooked loop |
| 4078 | the world rendered for the delirium roll (1.5) | no: roll the projection |
| 4079 | 128x128 view from another player, for the crystal ball | no: multiplayer only |
| 4077 | 80x80 lens picture made from tile 4079 through the table `LENS.DAT` | no: multiplayer only |
| highest tile slot | the current frame of a cut-scene video | only if videos are played that way |
| 2319 | recoloured crosshair | no: a later option |
| 4096.. | font glyphs built from font resources when the ART has none | no: the ART has them (section 6) |

Tiles 4077..4079 and the first and last mirror placeholder (4080, 4095) have size 0x0 in the ART data; `LENS.DAT` is 25600
bytes (80 x 80 int32). [data c6_fire.py]

The mirror placeholder tiles are the engine's mirror mechanism (build-render.md), not pixel writes by the game. Nothing else
in the game code writes tile pixels. [static]

## 4. Palettes and screen tints

### 4.1 Resources

Base palettes are `PAL` resources of `BLOOD.RFF`, 768 bytes, 256 x (R, G, B), 8 bits per channel (not 6-bit): [data
c1_resources.py]

| Id | Resource | SHA-1 | Mean R, G, B over the 256 entries |
|---|---|---|---|
| 0 | `BLOOD.PAL` | 07e0e926f43995ee0cf64bb01159afddbad8eef8 | 129.8, 98.5, 80.5 |
| 1 | `WATER.PAL` | 6843f446e08a10ec3e3a2cc78ddca16edcf00c54 | 79.6, 69.6, 74.0 |
| 2 | `BEAST.PAL` | f7836d0056641bb4020fd1644f8080774a564663 | 130.7, 64.8, 49.8 |
| 3 | `SEWER.PAL` | 8a16b1639e14a7ffdf646bcaf3cd284918402055 | 64.9, 56.2, 8.7 |
| 4 | `INVULN1.PAL` | 07e0e926f43995ee0cf64bb01159afddbad8eef8 | 129.8, 98.5, 80.5 |

`INVULN1.PAL` is byte-identical to `BLOOD.PAL` in this data: the invulnerability palette changes nothing. [data
c1_resources.py]

The loader forces entry 255 of every base palette to black. [static]

Lookups (`pal` numbers) are `PLU` resources, 16384 bytes = 64 shade rows x 256, resource id = `pal` number: 0 `NORMAL`, 1
`SATURATE`, 2 `BEAST`, 3 `TOMMY`, 4 `SPIDER3`, 5 `GRAY`, 6 `GRAYISH`, 7 `SPIDER1`, 8 `SPIDER2`, 9 `FLAME`, 10 `COLD`, 11..14
`P1`..`P4`. Row 0 of `NORMAL` is the identity; its row 63 is black (mean luma by row 0, 8, ..., 56, 63: 106, 93, 79, 66, 53,
40, 27, 13, 0, a linear ramp). `GRAY` (5) row 0 has mean colour (107, 107, 107) and maps index 255 to 29, all others map 255
to 255. `BEAST` (2) row 0 is red-tinted (129, 64, 48), `COLD` (10) blue (70, 80, 112), `FLAME` (9) orange (145, 93, 48). [data
c1_resources.py]

The translucency table `TRANS.TLU` is 65536 bytes; entry [a x 256 + b] is the palette index nearest to 2/3 colour(a) + 1/3
colour(b) (best fit among weights 1/4, 1/3, 1/2, 2/3, 3/4 over 4000 random pairs). [data c1_resources.py]

`GAMMA.DAT` (resource, 4096 bytes) is 16 gamma levels x 256: output = table[level][input]. Level 0 is the identity; level 15
maps 32, 64, 128, 192 to 111, 146, 193, 227. [data c1_resources.py]

The gamma table is applied to the base palette before the tints; the gamma menu selects level 0..15. [static]

### 4.2 Which base palette, and the tints

Chosen each frame, first match wins: [static]

1. invulnerability active: palette 4 (identical to 0 in this data);
2. reflective shots active: palette 1;
3. the viewer's under-water flag is set (swimming posture; cleared again when the eye is above the water surface of a
   shallow-water sector): by the player sprite X-record's medium field (bits 190..191): 1 (water): palette 1; 2 (goo): palette
   3; anything else: palette 2;
4. otherwise palette 0.

Beast vision does not change the palette; it forces actors to shade -128 (2.5). `BEAST.PAL` is reachable only through case 3
with a medium that is neither water nor goo; whether that happens in the shipped maps is unknown. [static]

The displayed colour of palette entry i is, per channel, with the counters of 1.1 and q = min(pain, 85): [static]

    R = clamp(gamma(R_i) + pickup + 2 q - blind - (choke >> 6), 0, 255)
    G = clamp(gamma(G_i) + pickup - 3 q - blind - (choke >> 5), 0, 255)
    B = clamp(gamma(B_i) - pickup - 3 q - blind - (choke >> 6), 0, 255)

It applies to the whole screen including the HUD and the weapon. Decay: 4 per tick for pickup, pain and blind; pain above 85
holds full red until it has decayed below 85 (pain 600 takes 129 ticks to get there, then 21 ticks to fade). The loading
screen is shown with palette 0 and no tint. [static]

Worked example on the mean colour (129, 98, 80): pickup 30 gives (159, 128, 50); pain 40 gives (209, 0, 0); pain >= 85 gives
(255, 0, 0); blind 128 gives (1, 0, 0); choke 1200 gives (111, 61, 62). [data c5_misc.py]

### 4.3 Fades

There is no fade at level start, level end or death in the game view. The only fades are in the start-up logo sequence: every
palette entry moves linearly from its current colour to a target colour (black) over 60 clock ticks, colour = lerp16(from, to,
elapsed x 65536 / 60), and back in 1 tick. [static]

### 4.4 N64 recipe

The N64 has no palette DAC: tiles are colour-indexed textures with 16-bit RGBA lookup tables (TLUTs), and the frame buffer is
RGB. A full-screen rectangle can be blended over the finished frame as out = (1 - a) x frame + a x C with one alpha for all
channels; it cannot add or multiply per channel. [n64]

Recommendation, base palettes: exact, and free per frame: build the TLUTs from the active base palette (TLUT entry =
gamma(base palette[lookup row 0[index]])) and rebuild or re-select them when the active palette changes (cooked variants for
palettes 0, 1, 3; palette 4 equals 0; palette 2 only if the unknown above turns out reachable). If TLUT memory is short, a
blended rectangle approximates them; least-squares fits over the palette: [n64]

| Palette | Rectangle colour (R, G, B) | Alpha | RMS error (8-bit units) | Per-channel gain fit, for reference |
|---|---|---|---|---|
| 1 `WATER` | (0, 5, 59) | 80/256 | 9.9 (36.9 with no correction) | x0.65, x0.73, x0.87 |
| 2 `BEAST` | (133, 0, 0) | 56/256 | 16.8 (28.1) | x1.00, x0.74, x0.71 |
| 3 `SEWER` | (46, 44, 0) | 200/256 | 7.8 (78.6) | x0.45, x0.49, x0.14 |

[data c5_misc.py, c1_resources.py]

Recommendation, tints: one blended rectangle per frame, drawn last, colour and alpha from the strongest active term (they
rarely overlap; if several are active draw them in the order below): [n64]

| Term | Rectangle colour | Alpha (0..255) | Note |
|---|---|---|---|
| pain (q = min(pain, 85)) | (255, 0, 0) | min(255, 6 q) | the original removes green and blue at 3 q per step, so mid-tones are pure red from q = 33 |
| pickup p (0..30) | (255, 255, 0) | 2 p | +p red and green, -p blue on mid-tones |
| blind b (0..256) | (0, 0, 0) | min(255, 2 b) | subtracts b from every channel: mid-tones are black from b = 130 |
| choke c | (64, 0, 32) | min(255, c >> 4) | green falls twice as fast as red and blue; c grows by 120 per second while drowning |

Gamma: apply the gamma table when building TLUTs; default level 0 (identity). [n64]

## 5. The 2D layer

### 5.1 `rotatesprite` coordinates

`rotatesprite(sx, sy, zoom, angle, tile, shade, pal, stat, cx1, cy1, cx2, cy2)` draws one tile on a 320x200 virtual screen.
[static]

- sx, sy are 16.16 fixed point; (0, 0) is the top-left of the virtual screen, x right, y down. zoom 65536 = one tile pixel per
  virtual pixel.
- The anchor A of the tile, in tile pixels from its top-left corner, is (floor(w / 2) + picanm x offset, floor(h / 2) + picanm
  y offset); with stat bit 4 (16, corner origin) A = (0, 0) and the picanm offsets are ignored. With stat bit 2 (4, y-flip)
  A.y becomes h - A.y and the picture is mirrored top to bottom.
- Tile pixel (u, v) lands at (sx, sy) + zoom x R(angle) x ((u, v) - A), where R rotates (1, 0) to (cos, sin): angle 512 turns
  the picture a quarter turn clockwise on screen, 1024 turns it upside down. With angle 0 the tile's top-left is at (sx - zoom
  x A.x, sy - zoom x A.y).
- Angle 1024 together with the y-flip is a left-right mirror about the anchor column: the picture then spans x from sx - zoom
  x (w - A.x) to sx + zoom x A.x, and the same rows as unmirrored.
- Animated tiles animate here as well (2.2, phase 0).
- Shade and `pal` select the lookup row and table as for world surfaces, without distance darkening.
- The result is clipped to the inclusive pixel rectangle cx1, cy1, cx2, cy2 (in real screen pixels).

| stat bit | Value | Meaning |
|---|---|---|
| 0 | 1 | translucent (the more transparent level) |
| 1 | 2 | scale the 320x200 coordinates and the zoom to the current 3D view window (identity for a full-size 320x200 view); without it sx, sy are real screen pixels |
| 2 | 4 | y-flip |
| 3 | 8 | do not restrict to the 3D view window; with bit 1, scale to the whole screen instead of the view window |
| 4 | 16 | corner origin instead of centre + picanm offset |
| 5 | 32 | with bit 0: the other translucency level (more opaque) |
| 6 | 64 | no mask: index 255 is drawn as a colour |
| 7 | 128 | permanent (kept across page flips); Blood does not rely on it |
| 8, 9 | 256, 512 | align to the left or right screen edge on wide screens; no effect at 4:3 |
| 10 | 1024 | stretch to the full screen on wide screens; no effect at 4:3 |

[static]

Blood's 2D helpers: [static]

| Helper | stat | Used for |
|---|---|---|
| opaque HUD tile | 74 = 64 + 8 + 2 | bar panels, icons |
| masked HUD tile | 10 = 8 + 2 | status bar, numbers, frames |
| text glyph | 26 = 16 + 8 + 2 | all fonts (section 6) |
| gauge | 90 = 64 + 16 + 8 + 2, clipped on the right | armour and throw-power bars |
| view layer | 2 (+ per-layer bits) | weapon, crosshair, burn flames |

**Numbers.** A number is formatted with C `printf` rules (`%3d`, `%2d`, `%d`) and drawn digit by digit with the masked HUD
helper: the tile is first digit tile + digit value; x advances by (digit tile width + 1) x zoom for every character including
blanks, which draw nothing. Because the helper uses the centre origin, the given (x, y) is the centre of the first character
cell: an 8x11 digit has its top-left at (x - 4, y - 5). [static]

Example: health 100 with digits 2190.. at (86, 183): tiles 2191, 2190, 2190 centred at x = 86, 95, 104, top-left corners (82,
178), (91, 178), (100, 178). Health 75: blank, 2197 at x = 95, 2195 at x = 104. [static]

**Gauge.** gauge(tile, x, y, value, max): the tile is drawn with its top-left at (x, y), clipped so that only its leftmost
floor(w x value / max) columns show. Example: body armour 1600 of 3200 with tile 2207 (20x7) at (44, 174) shows columns x =
44..53. [static]

Tiles used below, with sizes: 2200 320x56; 2201 68x26; 2173 72x26; 2202 9x3; 2207, 2208, 2209 20x7; 2260 72x3; 2229 80x9;
digits 2190..2199 and 2240..2249 8x11; 2230..2239 3x5; 2250..2259 4x6; key icons 2220..2225 9x9; inventory icons 2569, 2564,
2566, 2568, 2560 18x19; selection frame 2559 20x21; crosshair 2319 7x7. All have picanm offsets 0, 0 and no animation. [data
c2_tiles.py]

Player values: health = sprite X-record health (bits 224..235) >> 4; armour amounts >> 4 for display, 3200 = full; ammo type 6
(spray) is shown divided by 10. Armour index 0 is fire, 1 body, 2 spirit. [static]

### 5.2 Full status bar

All coordinates in 320x200 units; drawing order as listed. [static]

| Element | Tile(s) | Position | Shade, pal | Rule |
|---|---|---|---|---|
| inventory pop-up | see 5.3 | centre x 160, y 144 | | while the pop-up timer runs |
| bar | 2200, masked | centre (160, 172): covers (0, 144)..(319, 199) | 16, 0 | index 255 is see-through; the 3D view shows through down to row 174 |
| selected inventory item | icon (opaque) | centre (265, 186) | 0, 0 | amount `%3d`, digits 2250, at (260, 172), shade 4 |
| health | digits 2190 | `%3d` at (86, 183) | 0, 0 | drawn if health >= 1 or (clock and 16) != 0 or health = 0: blinks below 1 |
| current ammo | digits 2240 | `%3d` at (216, 183) | 0, 0 | only with a weapon that uses ammo |
| ammo table, types i = 1..9 | digits 2230 | `%3d` at (135 + 23 x floor((i - 1) / 3), 182 + 6 x ((i - 1) mod 3)) | -128 if i is the current type else 32; pal 10 | type 6 divided by 10 |
| ammo types 10, 11 | digits 2230 | `%2d` at (291, 194) and (309, 194) | as above | |
| body armour | gauge 2207; digits 2230 | gauge at (44, 174), max 3200; `%3d` at (50, 177) | 0, 0 | only if non-zero |
| fire armour | gauge 2209; digits 2230 | gauge at (44, 182); `%3d` at (50, 185) | 0, 0 | only if non-zero |
| spirit armour | gauge 2208; digits 2230 | gauge at (44, 190); `%3d` at (50, 193) | 0, 0 | only if non-zero |
| keys i = 0..5 | 2220 + i, opaque | centre (73 + 173 x (i and 1), 171 + 11 x (i >> 1)) | held: 0, 0; not held: 40, 5 | key number i + 1 |
| run lights | 2202, masked | centres (118, 185) and (201, 185) | 16 running, 40 not | |
| throw power | gauge 2260 | gauge at (124, 175), value / 65536 | 0, 0 | while charging a throw and alive |

### 5.3 Mini HUD and inventory pop-up

Mini HUD (full-screen view), drawing order as listed: [static]

| Element | Tile(s) | Position | Shade, pal | Rule |
|---|---|---|---|---|
| throw power or inventory pop-up | gauge 2260, or pop-up | gauge at (124, 175); pop-up centred on x 166 at y 187 | 0, 0 | gauge while charging, else pop-up while its timer runs |
| left panel | 2201, opaque | centre (34, 187): covers (0, 174)..(67, 199) | 16, 0 | |
| health | digits 2190 | `%3d` at (8, 183) | 0, 0 | same blink rule as 5.2 |
| current ammo | digits 2240 | `%3d` at (42, 183) | 0, 0 | |
| right panel | 2173, opaque | centre (284, 187): covers (248, 174)..(319, 199) | 16, 0 | |
| body armour | gauge 2207; digits 2230 | gauge at (250, 175); `%3d` at (255, 178) | 0, 0 | only if non-zero |
| fire armour | gauge 2209; digits 2230 | gauge at (250, 183); `%3d` at (255, 186) | 0, 0 | only if non-zero |
| spirit armour | gauge 2208; digits 2230 | gauge at (250, 191); `%3d` at (255, 194) | 0, 0 | only if non-zero |
| selected inventory item | icon (opaque); digits 2250 | icon centre (286, 186); amount `%3d` at (302, 183) | icon 0, 0; amount shade 4 | |
| keys i = 0..5, only when held | 2220 + i, opaque | even i: centre (73 + 10 x (i >> 1), 194); odd i: centre (242 - 10 x (i >> 1), 194) | 0, 0 | may be a later addition to the mini HUD |

Inventory pop-up at (x, y): shown for 600 clock ticks after the selection changes. Slots in order: 0 medical kit (icon 2569),
1 diving suit (2564), 2 crystal ball (2566), 3 beast vision (2568), 4 jump boots (2560); only slots with a non-zero amount are
listed. Start at x - floor(19 x count / 2); per listed slot: tile 2568 opaque at centres (x + 1, y - 8) and (x + 1, y - 6) as
a backdrop, the icon opaque at centre (x + 1, y + 1), the frame 2559 masked at the same centre if the slot is the selected
one, the amount `%3d` with digits 2250 at (x - 4, y - 13) in shade 4 if the item is switched on else 24; then x += 19.
[static]

Multiplayer adds a frag bar (tile 2229 per player slot along the top) and team scores; not specified here. A scaled "modern"
HUD and a power-up timer list (icons down the left edge from (15, 50), 20 rows apart, with seconds left) are later additions
and not part of v1.21. [static]

### 5.4 Weapon layer

A weapon animation is a `QAV` resource of `BLOOD.RFF`; the weapon ones have resource ids 0..124 (all present) and the
choking-hand overlay has id 518. Layout as far as drawing needs it (the full format is in `docs/formats/src-*`): a 36-byte
header with int32 frame count at offset 8, clock ticks per frame at 12, duration at 16, origin x at 20 and y at 24
(overwritten at draw time); then frames of 204 bytes: 12 bytes of trigger and sound, then 8 layers of 24 bytes: int32 tile,
int32 x, int32 y, int32 zoom, int32 flags, int8 shade, uint8 pal, uint16 angle. [data c4_qav_view.py: all 134 resources have
size 36 + 204 x frames and duration = frames x ticks per frame; ticks per frame 3..12, mostly 5]

Drawing a frame: [static]

- Time t: while an animation plays, t = duration - time left; when idle (time left 0) t = clock mod duration. Frame index =
  floor(t / ticks per frame).
- Origin (ox, oy) from 1.2 (rest position (160, 204)), in whole virtual pixels.
- For layers 0..7 in order, skipping layers whose tile is <= 0: `rotatesprite` at (ox + x, oy + y) with the layer's zoom and
  angle, the layer's tile, stat = 2 or the layer flags, clipped to the 3D view window; shade = clamp(layer shade + view shade,
  -128, 127); pal = view pal if it is > 0, else the layer's pal.
- Layer flag 256 means "mirror left-right": it is removed, 1024 is added to the angle and the y-flip bit (4) is toggled (5.1).
- View shade = `floorshade` of the camera's sector (including the lighting wave of 3.1). View pal = that sector's `floorpal`
  if the sector has the colour flag (3.1), else 0.
- Viewer invisible (cloak time left >= 960 clock ticks, or non-zero and (clock and 32) != 0): shade -128 and stat bit 0
  (translucent) for every layer.

Census of the 3392 layers used by ids 0..124: flags use only the bits 1 (324 layers), 4 (62), 32 (219) and 256 (496); the
values are 0, 1, 4, 5, 33, 37, 256, 257, 260, 289, 293. Zoom 8192..102400 (2978 layers at 65536); 88 distinct angles (2973
layers at 0); pal 0 (3356), 5 (26), 10 (10); shade -128..16. No layer uses the corner origin, so every layer is anchored at
its tile centre plus picanm offset. A frame uses up to 8 layers, most often 3. [data c4_qav_view.py]

Worked example: id 1 (pitchfork idle, 1 frame): layer 0 is tile 3222 (74x104, picanm offsets 0) at x = -1, y = -20, zoom
65536, flags 0. With the rest origin (160, 204) the anchor is at (159, 184), the tile covers x 122..195, y 132..235: its lower
36 rows are below the 200-row screen. Id 0 (pitchfork raise, 5 frames, 5 ticks each) moves the same tile from y = +37 to y =
-20. [data c4_qav_view.py]

The choking hand (id 518, 35 frames of 9 ticks) is drawn after the HUD at origin (160, 220 + (wd >> 7)) with stat 10,
unclipped, while the hand holds the player. [static]

### 5.5 Crosshair, overlays, text placement

In drawing order after the world: [static]

| Element | Draw | Rule |
|---|---|---|
| crosshair | tile 2319 at (160, 90), zoom 65536, stat 2 | option, off by default; fixed at the default horizon, it does not follow the look value |
| weapon | 5.4 | first person only |
| burning | 9 flames, tile 2101 (animated, phase id 32768 + i), stat 2, at y = 220 and x = 10, 40, 85, 120, 160, 200, 235, 275, 310 with zoom 118784, 110592, 81920, 69632, 61440, 73728, 77824, 110592, 122880; zoom x burn time / 600 when burn time < 600 | while the viewer's burn timer > 60 |
| diving mask | tile 2344: (0, 0) stat 256 + 18; (320, 0) angle 1024 stat 512 + 22; (0, 200) stat 256 + 22; (320, 200) angle 1024 stat 512 + 18; at detail 4 also tile 2346 at (15, 3) shade 32 stat 256 + 19 and tile 2347 at (212, 77) shade 32 stat 512 + 19 | while the diving suit is in use |
| fire-armour frame | tile 2358: (0, 200) stat 256 + 22; (320, 200) angle 1024 stat 512 + 18 | while the asbestos armour power-up runs |
| HUD | 5.2 or 5.3 | |
| choking hand | 5.4 | |
| messages | below | |
| "PAUSED" | font 1, centred on x 160 at y 10, shade 0 | when paused |

N64 (user, 2026-12-06, GitHub issue #2): the crosshair is the shared
front-end row CROSSHAIR OFF/ON (`sw-view.md` 11), off by default for Blood,
drawn alpha-blended at 50% instead of opaque; SCREEN EDGE does not move it.

Tile 2101 is 26x37 with picanm offsets (-2, 19): its anchor is the bottom row, so each flame stands on y = 220 and rises 37 x
zoom pixels (67 for the outermost). Tiles 2344 (73x88) and 2358 (95x59) are drawn with the corner origin, so their picanm
offsets play no part; by the rules of 5.1 the placements are the tile in the top-left corner, its left-right mirror image
top-right, its top-bottom mirror image bottom-left and its half-turn bottom-right. Tiles 2346 and 2347 are 86x182 and 86x118.
[data c2_tiles.py]

Messages: section 5.7.

Loading screen: tile 2049 (320x200) centred at (160, 100); a banner tile 2038 (142x22) at centre (160, 20), shade -128,
y-flipped; up to three lines in font 1 with shadow, centred on x 160 at y = 13, 50, 70, shade -128; "Please Wait" in font 3
with shadow at (160, 134). [static]

### 5.6 Mapping 320x200 to the N64's 320x240

The original 320x200 picture was shown on a 4:3 display, so its pixels were 1.2 times taller than wide. The N64 frame buffer
is 320x240 with square pixels on the same 4:3 display. [n64]

Recommendation: [n64]

- **3D view**: fill 320x240 with a 90-degree horizontal field of view. The original drew 128 rows per unit of slope on pixels
  1.2 times taller than wide, so a vertical focal length of 153.6 rows (against 160 columns) reproduces its stretched 320x200
  picture and puts the horizon at row 120 + 1.2 x (horiz - 100); 160 rows gives true proportions, 4% taller
  (`build-render.md` section 9.3). Horizon value as in 1.2.
- **View layer** (weapon, burn flames, diving mask and armour frame, choking hand, crosshair, loading screen): keep x,
  multiply y and the vertical size by 1.2 (y' = 1.2 y; a textured rectangle with a vertical scale of 1.2). This keeps the
  art's proportions and its alignment with the 3D view.
- **HUD layer** (panels, numbers, gauges, icons, text): draw 1:1 without scaling, so digits and fonts stay crisp, and anchor:
  elements defined near the bottom move down by 40 (y' = y + 40), elements near the top keep y, centred titles move by 20.
- Television overscan hides the outermost pixels; an optional safe-area inset that moves edge-anchored HUD elements inward
  (for example 16 horizontally, 8 vertically) is advisable.

Resulting positions (no safe-area inset): [n64]

| Element | 320x200 | 320x240 | Rule |
|---|---|---|---|
| weapon origin at rest | (160, 204) | (160, 244.8) | view layer, y x 1.2 |
| pitchfork idle tile 3222 | rows 132..235 | rows 158.4..283.2, bottom clipped at 239 | view layer |
| crosshair | (160, 90) | (160, 108) | view layer; equals the horizon row for h = 0 |
| burn flames base line | y = 220 | y = 264 | view layer |
| diving mask corners | (0, 0), (320, 0), (0, 200), (320, 200) | (0, 0), (320, 0), (0, 240), (320, 240) | view layer |
| mini HUD panels 2201, 2173 | top-left (0, 174), (248, 174) | (0, 214), (248, 214) | bottom anchor |
| mini HUD health, ammo numbers | (8, 183), (42, 183) | (8, 223), (42, 223) | bottom anchor |
| every other mini HUD element, throw-power gauge, inventory pop-up | as in 5.3 | y + 40 | bottom anchor |
| full status bar 2200 | top-left (0, 144) | (0, 184) | bottom anchor; all 5.2 positions + 40 |
| messages | (1, 1), 9 per line | (1, 1), 9 per line | top anchor |
| "PAUSED" | (160, 10) | (160, 10) | top anchor |

The alternative, scaling the whole 2D layer by 1.2 vertically as the original display did, is simpler but blurs the 3x5 and
4x6 digit tiles and the fonts. [n64]

### 5.7 Messages

All of this section is [static] (no oracle check: the oracle's posed pictures have no 2D layer). The reference has two
behaviours selected by its "vanilla" switch: the v1.21 one (no priorities) and its default one (priorities). The oracle runs
with the default one.

**A message** is a text of at most 80 characters (longer texts are cut), a `pal` and a priority, added with the time it was
added. Its expiry time is the add time + D x 120 clock units, D = the message-time option (1..8 seconds, default 5): 600
clock units = 150 game ticks by default. The clock is the per-frame presentation clock (120 units per second) that the view
effects use; whether it stops during a pause was not checked. A message is never shortened or extended after it is added,
and identical texts are not merged: adding the same text twice gives two lines.

**Priorities** (signed numbers, larger = more important) and the game's use of them:

| Priority | Value | Messages | `pal` |
|---|---|---|---|
| pickup | -10 | item pickup texts | 0 |
| normal | 0 | everything else: keys and locks, cheats, "Game saved", deaths and frags, toggles | 0 |
| normal, system | 0 | engine/game warnings (bad map data) | 7 |
| normal, chat | 0 | multiplayer chat lines | 10 in the default behaviour, 0 in v1.21 |
| secret | 10 | "A secret is revealed.", "You found a secret." | 0 |
| level text | 20 | the level's own text lines (shown by the map's trigger objects, and by pickups that name a level text instead of the item text) | 8 in the default behaviour, 0 in v1.21 |
| system | 100 | defined, not used by the game | - |

**Store.** A ring of 32 entries. Each new message takes the next entry, overwriting whatever was there, whatever its
priority or age. Clearing marks all entries deleted. The game clears the list when a level starts and when a game is loaded;
switching messages off in the options clears it too. At every level start the game also adds one empty message (text "",
normal), which occupies a line for D seconds and draws nothing.

**Which lines are shown** (each presented frame), N = the message-count option (1..16, default 4):

- Default behaviour: take every entry not deleted and not expired; order by priority, highest first, and within a priority
  by expiry, latest first; keep the first N; show those in order of expiry, earliest at the top. So a message is hidden, not
  removed, while N messages of higher priority (or of equal priority and newer) are live, and it reappears if they expire
  first. A lower-priority message never displaces a shown higher-priority one; a new message of equal priority displaces the
  oldest of that priority.
- v1.21: a queue of at most N lines in the order added; a new message when N are queued drops the oldest; expired messages
  leave from the front. The shown lines are the same as the default behaviour's when all priorities are equal. The v1.21
  code also sets a one-line downward offset of the whole block when it drops a line and clears it on the next frame (a
  one-frame jump of 9 pixels); a port need not reproduce it.
- Nothing is shown while messages are switched off (option, default on) or while the player is typing a chat line.

**Layout.** Font 3 (section 6; the message-font option selects font 0 instead), left-aligned, no shadow, `rotatesprite`
stat bit 8 only (no translucency). Line k (0 = top) is at x = view left + 1, y = Y0 + k x H, H = the font's glyph height (9
for font 3, 11 for font 0), coordinates on the 320x200 screen (section 5.1). Y0 = view top + 1 in v1.21; the default
behaviour uses view top + 6 in single player when the view size is below 4 (full-screen views), else view top + 1. In the 2D
map view v1.21 puts the block at x 1, y 0.

**Shade.** With n lines shown this frame, the top line has shade min(8 n, 48) and each following line 64 div n less (integer
division), not below -128: n = 1: 8; n = 2: 16, -16; n = 3: 24, 3, -18; n = 4: 32, 16, 0, -16. The oldest line is the
darkest. Shade and `pal` select the lookup row and table as for any 2D tile (5.1); negative shades draw at row 0.

**Engine and game.** The game decides when to add a message and its text, `pal` and priority, and when to clear. The rest
(the 32-entry store, expiry against the presentation clock, the selection rule, layout and shading) is display behaviour the
engine's message service can own; it needs from the game only the three options (count, time, font), the on/off switch, the
typing state and the view rectangle. Recommendation: implement the default behaviour; with the priorities the game passes it
shows what v1.21 showed except when more than N messages are live at once. [n64]

## 6. Fonts

Fonts are plain tiles: font f has 96 consecutive glyph tiles; character code c uses tile first(f) + ((c - 32) and 127). The
archive has no font resources; every glyph tile is in the ART files (tiles 4096..4575, the highest non-empty tile of the data
is 4573). Within a font every present glyph has the same height and picanm offsets 0, 0. Upper and lower case have separate
tiles in all five fonts. [data c2_tiles.py, c1_resources.py]

| Font | First tile | Spacing | Glyph height = line height | Widths min..max | Glyphs present of 96 | Missing characters (besides code 127) |
|---|---|---|---|---|---|---|
| 0 | 4096 | 0 | 11 | 3..11 | 94 | backquote |
| 1 | 4192 | 1 | 15 | 1..12 | 89 | at-sign, backquote, both braces, vertical bar, tilde |
| 2 | 4288 | 1 | 17 | 5..16 | 53 | all digits and all punctuation; only space and the letters exist |
| 3 | 4384 | 1 | 9 | 2..6 | 88 | at-sign, caret, backquote, both braces, vertical bar, tilde |
| 4 | 4480 | 0 | 7 | 1..5 | 86 | hash, ampersand, asterisk, question mark, at-sign, caret, underscore, backquote, tilde |

The spacing column is from the reference [static]; all other columns [data c2_tiles.py].

Use: font 3 for messages and small HUD text, font 1 for titles ("PAUSED", loading screen), font 0 as the alternative message
font and for the spectated-player and error lines, font 4 for multiplayer names, font 2 for large menu titles. The font's
nominal cell is (largest glyph width, glyph height); the message line step is the glyph height. [static]

Measuring and drawing a string: [static]

- A character whose tile has zero width or height is skipped entirely: it draws nothing and does not advance. The space
  character has a blank tile (width 5, 4, 6, 4, 4 in fonts 0..4) and advances normally.
- width(string) = sum over drawn characters of (glyph width + spacing), minus spacing once.
- Alignment: 0 = x is the left edge; 1 = centred: x -= width >> 1; any other value = right-aligned: x -= width.
- Each glyph is drawn with its top-left at (x, y) (stat 26, zoom 65536, angle 0) in the given shade and pal; then x += glyph
  width + spacing.
- Shadow option: before each glyph the same tile is drawn at (x + 1, y + 1) with shade 127 (black) in the same pal.
- Extra stat bits (256, 512 for edge alignment) are passed through.

Examples: width("PAUSED") = 54, 52, 77, 29, 18 in fonts 0..4; width("Please Wait") = 56 in font 3, so the loading text drawn
centred at x = 160 starts at x = 132; width("Cradle to Grave") = 127 in font 1. [data c2_tiles.py]

## 7. Static clusters and open points

Claims that rest on reading the reference implementation only (every row is [static]). Each should get an oracle fixture when
the oracle can produce one.

| Cluster | Section | What a fixture should pin |
|---|---|---|
| view and weapon z springs, constants | 1.1 | view z and weapon z traces over a jump and a fall |
| bob and sway formulas, posture table | 1.1 | per-tick bob/sway outputs while walking, running, crouching, swimming |
| look to horizon, slope look | 1.1 | horizon value per look step; slope offset on a ramp |
| effect counters: sources, caps, decay | 1.1 | counter traces after a hit, a pickup, a shot, an explosion |
| camera assembly order, clamp, default horizon 90 | 1.2 | the arguments of the world draw call per frame |
| shake amplitudes and the view random generator | 1.4 | draw-call arguments during an explosion |
| delirium tilt, turn, pitch; roll direction | 1.5 | draw-call arguments and one picture during delirium |
| death camera; view sizes, border | 1.6, 1.7 | horizon trace after death; picture per view state |
| picture selection types 0, 3; switch rules; per-sprite animation phase (CRC) | 2.2 | sprite list pictures in a scene with switches and debris, at a fixed clock |
| sprite shade rule and burn flicker | 2.4 | shade of listed sprites in lit sectors |
| per-class rules and effect sprite parameters | 2.5, 2.7 | the sprite list after the pass for scenes with torches, flares, actors |
| sort tie-break of effect sprites | 2.8 | picture with a halo at equal depth |
| lighting: undo/apply order, colour flag, busy scaling, wave tables | 3.1 | sector shade traces per frame in E1M1 |
| panning formulas | 3.2 | panning field traces per tick in E1M1 sectors 79, 81 |
| scene brightness rule | 3.4 | visibility value per frame while firing |
| palette choice, tint formula, decay | 4.2 | displayed palette per frame |
| `rotatesprite` anchor, rotation sense, stat bits | 5.1 | recorded 2D draw calls and pictures |
| status bar, mini HUD, pop-up positions | 5.2, 5.3 | recorded 2D draw calls |
| weapon frame timing, shade/pal, mirror flag | 5.4 | recorded 2D draw calls while firing |
| overlays, messages, loading screen; font spacing, alignment, shadow | 5.5, 6 | recorded 2D and glyph draw calls |
| fire tile: buffers, seeding, step rule, cooling table, step timing, start-up steps; list of run-time written tiles | 3.5, 3.6 | a dump of tile 2342 over consecutive frames, with the seed table and the pick sequence |

Open points (unknown, not determinable from the data or the reference alone):

- Whether v1.21's mini HUD shows keys (5.3); the reference may have added them.
- Whether `BEAST.PAL` (palette 2) is ever selected in the shipped maps (4.2).
- The sign of the delirium roll on screen and the on-screen flow direction of panning textures (1.5, 3.2).
- Which of the two orders Build uses at equal depth for sort class 32767 (2.8).
- Fire tile (3.5): the start-up state is oracle-confirmed on tile rows 89..113 only; the stepping rate in play and the upper
  rows are not. Whether v1.21's simulation generator and its number of draws before the fire seeding equal the reference's
  is unknown; the cooked loop does not depend on matching them.
- Messages (5.7): whether the presentation clock that ages messages stops during a pause.
- Names of the ammo types 1..11 and of the explosion kinds 0..7 are not given here; they belong to the game-side tables.
- The per-tile shade table is empty because `SHADE.DAT` is absent from this data set (One Unit Whole Blood); other
  distributions were not checked.
- The slope-look and crosshair options default to off in the reference; the v1.21 defaults were not verified.
