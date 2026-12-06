/* SPDX-License-Identifier: MIT */
/* The Build API (docs/architecture.md section 8): the world tables, sprite
 * lists, sector queries, collision and integer math a Build game is written
 * against. Written from docs/specs/build-*.md; implemented in engine/world.
 * Public names (table fields, functions, globals) are the interface names
 * the specifications give; everything named build_* is build64's own.
 *
 * Nothing here is sized by the Build engine's compile-time maxima. The
 * tables are pointers bound once per map by build_bind_world(); the tile
 * metadata by build_bind_tiles(); the math tables by build_bind_tables().
 *
 * One deliberate extension to C99: the records overlay their coordinates
 * with a vector member and carry second names for some fields
 * (build-world.md, Types). That needs unnamed union members, which both
 * compilers of this project accept under -std=c99. A real vector member
 * (not a cast accessor) is what keeps `&sprite[i].xyz` safe under type-based
 * alias analysis.
 *
 * Inputs outside a function's domain (an index the bound tables do not
 * hold, a value the specifications exclude) never read or write outside
 * the tables. In the test build they are a fatal error naming the
 * function; in the shipping build they are counted
 * (build_domain_faults) and the function returns its failure result: -1
 * where it returns an index or a status, the result it gives for a
 * negative sector where the specification has one, 0 for a height, the
 * largest integer for a distance, and no change for a function that only
 * writes the tables. Mistakes in binding (missing or misaligned storage,
 * counts out of range, no list discipline) are fatal in every build. */
#ifndef B64_BUILD_H
#define B64_BUILD_H
#include <stdint.h>
#include <stddef.h>

#define B64_OVERLAY __extension__ union
#define B64_FIELDS __extension__ struct
#define B64_BUILD_ASSERT(name, condition) typedef char b64_build_assert_##name[(condition) ? 1 : -1]

/* ---- types (build-world.md) ---- */
typedef struct { int32_t x, y; } vec2_t;
typedef struct { int32_t x, y, z; } vec3_t;
typedef struct { int16_t x, y; } vec2_16_t;

/* 40 bytes. `type` is a second name of `lotag`, `fogpal` of `filler`. */
typedef struct {
 int16_t wallptr, wallnum;
 int32_t ceilingz, floorz;
 uint16_t ceilingstat, floorstat;
 int16_t ceilingpicnum, ceilingheinum;
 int8_t ceilingshade;
 uint8_t ceilingpal, ceilingxpanning, ceilingypanning;
 int16_t floorpicnum, floorheinum;
 int8_t floorshade;
 uint8_t floorpal, floorxpanning, floorypanning;
 uint8_t visibility;
 B64_OVERLAY { uint8_t filler; uint8_t fogpal; };
 B64_OVERLAY { int16_t lotag; int16_t type; };
 int16_t hitag;
 int16_t extra;
} sectortype;

/* 32 bytes. `xy` overlays x, y; `type` is a second name of `lotag`. */
typedef struct {
 B64_OVERLAY { B64_FIELDS { int32_t x, y; }; vec2_t xy; };
 int16_t point2, nextwall, nextsector;
 uint16_t cstat;
 int16_t picnum, overpicnum;
 int8_t shade;
 uint8_t pal, xrepeat, yrepeat, xpanning, ypanning;
 B64_OVERLAY { int16_t lotag; int16_t type; };
 int16_t hitag;
 int16_t extra;
} walltype;

/* 44 bytes. `xyz` overlays x, y, z; second names: `blend` (filler), `index`
 * (xvel), `inittype` (zvel), `type` (lotag), `flags` (hitag). */
