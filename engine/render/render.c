/* SPDX-License-Identifier: MIT */
/* The frame (docs/design/render.md sections 2, 3, 5): flood the sectors
 * the camera can see, list their surfaces per tile piece, sort the list so
 * each piece is loaded into TMEM once, generate and submit the geometry. */
#include <string.h>
#include "engine/render/rintern.h"
#include "engine/render/split.h"
#include "b64/mem.h"
#include "b64/io.h"
#include "b64/snd.h"
#include "b64/code.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"
#include "engine/ui/msg.h"
#if defined(B64_BAKE) || defined(B64_BAKE_LOG)
#include "engine/render/bake.h"
#endif
#define VIS_MAX 512u
#define QUEUE_MAX 1024u
#define ITEM_MAX 3072u
#define SPRITE_MAX 384u
#define SPANS 4
#define FLOOD_STEPS 4096u
#define PORTAL_MAX 4u
#define SPAN_SLOTS 1024u  /* a power of two (256 recomputed 2,117 of CP03 tick 5's 9,051 wall visits) */
enum { K_WALL, K_FLAT, K_SPRITE, K_SKY, K_NONE };
enum { SUBMIT_ALL, SUBMIT_SKY, SUBMIT_WORLD };
/* near: the nearest depth of the openings it was seen through, in GOV_BIN
 * map units (the governor's histogram, 0 for the camera's sector);
 * queued: 1 + the flood queue position of its entry not yet taken, else 0 */
typedef struct { int16_t sect; uint8_t n,near; int16_t lo[SPANS],hi[SPANS]; uint16_t queued; } vis_t;
typedef struct { int16_t sect,lo,hi; } portal_t;
/* An item is its sort key (keys[], apart: the sort reads keys alone) and
 * this record. h: a wall's kept heights (walls.c r_wall_keep), a floor's
 * or ceiling's columns (r_flat_draw), else 0xffff */
typedef struct { uint16_t a,b; uint8_t kind,part; uint16_t h; } item_t;
typedef struct { uint16_t link; int16_t lo,hi; } opening_t;
rframe_t rf;
/* Per-frame scratch, sized by the limits above: from the `render` pool row
 * at boot (b64_render_boot), not in the resident image. */
static vis_t *vis;
static portal_t *queue;
static item_t *items;
static rspr_t *kept;      /* [SPRITE_MAX]: tsprite[i]'s surface as collected */
static uint32_t *keys;
static uint16_t *order;
static spritetype *tsprite;
static opening_t *openings;
static uint32_t nvis,nitems,nsprites,head,count,nopenings;
/* b64_render_warm: the pieces a surface asks for are read now, whole tiles,
 * instead of requested. */
static int warming;
/* Pieces this collection asked for, direct mapped by picture and piece:
 * asked again within the frame, b64_tile_use changes nothing (a resident
 * or loading piece is already marked drawn this frame; a refused read is
 * refused again: request slots and the frame's read budget only fill, and
 * every piece it could evict has been drawn), only the refusal counts.
 * A picture's sprites and walls come many to a frame. Cleared when a
 * collection starts. */
#define ASKED 16u
static uint32_t asked[ASKED];
/* A wall's columns and openness found in the current flood, by wall index. */
/* state: bit 0 seen, bits 1-2 open (0 no, 1 yes, 2 not yet asked). Walls < 32,768 (MAXWALLS 16,384). */
typedef struct { int16_t wall; uint8_t flood, state; int16_t left, right; } span_t;
static span_t *spans;    /* [SPAN_SLOTS] */
static uint8_t floods;   /* 0 is never a flood's: the slots are cleared when it wraps */
static b64_render_hooks_t hooks;
void b64_render_set_hooks(const b64_render_hooks_t *h) { if(h)hooks=*h; else memset(&hooks,0,sizeof(hooks)); }
/* Per-map scratch (map pool). */
static uint16_t *slot_of;   /* [numsectors]: 1 + index into vis[] this frame, else 0 */
static uint8_t *wall_seen;  /* bit per wall */
static uint16_t *link_of;   /* [2 * numsectors]: floor, ceiling: 1 + index into the map's links, else 0 */
static uint8_t *mirror_bits; /* bit per wall: a mirror or a window (a link with B64_LINK_MIRROR, _WINDOW) */
#if B64_SW
/* 1 on a version 5 (Shadow Warrior) map: the flood stops at a mirror or
 * window wall although it has a sector behind it (sw-view.md 5.2). 0 on
 * Blood's version 4 maps, whose flood is unchanged (E2M4's mirror wall
 * 3838 has `cstat` 0 and no oracle evidence that it closes). */
static uint8_t mirrors_close;
/* link_of's value for a floor or ceiling the overlap view draws nothing of
 * (sw-view.md 3.2 step 4): no view through it, no flat, no sky. */
#define LINK_NONE 0xffffu
/* Table values the frame's game view changed for the views they apply to,
 * restored in reverse order (sw-view.md 3.6, 4.4): surface overrides and
 * the overlap view's far surfaces. The simulation never sees them: they
 * are written and restored within b64_render_frame. The store comes from
 * the map pool at its first use (a Blood map never takes it). */
#define SAVE_MAX 64u
typedef struct { int16_t sect; uint16_t link; int16_t picnum, heinum; uint16_t stat, ceiling; int32_t z; uint8_t xpan, ypan; } saved_t;
static saved_t *saved;
static uint32_t nsaved;
/* The overlap view the frame's own view needs: the columns of the openings
 * of its side it sees (none: lo >= hi). */
static struct { int16_t lo,hi; } over;
#else
#define mirrors_close 0   /* a build without Shadow Warrior: Blood's maps only */
#endif
#if B64_TILE_VIEWS
/* Tiles drawn by the game's tile views (TV cameras, sw-view.md 5.4): each
 * a B64_GPU_TARGET square picture from the map pool (8 KiB, at its first
 * view), shown for the tile from then on. `drawing`: the one being drawn
 * (a view does not show its own picture), -1 none. */
#define TARGET_MAX 4u
static struct { int16_t tile; uint16_t *pixels; } targets[TARGET_MAX];
uint32_t r_ntargets;
static int32_t drawing=-1;
#endif
/* The sector the last frame's flood started in (-1 none yet on this map),
 * and whether this map has logged a camera found in no sector. */
static int16_t last_start;
static uint8_t start_logged;
/* The mirror line of the view being drawn (rf.flip): A, B - A and the sign
 * of the side the main camera (the room) is on. */
static struct { int32_t ax,ay,dx,dy,room; } plane;
/* 1 when (x, y) lies strictly behind the mirror (on the reflected camera's
 * side): nothing there can show in the reflection. Out of line and cold,
 * as everything only a mirror's view runs: inlined into collect it grew the
 * render window (docs/design/render.md 8). */
static int behind(int32_t x,int32_t y)
{
 int64_t s=(int64_t)plane.dx*(y-plane.ay)-(int64_t)plane.dy*(x-plane.ax);
 return plane.room>0 ? s<0 : s>0;
}
__attribute__((noinline,cold)) static int wall_behind(int32_t w)
{ return behind(wall[w].x,wall[w].y) && behind(wall[wall[w].point2].x,wall[wall[w].point2].y); }
__attribute__((noinline,cold)) static int sprite_behind(const spritetype *spr)
{ return behind(spr->x,spr->y); }
/* The render row's first buffer starts on this D-cache set whatever the
 * row's base (docs/design/render.md section 8): every per-frame buffer
 * (strips, corners, band sets, height slots) then keeps its sets against
 * the stack's on every image layout. The pad costs at most 8 KiB of the
 * row. */
#define RENDER_SET 0x680u
void b64_render_boot(void)
{
 b64_mem_stats_t row; uint32_t pad;
 b64_mem_stats(B64_MEM_render,&row);
 pad=(uint32_t)(RENDER_SET-((uintptr_t)row.base+((row.used+15u)&~15u)))&0x1fffu;
 if(pad)(void)b64_mem_alloc(B64_MEM_render,pad);
 vis=b64_mem_alloc(B64_MEM_render,VIS_MAX*sizeof(*vis));
 queue=b64_mem_alloc(B64_MEM_render,QUEUE_MAX*sizeof(*queue));
 items=b64_mem_alloc(B64_MEM_render,ITEM_MAX*sizeof(*items));
 keys=b64_mem_alloc(B64_MEM_render,ITEM_MAX*sizeof(*keys));
 order=b64_mem_alloc(B64_MEM_render,ITEM_MAX*sizeof(*order));
 tsprite=b64_mem_alloc(B64_MEM_render,SPRITE_MAX*sizeof(*tsprite));
 openings=b64_mem_alloc(B64_MEM_render,PORTAL_MAX*sizeof(*openings));
 r_geom_boot(); r_flats_boot(); r_walls_boot();
 /* after the buffers placed by RENDER_SET's measurement, which keep their sets */
 r_bands_boot();
 spans=b64_mem_alloc(B64_MEM_render,SPAN_SLOTS*sizeof(*spans));
 memset(spans,0,SPAN_SLOTS*sizeof(*spans));
 r_hold_boot();
 /* split screen's per-view governor state (r_split, rintern.h) */
 r_split.views=b64_mem_alloc(B64_MEM_render,B64_RENDER_VIEWS*sizeof(*r_split.views));
 r_split.hists=b64_mem_alloc(B64_MEM_render,R_GOV_HIST_WORDS*sizeof(*r_split.hists));
 b64_msg_boot();   /* the message lines are drawn with the 2D layer */
 rf.vp_h=B64_HEIGHT; rf.vp_shift=-1;
 /* last: 12 KiB among the buffers before moved theirs by half the D-cache
  * (the data placement model's transfers per posed frame +19%) */
 kept=b64_mem_alloc(B64_MEM_render,SPRITE_MAX*sizeof(*kept));
 r_reach_reset();
}
void *r_items_scratch(uint32_t *bytes)
{
 if(!items)sys_error("render: 2D batch before b64_render_boot");
 *bytes=ITEM_MAX*sizeof(*items);
 return items;
}
int32_t b64_render_animate(int32_t picnum,int32_t clock)
{
 int32_t frames,i,k;
 if(picnum<0 || picnum>=numtiles)return picnum;
 frames=picanm[picnum].num;
 if(!frames || !(picanm[picnum].sf&PICANM_ANIMTYPE_MASK))return picnum;
 /* build-render.md 8.3 */
 i=clock>>(picanm[picnum].sf&PICANM_ANIMSPEED_MASK);
 switch(picanm[picnum].sf&PICANM_ANIMTYPE_MASK) {
 case PICANM_ANIMTYPE_OSC: k=i%(2*frames); return picnum+(k<frames ? k : 2*frames-k);
 case PICANM_ANIMTYPE_FWD: return picnum+i%(frames+1);
 default: return picnum-i%(frames+1);
 }
}
/* The governor (docs/design/render.md 10): two reaches, one for sprites
 * and one, at least as far, for every other surface but the sky (a far
 * plane with a fog over its last quarter taking the level 64 steps
 * darker, to each surface's shade-63 colour). It follows the previous
 * frame's estimated time (estimate(): a count model of the whole frame,
 * done_us, fitted to the cart's 2,776 campaign frames of 15 ms or more
 * on CP03, CP07, CP09, E1M1, E1M3, E2M1, E3M8, E4M5 and E4M9 at m6-int-4
 * 201772e, rms 1.8 ms; between 25 and 40 ms the frame exceeds it by up
 * to 2.6 ms in nine frames of ten, E1M3 by 3.1; the build-time model
 * before it left out the 2D layer and the frame's setup, 3-4 ms, and let
 * E1M3 hold the extension at 34-37 ms) and where that time lay: sprites by
 * their depth (gov_sprites), every other surface by the depth of the
 * nearest opening its sector was seen through (gov_hist). Over
 * GOV_EXT_US the surfaces' reach gives up its extension past GOV_MIN,
 * to the near edge of the farthest bins that held the excess (to
 * GOV_MIN itself, without fog, when every bin past GOV_MIN's goes); over
 * GOV_HIGH_US the sprites' reach then drops the same way for what that
 * left (not below GOV_SPRITE_MIN). The surfaces' reach never comes
 * nearer than GOV_MIN, the far
 * plane before RenderFix's (Main: never lose what that renderer drew; a
 * 16,384 floor cut CP03's library facade from its opening view). Under
 * GOV_LOW_US the sprites' reach widens by a sixteenth a frame up to the
 * surfaces', then both up to GOV_CAP (Main: wider views turned into
 * one-frame spikes when the camera turned to a dear scene; E2M1's
 * distant shore needs about 33,000). The extension is a bonus that never
 * takes a frame over the 33.3 ms target (Main): GOV_EXT_US is the target
 * less the model's error in nine frames of ten, GOV_LOW_US 3 ms under it
 * (two widening steps), and give_up() applies it within the frame that
 * would. A map starts both at GOV_START
 * (the far plane the frame times were budgeted with) and from its
 * warming flood's estimate (no polygons yet: one per surface). Counts,
 * not times: the host and the cart reach the same reaches, and nothing
 * here reaches the simulation. */
