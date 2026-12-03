# Build API: inventory of what the game uses

Status: revision 1 (ApiWorld, dirty side, 2026-11-18). This is the index of
the Build API specification. Behaviour is specified in:

| File | Subject |
|---|---|
| `build-world.md` | coordinates, the sector/wall/sprite tables, wall loops, slopes, limits, global state, clocks |
| `build-sprites.md` | sprite storage and the per-sector and per-status lists |
| `build-math.md` | sine table, `getangle`, `ksqrt`, scale and divide helpers, random generators, `rotatepoint`, CRC, `fix16` |
| `build-tiles.md` | tile sizes, `picanm`, animation, `picsiz`, `gotpic`, texel access, run-time tiles |
| `build-collision.md` (sibling) | sector queries and collision: `inside`, `updatesector`, slope functions, `clipmove`, `pushmove`, `getzrange`, `hitscan`, `cansee` and the rest |
| `build-render.md` (sibling) | drawing: the 3D view, sprites handed to the renderer, tile blits, palettes |

## 1. Method

The inventory is produced by a script, not by reading
(`notes/ApiWorld/inv.py` in the vault, libclang; classification by
`classify.py`). `[static]` applies to everything in this file.

- Source: NBlood at 497385d, directory `source/blood/src`, each `.cpp`
  parsed as its own translation unit with the options the oracle is built
  with: the generic C paths (`NOASM`), **without** the modern extensions
  (`NOONE_EXTENSIONS` undefined), without the hardware renderers, without
  network code. All 65 translation units parse without error.
- A symbol is counted when a game file names it and its definition or
  declaration is outside `source/blood`: functions, variables, types,
  struct fields, enum constants and macros of the engine headers, the
  input and sound libraries, and the C library. A use is attributed to
  the file in which the name is written, headers included.
- Names that appear only inside another header's macro are listed with
  "reached only through a macro".
- **Excluded game files** (not ported; their uses are not counted): menus
  `gamemenu.cpp/.h`, `menu.cpp/.h`, `gui.cpp/.h`; network
  `network.cpp/.h`; editor `mapedit.cpp`, `m32common.cpp`, `m32def.cpp/.h`,
  `m32exec.cpp`, `m32structures.cpp`, `m32vars.cpp`, `mapster32.h`;
  console `osdcmd.cpp`, `osdcmds.h`; modern extensions `nnexts.cpp/.h`,
  `nnextsif.cpp/.h`, `nnextstr.cpp/.h`, `nnextcitem.cpp/.h`,
  `nnextslaser.cpp/.h`, `nnextcdud.cpp/.h`, `aicdud.cpp/.h`,
  `aipatrol.cpp/.h`; host start-up `startgtk.game.cpp`,
  `startosx.game.mm`, `startwin.game.cpp/.h`, `winbits.cpp`,
  `getopt.cpp/.h`. 41 files.
- The remaining files are split in two groups, and every row gives the
  number of files of each group that use the symbol:
  - **sim** (simulation, ported with its logic unchanged): `actor`, `ai`
    and the 20 `ai*` enemy files, `callback`, `db`, `dude`, `eventq`, `fx`,
    `gameutil`, `gib`, `globals`, `levels`, `player`, `qav`, `seq`,
    `sectorfx`, `trig`, `triggers`, `warp`, `weapon`, `misc`, `iob`, and the
    headers `common_game.h`, `gamedefs.h`, `macros.h`, `pqueue.h`;
  - **shell** (view, front end, resources, sound, input, save; ported
    against `eng.h` with a different shape): everything else, including
    `blood.cpp`, `view.cpp`, `screen.cpp`, `mirrors.cpp`, `map2d.cpp`,
    `loadsave.cpp`, `sound.cpp`, `sfx.cpp`, `controls.cpp`, `config.cpp`,
    `credits.cpp`, `demo.cpp`, `tile.cpp`, `resource.cpp`, `replace.cpp`.

Dispositions:

| Code | Meaning |
|---|---|
| `W` | **engine/world**: part of `include/b64/build.h`, implemented in `engine/world` (or as an inline in the header), must behave exactly as specified because simulation results depend on it |
| `S` | **engine service**: the need is real but the shape changes; it maps to a service of `eng.h` (drawing, sound, input, resources, log, tiles) |
| `N` | **not needed**: editor, network, console, host windowing, renderer-specific extensions, definition files |
| `C` | **C library / language**: C library calls, their aliases, and C++ constructs that disappear in C99. Not an engine interface; listed so the count is complete |

Limits of the inventory:

- It lists what the compiled configuration uses. Code inside inactive
  preprocessor branches (other platforms, the hardware renderers, the
  extensions) is not seen.
- It does not list the game's **own** symbols, even where they stand in
  for engine concepts: the game's sprite list functions, its 30-bit trig
  table and rounding multiplies, its distance approximation, its second
  random generator, its sprite extent helper, its wrappers around
  `clipmove`/`getzrange`/`hitscan`. They are game code and are ported with
  the game; the engine-facing part of each is specified in the files
  above.
- It does not list engine internals the game never names (for example
  `neartag`, `dragpoint`, `krand`, `rotatepoint`, `insertsprite`,
  `deletesprite`, `changespritesect`, `changespritestat`: Blood does not
  call these by name; the last four are reached through the hooks of
  `build-sprites.md` section 2).

## 2. Totals

871 symbols.

| Category | `W` engine/world | `S` engine service | `N` not needed | `C` C library / language | Total |
|---|---:|---:|---:|---:|---:|
| world tables | 95 | 0 | 25 | 0 | 120 |
| sprite lists | 8 | 0 | 5 | 0 | 13 |
| sector queries | 10 | 0 | 1 | 0 | 11 |
| collision | 14 | 0 | 0 | 0 | 14 |
| math | 46 | 0 | 0 | 3 | 49 |
| tiles | 17 | 11 | 16 | 0 | 44 |
| palette | 0 | 15 | 13 | 0 | 28 |
| drawing | 1 | 55 | 46 | 0 | 102 |
| 2D | 4 | 7 | 1 | 0 | 12 |
| input | 0 | 25 | 86 | 0 | 111 |
| timing | 3 | 4 | 3 | 1 | 11 |
| file/resource | 0 | 6 | 74 | 1 | 81 |
| sound | 0 | 22 | 6 | 0 | 28 |
| misc | 4 | 11 | 27 | 205 | 247 |
| **total** | **202** | **156** | **303** | **210** | **871** |

By kind: enumconst 53, field 142, function 356, macro 138, method 10, type 49, variable 123.

## 3. The `engine/world` interface in one place

Signatures with parameter names, as the game code calls them. The types
are those of `build-world.md`. Purpose in one line; behaviour in the file
named.

Sprite lists (`build-sprites.md`):

| Signature | Purpose |
|---|---|
| `void initspritelists(void);` | empty every list and put all sprites on the free list |
| `int32_t insertsprite(int16_t sectnum, int16_t statnum);` | take a free sprite and put it in a sector and a status list; -1 when none is free |
| `int32_t deletesprite(int16_t spritenum);` | return a sprite to the free list |
| `int32_t changespritesect(int16_t spritenum, int16_t newsectnum);` | move a sprite to another sector list |
| `int32_t changespritestat(int16_t spritenum, int16_t newstatnum);` | move a sprite to another status list |
| `int32_t setsprite(int16_t spritenum, const vec3_t *newpos);` | set a sprite's position and update its sector list |

Sector queries (`build-collision.md`, except where another file is named):

| Signature | Purpose |
|---|---|
| `int32_t inside(int32_t x, int32_t y, int16_t sectnum);` | is the point inside the sector's outline |
| `void updatesector(int32_t x, int32_t y, int16_t *sectnum);` | find the sector containing a point, starting from a hint; -1 when none |
| `int32_t getceilzofslope(int16_t sectnum, int32_t x, int32_t y);` | ceiling height at a point (`build-world.md#slopes`) |
| `int32_t getflorzofslope(int16_t sectnum, int32_t x, int32_t y);` | floor height at a point |
| `void getzsofslope(int16_t sectnum, int32_t x, int32_t y, int32_t *ceilz, int32_t *florz);` | both heights |
| `void alignceilslope(int16_t sectnum, int32_t x, int32_t y, int32_t z);` | set the ceiling slope so that the plane passes through a point |
| `void alignflorslope(int16_t sectnum, int32_t x, int32_t y, int32_t z);` | the same for the floor |
| `int32_t sectorofwall(int16_t wallnum);` | sector that owns a wall (`build-world.md#sectorofwall`) |
| `int32_t lastwall(int16_t point);` | previous wall of the loop (`build-world.md#lastwall`) |
| `int32_t getwalldist(vec2_t in, int wallnum);` | distance from a point to a wall |

Collision (`build-collision.md`). The game uses the original argument
lists of the three movement functions, which the port offers under an
`_old` suffix; `build.h` should offer them under the plain names and the
game port drops the suffix.

| Signature | Purpose |
|---|---|
| `int32_t clipmove_old(int32_t *x, int32_t *y, int32_t *z, int16_t *sectnum, int32_t xvect, int32_t yvect, int32_t walldist, int32_t ceildist, int32_t flordist, uint32_t cliptype);` | move a body through the world, sliding along what it hits; returns what it hit |
| `int32_t pushmove_old(int32_t *x, int32_t *y, int32_t *z, int16_t *sectnum, int32_t walldist, int32_t ceildist, int32_t flordist, uint32_t cliptype);` | push a body out of walls it overlaps |
| `void getzrange_old(int32_t x, int32_t y, int32_t z, int16_t sectnum, int32_t *ceilz, int32_t *ceilhit, int32_t *florz, int32_t *florhit, int32_t walldist, uint32_t cliptype);` | highest and lowest z reachable in a body's footprint, and what bounds them |
| `int32_t hitscan(const vec3_t *sv, int16_t sectnum, int32_t vx, int32_t vy, int32_t vz, hitdata_t *hitinfo, uint32_t cliptype);` | first thing hit by a ray |
| `int32_t cansee(int32_t x1, int32_t y1, int32_t z1, int16_t sect1, int32_t x2, int32_t y2, int32_t z2, int16_t sect2);` | line of sight between two points. The port's declaration has a ninth, defaulted parameter that the game never passes |
| `hitscangoal` (`vec2_t`), `clipmoveboxtracenum` (`int32_t`), `CLIPMASK0` = 0x00010001, `CLIPMASK1` = 0x01000040 | inputs of the above |

Math (`build-math.md`): `sintable`, `getangle`, `ksqrt`, `mulscaleN` (N =
2, 3, 8, 10, 14, 15, 16, 24, 28, 30), `dmulscaleN` (4, 16, 30, 32),
`tmulscale16`, `divscaleN` (8, 10, 12, 16), `scale`, `roundscale`,
`tabledivide32`, `tabledivide64`, `klabs`, `ksgn`, `wrand`, `wsrand`,
`randomseed`, `Bcrc32`, the `fix16` helpers.

Tiles (`build-tiles.md`): `tilesiz`, `picanm`, `picsiz`, `gotpic`, the
animation rule, and the texel query of its section 5.

World tables and globals (`build-world.md`): `sector`, `wall`, `sprite`
and their field names including Blood's aliases (`type`, `flags`, `index`,
`inittype`), `numsectors`, `numwalls`, `Numsprites`, the six list arrays,
`show2dsector`, `show2dwall`, `show2dsprite`, `automapping`, `gotsector`,
`totalclock`, the player chain (`connecthead`, `connectpoint2`,
`myconnectindex`, `numplayers`).

## 4. C++ shapes that need a decision in `build.h`

The game code is C++; the port to C99 is mechanical only if the header
makes these choices once. `[static]`

| Shape in the source | Where | What C99 needs |
|---|---|---|
| anonymous unions overlaying `x, y, z` with `xyz`/`xy`, and field aliases (`lotag`/`type`, `hitag`/`flags`, `xvel`/`index`, `zvel`/`inittype`) | the three record types | named unions or alias macros; `build-world.md` Types |
| a clock class with operators | `totalclock`, the game's own clocks | `int32_t` |
| defaulted and overloaded parameters | `cansee`, `getwalldist`, the tile blits | one plain signature each |
| function templates | `clamp`, `min`, `max`, `ARRAY_SIZE` | inline functions or macros |
| function-pointer hooks the game installs at start-up | the sprite list functions, the animation rule, the shade-table row rule, palette and voxel loading, map loading | engine-side rules selected at start-up (`build-sprites.md` section 2, `build-tiles.md#animateoffs`); the rest not needed |
| `_old` wrappers | `clipmove_old`, `pushmove_old`, `getzrange_old` | plain names |
| struct returned by value, reference parameters | tile size query, video decoder | not needed |

## 5. Top risks for a clean implementation

