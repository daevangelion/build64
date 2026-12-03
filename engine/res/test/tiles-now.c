/* SPDX-License-Identifier: MIT */
/* Scene-test source: the tile cache's same-frame reads for the 2D layer
 * (b64_tile_use_now, docs/design/tile-cache.md 3) against a real tile store.
 * Not part of any normal build:
 *
 *   B64_PACK=<a map pack> B64_SCENE_TEST_SOURCES=engine/res/test/tiles-now.c \
 *     test/run/scene.sh --host engine/res/test/tiles-now.route
 *
 * Run once the scene's map is loaded (b64_scene_test_map, engine/test/
 * scene3d.c), before its first frame; leaves one line in the engine log,
 * which the scene observes, and drops every piece it read. Checks:
 *   1. an absent piece is read and drawable in the frame that asks for it;
 *   2. with the arena full, frame after frame every piece drawn so far is
 *      drawn again, then absent pieces are read now until refused: no read
 *      evicts a piece drawn in its frame (each keeps its texels), and once
 *      nothing undrawn is left a read is refused with nothing read;
 *   3. reads stop at the frame's tile read budget (24 KiB): the piece that
 *      would pass it is refused unread and read in the next frame.
 * Without this source the log line is absent and the scene fails. */
#include <string.h>
#include "b64/tiles.h"
#include "b64/io.h"
#include "b64/build.h"
#include "engine/core/log.h"
#define TILE_BUDGET 24576u
#define DRAWN_MAX 8192u
#define FRAMES_MAX 256u
typedef struct { int32_t tile; uint8_t version, piece; const uint8_t *texels; } drawn_t;
static drawn_t drawn[DRAWN_MAX];
static uint32_t ndrawn;
static unsigned checks, failed;
static uint32_t frame=0x40000000u;
static void check(int ok,const char *what)
{
 ++checks;
 if(!ok) { ++failed; log_printf("tiles-now: FAIL %s\n",what); }
}
static void next_frame(void) { b64_io_frame(); b64_tiles_frame(++frame); }
static b64_tile_stats_t stats(void) { b64_tile_stats_t s; b64_tiles_stats(&s); return s; }
static void remember(int32_t tile,unsigned version,unsigned piece,const uint8_t *texels)
{
 check(ndrawn<DRAWN_MAX,"room to record a drawn piece");
 if(ndrawn==DRAWN_MAX)return;
 drawn[ndrawn].tile=tile; drawn[ndrawn].version=(uint8_t)version; drawn[ndrawn].piece=(uint8_t)piece;
 drawn[ndrawn].texels=texels; ++ndrawn;
}
/* The next tile after `from` to draw: CI8 of at least 128x128 cooked
 * texels (16 KiB). A frame may draw only 256 tiles that need a small
 * palette (CI4; CI8 with transparent texels): large CI8 tiles fill the
 * arena with few of those. */
static int32_t drawable_after(int32_t from,b64_tile_t *t)
{
 int32_t tile;
 for(tile=from+1;tile<numtiles;++tile)
  if(b64_tile_info(tile,0,t) && t->pieces && t->format==B64_TILE_CI8 && (uint32_t)t->width*t->height>=16384u)return tile;
 return -1;
}
/* Every piece recorded so far drawn again: resident, same texels. */
static void redraw(const char *what)
{
 uint32_t i; b64_tile_piece_t got; int ok=1;
 for(i=0;i<ndrawn;++i)
  ok&=b64_tile_use(drawn[i].tile,drawn[i].version,drawn[i].piece,0,&got) && got.texels==drawn[i].texels;
 check(ok,what);
}
static void run(void)
{
 int32_t tile,probe,refused=-1; uint32_t f,n; b64_tile_t t; b64_tile_piece_t got; b64_tile_stats_t a,b;
 int no_room=0;
 /* 1. */
 next_frame();
 probe=drawable_after(-1,&t);
 check(probe>=0,"a tile to read");
 if(probe<0)return;
 a=stats();
 check(b64_tile_use_now(probe,t.version,0,0,&got) && got.texels,"an absent piece drawn in its first frame");
 b=stats();
 check(b.arrived==a.arrived+1 && b.requests==a.requests+1 && b.misses==a.misses+1,"counted as a miss, a request, an arrival");
 check(b64_tile_use(probe,t.version,0,0,&got) && got.texels,"resident afterwards");
 b64_io_drain(); b64_tiles_drop();
 /* 2. Whole tiles until the arena refuses one; the pieces of the version
  * b64_tile_info gives drawn and recorded (the other version, and the
  * refused tile's pieces read before the refusal, stay undrawn). */
 next_frame();
 for(tile=drawable_after(-1,&t);tile>=0;tile=drawable_after(tile,&t)) {
  unsigned p;
  if(!b64_tile_preload(tile)) { refused=tile; break; }
  for(p=0;p<t.pieces;++p) { (void)b64_tile_use(tile,t.version,p,0,&got); remember(tile,t.version,p,got.texels); }
 }
 check(refused>=0,"the arena fills");
 if(refused<0)return;
 for(f=0,tile=refused;f<FRAMES_MAX && !no_room && tile>=0;++f) {
  next_frame();
  redraw("every piece drawn so far still resident: none evicted in a frame that drew it");
  for(n=0;;++n) {
   int ok;
   if((tile=drawable_after(tile,&t))<0)break;
   a=stats();
   ok=b64_tile_use_now(tile,t.version,0,0,&got);
   b=stats();
   check(b.request_bytes<=TILE_BUDGET,"within the tile read budget");
   if(ok) {
    check(b.arrived==a.arrived+1 && got.texels!=NULL,"read and drawn now");
    remember(tile,t.version,0,got.texels);
    redraw("a read now evicted no piece drawn this frame");
    continue;
   }
   check(b.denied==a.denied+1 && b.requests==a.requests && b.arrived==a.arrived && !got.texels,"refused, nothing read");
   /* The first read of a frame refused: no budget spent, so no room. */
   no_room=n==0;
   --tile;   /* asked again next frame */
   break;
  }
 }
 check(no_room,"a full arena of pieces drawn refuses a read");
 b64_io_drain(); b64_tiles_drop(); ndrawn=0;
 /* 3. */
 next_frame();
 for(tile=-1,n=0;n<512;++n) {
  uint32_t spent;
  if((tile=drawable_after(tile,&t))<0)break;
  a=stats();
  if(b64_tile_use_now(tile,t.version,0,0,&got)) {
   b=stats();
   check(b.arrived==a.arrived+1 && b.request_bytes>a.request_bytes && b.request_bytes<=TILE_BUDGET,"read within the budget");
   continue;
  }
  b=stats(); spent=b.request_bytes;
  check(b.denied==a.denied+1 && b.requests==a.requests && b.arrived==a.arrived && !got.texels,"past the budget: refused unread");
  next_frame();
  check(b64_tile_use_now(tile,t.version,0,0,&got) && got.texels,"the refused piece read in the next frame");
  check(spent+stats().request_bytes>TILE_BUDGET,"it would have passed the budget");
  break;
 }
 check(n<512 && tile>=0,"the budget refuses");
 b64_io_drain(); b64_tiles_drop();
}
void b64_scene_test_map(void)
{
 run();
 log_printf("tiles-now: checks=%u failed=%u\n",checks,failed);
}