typedef struct {
 B64_OVERLAY { B64_FIELDS { int32_t x, y, z; }; vec3_t xyz; };
 uint16_t cstat;
 int16_t picnum;
 int8_t shade;
 uint8_t pal, clipdist;
 B64_OVERLAY { uint8_t filler; uint8_t blend; };
 uint8_t xrepeat, yrepeat;
 int8_t xoffset, yoffset;
 int16_t sectnum, statnum;
 int16_t ang, owner;
 B64_OVERLAY { int16_t xvel; int16_t index; };
 int16_t yvel;
 B64_OVERLAY { int16_t zvel; int16_t inittype; };
 B64_OVERLAY { int16_t lotag; int16_t type; };
 B64_OVERLAY { int16_t hitag; int16_t flags; };
 int16_t extra;
} spritetype;

B64_BUILD_ASSERT(sector, sizeof(sectortype) == 40 && offsetof(sectortype, lotag) == 34 && offsetof(sectortype, extra) == 38);
B64_BUILD_ASSERT(wall, sizeof(walltype) == 32 && offsetof(walltype, point2) == 8 && offsetof(walltype, extra) == 30);
B64_BUILD_ASSERT(sprite, sizeof(spritetype) == 44 && offsetof(spritetype, cstat) == 12 && offsetof(spritetype, sectnum) == 24 && offsetof(spritetype, extra) == 42);

/* ceilingstat / floorstat */
enum { CSTAT_SECTOR_PARALLAX = 1, CSTAT_SECTOR_SLOPE = 2 };
/* wall cstat */
enum {
 CSTAT_WALL_BLOCK = 1, CSTAT_WALL_BOTTOM_SWAP = 2, CSTAT_WALL_ALIGN_BOTTOM = 4,
 CSTAT_WALL_XFLIP = 8, CSTAT_WALL_MASKED = 16, CSTAT_WALL_1WAY = 32,
 CSTAT_WALL_BLOCK_HITSCAN = 64, CSTAT_WALL_TRANSLUCENT = 128,
 CSTAT_WALL_YFLIP = 256, CSTAT_WALL_TRANS_FLIP = 512
};
/* sprite cstat */
enum {
 CSTAT_SPRITE_BLOCK = 1, CSTAT_SPRITE_TRANSLUCENT = 2, CSTAT_SPRITE_XFLIP = 4,
 CSTAT_SPRITE_YFLIP = 8, CSTAT_SPRITE_ALIGNMENT = 48,
 CSTAT_SPRITE_ALIGNMENT_FACING = 0, CSTAT_SPRITE_ALIGNMENT_WALL = 16,
 CSTAT_SPRITE_ALIGNMENT_FLOOR = 32, CSTAT_SPRITE_ONE_SIDED = 64,
 /* A list entry the game marks as a voxel model: `picnum` is the model
  * number (build-render.md 6.7); in the sprite table it is not used. */
 CSTAT_SPRITE_ALIGNMENT_SLAB = 48,
 CSTAT_SPRITE_YCENTER = 128, CSTAT_SPRITE_BLOCK_HITSCAN = 256,
 CSTAT_SPRITE_TRANSLUCENT_INVERT = 512, CSTAT_SPRITE_RESERVED3 = 4096,
 CSTAT_SPRITE_INVISIBLE = 32768
};

/* ---- the world tables ---- */
/* Status number of the free list and the last index of headspritestat. A
 * property of the status numbering, not a table size. */
#define MAXSTATUS 1024
/* Object codes pack an index in 14 bits (build-world.md, Limits). */
#define BUILD_MAXINDEX 16384

extern sectortype *sector; /* [numsectors] */
extern walltype *wall;     /* [numwalls + 1]; the entry after the last wall is kept zero */
extern spritetype *sprite; /* [build_spritepool] */
extern int16_t numsectors, numwalls;
extern int32_t Numsprites;        /* existing sprites */
extern int32_t build_spritepool;  /* P: sprite slots, 0..P-1 */
extern int16_t *headspritesect;   /* [numsectors + 1] */
extern int16_t *headspritestat;   /* [MAXSTATUS + 1]; [MAXSTATUS] is the free list */
extern int16_t *prevspritesect, *nextspritesect; /* [build_spritepool] */
extern int16_t *prevspritestat, *nextspritestat; /* [build_spritepool] */