1. **Sprite lists are Blood's, not Build's.** New and moved sprites go to
   the tail, the head's `prev` is the tail, a move to the same list
   reorders, freed indices are reused first-in first-out, and
   `deletesprite` returns the index. Any stock-Build assumption changes
   actor and collision order and with it every trace. (`build-sprites.md`)
2. **The math is table arithmetic, not mathematics.** `ksqrt` differs
   from the true root for a large share of arguments and `getangle` has
   161 steps per octant and returns 1, not 0 or 2047, just off an axis.
   Slope heights depend on `ksqrt`. `mulscale` floors and `divscale`/
   `scale` truncate, and all of them keep the low 32 bits on overflow.
   (`build-math.md`, `build-world.md#slopes`)
3. **The simulation reads tile pixels.** A bullet passes through the
   transparent texels of face sprites and masked walls. That needs a
   transparency mask that is always resident and comes from the source
   pixels, which the tile cache design does not provide.
   (`build-tiles.md` section 5)
4. **Three sources of non-determinism against the oracle.** The
   simulation reads the real-time `totalclock` (sector light waves,
   looping weapon animations); the state of `wrand` is not saved by the
   game; one statement of the player code uses single-precision `tan`.
   build64 has to define all three deterministically, and the oracle's
   trace exporter has to pin `totalclock` to the tick clock or the
   affected fields have to be excluded from trace comparison.
   (`build-world.md#clocks`, `build-math.md#wrand`, `build-math.md#fix16`)
5. **Map data is not clean.** The first wall of a sector (the slope
   hinge) can be on a hole; loops are not always stored in index order;
   there are a two-wall sector, zero-area loops, one one-way neighbour
   link, sprites outside their sectors, unnormalised angles, zero
   repeats. The cook's triangulation and every query must survive them.
   (`build-world.md`, Wall loops)
6. **The game writes the world tables directly.** It moves wall points
   without calling an engine function, changes `cstat` bits, heights,
   slopes and tile numbers, and clears whole tables. Cooked render aids
   that depend on wall positions (triangulation, bounds, adjacency)
   cannot be assumed valid after a tick; the engine has no write hook.
   (`build-world.md`, wall)
7. **Compile-time maxima are baked into the game.** Static game arrays
   are dimensioned by the table maxima and by its own extension pools
   (16,384 / 16,384 / 4,096 records in the oracle); object indices are
   packed in 14 bits. Sizing from the map pack (448 KiB map pool) means
   re-dimensioning every such array, and the sprite pool size changes
   which index a new sprite gets. (`build-world.md#limits`)
8. **One compatibility mode, one game mode.** These specs describe the
   engine mode Blood selects; slopes differ in the port's default mode,
   and so do functions of `build-collision.md`. Separately, the game has
   an original-behaviour switch tested in many simulation files (it also
   sets the sprite pool to 4096); oracle and port must agree on it once.
9. **View state leaks into game state.** `gotpic`, `gotsector` and the
   `show2d` arrays are written by the renderer, read by game code and
   saved. A renderer that draws a different set of sectors than the
   original changes them; they must stay out of the state hash.
   (`build-tiles.md#gotpic`, `build-world.md#globals`)

## 6. Inventory by category

`sim` and `shell` are the numbers of game files of each group that name
the symbol. Types are as the port declares them (C++ spellings kept).

### world tables

| Symbol | Kind and type | sim | shell | Disp. | Notes |
|---|---|---:|---:|---|---|
| `bitmap_size` | macro(N) | 7 | 3 | W | build-world.md#globals |
| `CSTAT_SPRITE_ALIGNMENT` | enum constant = 48 | 1 | 1 | W | build-world.md#sprite |
| `CSTAT_SPRITE_ALIGNMENT_FACING` | enum constant = 0 | 1 | 0 | W | build-world.md#sprite |
| `CSTAT_SPRITE_ALIGNMENT_FLOOR` | enum constant = 32 | 0 | 1 | W | build-world.md#sprite |
| `CSTAT_SPRITE_BLOCK` | enum constant = 1 | 4 | 1 | W | build-world.md#sprite |
| `CSTAT_SPRITE_BLOCK_HITSCAN` | enum constant = 256 | 4 | 0 | W | build-world.md#sprite |
| `CSTAT_SPRITE_INVISIBLE` | enum constant = 32768 | 4 | 2 | W | build-world.md#sprite |
| `CSTAT_SPRITE_RESERVED3` | enum constant = 4096 | 1 | 0 | W | build-world.md#sprite |
| `CSTAT_SPRITE_TRANSLUCENT` | enum constant = 2 | 1 | 2 | W | build-world.md#sprite |
| `CSTAT_SPRITE_TRANSLUCENT_INVERT` | enum constant = 512 | 1 | 2 | W | build-world.md#sprite |
| `CSTAT_SPRITE_YFLIP` | enum constant = 8 | 2 | 0 | W | build-world.md#sprite |
| `CSTAT_WALL_1WAY` | enum constant = 32 | 0 | 1 | W | build-world.md#wall |
| `CSTAT_WALL_BLOCK` | enum constant = 1 | 1 | 0 | W | build-world.md#wall |
| `CSTAT_WALL_BLOCK_HITSCAN` | enum constant = 64 | 1 | 0 | W | build-world.md#wall |
| `CSTAT_WALL_TRANS_FLIP` | enum constant = 512 | 1 | 0 | W | build-world.md#wall |
| `CSTAT_WALL_TRANSLUCENT` | enum constant = 128 | 1 | 0 | W | build-world.md#wall |
| `numsectors` | variable `int16_t` | 7 | 5 | W | build-world.md#globals |
| `Numsprites` | variable `int32_t` | 1 | 0 | W | build-world.md#globals |
| `numwalls` | variable `int16_t` | 4 | 3 | W | build-world.md#globals |
| `sector` | variable `sectortype *` | 16 | 7 | W | build-world.md#sector |
| `sectortype` | type `sectortypev7` | 7 | 2 | W | build-world.md#sector |
| `sectortype::ceilingpal` | field `uint8_t` | 2 | 0 | W | build-world.md#sector |
| `sectortype::ceilingpicnum` | field `int16_t` | 3 | 5 | W | build-world.md#sector |
| `sectortype::ceilingshade` | field `int8_t` | 2 | 1 | W | build-world.md#sector |
| `sectortype::ceilingstat` | field `uint16_t` | 4 | 4 | W | build-world.md#sector |
| `sectortype::ceilingxpanning` | field `uint8_t` | 1 | 1 | W | build-world.md#sector |
| `sectortype::ceilingypanning` | field `uint8_t` | 1 | 1 | W | build-world.md#sector |
| `sectortype::ceilingz` | field `int32_t` | 5 | 4 | W | build-world.md#sector |
| `sectortype::extra` | field `int16_t` | 12 | 2 | W | build-world.md#sector |
| `sectortype::floorheinum` | field `int16_t` | 1 | 1 | W | build-world.md#sector |
| `sectortype::floorpal` | field `uint8_t` | 2 | 1 | W | build-world.md#sector |
| `sectortype::floorpicnum` | field `int16_t` | 3 | 4 | W | build-world.md#sector |
| `sectortype::floorshade` | field `int8_t` | 2 | 1 | W | build-world.md#sector |
| `sectortype::floorstat` | field `uint16_t` | 4 | 2 | W | build-world.md#sector |
| `sectortype::floorxpanning` | field `uint8_t` | 1 | 1 | W | build-world.md#sector |
| `sectortype::floorypanning` | field `uint8_t` | 1 | 1 | W | build-world.md#sector |
| `sectortype::floorz` | field `int32_t` | 6 | 4 | W | build-world.md#sector |
| `sectortype::fogpal` | field `uint8_t` | 1 | 0 | W | build-world.md#sector |
| `sectortype::type` | field `int16_t` | 4 | 1 | W | build-world.md#sector |
| `sectortype::wallnum` | field `int16_t` | 3 | 2 | W | build-world.md#sector |
| `sectortype::wallptr` | field `int16_t` | 4 | 3 | W | build-world.md#sector |
| `sprite` | variable `spritetype *` | 33 | 8 | W | build-world.md#sprite |
| `spritetype` | type `spritetypev7` | 42 | 11 | W | build-world.md#sprite |
| `spritetype::ang` | field `int16_t` | 28 | 5 | W | build-world.md#sprite |
| `spritetype::blend` | field `uint8_t` | 1 | 0 | W | build-world.md#sprite |
| `spritetype::clipdist` | field `uint8_t` | 8 | 2 | W | build-world.md#sprite |
| `spritetype::cstat` | field `uint16_t` | 12 | 3 | W | build-world.md#sprite |
| `spritetype::extra` | field `int16_t` | 29 | 5 | W | build-world.md#sprite |
| `spritetype::flags` | field `int16_t` | 19 | 1 | W | build-world.md#sprite |
| `spritetype::hitag` | field `int16_t` | 0 | 1 | W | build-world.md#sprite |
| `spritetype::index` | field `int16_t` | 21 | 3 | W | build-world.md#sprite |
| `spritetype::inittype` | field `int16_t` | 5 | 0 | W | build-world.md#sprite |
| `spritetype::owner` | field `int16_t` | 10 | 3 | W | build-world.md#sprite |
| `spritetype::pal` | field `uint8_t` | 5 | 2 | W | build-world.md#sprite |
| `spritetype::picnum` | field `int16_t` | 6 | 4 | W | build-world.md#sprite |
| `spritetype::sectnum` | field `int16_t` | 30 | 3 | W | build-world.md#sprite |
| `spritetype::shade` | field `int8_t` | 5 | 2 | W | build-world.md#sprite |
| `spritetype::statnum` | field `int16_t` | 14 | 5 | W | build-world.md#sprite |
| `spritetype::type` | field `int16_t` | 29 | 4 | W | build-world.md#sprite |
| `spritetype::x` | field `int32_t` | 29 | 6 | W | build-world.md#sprite |
| `spritetype::xoffset` | field `int8_t` | 1 | 1 | W | build-world.md#sprite |
| `spritetype::xrepeat` | field `uint8_t` | 6 | 1 | W | build-world.md#sprite |
| `spritetype::xyz` | field `vec3_t` | 4 | 0 | W | build-world.md#sprite |
| `spritetype::y` | field `int32_t` | 29 | 6 | W | build-world.md#sprite |
| `spritetype::yoffset` | field `int8_t` | 0 | 1 | W | build-world.md#sprite |
| `spritetype::yrepeat` | field `uint8_t` | 28 | 2 | W | build-world.md#sprite |
| `spritetype::z` | field `int32_t` | 29 | 5 | W | build-world.md#sprite |
| `vec2_t::x` | field `short` | 4 | 7 | W | build-world.md#types |
| `vec2_t::y` | field `short` | 4 | 8 | W | build-world.md#types |
| `vec2_16_t` | type `struct vec2<int16_t>` | 0 | 1 | W | build-world.md#types |
| `vec2_t` | type `struct vec2<int32_t>` | 1 | 3 | W | build-world.md#types |
| `vec3_t::x` | field `int` | 4 | 3 | W | build-world.md#types |
| `vec3_t::y` | field `int` | 4 | 3 | W | build-world.md#types |
| `vec3_t::z` | field `int` | 5 | 3 | W | build-world.md#types |
| `vec3_t` | type `struct vec3<int32_t>` | 8 | 4 | W | build-world.md#types |
| `wall` | variable `walltype *` | 10 | 6 | W | build-world.md#wall |
| `walltype` | type `walltypev7` | 7 | 4 | W | build-world.md#wall |
| `walltype::cstat` | field `uint16_t` | 4 | 2 | W | build-world.md#wall |
| `walltype::extra` | field `int16_t` | 7 | 2 | W | build-world.md#wall |
| `walltype::hitag` | field `int16_t` | 0 | 1 | W | build-world.md#wall |
| `walltype::nextsector` | field `int16_t` | 6 | 3 | W | build-world.md#wall |
| `walltype::nextwall` | field `int16_t` | 3 | 2 | W | build-world.md#wall |
| `walltype::overpicnum` | field `int16_t` | 3 | 2 | W | build-world.md#wall |
| `walltype::pal` | field `uint8_t` | 3 | 1 | W | build-world.md#wall |
| `walltype::picnum` | field `int16_t` | 3 | 4 | W | build-world.md#wall |
| `walltype::point2` | field `int16_t` | 4 | 2 | W | build-world.md#wall |
| `walltype::shade` | field `int8_t` | 1 | 1 | W | build-world.md#wall |
| `walltype::type` | field `int16_t` | 2 | 1 | W | build-world.md#wall |
| `walltype::x` | field `int32_t` | 4 | 3 | W | build-world.md#wall |
| `walltype::xpanning` | field `uint8_t` | 2 | 1 | W | build-world.md#wall |
| `walltype::xrepeat` | field `uint8_t` | 1 | 0 | W | build-world.md#wall |
| `walltype::xy` | field `vec2_t` | 0 | 1 | W | build-world.md#wall |
| `walltype::y` | field `int32_t` | 4 | 3 | W | build-world.md#wall |
| `walltype::ypanning` | field `uint8_t` | 2 | 1 | W | build-world.md#wall |
| `walltype::yrepeat` | field `uint8_t` | 1 | 0 | W | build-world.md#wall |
| `artheader_t::tileend` | field `int32_t` | 0 | 1 | N | extension record |
| `artheader_t::tilestart` | field `int32_t` | 0 | 1 | N | extension record |
| `compare_usermaphacks` | function `int compare_usermaphacks(const void *, const void *)` | 0 | 1 | N | map hacks |
| `engineLoadMHK` | function `int32_t engineLoadMHK(const char *)` | 0 | 1 | N | map hacks |
| `g_loadedMapHack` | variable `usermaphack_t` | 1 | 1 | N | map-hack record for renderer extensions |
| `g_loadedMapVersion` | variable `int32_t` | 1 | 0 | N | set to 7 after load; never read by the game |
| `loadboard_replace` | variable `int32_t (*)(const char *, char, vec3_t *, int16_t *, int16_t *)` | 0 | 1 | N | hook; the map pack loader replaces map loading |
| `num_usermaphacks` | variable `int32_t` | 0 | 1 | N | map hacks |
| `numyaxbunches` | variable `int32_t` | 0 | 1 | N | extension; saved as 0 |
| `rottile_t::owner` | field `int16_t` | 0 | 1 | N | extension record |
| `saveboard_replace` | variable `int32_t (*)(const char *, const vec3_t *, int16_t, int16_t)` | 0 | 1 | N | hook; editor |
| `SPREXT_NOTMD` | macro = `1` | 0 | 1 | N | model flag |
| `spriteext` | variable `spriteext_t *` | 1 | 2 | N | renderer extension record; the game only clears and saves it |
| `spriteext_t` | type `struct spriteext_t` | 1 | 0 | N | renderer extension record |
| `spriteext_t::flags` | field `uint16_t` | 0 | 1 | N | extension record |
| `usermaphack_t` | type `struct usermaphack_t` | 0 | 1 | N | map hacks |
| `usermaphack_t::md4` | field `uint8_t[16]` | 1 | 0 | N | extension record |
| `usermaphack_t::mhkfile` | field `char *` | 0 | 1 | N | extension record |
| `usermaphacks` | variable `usermaphack_t *` | 0 | 1 | N | map hacks |
| `YAX_CEILING` | macro = `0` | 1 | 0 | N | extension |
| `YAX_ENABLE` | macro | 2 | 1 | N | sector-over-sector extension; not in Blood 1.21 maps |
| `YAX_FLOOR` | macro = `1` | 1 | 0 | N | extension |
| `yax_getnextwall` | function `int16_t yax_getnextwall(int16_t, int16_t)` | 1 | 0 | N | extension |
| `yax_update` | function `void yax_update(int32_t)` | 1 | 1 | N | extension |
| `yax_updategrays` | function `void yax_updategrays(int32_t)` | 1 | 0 | N | extension |

