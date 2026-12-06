/* SPDX-License-Identifier: MIT */
/* Tile store reader and tile cache (docs/formats/n64-tiles.md,
 * docs/design/tile-cache.md). The `tiles` pool holds, in this order: the
 * lookup palettes, the bound tile set's directory and metadata, the Build
 * API's picsiz and gotpic arrays, the cache's own tables, and the arena
 * (gotpic is the renderer's to set, engine/render/rintern.h r_got).
 * The arena is one address-ordered chain of blocks; a piece takes the first
 * free block that fits, after evicting least recently used pieces until one
 * does. A piece used in the current frame is never evicted (the RDP may
 * still read it); the draw then uses the stand-in. A tile's second entry
 * (the surface version of a tile also drawn as a sprite) is cached under
 * piece number 255. Between frames the arena may be lent whole to
 * engine/save (b64_tiles_borrow): the cache then holds nothing and reads
 * nothing until it is given back. The pack's voxel model section
 * (n64-models.md) is resident after the tables when the pack has one; its
 * pictures are cached and drawn as tile numbers B64_TILE_MODEL_BASE and
 * up, like tiles. */
#include <string.h>
#include "b64/tiles.h"
#include "b64/pack.h"
#include "b64/io.h"
#include "b64/mem.h"
#include "b64/build.h"
#include "b64/res.h"
#include "b64/limits.h"
#include "b64/gpu.h"
#include "b64/code.h"
#include "engine/core/sys.h"
#include "engine/core/race.h"
#include "engine/core/log.h"
#include "engine/code/boot.h"
#include "engine/res/mapload.h"
#include "engine/res/tilesize.h"
#include "engine/res/tileint.h"
#include "build_id.h" /* B64_TEST */
/* Tile reads take at most this much of the frame's cart read budget; the
 * rest is for reads with a deadline (audio streams, b64_io_submit_first). */
#define TILE_READ_FRAME 24576u
#define NIL 0xffffu
#define MEMO 64u
#define SECOND_PIECE 255u
#define FLAG_SECOND 4u
/* Kept tiles (b64_tile_keep): their blocks leave the use order, marked by
 * KEPT in both links, so eviction never finds them. */
#define KEPT 0xfffeu
#define KEEP_TILES 256u
/* A piece's key in the cache: the tile number and the piece number, 255 for
 * a second entry's one piece. Shadow Warrior builds: version 2, the 2D
 * layer's full-resolution picture of a tile the bound half-resolution set
 * halves (n64-tiles.md 6), is kept under the tile number + 0x8000; its
 * small palettes as version 0 of that number. */
#if B64_SW
#define PKEY(version,piece) ((version)==1u ? SECOND_PIECE : (piece))
#define TKEY(tile,version) ((version)==2u ? (int32_t)((uint32_t)(tile)|0x8000u) : (tile))
#define VKEY(version) ((version)&1u)
#else
#define PKEY(version,piece) ((version) ? SECOND_PIECE : (piece))
#define TKEY(tile,version) (tile)
#define VKEY(version) (version)
#endif
enum { UNUSED, FREE, LOADING, READY };
static tile_cache_t tc;
/* Decoded directory entries of recently asked (tile, version): a frame asks
 * for the same few tiles many times. The source size is part of the key:
 * the game may resize a tile. */
typedef struct { int32_t tile; int16_t x, y; uint8_t version, ok, lo, hi; uint32_t offset; b64_tile_t t; } memo_t;
static memo_t memo[MEMO];
/* The map's kept tiles, outside `tc` (whose lines are placed for the
 * frame): pinned again after the arena is lent and given back. */
static struct { int32_t tile[KEEP_TILES]; uint32_t count, bytes; } keep;
/* The model section, outside `tc` as `keep`. */
static tile_models_t md;
static uint32_t pad16(uint32_t n) { return (n+15u)&~15u; }
static uint32_t pitch_of(unsigned format,unsigned width)
{ return format==B64_TILE_CI8 ? (width+7u)&~7u : (((width+1u)>>1)+7u)&~7u; }
/* Bytes before a piece's rows: a CI4 piece's index map; a CI8 piece of a
 * tile with transparent texels, the head naming their colour; in a sprite
 * version with transparent texels, also the piece's rectangle (CI4: 16
 * bytes more). */
