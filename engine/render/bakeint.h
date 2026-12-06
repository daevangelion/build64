/* SPDX-License-Identifier: MIT */
/* B64_BAKE=1 (the default): what the resident part of the static
 * sectors' cooked lists (engine/render/bake.c) shares with its code unit
 * `bake` (engine/render/bake_unit.c: the lists' reads and decodes, the
 * draw overlay's images, and in the cook's host build the bake itself).
 * The state is resident; the unit holds code and read-only data only. */
#ifndef B64_RENDER_BAKEINT_H
#define B64_RENDER_BAKEINT_H
#include <stdint.h>
#include "engine/render/rintern.h"
#include "engine/render/bake.h"
#include "b64/io.h"
#include "engine/res/lz.h"
#define UNIT 16u
#define ENTRIES 192u
#define UCODE_BYTES (6u*1024u)
#define DRAWS_MAX 512u
#define QUEUE_MAX 32u      /* sectors waiting for their lists, this frame's, nearest first */
#define FETCH_MAX 8u       /* cooked lists read or decoded at once */
/* Of them at most this many reads in engine/io's queue: its 16 requests
 * are the tile cache's 8 and the sound's 6 in flight, and these. */
#define READS_MAX 2u
#define AHEAD_AGE 30u      /* a read ahead evicts only sectors not drawn for this many frames */
/* The region's tables (bake.c r_bake_map), then the lists' units, then the
 * map's per-sector tables at the region's end (sized at map start: the
 * units are what they leave, at most UNITS). */
#define BAKE_TABLE_BYTES (23u*1024u)
#define UNITS ((BAKE_CACHE_BYTES-BAKE_TABLE_BYTES)/UNIT)
#define RESIDENT_MAX 512u  /* lists in the cache at once (the smallest takes 17 units) */
/* The lists' CPU per frame (BAKE_BUDGET=N on the make line), spent at the
 * frame's end (r_bake_work) in steps whose cost is estimated from the
 * steps measured before; a step is started only when its estimate ends
 * within the budget, a decode is split to fit. */
#ifndef B64_BAKE_BUDGET_US
#define B64_BAKE_BUDGET_US 1000
#endif
enum { ST_BAKE = 1, ST_STILL = 2, ST_DYNAMIC = 4, ST_FAIL = 8 };
/* Bounds of baked vertices relative to the sector's origin. */
typedef struct { int16_t x0, y0, x1, y1; int32_t z0, z1; } bbox_t;
/* A key: the surfaces whose live fields are read from one wall (or a flat):
 * same picture, shade, palette, panning and uv flags when baked. */
typedef struct {
 int16_t rep, picnum;     /* rep: the wall whose fields it reads, -1 floor, -2 ceiling */
 uint32_t live;           /* shade, pal, x and y panning at the bake */
 uint16_t cstat;          /* the uv flags of its walls, or the flat's stat */
 uint8_t ceiling, fresh;  /* fresh: pic, shade, pal, soff, toff hold the live values `seen` gave */
 bbox_t b;
 uint16_t surfaces, polys;
 int16_t soff, toff;      /* this frame: the panning's texture offsets */
 int16_t pic, shade;      /* this frame: the animated picture, the shade */
 /* anim: the cook's note that its picture was animated at the bake (the
  * draw reads picanm live, sw-sim.md 5.1); off: its lists no longer fit
  * (today's path) */
 uint8_t pal, anim, off, pad1;
 uint32_t seen;
} bkey_t;
/* A sub-list: a key's chunks of one piece. */
typedef struct {
 uint8_t key, piece; uint16_t nchunks;
 uint16_t first, csize;   /* first chunk (index into the size list), its byte offset in 16 B */
 b64_tile_t tile;         /* as baked */
 int16_t smin, smax, tmin, tmax;
 uint8_t wrap_s, wrap_t, pad[2];
} bgroup_t;
/* A sector's lists: one allocation, chunks first, then this record, its
 * keys, groups, per wall its key and parts (bits of PART_*: drawn from the
 * lists; << 4: absent for the heights hashed), per chunk its bytes. */