#define GOV_HIGH_US 40000u
#define GOV_EXT_US 30700u
#define GOV_LOW_US 27700u
#define GOV_MIN 22000        /* map units */
#define GOV_SPRITE_MIN 8192  /* map units */
#define GOV_START 22000  /* map units */
#define GOV_CAP 44000    /* map units */
#define GOV_BIN 1024u  /* map units */
#define GOV_BINS R_GOV_BINS
#define GOV_BASE_US 7859u  /* the model's fixed part, in no bin */
#define GOV_SECTOR 188u  /* the model's weights; a surface with its polygons */
#define GOV_SURFACE 156u
static int32_t gov_reach,gov_sprite;
/* The governor's limits as the frame uses them: the constants above for
 * one view (lim_single); for several the split unit's (engine/render/views.c). */
static const r_limits_t lim_single={GOV_MIN,GOV_CAP,GOV_START,GOV_MIN,GOV_SPRITE_MIN,GOV_HIGH_US,GOV_EXT_US,GOV_LOW_US,1,4,{188,96,43,0}};
static r_limits_t lim={GOV_MIN,GOV_CAP,GOV_START,GOV_MIN,GOV_SPRITE_MIN,GOV_HIGH_US,GOV_EXT_US,GOV_LOW_US,1,4,{188,96,43,0}};
/* The polygons and surfaces of the last frames, each frame's weight 3/4 of
 * the next one's (give_up()'s polygons per surface: frames with few
 * surfaces, a wall filling the view, weigh little), never taken under the
 * model's 1.4 polygons per surface ((GOV_SURFACE - 96) / 43, GOV_PPI in
 * 256ths): CP09 tick 257 turns from a wall (3 surfaces, 0.5 polygons
 * each) to 158 surfaces. */
#define GOV_PPI 357u
static uint32_t gov_us,gov_polys,gov_surfaces,gov_hist[GOV_BINS],gov_sprites[GOV_BINS];
const r_gov_t r_gov={&lim,&lim_single,GOV_BASE_US,&gov_reach,&gov_sprite,&gov_us,&gov_polys,&gov_surfaces,gov_hist,gov_sprites,&last_start};
r_split_t r_split;
/* The model past its fixed part: per sector, surface, polygon and sprite
 * culled in the visited sectors (lim.w: one view's, or a quarter view's,
 * views.c). */
static uint32_t estimate(uint32_t sectors,uint32_t items,uint32_t polygons,uint32_t culled)
{
 return GOV_BASE_US+lim.w[0]*sectors+lim.w[1]*items+lim.w[2]*polygons+lim.w[3]*culled;
}
/* A sprite's size on the screen before the game's pass: its picture's
 * larger extent (texels times repeat: 4 per map unit) over its view-axis
 * depth, x 64 (FOCAL_X * size / 256 pixels); near the camera the most. */
#define SIZE_MAX_KEY 0x7fffffu
/* Small: at most 8 pixels (screen_size 12: 160 * 12 / 256 = 7.5). A
 * bucket of depth: 512 map units. */
#define BLEND_SMALL 12u
#define BLEND_BUCKET 512u
/* The effects' detail (thin()): over GOV_HIGH_US the effects of at most
 * 8 pixels (THIN_SMALL), over THIN_ANY_US those of at most 32 (THIN_LARGE). */
#define THIN_SMALL 12u
#define THIN_LARGE 51u
#define THIN_ANY_US 46000u
/* Texture loads the count model leaves out (thin()'s estimate only): on
 * the cart each over THIN_UPLOADS a frame costs THIN_UPLOAD_US more than
 * the model says (fitted to its error over 2,401 frames of 25 ms or more
 * of the E6M9, E2M4, E1M5 and CP05 sessions, M6 LateFrames3: rms 3.6 ms
 * left), counted as the last frame's (gov_uploads). Only the drops follow
 * it; the frames' estimates (estimate()) then hold fewer surfaces, so the
 * sprites' reach may stay wider (render.md 10). */
#define THIN_UPLOADS 63u
#define THIN_UPLOAD_US 112u
static uint32_t gov_uploads;
/* Screen tints (render.md 9, 10; M6 TintSkip). The game's tint is blended
 * over the finished view, 2D included: at alpha TINT_OPAQUE the blend
 * keeps nothing of what lies under it (host and cart: the tint's colour
 * and the dither alone), so the view's world is not built. At TINT_DIM or
 * more the world shows through at under 13%: the view is drawn at the
 * reaches' floors, and every effect thin() could leave out is left out
 * (`dim`, this view). */
#define TINT_DIM 224u
#define TINT_OPAQUE 255u
static int dim;
static uint32_t screen_size(const spritetype *spr)
{
 int32_t sx=0,sy=0,ext,d; uint64_t k;
 if(spr->picnum>=0 && spr->picnum<numtiles) { sx=tilesiz[spr->picnum].x; sy=tilesiz[spr->picnum].y; }
 ext=sx*spr->xrepeat>sy*spr->yrepeat ? sx*spr->xrepeat : sy*spr->yrepeat;
 d=(int32_t)((rf.cosine*(int64_t)(spr->x-rf.view.x)+rf.sine*(int64_t)(spr->y-rf.view.y))>>14);
 if(d<=B64_GPU_NEAR*8)return SIZE_MAX_KEY;
 k=((uint64_t)(uint32_t)ext<<6)/(uint32_t)d;
 return k>SIZE_MAX_KEY ? SIZE_MAX_KEY : (uint32_t)k;
}
/* The effects' detail (D21's governor, render-only): of the game's
 * sprites from `first` held back by collect() (bits of `held`: shown,
 * with a status the game declared passive, build_sprite_status_passive:
 * Blood's effects: blood, gibs, smoke, sparks, debris), those at most
 * `most` (screen_size) on the screen are left out (their bit cleared),
 * smallest first, until `over_us` of the count model (`per_us` a
 * surface) is gone or none is left. Counts, not times, as the reaches:
 * the host and the cart leave out the same. Returns the sprites left out. */
__attribute__((noinline,cold)) static uint32_t thin(uint32_t first,uint32_t *held,uint32_t over_us,uint32_t per_us,
                                                    uint32_t most)
{
 uint32_t i,j,c=0,drop=(over_us+per_us-1u)/per_us,gap,*cand=keys+nitems,room=ITEM_MAX-nitems;
 /* scratch: the sort keys past the list (the held sprites' come after this) */
 for(i=first;i<nsprites && c<room;++i) {
  uint32_t size;
  if(!(held[(i-first)>>5]&(1u<<((i-first)&31u))) || (size=screen_size(&tsprite[i]))>most)continue;
  cand[c++]=(size>0xfffffu ? 0xfffffu : size)<<12|(i-first);
 }
 if(drop>c)drop=c;
 if(!drop)return 0;
 /* smallest first; equal sizes by list position (deterministic) */
 for(gap=c/2;gap;gap=gap==2 ? 1 : gap*5/11)
  for(i=gap;i<c;++i) {
   uint32_t v=cand[i];
   for(j=i;j>=gap && cand[j-gap]>v;j-=gap)cand[j]=cand[j-gap];
   cand[j]=v;
  }
 /* screen_size x 5 / 8: pixels */
 i=((cand[drop-1u]>>12)*5u+7u)/8u;
 if(i>rf.stats->effects_px)rf.stats->effects_px=i;
 for(i=0;i<drop;++i)held[(cand[i]&4095u)>>5]&=~(1u<<(cand[i]&31u));
 return drop;
}
/* An estimate's excess over `limit` in the histograms' units: their total
 * holds the estimate less its fixed part. */
static uint64_t excess(uint32_t us,uint32_t limit,uint64_t total)
{
 return ((uint64_t)(us-limit)*total+us-GOV_BASE_US-1u)/(us-GOV_BASE_US);
}
static uint32_t gov_bin(int32_t d)
{
 return d<=0 ? 0u : (uint32_t)d>=GOV_BIN*(GOV_BINS-1u) ? GOV_BINS-1u : (uint32_t)d/GOV_BIN;
}
static void reach_set(void)
{
 rf.far_q4=gov_reach*16;
 rf.sprite_far=gov_sprite;
 r_bands_reach();
 /* the fog: the reach's last quarter, never nearer than the fog floor
  * (GOV_MIN for one view: what lies within it keeps its picture); none at
  * the floor; a reach shortened under it (split views over budget; 3 and
  * 4 views have no floor) has its last quarter fogged */
 rf.fog_q4=rf.far_q4-rf.far_q4/4;
 if(rf.fog_q4<lim.fog_floor*16 && rf.far_q4>=lim.fog_floor*16)rf.fog_q4=lim.fog_floor*16;
 if(gov_reach>=B64_GPU_FAR || rf.fog_q4>=rf.far_q4) { rf.fog_q4=rf.far_q4; rf.fog_k=0; return; }
 rf.fog_k=(int32_t)(((int64_t)64*256*65536)/(rf.far_q4-rf.fog_q4));
}
void r_reach_reset(void)
{
 gov_reach=gov_sprite=lim.start<B64_GPU_FAR ? lim.start : B64_GPU_FAR; gov_us=0; gov_polys=0; gov_surfaces=1;
 gov_uploads=0;
 memset(gov_hist,0,sizeof(gov_hist));
 memset(gov_sprites,0,sizeof(gov_sprites));
 reach_set();
}
/* The near edge of the farthest bins of `hist` past the one holding
 * `least` that hold `want` (in the histogram's units), `*cut` what they
 * held; `least` itself when every bin past that one goes (its bin
 * straddles `least`, and what lies nearer is never given up: the bin's
 * near edge left a fog band past GOV_MIN, E3M8 tick 518 held 22,528 with
 * 1,606 triangles for 1,306 at 22,000, +7 ms). Out of line: only a frame
 * over budget asks. */
__attribute__((noinline,cold)) static int32_t drop(const uint32_t *hist,int32_t least,uint64_t want,uint64_t *cut)
{
 uint32_t floor=gov_bin(least)+1u,b;
 *cut=0;
 for(b=GOV_BINS;b>floor && *cut<want;) { --b; *cut+=hist[b]; }
 return b==floor ? least : (int32_t)(b*GOV_BIN);
}
static void govern(void)
{
 uint64_t total=0,cut=0; int32_t r,cap=lim.cap<B64_GPU_FAR ? lim.cap : B64_GPU_FAR;
 uint32_t b;
 for(b=0;b<GOV_BINS;++b)total+=gov_hist[b]+gov_sprites[b];
 if(gov_us>lim.ext && total) {
  /* the excesses in histogram units: over GOV_EXT_US the reach's
   * extension past GOV_MIN goes first (smoke f1f024f: held at 44,000
   * under GOV_HIGH_US it doubled E1M3's triangles, 34.4 -> 43.4 ms);
   * over GOV_HIGH_US distant sprites go too */
  uint64_t ext=excess(gov_us,lim.ext,total);
  uint64_t high=gov_us>lim.high ? excess(gov_us,lim.high,total) : 0u;
  if(gov_reach>lim.min) {
   r=drop(gov_hist,lim.min,ext,&cut);
   if(r<gov_reach)gov_reach=r;
  }
  if(high>cut) {
   r=drop(gov_sprites,lim.sprite_min,high-cut,&cut);
   if(r<gov_sprite)gov_sprite=r;
  }
 } else if(gov_us<lim.low) {
  if(gov_sprite<gov_reach)gov_sprite+=gov_sprite>>lim.grow;
  else if(gov_reach<cap) { gov_reach+=gov_reach>>lim.grow; if(gov_reach>cap)gov_reach=cap; gov_sprite=gov_reach; }
 }
 if(gov_reach<lim.min)gov_reach=lim.min;
 if(gov_sprite<lim.sprite_min)gov_sprite=lim.sprite_min;
 if(gov_sprite>gov_reach)gov_sprite=gov_reach;
 memset(gov_hist,0,sizeof(gov_hist));
 memset(gov_sprites,0,sizeof(gov_sprites));
 reach_set();
}
/* A dim view (TINT_DIM): both reaches at their floors, as after frames
 * over budget; the governor widens them again from there once the tint
 * fades. */