### sprite lists

| Symbol | Kind and type | sim | shell | Disp. | Notes |
|---|---|---:|---:|---|---|
| `headspritesect` | variable `int16_t[4097]` | 5 | 3 | W | build-sprites.md |
| `headspritestat` | variable `int16_t[1025]` | 14 | 4 | W | build-sprites.md |
| `initspritelists` | function `void initspritelists()` | 1 | 0 | W | build-sprites.md#initspritelists |
| `nextspritesect` | variable `int16_t[16384]` | 4 | 3 | W | build-sprites.md |
| `nextspritestat` | variable `int16_t[16384]` | 14 | 4 | W | build-sprites.md |
| `prevspritesect` | variable `int16_t[16384]` | 1 | 1 | W | build-sprites.md |
| `prevspritestat` | variable `int16_t[16384]` | 1 | 1 | W | build-sprites.md |
| `setsprite` | function `int32_t setsprite(int16_t, const vec3_t *)` | 1 | 0 | W | build-sprites.md#setsprite |
| `changespritesect_replace` | variable `int32_t (*)(int16_t, int16_t)` | 0 | 1 | N | hook; see build-sprites.md section 2 |
| `changespritestat_replace` | variable `int32_t (*)(int16_t, int16_t)` | 0 | 1 | N | hook; see build-sprites.md section 2 |
| `deletesprite_replace` | variable `int32_t (*)(int16_t)` | 0 | 1 | N | hook; see build-sprites.md section 2 |
| `initspritelists_replace` | variable `void (*)()` | 0 | 1 | N | hook; see build-sprites.md section 2 |
| `insertsprite_replace` | variable `int32_t (*)(int16_t, int16_t)` | 0 | 1 | N | hook; see build-sprites.md section 2 |

### sector queries

| Symbol | Kind and type | sim | shell | Disp. | Notes |
|---|---|---:|---:|---|---|
| `alignceilslope` | function `void alignceilslope(int16_t, int32_t, int32_t, int32_t)` | 1 | 0 | W | build-collision.md |
| `alignflorslope` | function `void alignflorslope(int16_t, int32_t, int32_t, int32_t)` | 1 | 0 | W | build-collision.md |
| `getceilzofslope` | function `int32_t getceilzofslope(int16_t, int32_t, int32_t)` | 5 | 1 | W | build-collision.md; formula in build-world.md#slopes |
| `getflorzofslope` | function `int32_t getflorzofslope(int16_t, int32_t, int32_t)` | 12 | 2 | W | build-collision.md; formula in build-world.md#slopes |
| `getwalldist` | function `int32_t getwalldist(const vec2_t, const int)` | 1 | 0 | W | build-collision.md |
| `getzsofslope` | function `void getzsofslope(int16_t, int32_t, int32_t, int32_t *, int32_t *)` | 4 | 2 | W | build-collision.md; formula in build-world.md#slopes |
| `inside` | function `int32_t inside(int32_t, int32_t, int16_t)` | 1 | 1 | W | build-collision.md |
| `lastwall` | function `int32_t lastwall(int16_t)` | 1 | 0 | W | build-world.md#lastwall |
| `sectorofwall` | function `int32_t sectorofwall(int16_t)` | 1 | 1 | W | build-world.md#sectorofwall |
| `updatesector` | function `void updatesector(const int32_t, const int32_t, int16_t *const)` | 3 | 1 | W | build-collision.md |
| `calc_sector_reachability` | function `void calc_sector_reachability()` | 1 | 1 | N | builds the port's lookup caches after a map load; the cook does this |

### collision

| Symbol | Kind and type | sim | shell | Disp. | Notes |
|---|---|---:|---:|---|---|
| `cansee` | function `int32_t cansee(int32_t, int32_t, int32_t, int16_t, int32_t, int32_t, int32_t, int16_t, int32_t)` | 24 | 0 | W | build-collision.md |
| `CLIPMASK0` | macro = `(((1L)<<16)+1L)` | 4 | 2 | W | value 0x00010001; build-collision.md |
| `CLIPMASK1` | macro = `(((256L)<<16)+64L)` | 11 | 1 | W | value 0x01000040; build-collision.md |
| `clipmove_old` | function `int32_t clipmove_old(int32_t *, int32_t *, int32_t *, int16_t *, int32_t, int32_t, int32_t, int32_t, int32_t, uint32_t)` | 1 | 0 | W | build-collision.md (clipmove with the original argument list) |
| `clipmoveboxtracenum` | variable `int32_t` | 1 | 0 | W | build-collision.md |
| `getzrange_old` | function `void getzrange_old(int32_t, int32_t, int32_t, int16_t, int32_t *, int32_t *, int32_t *, int32_t *, int32_t, uint32_t)` | 1 | 0 | W | build-collision.md (getzrange with the original argument list) |
| `hitdata_t` | type `struct hitdata_t` | 1 | 1 | W | build-collision.md |
| `hitdata_t::sect` | field `int16_t` | 1 | 1 | W | build-collision.md |
| `hitdata_t::sprite` | field `int16_t` | 1 | 0 | W | build-collision.md |
| `hitdata_t::wall` | field `int16_t` | 1 | 0 | W | build-collision.md |
| `hitdata_t::xyz` | field `vec3_t` | 1 | 1 | W | build-collision.md |
| `hitscan` | function `int32_t hitscan(const vec3_t *, int16_t, int32_t, int32_t, int32_t, hitdata_t *, uint32_t)` | 1 | 1 | W | build-collision.md |
| `hitscangoal` | variable `vec2_t` | 1 | 1 | W | build-collision.md |
| `pushmove_old` | function `int32_t pushmove_old(int32_t *, int32_t *, int32_t *, int16_t *, int32_t, int32_t, int32_t, uint32_t)` | 2 | 1 | W | build-collision.md (pushmove with the original argument list) |

### math

| Symbol | Kind and type | sim | shell | Disp. | Notes |
|---|---|---:|---:|---|---|
| `Bcrc32` | function `uint32_t Bcrc32(const void *, int, uint32_t)` | 2 | 3 | W | build-math.md#bcrc32 |
| `divscale10` | function `int32_t divscale10(int32_t, int32_t)` | 10 | 0 | W | build-math.md |
| `divscale12` | function `int32_t divscale12(int32_t, int32_t)` | 6 | 0 | W | build-math.md |
| `divscale16` | function `int32_t divscale16(int32_t, int32_t)` | 5 | 3 | W | build-math.md |
| `divscale8` | function `int32_t divscale8(int32_t, int32_t)` | 2 | 0 | W | build-math.md |
| `dmulscale16` | function `int32_t dmulscale16(int32_t, int32_t, int32_t, int32_t)` | 1 | 1 | W | build-math.md |
| `dmulscale30` | function `int32_t dmulscale30(int32_t, int32_t, int32_t, int32_t)` | 8 | 0 | W | build-math.md |
| `dmulscale32` | function `int32_t dmulscale32(int32_t, int32_t, int32_t, int32_t)` | 0 | 1 | W | build-math.md |
| `dmulscale4` | function `int32_t dmulscale4(int32_t, int32_t, int32_t, int32_t)` | 1 | 0 | W | build-math.md |
| `F16` | macro(x) | 1 | 2 | W | build-math.md#fix16 |
| `fix16_clamp` | function `fix16_t fix16_clamp(const fix16_t, const fix16_t, const fix16_t)` | 1 | 2 | W | build-math.md#fix16 |
| `fix16_from_float` | function `fix16_t fix16_from_float(float)` | 1 | 2 | W | build-math.md#fix16 |
| `fix16_from_int` | function `fix16_t fix16_from_int(int)` | 2 | 3 | W | build-math.md#fix16 |
| `fix16_max` | function `fix16_t fix16_max(const fix16_t, const fix16_t)` | 1 | 2 | W | build-math.md#fix16 |
| `fix16_min` | function `fix16_t fix16_min(const fix16_t, const fix16_t)` | 1 | 2 | W | build-math.md#fix16 |
| `fix16_one` | variable `const fix16_t` | 0 | 3 | W | build-math.md#fix16 |
| `fix16_sadd` | function `fix16_t fix16_sadd(fix16_t, fix16_t)` | 0 | 1 | W | build-math.md#fix16 |
| `fix16_sdiv` | function `fix16_t fix16_sdiv(fix16_t, fix16_t)` | 0 | 1 | W | build-math.md#fix16 |
| `fix16_ssub` | function `fix16_t fix16_ssub(fix16_t, fix16_t)` | 0 | 1 | W | build-math.md#fix16 |
| `fix16_t` | type `int32_t` | 2 | 7 | W | build-math.md#fix16 |
| `fix16_to_float` | function `float fix16_to_float(fix16_t)` | 1 | 1 | W | build-math.md#fix16 |
| `fix16_to_int` | function `int fix16_to_int(fix16_t)` | 1 | 3 | W | build-math.md#fix16 |
| `getangle` | function `int32_t getangle(int32_t, int32_t)` | 26 | 1 | W | build-math.md#getangle |
| `klabs` | function `int32_t klabs(const int32_t)` | 29 | 3 | W | build-math.md |
| `ksgn` | function `int ksgn(int32_t)` | 0 | 1 | W | build-math.md |
| `ksqrt` | function `int32_t ksqrt(uint32_t)` | 8 | 2 | W | build-math.md#ksqrt |
| `mulscale10` | function `int32_t mulscale10(int32_t, int32_t)` | 5 | 0 | W | build-math.md |
| `mulscale14` | function `int32_t mulscale14(int32_t, int32_t)` | 3 | 0 | W | build-math.md |
| `mulscale15` | function `int32_t mulscale15(int32_t, int32_t)` | 1 | 0 | W | build-math.md |
| `mulscale16` | function `int32_t mulscale16(int32_t, int32_t)` | 8 | 5 | W | build-math.md |
| `mulscale2` | function `int32_t mulscale2(int32_t, int32_t)` | 1 | 1 | W | build-math.md |
| `mulscale24` | function `int32_t mulscale24(int32_t, int32_t)` | 0 | 1 | W | build-math.md |
| `mulscale28` | function `int32_t mulscale28(int32_t, int32_t)` | 3 | 1 | W | build-math.md |
| `mulscale3` | function `int32_t mulscale3(int32_t, int32_t)` | 0 | 1 | W | build-math.md |
| `mulscale30` | function `int32_t mulscale30(int32_t, int32_t)` | 15 | 2 | W | build-math.md |
| `mulscale8` | function `int32_t mulscale8(int32_t, int32_t)` | 3 | 1 | W | build-math.md |
| `randomseed` | variable `int32_t` | 0 | 1 | W | build-math.md#krand |
| `roundscale` | function `int32_t roundscale(int32_t, int32_t, int32_t)` | 0 | 1 | W | build-math.md |
| `scale` | function `int32_t scale(int32_t, int32_t, int32_t)` | 2 | 4 | W | build-math.md |
| `sintable` | variable `int16_t[2048]` | 1 | 1 | W | build-math.md#sintable |
| `tabledivide32` | function `int32_t tabledivide32(const int32_t, const int32_t)` | 0 | 1 | W | build-math.md |
| `tabledivide32_noinline` | variable `decltype(tabledivide32) *` | 0 | 2 | W | build-math.md#divide |
| `tabledivide64` | function `int64_t tabledivide64(const int64_t, const int64_t)` | 0 | 1 | W | build-math.md |
| `tmulscale16` | function `int32_t tmulscale16(int32_t, int32_t, int32_t, int32_t, int32_t, int32_t)` | 1 | 0 | W | build-math.md |
| `wrand` | function `int32_t wrand()` | 4 | 2 | W | build-math.md#wrand |
| `wsrand` | function `void wsrand(int)` | 0 | 1 | W | build-math.md#wrand |
| `clamp` | function `short clamp<>(short, int, int)` | 0 | 3 | C | template; becomes an inline int function |
| `fPI` | macro = `3.14159265358979323846f` | 1 | 1 | C | float constant; one simulation use (look angle), see build-api.md section 6 |
| `PI` | macro = `3.14159265358979323846` | 0 | 1 | C | double constant; shell only |