typedef struct {
 uint32_t stamp, ghash, mhash;
 int32_t ox, oy, oz;
 bbox_t b;                /* all keys' bounds */
 uint16_t sect, first_unit, units, nwalls;
 uint8_t nkeys, ngroups, flatkey[2];
 uint16_t nchunks, chunk_units;
} rec_t;
/* A sector listed in a view: its keys drawn from the lists (draw) and left
 * out of today's path (skip: drawn, or wholly past the reach), the
 * camera's translation of its origin. Per view: a sector seen in a view
 * through an opening and in the main view has an entry in each. */
typedef struct { rec_t *rec; uint64_t draw, skip; uint8_t near, pad[3]; int32_t qd, qs, rdrs, u0, vis2; } entry_t;
typedef struct {
 uint32_t sectors, drawn_keys, fallback_keys, culled_keys, waiting, dirty, failed, evictions;
 uint32_t draws, groups, runs, ahead, steps, refused;
 uint32_t sector_ticks, check_ticks, place_ticks, draw_ticks;   /* B64_BAKE_LOG: r_bake_sector's time, its check's and placement's; r_bake_until's */
 uint32_t seen_ticks, live_slow;                                /* B64_BAKE_LOG: placement's seen keys; key_live's full reads */
 uint32_t loads, load_bytes, decode_ticks, decode_max, unfit_cooked, fetches;   /* cooked lists installed, their stored bytes, decode time, reads */
 uint32_t kind_us[4];                                           /* the frame's end: per step kind, the worst step (us) */
} fstats_t;
/* A view's sub-list to draw, sorted by the items' key (render.c r_bake_key). */
typedef struct { uint32_t key; uint16_t entry, group; } bake_item_t;
/* A cooked list being read, then decoded in place and checked over the
 * frames' ends: its request, sector, the cache units it is read into (the
 * stream at the end of `room` bytes), its stored and raw bytes, its order
 * (oldest first), its decode; sect -1: free. */
enum { FS_READ, FS_DECODE, FS_CHECK };
typedef struct {
 b64_io_req_t req;
 b64_lz_t lz;
 int32_t sect; uint32_t unit, room, stored, raw, ahead, seq, phase;
} fetch_t;
/* The frame's end's step kinds and their cost per unit (us x 256 per byte
 * decoded, per wall checked, per list in the cache scanned, per sector
 * looked at ahead), measured. */
enum { K_DECODE, K_CHECK, K_START, K_AHEAD, KINDS };
typedef struct {
 int on, ucode_ready;
 int map_pending;          /* the map's unit op waits for the step-aside's end (r_bake_map_unit) */
 uint8_t *state;            /* [numsectors], the region's end: ST_* */
 uint16_t *rec_of;          /* [numsectors], the region's end: first unit + 1 of its record */
 uint32_t *ldir;            /* [numsectors][2], the region's end (ldir_area) when the map has lists: the cooked lists' offset in their section, stored << 16 | room / 16 (0: none) */
 uint32_t *ldir_area;
 uint32_t lists_rom;        /* the map's lists section in the ROM */
 uint8_t *cache;            /* the lists' units */
 uint32_t units;            /* this map's units (UNITS less the per-sector tables) */
 uint32_t *map;             /* [UNITS / 32]: units in use (units of them) */
 int16_t *resident;         /* [RESIDENT_MAX]: the sectors with lists in the cache, nresident of them, in address order */
 uint16_t *res_lo;          /* [RESIDENT_MAX]: their lists' first units */
 entry_t *entries;
 bake_item_t *draws;        /* [DRAWS_MAX]: the view's, ndraws of them, drawn up to next */
 uint32_t ndraws, next;
 int16_t *queue;            /* [QUEUE_MAX]: this frame's sectors waiting, nqueue of them */
 uint8_t *ucode;            /* the overlay's images, copied out of the unit */
 fetch_t *fetch;            /* [FETCH_MAX] */
 uint32_t nentries, used_units, nqueue, nresident, ring, ahead_at, seq;
 uint32_t rate[KINDS];      /* us x 256 per unit of each step kind */
 const entry_t *cur;        /* the sector r_bake_sector listed last */
 uint32_t bake_ticks;       /* this frame's */
 const uint8_t *published[8]; uint32_t npublished;
 fstats_t f;
} bake_state_t;
extern bake_state_t bk;
/* The cooked lists' records are the cart's own (big endian; the host's
 * reader swaps them): the same sizes on both. */