/* Bit arrays, bit i at [i >> 3] & (1 << (i & 7)). */
#define bitmap_size(n) (((n) + 7) >> 3)
extern uint8_t *show2dsector; /* [bitmap_size(numsectors)] */
extern uint8_t *show2dwall;   /* [bitmap_size(numwalls)] */
extern uint8_t *show2dsprite; /* [bitmap_size(build_spritepool)] */
extern uint8_t *gotsector;    /* [bitmap_size(numsectors)]; view state */
extern int automapping;

/* Sprite list discipline (build-sprites.md section 2), chosen by the game
 * at start-up before the first map is bound: binding a map without a choice
 * is fatal, and so is changing the choice while a map is bound. */
enum {
 BUILD_LISTS_HEAD = 0, /* stock Build: insert at the head, prev of the head is -1 */
 BUILD_LISTS_TAIL = 1  /* insert at the tail, prev of the head is the tail, first-in first-out reuse */
};
void build_set_spritelists(int discipline);

/* Engine-call variant (docs/specs/sw-sim.md 3.6), with the rules of
 * build_set_spritelists: once at start-up, before the first map is bound;
 * fatal when changed with a map bound. BUILD_VARIANT_3DR, the engine of
 * both 3D Realms games (Shadow Warrior, Duke Nukem 3D: docs/specs/duke-sim.md
 * 3.1), changes exactly:
 * clipmove returns its object code as a signed 16-bit value (a wall w
 * gives w - 32768, a sprite i gives i - 16384), on its reversal exit
 * searches the sector with updatesector from the start sector, and keeps
 * 1,024 clip lines; the sector work lists of the collision functions take
 * every sector of the map (no 512 cap); neartag follows sw-sim.md 3.5;
 * alignment-48 sprites are ordinary input of hitscan, clipmove and
 * getzrange (never considered, not counted as domain faults); insertsprite
 * on a full sprite pool is a fatal error naming the pool (Blood: -1);
 * krand is the 3D Realms engine's generator (duke-sim.md 3.1: randomseed =
 * randomseed x 27,584,621 + 1, wrapping; the result its upper 16 bits). */
enum { BUILD_VARIANT_BLOOD = 0, BUILD_VARIANT_3DR = 1 };
void build_set_variant(int variant);

typedef struct {
 int32_t numsectors;
 int32_t numwalls;
 int32_t numsprites;  /* map sprites, already stored in sprite[0..numsprites-1] */
 int32_t spritepool;  /* P >= numsprites */
} build_counts_t;

/* Bytes of side storage the engine needs for a map of these counts (the six
 * list arrays, the four bit arrays and the sector queries' geometry
 * caches), a multiple of 16. */
uint32_t build_world_side_bytes(const build_counts_t *counts);

/* Bind the world tables: the one call the map loader makes per map, after
 * the records are in memory. Storage (map pool), all 16-byte aligned:
 *   sectors  numsectors * 40 bytes
 *   walls    (numwalls + 1) * 32 bytes; the engine zeroes the spare entry
 *   sprites  spritepool * 44 bytes; records at numsprites and above need
 *            not be initialised
 *   side     build_world_side_bytes(counts)
 * Sets the table globals and counts, clears the show2d and gotsector arrays
 * and builds the sprite lists as a map load leaves them
 * (build-sprites.md 4.6): every map sprite joins the sector list of its
 * stored sectnum and the status list of its stored statnum in index order;
 * every other slot goes to the free list in index order. The side storage
 * and the sprite records from numsprites up are zeroed first, so the bound
 * state does not depend on what the memory held. Counts outside the 14-bit
 * index range and storage that is not 4-byte aligned are a fatal error. */
void build_bind_world(const build_counts_t *counts, sectortype *sectors, walltype *walls, spritetype *sprites, void *side);
/* Forget the bound map (before its storage is released): the table
 * pointers become null and the counts 0. */
void build_unbind_world(void);

