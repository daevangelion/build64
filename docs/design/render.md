# Design: the world renderer (M1)

Status: M1 (M1Lead, 2026-11-18). Code: `engine/render/`, back ends
`plat/host/gpu.c`, `plat/n64/gpu.c` behind `include/b64/gpu.h`. What is
drawn is `docs/specs/build-render.md`; this is how. Architecture section 7
is the outline this replaces.

## 1. A frame

Geometry is made every frame from the live world tables (the game moves
wall points, heights, pans and shades directly). `b64_render_frame`:

1. **Flood** (visibility) from the camera's sector through two-sided walls.
   Each sector reached keeps up to four screen-column spans; a wall is
   seen when it faces the camera (`build-render.md` 1.3) and its projected
   columns meet the span it was reached through; its far sector is queued
   with the narrowed span when the opening is open (not a 1-way wall, and
   some height is open at an end; two parallaxed ceilings or floors do not
   narrow, 4.1). Spans of a sector merge; a sector is queued again only for
   columns it has not been seen through.
   A wall's columns are those of the rays through it: it is cut at a depth
   of 1/256 unit, not at the near plane (8 units), and a camera on an
   opening's line between its ends sees through every column (M6
   RenderFix: DM1's dm1-tilt route, 1 unit from wall 1874 at tick 160 and
   on it at tick 167, drew a black view; scene `test/scenes/m6-portal-dm1.route`,
   B64_GAME=blood with a `--game` pack, fails with an empty picture without
   either rule).
   **The start sector** is the view's sector when the camera lies inside
   it in plan, else the sector `updatesectorz` finds from it (plan and
   height; E1M1's start shrinks the grave's sector 30 to 4 units at tick
   0 and the camera is in 29). When no sector holds the camera the frame
   still draws (M6): the view's sector if valid, else the last frame's
   start, else the sector holding the camera in plan only (`updatesector`
   from the last start), else the map's start sector; the first such
   frame of a map logs `render: camera ... in no sector: flood from S
   (rule)`. Case: E1M4's map start slides the two pillars of sector 397
   (inner loops) by 640 units, over the oracle's three medbag poses; their
   camera is then in no sector and the flood found nothing (black
   pictures). The oracle's pictures are drawn from 397, as now. Scene
   `test/scenes/m6-vox-e1m4.route` (B64_GAME=blood, a `--game` pack) fails
   with an empty picture without the fallback.
   **A start sector with no height around the camera** (its ceiling at or
   below its floor there, or the camera outside the two: `build-render.md`
   9.4) closes none of its walls by its heights: the flood leaves through
   every two-sided wall of it but a 1-way one, and the sectors beyond are
   drawn as usual (M8 M64Render). Case: E1M1's swing doors 50 and 51 are
   slabs with ceiling = floor; when one swings over the player the game
   makes it the view's sector, and the opening test (some height open at
   an end) shut all four walls: a black view. The oracle draws the same
   picture as from corridor 55 beyond them. Scene
   `test/scenes/m8-doorslab-e1m1.route` (`--checks
   test/run/doorslab-checks.py`, B64_GAME=blood, a `--game` pack): the
   oracle's slab poses and the same cameras at the requested z, door
   sector against 55; without the rule the door poses draw one sector and
   a black view. Above row 90 the pairs still differ: 55's cooked ceiling
   keeps the hole where the doors stood open (`build-render.md` 1.1).
2. **Collect**: for every flooded sector its floor and ceiling, its seen
   walls' parts (one-sided, upper, lower, masked, 1-way: 1.4, 2.2), its
   sprites, and the sky; one item per surface, with the **tile pieces** it
   can show (a piece is a TMEM load, `n64-tiles.md` 2). Collecting asks the
   tile cache for each of those pieces, nearest sectors first, so the
   frame's read budget goes to what is near.
3. **Sort** by pass, then CI8 palette, then tile and first piece (surfaces
   sharing a tile and palette follow each other), translucent items far to
   near (7.3).
4. **Submit**: the sky (background, no depth), then the views through
   linked surfaces (section 3), then the world: opaque, cut-out (alpha
   compare), translucent (blend, depth test without write).
   Each item's surface is generated, clipped and cut (section 4, steps 1
   to 4) once; the parts are kept and then cut at the piece rows piece by
   piece, each piece bound (TMEM load) when its first strip is drawn. A
   piece is loaded once per surface that shows it, not once per frame:
   measured on E1M1 (12 poses, ares), loading a piece per surface costs
   about twice the TMEM uploads (pose 4: 303 uploads, 580,392 bytes) and
   saves the CPU regenerating a surface per piece, which cost far more
   (pose 4 frame 111.2 to 96.7 ms with this and the item change).

Per-frame scratch (sector spans, flood queue, items, sprite copies) is
resident; per-map scratch (sector slots, wall bits, link index) comes from
the map row.

## 2. Surfaces

Every vertex carries all quantities linear over its surface: position
relative to the camera (map units x 16, z units), texture u and v (cooked
texels x 256), view-axis depth, and four view-volume plane distances. One
clipper (`geom.c`) cuts polygons by any of them, interpolating every
attribute at one division per cut edge, with the edge's ends taken in a
fixed order so neighbours get the same points.

- Walls: four corners of each part from the sector heights at the wall
  ends (slopes per end; a part that exists over part of the wall ends at
  the crossing point, 1.4), u and v from 2.1/2.2 with the source wall's
  pans and flips and the tile's cooked size.
- Floors and ceilings: the cook's convex polygons over the sector's wall
  points (`n64-map.md` 1), each clipped and cut whole; heights from the
  slope at each point, u and v from 3.1 (alignment, swap, flips, double
  size, pans). The cook merges each sector's triangulation into convex
  polygons of at most 10 corners (map core v4, M6 ConvexFlats; the loader
  checks counts, corners and ranges) and the renderer draws each with one
  `r_draw_v`, so a polygon is projected, clipped and banded once instead
  of once per triangle. Campaign: 139,005 triangles -> 53,300 polygons
  (CP09 6,197 -> 2,432); cores 3,616,822 -> 3,552,771 bytes stored. E3M2
  cart scene (200 ticks): worst frame 76.6 -> 69.2 ms, geometry 36.2 ->
  28.4 ms.
  Each corner of the sector is made once per draw as the back end's
  vertex (sideways offset, height, depth; u and v once a polygon using it
  is drawn) with the planes it is outside of, the slope's terms found once
  per sector (getflorzofslope's integers). A polygon inside every plane
  goes to the bands with those vertices as they are; only one to clip is
  given every attribute again (from the made corner, the same values
  r_view_vertex gives). Two more planes are the columns the sector was
  seen through (the hull of its flood spans, a column wider each side,
  carried in the item): a polygon wholly outside them is not drawn, as a
  wall outside them is not (FlatPerf, M6). What they leave out shows only
  where nothing nearer writes depth: the sky, or a crack between wall
  parts (host shots every 12 ticks of CP03, CPSL, CP05, CPBB03: 177 of 183
  equal; CPBB03 ticks 145, 157, 229, 445 lose 54, 2, 2 and 6 pixels of a
  far floor over the sky; E2M7 pose 0 loses 31 pixels of a far floor in
  a crack of the cave wall; CPSL ticks 48-51 differ by the reach, which
  the governor widened 4 frames earlier for the fewer polygons). Host
  counts, CPBB03 tick 4: 272 -> 227 polygons drawn, 1,421 -> 1,234
  vertices; CP05 tick 421: 151 -> 130, 800 -> 708. The surface's
  description is kept from r_flat_surface for the draw that follows it,
  and submission skips the facing test that listing made.
  The cook's polygons are the outline over the map file's points; the
  floor and ceiling are the outline as the world tables hold it when drawn
  (`specs/build-render.md` 1.1), and the game moves points: Blood's swing
  doors are loops of the sector around them (E1M1 stores the funeral
  home's front doors, sectors 50 and 51, open along corridor 55 and closes
  them at map start). `flatlive.c` (FloorRetri, M8) decides per drawn
  sector: only sectors `build_wall_moved` named since the load are looked
  at; a hash of their walls, kept per block of consecutive walls (32
  blocks), says whether they moved since last decided. Then the polygons
  drawn last are kept while each is still convex and turned the right way
  (`flat_keep`): the cook's until the sector is first cut, after that the
  last cut's (keep-last-cut, CpslCut, M8). Exactness: a cover's polygons'
  boundaries sum to the walls (every diagonal is walked once each way and
  cancels), so with every polygon turned the right way the number of
  polygons over a point is the walls' winding number there, exactly the
  outline minus its holes, no gap and no overlap; doors that slide or turn
  whole keep theirs. For the sector decided last, only polygons with a
  corner in a block whose hash changed are tested again. When some fail
  and the list is one the engine cut, only their region is cut again
  (region repair): its boundary is the failing polygons' edges no other
  failing one shares (walls, and diagonals to the polygons kept), so the
  kept polygons' boundaries and the region's still sum to the walls; the
  region is cut as a sector is, but strictly (every loop whole: no hole
  left without a bridge, no corner left, no ear forced), so its polygons
  sum to its boundary and are turned the right way, and the argument above
  holds for the whole list. A region that is not one boundary of
  non-crossing loops, or that the strict cut cannot take whole, takes in
  the polygons along its edges (twice at most), then the sector is cut.
  The cook's polygons are never repaired: they cover the outline but are
  no exact sum of its walls (CPSL sectors 32 and 184: a region cut from
  them missed 32,768 and 16,384 square units), so from them only all kept
  counts, else the sector is cut whole. Host builds check every cut,
  region and kept list of ours against the outline's area by a sweep and
  every corner's turn (`flat-live: ... VERIFY` when one is not exact);
  `flat-unit` checks every kept and repaired cover of its sequences
  (a turning pillar, swinging doors, a 7-corner hole turning among
  pillars, u16 entries) exact, and every one turned away no longer exact.
  Otherwise `flatcut.c` cuts the live outline: holes
  joined to the outer loop where they touch it (door panels sliding in a
  recess), else bridged from their rightmost point, ear clipping safe for loops
  that touch, run along themselves or meet (doors closed edge to edge), the
  triangles merged into convex polygons of at most 10 corners as they are
  cut, in the map's format, so the draw is unchanged. The floor is where
  the walls' winding number is positive: a lobe turned the other way, a
  hole pushed out through the outer loop or an arm inside a hole is not
  floor. An outline whose walls cross (sliding sectors mid-move: 9 sectors
  of the campaign sessions) has no exact cover with wall points: the cut
  refuses it (two walls crossing away from their ends) and the sector
  draws its cooked polygons until its points move again (test builds log
  `walls cross` once a sector a map). Decisions
  sit in 32 slots and the polygons in an arena of the `map` row: 1 KiB on
  maps of u8 entries (the largest cut, E3M8's, 501 bytes), 4 KiB on maps
  of u16 (only CPSL, +2,048 bytes of its map row: sector 147, 278 walls,
  cuts to 2,054-2,066 bytes, which a 2 KiB arena could not keep, so it was
  cut again on every still frame). When the arena is full the lists kept
  are packed down, and dropped only when that is not room enough; a
  larger cut is drawn from where it was made. The cut's nodes and output
  borrow the world's collision scratch, idle while drawing. A sector back
  where its cooked polygons fit draws them again. The full cut gives the
  same bytes as merge set 16's (all 2,684 CPSL and 165 E1M1 cuts of the
  cart sessions compared) for about 2.8 times fewer instructions: walls
  crossing found by a sorted sweep, the ear test against a grid of the
  loop's points with corners leaving it as they are cut, the touch search
  bounded. Measured: E1M1 corridor 55 cut at map start (24 walls,
  13 polygons) and on every frame of the doors' swing (16-20); ares at 4
  MiB 467 us for 55 and 2.1 ms worst for sector 150 (63 walls, a hole
  turning); the door crossing of e1m1-complete (ticks 1460-1495) 20.8 ->
  21.2 ms mean loop on the cart. Merge set 16 cut CPSL's sector 147 (a
  7-wall hole turning among 21 pillars) on 2,516 of 3,000 frames at 58 ms
  a cut: the CPSL campaign session (3,000 ticks, ares at 4 MiB) went from
  30.3 ms mean loop and 117 loops over 50 ms (set 15) to 81.9 ms and
  2,533. With keep-last-cut, region repair, the faster cut and the 4 KiB
  arena: 30.8 ms and 128; E1M1 sector 150 per moving frame 1,532 -> 284
  us mean, 3,325 -> 1,350 us worst (timed build). The E1M1 session's
  loops over 50 ms (set 16: 46, now 65) are the image layout, not the
  cut: set 16's code with the same text, rodata and data sizes gives 65
  and 20.84 ms (now 20.86); the frames that crossed 50 ms did so in the
  game tick (+3 ms at ticks 2534-2600, no sector cut), the layout hot.ld
  was annealed for having moved. CPSL host pictures every 20 ticks
  against set 16: 22 of 150 differ, 4,690 pixels, each by one dither
  level (channel step 8 or 9), all on polygon seams (lines at most 2
  pixels wide but one pixel). Scene `test/scenes/flat-doors-e1m1.route`
  (oracle `doors-55-a/b/c`), unit test `flat-unit` (`make unit`).