### tiles

| Symbol | Kind and type | sim | shell | Disp. | Notes |
|---|---|---:|---:|---|---|
| `gotpic` | variable `char[3840]` | 1 | 6 | W | build-tiles.md#gotpic |
| `MAXTILES` | macro = `30720` | 0 | 2 | W | build-world.md#limits |
| `MAXUSERTILES` | macro = `(MAXTILES-256)` | 0 | 3 | W | build-world.md#limits |
| `picanm` | variable `picanm_t[30720]` | 3 | 5 | W | build-tiles.md#picanm |
| `PICANM_ANIMSPEED_MASK` | enum constant = 15 | 0 | 1 | W | build-tiles.md#picanm |
| `PICANM_ANIMTYPE_BACK` | enum constant = 192 | 0 | 3 | W | build-tiles.md#picanm |
| `PICANM_ANIMTYPE_FWD` | enum constant = 128 | 0 | 1 | W | build-tiles.md#picanm |
| `PICANM_ANIMTYPE_MASK` | enum constant = 192 | 0 | 3 | W | build-tiles.md#picanm |
| `PICANM_ANIMTYPE_OSC` | enum constant = 64 | 0 | 1 | W | build-tiles.md#picanm |
| `picanm_t` | type `struct picanm_t` | 0 | 1 | W | build-tiles.md#picanm |
| `picanm_t::extra` | field `uint8_t` | 0 | 4 | W | build-tiles.md#picanm |
| `picanm_t::num` | field `uint8_t` | 0 | 4 | W | build-tiles.md#picanm |
| `picanm_t::sf` | field `uint8_t` | 0 | 3 | W | build-tiles.md#picanm |
| `picanm_t::xofs` | field `int8_t` | 1 | 1 | W | build-tiles.md#picanm |
| `picanm_t::yofs` | field `int8_t` | 2 | 2 | W | build-tiles.md#picanm |
| `picsiz` | variable `char[30720]` | 2 | 1 | W | build-tiles.md#picsiz |
| `tilesiz` | variable `vec2_16_t[30720]` | 5 | 5 | W | build-tiles.md#tilesiz |
| `animateoffs_replace` | variable `int32_t (*)(const int, int)` | 0 | 1 | S | hook; build-tiles.md#animateoffs |
| `artLoadFiles` | function `int32_t artLoadFiles(const char *, int32_t)` | 0 | 1 | S | the cook reads ART; build-tiles.md |
| `CACHE1D_PERMANENT` | enum constant = 255 | 0 | 2 | S | lock value 255; build-tiles.md#runtime-tiles |
| `tileCreate` | function `intptr_t tileCreate(int16_t, int32_t, int32_t)` | 0 | 3 | S | build-tiles.md#runtime-tiles |
| `tileDelete` | function `void tileDelete(int32_t)` | 0 | 2 | S | build-tiles.md#runtime-tiles |
| `tileInvalidate` | function `void tileInvalidate(int16_t, int32_t, int32_t)` | 0 | 3 | S | build-tiles.md#runtime-tiles |
| `tileLoad` | function `bool tileLoad(int16_t)` | 0 | 4 | S | build-tiles.md#texels |
| `tileSetSize` | function `void tileSetSize(int32_t, int16_t, int16_t)` | 0 | 2 | S | build-tiles.md#runtime-tiles |
| `tileUpdatePicSiz` | function `void tileUpdatePicSiz(int32_t)` | 0 | 1 | S | build-tiles.md#picsiz |
| `walock` | variable `char[30720]` | 0 | 2 | S | build-tiles.md#texels |
| `waloff` | variable `intptr_t[30720]` | 0 | 5 | S | build-tiles.md#texels |
| `artheader_t` | type `struct artheader_t` | 0 | 1 | N | art replacement files |
| `artPreloadFile` | function `void artPreloadFile(buildvfs_kfd, artheader_t *const)` | 0 | 1 | N | art replacement files |
| `artReadHeader` | function `int32_t artReadHeader(buildvfs_kfd, const char *, artheader_t *)` | 0 | 1 | N | art replacement files |
| `artReadManifest` | function `void artReadManifest(buildvfs_kfd, artheader_t *const)` | 0 | 1 | N | art replacement files |
| `loadvoxel_replace` | variable `void (*)(int32_t)` | 0 | 1 | N | hook; voxels |
| `MAXVOXMIPS` | macro = `5` | 0 | 1 | N | voxels |
| `rottile` | variable `rottile_t[30720]` | 0 | 1 | N | renderer extension |
| `tileGetCRC32` | function `int32_t tileGetCRC32(int16_t)` | 0 | 2 | N | detects modified art |
| `tileGetSize` | function `vec2_16_t tileGetSize(int16_t)` | 0 | 1 | N | widescreen art replacement |
| `tilehasmodelorvoxel` | function `int tilehasmodelorvoxel(const int, int)` | 0 | 1 | N | models |
| `tiletovox` | variable `int16_t[30720]` | 0 | 1 | N | voxels |
| `usevoxels` | variable `int32_t` | 0 | 1 | N | voxels |
| `VF_RESERVE` | enum constant = 128 | 0 | 1 | N | voxels |
| `VF_ROTATE` | enum constant = 64 | 0 | 1 | N | voxels |
| `voxflags` | variable `uint8_t[2048]` | 0 | 2 | N | voxels |
| `voxoff` | variable `intptr_t[2048][5]` | 0 | 2 | N | voxels |

### palette

| Symbol | Kind and type | sim | shell | Disp. | Notes |
|---|---|---:|---:|---|---|
| `basepaltable` | variable `uint8_t *[256]` | 0 | 1 | S |  |
| `blendtable` | variable `char *[256]` | 0 | 1 | S |  |
| `getpalookup_replace` | variable `int32_t (*)(int32_t, int32_t)` | 0 | 1 | S | hook: shade-table row from visibility and shade |
| `MAXPALOOKUPS` | macro = `256` | 0 | 1 | S | 256 |
| `numshades` | variable `int16_t` | 0 | 1 | S |  |
| `palette` | variable `uint8_t[768]` | 0 | 1 | S |  |
| `palette_t` | type `struct palette_t` | 0 | 2 | S | RGB triple |
| `palette_t::b` | field `char` | 0 | 3 | S | RGB triple |
| `palette_t::g` | field `char` | 0 | 3 | S | RGB triple |
| `palette_t::r` | field `char` | 0 | 3 | S | RGB triple |
| `paletteGetClosestColor` | function `int32_t paletteGetClosestColor(int32_t, int32_t, int32_t)` | 0 | 1 | S |  |
| `paletteMakeLookupTable` | function `void paletteMakeLookupTable(int32_t, const char *, uint8_t, uint8_t, uint8_t, char)` | 0 | 1 | S |  |
| `paletteSetColorTable` | function `void paletteSetColorTable(int32_t, const uint8_t *)` | 0 | 2 | S |  |
| `palookup` | variable `char *[256]` | 0 | 2 | S |  |
| `videoSetPalette` | function `void videoSetPalette(char, uint8_t, uint8_t)` | 0 | 2 | S |  |
| `PALETTE_MAIN` | enum constant = 1 | 0 | 1 | N | palette file section flag |
| `PALETTE_SHADE` | enum constant = 2 | 0 | 1 | N | palette file section flag |
| `PALETTE_TRANSLUC` | enum constant = 4 | 0 | 1 | N | palette file section flag |
| `paletteFreeLookupTable` | function `void paletteFreeLookupTable(int32_t)` | 0 | 1 | N |  |
| `paletteInitClosestColorGrid` | function `void paletteInitClosestColorGrid()` | 0 | 1 | N |  |
| `paletteInitClosestColorMap` | function `void paletteInitClosestColorMap(const uint8_t *)` | 0 | 1 | N |  |
| `paletteInitClosestColorScale` | function `void paletteInitClosestColorScale(int32_t, int32_t, int32_t)` | 0 | 1 | N |  |
| `paletteloaded` | variable `uint8_t` | 0 | 1 | N |  |
| `paletteLoadFromDisk_replace` | variable `void (*)()` | 0 | 1 | N | hook |
| `palettePostLoadLookups` | function `void palettePostLoadLookups()` | 0 | 1 | N |  |
| `palettePostLoadTables` | function `void palettePostLoadTables()` | 0 | 1 | N |  |
| `redcol` | variable `uint8_t` | 0 | 0 | N | reached only through a macro (1 files).  |
| `whitecol` | variable `uint8_t` | 0 | 0 | N | reached only through a macro (1 files).  |

### drawing