static uint32_t head_of(const b64_tile_t *t)
{
 if(t->format==B64_TILE_CI4)return (t->flags&(B64_TILE_MASKED|B64_TILE_WRAPS))==B64_TILE_MASKED ? 32u : 16u;
 return t->format==B64_TILE_CI8 && (t->flags&B64_TILE_MASKED) ? 16u : 0u;
}
/* TMEM a piece's texels may fill: all of it without a palette. */
static uint32_t tmem_of(unsigned format) { return format==B64_TILE_I4 || format==B64_TILE_IA4 ? 4096u : 2048u; }
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0]<<24|(uint32_t)p[1]<<16|(uint32_t)p[2]<<8|p[3]; }
static uint32_t be16(const uint8_t *p) { return (uint32_t)p[0]<<8|p[1]; }
static void free_link(uint16_t i);
static void reset_arena(void)
{
 uint32_t i;
 /* A request's block is forgotten here: no read may still be landing in
  * the arena, and a finished one must not be published into it later;
  * nor may the GPU still be reading the last frame's pieces. */
 if(b64_io_pending())sys_error("tiles: arena reset while reads are pending");
 b64_gpu_finish();
 for(i=0;i<REQUESTS;++i)tc.req[i].state=B64_IO_IDLE;
 for(i=0;i<MEMO;++i)memo[i].tile=-1;
 for(i=0;i<BUCKETS;++i)tc.buckets[i]=NIL;
 for(i=0;i<BLOCKS;++i) { tc.blocks[i].state=UNUSED; tc.blocks[i].next=(uint16_t)(i+1<BLOCKS?i+1:NIL); }
 for(i=0;i<FREE_REGIONS;++i) { tc.free_first[i]=NIL; tc.free_max[i]=0; }
 tc.unused=1; tc.newest=tc.oldest=NIL;
 tc.blocks[0]=(block_t){0,0,(uint16_t)(tc.arena_bytes>>4),NIL,NIL,NIL,NIL,NIL,NIL,0,FREE};
 free_link(0);
 memset(tc.tlut_key,0,TLUTS*sizeof(*tc.tlut_key));
 tc.stats.resident_bytes=tc.stats.resident_pieces=0;
}
/* The state as the units' parts see it (engine/res/tileint.h). */
tile_cache_t *tiles_state(void) { return &tc; }
tile_models_t *tiles_models(void) { return &md; }
void tiles_reset_arena(void) { reset_arena(); }
void tiles_keep_clear(void) { keep.count=keep.bytes=0; }
/* Boot: code unit `init` (engine/res/init_tiles.c). */
void b64_tiles_boot(void)
{
 if(tc.booted || !b64_pack_present())return;
 (void)code_run("init",INIT_OP_TILES_BOOT);
}
/* A tile set's bind: code unit `mapload` (engine/res/mapload_tiles.c). */
void b64_tiles_bind(uint32_t tileset)
{
 if(tc.booted && tc.bound && tc.tileset==tileset)return;
 mapload_call.tileset=tileset;
 (void)code_run("mapload",MAPLOAD_OP_TILES_BIND);
}
uint32_t b64_tiles_bound(void) { return tc.bound ? tc.tileset : UINT32_MAX; }
/* A lookup's 256 TLUT entries under the active base palette. */
static const uint8_t *palette(unsigned pal)
{ return tc.tlut_base+512u*(pal<tc.lookups ? pal : 0u); }
/* A tile's second entry: binary search of the table after the entries. */
static const uint8_t *second_entry(int32_t tile)
{
 const uint8_t *table=tc.dir+16u+8u*tc.count; uint32_t lo=0,hi=be32(table);
 table+=8;
 while(lo<hi) {
  uint32_t mid=(lo+hi)/2u; int32_t at=(int32_t)((unsigned)table[12u*mid]<<8|table[12u*mid+1u]);
  if(at==tile)return table+12u*mid+4u;
  if(at<tile)lo=mid+1u; else hi=mid;
 }
 return NULL;
}
/* A model view's 12 bytes for its tile number, or NULL. */
static const uint8_t *model_view(int32_t tile)
{
 uint32_t v=(uint32_t)(tile-B64_TILE_MODEL_BASE);
 if(tile<B64_TILE_MODEL_BASE || v>=MODEL_VIEWS*md.count)return NULL;
 return md.records+MODEL_RECORD*(v/MODEL_VIEWS)+16u+MODEL_VIEW*(v%MODEL_VIEWS);
}
/* A tile with a picture the store lacks: the cook left it off this cart.
 * Counted (b64_tile_stats_t.absent); the first few are named. */
static void __attribute__((noinline)) absent(int32_t tile)
{
 if(tc.stats.absent++<8u)
  log_printf("res-miss: tile %ld of set %lu is not on this cart\n",(long)tile,(unsigned long)tc.tileset);
}
#if B64_SW
/* The full set's entry of a tile for the 2D layer (version 2): its slot,
 * else one read of 16 bytes of the cart's TDIR, behind at most the read in
 * flight, outside the frame's read budget (as engine/res/masks.c fetch).
 * Out of the hot code. */