/* The caller changed wall points (wall[].x, .y) or the wall topology
 * (sector[].wallptr, .wallnum, wall[].point2) of the bound map. The sector
 * queries keep geometry caches built from the walls; every such write must
 * be followed by this call before the next engine call, or their results
 * may differ from the walls. build_bind_world makes it itself. Host builds
 * check every cache use against the live walls and stop naming the sector
 * when a write was not announced. */
void build_walls_moved(void);
/* The narrow form for a moved point: the caller changed wall[wallnum].x or
 * .y only. Drops the caches of that wall's sector alone (the point also
 * ends the wall before it, in the same sector); one call per wall written.
 * dragpoint makes it for every wall it moves. */
void build_wall_moved(int16_t wallnum);

/* An input outside a function's domain (see the top of this file): fatal in
 * the test build, counted otherwise. */
void build_domain_fault(const char *function);
uint32_t build_domain_faults(void);

/* ---- sprite lists (build-sprites.md) ---- */
void initspritelists(void);
int32_t insertsprite(int16_t sectnum, int16_t statnum);
int32_t deletesprite(int16_t spritenum);
int32_t changespritesect(int16_t spritenum, int16_t newsectnum);
int32_t changespritestat(int16_t spritenum, int16_t newstatnum);
int32_t setsprite(int16_t spritenum, const vec3_t *newpos);
/* setsprite with the sector searched by updatesectorz(x, y, z) from the
 * sprite's current sector (docs/specs/sw-sim.md 3.2): the position is
 * written first and stays when no sector is found (-1, lists unchanged);
 * a different sector moves the sprite with changespritesect. 0 otherwise. */
int32_t setspritez(int16_t spritenum, int32_t x, int32_t y, int32_t z);
/* Passive statuses (engine/world/sprites.c). The game declares that no
 * sprite whose statnum is `statnum` has CSTAT_SPRITE_BLOCK or
 * CSTAT_SPRITE_BLOCK_HITSCAN set at any engine call: it clears those bits
 * before a sprite moves onto that status and moves it off before setting
 * them. getzrange, clipmove and hitscan then do not visit such sprites when
 * their sprite mask (cliptype >> 16) has no other bit; the results are the
 * same, since the sprites fail the mask. The engine keeps, per sector, the
 * list of the other sprites in sector-list order, maintained by the list
 * functions above, in the side storage (build_world_side_bytes counts it).
 * Once per status at start-up, with build_set_spritelists, before the first
 * map is loaded; a status outside 0..MAXSTATUS-1, or a new status while a
 * map is bound, is fatal. Host builds walk the whole sector list as well
 * and stop naming the sprite when a skipped one matches the mask. */
void build_sprite_passive_status(int16_t statnum);
/* 1 when the game declared `statnum` passive (above), else 0. The
 * renderer takes such sprites (Blood's effects) as the ones it may leave
 * out of an over-budget frame first (docs/design/render.md 10). */
int build_sprite_status_passive(int16_t statnum);
/* The caller wrote the sprite lists (head/prev/next arrays) or
 * sprite[].sectnum or .statnum directly, as restoring a saved game does:
 * the engine rebuilds its per-sector lists of build_sprite_passive_status
 * from the sector lists. Before the next engine call. Host builds stop on
 * a walk whose per-sector list differs from its sector list. */
void build_sprites_restored(void);
/* Online client only (docs/design/net-qw.md 4.2.3-4.2.5, 9.4). After
 * build_bind_world: slots below `first_local` belong to the network;
 * insertsprite hands out only slots first_local..spritepool-1. Each
 * reserved slot is present (in its sector's chain and status list) or
 * absent (in no list, not on the free list); they start as bound. `keys`
 * (the caller's, [first_local], kept until the next bind) are the slots'
 * entry keys, which order the sector chains of reserved slots. */
void build_net_reserve(int32_t first_local, const uint32_t *keys);
/* Make reserved slot `index` present, or move it: into sectnum's chain at
 * the position keys[index] gives (the caller sets it first; chains ordered
 * by key, ascending: after the last member with a smaller key, found by a
 * scan from the tail) and into statnum's list; sets sprite[index].sectnum
 * and .statnum. Keeps the per-sector lists of passive statuses. Fatal for
 * an unreserved slot, a sector or status out of range. */