| Symbol | Kind and type | sim | shell | Disp. | Notes |
|---|---|---:|---:|---|---|
| `gotsector` | variable `char[512]` | 1 | 2 | W | build-world.md#globals |
| `drawrooms` | function `int32_t drawrooms(int32_t, int32_t, int32_t, int16_t, int16_t, int16_t)` | 0 | 1 | S | build-render.md |
| `g_visibility` | variable `int32_t` | 1 | 2 | S | build-world.md#globals |
| `MAXPSKYTILES` | macro = `16` | 1 | 0 | S | build-world.md#limits |
| `maxspritesonscreen` | variable `int32_t` | 0 | 2 | S | build-render.md |
| `parallaxtype` | variable `char` | 1 | 1 | S | build-world.md#globals |
| `parallaxvisibility` | variable `int32_t` | 0 | 2 | S | build-world.md#globals |
| `psky_t` | type `struct psky_t` | 1 | 1 | S | build-world.md#globals |
| `psky_t::horizfrac` | field `int32_t` | 1 | 1 | S | build-world.md#globals |
| `psky_t::lognumtiles` | field `int8_t` | 1 | 1 | S | build-world.md#globals |
| `psky_t::tileofs` | field `int8_t[16]` | 1 | 1 | S | build-world.md#globals |
| `psky_t::yoffs` | field `int32_t` | 0 | 1 | S | build-world.md#globals |
| `psky_t::yscale` | field `int32_t` | 0 | 1 | S | build-world.md#globals |
| `renderCompleteMirror` | function `void renderCompleteMirror()` | 0 | 1 | S | build-render.md |
| `renderDrawMasks` | function `void renderDrawMasks()` | 0 | 2 | S | build-render.md |
| `renderDrawRoomsQ16` | function `int32_t renderDrawRoomsQ16(int32_t, int32_t, int32_t, fix16_t, fix16_t, int16_t)` | 0 | 2 | S | build-render.md |
| `renderPrepareMirror` | function `void renderPrepareMirror(int32_t, int32_t, int32_t, fix16_t, fix16_t, int16_t, int32_t *, int32_t *, fix16_t *)` | 0 | 1 | S | build-render.md |
| `renderRestoreTarget` | function `void renderRestoreTarget()` | 0 | 1 | S | build-render.md |
| `renderSetAspect` | function `void renderSetAspect(int32_t, int32_t)` | 0 | 3 | S | build-render.md |
| `renderSetTarget` | function `void renderSetTarget(int16_t, int32_t, int32_t)` | 0 | 1 | S | build-render.md |
| `spritesortcnt` | variable `int32_t` | 0 | 3 | S | build-render.md |
| `tileSetupSky` | function `psky_t * tileSetupSky(int32_t)` | 1 | 1 | S | build-world.md#globals |
| `tsprite` | variable `tspriteptr_t` | 0 | 3 | S | build-render.md |
| `tspritetype` | type `struct tspritetype` | 0 | 3 | S | build-render.md |
| `tspritetype::ang` | field `int16_t` | 0 | 3 | S | build-render.md |
| `tspritetype::clipdist` | field `uint8_t` | 0 | 1 | S | build-render.md |
| `tspritetype::cstat` | field `uint16_t` | 0 | 3 | S | build-render.md |
| `tspritetype::extra` | field `int16_t` | 0 | 2 | S | build-render.md |
| `tspritetype::flags` | field `int16_t` | 0 | 2 | S | build-render.md |
| `tspritetype::index` | field `int16_t` | 0 | 1 | S | build-render.md |
| `tspritetype::owner` | field `int16_t` | 0 | 3 | S | build-render.md |
| `tspritetype::pal` | field `uint8_t` | 0 | 2 | S | build-render.md |
| `tspritetype::picnum` | field `int16_t` | 0 | 2 | S | build-render.md |
| `tspritetype::sectnum` | field `int16_t` | 0 | 3 | S | build-render.md |
| `tspritetype::shade` | field `int8_t` | 0 | 2 | S | build-render.md |
| `tspritetype::statnum` | field `int16_t` | 0 | 3 | S | build-render.md |
| `tspritetype::type` | field `int16_t` | 0 | 3 | S | build-render.md |
| `tspritetype::x` | field `int32_t` | 0 | 3 | S | build-render.md |
| `tspritetype::xoffset` | field `int8_t` | 0 | 1 | S | build-render.md |
| `tspritetype::xrepeat` | field `uint8_t` | 0 | 3 | S | build-render.md |
| `tspritetype::y` | field `int32_t` | 0 | 3 | S | build-render.md |
| `tspritetype::yoffset` | field `int8_t` | 0 | 2 | S | build-render.md |
| `tspritetype::yrepeat` | field `uint8_t` | 0 | 3 | S | build-render.md |
| `tspritetype::z` | field `int32_t` | 0 | 3 | S | build-render.md |
| `videoBeginDrawing` | function `void videoBeginDrawing()` | 0 | 2 | S |  |
| `videoClearScreen` | function `void videoClearScreen(int32_t)` | 0 | 4 | S |  |
| `videoClearViewableArea` | function `void videoClearViewableArea(int32_t)` | 0 | 1 | S |  |
| `videoEndDrawing` | function `void videoEndDrawing()` | 0 | 2 | S |  |
| `videoNextPage` | function `void videoNextPage()` | 0 | 4 | S |  |
| `videoSetViewableArea` | function `void videoSetViewableArea(int32_t, int32_t, int32_t, int32_t)` | 0 | 2 | S |  |
| `viewingrange` | variable `int32_t` | 0 | 2 | S |  |
| `windowxy1` | variable `vec2_t` | 1 | 3 | S |  |
| `windowxy2` | variable `vec2_t` | 1 | 3 | S |  |
| `xdim` | variable `int32_t` | 0 | 9 | S |  |
| `ydim` | variable `int32_t` | 0 | 8 | S |  |
| `yxaspect` | variable `int32_t` | 0 | 3 | S |  |
| `calcFrameDelay` | function `uint64_t calcFrameDelay(int)` | 0 | 1 | N |  |
| `engineFPSLimit` | function `int engineFPSLimit(const bool)` | 0 | 2 | N |  |
| `frameplace` | variable `intptr_t` | 0 | 1 | N | framebuffer address |
| `g_frameDelay` | variable `uint64_t` | 0 | 1 | N |  |
| `g_pskyidx` | variable `int32_t` | 0 | 1 | N |  |
| `g_windowPos` | variable `vec2_t` | 0 | 1 | N |  |
| `g_windowPosValid` | variable `bool` | 0 | 1 | N |  |
| `getpskyidx` | function `int32_t getpskyidx(int32_t)` | 0 | 1 | N |  |
| `guniqhudid` | variable `int32_t` | 1 | 0 | N | model id for HUD sprites |
| `in3dmode` | macro() | 0 | 1 | N |  |
| `maxrefreshfreq` | variable `int32_t` | 0 | 1 | N |  |
| `newaspect_enable` | variable `int32_t` | 0 | 1 | N |  |
| `numpages` | variable `int32_t` | 0 | 1 | N |  |
| `qsetmode` | variable `int32_t` | 0 | 0 | N | reached only through a macro (1 files).  |
| `r_maxfps` | variable `int32_t` | 0 | 1 | N |  |
| `r_usenewaspect` | variable `int32_t` | 0 | 1 | N |  |
| `REND_CLASSIC` | enum constant = 0 | 0 | 5 | N | renderer selector |
| `REND_POLYMER` | enum constant = 4 | 0 | 2 | N | renderer selector |
| `REND_POLYMOST` | enum constant = 3 | 0 | 2 | N | renderer selector |
| `rotatespritesmoothratio` | variable `int32_t` | 0 | 1 | N |  |
| `showinvisibility` | variable `char` | 0 | 1 | N | always 0 |
| `Smacker_Close` | function `void Smacker_Close(SmackerHandle &)` | 0 | 1 | N | Smacker video playback |
| `Smacker_GetFrame` | function `void Smacker_GetFrame(SmackerHandle &, uint8_t *)` | 0 | 1 | N | Smacker video playback |
| `Smacker_GetFrameRate` | function `float Smacker_GetFrameRate(SmackerHandle &)` | 0 | 1 | N | Smacker video playback |
| `Smacker_GetFrameSize` | function `void Smacker_GetFrameSize(SmackerHandle &, uint32_t &, uint32_t &)` | 0 | 1 | N | Smacker video playback |
| `Smacker_GetNextFrame` | function `uint32_t Smacker_GetNextFrame(SmackerHandle &)` | 0 | 1 | N | Smacker video playback |
| `Smacker_GetNumFrames` | function `uint32_t Smacker_GetNumFrames(SmackerHandle &)` | 0 | 1 | N | Smacker video playback |
| `Smacker_GetPalette` | function `void Smacker_GetPalette(SmackerHandle &, uint8_t *)` | 0 | 1 | N | Smacker video playback |
| `Smacker_Open` | function `SmackerHandle Smacker_Open(const char *)` | 0 | 1 | N | Smacker video playback |
| `SmackerHandle` | type | 0 | 1 | N | Smacker video playback |
| `SmackerHandle::isValid` | field `bool` | 0 | 1 | N | Smacker video playback |
| `TSPR_FLAGS_SLAB` | enum constant = 16 | 0 | 1 | N | voxel flag |
| `validmode` | variable `struct validmode_t[256]` | 0 | 1 | N |  |
| `validmode_t::xdim` | field `int32_t` | 0 | 1 | N |  |
| `validmode_t::ydim` | field `int32_t` | 0 | 1 | N |  |
| `validmodecnt` | variable `int32_t` | 0 | 1 | N |  |
| `videoCaptureScreen` | function `int videoCaptureScreen(const char *, char)` | 0 | 1 | N | screenshot |
| `videoGetRenderMode` | function `int32_t videoGetRenderMode()` | 0 | 6 | N |  |
| `videoResetMode` | function `void videoResetMode()` | 0 | 1 | N |  |
| `videoSetCorrectedAspect` | function `void videoSetCorrectedAspect()` | 0 | 2 | N |  |
| `videoSetGameMode` | function `int32_t videoSetGameMode(char, int32_t, int32_t, int32_t, int32_t)` | 0 | 1 | N |  |
| `videoSetVsync` | function `int32_t videoSetVsync(int32_t)` | 0 | 1 | N |  |
| `vsync` | variable `int32_t` | 0 | 1 | N |  |
| `yax_drawrooms` | function `void yax_drawrooms(void (*)(int32_t, int32_t, int32_t, int32_t, int32_t), int16_t, int32_t, int32_t)` | 0 | 2 | N | extension |
| `yax_preparedrawrooms` | function `void yax_preparedrawrooms()` | 0 | 2 | N | extension |
| `ylookup` | variable `intptr_t *` | 0 | 1 | N | framebuffer row table |

### 2D

| Symbol | Kind and type | sim | shell | Disp. | Notes |
|---|---|---:|---:|---|---|
| `automapping` | variable `int` | 0 | 2 | W | build-world.md#globals |
| `show2dsector` | variable `char[512]` | 1 | 2 | W | build-world.md#globals |
| `show2dsprite` | variable `char[2048]` | 3 | 1 | W | build-world.md#globals |
| `show2dwall` | variable `char[2048]` | 1 | 1 | W | build-world.md#globals |
| `printext256` | function `void printext256(int32_t, int32_t, int16_t, int16_t, const char *, char)` | 0 | 1 | S | debug text |
| `renderDrawLine` | function `void renderDrawLine(int32_t, int32_t, int32_t, int32_t, char)` | 0 | 1 | S | automap line |
| `renderDrawMapView` | function `void renderDrawMapView(int32_t, int32_t, int32_t, int16_t)` | 0 | 1 | S | textured automap |
| `rotatesprite` | function `void rotatesprite(int32_t, int32_t, int32_t, int16_t, int16_t, int8_t, char, int32_t, int32_t, int32_t, int32_t, int32_t)` | 1 | 5 | S | tile blit; build-render.md |
| `rotatesprite_fs` | function `void rotatesprite_fs(int32_t, int32_t, int32_t, int16_t, int16_t, int8_t, char, int32_t)` | 0 | 2 | S | tile blit |
| `rotatesprite_fs_alpha` | function `void rotatesprite_fs_alpha(int32_t, int32_t, int32_t, int16_t, int16_t, int8_t, char, int32_t, uint8_t)` | 0 | 1 | S | tile blit |
| `RS_AUTO` | enum constant = 2 | 0 | 1 | S | tile blit flag |
| `RS_LERP` | enum constant = 4096 | 2 | 0 | N | interpolation flag |

### input