__attribute__((noinline,cold)) static const uint8_t *layer_entry(int32_t tile)
{
 uint8_t *slot=tc.layer+16u*((uint32_t)tile&(LAYER_SLOTS-1u)); uint32_t at=16u+8u*(uint32_t)tile; b64_io_req_t r;
 if(be32(slot)==(uint32_t)tile+1u)return slot+8;
 memset(&r,0,sizeof(r)); r.dst=slot; r.offset=b64_pack_rom(&tc.full_dir,at&~15u); r.size=16;
 while(b64_io_submit_first(&r)==B64_IO_SUBMIT_BUSY)b64_io_pump();
 if(r.state!=B64_IO_QUEUED)sys_error("tiles: full entry of tile %ld rejected",(long)tile);
 while(r.state==B64_IO_QUEUED || r.state==B64_IO_ACTIVE) {
  if(b64_io_frame_bytes()>=B64_IO_FRAME)b64_io_frame();
  b64_io_pump();
 }
 if(r.state!=B64_IO_DONE)sys_error("tiles: full entry of tile %ld read failed",(long)tile);
 /* the entry is at byte 0 or 8 of the 16 read; it is kept at byte 8 */
 if(!(at&15u))memmove(slot+8,slot,8);
 slot[0]=(uint8_t)(((uint32_t)tile+1u)>>24); slot[1]=(uint8_t)(((uint32_t)tile+1u)>>16);
 slot[2]=(uint8_t)(((uint32_t)tile+1u)>>8); slot[3]=(uint8_t)((uint32_t)tile+1u);
 ++tc.stats.layer_reads;
 return slot+8;
}
#endif
static const memo_t *lookup(int32_t tile,unsigned version)
{
 memo_t *m; const uint8_t *e,*view=NULL; uint32_t word; int16_t x,y; b64_tile_t *d;
 if(!tc.bound || tile<0)return NULL;
 if((uint32_t)tile<tc.count) { x=tilesiz[tile].x; y=tilesiz[tile].y; }
 else if(!version && (view=model_view(tile))!=NULL) {
  /* A model view: its width, and the model's rows (record byte 0). */
  x=(int16_t)be16(view+8); y=(int16_t)be16(md.records+MODEL_RECORD*((uint32_t)(tile-B64_TILE_MODEL_BASE)/MODEL_VIEWS));
 } else return NULL;
 m=&memo[((uint32_t)tile*2u+version)&(MEMO-1u)];
 if(m->tile==tile && m->version==version && m->x==x && m->y==y)return m->ok ? m : NULL;
 m->tile=tile; m->version=(uint8_t)version; m->x=x; m->y=y; m->ok=0;
#if B64_SW
 e=view ? view : version==2u ? layer_entry(tile) : version ? second_entry(tile) : tc.dir+16u+8u*(uint32_t)tile;
#else
 e=view ? view : version ? second_entry(tile) : tc.dir+16u+8u*(uint32_t)tile;
#endif
 if(!e)return NULL;
 word=be32(e); d=&m->t;
 d->format=(uint8_t)(word>>28); d->flags=(uint8_t)((word>>24)&(B64_TILE_MASKED|B64_TILE_WRAPS|B64_TILE_POINT));
 d->version=(uint8_t)version;
 d->width=(uint16_t)b64_tile_size(e[6],(unsigned)x);
 d->height=(uint16_t)b64_tile_size(e[7],(unsigned)y);
 if(!d->width || !d->height)return NULL;
 if(d->format==B64_TILE_CI8 || d->format==B64_TILE_CI4)d->average=(uint16_t)(e[4]<<8|e[5]);
 else if(d->format==B64_TILE_I4 || d->format==B64_TILE_IA4) {
  /* The ramp's ends are source indices; the stand-in is their mean under
   * lookup 0 of base palette 0 (as the CI tiles' averages). */
  const uint8_t *p=tc.palettes+TLUT_AT(tc.lookups); unsigned a,b;
  m->lo=e[4]; m->hi=e[5];
  a=(unsigned)p[2u*m->lo]<<8|p[2u*m->lo+1u]; b=(unsigned)p[2u*m->hi]<<8|p[2u*m->hi+1u];
  d->average=(uint16_t)(((((a>>11)&31u)+((b>>11)&31u))/2u)<<11|((((a>>6)&31u)+((b>>6)&31u))/2u)<<6|
                        ((((a>>1)&31u)+((b>>1)&31u))/2u)<<1|1u);
 } else {
  if(d->format==B64_TILE_NONE)absent(tile);
  return NULL;
 }
 d->rows=(uint16_t)(tmem_of(d->format)/pitch_of(d->format,d->width));
 d->pieces=(uint16_t)((d->height+d->rows-1u)/d->rows);
 if(VKEY(version) && d->pieces!=1u)sys_error("tiles: second entry of tile %ld has %u pieces",(long)tile,d->pieces);
 m->offset=(word&0xffffffu)<<4; m->ok=1;
 return m;
}
int b64_tile_model(int32_t model,unsigned view,b64_tile_model_t *out)
{
 const uint8_t *r,*v; const memo_t *m; int32_t number;
 if(!md.records || model<0 || (uint32_t)model>=md.count || view>=MODEL_VIEWS)return 0;
 r=md.records+MODEL_RECORD*(uint32_t)model;
 if(!be16(r))return 0;
 number=B64_TILE_MODEL_BASE+(int32_t)MODEL_VIEWS*model+(int32_t)view;
 if(!(m=lookup(number,0)))return 0;
 v=r+16u+MODEL_VIEW*view;
 out->tile=m->t; out->number=number;
 out->anchor16=(int16_t)be16(v+10); out->middle16=(int16_t)be16(r+2); out->foot16=(int16_t)be16(r+4);
#if B64_SW
 out->width=(int32_t)be16(v+8); out->height=(int32_t)be16(r);
#endif
 return 1;
}
int32_t b64_tiles_model_of(int32_t tile)
{
 uint32_t lo=0,hi=md.tiles;
 if(tile<0 || tile>0xffff)return -1;
 while(lo<hi) {
  uint32_t mid=(lo+hi)/2u,at=be16(md.rows+4u*mid);
  if(at==(uint32_t)tile)return (int32_t)be16(md.rows+4u*mid+2u);
  if(at<(uint32_t)tile)lo=mid+1u; else hi=mid;
 }
 return -1;
}
#if B64_SW
/* The sky's version of a tile with a second entry: the first entry when
 * the second entry's row sets SKY_FIRST (bits, the row's bytes 2-3, bit 0:
 * n64-tiles.md 1, a large sky). Out of the hot code. */
__attribute__((noinline,cold)) static unsigned sky_version(int32_t tile)
{
 const uint8_t *e=second_entry(tile);
 return e && (e[-1]&1u) ? 0u : 1u;
}
#endif
/* The version drawn: the second entry (the surface version) of a tile that
 * has both, when a surface asks (B64_TILE_SKY: sky_version; a build without
 * Shadow Warrior has no large skies). B64_TILE_2D: version 2, the full
 * set's first entry, when the bound half-resolution set halves the tile. */