void build_net_sprite_set(int16_t index, int16_t sectnum, int16_t statnum);
/* Make reserved slot `index` absent: unlinked from both lists. */
void build_net_sprite_clear(int16_t index);
/* After a join image was written into the sprite table and keys: relink
 * every reserved slot from present[] (bit per slot) with the stored
 * sectnum and statnum, chains in key order; client slots go to the free
 * list in index order. Then the caller runs build_walls_moved; this
 * rebuilds the passive lists itself. */
void build_net_relink(const uint8_t *present);
/* 1 when the slot is a reserved slot that is present. */
int build_net_present(int16_t index);

/* ---- tile metadata (build-tiles.md) ---- */
typedef struct { uint8_t num; int8_t xofs, yofs; uint8_t sf; uint8_t extra; } picanm_t;
enum {
 PICANM_ANIMSPEED_MASK = 15, PICANM_ANIMTYPE_MASK = 192, PICANM_ANIMTYPE_OSC = 64,
 PICANM_ANIMTYPE_FWD = 128, PICANM_ANIMTYPE_BACK = 192
};
extern int32_t numtiles;      /* tile numbers are 0..numtiles-1 */
extern vec2_16_t *tilesiz;    /* [numtiles] */
extern picanm_t *picanm;      /* [numtiles] */
extern uint8_t *picsiz;       /* [numtiles] */
extern uint8_t *gotpic;       /* [bitmap_size(numtiles)]; view state */
/* The bound of the tile numbers is a run-time value here: an array a game
 * dimensioned with it has to move to a pool. The upper bound of the tile
 * numbers a game may create keeps the value the game code was written
 * against (30720 - 256), so its comparisons mean what they meant. */
#define MAXTILES (numtiles)
#define MAXUSERTILES 30464
/* Bind the tile tables (the tile module owns the storage; sizes 2-byte aligned). */
void build_bind_tiles(int32_t count, vec2_16_t *sizes, picanm_t *anims, uint8_t *picsizes, uint8_t *gotbits);
/* Recompute picsiz[picnum] from tilesiz[picnum]. */
void tileUpdatePicSiz(int32_t picnum);
/* The texel query the simulation makes (build-tiles.md section 5): 1 when
 * texel (x, y) of the tile is transparent in the source art. The tile
 * module provides the function; it must not depend on what the tile cache
 * holds (architecture open issue O1). The game picks the texel from an
 * approximate hit point, so x or y outside the tile occurs in play: such a
 * texel is opaque (0) and is counted (build_texel_outside), in every
 * build. A tile number outside the tables, or no bound function, is an
 * input outside the domain; its result is opaque. */
typedef int32_t (*build_texel_fn)(int32_t tilenum, int32_t x, int32_t y);
void build_bind_texel(build_texel_fn query);
int32_t build_texel_transparent(int32_t tilenum, int32_t x, int32_t y);
uint32_t build_texel_outside(void);

/* ---- integer math (build-math.md) ---- */
/* Bind the math tables, all in the platform's byte order:
 *   sines    2048 x int16: the sine table (the first 4096 bytes of the
 *            player's tables.dat)
 *   arctans  640 x int16: the arctangent table (the next 1280 bytes)
 *   roots    4096 x uint16: T(i) of build-math.md#ksqrt; build_sqrt_table()
 *            fills it
 * The cook writes them as one resident section; the loader binds it. All
 * three 2-byte aligned. */
void build_bind_tables(const int16_t *sines, const int16_t *arctans, const uint16_t *roots);
void build_sqrt_table(uint16_t roots[4096]);
extern const int16_t *sintable; /* [2048] */

int32_t getangle(int32_t xvect, int32_t yvect);
int32_t ksqrt(uint32_t num);
void rotatepoint(vec2_t pivot, vec2_t p, int16_t daang, vec2_t *p2);
uint32_t Bcrc32(const void *data, int length, uint32_t crc);