| Symbol | Kind and type | sim | shell | Disp. | Notes |
|---|---|---:|---:|---|---|
| `BUTTON` | macro(x) | 0 | 2 | S | engine/in supplies the pad state |
| `CONTROL_ButtonState` | variable `uint64_t` | 0 | 0 | S | reached only through a macro (2 files). engine/in supplies the pad state |
| `CONTROL_ClearButton` | function `void CONTROL_ClearButton(int)` | 0 | 3 | S | engine/in supplies the pad state |
| `CONTROL_GetInput` | function `void CONTROL_GetInput(ControlInfo *)` | 1 | 1 | S | engine/in supplies the pad state |
| `ControlInfo` | type `struct ControlInfo` | 1 | 1 | S | engine/in supplies the pad state |
| `ControlInfo::dpitch` | field `int32_t` | 0 | 1 | S | engine/in supplies the pad state |
| `ControlInfo::dx` | field `int32_t` | 0 | 1 | S | engine/in supplies the pad state |
| `ControlInfo::dyaw` | field `int32_t` | 0 | 1 | S | engine/in supplies the pad state |
| `ControlInfo::dz` | field `int32_t` | 0 | 1 | S | engine/in supplies the pad state |
| `ControlInfo::mousex` | field `int32_t` | 0 | 1 | S | engine/in supplies the pad state |
| `ControlInfo::mousey` | field `int32_t` | 0 | 1 | S | engine/in supplies the pad state |
| `CONTROLLER_BUTTON_A` | enum constant = 0 | 0 | 1 | S | engine/in supplies the pad state |
| `CONTROLLER_BUTTON_B` | enum constant = 1 | 0 | 1 | S | engine/in supplies the pad state |
| `CONTROLLER_BUTTON_START` | enum constant = 6 | 0 | 4 | S | engine/in supplies the pad state |
| `controllerinput_t::hasRumble` | field `unsigned int` | 0 | 1 | S | rumble and axes; engine/in |
| `controllerinput_t::numAxes` | field `int32_t` | 0 | 1 | S | rumble and axes; engine/in |
| `controllerinput_t::rumbleHigh` | field `uint16_t` | 0 | 1 | S | rumble and axes; engine/in |
| `controllerinput_t::rumbleLow` | field `uint16_t` | 0 | 1 | S | rumble and axes; engine/in |
| `controllerinput_t::rumbleTime` | field `uint16_t` | 0 | 1 | S | rumble and axes; engine/in |
| `handleevents` | function `int32_t handleevents()` | 1 | 1 | S | event pump; the engine frame loop |
| `joystick` | variable `controllerinput_t` | 0 | 1 | S | rumble and axes; engine/in |
| `JOYSTICK_ClearAllButtons` | function `void JOYSTICK_ClearAllButtons()` | 0 | 5 | S | engine/in supplies the pad state |
| `JOYSTICK_GetButtons` | function `int32_t JOYSTICK_GetButtons()` | 0 | 1 | S | engine/in supplies the pad state |
| `JOYSTICK_GetControllerButtons` | function `int32_t JOYSTICK_GetControllerButtons()` | 0 | 4 | S | engine/in supplies the pad state |
| `JOYSTICK_SetDeadZone` | function `void JOYSTICK_SetDeadZone(int32_t, uint16_t, uint16_t)` | 0 | 2 | S | engine/in supplies the pad state |
| `(unnamed)::key` | field `const char *` | 0 | 1 | N | keyboard, mouse and binding set-up |
| `(unnamed)::sc` | field `kb_scancode` | 0 | 1 | N | keyboard, mouse and binding set-up |
| `analog_lookingupanddown` | enum constant = 2 | 0 | 1 | N | keyboard, mouse and binding set-up |
| `analog_moving` | enum constant = 5 | 0 | 1 | N | keyboard, mouse and binding set-up |
| `analog_strafing` | enum constant = 1 | 0 | 1 | N | keyboard, mouse and binding set-up |
| `analog_turning` | enum constant = 0 | 0 | 1 | N | keyboard, mouse and binding set-up |
| `ConsoleKeyBind::cmdstr` | field `char *` | 0 | 1 | N | keyboard, mouse and binding set-up |
| `ConsoleKeyBind::key` | field `const char *` | 0 | 1 | N | keyboard, mouse and binding set-up |
| `ConsoleKeyBind::repeat` | field `char` | 0 | 1 | N | keyboard, mouse and binding set-up |
| `CONTROL_BindKey` | function `void CONTROL_BindKey(int, const char *, int, const char *)` | 0 | 1 | N | keyboard, mouse and binding set-up |
| `CONTROL_BindsEnabled` | variable `bool` | 0 | 2 | N | keyboard, mouse and binding set-up |
| `CONTROL_ClearAllBinds` | function `void CONTROL_ClearAllBinds()` | 0 | 1 | N | keyboard, mouse and binding set-up |
| `CONTROL_ClearAssignments` | function `void CONTROL_ClearAssignments()` | 0 | 1 | N | keyboard, mouse and binding set-up |
| `CONTROL_DefineFlag` | function `void CONTROL_DefineFlag(int, int)` | 0 | 1 | N | keyboard, mouse and binding set-up |
| `CONTROL_FreeKeyBind` | function `void CONTROL_FreeKeyBind(int)` | 0 | 1 | N | keyboard, mouse and binding set-up |
| `CONTROL_JoyPresent` | variable `bool` | 0 | 1 | N | keyboard, mouse and binding set-up |
| `CONTROL_JoystickEnabled` | variable `bool` | 0 | 5 | N | keyboard, mouse and binding set-up |
| `CONTROL_KeyBinds` | variable `ConsoleKeyBind_t[266]` | 0 | 1 | N | keyboard, mouse and binding set-up |
| `CONTROL_KeyIsBound` | function `int CONTROL_KeyIsBound(const int)` | 0 | 1 | N | keyboard, mouse and binding set-up |
| `CONTROL_MapAnalogAxis` | function `void CONTROL_MapAnalogAxis(int, int)` | 0 | 1 | N | keyboard, mouse and binding set-up |
| `CONTROL_MapButton` | function `void CONTROL_MapButton(int, int, int, controldevice)` | 0 | 1 | N | keyboard, mouse and binding set-up |
| `CONTROL_MapDigitalAxis` | function `void CONTROL_MapDigitalAxis(int32_t, int32_t, int32_t)` | 0 | 1 | N | keyboard, mouse and binding set-up |
| `CONTROL_MouseEnabled` | variable `bool` | 0 | 1 | N | keyboard, mouse and binding set-up |
| `CONTROL_MousePresent` | variable `bool` | 0 | 1 | N | keyboard, mouse and binding set-up |
| `CONTROL_MouseSensitivity` | variable `float` | 0 | 1 | N | keyboard, mouse and binding set-up |
| `CONTROL_ProcessBinds` | function `void CONTROL_ProcessBinds()` | 0 | 1 | N | keyboard, mouse and binding set-up |
| `CONTROL_SetAnalogAxisInvert` | function `void CONTROL_SetAnalogAxisInvert(int32_t, int32_t)` | 0 | 1 | N | keyboard, mouse and binding set-up |
| `CONTROL_SetAnalogAxisScale` | function `void CONTROL_SetAnalogAxisScale(int32_t, int32_t, controldevice)` | 0 | 1 | N | keyboard, mouse and binding set-up |
| `CONTROL_Shutdown` | function `void CONTROL_Shutdown()` | 0 | 2 | N | keyboard, mouse and binding set-up |
| `CONTROL_Startup` | function `bool CONTROL_Startup(controltype, int32_t (*)(), int32_t)` | 0 | 1 | N | keyboard, mouse and binding set-up |
| `controldevice_joystick` | enum constant = 2 | 0 | 1 | N | keyboard, mouse and binding set-up |
| `controldevice_mouse` | enum constant = 1 | 0 | 1 | N | keyboard, mouse and binding set-up |
| `controltype_keyboardandmouse` | enum constant = 1 | 0 | 1 | N | keyboard, mouse and binding set-up |
| `DEFAULTMOUSESENSITIVITY` | macro = `(25.f)` | 0 | 1 | N | keyboard, mouse and binding set-up |
| `g_keyAsciiEnd` | variable `uint8_t` | 0 | 0 | N | reached only through a macro (1 files). keyboard |
| `g_keyAsciiPos` | variable `uint8_t` | 0 | 0 | N | reached only through a macro (1 files). keyboard |
| `g_keyAsciiTable` | variable `const const char[128]` | 0 | 1 | N | keyboard |
| `g_keyAsciiTableShift` | variable `const const char[128]` | 0 | 1 | N | keyboard |
| `KB_ClearKeyDown` | macro(scan) | 0 | 1 | N | keyboard, mouse and binding set-up |
| `KB_ClearKeysDown` | function `void KB_ClearKeysDown()` | 0 | 3 | N | keyboard, mouse and binding set-up |
| `KB_FlushKeyboardQueue` | macro = `keyFlushChars` | 0 | 2 | N | keyboard, mouse and binding set-up |
| `KB_FlushKeyboardQueueScans` | macro = `keyFlushScans` | 0 | 1 | N | keyboard, mouse and binding set-up |
| `KB_KeyDown` | macro = `keystatus` | 0 | 2 | N | keyboard, mouse and binding set-up |
| `KB_KeyPressed` | macro(scan) | 0 | 3 | N | keyboard, mouse and binding set-up |
| `KB_KeyWaiting` | macro = `keyBufferWaiting` | 0 | 1 | N | keyboard, mouse and binding set-up |
| `kb_scancode` | type `uint8_t` | 0 | 2 | N | keyboard, mouse and binding set-up |
| `KB_Shutdown` | function `void KB_Shutdown()` | 0 | 1 | N | keyboard, mouse and binding set-up |
| `KB_StringToScanCode` | function `kb_scancode KB_StringToScanCode(const char *)` | 0 | 1 | N | keyboard, mouse and binding set-up |
| `keyFlushChars` | function `void keyFlushChars()` | 0 | 0 | N | reached only through a macro (2 files). keyboard |
| `keyFlushScans` | function `void keyFlushScans()` | 0 | 4 | N | keyboard |
| `keyGetScan` | function `char keyGetScan()` | 0 | 5 | N | keyboard |
| `keystatus` | variable `char[256]` | 0 | 4 | N | keyboard |
| `MAXBOUNDKEYS` | macro = `MAXKEYBOARDSCAN` | 0 | 1 | N | keyboard, mouse and binding set-up |
| `MAXJOYAXES` | macro = `9` | 0 | 1 | N | keyboard, mouse and binding set-up |
| `MAXJOYBUTTONSANDHATS` | macro = `(MAXJOYBUTTONS+4)` | 0 | 1 | N | keyboard, mouse and binding set-up |
| `MAXMOUSEBUTTONS` | macro = `10` | 0 | 3 | N | keyboard, mouse and binding set-up |
| `MOUSE_ClearAllButtons` | function `void MOUSE_ClearAllButtons()` | 0 | 1 | N | keyboard, mouse and binding set-up |
| `MOUSE_GetButtons` | function `int32_t MOUSE_GetButtons()` | 0 | 1 | N | keyboard, mouse and binding set-up |
| `quitevent` | variable `char` | 0 | 2 | N |  |
| `sc_BackSpace` | macro = `0x0e` | 0 | 1 | N | keyboard scan codes |
| `sc_Delete` | macro = `0xd3` | 0 | 1 | N | keyboard scan codes |
| `sc_Enter` | macro = `sc_Return` | 0 | 1 | N | keyboard scan codes |
| `sc_Escape` | macro = `0x01` | 0 | 4 | N | keyboard scan codes |
| `sc_F1` | macro = `0x3b` | 0 | 2 | N | keyboard scan codes |
| `sc_F10` | macro = `0x44` | 0 | 2 | N | keyboard scan codes |
| `sc_F11` | macro = `0x57` | 0 | 1 | N | keyboard scan codes |
| `sc_F12` | macro = `0x58` | 0 | 2 | N | keyboard scan codes |
| `sc_F2` | macro = `0x3c` | 0 | 2 | N | keyboard scan codes |
| `sc_F3` | macro = `0x3d` | 0 | 2 | N | keyboard scan codes |
| `sc_F4` | macro = `0x3e` | 0 | 2 | N | keyboard scan codes |
| `sc_F5` | macro = `0x3f` | 0 | 2 | N | keyboard scan codes |
| `sc_F6` | macro = `0x40` | 0 | 2 | N | keyboard scan codes |
| `sc_F7` | macro = `0x41` | 0 | 1 | N | keyboard scan codes |
| `sc_F8` | macro = `0x42` | 0 | 2 | N | keyboard scan codes |
| `sc_F9` | macro = `0x43` | 0 | 2 | N | keyboard scan codes |
| `sc_kpad_Enter` | macro = `0x9c` | 0 | 1 | N | keyboard scan codes |
| `sc_kpad_Period` | macro = `0x53` | 0 | 1 | N | keyboard scan codes |
| `sc_LeftAlt` | macro = `0x38` | 0 | 3 | N | keyboard scan codes |
| `sc_LeftControl` | macro = `0x1d` | 0 | 3 | N | keyboard scan codes |
| `sc_LeftShift` | macro = `0x2a` | 0 | 3 | N | keyboard scan codes |
| `sc_Pause` | macro = `0x59` | 0 | 1 | N | keyboard scan codes |
| `sc_RightAlt` | macro = `0xb8` | 0 | 3 | N | keyboard scan codes |
| `sc_RightControl` | macro = `0x9d` | 0 | 3 | N | keyboard scan codes |
| `sc_RightShift` | macro = `0x36` | 0 | 3 | N | keyboard scan codes |
| `sc_Space` | macro = `0x39` | 0 | 1 | N | keyboard scan codes |
| `sctokeylut` | variable `const struct (unnamed)[102]` | 0 | 1 | N | keyboard, mouse and binding set-up |

### timing

| Symbol | Kind and type | sim | shell | Disp. | Notes |
|---|---|---:|---:|---|---|
| `ClockTicks` | type | 4 | 8 | W | build-world.md#clocks |
| `CLOCKTICKSPERSECOND` | macro = `120` | 0 | 1 | W | 120; build-world.md#clocks |
| `totalclock` | variable `ClockTicks` | 2 | 10 | W | build-world.md#clocks |
| `BGetTime` | function `int32_t BGetTime()` | 0 | 1 | S |  |
| `timerGetTicks` | function `uint32_t timerGetTicks()` | 0 | 1 | S |  |
| `timerInit` | function `int timerInit(const int)` | 0 | 1 | S |  |
| `totalclocklock` | variable `ClockTicks` | 0 | 1 | S | build-tiles.md#animateoffs |
| `faketimerhandler` | function `void faketimerhandler()` | 0 | 1 | N | callback the game must define; empty |
| `timerGetFractionalTicks` | function `double timerGetFractionalTicks()` | 0 | 3 | N |  |
| `timerGetPerformanceFrequency` | function `uint64_t timerGetPerformanceFrequency()` | 0 | 1 | N |  |
| `ClockTicks::toScale16` | method `int64_t toScale16()` | 0 | 1 | C | C++ operators of the clock type; plain int32 arithmetic in C99 |

### file/resource