static unsigned version_of(int32_t tile,int surface)
{
 if(!surface || !tc.bound || tile<0 || (uint32_t)tile>=tc.count)return 0;
#if B64_SW
 if(surface==B64_TILE_2D)return tc.half_bits && (tc.half_bits[(uint32_t)tile>>3]>>(tile&7)&1u) ? 2u : 0u;
 if(!(tc.dir[16u+8u*(uint32_t)tile]&FLAG_SECOND))return 0;
 return surface==B64_TILE_SKY ? sky_version(tile) : 1u;
#else
 return (tc.dir[16u+8u*(uint32_t)tile]&FLAG_SECOND) ? 1u : 0u;
#endif
}
int b64_tile_info(int32_t tile,int surface,b64_tile_t *out)
{
 const memo_t *m=lookup(tile,version_of(tile,surface));
 if(!m)return 0;
 *out=m->t;
 return 1;
}
/* Bytes of a piece in the store and its offset from the tile's first piece. */
static uint32_t piece_extent(const b64_tile_t *t,unsigned piece,uint32_t *offset)
{
 uint32_t head=head_of(t),pitch=pitch_of(t->format,t->width);
 uint32_t rows=t->height-piece*t->rows;
 if(rows>t->rows)rows=t->rows;
 *offset=piece*pad16(head+t->rows*pitch);
 return pad16(head+rows*pitch);
}
static unsigned bucket_of(int32_t tile,unsigned piece) { return ((uint32_t)tile*37u+piece)&(BUCKETS-1u); }
static uint16_t find(int32_t tile,unsigned piece)
{
 uint16_t i=tc.buckets[bucket_of(tile,piece)];
 while(i!=NIL && (tc.blocks[i].tile!=tile || tc.blocks[i].piece!=piece))i=tc.blocks[i].chain;
 return i;
}
static void use_unlink(uint16_t i)
{
 block_t *b=&tc.blocks[i];
 if(b->newer!=NIL)tc.blocks[b->newer].older=b->older; else tc.newest=b->older;
 if(b->older!=NIL)tc.blocks[b->older].newer=b->newer; else tc.oldest=b->newer;
}
static void use_front(uint16_t i)
{
 block_t *b=&tc.blocks[i];
 b->newer=NIL; b->older=tc.newest;
 if(tc.newest!=NIL)tc.blocks[tc.newest].newer=i; else tc.oldest=i;
 tc.newest=i;
}
/* The free blocks, chained in address order through their use-order links
 * (a free block has no place in the use order): a miss looks at the free
 * blocks only, not at every block of the arena (measured on the cart: the
 * whole chain's walk on each eviction was 7.6 to 9.3% of the worst
 * campaign frames). The chain is cut into one list per 16 KiB region of
 * the arena, each with its largest block: a busy arena holds hundreds of
 * small free blocks (E6M9 tick 2562: 233, about 6,500 list steps in the
 * frame with one list), and a link walks one region's few, a search
 * skips every region with nothing large enough. */
static unsigned region_of(const block_t *b) { return b->offset>>FREE_REGION_SHIFT; }
static void free_link(uint16_t i)
{
 block_t *b=&tc.blocks[i]; unsigned r=region_of(b); uint16_t at=tc.free_first[r],before=NIL;
 while(at!=NIL && tc.blocks[at].offset<b->offset) { before=at; at=tc.blocks[at].newer; }
 b->older=before; b->newer=at;
 if(before!=NIL)tc.blocks[before].newer=i; else tc.free_first[r]=i;
 if(at!=NIL)tc.blocks[at].older=i;
 if(b->size16>tc.free_max[r])tc.free_max[r]=b->size16;
}
static void free_unlink(uint16_t i)
{
 block_t *b=&tc.blocks[i]; unsigned r=region_of(b);
 if(b->older!=NIL)tc.blocks[b->older].newer=b->newer; else tc.free_first[r]=b->newer;
 if(b->newer!=NIL)tc.blocks[b->newer].older=b->older;
 if(b->size16==tc.free_max[r]) {
  uint16_t at,most=0;
  for(at=tc.free_first[r];at!=NIL;at=tc.blocks[at].newer)if(tc.blocks[at].size16>most)most=tc.blocks[at].size16;
  tc.free_max[r]=most;
 }
}
/* Join the free block after free block i into i. */
static void merge_next(uint16_t i)
{
 block_t *b=&tc.blocks[i]; uint16_t n=b->next; unsigned r=region_of(b);
 if(n==NIL || tc.blocks[n].state!=FREE)return;
 free_unlink(n);
 b->size16=(uint16_t)(b->size16+tc.blocks[n].size16); b->next=tc.blocks[n].next;
 if(b->size16>tc.free_max[r])tc.free_max[r]=b->size16;
 if(b->next!=NIL)tc.blocks[b->next].prev=i;
 tc.blocks[n].state=UNUSED; tc.blocks[n].next=tc.unused; tc.unused=n;
}
/* Free block i: the free block that now holds its bytes. */
static uint16_t release(uint16_t i)
{
 block_t *b=&tc.blocks[i]; uint16_t *link=&tc.buckets[bucket_of(b->tile,b->piece)];
 while(*link!=i)link=&tc.blocks[*link].chain;
 *link=b->chain; use_unlink(i);
 if(b->state==READY) { tc.stats.resident_bytes-=(uint32_t)b->size16<<4; --tc.stats.resident_pieces; }
 b->state=FREE; b->tile=NIL; free_link(i);
 merge_next(i);
 if(b->prev!=NIL && tc.blocks[b->prev].state==FREE) { uint16_t p=b->prev; merge_next(p); return p; }
 return i;
}
/* Free block i, at least `need` 16-byte units, taken: the rest stays free. */
static uint16_t split(uint16_t i,uint32_t need)
{
 block_t *b=&tc.blocks[i]; uint16_t rest=tc.unused;
 free_unlink(i);
 if(b->size16>need && rest!=NIL) {
  block_t *r=&tc.blocks[rest];
  tc.unused=r->next;
  *r=(block_t){b->offset+(need<<4),0,(uint16_t)(b->size16-need),NIL,i,b->next,NIL,NIL,NIL,0,FREE};
  if(b->next!=NIL)tc.blocks[b->next].prev=rest;
  b->next=rest; b->size16=(uint16_t)need;
  free_link(rest);
 }
 return i;
}
/* A block of `need` 16-byte units, or NIL when nothing more may be
 * evicted: the first free block in address order that fits; else the
 * least recently drawn pieces are evicted until the free block one of
 * them joins fits (no other free block changed). */