- Sprites: face, wall and floor rectangles of 6.2-6.5, cut at the sector's
  ceiling and floor fields (6.3, 6.4); wall and floor sprites are decals
  drawn with their depth 1/128 nearer. A cut is only tried when the
  rectangle crosses the field (its top above the ceiling, its bottom
  below the floor; faces, walls and models alike).
- Voxel models (6.7, M6 Voxels): an entry marked
  `CSTAT_SPRITE_ALIGNMENT_SLAB` is drawn as an impostor, the cook's
  picture of model `picnum` from the nearest of 8 directions to the view
  axis, on a face sprite's rectangle (anchor column on the position,
  middle row at `z - yoffset * t`), one shade at its depth, opaque, cut at
  the ceiling and floor like a face sprite (`n64-models.md` 3). The
  pictures are tiles to the cache (numbers from `B64_TILE_MODEL_BASE`);
  a pack without the model section draws no model. Decision D20:
  568,352 bytes of view texels for the campaign; on ares no frame-time
  difference against the flat tiles (tommy gun pose 13.6 against 13.7
  ms, TNT box 3.3 against 3.5). Against the oracle's 12 E1M4 pictures
  (`m6-vox-e1m4`): place, size, orientation and colour match by eye.
  Known differences: a view can be up to about 15 degrees off the
  oracle's (8 directions); the diagonal views blur the FLARES box label;
  the view is chosen by the view axis, not the line of sight, so a model
  near the screen edge gets a less fitting one; a posed scene runs no
  game tick, so the type 7 spin of the oracle's tick-8 poses is not shown
  there.
- Sky: the strip of 2^pskybits tiles on a vertical cylinder of radius 1024
  around the camera (4.2, type 2 in world terms), drawn as a background.
  Unpanned (x panning 0) each column shows its tile once and clamps it;
  panned, it wraps. The horizon row `tilesizy/2 + ypanning P/256` is taken
  modulo P (rows repeat with period P): Cryptic Passage pans most of its
  2500 skies by 255, row 198 of 400, not 710 (CP02 and CP03 showed the
  clamped last row, one dark colour, where the oracle shows the moon and
  clouds). Type 0 (24 Blood maps, 3 of Cryptic Passage, CP09
  among them) is linear on the screen instead (4.2: the angle linear in
  the column, 256 units at the screen edge; a texel row per row of the
  original 200-row screen, 1.2 of ours): each tile is one rectangle at a
  constant depth across the view axis, so the RDP's interpolation is
  affine (M6 Picture: CP09's stars were in the wrong places on the
  cylinder). Type 1 (one map) is drawn as type 2.
  Shadow Warrior's large skies (`n64-tiles.md` 2, pieces of 4 or 8 rows)
  are cut into strips a few pixels tall: in perspective, with the depth
  changing along them, the RDP put their texels up to 8 pixels sideways
  (a different amount per strip; `$BULLET`'s night sky in shreds on ares,
  the host exact). Each of their polygons is moved along its rays to its
  nearest corner's depth, so it is drawn affine on both back ends; the
  steps then follow the screen (long near the view axis, short towards
  the edges, about 9 across it), keeping the texel column within a pixel
  of the angle's (`sky.c` `large_sky`).

## 3. Linked surfaces (room over room) and mirrors

A floor or ceiling listed in the map's linked surfaces (`n64-map.md` 3)
draws nothing. When the main flood reaches one and it faces the camera, the
view through it is drawn first: camera moved by the link's displacement,
flood started in the target sector and limited to the columns the opening's
sector covers, scissored to those columns and to the opening's side of the
horizon (above it for a ceiling). Then the depth buffer is cleared and the
main view drawn over it; where the main view draws nothing (the opening)
the view through it stays. One level, at most four per frame.