__attribute__((noinline,cold)) static void dim_reaches(void)
{
 gov_reach=lim.min; gov_sprite=lim.sprite_min;
 memset(gov_hist,0,sizeof(gov_hist));
 memset(gov_sprites,0,sizeof(gov_sprites));
 reach_set();
}
void b64_render_map(void)
{
 uint32_t i;
 slot_of=b64_map_alloc(2u*(uint32_t)numsectors);
 wall_seen=b64_map_alloc(bitmap_size((uint32_t)numwalls));
 link_of=b64_map_alloc(4u*(uint32_t)numsectors);
 mirror_bits=b64_map_alloc(bitmap_size((uint32_t)numwalls));
 memset(slot_of,0,2u*(uint32_t)numsectors);
 memset(link_of,0,4u*(uint32_t)numsectors);
 memset(mirror_bits,0,bitmap_size((uint32_t)numwalls));
 rf.map=b64_map_current();
#if B64_SW
 mirrors_close=rf.map->flatstat!=0;
 saved=NULL; nsaved=0;
#endif
 last_start=-1; start_logged=0;
#if B64_TILE_VIEWS
 r_ntargets=0; drawing=-1;
#endif
 r_reach_reset(); r_hold_reset();
 r_flat_live_map();
 r_split.map=NULL;   /* a split frame resets every view's governor */
 for(i=0;i<rf.map->linkcount;++i) {
  const b64_link_t *l=&rf.map->links[i];
  if(l->ceiling>=B64_LINK_MIRROR)mirror_bits[l->target>>3]|=(uint8_t)(1u<<(l->target&7));
  else link_of[2*l->sector+l->ceiling]=(uint16_t)(i+1u);
 }
#ifdef B64_BAKE
 r_bake_map();
#endif
}
void b64_render_map_units(void)
{
#ifdef B64_BAKE
 r_bake_map_unit();
#endif
}
#ifdef B64_BAKE
#ifdef B64_BAKE_COOK
int r_bake_linked(int32_t sect,int ceiling) { return link_of[2*sect+ceiling]!=0; }
int r_bake_mirror(int32_t w) { return (mirror_bits[w>>3]>>(w&7))&1; }
#endif
const uint8_t *r_bake_wall_seen(void) { return wall_seen; }
/* ask()'s request of one piece, through the same cache of pieces asked */
void r_bake_ask(int32_t picnum,unsigned version,unsigned piece,unsigned pal)
{
 uint32_t key=((uint32_t)picnum<<9|(uint32_t)version<<8|piece)+1u;
 uint32_t *a=&asked[((uint32_t)picnum*5u+piece)&(ASKED-1u)];
 if((*a&0x7fffffffu)!=key)*a=key|(b64_tile_use(picnum,version,piece,pal,NULL) ? 0u : 0x80000000u);
}
/* The baked lists of the view being collected and drawn start here (0 for
 * the main view). */
static uint32_t bake_first;
/* add()'s key of an opaque wall or flat */
uint32_t r_bake_key(int flat,const rsurf_t *s,unsigned first)
{
 uint32_t kind=flat ? K_FLAT : K_WALL;
 if(s->tile.format==B64_TILE_CI8)
  return (uint32_t)s->pass<<30|kind<<25|(s->pal&15u)<<21|((uint32_t)s->picnum&0x1fffu)<<8|first;
 return (uint32_t)s->pass<<30|(s->tile.format==B64_TILE_CI4 ? 1u : 2u)<<28|kind<<25|((uint32_t)s->picnum&0x1fffu)<<12|first<<4|(s->pal&15u);
}
#endif
/* Screen columns [*left, *right) a wall covers, seen from its own side;
 * 0 when it faces away or lies behind the viewer. The columns are those of
 * the rays through the wall, so the wall is cut at a depth just above 0,
 * not at the near plane: an opening nearer than the near plane still
 * shows what lies beyond it (DM1, 1 unit from wall 1874: cut at 8 units,
 * the whole opening fell off the screen and the view was black). A camera
 * on the wall's line between its ends (DM1 tick 167, on wall 1874: the
 * view's sector 18 does not hold it, 233 does) sees the far side through
 * every column. */
/* Inlined into the flood: a second caller (mirror) made gcc put it out of
 * line, outside the render window (docs/design/render.md 8). */
static inline __attribute__((always_inline)) int wall_span(const walltype *w,int32_t *left,int32_t *right)
{
 const walltype *b=&wall[w->point2];
 int64_t ax=w->x-rf.view.x,ay=w->y-rf.view.y,bx=b->x-rf.view.x,by=b->y-rf.view.y;
 int64_t da,db,sa,sb,cut=1,x;   /* the cut depth: 1/256 map unit */
 x=ax*by-ay*bx;
 if(x<0)return 0;   /* build-render.md 1.3: only from the right of A -> B */
 if(!x) {
  /* on the line: nothing of a one-sided wall, nor outside the ends */
  if(w->nextsector<0 || ax*bx+ay*by>=0)return 0;
  *left=161-rf.span_h; *right=159+rf.span_h; return 1;
 }
 /* Depth and sideways offset, map units * 256: products below stay in 64 bits. */
 da=(rf.cosine*ax+rf.sine*ay)>>6; db=(rf.cosine*bx+rf.sine*by)>>6;
 /* wholly past the reach (the far plane): so is all seen through it */
 if(da>(int64_t)rf.far_q4<<4 && db>(int64_t)rf.far_q4<<4)return 0;
 sa=(rf.cosine*ay-rf.sine*ax)>>6; sb=(rf.cosine*by-rf.sine*bx)>>6;
 if(da<cut && db<cut)return 0;
 if(da<cut) { sa+=(sb-sa)*(cut-da)/(db-da); da=cut; }
 if(db<cut) { sb+=(sa-sb)*(cut-db)/(da-db); db=cut; }
 if(rf.flip) {
  /* A mirror's view is flipped left-right: B is now the left end. */
  x=sa; sa=-sb; sb=-x; x=da; da=db; db=x;
 }
 x=B64_GPU_FOCAL_X*sa; x=x>=0 ? x/da : -((-x+da-1)/da);
 /* Columns of the unrolled view; a rolled one reaches past the screen's
  * (rf.span_h, 161 when unrolled). */
 *left=x<-rf.span_h ? 160-rf.span_h : x>rf.span_h ? 160+rf.span_h : (int32_t)x+160;
 x=B64_GPU_FOCAL_X*sb; x=x>=0 ? (x+db-1)/db : -(-x/db);
 *right=x<-rf.span_h ? 160-rf.span_h : x>rf.span_h ? 160+rf.span_h : (int32_t)x+160;
 if(*right<=*left)*right=*left+1;
 return *right>161-rf.span_h && *left<159+rf.span_h;
}
/* The bin of the nearer end of a wall's depth (the governor's histogram). */
static unsigned near_bin(const walltype *w)
{
 const walltype *b=&wall[w->point2];
 int32_t da=(int32_t)((rf.cosine*(int64_t)(w->x-rf.view.x)+rf.sine*(int64_t)(w->y-rf.view.y))>>14);
 int32_t db=(int32_t)((rf.cosine*(int64_t)(b->x-rf.view.x)+rf.sine*(int64_t)(b->y-rf.view.y))>>14);
 return gov_bin(da<db ? da : db);
}
/* Record that columns [lo, hi) of a sector are seen through an opening at
 * depth bin `near`; 0 when they already were. */
static int see(int32_t sect,int32_t lo,int32_t hi,unsigned near)
{
 vis_t *v; int i,j;
 if(!slot_of[sect]) {
  if(nvis==VIS_MAX)return 0;
  v=&vis[nvis]; slot_of[sect]=(uint16_t)++nvis;
  v->sect=(int16_t)sect; v->n=1; v->near=(uint8_t)near; v->lo[0]=(int16_t)lo; v->hi[0]=(int16_t)hi; v->queued=0;
  return 1;
 }
 v=&vis[slot_of[sect]-1];
 if(near<v->near)v->near=(uint8_t)near;
 for(i=0;i<v->n;++i)if(lo>=v->lo[i] && hi<=v->hi[i])return 0;
 /* Join the spans it touches; when the list is full, join the nearest pair. */
 for(i=0;i<v->n;) {
  if(lo<=v->hi[i] && hi>=v->lo[i]) {
   if(v->lo[i]<lo)lo=v->lo[i];
   if(v->hi[i]>hi)hi=v->hi[i];
   --v->n; v->lo[i]=v->lo[v->n]; v->hi[i]=v->hi[v->n];
  } else ++i;
 }
 if(v->n==SPANS) {
  for(j=0,i=1;i<SPANS;++i)if(v->lo[i]<v->lo[j])j=i;
  if(v->lo[j]<lo)lo=v->lo[j];
  for(i=0;i<SPANS;++i)if(v->hi[i]>hi)hi=v->hi[i];
  for(i=0;i<SPANS;++i)if(v->lo[i]<lo)lo=v->lo[i];
  v->n=0;
 }
 v->lo[v->n]=(int16_t)lo; v->hi[v->n]=(int16_t)hi; ++v->n;
 return 1;
}
/* Columns [lo, hi) of a sector to flood through. When the sector's entry
 * still waits in the queue and its columns overlap or touch these, that
 * entry takes their union: walls are clipped to an interval, so one pass
 * over the union sees what the two passes would (host, CP03 tick 8: its
 * 77 sectors in 151 steps, not 364; the sectors' first sightings come in
 * another order, and a sector's four spans, joined when full, can come
 * out wider: 72 of CP03's 3,000 campaign frames see more). */
static void push(int32_t sect,int32_t lo,int32_t hi,unsigned near)
{
 portal_t *p; vis_t *v; uint32_t at;
 if(!see(sect,lo,hi,near))return;
 v=&vis[slot_of[sect]-1u];
 if(v->queued) {
  p=&queue[v->queued-1u];
  if(lo<=p->hi && hi>=p->lo) {
   if(lo<p->lo)p->lo=(int16_t)lo;
   if(hi>p->hi)p->hi=(int16_t)hi;
   return;
  }
 }
 if(count==QUEUE_MAX)return;
 at=(head+count++)%QUEUE_MAX; p=&queue[at];
 p->sect=(int16_t)sect; p->lo=(int16_t)lo; p->hi=(int16_t)hi;
 v->queued=(uint16_t)(at+1u);
}
/* build-render.md section 4.1 recipe, architecture section 7: flood from
 * the camera's sector through two-sided walls, narrowing the screen
 * interval at each opening. A sector is often reached again through
 * another opening (E1M1 pose 0: 32 steps for 12 sectors): each wall's
 * columns and openness are kept for the rest of the flood (spans). */
static void flood(int32_t start,int32_t lo,int32_t hi)
{
 uint32_t steps=0; int32_t free_start=-1;
 nvis=head=count=0;
 memset(wall_seen,0,bitmap_size((uint32_t)numwalls));
 if(start<0 || start>=numsectors)return;
 {
  /* build-render.md 9.4: a start sector with no height around the camera
   * (a swing door's slab, ceiling = floor: the game puts the camera just
   * outside it) closes none of its walls by its heights; the flood
   * leaves through every two-sided wall but a 1-way one and draws what
   * lies beyond, as from that side (oracle e1m1-doors slab poses) */
  int32_t c,f;
  getzsofslope((int16_t)start,rf.view.x,rf.view.y,&c,&f);
  if(c>=f || rf.view.z<=c || rf.view.z>=f)free_start=start;
 }
 if(!++floods) { memset(spans,0,SPAN_SLOTS*sizeof(*spans)); floods=1; }
 push(start,lo,hi,0);
 while(count && steps<FLOOD_STEPS) {
  portal_t p=queue[head]; const sectortype *s=&sector[p.sect]; int32_t w,left,right;
  vis_t *v=&vis[slot_of[p.sect]-1u];
  if(v->queued==head+1u)v->queued=0;
  head=(head+1)%QUEUE_MAX; --count; ++steps;
  for(w=s->wallptr;w<s->wallptr+s->wallnum;++w) {
   span_t *c=&spans[(uint32_t)w&(SPAN_SLOTS-1u)];
   if(c->flood!=floods || c->wall!=w) {
    left=right=0;
    c->flood=floods; c->wall=(int16_t)w; c->state=(uint8_t)(wall_span(&wall[w],&left,&right)|2u<<1);
    c->left=(int16_t)left; c->right=(int16_t)right;
   }
   if(!(c->state&1u))continue;
   left=c->left; right=c->right;
   if(left<p.lo)left=p.lo;
   if(right>p.hi)right=p.hi;
   if(left>=right)continue;
   wall_seen[w>>3]|=(uint8_t)(1u<<(w&7));
   if(wall[w].nextsector<0)continue;
   if((c->state>>1)==2u)
    c->state=(uint8_t)(1u|(unsigned)(!(mirrors_close && (mirror_bits[w>>3]&(1u<<(w&7)))) &&
                                    (p.sect==free_start ? !(wall[w].cstat&CSTAT_WALL_1WAY) : r_wall_open(p.sect,w)))<<1);
   if(c->state>>1)push(wall[w].nextsector,left,right,near_bin(&wall[w]));
  }
 }
 rf.stats->flood_steps+=steps;
}
/* Ask for a surface's pieces now, nearest sectors first: the frame's read
 * budget goes to what is closest. Not their palettes: the draw asks again
 * for those (a CI4 piece's is made per lookup). The first piece it can
 * show, 256 when none, with ASK_MISSING set when a piece it asked for is
 * not resident (a memo keeps that in bit 31). Out of line: add() and the
 * collection's sprites outside the view share it (plat/n64/hot.ld). */