static uint16_t take(uint32_t need,int evict)
{
 uint16_t i,victim; unsigned r;
 for(r=0;r<FREE_REGIONS;++r)
  if(tc.free_max[r]>=need)for(i=tc.free_first[r];;i=tc.blocks[i].newer)if(tc.blocks[i].size16>=need)return split(i,need);
 if(!evict)return NIL;
 for(;;) {
  for(victim=tc.oldest;victim!=NIL && tc.blocks[victim].state!=READY;victim=tc.blocks[victim].newer) { }
  if(victim==NIL || tc.blocks[victim].last==tc.frame)return NIL;
  i=release(victim); ++tc.stats.evictions; ++tc.stats.total_evictions;
  if(tc.blocks[i].size16>=need)return split(i,need);
 }
}
static uint16_t place(int32_t tile,unsigned piece,uint32_t bytes,int evict,uint8_t state)
{
 uint16_t i=take(bytes>>4,evict); block_t *b; unsigned bucket;
 if(i==NIL)return NIL;
 b=&tc.blocks[i]; bucket=bucket_of(tile,piece);
 b->tile=(uint16_t)tile; b->piece=(uint8_t)piece; b->state=state; b->last=tc.frame;
 b->chain=tc.buckets[bucket]; tc.buckets[bucket]=i; use_front(i);
 return i;
}
static void arrived(uint16_t i)
{
 block_t *b=&tc.blocks[i];
 b->state=READY; tc.stats.resident_bytes+=(uint32_t)b->size16<<4; ++tc.stats.resident_pieces;
}
void b64_tiles_frame(uint32_t frame)
{
 unsigned i;
 /* pieces the last frame drew may be evicted from now on (b64_gpu_finish) */
 b64_gpu_finish();
 tc.frame=frame;
 tc.stats.hits=tc.stats.misses=tc.stats.evictions=tc.stats.denied=0;
 tc.stats.frame_bytes=0;
 tc.stats.requests=tc.stats.request_bytes=tc.stats.arrived=tc.stats.arrived_bytes=0;
 for(i=0;i<REQUESTS;++i) {
  b64_io_req_t *r=&tc.req[i];
  if(r->state==B64_IO_FAILED)sys_error("tiles: cart read failed tile=%u",tc.blocks[tc.req_block[i]].tile);
  if(r->state!=B64_IO_DONE)continue;
  arrived(tc.req_block[i]); ++tc.stats.arrived; tc.stats.arrived_bytes+=r->size;
  r->state=B64_IO_IDLE;
 }
}
const uint8_t *b64_tiles_fade(unsigned pal)
{ return tc.palettes+FADE_AT+4u*(pal<tc.lookups ? pal : 0u); }
const uint8_t *b64_tiles_shade(unsigned pal)
{ return tc.palettes+SHADE_AT(tc.lookups)+256u*(pal<tc.lookups ? pal : 0u); }
const uint8_t *b64_tiles_base(unsigned palette)
{
 unsigned id=palette<BASE_IDS ? palette : 0u;
 if(!tc.booted)sys_error("tiles: base palette before boot");
 tc.variant=tc.palettes[VARIANT_AT+id];
 tc.tlut_base=tc.palettes+TLUT_AT(tc.lookups)+512u*tc.lookups*tc.variant;
 return tc.palettes+RECT_AT+4u*id;
}
/* The colours of a CI4 tile (16, its index map), of a ramp's ends (2) or of
 * a CI8 tile's transparent texels (1, its head) under one lookup: source
 * indices through the lookup palette of the active base palette; with
 * `clear`, entry 0 is the colour transparent texels take under the filter
 * and keeps alpha 0. Kept per (tile, version, lookup, base palette
 * variant); a slot is reused only when no draw of this frame names it. */