| Symbol | Kind and type | sim | shell | Disp. | Notes |
|---|---|---:|---:|---|---|
| `kclose` | function `void kclose(buildvfs_kfd)` | 1 | 9 | S | resource read; engine/res |
| `kfilelength` | function `int32_t kfilelength(buildvfs_kfd)` | 0 | 4 | S | resource read; engine/res |
| `klseek` | function `int32_t klseek(buildvfs_kfd, int32_t, int32_t)` | 0 | 2 | S | resource read; engine/res |
| `kopen4load` | function `buildvfs_kfd kopen4load(const char *, char)` | 0 | 1 | S | resource read; engine/res |
| `kopen4loadfrommod` | function `buildvfs_kfd kopen4loadfrommod(const char *, char)` | 1 | 9 | S | resource read; engine/res |
| `kread` | function `int32_t kread(buildvfs_kfd, void *, int32_t)` | 0 | 7 | S | resource read; engine/res |
| `BUILDVFS_FIND_REC::name` | field `char *` | 0 | 4 | N | host file system |
| `BUILDVFS_FIND_REC::next` | field `struct _BUILDVFS_FIND_REC *` | 0 | 4 | N | host file system |
| `addsearchpath` | macro(a) | 0 | 1 | N | host file system |
| `addsearchpath_user` | function `int32_t addsearchpath_user(const char *, int32_t)` | 0 | 1 | N | host file system |
| `buildvfs_exists` | function `int buildvfs_exists(const char *)` | 0 | 1 | N | host file system |
| `buildvfs_fd` | type `int` | 0 | 1 | N | host file system |
| `buildvfs_fd_invalid` | macro = `(-1)` | 0 | 1 | N | host file system |
| `BUILDVFS_FIND_FILE` | enum constant = 1 | 0 | 4 | N | host file system |
| `BUILDVFS_FIND_REC` | type `struct _BUILDVFS_FIND_REC` | 0 | 2 | N | host file system |
| `BUILDVFS_SOURCE_GRP` | enum constant = 2147483647 | 0 | 1 | N | host file system |
| `check_file_exist` | function `int32_t check_file_exist(const char *)` | 0 | 1 | N | host paths and definition files |
| `clearDefNamePtr` | function `void clearDefNamePtr()` | 0 | 2 | N | host paths and definition files |
| `dup_filename` | function `char * dup_filename(const char *)` | 0 | 2 | N | host paths and definition files |
| `findfrompath` | function `int32_t findfrompath(const char *, char **)` | 0 | 1 | N | host file system |
| `fnlist_clearnames` | function `void fnlist_clearnames(fnlist_t *)` | 0 | 1 | N | host paths and definition files |
| `fnlist_getnames` | function `int32_t fnlist_getnames(fnlist_t *, const char *, const char *, int32_t, int32_t)` | 0 | 1 | N | host paths and definition files |
| `FNLIST_INITIALIZER` | macro = `{NULL,NULL,0,0}` | 0 | 1 | N | host paths and definition files |
| `fnlist_t` | type `struct fnlist_t` | 0 | 3 | N | host paths and definition files |
| `fnlist_t::findfiles` | field `BUILDVFS_FIND_REC *` | 0 | 2 | N | host paths and definition files |
| `fnlist_t::numfiles` | field `int32_t` | 0 | 1 | N | host paths and definition files |
| `G_AddDef` | function `void G_AddDef(const char *)` | 0 | 1 | N | host paths and definition files |
| `G_AddDefModule` | function `void G_AddDefModule(const char *)` | 0 | 1 | N | host paths and definition files |
| `G_AddGroup` | function `void G_AddGroup(const char *)` | 0 | 1 | N | host paths and definition files |
| `G_AddPath` | function `void G_AddPath(const char *)` | 0 | 1 | N | host paths and definition files |
| `G_CheckCmdSwitch` | function `int32_t G_CheckCmdSwitch(int32_t, const char *const *, const char *)` | 0 | 1 | N | host paths and definition files |
| `G_DefaultDefFile` | function `const char * G_DefaultDefFile()` | 0 | 1 | N | definition files |
| `G_DefFile` | function `const char * G_DefFile()` | 0 | 1 | N | definition files |
| `g_defModules` | variable `GrowArray<char *>` | 0 | 1 | N | definition files |
| `g_defNamePtr` | variable `char *` | 0 | 2 | N | definition files |
| `g_modDir` | variable `char[256]` | 0 | 4 | N |  |
| `getatoken` | function `int32_t getatoken(scriptfile *, const tokenlist *, int32_t)` | 0 | 1 | N | host paths and definition files |
| `hash_add` | function `void hash_add(hashtable_t *, const char *, intptr_t, int32_t)` | 0 | 1 | N | name table for definition files |
| `hash_find` | function `intptr_t hash_find(const hashtable_t *, const char *)` | 0 | 1 | N | name table for definition files |
| `hash_init` | function `void hash_init(hashtable_t *)` | 0 | 1 | N | name table for definition files |
| `hashtable_t` | type `struct hashtable_t` | 0 | 2 | N | name table for definition files |
| `initgroupfile` | function `int initgroupfile(const char *)` | 0 | 2 | N | host file system |
| `klistaddentry` | function `int32_t klistaddentry(BUILDVFS_FIND_REC **, const char *, int32_t, int32_t)` | 0 | 1 | N | host file system |
| `klistfree` | function `void klistfree(BUILDVFS_FIND_REC *)` | 0 | 3 | N | host file system |
| `klistpath` | function `BUILDVFS_FIND_REC * klistpath(const char *, const char *, int)` | 0 | 3 | N | host file system |
| `loaddefinitionsfile` | function `int32_t loaddefinitionsfile(const char *)` | 0 | 1 | N | definition files |
| `LZ4_compress_fast` | function `int LZ4_compress_fast(const char *, char *, int, int, int)` | 0 | 1 | N | save compression |
| `LZ4_compressBound` | function `int LZ4_compressBound(int)` | 0 | 1 | N | save compression |
| `LZ4_decompress_safe` | function `int LZ4_decompress_safe(const char *, char *, int, int)` | 0 | 1 | N | save compression |
| `lz4CompressionLevel` | variable `int32_t` | 0 | 1 | N | save compression |
| `Paths_ParseSteamLibraryVDF` | function `void Paths_ParseSteamLibraryVDF(const char *, PathsParseFunc)` | 0 | 1 | N | host paths and definition files |
| `Paths_ParseXDGDesktopFilesFromGOG` | function `void Paths_ParseXDGDesktopFilesFromGOG(const char *, const char *, PathsParseFunc)` | 0 | 1 | N | host paths and definition files |
| `pathsearchmode` | variable `int32_t` | 1 | 6 | N |  |
| `removesearchpaths_withuser` | function `void removesearchpaths_withuser(int32_t)` | 0 | 2 | N | host file system |
| `SCRIPT_Free` | function `void SCRIPT_Free(int32_t)` | 0 | 1 | N | configuration file |
| `SCRIPT_GetNumber` | function `int32_t SCRIPT_GetNumber(int32_t, const char *, const char *, int32_t *)` | 0 | 1 | N | configuration file |
| `SCRIPT_GetString` | function `int32_t SCRIPT_GetString(int32_t, const char *, const char *, char *)` | 0 | 1 | N | configuration file |
| `SCRIPT_Init` | function `int32_t SCRIPT_Init(const char *)` | 0 | 1 | N | configuration file |
| `SCRIPT_Load` | function `int32_t SCRIPT_Load(const char *)` | 0 | 1 | N | configuration file |
| `SCRIPT_PutNumber` | function `void SCRIPT_PutNumber(int32_t, const char *, const char *, int32_t, int32_t, int32_t)` | 0 | 1 | N | configuration file |
| `SCRIPT_PutString` | function `void SCRIPT_PutString(int32_t, const char *, const char *, const char *)` | 0 | 1 | N | configuration file |
| `SCRIPT_Save` | function `void SCRIPT_Save(int32_t, const char *)` | 0 | 1 | N | configuration file |
| `scriptfile` | type `struct scriptfile` | 0 | 1 | N | definition files |
| `scriptfile::filename` | field `char *` | 0 | 0 | N | reached only through a macro (1 files). definition files |
| `scriptfile::ltextptr` | field `char *` | 0 | 1 | N | definition files |
| `scriptfile::textptr` | field `char *` | 0 | 1 | N | definition files |
| `scriptfile_clearsymbols` | function `void scriptfile_clearsymbols()` | 0 | 1 | N | definition files |
| `scriptfile_close` | function `void scriptfile_close(scriptfile *)` | 0 | 1 | N | definition files |
| `scriptfile_fromfile` | function `scriptfile * scriptfile_fromfile(const char *)` | 0 | 1 | N | definition files |
| `scriptfile_getbraces` | function `int32_t scriptfile_getbraces(scriptfile *, char **)` | 0 | 1 | N | definition files |
| `scriptfile_getlinum` | function `int32_t scriptfile_getlinum(const scriptfile *, const char *)` | 0 | 0 | N | reached only through a macro (1 files). definition files |
| `scriptfile_getnumber` | function `int32_t scriptfile_getnumber(scriptfile *, int32_t *)` | 0 | 1 | N | definition files |
| `scriptfile_getstring` | function `int32_t scriptfile_getstring(scriptfile *, char **)` | 0 | 1 | N | definition files |
| `scriptfile_getsymbol` | function `int scriptfile_getsymbol(scriptfile *, int32_t *)` | 0 | 1 | N | definition files |
| `strllist` | type | 0 | 1 | N | host paths and definition files |
| `strllist::next` | field `struct strllist *` | 0 | 1 | N | host paths and definition files |
| `strllist::str` | field `char *` | 0 | 1 | N | host paths and definition files |
| `T_EOF` | enum constant = -2 | 0 | 1 | N | host paths and definition files |
| `tokenlist` | type `struct tokenlist` | 0 | 1 | N | host paths and definition files |
| `wildmatch` | function `int32_t wildmatch(const char *, const char *)` | 0 | 0 | N | reached only through a macro (2 files). wildcard match |
| `BMAX_PATH` | macro = `256` | 3 | 11 | C | 256 |

### sound

| Symbol | Kind and type | sim | shell | Disp. | Notes |
|---|---|---:|---:|---|---|
| `FX_EndLooping` | function `int FX_EndLooping(int)` | 0 | 3 | S |  |
| `FX_Init` | function `int FX_Init(int, int, int, void *)` | 0 | 1 | S |  |
| `FX_MUSIC_PRIORITY` | macro = `INT_MAX` | 0 | 1 | S |  |
| `FX_Ok` | enum constant = 0 | 0 | 1 | S |  |
| `FX_Play` | function `int FX_Play(char *, uint32_t, int, int, int, int, int, int, int, fix16_t, intptr_t)` | 0 | 1 | S |  |
| `FX_PlayLoopedRaw` | function `int FX_PlayLoopedRaw(char *, uint32_t, char *, char *, int, int, int, int, int, int, fix16_t, intptr_t)` | 0 | 3 | S |  |
| `FX_PlayRaw` | function `int FX_PlayRaw(char *, uint32_t, int, int, int, int, int, int, fix16_t, intptr_t)` | 0 | 2 | S |  |
| `FX_SetFrequency` | function `int FX_SetFrequency(int, int)` | 0 | 1 | S |  |
| `FX_SetPan` | function `int FX_SetPan(int, int, int, int)` | 0 | 3 | S |  |
| `FX_SetReverb` | function `void FX_SetReverb(int)` | 0 | 1 | S |  |
| `FX_SetReverbDelay` | function `void FX_SetReverbDelay(int)` | 0 | 1 | S |  |
| `FX_SetVolume` | function `void FX_SetVolume(int)` | 0 | 1 | S |  |
| `FX_Shutdown` | function `int FX_Shutdown()` | 0 | 1 | S |  |
| `FX_StopAllSounds` | function `int FX_StopAllSounds(bool)` | 0 | 4 | S |  |
| `FX_StopSound` | function `int FX_StopSound(int, bool)` | 0 | 3 | S |  |
| `MUSIC_Init` | function `int MUSIC_Init(int)` | 0 | 1 | S |  |
| `MUSIC_Ok` | enum constant = 0 | 0 | 1 | S |  |
| `MUSIC_PlaySong` | function `int MUSIC_PlaySong(char *, int, int, const char *)` | 0 | 1 | S |  |
| `MUSIC_SetVolume` | function `void MUSIC_SetVolume(int)` | 0 | 1 | S |  |
| `MUSIC_Shutdown` | function `int MUSIC_Shutdown()` | 0 | 1 | S |  |
| `MUSIC_StopSong` | function `int MUSIC_StopSong()` | 0 | 1 | S |  |
| `MUSIC_Update` | function `void MUSIC_Update()` | 0 | 2 | S |  |
| `AL_RegisterTimbreBank` | function `void AL_RegisterTimbreBank(uint8_t *)` | 0 | 1 | N | device set-up |
| `ASS_AutoDetect` | enum constant = -2 | 0 | 2 | N | device set-up |
| `FX_ErrorString` | function `const char * FX_ErrorString(int)` | 0 | 0 | N | reached only through a macro (1 files). device set-up |
| `FX_SetCallBack` | function `void FX_SetCallBack(void (*)(intptr_t))` | 0 | 1 | N | device set-up |
| `MIDI_GetDevice` | function `int MIDI_GetDevice()` | 0 | 1 | N | device set-up |
| `MUSIC_ErrorString` | function `const char * MUSIC_ErrorString(int)` | 0 | 0 | N | reached only through a macro (1 files). device set-up |