#define ASK_MISSING 0x10000u
__attribute__((noinline)) static unsigned ask(const rsurf_t *s)
{
 unsigned piece,first=256u,missing=0;
#if B64_TILE_VIEWS
 if(s->tile.format==R_TILE_TARGET)return 0;   /* a tile view's picture: always there */
#endif
 for(piece=0;piece<s->tile.pieces && piece<256u;++piece)
  if(s->mask[piece>>5]&(1u<<(piece&31u))) {
   if(!warming) {
    uint32_t key=((uint32_t)s->picnum<<9|(uint32_t)s->tile.version<<8|piece)+1u;
    uint32_t *a=&asked[((uint32_t)s->picnum*5u+piece)&(ASKED-1u)];
    if((*a&0x7fffffffu)!=key)*a=key|(b64_tile_use_info(s->picnum,&s->tile,piece,s->pal,NULL) ? 0u : 0x80000000u);
    missing|=*a>>31;
   } else if(first==256u)(void)b64_tile_preload(s->picnum);
   if(first==256u)first=piece;
  }
 return first|(missing ? ASK_MISSING : 0u);
}
/* One item per surface; geom.c draws its pieces one after the other. A
 * sprite's b: 1 when a piece of its picture was not resident (the hold,
 * sprites.c). */
static void add(int kind,uint32_t a,uint32_t b,int part,const rsurf_t *s,uint32_t depth)
{
 item_t *it; uint32_t key; unsigned asked_for=ask(s),first=asked_for&0x1ffu;
 if(first==256u)return;
 if(nitems==ITEM_MAX) { ++rf.stats->dropped_items; return; }
 /* Few TMEM loads and render mode changes: sort by pass, then format
  * (CI8, CI4, ramp: the ramp formats take another combiner), then kind
  * (walls, flats, sprites, sky one after the other keep each draw's code
  * in the I-cache: CP03 tick 8 60.9 -> 58.8 ms, CP03/CP05 mean frame
  * -1.2%, host pictures unchanged) and palette (a CI8 palette fills the
  * whole TLUT), then tile and first piece.
  * Blended surfaces go far to near instead (build-render.md 7.3), but
  * for small sprites (BLEND_SMALL) and effects of any size (the statuses
  * the game declared passive: smoke, blood, sparks): within each
  * BLEND_BUCKET of depth they go by picture, so a run of the same
  * particle or smoke puff loads it once (the eye sees no order between
  * particles a few pixels wide, nor between translucent puffs of one
  * smoke at about one depth). */
 if(s->pass==PASS_BLEND) {
  key=0xffffffu-(depth>0xffffffu ? 0xffffffu : depth);
  if(kind==K_SPRITE && depth && (build_sprite_status_passive(tsprite[a].statnum) || screen_size(&tsprite[a])<=BLEND_SMALL))
   key=(key&~(BLEND_BUCKET-1u))|((uint32_t)s->picnum&(BLEND_BUCKET-1u));
  key|=(uint32_t)PASS_BLEND<<30;
 }
 else if(s->tile.format==B64_TILE_CI8)
  key=(uint32_t)s->pass<<30|(uint32_t)kind<<25|(s->pal&15u)<<21|((uint32_t)s->picnum&0x1fffu)<<8|first;
 else key=(uint32_t)s->pass<<30|(s->tile.format==B64_TILE_CI4 ? 1u : 2u)<<28|(uint32_t)kind<<25|((uint32_t)s->picnum&0x1fffu)<<12|first<<4|(s->pal&15u);
 keys[nitems]=key; it=&items[nitems]; order[nitems]=(uint16_t)nitems; ++nitems;
 it->a=(uint16_t)a; it->b=(uint16_t)b; it->kind=(uint8_t)kind; it->part=(uint8_t)part;
 if(kind==K_SPRITE)it->b=(uint16_t)(asked_for>>16);
 it->h=kind==K_WALL ? r_wall_keep() : 0xffffu;
}
static uint32_t wall_depth(int32_t w)
{
 const walltype *a=&wall[w],*b=&wall[a->point2];
 int64_t da=rf.cosine*(int64_t)(a->x-rf.view.x)+rf.sine*(int64_t)(a->y-rf.view.y);
 int64_t db=rf.cosine*(int64_t)(b->x-rf.view.x)+rf.sine*(int64_t)(b->y-rf.view.y);
 if(db<da)da=db;
 return da>0 ? (uint32_t)(da>>14) : 0;
}
/* The columns a sector's floor and ceiling can show (r_flat_draw): the
 * hull of its spans, halved outward to fit an item's h; none in a
 * mirror's or a rolled view. */
static uint16_t columns_of(const vis_t *v)
{
 int32_t lo=v->lo[0],hi=v->hi[0],i;
 if(rf.special)return 0xffffu;
 for(i=1;i<v->n;++i) {
  if(v->lo[i]<lo)lo=v->lo[i];
  if(v->hi[i]>hi)hi=v->hi[i];
 }
 return (uint16_t)((uint32_t)(lo>>1)<<8|(uint32_t)((hi+1)>>1));
}
/* A linked surface seen from its open side: remember the screen columns
 * its sector covers, for a view through it before the main view. */
static void opening(uint32_t link,const vis_t *v)
{
 const b64_link_t *l=&rf.map->links[link]; int32_t z,i,lo=v->lo[0],hi=v->hi[0];
 if(nopenings==PORTAL_MAX)return;
 z=l->ceiling ? getceilzofslope(l->sector,rf.view.x,rf.view.y) : getflorzofslope(l->sector,rf.view.x,rf.view.y);
 if(l->ceiling ? rf.view.z<=z : rf.view.z>=z)return;
 for(i=1;i<v->n;++i) {
  if(v->lo[i]<lo)lo=v->lo[i];
  if(v->hi[i]>hi)hi=v->hi[i];
 }
 openings[nopenings].link=(uint16_t)link; openings[nopenings].lo=(int16_t)lo; openings[nopenings].hi=(int16_t)hi;
 ++nopenings;
}
/* A mirror wall seen from its front: the columns it covers within those
 * its sector is seen through, for the reflected view before the main view. */
__attribute__((noinline,cold)) static void mirror(int32_t w,const vis_t *v)
{
 int32_t left,right,lo=v->lo[0],hi=v->hi[0],i;
 if(nopenings==PORTAL_MAX || !wall_span(&wall[w],&left,&right))return;
 for(i=1;i<v->n;++i) {
  if(v->lo[i]<lo)lo=v->lo[i];
  if(v->hi[i]>hi)hi=v->hi[i];
 }
 if(left<lo)left=lo;
 if(right>hi)right=hi;
 if(left>=right)return;
 for(i=0;i<(int32_t)rf.map->linkcount;++i)
  if(rf.map->links[i].ceiling>=B64_LINK_MIRROR && rf.map->links[i].target==w) {
   openings[nopenings].link=(uint16_t)i; openings[nopenings].lo=(int16_t)left; openings[nopenings].hi=(int16_t)right;
   ++nopenings;
   return;
  }
}
#if B64_SW
/* game_view_t.mirror (duke-view.md 3.5): whether mirror wall w shows its
 * reflection this frame, the game having named one (rf.mirror k >= 1: the
 * map's k-th B64_LINK_MIRROR link, in link order) or none (-1). A window
 * always does. A mirror wall that does not is drawn as an ordinary wall
 * (Duke's broken mirror shows its new over-picture). */
__attribute__((noinline,cold)) static int mirror_named(int32_t w)
{
 uint32_t i; int32_t k=0;
 for(i=0;i<rf.map->linkcount;++i) {
  const b64_link_t *l=&rf.map->links[i];
  if(l->ceiling==B64_LINK_MIRROR) { if(l->target==w)return k==rf.mirror-1; ++k; }
  else if(l->ceiling>B64_LINK_MIRROR && l->target==w)return 1;
 }
 return 0;
}
#define MIRROR_DRAWN(w) (!rf.mirror || mirror_named(w))
#else
#define MIRROR_DRAWN(w) 1
#endif
/* Whether a sprite of the sector seen as `v` can show (D7, D17: the
 * renderer decides what it draws): not when it lies wholly behind the
 * camera or under half a pixel across, nor a face sprite outside every
 * column span its sector is seen through (a wall or floor sprite is a
 * decal drawn nearer than its surface: one on a wall can belong to the
 * sector behind it, seen elsewhere). Its reach is a circle around (x, y) holding every
 * alignment's picture with its offsets (face texels xrepeat/5, wall and
 * floor texels xrepeat/4 and yrepeat/4 map units), with a margin for what
 * the game's sprite pass changes (animation and view-angle frames). Asked
 * before the game's pass, which then never sees what cannot be drawn. */
static int sprite_seen(const vis_t *v,const spritetype *spr)
{
 int32_t picnum=spr->picnum,sx=0,sy=0,ox=0,oy=0,big,r,d,side,lo,hi,i,a,b; int64_t dx,dy;
 if(picnum>=0 && picnum<numtiles) { sx=tilesiz[picnum].x; sy=tilesiz[picnum].y; ox=picanm[picnum].xofs; oy=picanm[picnum].yofs; }
 big=spr->xrepeat>spr->yrepeat ? spr->xrepeat : spr->yrepeat;
 r=((((sx>sy ? sx : sy)+1)>>1)+(ox<0 ? -ox : ox)+(oy<0 ? -oy : oy)+(spr->xoffset<0 ? -spr->xoffset : spr->xoffset)+
    (spr->yoffset<0 ? -spr->yoffset : spr->yoffset)+2)*big/4+16;
 dx=spr->x-rf.view.x; dy=spr->y-rf.view.y;
 d=(int32_t)((rf.cosine*dx+rf.sine*dy)>>14);
 if(d<=r+B64_GPU_NEAR)return d>-r;   /* near the camera: kept unless wholly behind it */
 if(d>rf.sprite_far+r)return 0;      /* wholly past the sprites' reach */
 if(B64_GPU_FOCAL_X*r<d/2)return 0;
 if(spr->cstat&CSTAT_SPRITE_ALIGNMENT)return 1;
 side=(int32_t)((rf.cosine*dy-rf.sine*dx)>>14);
 side=(side^rf.flip)-rf.flip;        /* a mirror's view is flipped left-right */
 /* the columns of its reach: 32-bit divisions when the products fit (a
  * 64-bit division takes about twice the cycles), the same quotients */
 a=side-r; b=side+r;
 if(a>-(INT32_MAX/B64_GPU_FOCAL_X) && b<INT32_MAX/B64_GPU_FOCAL_X) {
  lo=160+B64_GPU_FOCAL_X*a/d-1; hi=160+B64_GPU_FOCAL_X*b/d+2;
 } else {
  lo=160+(int32_t)(((int64_t)B64_GPU_FOCAL_X*a)/d)-1; hi=160+(int32_t)(((int64_t)B64_GPU_FOCAL_X*b)/d)+2;
 }
 for(i=0;i<v->n;++i)if(lo<v->hi[i] && hi>v->lo[i])return 1;
 return 0;
}
/* The main view's own estimate, taken when its surfaces are listed and
 * before any is drawn, with the polygons per surface of the last frames
 * (gov_polys / gov_surfaces): over GOV_EXT_US the surfaces' reach gives
 * up its extension in this frame, as govern() would in the next (the
 * first frame of a view the camera turns or steps into: at 44,000 CP07
 * tick 589 took 36.8 ms, CP09 tick 257 51.9). Left out: the sectors seen
 * only past the new reach (their near bin), with their surfaces and
 * openings, and sprites past it by their own depth (the histograms'
 * attribution); what stays is cut at the new far plane. Returns the
 * sectors left out. */