static const uint8_t *small_palette(int32_t tile,unsigned version,unsigned pal,const uint8_t *map,unsigned n,int clear)
{
 unsigned lookup=pal<tc.lookups ? pal : 0u;   /* below LOOKUPS_MAX: 6 bits */
 uint32_t key=((((uint32_t)tile<<1|version)<<6|lookup)<<4|tc.variant)+1u,slot=(key*2654435761u)>>24,probe;
 for(probe=0;probe<TLUTS;++probe,slot=(slot+1u)&(TLUTS-1u)) {
  uint8_t *out=tc.tluts+32u*slot;
  if(tc.tlut_key[slot]==key) { tc.tlut_frame[slot]=tc.frame; return out; }
  if(!tc.tlut_key[slot] || tc.tlut_frame[slot]!=tc.frame) {
   const uint8_t *source=palette(pal); unsigned i;
   B64_RACE_WRITE(out,32,"small palette");
   for(i=0;i<n;++i) { out[2*i]=source[2u*map[i]]; out[2*i+1]=source[2u*map[i]+1]; }
   if(clear)out[1]&=0xfeu;
   sys_cache_writeback(out,32);
   tc.tlut_key[slot]=key; tc.tlut_frame[slot]=tc.frame; return out;
  }
 }
 sys_error("tiles: more than %u small palettes in one frame",TLUTS);
}
/* m: the tile's memo entry, or NULL (looked up for a ramp's ends only). */
static void fill(int32_t tile,const b64_tile_t *t,const memo_t *m,unsigned pal,const block_t *b,b64_tile_piece_t *out)
{
 const uint8_t *data=tc.arena+b->offset; int masked=(t->flags&B64_TILE_MASKED)!=0;
 int rect=(t->flags&(B64_TILE_MASKED|B64_TILE_WRAPS))==B64_TILE_MASKED;
 switch(t->format) {
 case B64_TILE_CI4:
  out->tlut=small_palette(TKEY(tile,t->version),VKEY(t->version),pal,data,16,masked); out->texels=data+head_of(t);
  if(rect)out->rect=data+16;
  break;
 case B64_TILE_CI8:
  out->tlut=palette(pal); out->texels=data;
  if(masked) { out->edge=small_palette(TKEY(tile,t->version),VKEY(t->version),pal,data,1,1); out->texels=data+16; }
  if(rect)out->rect=data+8;
  break;
 default: {
  uint8_t ends[2];
  if(!m)m=lookup(tile,t->version);
  ends[0]=m->lo; ends[1]=m->hi; out->tlut=small_palette(TKEY(tile,t->version),VKEY(t->version),pal,ends,2,0); out->texels=data;
 }
 }
}
/* The section a store offset lies in: the cart's TEXL, or past ext_base a
 * custom map's own texels (docs/formats/n64-custom.md); *at becomes the
 * offset in it. Fatal for a piece past the store's end. */
static const b64_file_t *texel_part(uint32_t *at,uint32_t bytes,int32_t tile)
{
 const b64_file_t *f=&tc.texels;
 if(tc.ext.size && *at>=tc.ext_base) { *at-=tc.ext_base; f=&tc.ext; }
 if(*at>pad16(f->size) || bytes>pad16(f->size)-*at)sys_error("tiles: read of tile %ld past the store",(long)tile);
 return f;
}
/* Read a missing piece into a new block: the request slot, or -1 when it
 * is denied (no slot, over the frame's tile read budget, no room without
 * evicting a piece drawn this frame). `now`: ahead of every queued read
 * (b64_tile_use_now waits for it). */
static int request(const memo_t *m,int32_t tile,unsigned key,unsigned piece,int now)
{
 uint32_t part,bytes=piece_extent(&m->t,piece,&part),at; uint16_t i; unsigned slot; const b64_file_t *f;
 for(slot=0;slot<REQUESTS && tc.req[slot].state!=B64_IO_IDLE;++slot) { }
 if(slot==REQUESTS || tc.stats.request_bytes+bytes>TILE_READ_FRAME) { ++tc.stats.denied; return -1; }
 i=place(tile,key,bytes,1,LOADING);
 if(i==NIL) { ++tc.stats.denied; return -1; }
 memset(&tc.req[slot],0,sizeof(tc.req[slot]));
 tc.req[slot].dst=tc.arena+tc.blocks[i].offset;
 at=m->offset+part; f=texel_part(&at,bytes,tile);
 tc.req[slot].offset=b64_pack_rom(f,at);
 tc.req[slot].size=bytes;
 if(now ? b64_io_submit_first(&tc.req[slot]) : b64_io_submit(&tc.req[slot]))
  sys_error("tiles: read of tile %ld piece %u rejected",(long)tile,piece);
 tc.req_block[slot]=i;
 ++tc.stats.requests; tc.stats.request_bytes+=bytes;
 ++tc.stats.total_requests; tc.stats.total_bytes+=bytes;
 return (int)slot;
}
/* b64_tile_use past the lookup: `t` the tile's description, `m` its memo
 * entry or NULL (then looked up only for what needs it: a ramp's ends, a
 * missing piece's read). */