extern int32_t randomseed;
/* build-math.md#krand; in BUILD_VARIANT_3DR the 3D Realms generator. */
int32_t krand(void);
/* State of wrand: simulation state, to be hashed and saved with the game. */
extern uint32_t build_wrandstate;
int32_t wrand(void);
void wsrand(int seed);

/* -2147483648 has no absolute value: outside the domain, result 2147483647. */
static inline int32_t klabs(int32_t a)
{
 if (a == INT32_MIN) { build_domain_fault("klabs"); return INT32_MAX; }
 return a < 0 ? -a : a;
}
static inline int ksgn(int32_t a) { return (a > 0) - (a < 0); }
/* The two distance approximations of the 3D Realms games' utility library
 * (docs/specs/duke-sim.md 6.1), over the absolute differences, shifts of
 * non-negative 32-bit values. 2D: x >= y after a swap, t = y + (y >> 1),
 * x - (x >> 5) - (x >> 7) + (t >> 2) + (t >> 6). 3D: x >= y and x >= z
 * after two swaps, t = y + z, x - (x >> 4) + (t >> 2) + (t >> 3). */
static inline uint32_t build_absdiff(int32_t d) { return d < 0 ? 0u - (uint32_t)d : (uint32_t)d; }
static inline int32_t build_dist2d(int32_t dx, int32_t dy)
{
 uint32_t x = build_absdiff(dx), y = build_absdiff(dy), t;
 if (x < y) { t = x; x = y; y = t; }
 t = y + (y >> 1);
 return (int32_t)(x - (x >> 5) - (x >> 7) + (t >> 2) + (t >> 6));
}
static inline int32_t build_dist3d(int32_t dx, int32_t dy, int32_t dz)
{
 uint32_t x = build_absdiff(dx), y = build_absdiff(dy), z = build_absdiff(dz), t;
 if (x < y) { t = x; x = y; y = t; }
 if (x < z) { t = x; x = z; z = t; }
 t = y + z;
 return (int32_t)(x - (x >> 4) + (t >> 2) + (t >> 3));
}
static inline int32_t mulscale(int32_t a, int32_t b, int32_t n)
{ return (int32_t)(((int64_t)a * b) >> (n & 255)); }
static inline int32_t dmulscale(int32_t a, int32_t b, int32_t c, int32_t d, int32_t n)
{ return (int32_t)(((int64_t)a * b + (int64_t)c * d) >> (n & 255)); }
static inline int32_t divscale(int32_t a, int32_t b, int32_t n)
{ return (int32_t)(((int64_t)a * ((int64_t)1 << (n & 255))) / b); }
static inline int32_t scale(int32_t a, int32_t b, int32_t c)
{ return (int32_t)(((int64_t)a * b) / c); }
static inline int32_t roundscale(int32_t a, int32_t b, int32_t c)
{ return (int32_t)(((int64_t)a * b + c / 2) / c); }
static inline int32_t tabledivide32(int32_t n, int32_t d) { return n / d; }
static inline int64_t tabledivide64(int64_t n, int64_t d) { return n / d; }
#define tabledivide32_noinline tabledivide32
#define B64_SCALES(n) \
static inline int32_t mulscale##n(int32_t a, int32_t b) \
{ return (int32_t)(((int64_t)a * b) >> n); } \
static inline int32_t dmulscale##n(int32_t a, int32_t b, int32_t c, int32_t d) \
{ return (int32_t)(((int64_t)a * b + (int64_t)c * d) >> n); } \
static inline int32_t tmulscale##n(int32_t a, int32_t b, int32_t c, int32_t d, int32_t e, int32_t f) \
{ return (int32_t)(((int64_t)a * b + (int64_t)c * d + (int64_t)e * f) >> n); } \
static inline int32_t divscale##n(int32_t a, int32_t b) \
{ return (int32_t)(((int64_t)a * ((int64_t)1 << n)) / b); }
B64_SCALES(1) B64_SCALES(2) B64_SCALES(3) B64_SCALES(4) B64_SCALES(5) B64_SCALES(6) B64_SCALES(7) B64_SCALES(8)
B64_SCALES(9) B64_SCALES(10) B64_SCALES(11) B64_SCALES(12) B64_SCALES(13) B64_SCALES(14) B64_SCALES(15) B64_SCALES(16)
B64_SCALES(17) B64_SCALES(18) B64_SCALES(19) B64_SCALES(20) B64_SCALES(21) B64_SCALES(22) B64_SCALES(23) B64_SCALES(24)
B64_SCALES(25) B64_SCALES(26) B64_SCALES(27) B64_SCALES(28) B64_SCALES(29) B64_SCALES(30) B64_SCALES(31) B64_SCALES(32)
#undef B64_SCALES