typedef char bake_rec_size[sizeof(rec_t)==56u && sizeof(bkey_t)==48u && sizeof(bgroup_t)==34u && sizeof(bbox_t)==16u ? 1 : -1];
static inline bkey_t *keys_of(rec_t *r) { return (bkey_t *)(void *)((uint8_t *)r+sizeof(rec_t)); }
static inline bgroup_t *groups_of(rec_t *r) { return (bgroup_t *)(void *)(keys_of(r)+r->nkeys); }
static inline uint8_t *wallkey_of(rec_t *r) { return (uint8_t *)(groups_of(r)+r->ngroups); }
static inline uint16_t *csize_of(rec_t *r) { return (uint16_t *)(void *)(((uintptr_t)(wallkey_of(r)+2u*r->nwalls)+1u)&~(uintptr_t)1u); }
static inline uint8_t *chunks_of(rec_t *r) { return bk.cache+(uint32_t)r->first_unit*UNIT; }
static inline uint32_t live_wall(const walltype *w)
{ return (uint32_t)(uint8_t)w->shade<<24|(uint32_t)w->pal<<16|(uint32_t)w->xpanning<<8|w->ypanning; }
static inline uint32_t live_flat(const sectortype *s,int ceiling)
{
 return ceiling ? (uint32_t)(uint8_t)s->ceilingshade<<24|(uint32_t)s->ceilingpal<<16|(uint32_t)s->ceilingxpanning<<8|s->ceilingypanning
                : (uint32_t)(uint8_t)s->floorshade<<24|(uint32_t)s->floorpal<<16|(uint32_t)s->floorxpanning<<8|s->floorypanning;
}
#define WALL_UV (CSTAT_WALL_BOTTOM_SWAP|CSTAT_WALL_ALIGN_BOTTOM|CSTAT_WALL_XFLIP|CSTAT_WALL_YFLIP)
#define FLAT_UV 0x7du
/* The lists' pack section of map m (docs/formats/n64-pack.md 2, 7). */
#define BAKE_LISTS_ID(core_section) (0x4000u+((core_section)-256u)/2u)
/* bake.c (resident) */
int bake_hashes(rec_t *r, uint32_t *g, uint32_t *m);
void bake_units_mark(uint32_t at, uint32_t n, int used);
void bake_drop(rec_t *r);
/* The lists in the cache in address order: the first of them whose first
 * unit is at or past `unit`. */
static inline uint32_t bake_resident_find(uint32_t unit)
{
 uint32_t a=0,b=bk.nresident;
 while(a<b) { uint32_t m=(a+b)/2u; if(bk.res_lo[m]<unit)a=m+1u; else b=m; }
 return a;
}
void bake_resident_add(const rec_t *r);
/* The lists against the world's geometry and texture fields and their
 * keys' pictures: 0 they fit; 1 the geometry changed; 2 the rest (bake.c). */
int bake_check(rec_t *r);
/* unit `bake`: ops, the argument a bake_op_t */
enum { BAKE_OP_MAP, BAKE_OP_LOAD, BAKE_OP_WORK, BAKE_OP_LOG };
typedef struct { uint32_t op; int32_t sect; rec_t *rec; const b64_render_stats_t *stats; uint32_t t0; } bake_op_t;
/* The overlay's images into `dst` (UCODE_BYTES) and registered; its id to
 * the back end (cart); nothing on the host. */
void bake_gpu_unit_init(uint8_t *dst, uint32_t room);
#endif