static int use(int32_t tile,const b64_tile_t *t,const memo_t *m,unsigned piece,unsigned pal,b64_tile_piece_t *out)
{
 uint16_t i; unsigned key=PKEY(t->version,piece);
 if(piece>=t->pieces)return 0;
#if !B64_SW
 /* (Shadow Warrior builds: the renderer sets gotpic, rintern.h r_got) */
 if((uint32_t)tile<tc.count)gotpic[tile>>3]|=(uint8_t)(1u<<(tile&7));
#endif
 i=find(TKEY(tile,t->version),key);
 if(i!=NIL) {
  block_t *b=&tc.blocks[i];
  if(b->last!=tc.frame) {
   b->last=tc.frame;
   if(b->older!=KEPT) { use_unlink(i); use_front(i); }
   if(b->state==READY) { ++tc.stats.hits; tc.stats.frame_bytes+=(uint32_t)b->size16<<4; }
   else { ++tc.stats.misses; ++tc.stats.total_misses; }
  }
  if(b->state!=READY)return 0;
  if(out)fill(tile,t,m,pal,b,out);
  return 1;
 }
 ++tc.stats.misses; ++tc.stats.total_misses;
 if(m || (m=lookup(tile,t->version))!=NULL)(void)request(m,TKEY(tile,t->version),key,piece,0);
 return 0;
}
int b64_tile_use(int32_t tile,unsigned version,unsigned piece,unsigned pal,b64_tile_piece_t *out)
{
 const memo_t *m;
 if(out)out->texels=out->tlut=out->edge=out->rect=NULL;
 if(tc.borrowed) { ++tc.stats.denied; return 0; }
 m=lookup(tile,version);
 return m ? use(tile,&m->t,m,piece,pal,out) : 0;
}
int b64_tile_use_info(int32_t tile,const b64_tile_t *t,unsigned piece,unsigned pal,b64_tile_piece_t *out)
{
 if(out)out->texels=out->tlut=out->edge=out->rect=NULL;
 if(tc.borrowed) { ++tc.stats.denied; return 0; }
 return use(tile,t,NULL,piece,pal,out);
}
int b64_tile_use_now(int32_t tile,unsigned version,unsigned piece,unsigned pal,b64_tile_piece_t *out)
{
 const memo_t *m; uint32_t part; unsigned key=PKEY(version,piece); int slot; b64_io_req_t *r;
 /* Resident, loading, not drawable, or over what the frame may still read
  * from the cart: as b64_tile_use (a miss is requested for the next frame). */
 if(tc.borrowed || find(TKEY(tile,version),key)!=NIL || !(m=lookup(tile,version)) || piece>=m->t.pieces ||
    b64_io_frame_bytes()+piece_extent(&m->t,piece,&part)>B64_IO_FRAME)
  return b64_tile_use(tile,version,piece,pal,out);
 out->texels=out->tlut=out->edge=out->rect=NULL;
 ++tc.stats.misses; ++tc.stats.total_misses;
 if((slot=request(m,TKEY(tile,version),key,piece,1))<0)return 0;
 /* Behind at most the read in flight. Should the frame's cart budget run
  * out first, it stays an ordinary request, published with the next frame. */
 r=&tc.req[slot];
 while(r->state==B64_IO_QUEUED || r->state==B64_IO_ACTIVE) {
  if(r->state==B64_IO_QUEUED && b64_io_frame_bytes()>=B64_IO_FRAME)return 0;
  b64_io_pump();
 }
 if(r->state!=B64_IO_DONE)sys_error("tiles: cart read failed tile=%ld",(long)tile);
 arrived(tc.req_block[slot]); ++tc.stats.arrived; tc.stats.arrived_bytes+=r->size; r->state=B64_IO_IDLE;
 tc.stats.frame_bytes+=(uint32_t)tc.blocks[tc.req_block[slot]].size16<<4;
 /* Drawn this frame already (place): no second count. */
 return b64_tile_use(tile,version,piece,pal,out);
}
void b64_tile_prefetch(int32_t tile,unsigned version)
{
 const memo_t *m; unsigned piece;
 if(tc.borrowed || !(m=lookup(tile,version)))return;
 for(piece=0;piece<m->t.pieces;++piece) {
  unsigned key=PKEY(version,piece);
  if(find(TKEY(tile,version),key)==NIL && request(m,TKEY(tile,version),key,piece,0)<0)return;
 }
}
int b64_tile_resident(int32_t tile,unsigned version)
{
 const memo_t *m; unsigned piece; uint16_t i;
 if(tc.borrowed || !(m=lookup(tile,version)))return 0;
 for(piece=0;piece<m->t.pieces;++piece) {
  i=find(TKEY(tile,version),PKEY(version,piece));
  if(i==NIL || tc.blocks[i].state!=READY)return 0;
 }
 return 1;
}
int b64_tile_preload(int32_t tile)
{
 uint32_t part,bytes,missing=0,loaded=0; unsigned piece,version,versions=1u+version_of(tile,1); uint16_t i;
 ++tc.stats.preloads;
 /* The bytes of the pieces not resident yet: what a refusal leaves out. */
 for(version=0;version<versions;++version) {
  const memo_t *m=lookup(tile,version);
  if(!m)continue;
  for(piece=0;piece<m->t.pieces;++piece)if(find(tile,version ? SECOND_PIECE : piece)==NIL)missing+=piece_extent(&m->t,piece,&part);
 }
 if(tc.borrowed) { ++tc.stats.preload_refused; tc.stats.preload_refused_bytes+=missing; return 0; }
 for(version=0;version<versions;++version) {
  const memo_t *m=lookup(tile,version);
  if(!m)continue;
  for(piece=0;piece<m->t.pieces;++piece) {
   unsigned key=version ? SECOND_PIECE : piece;
   if(find(tile,key)!=NIL)continue;
   bytes=piece_extent(&m->t,piece,&part);
   i=place(tile,key,bytes,0,LOADING);
   if(i==NIL) { ++tc.stats.preload_refused; tc.stats.preload_refused_bytes+=missing-loaded; return 0; }
   { uint32_t at=m->offset+part; const b64_file_t *f=texel_part(&at,bytes,tile); b64_pack_load_part(f,at,tc.arena+tc.blocks[i].offset,bytes); }
   arrived(i); tc.stats.total_bytes+=bytes; loaded+=bytes; tc.stats.preload_bytes+=bytes;
  }
 }
 return 1;
}
/* Pin every resident piece of both versions of a tile; the bytes pinned. */
static uint32_t pin(int32_t tile)
{
 uint32_t bytes=0; unsigned piece,version,versions=1u+version_of(tile,1); uint16_t i;
 for(version=0;version<versions;++version) {
  const memo_t *m=lookup(tile,version);
  if(!m)continue;
  for(piece=0;piece<m->t.pieces;++piece) {
   i=find(tile,version ? SECOND_PIECE : piece);
   if(i==NIL)continue;
   if(tc.blocks[i].older!=KEPT) { use_unlink(i); tc.blocks[i].older=tc.blocks[i].newer=KEPT; }
   bytes+=(uint32_t)tc.blocks[i].size16<<4;
  }
 }
 return bytes;
}
int b64_tile_keep(int32_t tile)
{
 uint32_t k,part,need=0; unsigned piece,version,versions;
 ++tc.stats.keeps;
 for(k=0;k<keep.count;++k)if(keep.tile[k]==tile)return 1;
 versions=1u+version_of(tile,1);
 for(version=0;version<versions;++version) {
  const memo_t *m=lookup(tile,version);
  if(!m)continue;
  for(piece=0;piece<m->t.pieces;++piece)need+=pad16(piece_extent(&m->t,piece,&part));
 }
 if(keep.count==KEEP_TILES || keep.bytes+need>B64_TILE_KEEP_BYTES) {
#if B64_TEST
  sys_error("tiles: keep of tile %ld over the map's bound (%lu tiles, %lu + %lu bytes)",(long)tile,
            (unsigned long)keep.count,(unsigned long)keep.bytes,(unsigned long)need);
#endif
  ++tc.stats.keep_refused; return 0;
 }
 if(tc.borrowed) {
  /* A map start inside a save or load (the arena lent): listed now, read
   * and pinned by b64_tiles_return with the others. */
  keep.tile[keep.count++]=tile; keep.bytes+=need;
  tc.stats.keep_bytes=keep.bytes;
  return 1;
 }
 if(!b64_tile_preload(tile)) {
  ++tc.stats.keep_refused; return 0;
 }
 keep.tile[keep.count++]=tile; keep.bytes+=pin(tile);
 tc.stats.keep_bytes=keep.bytes;
 return 1;
}
void b64_tiles_stats(b64_tile_stats_t *out) { *out=tc.stats; }
#if B64_SW
uint32_t b64_tiles_cooked_room(void) { return tc.bound ? (tc.meta_section+15u)&~15u : 0u; }
int b64_tiles_anims_changed(void)
{ return tc.bound && b64_crc32(0,(const uint8_t *)picanm,5u*(uint32_t)numtiles)!=tc.anim_crc; }
const picanm_t *b64_tiles_cooked(uint8_t *scratch,uint32_t bytes,uint32_t *count)
{
 if(!tc.bound || bytes<tc.meta_section || ((uintptr_t)scratch&15u))return NULL;
 b64_pack_load(B64_ID_TILEMETA+2u*tc.tileset,scratch,bytes);
 if(memcmp(scratch,"B64I",4) || be32(scratch+4)!=TILE_VERSION || be32(scratch+8)!=tc.count)
  sys_error("tiles: tile set %lu metadata read again",(unsigned long)tc.tileset);
 *count=tc.count;
 return (const picanm_t *)(const void *)(scratch+16u+((4u*tc.count+15u)&~15u));
}
#endif
uint8_t *b64_tiles_borrow(uint32_t *bytes)
{
 unsigned i;
 if(b64_gpu_in_frame())sys_error("tiles: borrow inside a frame");
 if(!tc.booted)sys_error("tiles: borrow before boot");
 if(tc.borrowed)sys_error("tiles: arena already borrowed");
 /* Every read in flight (the pieces', a sound stream's) lands before the
  * pieces' blocks are forgotten: past the frame's read budget, as a map
  * load does (b64_io_drain). */
 b64_io_drain();
 for(i=0;i<REQUESTS;++i)
  if(tc.req[i].state==B64_IO_FAILED)sys_error("tiles: cart read failed tile=%u",tc.blocks[tc.req_block[i]].tile);
 reset_arena();
 tc.borrowed=1; ++tc.stats.borrows;
 log_printf("tiles: arena lent bytes=%lu borrows=%lu\n",(unsigned long)tc.arena_bytes,(unsigned long)tc.stats.borrows);
 *bytes=tc.arena_bytes;
 return tc.arena;
}
void b64_tiles_return(void)
{
 if(!tc.borrowed)sys_error("tiles: return without borrow");
 if(b64_gpu_in_frame())sys_error("tiles: return inside a frame");
 b64_io_drain();
 reset_arena();
 tc.borrowed=0;
 /* The map's kept tiles are read again now, before the next frame draws. */
 {
  uint32_t k,bytes=0;
  for(k=0;k<keep.count;++k) {
   if(!b64_tile_preload(keep.tile[k]))sys_error("tiles: kept tile %ld does not fit after a return",(long)keep.tile[k]);
   bytes+=pin(keep.tile[k]);
  }
  keep.bytes=bytes;
 }
}
int b64_tiles_borrowed(void) { return tc.borrowed; }