**Mirrors** (M6 Picture; `build-render.md` 10). A wall listed as a mirror
(link surface 2: the cook takes every wall whose map-file `picnum` is 504;
at run time the game gives them tile numbers beyond the tile set) draws
nothing. When the main view sees one from its front, the reflected view is
drawn first through the same path as a linked surface: the camera
reflected in the wall's line (position mirrored, direction reflected, so
angle `2 * wallangle - angle`; height and horiz kept), flood started in the
mirror wall's own sector (from behind the wall it is back-facing, so the
flood leaves through the sector's other walls into the room), scissored to
the columns the wall covers within the spans its sector is seen through,
all rows. The reflected picture is flipped left to right as the original
flips it: `rf.flip` negates the sideways offset of every vertex
(`r_view_vertex`) and swaps a wall's projected ends in the flood
(`wall_span`); facing tests use the reflected camera as is. Face sprites
then show their picture mirrored, as the original's flipped picture does.
Mirrors and linked surfaces share the four views per frame; a view through
either does not look through another. Walls and sprites wholly behind the
mirror line (on the reflected camera's side) are left out of a mirror's
view; floors and ceilings that cross the line are not clipped at it (every
mirror of the 69 maps has a 32-unit sector in front of it; the five mirror
poses draw the same pictures with and without the rule). Not drawn: the
viewer's own sprite in the reflection (the game hides it in every view;
Blood's posed oracle pictures hide it too).

The flood starts in the sector that holds the camera: when the given
sector does not (`inside`), `updatesectorz` finds it. E1M1's start: at tick
0 the game has moved the grave's wall points, sector 30 is 4 units wide and
the camera stands in sector 29; flooding from 30 drew the rooms beyond the
grave instead of its walls and floor.

Cost (M6 Picture, stock ares at 4 MiB, M1 gate, m6-picture 1bf89d2
against m6-engine 23474ee): every pose within -0.8..+0.7 ms (E1M1 pose 0
46.3 vs 47.0, CP09 pose 3 42.9 vs 42.9, E2M7 pose 0 28.6 vs 28.8). The
mirror-only code is out of line and cold: as first written, the second
call of `wall_span` (from the mirror) put it out of line outside the render
window and the mirror paths inlined into `collect` (+896 bytes), which
made every pose 13-16% slower (a7c4547 against 4a39ef7). Mirror views on
the cart with the game linked (`--tiles all`): E1M3 poses 21.6, 23.0, 29.2
ms (pose-max), E2M6 14.2, DM1 53.2 (its first frame; 48.9 at the pose's
last). Game-linked posed scenes are slower than the gate's engine-only
build (code placement and the sprite pass: E1M1 pose 0 51.4 ms at the
pose's last frame, CP09 pose 3 52.0, first frames 87-124 ms).

**The game's sprite pass in every view.** The renderer calls the
`sprites` hook (`game_view_sprites`) once per view with that view's
camera (`include/b64/render.h`): the frame's, the displaced one of a linked
surface, the reflected one of a mirror; the game takes every
camera-dependent rule (the picture chosen by angle, distance tests) from
it. Posed scenes in a build that links a game (`make B64_GAME=blood`, not
the test game) start the map through the game (pack cooked from the map
file, no snapshot: the game's start makes the world of tick 0) and run its
sprite pass with the pose's camera (`engine/test/scene3d.c`), so posed
pictures show the effect sprites of `blood-view.md` 2.7 (torch flames,
smoke, halos, shadows) and the lit torch pictures. A posed scene in a build
that links no game draws the map's sprites as stored (the M1 gate).

## 4. Cuts before submission

1. View volume: near plane (8 units), far plane (327,680: past every
   map's extent, CP07 312,764; Build has none), the four screen edges with
   a 1/16 guard band (the back end never clips; a sprite quad drawn whole
   may reach three depths further out, past which the scissor drops its
   pixels: section 8, M7 sprites). Until M6 RenderFix the far
   plane was 22,000 and cut distant geometry the oracle shows against the
   sky (E2M1's ship and shore, E3M1's end of the street, a CP02 building).
   Every surface but the sky is cut at the reach instead (section 10),
   at most this far plane.
2. Depth bands: the back end keeps depth in three bands (section 6.2); a
   polygon is cut at 64 and 512 units.
3. Shade: the level of 5.2 is linear in view-axis depth but the RDP
   interpolates vertex colour linearly on the screen; between depths d0
   and d1 they differ by at most (sqrt d1 - sqrt d0)^2 levels, so cuts at
   k^2 * E (E = 2 levels) keep the error within two levels, plus a cut
   where the level reaches 0 and 63 (5.4 step 2).
4. Texture range: the RDP's coordinates span 1024 texels; a repeating
   polygon is rebased to a whole period at or below its least u (v), and
   only one spanning more than 1023 texels from there is cut on a
   512-texel grid, each cell rebased (M6 PerfFinal: cutting at every grid
   line crossed made CP03 tick 8 526 polygons, now 405; CPSL tick 528
   483 -> 377, E3M8 tick 517 591 -> 451; host pictures differ only in
   texels of textured interiors).
5. Pieces: a tile that repeats and fits one piece wraps in the RDP; any
   other is cut at its piece rows, each strip drawn with its own piece
   (padding rows of non-power-of-two heights fall to the last piece).
   The rows are cut in one pass over ascending seams: each edge's point
   on a seam is computed once from the edge's ends (the end with the
   smaller v first, so neighbours agree) and serves the strips on both
   sides; only side, up, depth and u are interpolated. Strips are kept
   ready for the back end and drawn piece by piece.

## 5. Shade and palettes

`n64-tiles.md` 3: the vertex colour is the lookup's brightness at the
vertex's level (per channel, from the shade table's rows; the level less
half a level, the mean of 5.2's `floor`) and multiplies the texel; the
palette swap is the TLUT; one palette per lookup. I4 and IA4 surface
versions take their ramp ends (two source indices) through the lookup
palette: lo in PRIM, hi in ENV, combiner lerp(PRIM, ENV, texel) then times
the shade (2-cycle mode), no palette load. Items sort by pass, then CI8,
CI4, ramp, so the render mode changes rarely, then by kind (walls, flats,
sprites, sky), so each kind's draw code stays in the I-cache (CP03 tick 8
60.9 -> 58.8 ms at equal placement, CP03/CP05 mean frame -1.2%, E1M1
posed neutral; 107 host pictures of CP03, CP05, E1M1, E3M8 byte-equal),
then palette and tile. Face sprites take one
depth for the whole picture (5.2). Translucency: 1/3 or 2/3 of the surface
over the frame buffer (5.3; plain level the more transparent).

**Brightness** (M1Filter, measured on the gate's 24 host pictures against
the oracle's, mean colour ratio host/oracle R/G/B over all poses). Before:
0.89/0.91/0.85, per pose down to 0.74/0.80/0.70 (CP09 underwater), darker
with distance. Causes, each isolated with a host switch: the 16-bit frame
buffer truncates each channel to 5 bits (truncation lost 3.5 of 255 per
channel on average, about a tenth of these dark pictures: rounding alone
gave 0.97/1.01/0.96); the continuous level is half a level darker than
5.2's `floor` (+1.5%); `1 - level/64` grey is not how table 0 darkens per
channel (blue keeps more, green less: G 5% over R and B with the rest
fixed); a 5-bit value q is shown as q * 255 / 31, 2.8% over a dithered 8-bit
v. Cooked tiles are not biased (surface versions' mean colour within 2%
of the source's but for a few dark I4 ramps). Now: the RDP's magic-square
dither (cart `DITHER_SQUARE_NONE`, the host the same 4x4 pattern at the
same screen positions), the nearest level's brightness from TPAL (x
248/255), the level less half: 1.00/1.01/1.02 (per pose 0.94-1.17; what is
left is content: lights, sky, framing, CP09's underwater floor). Host
against cart (gate pictures): mean colour within 0.5%
on every pose; per-pixel agreement as before (the dither adds no pattern
difference).

**Hue with depth** (M6 Picture, host, E1M1 slope-cave pose, mean colour of
the left wall, x 40-120, y 40-200): host 41.6/31.3/28.4, oracle
42.6/28.0/27.1 (green 12% high). The table's hue shift accounts for about
a third: tile 449 at level 34 through the table 41.2/28.2/27.6, through
the multiply 40.9/29.5/27.4. The rest, and the missing red and blue-grey
mottling seen by eye, is the surface version: tile 449 is I4 128x64 with
error 12.65, a two-colour ramp that cannot hold red and grey (cooked CI4
64x64, `--no-intensity`, shows the mottling: 40.2/29.0/25.9). A per-band
palette was tried (lookup 0's TLUT replaced by row 32 over its brightness,
the band of this pose): the wall turns redder but brighter
(45.6/30.2/25.7), the floor overshoots (43.5/29.2/24.3 against
40.2/22.7/21.2), the mottling stays; per-texel CIE76 on tile 449 3.45 ->
2.48. Not kept: it would cost a TLUT per band and lookup (512 bytes each
resident, 8 bands = 4 KiB for lookup 0 alone), a palette load per band
change and a band chosen per surface, for a shift the eye barely sees next
to the ramp's loss.
The I4 choice is the per-map gate pack's: the whole-game store (`--tiles
all`, every lookup a map uses with the tile judged) cooks tile 449 as CI4
64x64 (error 23.93) and 270 as CI4 (12.91). Of its 228 I4/IA4 surface
versions none has a CI4/CI8 candidate of lower error (the metric prefers
resolution); a limit of 12 on I4/IA4 error would move 23 tiles to CI
(18 CI4, 5 CI8; texels -46,816 bytes), 10 would move 53 (-101,680), 6.5
153 (-301,136), each CI4 bind adding a 16-entry palette load. DM1's
lower walls (tile 2294, grey over red tiles with a rail) are such a tile:
I4 32x256 (6.71) shows the red part as flat orange, in the main view and
in the mirror alike.

**Filtering.** Every world surface (walls, masked walls, floors, ceilings,
sky) and every sprite is drawn through the RDP's bilinear filter
(`B64_GPU_FILTER`), except tiles with flag POINT (`n64-tiles.md` 3: cut-outs
whose transparent texels no one colour hides, and the other frames of their
animations; star-field sky tiles, `n64-tiles.md` 2); the 2D layer stays
point sampled. The filter mixes three of
the four texels around the point, texel centres at half texels (the render
tile starts half a texel in), and wraps or clamps per axis as the material
says, so a surface version that wraps is seamless and a clamped one stops
at its edge texels. Cut-outs keep pixels at least half opaque (alpha
compare 128): the outline point sampling draws. A sprite version cut into
several pieces clamps at each piece's first and last row, so across a seam
half a texel either side is not mixed with the next piece.

The player option TEXTURES (`include/b64/ui.h`, default SMOOTH) switches
this: SHARP (`b64_render_sharp`, one setting for every view of a split
screen, applied from the next frame drawn) leaves `B64_GPU_FILTER` off for
every world surface and sprite, so each is drawn as a POINT tile is: the
render tile starts at 0 (no half-texel offset), no edge-colour TLUT entry,
alpha compare 128 kept, and on the cart s, t moved to pixel centres
(`point_poly`, 6.2). The cooked static lists (D25) draw in SHARP too:
their draws carry mode bit 32 and the overlay (`rsp_bakedraw.S`
`point_shift`) copies each triangle's vertices with s, t moved by half of
(d/dx + d/dy), the triangle's own affine gradient (2 N / area by the
RSP's reciprocal); the host model needs nothing (it samples at centres).
Both moves are cut so that no corner's s or t passes the s10.5 range
(a corner held at -32768 or 32767 changes the gradient). Until M8
TexStretch today's path took the gradient of the fan's first triangle:
where a cut had put three corners nearly in a line that gradient was one
of rounding, the move ran past the range and every corner was held at
one limit, one texel column across the whole polygon (BB1's distant
grass in SHARP). The host check `test/run/tc-check.py` (`B64_TCCHECK=1`,
plat/host/gpu.c: both paths' moves modelled per triangle; flagged: a
corner held at a limit, a 16-bit span exceeded, a triangle of more than 4
pixels and a pixel across whose (s, t) over the screen has lost rank)
flagged 45,190 triangles over the 68 maps' first 600 ticks before
(66 maps fail), 2 after, neither from a move (an off-screen triangle
within 1/32 texel, CP06's grazing horizon), which the check has since
stopped counting.
Measured on E1M1 tomb-e-near (ares against host, SHARP): lists with the
move 9.90% of pixels differ (mean 1.29 of 255), today's path 9.71%
(1.25), lists without the move 13.28% (1.87). Listed tiles are never
POINT tiles (bake_unit.c `bakeable`), so SMOOTH frames are unchanged.
POINT tiles and the 2D layer are the same in both settings.

**Screen edge.** The options SCREEN EDGE X and SCREEN EDGE Y, 0..6 each
(default 0), move the HUD and the text in from the screen's edges, for
televisions whose overscan hides them; the 3D view and the 2D view layer
(weapon, flames, masks, full-screen pictures) stay full screen, and the
VI always shows the whole picture (`FILTERS_DISABLED`). The inset is
edge_x/60 of the 320 columns on the left and the right and edge_y/60 of
the 240 rows at the top and the bottom (step 6: 32 columns, 24 rows), and
across never less than `B64_DRAW2D_MIN_X` = 5 columns, also at 0/0: the
VI shows nothing in the first 8 and last 7 dots of a line (measured on
ares, NTSC: columns 0-3 of 320), where the message lines at the layout's
column 1 lost half their first letter (issue #1). Insets apply toward
the screen's outer edges only (a split view's edges between views take
none; `b64_draw2d_inset`). Who moves what:

- the games' pictures on the HUD layers (`eng_rotatesprite`, both games:
  status bars, HUD items, their own text and subtitles): across by the
  quarter of the view their centre lies in (left quarter right, right
  quarter left, so corner groups move whole; the middle half stays; a
  picture at least half the view wide, a status bar, keeps what is drawn
  on its rows of its layer afterwards from moving across: Shadow
  Warrior's bar and its numbers stay together), and down by the layer,
  the top layer by the top inset, the bottom layer up by the bottom inset
  (5/6 of it on the 200-row grid), the centred layer not (draw2d.c
  `game_inset`). A game text line wider than half the view that crosses a
  quarter boundary would part there; m8-screenedge-menu and
  m8-screenedge-sw show none. The crosshair (`ENG_2D_BLEND50`, the view's
  centre) does not move, on whatever layer it comes;
- the message lines (engine/ui/msg.c, both games, the net and chat lines
  too): their corner by the inset, a centred line kept inside it;
- the front end's text (menus, pause, statistics, banners, prompts): each
  whole line kept inside the inset across, and what lies within 40 rows
  of the top or the bottom moved down or up (the options rows stay, they
  reach the bottom zone); pictures at their own place likewise, the
  cursor with its row; the lists narrow and the server browser's panel
  moves in.

While either option's row is selected the options screen draws a white
one-pixel frame at the inset edge (at 0/0 columns 5 and 314, rows 0 and
239). The settings record keeps X in the byte of the single SCREEN EDGE
before it (byte 6) and Y as 0x80 | Y in byte 9 (a record without Y gives
its edge to both; `n64-save.md` 4). History: the first SCREEN EDGE moved
the HUD by 4 columns and 3 rows a step; m8-viedge shrank the whole
picture with VI borders instead (softer, and on the M64's HDMI output the
progressive modes' borders were scaled away); from m8-hudedge the HUD and
text move again, per axis, with the minimum inset.

## 6. Back ends

### 6.1 Host

A software rasteriser consuming the same submissions: perspective-correct
sampling of the same TMEM-shaped pieces and TLUTs, point or through the
RDP's three-texel filter as the RDP computes it (texel coordinates in 1/32,
less half a texel; the TLUT before the filter; the triangle (s0, t0),
(s1, t0), (s0, t1) when the fractions sum below one texel, else (s1, t1),
(s0, t1), (s1, t0); wrap, or clamp to the edge texel with no fraction;
intensity filtered before the ramp), screen-linear colour, the combiner's
`(texel * colour + 128) / 256`, float depth, alpha compare at 128, the two
blend levels, the RDP's magic-square dither (thresholds 0 6 1 7 / 4 2 5 3
/ 3 5 2 4 / 7 1 6 0 by row y & 3 and column x & 3: a channel is rounded up
to the next multiple of 8 where its low 3 bits exceed the threshold) into
5 bits, scissor. It writes the picture; counts are the cart's except time.

### 6.2 Cart (decision D4 as changed in M1)

Measured: tiny3d (D4) transforms and clips on the RSP in s15.16 clip space
with W normalised by `2/(near + far)`. With this view (near 8, far 22,000
map units) a vertex at depth 58 has normalised W = 0.005, about 291/65536:
depth and screen position carry 0.3% error at near vertices. On the cart
pictures this showed as the floor cutting a tent shape through a
gravestone's base and wall sprites and decals vanishing behind their walls
(host correct, cart sheet at commit 0370711's parent). Rescaling W changes
tiny3d's screen scale with it. So the cart back end does not use tiny3d:

- the CPU appends each polygon's view-space vertices (side, up, depth, s,
  t, colour; already clipped and cut) with its nearest depth and depth
  band to a 4 KiB ring in RDRAM, stored uncached 8 bytes at a time, and
  queues one command per batch (at most 1 KiB, closed before any other
  command). Our RSP overlay (`plat/n64/rsp_gpu.S`) projects every vertex
  to screen x, y (s13.2), depth z and w, 1/w relative to the nearest
  corner and hands each triangle of the fan to libdragon's own triangle
  setup (`rsp_rdpq_tri.inc`, included from the SDK: the routine rdpq's
  triangle command runs, same vertex order). 1/depth: depth normalised
  per lane, the RSP's 9-bit reciprocal and two Newton-Raphson steps
  (about 2^-29), numerators shifted alike. Until M6 the CPU did this in
  single-precision float and queued rdpq's triangle-data and triangle
  commands (28 bytes of uncached command per corner); measured against
  that path on the cart (`plat/n64/gpu-check.c`, every vertex of the
  E1M1, E2M7 and CP09 poses): x and y equal for all 472,655 vertices, z
  within 1 for all (1.0% differ), w and 1/w within one 16.16 unit
  (13% and 4.5% differ); 12 of the 25 posed cart pictures byte-equal,
  the others differ in 1 to 34 texels of perspective-sampled interiors
  by one 5-bit step, no edge moved;
- **depth bands**: z = A - B/depth in 15 bits, three bands continuous at
  their edges, 0..4,096 for 8..64 units, 4,096..16,384 for 64..512,
  16,384..32,758 for 512..327,680 (one band per polygon, section 4.2):
  a usable depth step at every distance;
- texture and palette changes (sync, set image, load block / load TLUT,
  set tile, tile size), a stand-in's flat colour (sync, PRIM) and the 2D
  layer's texture rectangles are raw RDP commands in the polygon ring,
  as records of vertex count 0 that `rsp_gpu.S` appends to the RDP's
  dynamic buffer as they are (D27 (2) CpuDraw: until then a 48 KiB
  per-frame buffer run with `rdpq_exec`, plus a batch command and rdpq
  calls for every material; one material cost about 22 us of CPU on the
  M64, the binds 40% of their time in I-fetch stalls); render modes go
  through rdpq only when the pass changes, the filter (one
  `rdpq_mode_filter`) when a point-sampled material meets a filtered one,
  each after the ring's open batch is queued. A filtered material's tile
  size starts at 0.5 (10.2 value 2) in s and t and ends at size - 0.5; a
  filtered CI8 cut-out adds a one-entry LOAD_TLUT of its edge colour into
  TLUT entry 255 (32 bytes of records, counted as a palette upload);
- the host takes s, t at pixel centres, the RDP at pixel corners: for
  point-sampled materials (the 2D layer, POINT tiles) the cart moves each
  vertex's s, t by half a pixel in x and y (the affine gradient of the
  fan's largest triangle on the screen, cut to keep the corners in range;
  exact at the 2D layer's constant depth), so a 1:1 glyph does not sample
  texel edges (measured by Front2:
  Blood's small font barely legible on the cart). Filtered materials keep
  only the half-texel tile rule: there the half pixel is a fraction of a
  magnified texel;
- the picture is presented without a copy; scissor and depth clear for
  section 3.
- waits for the RSP (the frame's end, a full batch ring) cannot strand
  it (M6 RspHang): the RSP goes idle by reading SP_STATUS for SIG_MORE
  and then halting itself, and a flush landing between the two leaves it
  halted with SIG_MORE set and the queued commands unread; libdragon's
  syncpoint wait polls without flushing again and ends in "RSP FATAL
  rspq_syncpoint_wait" after 200 ms (SwCook's menu scene on stock ares,
  sp_status 0x7003, RSP PC 0x018 after the idle loop's break: stock ares
  runs the RSP after each CPU instruction in recompiled blocks, and one
  ends at that read's branch). The CPU only ever sets SIG_MORE together
  with clearing the halt, so a halted RSP with SIG_MORE set is that state:
  `plat/n64/gpu.c` flushes again in every wait (`b64_gpu_rsp_sync`), and
  the frame's end waits so (RSP halted at a syncpoint) before `rspq_wait`,
  whose flush then finds it halted. Check: `plat/n64/rsp-race.c` with
  `test/scenes/rsp-race.route` (32,768 flushes swept over the RSP's way to
  idle: 15 stranded on stock ares, all recovered; with `rspq_wait` in
  their place the same RSP FATAL).

`libt3d` is not linked; the `gpu` row holds rdpq's buffers, the record
buffer and the batch ring (192,736 bytes measured on the cart). The
overlay's code and data (3.3 KB IMEM image, 0.6 KB data; 2.5 KB of DMEM
scratch) are in the resident image.

### 6.3 The 2D layer (M6 HudPerf)

`eng_rotatesprite` (`engine/render/draw2d.c`) draws an unrotated picture
of a CI4 or CI8 tile as one texture rectangle per tile piece
(`b64_gpu_rects`, the RDP's TEXTURE_RECTANGLE in 1-cycle mode: no
perspective, point sampled, texel times PRIM = the shade's colour, no
depth, cut-out and the two blend levels as for polygons). Until then every
picture was a quad per piece through the 3D path (projection, the
half-pixel s, t move of point-sampled materials, a material per piece):
about 44 us of CPU per call on the cart, 3 to 7 ms a frame.

- **Pixels.** A rectangle covers the pixels whose centres the picture
  covers (as the polygon did) and is clipped here to the call's clip box
  and the screen, so no scissor is set. s and t are taken at the pixel
  centres: the RDP adds a step of 2^-10 texel per pixel to a start of
  2^-5; an exact step (every 1:1 axis) starts rounded down, which picks
  every texel exact sampling picks; a scaled axis (the view layer's rows,
  1.2 per source row; zoomed pictures) starts at the first 2^-5 that keeps
  every pixel of the rectangle in its exact texel (the intersection of
  the per-pixel intervals), else at the start that halves the drift. Host
  pictures of CP03, CP05, E1M1, E4M5 and E4M9 (start, mid, last frame of
  600 ticks) are byte-equal to the quad path but for E4M5's zoomed flames
  (scattered texels and single edge columns of a scaled picture).
- **Batch.** Rectangles are kept in a batch (at most 255, in the render
  items' scratch, which is free once the world is submitted) with an
  overlap layer: one past the highest layer of the earlier rectangles they
  overlap. The batch is drawn sorted by layer, mode, material (texels,
  palette, mode) and call order: equal tiles share one texture load
  (status-bar digits, a font's repeated glyphs and their shadows) and
  overlapping pictures keep the call order. It is drawn before any picture
  of the general path, when full, and when the layer closes (before the
  screen tints).
- **General path.** Rotated pictures, I4 and IA4 tiles (none of Blood's
  2D tiles) and steps past the RDP's range (more than 32 texels a pixel)
  stay quads through the 3D back end, as before.
- **Read-ahead.** `docs/design/tile-cache.md` 3: the next two tiles after
  a multi-piece picture (a weapon's animation) are requested when the
  layer closes.
- **Half blend (`ENG_2D_BLEND50`, the crosshair, `docs/specs/sw-view.md`
  11).** One picture drawn as half itself and half what is behind it:
  the material flags BLEND33 and BLEND66 together (`B64_GPU_BLEND50`). On
  the cart it is the same blender mode as the two blend levels, the plain
  alpha blend IN_RGB x FOG_ALPHA + MEMORY_RGB x (1 - FOG_ALPHA) with the
  fog alpha fixed at 128 (85 and 170 for the levels): the two
  coefficients sum to one, so the result lies between the picture's colour
  and the frame's and cannot leave the range. Additive modes (a `ONE`
  coefficient, libdragon's RDPQ_BLENDER_ADDITIVE) are excluded: the RDP's
  sum does not saturate as expected and can wrap on the console (white
  turns dark), and ares need not reproduce it. No path of the engine
  blends additively (the tints use RDPQ_BLENDER_MULTIPLY, IN_RGB x IN_ALPHA
  + MEMORY_RGB x (1 - IN_ALPHA)). The host takes (picture + frame + 1) / 2
  per channel; it needs no lookup table and no pool memory, and works in
  every screen mode and split view like any other rectangle.
- **Crosshair appearance.** At normal size ORIGINAL uses the unchanged
  half-blend path. WHITE uses the same 50% blend but takes RGB from the
  rectangle's white colour, and alpha from the game's tile. CONTRAST draws
  an opaque dark outline (the same mask offset by one grid pixel in eight
  directions) behind an opaque white centre. `B64_GPU_RECT_MASK` selects
  the alpha-only texture in the rectangle path; it reuses the materials'
  polygon-only DECAL bit but never reaches the polygon decoder. All three
  styles keep the normal picture's centre at 100%, 150% and 200%. The
  existing tile and batch are reused without cache or pool growth. The
  viewport and caller clip apply to every stamp; SCREEN EDGE doesn't move
  the mark.
- **The 640x400 screen (architecture D27, Expansion Pak).** The VI
  stretches the 400 rows over the 4:3 picture (480 interlaced lines, a
  pixel 1.2 lines high). The 3D view is projected as everywhere in the
  engine's 320x240 pixels, x doubled and rows times 5/3 by the back end
  (the RSP's y scale 1024 = 614.4 x 5/3), so on the television a circle
  stays round. The 2D layer draws on a 320x200 grid (`b64_gpu_rows2d`),
  each grid pixel 2x2 screen pixels: Blood's own 320x200 screen at
  exactly 2x. A rectangle's corners are doubled and its steps halved, and
  its start moves back a quarter step (s - dsdx/4, t - dtdy/4; also x on
  the 640x240 screen), so a grid pixel's two screen pixels sample a
  quarter step either side of the grid pixel's own sample and both take
  its texel (from the unmoved pixel-centre start the second took the next
  texel: every picture one screen pixel left and up, its first texel
  column one pixel wide and its last, clamped, three). How the 320x240
  layout maps to it:

  | What | 320x240 (modes 0, 1) | 320x200 grid at 2x (mode 2) |
  |---|---|---|
  | game, `ENG_2D_VIEW` (weapons, full-screen pictures) | rows x 1.2 | 1:1 |
  | game, `ENG_2D_HUD_TOP` | 1:1 from the top | 1:1 |
  | game, `ENG_2D_HUD_BOTTOM` (status bar) | down 40 | 1:1 |
  | game, `ENG_2D_HUD_CENTRE` | down 20 | 1:1 |
  | split views (320x100, 160x100 virtual) | 120 rows: view x 1.2, bottom down 20, centre 10 | 100 grid rows, 1:1 |
  | engine text and pictures (`B64_DRAW2D_PLACED`: menus, messages, banner) | laid out in 320x240 | anchor rows x 5/6, down to a whole row; glyphs 1:1 (1.2 times taller on the TV than at 320x240) |
  | lines stacked by text height (messages, details, short steps) | n rows | `b64_draw2d_rows(n)` = ceil(6n/5) layout rows, at least n grid rows |
  | scissors, tints, viewports | engine pixels | engine pixels (rows x 5/3 on the screen) |

  The fatal screen's 3x5 font and QR symbol use a 320x200 layout at 2x
  too (QR modules 2x2 grid pixels).

## 7. Counts

Every pose of a scene reports (log `pose:`, `pose-max:`, `pose-cache:`;
table `m1-poses.txt` of the gate): triangles, texture uploads, palette
uploads, command bytes, stand-ins, frame time (cart), the frame split
(flood, collect, sort, surface description, piece binding, geometry and
clipping, projection and queueing, RSP/RDP wait), tile cache hits,
misses, evictions, bytes read, working set and resident bytes.

## 8. Frame time (M1Frame, ares at 4 MiB)

Measured on E1M1, pose 4 (slope-fence), the gate's worst pose: 79.2 ms at
m1-render f1d0659 (1,038 polygons, 303 texture uploads). The diagnostic
ares build with no cache-miss penalty (`B64_DIAG_NO_ICACHE` /
`B64_DIAG_NO_DCACHE`, scratch only) showed the frame spent 21 of 60 ms in
I-cache misses and 12 ms in D-cache misses: code layout (`plat/n64/hot.ld`,
render window) matters more than any single function. Surface versions
(one load, no strips) took pose 4 to 60.5 ms (456 polygons, 123 uploads),
the render window to 55.4 ms. Not done (measured, no gain on their own):
texture loads in line with the triangles instead of `rdpq_exec` records,
`-Os` on the render objects.

Filtering (section 5; M1Filter, pose-max of the gate's scenes, stock ares
at 4 MiB): E1M1 pose 0 57,971 -> 58,521 us, pose 4 53,940 -> 54,332 us,
CP09 pose 3 54,356 -> 53,620 us (code moved; the CPU work added is a
filter switch at point/filtered boundaries and one-entry TLUT loads for
CI8 cut-outs). ares does not model the RDP's fill cost, so what bilinear
sampling costs the RDP is not in these numbers.

Code and data footprint (M1Footprint): hot-window order from PC-sample
co-occurrence, no memset/polygon copies on the per-surface path, exact
shifts for power-of-two rows, depth-band cuts cached per (shade,
visibility), repeated materials not resent, wall end heights kept per wall
for the frame (128 slots), floor corners transformed once per sector,
`FLOOR.W.S` and registers in the projection loop. Data placement alone
moves a frame by up to 4 ms, so each comparison was made over three
placements (rodata padding 0, 2,064, 5,600 bytes). Gate on stock ares at
4 MiB (m1-render 38824fb): worst frames E1M1 46.9 ms (pose 0), CP09 46.4
(pose 3), E2M7 29.4 (pose 0): every frame under the 50 ms limit, the 33.3
ms target not reached. Without cache-miss cost (diagnostic ares) E1M1
pose 0 is about 29 ms of computation; the render window (about 39 KB) is
more than twice the 16 KiB I-cache. Measured worse and not kept:
recording geometry in collection and replaying it sorted (58-64 ms: fewer
I-cache misses, more D-cache misses), `-Os`, 256 height slots, the height
cache in the flood, a per-frame cache of resident pieces.

Brightness (section 5; M1Filter, stock ares at 4 MiB, the three rodata
placements 0 / 2,064 / 5,600, mean of pose-max over the placements, m1-render
d7a2c5c -> this): E1M1 pose 0 44.4 -> 47.2 ms (44.9/44.1/44.1 ->
49.6/46.6/45.5), CP09 pose 3 45.1 -> 45.3 (45.3/46.1/43.8 ->
47.4/45.0/43.4). The dither costs no CPU (same times with it off); the
per-vertex table read is a few instructions; the rest is code placement
(collection and surface description, untouched, moved by up to 1.6 ms).
Out of line, `vertex()` (and gcc's `put.part.0` split) left the render
window and cost 5.6 ms: it is inlined and `put` is `noinline` so the window
names still match. Gate: worst frames E1M1 49.5 ms (pose 0), CP09 46.9
(pose 3), E2M7 29.8: under 50 ms, with little margin on E1M1.

Data placement (M1Margin; an ares build with a D-cache fill trace, scratch
only, whose offline model of the 8 KiB direct-mapped cache reproduced its
fill counts within 1%): the frame's stack lines are fixed (top of RAM) and
take 62% of its data accesses, on sets 0x200 to 0x1c00. Wherever .sdata,
.sbss (the world's pointers and counts) and the renderer's state landed,
they ping-ponged with those lines on some placement: on E1M1 pose 0 the
model gave the 0-padding placement 22,300 fills a frame against 15,000 for
the 5,600 one. `plat/n64/hot.ld` now puts .sdata on set 0x1c00 and
starts .bss with the structures every surface reads (rf, gpu, tc, sent, the
map's `current`, rspq's `lowpri`, memo); hot-check.py checks both. Stock
ares at 4 MiB, pose-max over the three placements: E1M1 pose 0
47.8/44.7/46.8 -> 44.9 on all three, CP09 pose 3 49.2/45.1/44.5 -> 44.2,
E2M7 pose 0 30.8/28.3/28.1 -> 27.9. A data shift no longer moves the frame.
Then, with the data fixed: a wall part is described into the caller's
stack (`rwall_t`) and drawn from it, instead of being copied out of a
static kept per part (the copy thrashed one line against the stack), and
the depth-band cuts are copied to the stack once per polygon (the band
sets were refetched per band): E1M1 pose 0 44.9 -> 43.4, CP09 pose 3 44.2
-> 43.2, E2M7 pose 0 27.9 -> 26.8.
The render window's order now comes from the same ares build's I-fetch
trace (every 32-byte line a frame enters, E1M1 pose 0, CP09 pose 3, E2M7
pose 0): an offline model of the 16 KiB direct-mapped I-cache ranks orders
by misses (35,225 -> 23,532 over the three frames, simulated annealing over
the window's entries). Measured: E1M1 pose 0 43.4 -> 41.4, CP09 pose 3
43.2 -> 41.4, E2M7 pose 0 26.8 -> 25.4. The co-occurrence order of
tmp/M1Footprint/order.py, refreshed for this code, measured 0.9 ms worse.
The render row's first buffer is padded onto D-cache set 0x680 whatever
the row's base (the model's best over the three frames and both 4 KiB
states of the map row): the strips, corners, band sets and height slots
keep their sets against the stack's on every layout. The pad is at most
8 KiB (5,760 B on the cart now; row peak 152,704 of 163,840 B). E1M1 pose 0
41.4 -> 40.6, CP09 pose 3 41.4 -> 40.6, E2M7 pose 0 25.4 -> 25.1.

M6 (RenderPerf, stock ares at 4 MiB, pose-max; the frame split is flood /
collect / sort / surface / bind / geometry / projection). Scratch tools: an
ares build that writes every I-fetch line and every D-cache fill and
write-back (with its PC) for chosen frames, an offline model of the
I-cache that anneals the window's order (and may add hot sections to it)
over seven traced frames (E1M1 poses 0, 4, 5; CP09 poses 0, 1, 3; E2M7
pose 0), and an attribution of D-cache transfers to data objects and
code. Every change is compared with its window re-annealed; the baseline
re-annealed with the same model: E1M1 p0 41.8 -> 41.0 ms, CP09 p3 41.6 ->
40.6, E2M7 p0 26.3 -> 25.7. Compute alone (diagnostic ares, no miss
penalty) was 28.1 / 29.3 ms; I-cache misses cost about 6 ms and D-cache
transfers about 7.7 ms a frame (12,100 fills and 5,900 write-backs on
E1M1 p0: 40 cycles each).

Kept (host and cart pictures byte-equal):

- f015acf: one pass makes the back-end vertices and their depth, u and v
  extents, handed down the cuts (no extent pass per stage); view-volume
  clips only by the planes some vertex is outside of (exact: a cut point
  lies between points inside the other planes); power-of-two rebasing by
  mask; band sets in a 64-way table by (shade, V, flat) instead of a search
  of eight; a flood caches each wall's columns and openness (E1M1 pose 0:
  32 steps for 12 sectors; flood 1.5 -> 0.9 ms, CP09 3.2 -> 2.0); wall
  corners' z and v from the surface description, u and the view terms once
  per end (r_view_pair); the cart caches the screen position and 1/depth of
  the last 32 vertices by view position (shared corners and seams divide
  once). E1M1 p0 40.1, CP09 p3 38.6, E2M7 p0 24.5.
- Stack: the cut paths (bands, grid columns, piece rows) are functions of
  their own and the view-clip scratch is static, so the common path's
  frames are short (a wall's chain from submit to b64_gpu_poly had about
  4.5 KB of frames, most of it cut scratch); walls pass four vertices, not
  an rpoly_t. E1M1 p0 38.7 (geometry 16.5),
  CP09 p3 37.1, E2M7 p0 23.4; render row 155,040 of 163,840 B.

- On m6-engine 23474ee (mirrors, roll): as merged E1M1 p0 47.0, CP09 p3
  42.9, E2M7 p0 28.8 (placement: the merge put hot code outside the
  window); re-annealed 39.9 / 37.9 / 24.4. A mirror's flip and a roll are
  one test per vertex (rf.special, a cold path for both) and the roll's up
  is fixed per polygon, not tested per vertex: 39.4 / 37.4 / 24.1.
- Data placement: a second trace of every cached data access (16-byte
  line, read or write) and an offline model of the 8 KiB D-cache (fills
  within 1% of the emulator's) anneal where the hot .bss objects sit. One
  pad per object (43e61f4) modelled 17,851 -> 14,674 transfers a frame
  but cost 28 KB of image (the game build went over its row); kept: the
  objects in one block behind one pad, order and set annealed (pad 496 B
  in the game build), modelled 15,512. Sprites take their four corners in
  pairs (r_view_pair) and cut at the sector's ceiling and floor into the
  view clip's two static buffers (r_cut) instead of three rpoly_t on the
  stack. 6fa4950: E1M1 p0 37.3, CP09 p3 36.2, E2M7 p0 22.0; the posed play
  state (E1M1's world at tick 2070 of the campaign autopilot, 345 sprites,
  a scratch snapshot) 60.7 -> 55.2. Game image 651,352 of 655,360 B.

Dropped: no k*k*E shade cut where the level is clamped (0 or 63): 1% fewer
polygons, 73 pixels of E1M1 pose 7 changed. A frustum cull of sprites
before they are listed (a ball around the position against each plane):
no measured gain on the play state, and a cart picture changed by one
pixel (fewer items changed the order of equal keys in the sort).
Remaining split at E1M1 p0: geometry 15.6, projection 6.2, surface 3.1,
bind 3.2, collect 2.8, flood 0.8 ms; play state: geometry 22.2,
projection 8.7, collect 8.8, surface 4.9, bind 4.2, sort 1.3.

Wide views (M6, render row 184 KiB): the submission describes a wall's
part from the heights the collection kept for its item (512 records of
40 B; the 128-slot cache by wall index missed most of a wide view's
walls); the flood's span cache has 1,024 slots (256 recomputed 2,117 of
CP03 tick 5's 9,051 wall visits); world getzsofslope keeps the last
first-wall root (a sloped sector is asked at many points in a row);
off-screen floor polygons are known from their corners' planes before
any texture coordinate; absent wall parts are known before any height.
Pictures byte-equal. Cart (f1f024f -> these, windows re-annealed): CP03
tick 5 86.0 -> 76.9 ms, E4M5 ticks 0-305 worst 72.2 -> 66.1 (frames
over 50 ms 110 -> 75), E1M1 pose 0 33.5 -> 32.9, CP09 pose 0 31.0 ->
29.6, posed play 51.3 -> 50.8. Measured and not taken: tile average
colours for far sectors (CP03 -15 ms, the library facade lost).

Crowds (M6, CrowdPerf): combat near the camera lists about 300 sprites
(E4M5 tick 591: 302, 283 of them the game's effects; E4M9 tick 531: 272),
each about 67 us to draw and 23 us to list. A sprite whose rectangle's
corners all lie outside one plane of the view volume (bounded from its
picture, offsets and repeats around its position and its z extent:
sprites.c may_show) is not listed (60 of E4M5's, 106 of E4M9's drew
nothing); its pieces are still asked for, so it shows at once as it comes
in. A rectangle that needs no cut (inside the volume, one piece, one
depth band, nothing to cut at its sector's fields) is drawn whole by
r_draw_quad without the cut passes. A bind of the same piece as the last
bind asks and sends nothing; the last picture's description is kept over
a pass over sprites; a collection asks once per frame for a piece. With
the governor's counts and the sort's ties held equal, host pictures of
E4M5 ticks 540-600 and E4M9 500-560 are byte-equal; as built the
governor counts fewer items (E4M9 tick 552 draws a cultist past the old
sprite reach) and equal keys (blended floor sprites) may come in another
order (up to 50 pixels). Cart, both windows re-annealed (eval2 with
dstep2): E4M5 tick 591 63.0 -> 56.0 ms (frames over 50 ms 54 -> 20 of
600), E4M9 tick 531 58.8 -> 52.6, E1M1 pose 0 26.7 -> 25.9, CP09 pose 3
23.3 -> 22.6, E2M7 pose 0 17.6 -> 17.7, posed play 40.3 -> 35.9. A first
version asked the tile cache again for pieces not resident: the anneal,
trained on warm frames, then overlaid b64_tile_use with walls' describe
and frames after a camera jump lost 1-1.4 ms.

M7 sprites (SpriteBake): five changes to listed sprites.

1. The submission takes back the surface the collection found
   (`rspr_t`, render row 184 -> 196 KiB, tile row 1088 -> 1076).
2. `sprite_seen` uses 32-bit divisions when the products fit, and a flat
   quad looks up its level once.
3. A quad that only crosses k*k*E shade cuts is drawn whole when
   (d1 - d0)^2 <= 4 d0 E-depth.
4. A sprite of several pieces is drawn as one quad per piece rectangle.
5. A quad within three depths past the screen's planes is drawn whole,
   and the scissor drops the pixels past the screen (4.1).

On the host, E4M5 frame 590 had 47 quads refused. 43 of them crossed only
a screen edge, and 34 of those fit within the three depths. Pictures stay
within about one level, or differ in the outline texels of near cut-out
sprites.

The kept surfaces (`kept[]`, 12 KiB) are allocated after the
RENDER_SET-placed buffers. Placed between them, they had raised the data
model's transfers per posed frame from 13,654 to 16,352.

Cart measurements, each tree re-annealed, image row 704 KiB, in ms. Each
row adds its step to the row above, all with the placement fix:

| Tree | E4M5 t591 | E4M9 t531 | CP03 t1 | E1M1 pose 0 |
|---|---|---|---|---|
| base | 48.7 | 47.7 | 51.2 | 25.3 |
| step 1 | 49.6 | 48.5 | 50.3 | 25.1 |
| step 2 | 50.1 | 48.4 | 51.6 | 25.7 |
| step 3 | 49.2 | 48.4 | 51.8 | 25.8 |
| step 4 | 50.3 | 45.8 | 48.6 | 25.1 |
| step 5 (as built) | 49.7 | 47.8 | 49.8 | 24.4 |

Step 1 measured 50.5 / 48.7 / 51.9 / 25.5 before the placement fix.

Stage changes:

- Sprite surface time, base -> as built: 2.42 -> 1.64 ms (E4M5) and
  2.53 -> 1.56 ms (E4M9).
- Draw time, step 4 -> step 5: 13.5 -> 11.4 ms (E4M5), 11.4 -> 10.2 ms
  (E4M9) and 3.0 -> 2.4 ms (E1M1).

These numbers are mostly layout. CP03 frame 0 draws no sprites, yet across
these trees it reads 48.6 to 52.4 ms. Step 5 was also built without
step 2, with byte-equal pictures, and that build measured 51.0 / 51.9 /
52.4 / 24.9. Every step was kept. One annealed layout per tree cannot
separate any step's effect from the next layout's.

## 9. View effects: base palette, tint, roll, messages (ViewFx, M6)

What the game hands each frame in `game_view_t` (`palette`, `tint_*`,
`tilt`) and through `eng_msg`, drawn as `docs/specs/blood-view.md` 1.5, 4,
5.5-5.7 say. The play loop copies the fields into `b64_view_t`
(`engine/test/trace.c`); pose scenes leave them 0.

- **Base palette** (4.2, 4.4 "exact"): `b64_render_frame` selects it with
  `b64_tiles_base` before anything is drawn, so the whole screen (3D, then
  the 2D layer: HUD, weapon, messages) takes its TLUTs from that base
  palette's cooked variant (`n64-tiles.md` 3, TPAL version 6: variants for
  0, 1, 3; 4 is 0). Palette 2, which play does not reach, draws variant 0
  under its cooked rectangle. Screens without the world
  (`b64_render_frame_2d`) use palette 0. Chosen over 4.4's rectangle fit
  for palettes 1 and 3 because it is exact and costs nothing per frame: the
  same TLUT loads from another address. Cost: TPAL 28,832 B resident (+16,464
  B against version 5, taken from the tile arena: 951,536 B), 9,532 B
  stored on the cart (compressed). Measured on ares at 4 MiB
  (`viewfx-test-e1m1`, one view, last frame of each step): palette 0
  25,273 us, 73 palette loads; palette 1 25,224 us, 74; palette 3 25,324
  us, 76 (the CI4 small palettes of another variant land in other TMEM
  slots).
- **Tint** (4.4 tints): one rectangle blended over the finished frame, 2D
  included, after the base palette's rectangle: `b64_gpu_tint` (cart:
  standard mode, combiner PRIM colour and alpha, blender `IN x IN_ALPHA +
  MEMORY x (1 - IN_ALPHA)`, dither, one fill rectangle; host: the same per
  pixel). Counted in `b64_gpu_counts_t.tints` and logged per picture
  (`play: shot ... tints=`). Cart: 25,399 against 25,273 us (the CPU's
  share only: ares does not model the RDP's fill time).
  A tint at alpha 255 keeps nothing of the frame beneath it, and one at
  224 or more keeps under 13%: section 10, screen tints.
- **Roll** (1.5, tilt; agreed with M6Lead.RenderPerf): the 3D view turns
  by `tilt` about the screen centre (160, 120), in rotatesprite's sense;
  the 2D layer does not. A rotation of the projected point is a linear map
  of the view-space vertex with depth unchanged (side' = c side + 0.96 s
  up - s H / 160 d, up' = c up - s / 0.96 side + H (1 - c) / 153.6 d, H =
  horizon row - 120), so it is applied where the vertex enters view space
  (`r_view_vertex`, `r_view_pair`), before the view planes: the planes are
  then the rolled screen's own edges (no holes at its corners) and the
  back ends, the depth bands and perspective texturing are untouched. AZ
  keeps the world z (sprites are cut at it); the back end's up comes back
  from the planes (AB - AT = d (kbottom - ktop) + 2 up'). The flood, which
  works in the unrolled view's columns, reaches 160 +- (160 |c| + 120 |s|)
  (`rf.span_h`: 161 unrolled, the old bounds); a view through an opening is
  scissored to the rolled bounding box of its columns and horizon side.
  The rolled code is out of line (`cold`); an unrolled frame takes one
  predictable branch per vertex. The motion blur of the original is not
  drawn (1.5's recommendation).
- **Messages** (5.7, the default behaviour): `engine/ui/msg.c`, resident
  (code unit `front` is not loaded during play). A ring of 32 messages
  (3,072 B of the `render` row, carved at boot); a message's add time is the
  presentation clock of the first frame drawn after `eng_msg`; each frame
  shows the MSG_LINES live ones of highest priority, newest first within a
  priority, oldest at the top, on the top HUD layer after the game's 2D
  (and under the menus), in the UI section's message font and layout
  (`n64-ui.md`). Cleared at every map start (`b64_play_load`) and after a
  loaded game; the font's glyphs are preloaded at map start. A pack
  without the UI section only logs them.

## 10. The reach: a frame-time governor (RenderPerf, M6)

Wide views and combat frames cost far more than the gate poses. On the
cart at m6-int-2 (stock ares, 4 MiB), CP03 tick 5 is 129 ms with 138
sectors. Without D-cache misses it is still 94 ms, and without I- or
D-cache misses 74 ms, so exact cuts alone cannot bring it under 50 ms.
Main allowed a picture-changing lever (D7). That lever is the reach: a
far plane for every surface but the sky, chosen each frame by
`render.c` `govern()`.

- **What it cuts.** Two reaches, sprites first (Main's rules). A sprite
  wholly past `rf.sprite_far` is dropped before the game's sprite pass.
  `rf.far_q4`, at least as far, replaces the fixed far plane in
  `r_outside()` and in the view-volume clip. A wall wholly past it is
  neither seen nor flooded through, and everything behind it lies past
  it too. Over that reach's last quarter, never nearer than 22,000 units
  (none at that floor), a fog adds up to 64 levels to the shade level,
  ending in each
  surface's shade-63 colour (its
  palette's darkest lookup row). `bands_of()` cuts polygons where the fog
  starts and where it reaches the clamp. The sky is not changed. The
  reach stays under `B64_GPU_FAR` (see the cap below).
- **What it never cuts.** Anything the renderer drew before the far
  plane moved to 327,680 (Main): the surfaces' reach stays at least
  22,000 units, that far plane, where it cuts as it did, without fog. The
  sprites' reach stays at least 8,192. Tried and dropped: a floor at the
  farthest corner of the camera's sector and its neighbours (CP03's
  courtyard held at 78 ms, E4M5 at 93), and a 16,384 floor (CP03 75-81
  ms, and its library facade cut from the opening view). Wide views over
  budget within 22,000 units (CP03) need cheaper far geometry, not less.
- **What drives it.** Counts, not times, so the host and the cart choose
  the same reach and `host=cart` holds. `estimate()` is
  `7859 + 188 sectors + 96 surfaces + 43 polygons` µs, the whole frame
  (`done_us`): fitted to the cart's 2,776 campaign frames of 15 ms or
  more on CP03, CP07, CP09, E1M1, E1M3, E2M1, E3M8, E4M5 and E4M9 at
  m6-int-4 201772e (RSP projection in), rms 1.8 ms; between 25 and 40 ms
  the frame exceeds it by at most 2.6 ms in nine frames of ten (E1M3
  3.1, E4M5 3.4). The first model (`1944 + 224 sectors + 132 surfaces +
  56 polygons`, 1,704 frames at m6-int-2, rms 2.6 ms) was of the build
  time only: the 2D layer and the frame's setup, 3-4 ms, were not in it.
  The cost is also binned by depth into 1,024-unit bins: sprites by their
  own depth (`gov_sprites`), every other surface by the nearest opening
  its sector was seen through (`gov_hist`); an excess is taken from them
  in proportion to the estimate less its fixed 7.9 ms. Over 30.7 ms (the
  target less that 2.6 ms) the surfaces'
  reach gives up its extension past 22,000 units, to the near edge of
  the farthest bins that held the excess, and to 22,000 itself (no fog)
  when every bin past the one holding 22,000 goes: the extension is a
  bonus that never takes a frame over the 33.3 ms target (Main; held at
  44,000 under 40 ms, it doubled E1M3's triangles in the f1f024f smoke,
  34.4 → 43.4 ms, and took CP09 to 54.8; given up only over 34 ms, the
  58d946c smoke lost the target on CP07, BB2 and CP08; over 32 ms of the
  build-time model, E1M3 held 44,000 at 34-37 ms). The test runs
  twice: on the last frame's estimate when the frame starts
  (`govern()`), and on the frame's own when its main view's surfaces are
  listed (`give_up()`, with the polygons per surface of the last frames,
  at least the model's 1.4). There a view the camera turns or steps into
  gives up the extension before anything is drawn: the sectors whose
  nearest opening lies past the new reach, their surfaces and openings,
  and sprites past it by their own depth are left out, and the rest is
  cut at the new far plane (58d946c, at 44,000: CP07 tick 589 36.8 ms,
  CP09 tick 257 51.9). Over 40 ms the sprites' reach drops the same way
  for what that left. Under 27.7 ms (3 ms under the limit: two widening
  steps) the sprites' reach widens by a sixteenth a frame up to the
  surfaces', then both up to 44,000 units. Uncapped,
  E4M5's quiet frames widened it to
  327,680 before the combat, whose frames then ran at 85-93 ms (with the
  neighbour floor in place), and CP09 pose 0 went from 30.5 to 40.0 ms;
  E2M1's distant shore comes back at about 33,000. A map starts
  both at 22,000 units, the far plane the frame times were budgeted
  with, and from the estimate of its warming flood.
- **Measured** (cart, `done_us` per frame, worst over the run; m6-int-2
  8dd8309 with its window re-annealed (69ab50a), far plane 22,000, no
  governor → far plane 327,680 with the governor, window re-annealed).
  CP03 ticks 0-22: 123.4 → 87.6 ms, all 23 frames over 50 ms (the reach
  stays at its 22,000 floor; distant door sprites dropped, 891 pixels).
  E4M5 ticks 0-305: 76.3 → 71.3 ms, frames over 50 ms 137 → 112. E2M1
  ticks 0-22: 40.2 → 40.9 ms, none over, the reach widening to
  23,375-33,627 (the distant shore structures are back). All runs
  host=cart. Gate poses (pose-max): E1M1 pose 0 31.2 → 33.5, pose 4
  31.1 → 33.9 (35 pixels: distant sprites); CP09 pose 0 30.9 → 31.0,
  pose 3 29.0 → 30.0; E2M7 pose 0 20.1 → 20.9; posed play 49.2 → 51.3
  (12 pixels). Frames still over budget are wide views within 22,000
  units (CP03) and combat near the camera (E4M5); neither is the reach's
  to cut.
- **Split screens** (M7, docs/architecture.md D23; code unit `split`,
  `engine/render/views.c`). Each view keeps its own governor state (its
  reaches, estimate, polygons per surface and histograms: all 64 bins
  with 2 views, the first 16 with 3 and 4, whose reach lies in them) and
  the views share one frame budget: the frame is modelled as a fixed part
  (its setup, the views' 2D layers, its end) plus each view's estimate
  less the one-view model's 7,859 µs, and before a view is drawn its
  limits are what the frame's leave after the other views' estimates
  (this frame's for the views drawn, the last frame's for the rest).
  `govern()` and `give_up()` then work as for one view. 2 views: the
  one-view limits (33.3 ms target), a fixed part of 6,800 µs (14,223
  frames of the 17 maps' 2-view routes, median 6,807, rms 2.5 ms), the
  surfaces' reach down to 8,192, fogged over its last quarter below
  22,000. 3 and 4 views: 8,192 while the frame has time, down to 4,096
  in frames that would run over, always fogged over the reach's last
  quarter, widened a quarter a frame under the low limit (a room cut
  returns within 4 frames of time). A quarter view has its own count
  model (`r_limits_t.w`): 93 µs a sector, 57 a surface, 86 a polygon and
  11 a sprite culled in the visited sectors, fixed part 13,300 µs (least
  squares over 19,496 frames of the 17 maps' 4-view routes, at the
  governor's reaches and at 8,192 throughout: rms 2.9 ms, the frame over
  it by up to 3.7 ms in nine frames of ten; the one-view weights there:
  rms 3.7, 5.0; by map the median error runs from -4.6 ms on E3M8 to
  +3.5 on BB6). Target 40 ms (with a 4-player tick of 7-14 ms, 15-20
  fps): the reach cut over 36.3 ms, widened under 33.3, distant sprites
  cut over 46.7. The play line counts `short_frames` (frames with a view
  under its full reach: 22,000 for 2 views, 8,192 for 3-4) and
  `short_views`.
- **Effects' detail** (M6 LateFrames). The full-campaign run (every
  tick of the 3,000-tick sessions) had 14 maps over 50 ms, most late in
  a session: combat leaves 250-340 of a view's ~380 sprites (SPRITE_MAX
  384 reached) as effects, the statuses the game declared passive
  (`build_sprite_status_passive`; Blood: status 1, blood, gibs, smoke,
  sparks), many a few pixels wide. After the main view lists its
  surfaces (sprites after the game's pass), `thin()` takes the count
  model with them; over 40 ms (GOV_HIGH_US) the effect sprites of at
  most 8 pixels go, smallest first, until it is not; over 46 ms
  (THIN_ANY_US) those of at most 32 pixels; a larger one never. Counted
  per frame (`effects_dropped`, `effects_px`), on the `play-effects:`
  line and in the campaign summary. Host, worst ticks (main 252a4cf ->
  this rule with no 32-pixel cap, buckets on, piece order off; the
  capped rule is not measured yet): E6M9 2550 items 495 -> 199, uploads
  284 -> 109; E2M4 751 457 -> 220, 314 -> 179; E1M5 2777 402 -> 181, 347
  -> 162; BB8 2551 402 -> 220; E4M6 2596 384 -> 196; CP04 2348 398 ->
  168. Uncapped it also dropped effects at the camera in geometry-bound
  frames (CP03, CP05, CP08), which the cap stops; those frames (CP05
  1270: 29 sprites, 1,199 triangles) are not the effects' to fix.
- **Small translucent sprites by picture.** A blended sprite of at most 8
  pixels takes, within each 512-unit bucket of depth, its picture's
  order instead of its exact depth (`add()`): runs of one particle load it
  once. And a surface's pieces are bound from the piece bound last when
  it is the same picture (`r_draw_end`: 0 1, 1 0, 0 1 instead of 0 1, 0
  1 for the two-piece CI8 particles; 28 host pictures byte-equal).
  Uploads alone at the worst ticks, host: buckets E6M9 284 -> 254, BB8
  388 -> 337, E1M5 347 -> 282, E4M6 399 -> 341; piece order alone 1-4.5%
  of a session's uploads. Cart times of each lever: not measured yet.
- **Held effects** (eec49cc). The passive effects `collect()` would list
  are held back until `thin()` has decided, so a dropped one is neither
  kept, listed nor read from the cart; the 8-pixel limit of the
  bucketing is gone (every translucent effect takes its picture's order
  within its 512-unit bucket). Host, 14 worst ticks: the same drops,
  uploads E2M4 228 -> 198, BB8 220 -> 187, E4M6 244 -> 221, E6M6 201 ->
  180.
- **Effects in one piece** (3785a43, cook `--art effect=rows:1`, the
  campaign's retail packs). A sprite version of more pieces has its height
  alone halved once when that leaves it one piece: 62 effect tiles
  (smoke 2160-2166, explosions), two pieces each before. Host uploads at
  the worst ticks: E2M4 198 -> 160, E4M6 221 -> 151, E6M6 180 -> 140, E1M5
  165 -> 134. Near explosions are slightly softer (half the rows); none is
  gone.
- **Texture loads in the effects' estimate** (5961410). The count model
  leaves out texture loads, and the effect-heavy frames are those with
  many: fitted to its error over 2,401 cart frames of 25 ms or more of the
  E6M9, E2M4, E1M5 and CP05 sessions (play-over at 25 ms), each load over
  63 a frame costs about 112 µs more than the model says (rms 3.6 ms left;
  the effect sprites' own term was 12 µs). `thin()` adds that for the last
  frame's loads; nothing else reads it. Host, 14 worst ticks: items E2M4
  241 -> 190, E1M5 194 -> 158, BB8 220 -> 176, E4M6 203 -> 146, E6M6 223
  -> 179, the largest dropped effect 32 pixels. Its pictures moved beyond
  the dropped effects at E1M5 2770 and E4M5 626 (equal game hashes), and a
  host A/B of one tree with the term switched off shows why: the surfaces'
  reach and the fog are equal on every frame of both sessions (2,771 and
  627 frames); the sprites' reach differs on 46 and 40 frames, because the
  frames that list fewer effects estimate lower. At E1M5 2770 it is 22,000
  with the term and 8,192 without (the far crucifix candles and body are
  drawn with it). The game's sprite pass is then given other sprites, and
  from there the whole frame's shading moves by one 5-bit step on about
  half the pixels (E4M5: equal but for dropped effects through tick 540,
  first moved at 551). With the sprites' reach pinned to the surfaces' in
  both builds, the pictures differ only at the dropped effects (E1M5 2770
  366 pixels, E4M5 600 71, 626 161).
- **Measured** (cart, stock ares at 4 MiB, full 3,000-tick sessions,
  `campaign.py --full-cart`; before: the first effects rule, run c1 of M6
  LateFrames2; after: held effects, effects in one piece and the texture
  loads, 6e656d8 with its window re-annealed, image 719,576 of 720,896 B):

  | Map | Worst ms @tick before | Frames over 50 ms | Worst ms @tick after | Frames over 50 ms | Effects dropped (frames) |
  |---|---|---|---|---|---|
  | E6M9 | 69.3 @2562 | 130 | 64.2 @2562 | 77 | 31,492 (371) |
  | E2M4 | 57.5 @748 | 17 | 48.3 @764 | 0 | 10,712 (110) |
  | E1M5 | 52.1 @2770 | 8 | 45.9 @2777 | 0 | 23,496 (217) |
  | BB8 | 53.2 @2551 | 4 | 43.9 @2550 | 0 | 3,783 (37) |
  | E4M6 | 53.8 @2596 | 6 | 39.7 @2601 | 0 | 7,954 (140) |
  | E6M6 | 54.3 @2598 | 11 | 45.0 @2576 | 0 | 8,491 (135) |
  | CP03 | 53.6 @2635 | 28 | 52.4 @2635 | 13 | 5,676 (164) |
  | CP04 | 46.6 @2348 | 0 | 45.4 @2348 | 0 | 12,556 (221) |
  | E1M4 | 53.2 @2687 | 1 | 47.1 @2687 | 0 | 17,378 (177) |
  | CPSL | 53.9 @2076 | 1 | 48.7 @2076 | 0 | 1,209 (57) |
  | E1M2 | 51.2 @1909 | 1 | 44.3 @1910 | 0 | 3,626 (104) |
  | CP05 | 57.7 @1269 | 33 | 55.1 @1270 | 16 | 547 (97) |
  | CP08 | 54.2 @909 | 3 | 50.5 @909 | 1 | 19,707 (277) |
  | E4M5 | 50.8 @626 | 1 | 48.4 @552 | 0 | 27,470 (499) |

  Ten of the 14 now keep every frame under 50 ms. All are host=cart and
  host=oracle. Host pictures of each worst tick were viewed: no effect near
  the camera is gone, and near explosions are slightly softer (one piece).
  CP03, CP05 and CP08 are wide geometry views within the 22,000 floor
  (CP05 1270: 29 sprites, 1,199 triangles; CP03 2635: 928 triangles,
  no effect dropped there), so they are not the effects' to fix. From
  frame 942 on, E6M9 is drawn under the game's
  black tint at alpha 232-255 (2,562-tick host log: 1,620 frames). Its
  worst frames are black pictures, yet the cart still draws the world
  beneath them: 943 triangles at 2562.
  Single-player, cart, measure.sh, main c7d1f03 with its own anneal and
  pack -> this tree: E1M1 pose 0 26.7 -> 25.0 ms, CP03 600-tick worst
  48.3 -> 47.4 (tick 1), E4M5 600-tick worst 48.3 (tick 590) -> 48.4
  (tick 552).
- **Screen tints** (M6 TintSkip, Main's decision). The tint is blended
  over the finished view, 2D included (section 9). At alpha 255 the blend
  keeps none of the frame beneath it: host and cart give the tint's colour
  and the dither alone. So the view's world is not built at all: no
  governor step, flood, game sprite pass, list or submission. The 2D
  layer is still drawn under the tint, because a message's add time is
  the first frame drawn after it (section 9) and the game's 2D code runs
  there. The governor's state and the held sprites stay as they were
  after the last view that was drawn. At alpha 224 to 254 the world shows
  through at under 13% (`dim`). Such a view is drawn at the reaches'
  floors: surfaces at 22,000 (D21), sprites at 8,192, so the extension
  and its fog are gone. Every effect `thin()` could leave out (at most 32
  pixels) is left out before the effects are listed. The governor widens
  again from the floors once the tint fades. Counted with the other
  dropped effects. The play-over and play-frame lines carry `tint=`.
  E6M9 runs under the game's black tint from tick 946 to the end of its
  3,000-tick session, a cycle of 255, 248, 240 and 232: 546 opaque
  frames and 1,507 dim frames (host log). Host, the whole session at
  m7-int-10 495affd and then with this rule: the state hashes are equal
  on every tick and equal to the game harness. Of 99 pictures (3 before
  the tint, 4 under tints below 224, 33 opaque, 59 dim), every one but
  the dim ones is byte-equal. 31 of the dim ones differ, each pixel by one
  5-bit step (two or three at alpha 240 and 232), all within 3% of black.
  The differences are distant effects and whole areas shaded one step
  apart. The largest is tick 2837 (47,824 pixels, equal counts but for
  20 -> 22 polygons). This looks like the sprites' reach effect described
  under texture loads above: the game's sprite pass gets other sprites.
  vanished stays 0. Effects dropped over the session go from 31,494 to
  38,897. Over all dim frames, items fall 15%, polygons 11% and loads 6%.
  Cart, the same session (`campaign.py --ares --full-cart`): host=cart and
  host=oracle pass in every run. The rule adds 160 B to
  `b64_render_frame` and 64 B to `collect()`, which moves every later
  function in the render window. Before the tint starts, that move alone
  makes the frames 2-5% slower. The before build is therefore this tree
  with its two tests reading `tint_b` (0 under a black tint), linked
  exactly as this tree is (equal maps; its host counts, hashes and 99
  pictures equal m7-int-10's). Before: 65.7 ms worst at tick 2562
  (opaque), 93 frames over 50 ms (28 opaque, 65 dim). After: 61.5 ms at
  2558, 67 frames over 50 ms, all dim. For comparison, m7-int-10 with its
  own anneal: 62.4 ms at 2562, 52 frames over 50 ms (17 opaque, 35 dim).
  The window needs a re-anneal. The dim frames over 50 ms have the same
  counts as before, within a few items. The governor already held those
  frames at both floors with every effect of at most 32 pixels dropped
  (2558: 245 items, 443 polygons, 171 loads, 210 effects dropped).
  Making them cheaper needs a cut below those floors.