### misc

| Symbol | Kind and type | sim | shell | Disp. | Notes |
|---|---|---:|---:|---|---|
| `connecthead` | variable `int` | 11 | 4 | W | player chain; single player: 0. build-world.md#globals |
| `connectpoint2` | variable `int[16]` | 11 | 4 | W | player chain; single player: [0] = -1. build-world.md#globals |
| `myconnectindex` | variable `int` | 1 | 5 | W | local player index; 0 |
| `numplayers` | variable `int` | 1 | 3 | W | 1 |
| `current_verbosity_cutoff` | function `Verbosity current_verbosity_cutoff()` | 0 | 0 | S | reached only through a macro (10 files). log |
| `engineInit` | function `int32_t engineInit()` | 0 | 1 | S | engine start-up |
| `enginePreInit` | function `int32_t enginePreInit()` | 0 | 1 | S | engine start-up |
| `initprintf` | function `int initprintf(const char *, ...)` | 0 | 1 | S | log |
| `log` | function `void log(Verbosity, const char *, unsigned int, const char *, ...)` | 0 | 0 | S | reached only through a macro (10 files). log |
| `LOG_F` | macro(verbosity_name,...) | 2 | 8 | S | log |
| `OSD_Printf` | function `int OSD_Printf(const char *, ...)` | 1 | 3 | S | log |
| `Verbosity_ERROR` | enum constant = -2 | 0 | 0 | S | reached only through a macro (9 files). log |
| `Verbosity_INFO` | enum constant = 0 | 0 | 0 | S | reached only through a macro (4 files). log |
| `Verbosity_WARNING` | enum constant = -1 | 0 | 0 | S | reached only through a macro (2 files). log |
| `wm_msgbox` | function `int32_t wm_msgbox(const char *, const char *, ...)` | 1 | 1 | S | fatal error text |
| `AppProperName` | variable `const char *` | 1 | 1 | N |  |
| `bloodhack` | variable `int32_t` | 0 | 1 | N | renderer switch |
| `editstatus` | variable `int16_t` | 1 | 1 | N | always 0 in the game |
| `ENGINE_19960925` | enum constant = 19960925 | 0 | 1 | N | the compatibility mode Blood selects; fixed in build64 |
| `enginecompatibilitymode` | variable `int32_t` | 0 | 1 | N | fixed: the specs describe the mode Blood selects |
| `engineerrstr` | variable `const char *` | 0 | 1 | N |  |
| `engineUnInit` | function `void engineUnInit()` | 0 | 1 | N |  |
| `md4once` | function `void md4once(const unsigned char *, unsigned int, unsigned char *)` | 1 | 0 | N | map-hack key |
| `OSD_CaptureKey` | function `void OSD_CaptureKey(uint8_t)` | 0 | 1 | N | console |
| `OSD_Cleanup` | function `void OSD_Cleanup()` | 0 | 1 | N | console |
| `OSD_DispatchQueued` | function `void OSD_DispatchQueued()` | 0 | 2 | N | console |
| `OSD_Exec` | function `int OSD_Exec(const char *)` | 0 | 1 | N | console |
| `OSD_PROTECTED` | enum constant = 128 | 0 | 1 | N | console |
| `OSD_SetFunctions` | function `void OSD_SetFunctions(void (*)(int, int, char, int, int), void (*)(int, int, const char *, int, int, int), void (*)(int, int, int, int), int (*)(int), int (*)(int), void (*)(int, int), int32_t (*)(), void (*)(int))` | 0 | 1 | N | console |
| `OSD_SetLogFile` | function `void OSD_SetLogFile(const char *)` | 0 | 1 | N | console |
| `OSD_SetParameters` | function `void OSD_SetParameters(int, int, int, int, int, int, const char *, const char *, const char *, uint32_t)` | 0 | 1 | N | console |
| `OSD_SetVersion` | function `void OSD_SetVersion(const char *, int, int)` | 0 | 1 | N | console |
| `OSD_StripColors` | function `const char * OSD_StripColors(char *, const char *)` | 0 | 1 | N | console |
| `OSD_WriteAliases` | function `void OSD_WriteAliases(buildvfs_FILE)` | 0 | 1 | N | console |
| `OSD_WriteCvars` | function `void OSD_WriteCvars(buildvfs_FILE)` | 0 | 1 | N | console |
| `PrintBuildInfo` | function `void PrintBuildInfo()` | 0 | 1 | N |  |
| `s_buildRev` | variable `const char *` | 1 | 1 | N |  |
| `syncstate` | variable `char` | 0 | 1 | N | network |
| `system_getcvars` | function `void system_getcvars()` | 0 | 1 | N |  |
| `WM_MSGBOX_WINDOW` | macro | 1 | 1 | N |  |
| `wm_setapptitle` | function `void wm_setapptitle(const char *)` | 0 | 1 | N |  |
| `wm_ynbox` | function `int32_t wm_ynbox(const char *, const char *, ...)` | 0 | 1 | N |  |

C library, compiler and alias symbols (disposition `C`), with (sim, shell) file counts:

- C library / compiler: `__errno_location` (0, 4), `access` (0, 2), `atoi` (0, 1), `bsearch` (0, 1), `chdir` (0, 1), `close` (0, 1), `errno` (1, 3), `exit` (1, 1), `F_OK` (0, 2), `fclose` (1, 2), `fflush` (0, 2), `FILE` (2, 3), `fopen` (1, 2), `fprintf` (0, 1), `fread` (1, 0), `free` (0, 1), `fseek` (1, 1), `ftell` (1, 0), `function` (1, 0), `fwrite` (1, 2), `getcwd` (0, 1), `getenv` (0, 1), `int16_t` (1, 4), `INT32_MAX` (0, 1), `int32_t` (9, 22), `int64_t` (1, 1), `int8_t` (0, 1), `intptr_t` (0, 6), `isalnum` (0, 1), `isalpha` (0, 1), `isdigit` (0, 1), `isprint` (0, 1), `isspace` (0, 2), `isxdigit` (0, 1), `malloc` (0, 2), `max` (0, 4), `memcmp` (2, 3), `memcpy` (4, 10), `memmove` (1, 1), `memset` (7, 14), `min` (1, 4), `mkdir` (0, 1), `multiset` (1, 0), `NULL` (36, 22), `numeric_limits` (0, 1), `numeric_limits::max` (0, 1), `O_CREAT` (0, 1), `O_TRUNC` (0, 1), `O_WRONLY` (0, 1), `open` (0, 1), `printf` (0, 1), `putchar` (0, 1), `puts` (0, 1), `qsort` (0, 2), `realloc` (0, 1), `rename` (0, 1), `S_IFDIR` (0, 1), `S_IREAD` (0, 1), `S_IRWXU` (0, 1), `S_IWRITE` (0, 1), `SDL_DisplayMode` (0, 1), `SDL_DisplayMode::h` (0, 1), `SDL_DisplayMode::w` (0, 1), `SDL_GetDesktopDisplayMode` (0, 1), `SDL_Init` (0, 1), `SDL_INIT_VIDEO` (0, 1), `SDL_InitSubSystem` (0, 1), `SDL_MAJOR_VERSION` (0, 1), `SDL_WasInit` (0, 1), `SEEK_END` (1, 0), `SEEK_SET` (1, 2), `size_t` (0, 4), `snprintf` (1, 0), `sprintf` (2, 7), `sscanf` (1, 1), `stat` (0, 3), `stat::st_mode` (0, 1), `strcasecmp` (0, 5), `strcat` (0, 5), `strchr` (1, 3), `strcmp` (0, 4), `strcpy` (2, 8), `strerror` (0, 1), `strlen` (0, 9), `strncasecmp` (0, 2), `strncmp` (0, 1), `strncpy` (1, 4), `strnlen` (0, 1), `strrchr` (0, 1), `strtol` (0, 1), `strtoul` (0, 1), `tanf` (1, 1), `toupper` (0, 1), `UINT16_MAX` (0, 1), `uint16_t` (0, 2), `uint32_t` (6, 6), `uint64_t` (0, 2), `uint8_t` (1, 12), `uintptr_t` (1, 0), `va_list` (1, 1), `va_start` (1, 1), `vsprintf` (1, 1), `write` (0, 1).
- C++ operator of a clock or vector type; plain C arithmetic or struct assignment: `ClockTicks::operator int` (0, 14), `ClockTicks::operator+=` (0, 5), `ClockTicks::operator=` (0, 8), `operator!=` (0, 2), `operator*` (0, 1), `operator+` (0, 3), `operator-` (0, 3), `operator/` (0, 1), `operator<` (0, 5), `operator<=` (0, 2), `operator==` (0, 1), `operator>` (0, 3), `operator>=` (0, 3), `psky_t::operator=` (0, 1), `spritetypev7::operator=` (0, 1), `vec2::operator-` (0, 1), `vec2::operator=` (0, 2), `vec3::operator=` (0, 2).
- alias of a C library or compiler feature: `ALIGNED_FREE_AND_NULL` (0, 1), `append_ext_UNSAFE` (0, 1), `Bassert` (0, 1), `Bchdir` (0, 1), `Bclose` (1, 0), `Bclosedir` (0, 1), `BDIR` (0, 1), `Bdirent` (0, 1), `Bdirent::name` (0, 1), `Bexit` (0, 1), `Bfclose` (0, 1), `Bfflush` (1, 1), `BFILE` (0, 1), `Bfopen` (0, 1), `Bfprintf` (0, 1), `Bgethomedir` (0, 1), `Blrintf` (0, 1), `Bmemcmp` (0, 1), `Bmemcpy` (1, 1), `Bmemmove` (0, 1), `Bmemset` (1, 5), `Bmkdir` (0, 1), `BO_BINARY` (1, 0), `BO_CREAT` (1, 0), `BO_TRUNC` (1, 0), `BO_WRONLY` (1, 0), `Bopen` (1, 0), `Bopendir` (0, 1), `Breaddir` (0, 1), `BS_IREAD` (1, 0), `BS_IWRITE` (1, 0), `Bsnprintf` (0, 5), `Bsprintf` (1, 3), `bssize_t` (0, 2), `Bstat` (0, 3), `Bstrcasecmp` (0, 5), `Bstrcat` (1, 2), `Bstrchr` (0, 1), `Bstrcmp` (0, 2), `Bstrcpy` (2, 3), `Bstrlen` (2, 4), `Bstrncasecmp` (0, 2), `Bstrncpy` (3, 3), `Bstrrchr` (0, 1), `Btoupper` (1, 0), `Bwildmatch` (0, 2), `Bwrite` (1, 0), `CONSTEXPR` (1, 2), `debug_break` (1, 0), `DO_FREE_AND_NULL` (0, 1), one branch-prediction hint macro of the port (name withheld: it contains a project name the wall audit flags) (0, 2), `engineDestroyAllocator` (0, 1), `EXTERN_INLINE` (0, 1), `fallthrough__` (4, 3), `FALSE` (0, 3), `FORCE_INLINE` (0, 1), `native_t` (0, 2), `O_TEXT` (0, 1), `TRUE` (0, 2), `UNREFERENCED_PARAMETER` (6, 7), `UNUSED` (12, 2), `WITHKPLIB` (0, 2), `Xaligned_alloc` (0, 2), `xaligned_alloc` (0, 2), `Xaligned_free` (0, 1), `xaligned_free` (0, 2), `Xcalloc` (0, 3), `xcalloc` (0, 3), `Xfree` (1, 6), `xfree` (0, 7), `Xmalloc` (1, 1), `xmalloc` (0, 2), `Xstrdup` (0, 4), `xstrdup` (0, 4).
- byte order; the cart is big endian and the cook converts: `B_BIG_ENDIAN` (2, 4), `B_LITTLE16` (1, 0), `B_LITTLE32` (1, 2), `B_PASS16` (0, 1), `B_PASS32` (0, 3).
- small string/array helper: `ARRAY_SIZE` (0, 2), `ARRAY_SSIZE` (0, 2), `Bstrncpyz` (1, 2), `Bstrtolower` (0, 2), `Bstrupr` (1, 3).

## 7. Not verified

- The inventory was not cross-checked against a link map of the oracle
  binary; it relies on the parser's reference resolution.
- Uses in the 41 excluded files were deliberately not counted; a symbol
  used only there does not appear at all.
- The split into `sim` and `shell` files is this document's judgement of
  each file's role, not a property of the source.
- Dispositions are proposals for Main and the header owner.