/* 16.16 fixed point (build-math.md#fix16); the float conversions are not
 * provided: no floating point in the simulation. */
typedef int32_t fix16_t;
#define fix16_one ((fix16_t)65536)
/* A compile-time constant only: the conversion is folded by the compiler
 * and never executes. An argument that is not a constant does not compile
 * (the bit-field below has no constant width). */
#define F16(x) ((fix16_t)((x) >= 0 ? ((x) * 65536.0 + 0.5) : ((x) * 65536.0 - 0.5)) * \
 (fix16_t)(sizeof(struct { int constant_only : __builtin_constant_p(x) ? 8 : -1; }) != 0))
static inline fix16_t fix16_from_int(int a) { return (fix16_t)((uint32_t)a * 65536u); }
static inline int fix16_to_int(fix16_t a)
{ return a >= 0 ? (int32_t)((uint32_t)a + 32768u) / 65536 : (int32_t)((uint32_t)a - 32768u) / 65536; }
static inline fix16_t fix16_min(fix16_t a, fix16_t b) { return a < b ? a : b; }
static inline fix16_t fix16_max(fix16_t a, fix16_t b) { return a > b ? a : b; }
static inline fix16_t fix16_clamp(fix16_t x, fix16_t lo, fix16_t hi) { return x < lo ? lo : x > hi ? hi : x; }
static inline fix16_t fix16_sadd(fix16_t a, fix16_t b)
{ int64_t s = (int64_t)a + b; return s > INT32_MAX ? INT32_MAX : s < INT32_MIN ? INT32_MIN : (fix16_t)s; }
static inline fix16_t fix16_ssub(fix16_t a, fix16_t b)
{ int64_t s = (int64_t)a - b; return s > INT32_MAX ? INT32_MAX : s < INT32_MIN ? INT32_MIN : (fix16_t)s; }
fix16_t fix16_sdiv(fix16_t a, fix16_t b);

/* ---- clocks and players (build-world.md) ---- */
typedef int32_t ClockTicks;
#define CLOCKTICKSPERSECOND 120
extern ClockTicks totalclock;
extern int connecthead, connectpoint2[16], myconnectindex, numplayers;

/* ---- sector queries (build-collision.md) ---- */
int32_t inside(int32_t x, int32_t y, int16_t sectnum);
void updatesector(int32_t x, int32_t y, int16_t *sectnum);
void updatesectorz(int32_t x, int32_t y, int32_t z, int16_t *sectnum);
int32_t getceilzofslope(int16_t sectnum, int32_t x, int32_t y);
int32_t getflorzofslope(int16_t sectnum, int32_t x, int32_t y);
void getzsofslope(int16_t sectnum, int32_t x, int32_t y, int32_t *ceilz, int32_t *florz);
void alignceilslope(int16_t sectnum, int32_t x, int32_t y, int32_t z);
void alignflorslope(int16_t sectnum, int32_t x, int32_t y, int32_t z);
int32_t nextsectorneighborz(int16_t sectnum, int32_t refz, int16_t topbottom, int16_t direction);
int32_t sectorofwall(int16_t wallnum);
int32_t lastwall(int16_t point);
void dragpoint(int16_t wallnum, int32_t x, int32_t y, uint8_t flags);
int32_t getwalldist(vec2_t in, int32_t wallnum);
int32_t getwalldistpoint(vec2_t in, int32_t wallnum, vec2_t *out);
int32_t getsectordist(vec2_t in, int32_t sectnum, vec2_t *out); /* out may be null */