__attribute__((noinline,cold)) static uint32_t give_up(uint32_t est)
{
 uint64_t total=0,cut; uint32_t b,i,n,keep,dropped=0; int32_t r;
 for(b=0;b<GOV_BINS;++b)total+=gov_hist[b]+gov_sprites[b];
 r=drop(gov_hist,lim.min,excess(est,lim.ext,total),&cut);
 if(r>=gov_reach)return 0;
 gov_reach=r;
 if(gov_sprite>r)gov_sprite=r;
 reach_set();
 keep=gov_bin(r-1);   /* the farthest bin kept */
 for(b=keep+1u;b<GOV_BINS;++b)gov_hist[b]=gov_sprites[b]=0;
 for(i=n=0;i<nitems;++i) {
  const item_t *it=&items[i]; int32_t sect=-1;
  if(it->kind==K_WALL)sect=it->b;
  else if(it->kind==K_FLAT)sect=it->a;
  else if(it->kind==K_SPRITE) {
   const spritetype *t=&tsprite[it->a];
   if(gov_bin((int32_t)((rf.cosine*(int64_t)(t->x-rf.view.x)+rf.sine*(int64_t)(t->y-rf.view.y))>>14))>keep)continue;
  }
  if(sect>=0 && slot_of[sect] && vis[slot_of[sect]-1u].near>keep)continue;
  keys[n]=keys[i]; items[n]=*it; order[n]=(uint16_t)n; ++n;
 }
 nitems=n;
#ifdef B64_BAKE
 r_bake_give_up(keep);
#endif
 for(i=n=0;i<nopenings;++i) {
  int32_t sect=rf.map->links[openings[i].link].sector;
  if(slot_of[sect] && vis[slot_of[sect]-1u].near>keep)continue;
  openings[n++]=openings[i];
 }
 nopenings=n;
 for(i=0;i<nvis;++i)if(vis[i].near>keep)++dropped;
 return dropped;
}
/* A shown sprite into the list: its surface kept for the submission, an
 * item, its cost in the sprites' histogram by its own depth. */
static void list_sprite(uint32_t i,const rsurf_t *s)
{
 int32_t d=(int32_t)((rf.cosine*(int64_t)(tsprite[i].x-rf.view.x)+rf.sine*(int64_t)(tsprite[i].y-rf.view.y))>>14);
 r_sprite_keep(s,&kept[i]);
 add(K_SPRITE,i,0,0,s,s->flat_depth ? (uint32_t)s->depth_q4>>4 : 0);
 gov_sprites[gov_bin(d)]+=GOV_SURFACE;
}
/* Append the surfaces of the flooded sectors to the item list. The main
 * view records the linked surfaces and mirrors it sees; a view through one
 * does not look through another (one level, as the original). A mirror
 * wall draws nothing. */