/* ---- collision (build-collision*.md) ---- */
#define CLIPMASK0 0x00010001u
#define CLIPMASK1 0x01000040u
typedef struct {
 B64_OVERLAY { B64_FIELDS { int32_t x, y, z; }; vec3_t xyz; };
 int16_t sprite, wall, sect;
} hitdata_t;
extern vec2_t hitscangoal;          /* default (536870911, 536870911) */
extern int32_t clipmoveboxtracenum; /* default 3 */

int32_t clipinsidebox(vec2_t xy, int32_t wallnum, int32_t walldist);
int32_t clipinsideboxline(int32_t x, int32_t y, int32_t x1, int32_t y1, int32_t x2, int32_t y2, int32_t walldist);
int32_t rintersect(int32_t x1, int32_t y1, int32_t z1, int32_t vx, int32_t vy, int32_t vz,
 int32_t x3, int32_t y3, int32_t x4, int32_t y4, int32_t *intx, int32_t *inty, int32_t *intz);
int32_t rayintersect(int32_t x1, int32_t y1, int32_t z1, int32_t vx, int32_t vy, int32_t vz,
 int32_t x3, int32_t y3, int32_t x4, int32_t y4, int32_t *intx, int32_t *inty, int32_t *intz);
int32_t lintersect(int32_t x1, int32_t y1, int32_t z1, int32_t x2, int32_t y2, int32_t z2,
 int32_t x3, int32_t y3, int32_t x4, int32_t y4, int32_t *intx, int32_t *inty, int32_t *intz);
/* The movement functions take the position as three integers (the original
 * argument lists; the port the game code comes from calls them *_old). */
void getzrange(int32_t x, int32_t y, int32_t z, int16_t sectnum, int32_t *ceilz, int32_t *ceilhit,
 int32_t *florz, int32_t *florhit, int32_t walldist, uint32_t cliptype);
int32_t clipmove(int32_t *x, int32_t *y, int32_t *z, int16_t *sectnum, int32_t xvect, int32_t yvect,
 int32_t walldist, int32_t ceildist, int32_t flordist, uint32_t cliptype);
int32_t pushmove(int32_t *x, int32_t *y, int32_t *z, int16_t *sectnum,
 int32_t walldist, int32_t ceildist, int32_t flordist, uint32_t cliptype);
int32_t hitscan(const vec3_t *sv, int16_t sectnum, int32_t vx, int32_t vy, int32_t vz,
 hitdata_t *hitinfo, uint32_t cliptype);
int32_t cansee(int32_t x1, int32_t y1, int32_t z1, int16_t sect1,
 int32_t x2, int32_t y2, int32_t z2, int16_t sect2);
void neartag(int32_t xs, int32_t ys, int32_t zs, int16_t sectnum, int16_t ange,
 int16_t *neartagsector, int16_t *neartagwall, int16_t *neartagsprite, int32_t *neartaghitdist,
 int32_t neartagrange, uint8_t tagsearch, int32_t (*skip_sprite)(int32_t spritenum));

/* Scratch for the clip line list of clipmove (build-collision-clipmove.md
 * 2.2): `bytes` of 4-byte aligned memory, 18 bytes per line, at least 768
 * lines (13,824 bytes; fewer is fatal at this call). A full list ignores
 * further lines exactly as the specified limit of 4096 does; when that
 * happens short of 4096 the result can differ from the specification's,
 * and the call is counted. */
void build_bind_clipscratch(void *memory, uint32_t bytes);
/* The most lines any clipmove call has asked for since boot, and the number
 * of calls that asked for more than the bound scratch holds. */
uint32_t build_clipline_peak(void);
uint32_t build_clipline_overflows(void);
#endif