static void collect(int through)
{
 static const int parts[4]={PART_UPPER,PART_LOWER,PART_MASKED,PART_ONEWAY};
 rsurf_t s; rwall_t part; uint32_t i,first=nsprites,dropped=0,nheld=0,held[(SPRITE_MAX+31)/32];
 int32_t w,k,index,sky_sect=-1,sky_ceiling=0; int column,thinning=!through && !warming;
#ifdef B64_BAKE
 static uint32_t bsurf_main;
 uint32_t bsurf=0;
 bake_first=through ? r_bake_count() : 0u;
#endif
 memset(asked,0,sizeof(asked));
 for(i=0;i<nvis;++i) {
  int32_t sect=vis[i].sect; const sectortype *sec=&sector[sect]; uint32_t before=nitems;
#ifdef B64_BAKE
  uint32_t bs=0,bp=0; int baked;
#ifdef B64_HWSHOT
  baked=b64_hw_variant==2 ? 0 : r_bake_sector(sect,vis[i].near,warming,&bs,&bp);
#else
  baked=r_bake_sector(sect,vis[i].near,warming,&bs,&bp);
#endif
  bsurf+=bs;
#endif
  gotsector[sect>>3]|=(uint8_t)(1u<<(sect&7));
  /* Keep the cart reads and the audio's mix-ahead moving while the frame is
   * built (b64_snd_pump returns at once while its ring is full); not while
   * warming, whose reads are synchronous and need none pending. */
  if(!warming) { b64_io_pump(); b64_snd_pump(); }
  for(k=0;k<2;++k) {
   if(link_of[2*sect+k]) { if(!through)opening(link_of[2*sect+k]-1u,&vis[i]); }
#ifdef B64_BAKE
   else if(baked && r_bake_flat_skip(k)) {}
#endif
   else if(r_flat_surface(sect,k,&s,0)) {
    uint32_t at=nitems;
    add(K_FLAT,(uint32_t)sect,(uint32_t)k,0,&s,0);
    if(nitems>at)items[at].h=columns_of(&vis[i]);
   }
#if B64_SW
   else if(sky_sect<0 && ((k ? sec->ceilingstat : sec->floorstat)&CSTAT_SECTOR_PARALLAX) && r_sky_shows(sect,k)) {
#else
   else if(sky_sect<0 && ((k ? sec->ceilingstat : sec->floorstat)&CSTAT_SECTOR_PARALLAX)) {
#endif
    sky_sect=sect; sky_ceiling=k;
   }
  }
  for(w=sec->wallptr;w<sec->wallptr+sec->wallnum;++w) {
#ifdef B64_BAKE
   unsigned skip;
#endif
   if(!(wall_seen[w>>3]&(1u<<(w&7))))continue;
   ++rf.stats->walls;
   if((mirror_bits[w>>3]&(1u<<(w&7))) && MIRROR_DRAWN(w)) { if(!through)mirror(w,&vis[i]); continue; }
   /* A reflected view draws nothing that lies wholly behind the mirror. */
   if(rf.flip && wall_behind(w))continue;
#ifdef B64_BAKE
   skip=baked ? r_bake_wall_skip(w) : 0u;
   if(wall[w].nextsector<0) {
    if(!(skip&(1u<<PART_SOLID)) && r_wall_surface(sect,w,PART_SOLID,&s,&part,0))add(K_WALL,(uint32_t)w,(uint32_t)sect,PART_SOLID,&s,0);
   } else {
    unsigned flags=(unsigned)wall[w].cstat&(CSTAT_WALL_MASKED|CSTAT_WALL_1WAY);
    unsigned may=3u|(flags==CSTAT_WALL_MASKED ? 4u : 0u)|(flags&CSTAT_WALL_1WAY ? 8u : 0u);
    for(k=0;k<4;++k)
     if((may>>k&1u) && !(skip>>parts[k]&1u) && r_wall_surface(sect,w,parts[k],&s,&part,0))
      add(K_WALL,(uint32_t)w,(uint32_t)sect,parts[k],&s,wall_depth(w));
   }
#else
   if(wall[w].nextsector<0) {
    if(r_wall_surface(sect,w,PART_SOLID,&s,&part,0))add(K_WALL,(uint32_t)w,(uint32_t)sect,PART_SOLID,&s,0);
   } else {
    /* the parts its flags rule out are not asked for (most two-sided
     * walls have neither a masked nor a one-way part) */
    unsigned flags=(unsigned)wall[w].cstat&(CSTAT_WALL_MASKED|CSTAT_WALL_1WAY);
    unsigned may=3u|(flags==CSTAT_WALL_MASKED ? 4u : 0u)|(flags&CSTAT_WALL_1WAY ? 8u : 0u);
    for(k=0;k<4;++k)
     if((may>>k&1u) && r_wall_surface(sect,w,parts[k],&s,&part,0))add(K_WALL,(uint32_t)w,(uint32_t)sect,parts[k],&s,wall_depth(w));
   }
#endif
  }
#ifdef B64_BAKE
  gov_hist[vis[i].near]+=GOV_SECTOR+GOV_SURFACE*(nitems-before+bs);
  (void)bp;
#else
  gov_hist[vis[i].near]+=GOV_SECTOR+GOV_SURFACE*(nitems-before);
#endif
  for(index=headspritesect[sect];index>=0;index=nextspritesect[index]) {
   if(nsprites==SPRITE_MAX) { ++rf.stats->dropped_items; break; }
   /* build-render.md 6.1: a list the game may edit before it is drawn. */
   if((sprite[index].cstat&CSTAT_SPRITE_INVISIBLE) || !sprite[index].xrepeat || !sprite[index].yrepeat)continue;
   if(!sprite_seen(&vis[i],&sprite[index])) { ++rf.stats->sprites_culled; continue; }
   tsprite[nsprites]=sprite[index]; tsprite[nsprites].owner=(int16_t)index; ++nsprites;
  }
 }
 if(hooks.sprites && nsprites>first) {
  int32_t n=hooks.sprites(tsprite+first,(int32_t)(nsprites-first),(int32_t)(SPRITE_MAX-first),&rf.view,rf.view_index);
  nsprites=first+(uint32_t)(n<0 ? 0 : n>(int32_t)(SPRITE_MAX-first) ? (int32_t)(SPRITE_MAX-first) : n);
 }
 /* The main view's shown effects of at most THIN_LARGE are held back
  * (held) until the effects' detail has had its say: one it leaves out
  * is neither kept, listed nor read. */
 if(thinning)memset(held,0,sizeof(held));
 r_sprites_begin();
 for(i=first;i<nsprites;++i) {
  int seen; uint32_t size;
  if(rf.flip && sprite_behind(&tsprite[i]))continue;
  if(warming)r_sprite_warm(&tsprite[i]);
  seen=r_sprite_surface(&tsprite[i],&s,0);
  if(seen>0) {
   if(thinning && build_sprite_status_passive(tsprite[i].statnum) && (size=screen_size(&tsprite[i]))<=THIN_LARGE) {
    if(dim) {
     /* a dim view: every effect thin() could leave out (screen_size x 5 / 8: pixels) */
     ++rf.stats->effects_dropped; size=(size*5u+7u)/8u;
     if(size>rf.stats->effects_px)rf.stats->effects_px=size;
     continue;
    }
    held[(i-first)>>5]|=1u<<((i-first)&31u); ++nheld; continue;
   }
   list_sprite(i,&s);
  } else if(seen<0)(void)ask(&s);   /* outside the view: its pieces are read all the same, ready as it comes in */
 }
 /* The effects' detail (thin()) on the main view's model with what it
  * lists and the held effects, a surface with the last frames' polygons
  * per surface, and the texture loads it leaves out (THIN_UPLOADS): over
  * GOV_HIGH_US the effects of at most THIN_SMALL, over THIN_ANY_US then
  * those of at most THIN_LARGE, smallest first; the rest are listed. */
 if(nheld) {
  uint32_t ppi=gov_polys*256u/gov_surfaces,per,est,cut=0;
  per=96u+43u*(ppi>GOV_PPI ? ppi : GOV_PPI)/256u;
  est=GOV_BASE_US+188u*nvis+per*(nitems+nheld)+
      (gov_uploads>THIN_UPLOADS ? THIN_UPLOAD_US*(gov_uploads-THIN_UPLOADS) : 0u);
  if(est>GOV_HIGH_US) { cut=thin(first,held,est-GOV_HIGH_US,per,THIN_SMALL); est-=cut*per; }
  if(est>THIN_ANY_US)cut+=thin(first,held,est-THIN_ANY_US,per,THIN_LARGE);
  rf.stats->effects_dropped+=cut;
  r_sprites_begin();
  for(i=first;i<nsprites;++i)
   if((held[(i-first)>>5]&(1u<<((i-first)&31u))) && r_sprite_surface(&tsprite[i],&s,0)>0)list_sprite(i,&s);
 }
 if(sky_sect>=0)for(column=0;column<(1<<R_SKY_BITS);++column)
  if(r_sky_surface(sky_sect,sky_ceiling,column,&s))add(K_SKY,(uint32_t)column,(uint32_t)sky_sect,sky_ceiling,&s,0);
 if(!through && !warming && gov_reach>lim.min) {
#ifdef B64_BAKE
  uint32_t listed=nitems+bsurf,p=listed*gov_polys/gov_surfaces,floor=(listed*GOV_PPI)>>8;
  uint32_t est=estimate(nvis,listed,p>floor ? p : floor,rf.stats->sprites_culled);
#else
  uint32_t p=nitems*gov_polys/gov_surfaces,floor=(nitems*GOV_PPI)>>8;
  uint32_t est=estimate(nvis,nitems,p>floor ? p : floor,rf.stats->sprites_culled);
#endif
  if(est>lim.ext)dropped=give_up(est);
 }
 rf.stats->sectors+=nvis-dropped; rf.stats->sprites=nsprites; rf.stats->items=nitems;
#ifdef B64_BAKE
 if(!through)bsurf_main=bsurf;
 rf.stats->items+=bsurf+(through ? bsurf_main : 0u);
#endif
 for(i=0;i<nvis;++i)slot_of[vis[i].sect]=0;
}
static void sort(uint32_t first,uint32_t end)
{
 uint32_t gap,i,j;
 for(gap=(end-first)/2;gap;gap=gap==2 ? 1 : gap*5/11)
  for(i=first+gap;i<end;++i) {
   uint16_t value=order[i]; uint32_t key=keys[value];
   for(j=i;j>=first+gap && keys[order[j-gap]]>key;j-=gap)order[j]=order[j-gap];
   order[j]=value;
  }
}
static void submit(uint32_t first,uint32_t end,int which)
{
 rsurf_t s; rwall_t part; uint32_t i,t0,t1,bound,surface=0,bind=0,geometry=0; int ok;
#ifdef B64_BAKE
 uint32_t bnext=which!=SUBMIT_SKY ? r_bake_begin(bake_first,r_bake_count()) : ~0u;
#endif
 r_sprites_begin();
 for(i=first;i<end;++i) {
  const item_t *it=&items[order[i]];
  if(which!=SUBMIT_ALL && (which==SUBMIT_SKY)!=(it->kind==K_SKY))continue;
#ifdef B64_BAKE
  if(keys[order[i]]>=bnext)bnext=r_bake_until(keys[order[i]]);
#endif
  /* the cart reads at every item (a tile asked for is read within the
   * frame); the audio at every eighth (the cart log's snd-out: buffers
   * of 448 samples, 20 ms, two mixed ahead; eight items took 1.4 ms on
   * average in CP03 tick 5's 83 ms submission of 468; SndPerf measured
   * the calls at 2% of a frame) */
  b64_io_pump();
  if(!(i&7u))b64_snd_pump();
  t0=r_item_ticks();
  switch(it->kind) {
  case K_WALL: r_wall_kept(it->h); ok=r_wall_surface(it->b,it->a,it->part,&s,&part,1); r_wall_kept(0xffffu); break;
  case K_FLAT: ok=r_flat_surface(it->a,it->b,&s,1); break;
  case K_SPRITE: ok=r_sprite_kept(&tsprite[it->a],&kept[it->a],&s,1+it->b); break;
  default: ok=r_sky_surface(it->b,it->part,it->a,&s); break;
  }
  t1=r_item_ticks(); surface+=t1-t0;
  if(!ok)continue;
  bound=rf.bind_ticks;
  switch(it->kind) {
  case K_WALL: r_wall_draw(&part,&s); break;
  case K_FLAT: r_flat_draw(it->a,it->b,&s,it->h); break;
  case K_SPRITE: r_sprite_draw(&tsprite[it->a],&s); break;
  default: r_sky_draw(it->b,it->part,it->a,&s); break;
  }
  /* The draw binds each piece it shows: that time is the binding's. */
  bound=rf.bind_ticks-bound; bind+=bound;
  geometry+=r_item_ticks()-t1-bound;
 }
#ifdef B64_BAKE
 if(bnext!=~0u)(void)r_bake_until(~0u);
#endif
 rf.stats->surface_us+=sys_profile_us(surface); rf.stats->bind_us+=sys_profile_us(bind);
 rf.stats->geometry_us+=sys_profile_us(geometry);
}
/* The camera reflected in a mirror wall's line (build-render.md section
 * 10): position mirrored, direction 2 * wall angle - angle; height and
 * horiz kept. The view is drawn left-right flipped (rf.flip). */
__attribute__((noinline,cold)) static void reflect(const b64_view_t *main,int32_t w,int32_t sect)
{
 const walltype *a=&wall[w],*b=&wall[a->point2];
 int64_t dx=b->x-a->x,dy=b->y-a->y,l2=dx*dx+dy*dy,t,k;
 int32_t c=rf.cosine,s=rf.sine;
 if(!l2)return;
 plane.ax=a->x; plane.ay=a->y; plane.dx=(int32_t)dx; plane.dy=(int32_t)dy;
 plane.room=dx*(main->y-a->y)-dy*(main->x-a->x)>0 ? 1 : -1;
 t=((int64_t)(main->x-a->x)*dx+(int64_t)(main->y-a->y)*dy)*2;
 rf.view.x=2*a->x-main->x+(int32_t)(t*dx/l2); rf.view.y=2*a->y-main->y+(int32_t)(t*dy/l2);
 k=((int64_t)c*dx+(int64_t)s*dy)*2;
 rf.cosine=(int32_t)((k*dx-(int64_t)c*l2)/l2); rf.sine=(int32_t)((k*dy-(int64_t)s*l2)/l2);
 rf.view.ang_q16=(int32_t)(((uint32_t)getangle((int32_t)dx,(int32_t)dy)<<17)-(uint32_t)main->ang_q16)&0x7ffffff;
 rf.view.sect=sect;
 rf.flip=-1; rf.special=1;
}
/* The scissor of a view through an opening in a rolled view: the opening's
 * columns [lo, hi) and its side of the horizon `row` (above it for a
 * ceiling, below for a floor, both for a mirror), unrolled, turned about
 * the screen centre, bounded and clipped to the screen. 0 when nothing is
 * left. */
__attribute__((noinline,cold)) static int rolled_scissor(int32_t lo,int32_t hi,unsigned ceiling,int32_t row,int out[4])
{
 int32_t mid=rf.vp_h/2,reach=(mid*(rf.roll_c<0 ? -rf.roll_c : rf.roll_c)+160*(rf.roll_s<0 ? -rf.roll_s : rf.roll_s))/16384+2;
 int32_t top=ceiling!=0u ? mid-reach : row,bottom=ceiling==1u ? row+1 : mid+reach,x[4],y[4],k;
 if(top>=bottom)return 0;
 for(k=0;k<4;++k) {
  int32_t dx=(int32_t)(((int64_t)((k&1 ? hi : lo)-160)*rf.roll_zoom)>>16),dy=(k&2 ? bottom : top)-mid;
  x[k]=160+(int32_t)(((int64_t)rf.roll_c*dx-(int64_t)rf.roll_s*dy)>>14);
  y[k]=mid+(int32_t)(((int64_t)rf.roll_s*dx+(int64_t)rf.roll_c*dy)>>14);
 }
 out[0]=out[2]=x[0]; out[1]=out[3]=y[0];
 for(k=1;k<4;++k) {
  if(x[k]<out[0])out[0]=x[k];
  if(x[k]>out[2])out[2]=x[k];
  if(y[k]<out[1])out[1]=y[k];
  if(y[k]>out[3])out[3]=y[k];
 }
 out[0]=out[0]-1<0 ? 0 : out[0]-1; out[1]=out[1]-1<0 ? 0 : out[1]-1;
 out[2]=out[2]+2>B64_WIDTH ? B64_WIDTH : out[2]+2; out[3]=out[3]+2>rf.vp_h ? rf.vp_h : out[3]+2;
 return out[0]<out[2] && out[1]<out[3];
}
/* A scissor in the view's own columns and rows (320 x rf.vp_h) on the
 * screen, within its viewport (b64_render_views; the screen itself for a
 * single view). */
__attribute__((noinline,cold)) static void vp_scissor(int l,int t,int r,int b)
{
 int w,h;
 if(rf.vp_shift<0) { b64_gpu_scissor(l,t,r,b); return; }
 w=320>>rf.vp_shift; h=rf.vp_h>>rf.vp_shift;
 l>>=rf.vp_shift; t>>=rf.vp_shift; r=(r+(1<<rf.vp_shift)-1)>>rf.vp_shift; b=(b+(1<<rf.vp_shift)-1)>>rf.vp_shift;
 l=l<0 ? 0 : l>w ? w : l; r=r<l ? l : r>w ? w : r; t=t<0 ? 0 : t>h ? h : t; b=b<t ? t : b>h ? h : b;
 b64_gpu_scissor(rf.vp_x0+l,rf.vp_y0+t,rf.vp_x0+r,rf.vp_y0+b);
}
#if B64_SW
/* ---- The game's view of the frame (Shadow Warrior, sw-view.md 3, 4) ----
 * Out of line and cold: a Blood frame runs none of it. */
/* Save a floor's or ceiling's drawn values before they are changed: 0 when
 * the store is full (the change is then not made). */
__attribute__((noinline,cold)) static int keep(int32_t sect,int ceiling)
{
 const sectortype *s=&sector[sect]; saved_t *v;
 if(!saved)saved=b64_map_alloc(SAVE_MAX*sizeof(*saved));
 if(nsaved==SAVE_MAX)return 0;
 v=&saved[nsaved++];
 v->sect=(int16_t)sect; v->ceiling=(uint16_t)ceiling; v->link=link_of[2*sect+ceiling];
 v->picnum=ceiling ? s->ceilingpicnum : s->floorpicnum; v->heinum=ceiling ? s->ceilingheinum : s->floorheinum;
 v->stat=ceiling ? s->ceilingstat : s->floorstat; v->z=ceiling ? s->ceilingz : s->floorz;
 v->xpan=ceiling ? s->ceilingxpanning : s->floorxpanning; v->ypan=ceiling ? s->ceilingypanning : s->floorypanning;
 return 1;
}
/* Put back what was saved after `mark`, the last change first. */
__attribute__((noinline,cold)) static void restore(uint32_t mark)
{
 while(nsaved>mark) {
  const saved_t *v=&saved[--nsaved]; sectortype *s=&sector[v->sect];
  if(v->ceiling) {
   s->ceilingpicnum=v->picnum; s->ceilingheinum=v->heinum; s->ceilingstat=v->stat; s->ceilingz=v->z;
   s->ceilingxpanning=v->xpan; s->ceilingypanning=v->ypan;
  } else {
   s->floorpicnum=v->picnum; s->floorheinum=v->heinum; s->floorstat=v->stat; s->floorz=v->z;
   s->floorxpanning=v->xpan; s->floorypanning=v->ypan;
  }
  link_of[2*v->sect+v->ceiling]=v->link;
 }
}
/* The game's surface overrides of the views `views` names (4.4). */
__attribute__((noinline,cold)) static void surfaces(const game_view_t *g,unsigned views)
{
 int32_t i;
 for(i=0;i<g->surf_count;++i) {
  const game_surface_t *f=&g->surfs[i]; sectortype *s; int c=f->ceiling!=0;
  if(!(f->views&views) || f->sector<0 || f->sector>=numsectors || !keep(f->sector,c))continue;
  s=&sector[f->sector];
  if(c) {
   if(f->picnum>=0)s->ceilingpicnum=f->picnum;
   s->ceilingstat=(uint16_t)((s->ceilingstat&~f->stat_clear)|f->stat_set);
   if(f->views&GAME_SURFACE_PAN) { s->ceilingxpanning=(uint8_t)f->xpan; s->ceilingypanning=(uint8_t)f->ypan; }
  } else {
   if(f->picnum>=0)s->floorpicnum=f->picnum;
   s->floorstat=(uint16_t)((s->floorstat&~f->stat_clear)|f->stat_set);
   if(f->views&GAME_SURFACE_PAN) { s->floorxpanning=(uint8_t)f->xpan; s->floorypanning=(uint8_t)f->ypan; }
  }
 }
}
/* Whether a GAME_SURFACE_MAIN override names this floor or ceiling. */
static int overridden(const game_view_t *g,int32_t sect,int ceiling)
{
 int32_t i;
 for(i=0;i<g->surf_count;++i)
  if(g->surfs[i].sector==sect && (g->surfs[i].ceiling!=0)==ceiling && (g->surfs[i].views&GAME_SURFACE_MAIN))return 1;
 return 0;
}
/* After the frame's own collection (its overrides applied): the columns of
 * the openings of the overlap view's side it sees, floors or ceilings that
 * face the camera and show an empty tile or an override (3.3, 3.4: the
 * engine's flood replaces the original's previous-frame test). */
__attribute__((noinline,cold)) static void over_find(const game_view_t *g)
{
 int ceiling=g->over_side==GAME_OVER_CEILING; uint32_t i; int32_t j,lo=INT16_MAX,hi=INT16_MIN;
 for(i=0;i<nvis;++i) {
  int32_t sect=vis[i].sect,z,pic; b64_tile_t t;
  z=ceiling ? getceilzofslope((int16_t)sect,rf.view.x,rf.view.y) : getflorzofslope((int16_t)sect,rf.view.x,rf.view.y);
  if(ceiling ? rf.view.z<=z : rf.view.z>=z)continue;
  pic=ceiling ? sector[sect].ceilingpicnum : sector[sect].floorpicnum;
  if(b64_tile_info(pic,1,&t) && !overridden(g,sect,ceiling))continue;
  for(j=0;j<vis[i].n;++j) {
   if(vis[i].lo[j]<lo)lo=vis[i].lo[j];
   if(vis[i].hi[j]>hi)hi=vis[i].hi[j];
  }
 }
 over.lo=(int16_t)lo; over.hi=(int16_t)hi;
}
/* The overlap view (3.3 step 1), before the views through links, mirrors
 * and windows: from the game's start sector (forced) and camera, the far
 * level's near surfaces moved to over_z, flat, drawing nothing, in the
 * openings' columns on their side of the horizon. */
__attribute__((noinline,cold)) static void overlap(const b64_view_t *main,int32_t row)
{
 const game_view_t *g=main->game; uint32_t first=nitems,sprites=nsprites,mark=nsaved;
 int ceiling=g->over_side==GAME_OVER_CEILING,k=!ceiling;   /* k: the far surfaces, floors (0) of a ceiling view */
 int top=ceiling ? 0 : row<0 ? 0 : row>rf.vp_h ? rf.vp_h : row;
 int bottom=ceiling ? (row+1<0 ? 0 : row+1>rf.vp_h ? rf.vp_h : row+1) : rf.vp_h;
 int sc[4]={over.lo,top,over.hi,bottom}; int32_t i;
 if(g->over_sect<0 || g->over_sect>=numsectors)return;
 if(rf.tilted ? !rolled_scissor(over.lo,over.hi,(unsigned)ceiling,row,sc) : top>=bottom)return;
 for(i=0;i<g->over_count;++i) {
  int32_t s=g->over_sects[i];
  if(s<0 || s>=numsectors || !keep(s,k))continue;
  if(k) { sector[s].ceilingz=g->over_z; sector[s].ceilingheinum=0; }
  else { sector[s].floorz=g->over_z; sector[s].floorheinum=0; }
  link_of[2*s+k]=LINK_NONE;
 }
 rf.view.x=g->over_x; rf.view.y=g->over_y; rf.view.sect=g->over_sect; rf.view.pass=GAME_VIEW_OVERLAP;
 vp_scissor(sc[0],sc[1],sc[2],sc[3]);
#ifdef B64_BAKE
 {
  uint32_t bmark=r_bake_count();
  flood(g->over_sect,over.lo,over.hi);
  collect(1); sort(first,nitems); submit(first,nitems,SUBMIT_ALL);
  r_bake_truncate(bmark); bake_first=0;
 }
#else
 flood(g->over_sect,over.lo,over.hi);
 collect(1); sort(first,nitems); submit(first,nitems,SUBMIT_ALL);
#endif
 restore(mark);
 nitems=first; nsprites=sprites; rf.view=*main; ++rf.stats->portals;
}
#endif
/* Views through the linked surfaces and mirrors the main view found
 * (build-render.md section 10; docs/design/render.md 3). A linked surface's
 * view is drawn from the camera moved by the link's displacement, starting
 * in the linked sector, flooded only through the columns the opening
 * covers, and kept to the opening's side of the horizon; a mirror's from
 * the reflected camera, starting in the mirror's sector, in the columns the
 * wall covers; a window's (Shadow Warrior, sw-view.md 5.3) from the camera
 * moved by the link's displacement, not flipped, starting in the link's
 * forced sector, in the columns the wall covers. The overlap view comes
 * first, with the depth cleared after it when another view follows.
 * The main view is drawn over them afterwards with the depth
 * cleared; the linked surface or mirror wall itself draws nothing, so the
 * view through it stays visible there. */
static void through_openings(void)
{
 b64_view_t main=rf.view; uint32_t first=nitems,sprites=nsprites,k; int32_t row=rf.horizon_q8>>8,c=rf.cosine,s=rf.sine,start;
#if B64_SW
 if(over.lo<over.hi) {
  overlap(&main,row);
  if(nopenings && rf.stats->portals) { vp_scissor(0,0,B64_WIDTH,rf.vp_h); b64_gpu_clear_depth(); r_material_reset(); }
 }
#endif
 for(k=0;k<nopenings;++k) {
  const b64_link_t *l=&rf.map->links[openings[k].link];
  int top=l->ceiling!=0u ? 0 : row<0 ? 0 : row>rf.vp_h ? rf.vp_h : row;
  int bottom=l->ceiling==1u ? (row+1<0 ? 0 : row+1>rf.vp_h ? rf.vp_h : row+1) : rf.vp_h;
  int sc[4]={openings[k].lo,top,openings[k].hi,bottom};
  if(rf.tilted ? !rolled_scissor(openings[k].lo,openings[k].hi,l->ceiling,row,sc) : top>=bottom)continue;
  if(l->ceiling==B64_LINK_MIRROR) {
   reflect(&main,l->target,l->sector); start=l->sector; rf.view.pass=GAME_VIEW_MIRROR;
#if B64_SW
   /* the mirror the game named: 3/4 of the frame's visibility (duke-view.md 3.2) */
   if(rf.mirror>0)rf.view.visibility=(main.visibility>>1)+(main.visibility>>2);
#endif
  }
#if B64_SW
  else if(l->ceiling==B64_LINK_WINDOW) {
   rf.view.x=main.x+l->dx; rf.view.y=main.y+l->dy; rf.view.z=main.z+l->dz; rf.view.sect=l->pad; start=l->pad;
   rf.view.pass=GAME_VIEW_WINDOW;
  }
#endif
  else {
   rf.view.x=main.x+l->dx; rf.view.y=main.y+l->dy; rf.view.z=main.z+l->dz; rf.view.sect=l->target; start=l->target;
   rf.view.pass=GAME_VIEW_LINK;
  }
  vp_scissor(sc[0],sc[1],sc[2],sc[3]);
#ifdef B64_BAKE
  {
   uint32_t bmark=r_bake_count();
   flood(start,openings[k].lo,openings[k].hi);
   collect(1); sort(first,nitems); submit(first,nitems,SUBMIT_ALL);
   r_bake_truncate(bmark); bake_first=0;
  }
#else
  flood(start,openings[k].lo,openings[k].hi);
  collect(1); sort(first,nitems); submit(first,nitems,SUBMIT_ALL);
#endif
  nitems=first; nsprites=sprites; rf.view=main; rf.cosine=c; rf.sine=s; rf.flip=0; rf.special=rf.tilted; ++rf.stats->portals;
 }
 if(rf.stats->portals) {
  vp_scissor(0,0,B64_WIDTH,rf.vp_h);
  b64_gpu_clear_depth(); r_material_reset();
 }
}
/* The flood's start when no sector holds the camera in plan and height
 * (docs/design/render.md 1): a frame always draws from some sector. In
 * order: the sector the view names (the game's own sector for the camera:
 * E1M4's start slides the two pillars of sector 397, inner loops, over
 * the medbag poses' camera, which is then in no sector; the oracle's
 * pictures are drawn from 397), the last frame's start, the sector holding
 * the camera in plan only (searched from the last start: its neighbours
 * first), the map's start sector. */
__attribute__((noinline,cold)) static int16_t lost_start(const b64_view_t *view)
{
 int16_t s=(int16_t)view->sect; const char *rule="the view's sector";
 if(s<0 || s>=numsectors) { s=last_start; rule="the last frame's start"; }
 if(s<0 || s>=numsectors) { s=last_start; updatesector(view->x,view->y,&s); rule="the plan search"; }
 if(s<0 || s>=numsectors) { s=(int16_t)rf.map->startsect; rule="the map's start sector"; }
 if(!start_logged) {
  start_logged=1;
  log_printf("render: camera %ld,%ld,%ld (sector %ld) in no sector: flood from %ld (%s)\n",(long)view->x,(long)view->y,
             (long)view->z,(long)view->sect,(long)s,rule);
 }
 return s;
}
/* The roll of the 3D view by `tilt` angle units (blood-view.md 1.5; 2048 a
 * turn, the sense of rotatesprite's angle, 5.1) about the screen centre
 * (160, 120): a screen point's offset (dx, dy) from it becomes (c dx - s dy,
 * s dx + c dy). With the projection column = 160 + 160 side / d, row =
 * horizon - 153.6 up / d and H = horizon - 120 that is a linear map of
 * (side, up, d) with d unchanged (so texturing stays perspective-correct):
 * side' = c side + 0.96 s up - s H / 160 d, up' = c up - s / 0.96 side + H
 * (1 - c) / 153.6 d. The flood's columns then reach the rolled screen's
 * corners: 160 +- (160 |c| + 120 |s|).
 * A field of view other than 90 degrees (game_view_t.fov_q16 = F,
 * duke-view.md 5.4) scales dx by z = 65536 / F before the roll: side
 * becomes z side in both rows (roll[0], roll[3]), and the flood reaches
 * (160 |c| + 120 |s|) / z. zoom_q16 is z in 16.16 (65536: none). */
__attribute__((noinline,cold)) static void roll_setup(int32_t tilt,int32_t zoom_q16)
{
 int32_t c=sintable[(tilt+512)&2047],s=sintable[tilt&2047],h_q8=rf.horizon_q8-(rf.vp_h/2)*256;
 rf.tilted=1; rf.special=1; rf.roll_c=c; rf.roll_s=s;
 rf.roll_zoom=zoom_q16;
 rf.roll[0]=(int32_t)(((int64_t)c*zoom_q16)>>16); rf.roll[1]=s*24/25;
 rf.roll[2]=(int32_t)(-(int64_t)s*h_q8/(B64_GPU_FOCAL_X*256));
 rf.roll[3]=(int32_t)(((int64_t)(-s*25/24)*zoom_q16)>>16); rf.roll[4]=c;
 rf.roll[5]=(int32_t)((int64_t)h_q8*(16384-c)/B64_GPU_FOCAL_Y_Q8);
 rf.span_h=(int32_t)(((int64_t)(160*(c<0 ? -c : c)+120*(s<0 ? -s : s))<<16)/((int64_t)zoom_q16*16384))+2;
}
/* The frame's camera, view slopes and roll; the sector the flood starts in. */
static inline __attribute__((always_inline)) int16_t view_setup(const b64_view_t *view,b64_render_stats_t *stats)
{
 int32_t angle=(view->ang_q16>>16)&2047,part=view->ang_q16&0xffff,top,bottom;
 int16_t start=(int16_t)view->sect;
 if(!rf.map || !slot_of)sys_error("render: no map");
 memset(stats,0,sizeof(*stats));
 rf.view=*view; rf.view.pass=GAME_VIEW_MAIN; rf.stats=stats;
 /* The flood starts in the sector that holds the camera: the sector given
  * may have stopped holding it when the game moved wall points (E1M1's
  * start: the grave's sector 30 shrinks to 4 units at tick 0 and the
  * camera is in sector 29). Searched only when the given one fails; when
  * no sector holds it, lost_start. */
 if(start<0 || start>=numsectors || !inside(view->x,view->y,start)) {
  updatesectorz(view->x,view->y,view->z,&start);
  if(start<0)start=lost_start(view);
 }
 rf.view.sect=start; last_start=start;
 /* The view direction between two table entries, Q14. */
 rf.cosine=sintable[(angle+512)&2047]+(((sintable[(angle+513)&2047]-sintable[(angle+512)&2047])*part)>>16);
 rf.sine=sintable[angle]+(((sintable[(angle+1)&2047]-sintable[angle])*part)>>16);
 /* build-render.md 9.3: 320x240 square pixels; horiz moves the horizon row. */
 rf.horizon_q8=(rf.vp_h/2)*256+(int32_t)((((int64_t)view->horiz_q16-100*65536)*6/5)>>8);
 top=(int32_t)(((int64_t)rf.horizon_q8<<8)/B64_GPU_FOCAL_Y_Q8);
 bottom=(int32_t)((((int64_t)rf.vp_h*256-rf.horizon_q8)<<8)/B64_GPU_FOCAL_Y_Q8);
 rf.ktop_q8=top+(top<0 ? -top : top)/16+2; rf.kbottom_q8=bottom+(bottom<0 ? -bottom : bottom)/16+2;
 rf.tilted=0; rf.special=rf.flip!=0; rf.span_h=161;
#if B64_SW
 {
  /* The game's live sky, mirror choice and field of view (duke-view.md 13;
   * all 0 for Blood and Shadow Warrior: the map's sky, every mirror, 90
   * degrees). */
  const game_view_t *g=view->game; int32_t zoom=65536;
  if(g && g->sky_scale) {
   if((uint32_t)g->sky_bits>4u || g->sky_scale<0)sys_error("render: game sky bits %ld scale %ld",(long)g->sky_bits,
                                                          (long)g->sky_scale);
   rf.sky_bits=g->sky_bits; rf.sky_scale=g->sky_scale; rf.sky_off=g->sky_off; rf.sky_mask=7;
  } else { rf.sky_bits=rf.map->pskybits; rf.sky_scale=rf.map->horizon_scale; rf.sky_off=rf.map->pskyoff; rf.sky_mask=15; }
  rf.mirror=g ? g->mirror : 0;
  if(g && g->fov_q16 && g->fov_q16!=65536) {
   /* a field from 1/4 to 4 times the width of 90 degrees' */
   if(g->fov_q16<16384 || g->fov_q16>4*65536)sys_error("render: game field of view %ld",(long)g->fov_q16);
   zoom=(int32_t)(((int64_t)65536<<16)/g->fov_q16);
  }
  if((view->tilt&2047) || zoom!=65536)roll_setup(view->tilt&2047,zoom);
 }
#else
 if(view->tilt&2047)roll_setup(view->tilt&2047,65536);
#endif
 return start;
}
#if B64_TILE_VIEWS
int r_target_tile(int32_t picnum,b64_tile_t *tile)
{
 uint32_t i;
 for(i=0;i<r_ntargets;++i)
  if(targets[i].tile==picnum && (int32_t)i!=drawing) {
   memset(tile,0,sizeof(*tile));
   tile->format=R_TILE_TARGET; tile->width=tile->height=B64_GPU_TARGET; tile->rows=B64_GPU_TARGET_ROWS;
   tile->pieces=B64_GPU_TARGET/B64_GPU_TARGET_ROWS;
   return 1;
  }
 return 0;
}
const uint16_t *r_target_pixels(int32_t picnum)
{
 uint32_t i;
 for(i=0;i<r_ntargets;++i)if(targets[i].tile==picnum)return targets[i].pixels;
 sys_error("render: tile %ld has no target",(long)picnum);
 return NULL;
}
/* The game's tile views of the frame (sw-view.md 5.4), drawn before the
 * frame's own view (b64_gpu_target): each a whole view from its camera,
 * flooded from its sector (searched as for the frame), without views
 * through links, mirrors or windows, sprites through the hook with pass
 * GAME_VIEW_TILE; then the frame's own view set up again. */
__attribute__((noinline,cold)) static int16_t tile_views(const b64_view_t *view,b64_render_stats_t *stats)
{
 const game_view_t *g=view->game; b64_render_stats_t ts; int32_t i;
 nsaved=0; if(g->surf_count)surfaces(g,GAME_SURFACE_ALL);
 for(i=0;i<g->tile_count && i<GAME_TILE_VIEWS;++i) {
  const game_tile_view_t *t=&g->tiles[i]; b64_view_t v=*view; uint32_t k; int16_t start;
  if(t->tile<0 || t->tile>=numtiles || t->sect<0 || t->sect>=numsectors)continue;
  for(k=0;k<r_ntargets && targets[k].tile!=t->tile;++k) {}
  if(k==r_ntargets) {
   if(k==TARGET_MAX) {
    log_printf("render: tile view of tile %ld: more than %lu tiles drawn by views\n",(long)t->tile,(unsigned long)TARGET_MAX);
    continue;
   }
   targets[k].pixels=(uint16_t *)(((uintptr_t)b64_map_alloc(B64_GPU_TARGET_BYTES+63u)+63u)&~(uintptr_t)63u);
   targets[k].tile=(int16_t)t->tile;
   ++r_ntargets;
  }
  v.x=t->x; v.y=t->y; v.z=t->z; v.ang_q16=t->ang_q16; v.horiz_q16=t->horiz_q16; v.sect=t->sect;
  v.tilt=0; v.palette=0; v.tint_a=0;
  drawing=(int32_t)k;
  start=view_setup(&v,&ts);
  rf.view.pass=GAME_VIEW_TILE;
  b64_gpu_target(targets[k].pixels,rf.horizon_q8);
  r_material_reset();
  nitems=nsprites=nopenings=0;
  flood(start,161-rf.span_h,159+rf.span_h); collect(1); sort(0,nitems); submit(0,nitems,SUBMIT_ALL);
  b64_gpu_target(NULL,0);
  r_material_reset();
  drawing=-1;
 }
 restore(0);
 return view_setup(view,stats);
}
#endif
/* A split frame's view k, every view's world drawn: its 2D layer on the
 * screen's own projection (draw2d maps it into the view), timed. */
__attribute__((noinline,cold)) void r_split_overlay(uint32_t k,b64_render_stats_t *stats)
{
 uint32_t t0;
 t0=sys_profile_ticks();
 if(hooks.overlay)hooks.overlay(k,(B64_HEIGHT/2)*256);
 stats->overlay_us+=sys_profile_us(sys_profile_ticks()-t0);
}
/* The start view's tiles, read behind the loading screen (docs/design/
 * tile-cache.md 3): the flood and collection of a frame with every tile a
 * surface asks for read whole now (b64_tile_preload: no eviction, a tile
 * that does not fit is left to its first draw); nothing is drawn. */
__attribute__((noinline,cold)) void b64_render_warm(const b64_view_t *view)
{
 b64_render_stats_t stats; int16_t start=view_setup(view,&stats);
#if B64_SW
 const game_view_t *g=view->game;
#endif
 b64_io_drain();   /* the audio streams' reads: a synchronous read needs none pending */
 nitems=nsprites=nopenings=0; warming=1; r_walls_frame();
#ifdef B64_BAKE
 r_bake_frame(1);
#endif
#if B64_SW
 nsaved=0; if(g && g->surf_count)surfaces(g,GAME_SURFACE_ALL|GAME_SURFACE_MAIN);
 flood(start,161-rf.span_h,159+rf.span_h); collect(0);
 restore(0);
#else
 flood(start,161-rf.span_h,159+rf.span_h); collect(0);
#endif
#ifdef B64_BAKE
 gov_us=estimate(nvis,stats.items,stats.items,stats.sprites_culled);
#else
 gov_us=estimate(nvis,nitems,nitems,stats.sprites_culled);
#endif
 warming=0; nitems=nsprites=nopenings=0;
}
void b64_render_frame(const b64_view_t *view,b64_render_stats_t *stats)
{
#if (defined(B64_ST_LOG) || defined(B64_TCCHECK)) && defined(B64_HOST)
 {
  extern int32_t b64_gpu_diag_sect,b64_gpu_diag_pose[5];
  b64_gpu_diag_sect=view->sect; b64_gpu_diag_pose[0]=view->x; b64_gpu_diag_pose[1]=view->y; b64_gpu_diag_pose[2]=view->z;
  b64_gpu_diag_pose[3]=view->ang_q16; b64_gpu_diag_pose[4]=view->horiz_q16;
 }
#endif
 b64_gpu_view_t gv; uint32_t t[5];
 const uint8_t *base; uint8_t tint[4];
 /* split: one view of a split frame (code unit `split`, rintern.h) */
 int split=rf.vp_shift>=0;
 /* world: the view's tint leaves some of it to see (TINT_OPAQUE). A view
  * that draws none keeps the governor's state of the last view drawn,
  * and the sprites drawn then for its held pictures. */
 int world=view->tint_a<TINT_OPAQUE;
 int16_t start=view_setup(view,stats);
 if(!split)b64_tiles_frame(rf.frame);
 rf.polygons=0;
 if(world) {
  dim=view->tint_a>=TINT_DIM;
  if(dim)dim_reaches(); else govern();
  r_walls_frame();
  if(!split)r_hold_frame();
 }
#ifdef B64_BAKE
 r_bake_frame(!split || !rf.view_index);
 bake_first=0;
#endif
 /* blood-view.md 4.2, 4.4: the frame's base palette for every tile drawn,
  * 3D and 2D (a palette with no cooked variant: a rectangle over it). */
 base=b64_tiles_base(view->palette<0 ? 0u : (unsigned)view->palette);
 if(!split) { gv.horizon_q8=rf.horizon_q8; gv.clear=1; b64_gpu_frame_begin(&gv); }
 r_material_reset();
 if(split) { b64_gpu_viewport(rf.vp_x0,rf.vp_y0,rf.vp_shift,rf.horizon_q8); vp_scissor(0,0,B64_WIDTH,rf.vp_h); }
#if B64_TILE_VIEWS
 if(world && !split && view->game && view->game->tile_count)start=tile_views(view,stats);
#endif
 if(world) {
#if B64_SW
  /* The game's surface overrides (sw-view.md 4.4): those of every view
   * for the whole frame, the frame's own view's around its collection
   * and its submission (not the overlap view's, the mirrors' or the
   * windows'). */
  const game_view_t *g=view->game; uint32_t every=0;
  int sw=g && (g->surf_count || g->over_side);
#endif
  nitems=nsprites=nopenings=0;
#if B64_SW
  over.lo=over.hi=0; nsaved=0;
  if(sw && g->surf_count) { surfaces(g,GAME_SURFACE_ALL); every=nsaved; surfaces(g,GAME_SURFACE_MAIN); }
#endif
  t[0]=sys_profile_ticks(); flood(start,161-rf.span_h,159+rf.span_h);
  t[1]=sys_profile_ticks(); collect(0);
#if B64_SW
  if(sw && g->over_side)over_find(g);
#endif
  t[2]=sys_profile_ticks(); sort(0,nitems);
  /* The sky first, then the views through linked surfaces, then the world. */
  t[3]=sys_profile_ticks(); submit(0,nitems,SUBMIT_SKY);
#if B64_SW
  if(!sw) { through_openings(); submit(0,nitems,SUBMIT_WORLD); }
  else {
   restore(every); through_openings();
   surfaces(g,GAME_SURFACE_MAIN); submit(0,nitems,SUBMIT_WORLD); restore(0);
  }
#else
  through_openings(); submit(0,nitems,SUBMIT_WORLD);
#endif
  t[4]=sys_profile_ticks();
  stats->flood_us=sys_profile_us(t[1]-t[0]); stats->collect_us=sys_profile_us(t[2]-t[1]);
  stats->sort_us=sys_profile_us(t[3]-t[2]); stats->submit_us=sys_profile_us(t[4]-t[3]);
  stats->build_us=sys_profile_us(t[4]-t[0]);
 }
 /* a split frame's 2D layers, base palettes and tints follow every view's world (views.c) */
 if(!split) {
  /* The 2D layer is drawn under an opaque tint too: what it does besides
   * drawing (a message's add time is the first frame drawn after it,
   * engine/ui/msg.c; the game's 2D code) stays as it was. */
  if(hooks.overlay)hooks.overlay(0,rf.horizon_q8);
  r_hold_ahead();
  /* Last, over the whole view: the base palette's rectangle, then the tint. */
  tint[0]=view->tint_r; tint[1]=view->tint_g; tint[2]=view->tint_b; tint[3]=view->tint_a;
  if(base[3])b64_gpu_tint(base,0,0,B64_WIDTH,B64_HEIGHT);
  if(tint[3])b64_gpu_tint(tint,0,0,B64_WIDTH,B64_HEIGHT);
#ifdef B64_BAKE
  r_bake_work();
#endif
  b64_gpu_frame_end(&stats->gpu);
  if(world)gov_uploads=stats->gpu.texture_uploads;
  b64_tiles_stats(&stats->tiles);
#ifdef B64_BAKE_LOG
  r_bake_log(stats);
#endif
 }
 if(world) {
  gov_us=estimate(stats->sectors,stats->items,rf.polygons,stats->sprites_culled);
  gov_polys+=rf.polygons-gov_polys/4u; gov_surfaces+=stats->items-gov_surfaces/4u;
 }
 if(!split)++rf.frame;
}
void b64_render_viewport(uint32_t count,uint32_t index,int32_t *x0,int32_t *y0,int32_t *w,int32_t *h)
{
 if(count<2u || count>B64_RENDER_VIEWS || index>=count)sys_error("render: view %lu of %lu",(unsigned long)index,(unsigned long)count);
 if(count==2u) { *x0=0; *y0=(int32_t)index*120; *w=320; *h=120; }
 else { *x0=(int32_t)(index&1u)*160; *y0=(int32_t)(index>>1)*120; *w=160; *h=120; }
}
__attribute__((noinline,cold)) void b64_render_views(const b64_view_t *views,uint32_t count,b64_render_stats_t *stats)
{
 split_frame_t a;
 if(count<2u || count>B64_RENDER_VIEWS || !rf.map)sys_error("render: %lu views",(unsigned long)count);
 a.op=SPLIT_FRAME; a.views=views; a.count=count; a.stats=stats;
 (void)code_call("split",(uint32_t)(uintptr_t)&a);
 /* What lies over every view, the whole screen: the front end's menus,
  * which unit `front` draws (a unit may not call another, so not from
  * unit `split`). */
 if(hooks.overlay)hooks.overlay(B64_RENDER_SCREEN,(B64_HEIGHT/2)*256);
 r_hold_ahead();
#ifdef B64_BAKE
 r_bake_work();
#endif
 b64_gpu_frame_end(&stats->gpu);
 b64_tiles_stats(&stats->tiles);
#ifdef B64_BAKE_LOG
 r_bake_log(stats);
#endif
 ++rf.frame;
}
void b64_render_frame_2d(int32_t clock,void (*draw)(void),b64_gpu_counts_t *counts)
{
 b64_gpu_view_t gv;
 b64_tiles_frame(rf.frame);
 (void)b64_tiles_base(0);   /* blood-view.md 4.2: screens without the world use palette 0 */
 gv.horizon_q8=(B64_HEIGHT/2)*256; gv.clear=1;
 b64_gpu_frame_begin(&gv);
 r_material_reset();
 b64_draw2d_begin(gv.horizon_q8,clock);
 if(draw)draw();
 b64_draw2d_end();
 b64_gpu_frame_end(counts);
 ++rf.frame;
}
