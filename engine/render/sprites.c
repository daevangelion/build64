/* SPDX-License-Identifier: MIT */
/* Sprites (docs/specs/build-render.md section 6): view-facing rectangles,
 * wall-aligned and floor-aligned rectangles, and voxel models (6.7): an
 * entry the game marks CSTAT_SPRITE_ALIGNMENT_SLAB is model `picnum`,
 * drawn as the cook's picture of it seen from the nearest of 8 directions
 * (docs/formats/n64-models.md) on a face sprite's rectangle. */
#include "engine/render/rintern.h"
#include "b64/mem.h"
/* The last picture's tile description: sprites of one picture come in a
 * row, in the collection (spawned together) and in the submission
 * (sorted). Forgotten by r_sprites_begin before each pass over sprites:
 * within one, nothing changes a tile's description. key: picnum + 1, 0
 * none. */
static struct { int32_t key; int ok; b64_tile_t tile; } info;
/* The hold (docs/design/tile-cache.md 3): the picture each sprite was
 * drawn with whole, listed for the current frame (now) and the one before
 * (last), in submission order. A sprite of the last frame whose picture
 * has a piece not resident now is drawn with that picture instead, by its
 * own size and offsets, and so never vanishes while its next picture is
 * read (a cut-out tile's stand-in is nothing). A sprite is its entry's
 * owner (the map sprite) and, for a picanm-animated entry, its animation:
 * the game's sprite pass adds entries of the same owner (a torch's flame
 * beside its holder), and an index the game reuses for a new sprite with
 * another animation starts afresh. A record keeps the picture with
 * HOLD_ANIM set when it was an animation's: it belongs to the animation
 * whose tiles hold it. A sprite whose picture is resident costs one
 * record (the collection found its pieces, render.c ask); only one with a
 * piece missing searches the last frame's records (hold_missing). From
 * the `render` row (2 x 2 KiB). */
#define HOLD_MAX 512u
#define HOLD_ANIM 0x8000u
typedef struct { int16_t owner; uint16_t pic; } hold_t;
static hold_t *hold_now,*hold_last;
static uint32_t holds_now,holds_last;
/* Read ahead (r_hold_ahead): pictures the frame's held and vanished
 * sprites go on to, requested when the frame's own reads are made. */
#define AHEAD 32u
static int16_t ahead[AHEAD];
static unsigned aheads;
void r_sprites_begin(void) { info.key=0; }
void r_hold_boot(void)
{
 hold_now=b64_mem_alloc(B64_MEM_render,2u*HOLD_MAX*sizeof(hold_t)); hold_last=hold_now+HOLD_MAX;
}
void r_hold_reset(void) { holds_now=holds_last=0; }
void r_hold_frame(void)
{
 hold_t *t=hold_last; hold_last=hold_now; hold_now=t;
 holds_last=holds_now; holds_now=aheads=0;
}
/* Record the entry's picture as drawn this frame (anim: HOLD_ANIM or 0). */
static inline __attribute__((always_inline)) void hold_keep(int32_t owner,int32_t picnum,uint32_t anim)
{
 if(holds_now<HOLD_MAX) { hold_now[holds_now].owner=(int16_t)owner; hold_now[holds_now].pic=(uint16_t)((uint32_t)picnum|anim); ++holds_now; }
}
/* The sprite's picture in the last frame (owner's record of the animation
 * whose tiles are [lo, hi]; lo > hi: not animated; a model's view when
 * `model`), -1 when not drawn. */
static int32_t hold_last_pic(int32_t owner,int32_t lo,int32_t hi,int model)
{
 uint32_t i;
 for(i=0;i<holds_last;++i)
  if(hold_last[i].owner==owner) {
   int32_t p=hold_last[i].pic&~HOLD_ANIM;
   if(lo>hi ? !(hold_last[i].pic&HOLD_ANIM) && (p>=B64_TILE_MODEL_BASE)==model : (hold_last[i].pic&HOLD_ANIM) && p>=lo && p<=hi)return p;
  }
 return -1;
}
/* The tiles [*lo, *hi] the picture `picnum` animates through
 * (b64_render_animate); 0 (lo > hi) when it is not animated. */
static int anim_range(int32_t picnum,int32_t *lo,int32_t *hi)
{
 int32_t n;
 *lo=0; *hi=-1;
 if(picnum<0 || picnum>=numtiles || !(n=picanm[picnum].num) || !(picanm[picnum].sf&PICANM_ANIMTYPE_MASK))return 0;
 if((picanm[picnum].sf&PICANM_ANIMTYPE_MASK)==PICANM_ANIMTYPE_BACK) { *lo=picnum-n; *hi=picnum; }
 else { *lo=picnum; *hi=picnum+n; }
 if(*lo<0)*lo=0;
 if(*hi>=numtiles)*hi=numtiles-1;
 return 1;
}
static void ahead_add(int32_t picnum)
{
 unsigned i;
 if(picnum<0 || picnum>0x7fff)return;
 for(i=0;i<aheads;++i)if(ahead[i]==picnum)return;
 if(aheads<AHEAD)ahead[aheads++]=(int16_t)picnum;
}
/* The pictures a sprite not animated by picanm goes on to, drawn as `last`
 * (-1: not drawn) in the last frame and as `now` in this one: a model's
 * next view in the direction the camera turns; else the game's next
 * frames, by the step from the last picture (its sequences step by 1, or
 * by the views of a rotated picture), or the next two tiles. */
static void ahead_next(int32_t now,int32_t last)
{
 int32_t k;
 if(now>=B64_TILE_MODEL_BASE) {
  if(last>=B64_TILE_MODEL_BASE && last!=now && !((now^last)&~7)) {
   k=((now-last)&7)<4 ? 1 : 7;
   ahead_add((now&~7)|((now+k)&7));
  }
  return;
 }
 k=last>=0 && last!=now && last<B64_TILE_MODEL_BASE ? now-last : 1;
 if(k<-16 || k>16)k=1;
 ahead_add(now+k); ahead_add(now+2*k);
}
/* Make s draw `picnum` (a resident picture) instead: its own tile, pieces
 * and pass. */
static int hold_to(rsurf_t *s,int32_t picnum)
{
 b64_tile_t t;
 if(!b64_tile_info(picnum,0,&t) || !b64_tile_resident(picnum,t.version))return 0;
 s->tile=t; s->picnum=picnum; r_all_pieces(s);
 if(s->pass!=PASS_BLEND)s->pass=t.flags&B64_TILE_MASKED ? PASS_CUTOUT : PASS_OPAQUE;
 return 1;
}
__attribute__((noinline,cold)) static void hold_missing(const spritetype *spr,rsurf_t *s)
{
 /* a model's views are not a picanm animation (r_sprite_surface records them so) */
 int32_t owner=spr->owner,lo=0,hi=-1,last,k; int anim=s->picnum<B64_TILE_MODEL_BASE && anim_range(spr->picnum,&lo,&hi);
 uint32_t flag=anim ? HOLD_ANIM : 0u;
 if(b64_tile_resident(s->picnum,s->tile.version)) { hold_keep(owner,s->picnum,flag); return; }
 last=owner>=0 ? hold_last_pic(owner,lo,hi,s->picnum>=B64_TILE_MODEL_BASE) : -1;
 /* Read ahead: the rest of the animation in its order, else ahead_next. */
 if(anim) {
  for(k=s->picnum+1;k<=hi;++k)ahead_add(k);
  for(k=lo;k<s->picnum;++k)ahead_add(k);
 } else ahead_next(s->picnum,last);
 /* not drawn in the last frame: a first appearance, drawn once its picture is in */
 if(last<0)return;
 if(hold_to(s,last)) { ++rf.stats->held; hold_keep(owner,last,flag); return; }
 /* an animation's frame nearest the one to show */
 for(k=1;anim && k<=hi-lo;++k) {
  int32_t near=s->picnum-k,far=s->picnum+k;
  if((near>=lo && hold_to(s,near)) || (far<=hi && hold_to(s,far))) { ++rf.stats->held; hold_keep(owner,s->picnum,flag); return; }
 }
 ++rf.stats->vanished;
 if(anim)++rf.stats->vanished_anim;
}
/* A listed entry's surface at submission (listed 1; 2: the collection
 * found a piece of its picture not resident): its record, or the hold. */
static inline __attribute__((always_inline)) void hold_note(const spritetype *spr,rsurf_t *s,int listed,uint32_t anim)
{
 if(listed>1)hold_missing(spr,s);
 else hold_keep(spr->owner,s->picnum,anim);
}
void r_hold_ahead(void)
{
 unsigned i;
 for(i=0;i<aheads;++i)b64_tile_prefetch(ahead[i],0);
 aheads=0;
}
__attribute__((cold)) void r_sprite_warm(const spritetype *spr)
{
 int32_t lo,hi,k;
 if(!anim_range(spr->picnum,&lo,&hi))return;
 for(k=lo;k<=hi;++k)(void)b64_tile_preload(k);
}
static inline int tile_info(int32_t picnum,b64_tile_t *tile)
{
#if B64_TILE_VIEWS
 if(r_ntargets && r_target_tile(picnum,tile))return 1;   /* a TV camera's picture (sw-view.md 5.4) */
#endif
 if(picnum+1!=info.key) { info.ok=b64_tile_info(picnum,0,&info.tile); info.key=picnum+1; }
 *tile=info.tile;
 return info.ok;
}
static int32_t depth_of(int32_t x,int32_t y)
{ return (int32_t)(((int64_t)rf.cosine*(x-rf.view.x)+(int64_t)rf.sine*(y-rf.view.y))>>10); }
int r_model_view(int32_t view_ang_q16,int32_t ang)
{ return (int)(((((uint32_t)view_ang_q16-((uint32_t)ang<<16))+(128u<<16))>>24)&7u); }
/* Whether some corner of the face, wall or floor rectangle r_sprite_draw
 * makes of the entry (picture `picnum`) can lie inside the plain view's
 * volume (r_outside). Its corners lie within `reach` (Q4, along the view
 * axis and across: twice the larger per-axis offset, plus rounding) of
 * the position, between z top and bottom (both z for a floor sprite).
 * One wholly outside a plane is drawn as nothing (its sector cuts keep
 * it outside), so it is not listed at all (r_sprite_surface -1): E4M9
 * tick 531 drew nothing of 106 of its 272 sprites, E4M5 tick 591 of 60
 * of 302. */
static inline __attribute__((always_inline)) int may_show(const spritetype *spr,int32_t picnum,int32_t kind,int32_t d)
{
 int32_t sx=tilesiz[picnum].x,sy=tilesiz[picnum].y,xo=picanm[picnum].xofs+spr->xoffset,yo=picanm[picnum].yofs+spr->yoffset;
 int32_t xr=spr->xrepeat,yr=spr->yrepeat,reach,top,bottom,lo,hi,wide,side;
 int64_t kt=rf.ktop_q8,kb=rf.kbottom_q8;
 if(xo<0)xo=-xo;
 if(kind==CSTAT_SPRITE_ALIGNMENT_FLOOR) {
  if(yo<0)yo=-yo;
  reach=2*((sx/2+1+xo)*xr*4+(sy/2+1+yo)*yr*4)+8;
  top=bottom=spr->z;
 } else {
  if(kind==CSTAT_SPRITE_ALIGNMENT_WALL && (spr->cstat&CSTAT_SPRITE_YFLIP))yo=-yo;
  bottom=spr->z-yo*4*yr;
  if(spr->cstat&CSTAT_SPRITE_YCENTER)bottom+=sy*2*yr+(sy&1 ? 2*yr : 0);
  top=bottom-sy*4*yr;
  /* wall texels xrepeat/4 across, face texels xrepeat/5 (taken as /4) */
  reach=2*(sx+sx/2+xo)*xr*4+12;
 }
 /* d: the position's view-axis depth, Q4 (r_view_vertex's of x * 16); side alike */
 side=(int32_t)(((int64_t)rf.cosine*(spr->y-rf.view.y)-(int64_t)rf.sine*(spr->x-rf.view.x))>>10);
 lo=d-reach; hi=d+reach; wide=hi+(hi>>4)+16;
 if(hi<B64_GPU_NEAR*16 || lo>rf.far_q4)return 0;
 if(wide+side+reach<0 || wide-side+reach<0)return 0;
 /* the most any corner holds of AT (largest z, the bottom) and AB (the top) */
 if(((kt*(kt<0 ? lo : hi))>>8)+(bottom-rf.view.z)+16<0)return 0;
 if(((kb*(kb<0 ? lo : hi))>>8)-(top-rf.view.z)+16<0)return 0;
 return 1;
}
/* 6.7.1-6.7.3: one shade for the model at its position's depth, opaque,
 * the entry's pal and shade; behind the viewer's plane it is not drawn
 * (its rectangle lies in that plane). */
static int model_surface(const spritetype *spr,rsurf_t *s)
{
 b64_tile_model_t md; int32_t depth=depth_of(spr->x,spr->y);
 r_surf_clear(s);
 if(depth<=0 || !b64_tile_model(spr->picnum,(unsigned)r_model_view(rf.view.ang_q16,spr->ang),&md))return 0;
 s->tile=md.tile; s->picnum=md.number; s->pal=spr->pal; s->shade=spr->shade; s->vis=r_sector_vis(spr->sectnum);
 s->flat_depth=1; s->depth_q4=depth;
 s->pass=s->tile.flags&B64_TILE_MASKED ? PASS_CUTOUT : PASS_OPAQUE;
 r_all_pieces(s);
 return 1;
}
int r_sprite_surface(const spritetype *spr,rsurf_t *s,int listed)
{
 int32_t picnum,kind=spr->cstat&CSTAT_SPRITE_ALIGNMENT,depth;
#if B64_SW
 int shown;
#endif
 if((spr->cstat&CSTAT_SPRITE_INVISIBLE) || !spr->xrepeat || !spr->yrepeat || spr->sectnum<0 || spr->sectnum>=numsectors)return 0;
 if(kind==CSTAT_SPRITE_ALIGNMENT_SLAB) {
  if(!model_surface(spr,s))return 0;
  r_got(b64_render_animate(spr->picnum,rf.view.clock));
  goto drawn;
 }
 picnum=b64_render_animate(spr->picnum,rf.view.clock);
 r_surf_clear(s);
#if !B64_SW
 if(!tile_info(picnum,&s->tile))return 0;
#endif
 depth=depth_of(spr->x,spr->y);
 if(kind==CSTAT_SPRITE_ALIGNMENT_FACING) {
  /* 6.1: not drawn when it is not in front of the viewer's plane. */
  if(depth<=0)return 0;
  s->flat_depth=1; s->depth_q4=depth;
 } else if(kind==CSTAT_SPRITE_ALIGNMENT_WALL) {
  /* 6.4: one-sided, seen only from the side it faces. */
  if((spr->cstat&CSTAT_SPRITE_ONE_SIDED) &&
     (int64_t)(rf.view.x-spr->x)*sintable[(spr->ang+512)&2047]+(int64_t)(rf.view.y-spr->y)*sintable[spr->ang&2047]<=0)return 0;
  s->bias=1;
 } else if(kind==CSTAT_SPRITE_ALIGNMENT_FLOOR) {
  /* 6.5: one-sided, seen only from above, or from below with y-flip. */
  if((spr->cstat&CSTAT_SPRITE_ONE_SIDED) && (spr->cstat&CSTAT_SPRITE_YFLIP ? rf.view.z<=spr->z : rf.view.z>=spr->z))return 0;
  s->bias=1;
 } else return 0;
#if B64_SW
 /* in view (or listed): its gotpic bit, whatever its tile (a 0 x 0 one too) */
 shown=listed || rf.special || may_show(spr,picnum,kind,depth);
 if(shown)r_got(picnum);
 if(!tile_info(picnum,&s->tile))return 0;
 s->picnum=picnum; s->pal=spr->pal;
 r_all_pieces(s);
 if(!shown)return -1;
#else
 s->picnum=picnum; s->pal=spr->pal;
 r_all_pieces(s);
 if(!listed && !rf.special && !may_show(spr,picnum,kind,depth))return -1;
#endif
 s->shade=spr->shade; s->vis=r_sector_vis(spr->sectnum);
 s->pass=s->tile.flags&B64_TILE_MASKED ? PASS_CUTOUT : PASS_OPAQUE;
 if(spr->cstat&CSTAT_SPRITE_TRANSLUCENT) {
  s->pass=PASS_BLEND; s->blend=r_blend(spr->cstat&CSTAT_SPRITE_TRANSLUCENT_INVERT);
 }
drawn:
 /* animated by picanm: b64_render_animate's test of the entry's picnum (a model's views are not) */
 if(listed)hold_note(spr,s,listed,s->picnum<B64_TILE_MODEL_BASE && picanm[spr->picnum].num &&
                    (picanm[spr->picnum].sf&PICANM_ANIMTYPE_MASK) ? HOLD_ANIM : 0u);
 return 1;
}
void r_sprite_keep(const rsurf_t *s,rspr_t *k)
{
 k->tile=s->tile; k->picnum=(int16_t)s->picnum; k->pal=(uint8_t)s->pal; k->pass=s->pass; k->blend=s->blend;
 k->bias=s->bias; k->flat_depth=s->flat_depth; k->shade=(int8_t)s->shade; k->vis=s->vis; k->depth_q4=s->depth_q4;
}
int r_sprite_kept(const spritetype *spr,const rspr_t *k,rsurf_t *s,int listed)
{
 s->tile=k->tile; r_surf_clear(s);
 s->picnum=k->picnum; s->pal=k->pal; s->pass=k->pass; s->blend=k->blend; s->bias=k->bias; s->flat_depth=k->flat_depth;
 s->shade=k->shade; s->vis=k->vis; s->depth_q4=k->depth_q4;
 r_all_pieces(s);
 hold_note(spr,s,listed,s->picnum<B64_TILE_MODEL_BASE && picanm[spr->picnum].num &&
           (picanm[spr->picnum].sf&PICANM_ANIMTYPE_MASK) ? HOLD_ANIM : 0u);
 return 1;
}
static void corner(rvert_t *v,int32_t x_q4,int32_t y_q4,int32_t z,int32_t u,int32_t vv)
{
 v->a[AX]=x_q4; v->a[AY]=y_q4; v->a[AZ]=z-rf.view.z; v->a[AU]=u; v->a[AV]=vv;
 r_view_vertex(v);
}
/* Two corners one above the other (same x, y, u): the view terms once. */
static void corners(rvert_t *top,rvert_t *bottom,int32_t x_q4,int32_t y_q4,int32_t ztop,int32_t zbottom,int32_t u,
                    int32_t vtop,int32_t vbottom)
{
 top->a[AX]=bottom->a[AX]=x_q4; top->a[AY]=bottom->a[AY]=y_q4;
 top->a[AZ]=ztop-rf.view.z; bottom->a[AZ]=zbottom-rf.view.z;
 top->a[AU]=bottom->a[AU]=u; top->a[AV]=vtop; bottom->a[AV]=vbottom;
 r_view_pair(top,bottom);
}
/* 6.3, 6.4, 6.7.3: a face, wall or model rectangle from z top to bottom
 * cut off at its sector's ceiling and floor fields (not when parallaxed; a
 * face or model not when sloped either; not tried when the rectangle's top
 * or bottom already lies within them: the cut would only count its
 * corners), then drawn. */
static void cut_draw(const sectortype *sec,int wall,int32_t top,int32_t bottom,const rvert_t *v,const rsurf_t *s)
{
 const rvert_t *p=v; int n=4;
 if(top<sec->ceilingz && !(sec->ceilingstat&CSTAT_SECTOR_PARALLAX) && (wall || !(sec->ceilingstat&CSTAT_SECTOR_SLOPE))) {
  if(!(p=r_clip_v(p,&n,r_cut[0],AZ,sec->ceilingz-rf.view.z,1)))return;
 }
 if(bottom>sec->floorz && !(sec->floorstat&CSTAT_SECTOR_PARALLAX) && (wall || !(sec->floorstat&CSTAT_SECTOR_SLOPE))) {
  if(!(p=r_clip_v(p,&n,p==r_cut[0] ? r_cut[1] : r_cut[0],AZ,sec->floorz-rf.view.z,0)))return;
 }
 r_draw_v(p,n,s);
 r_draw_end(s);
}
/* 6.7.2 on the view's picture (n64-models.md): a voxel is s = xrepeat/5
 * world units across and t = 4 yrepeat z units high; the pivot's column
 * stands on (x, y), moved right by xoffset voxels; the model's middle row
 * (zsiz/2, or zsiz/2 + zpivot when not centred) is at z - yoffset t. */
static void model_draw(const spritetype *spr,const rsurf_t *s)
{
 b64_tile_model_t md; rvert_t v[4]; int32_t number=s->picnum-B64_TILE_MODEL_BASE;
 int32_t t=4*spr->yrepeat,mid16,top,bottom,left,width,x0,y0,x1,y1,rx=-rf.sine,ry=rf.cosine;
 int32_t px=(spr->x-rf.view.x)*16,py=(spr->y-rf.view.y)*16;
 if(!b64_tile_model(number>>3,(unsigned)number&7u,&md))return;
 mid16=spr->cstat&CSTAT_SPRITE_YCENTER ? md.middle16 : md.foot16;
 top=spr->z-spr->yoffset*t-(int32_t)(((int64_t)mid16*t)>>4);
#if B64_SW
 /* the picture's own size places it; the cooked size (halved in the
  * half-resolution set) is the texture's */
 bottom=top+md.height*t;
 left=((md.anchor16-16*spr->xoffset)*spr->xrepeat)/5; width=(md.width*spr->xrepeat*16)/5;   /* map units * 16 */
#else
 bottom=top+md.tile.height*t;
 left=((md.anchor16-16*spr->xoffset)*spr->xrepeat)/5; width=(md.tile.width*spr->xrepeat*16)/5;   /* map units * 16 */
#endif
 x0=px-(int32_t)(((int64_t)rx*left)>>14); y0=py-(int32_t)(((int64_t)ry*left)>>14);
 x1=x0+(int32_t)(((int64_t)rx*width)>>14); y1=y0+(int32_t)(((int64_t)ry*width)>>14);
 corners(&v[0],&v[3],x0,y0,top,bottom,0,0,md.tile.height*256);
 corners(&v[1],&v[2],x1,y1,top,bottom,md.tile.width*256,0,md.tile.height*256);
 cut_draw(&sector[spr->sectnum],0,top,bottom,v,s);
}
void r_sprite_draw(const spritetype *spr,const rsurf_t *s)
{
 if((spr->cstat&CSTAT_SPRITE_ALIGNMENT)==CSTAT_SPRITE_ALIGNMENT_SLAB) { model_draw(spr,s); return; }
 const sectortype *sec=&sector[spr->sectnum]; rvert_t v[4];
 int32_t sx=tilesiz[s->picnum].x,sy=tilesiz[s->picnum].y,kind=spr->cstat&CSTAT_SPRITE_ALIGNMENT;
 int32_t xo=picanm[s->picnum].xofs+spr->xoffset,yo=picanm[s->picnum].yofs+spr->yoffset;
 int32_t u0=0,u1=s->tile.width*256,v0=0,v1=r_tile_v(&s->tile,sy,sy*256),t;
 int32_t px=(spr->x-rf.view.x)*16,py=(spr->y-rf.view.y)*16;
 int xflip=!!(spr->cstat&CSTAT_SPRITE_XFLIP),yflip=!!(spr->cstat&CSTAT_SPRITE_YFLIP);
 if(xflip) { t=u0; u0=u1; u1=t; xo=-xo; }
 if(kind==CSTAT_SPRITE_ALIGNMENT_FLOOR) {
  /* 6.5: corners 0..3 carry texels (0,0), (sx,0), (sx,sy), (0,sy). */
  int32_t fx=sintable[(spr->ang+512)&2047],fy=sintable[spr->ang&2047],rx=fy,ry=-fx;
  int32_t p1x,p1y,p0x,p0y,i;
  if(yflip) { t=v0; v0=v1; v1=t; yo=-yo; }
  p1x=(sx/2+xo)*spr->xrepeat*4; p1y=(sy/2+yo)*spr->yrepeat*4;        /* map units * 16 */
  p0x=((sx+1)/2-xo)*spr->xrepeat*4; p0y=((sy+1)/2-yo)*spr->yrepeat*4;
  for(i=0;i<4;++i) {
   int32_t ahead=i<2 ? p1y : -p0y,side=i==0 || i==3 ? p1x : -p0x;
   corner(&v[i],px+(int32_t)(((int64_t)fx*ahead+(int64_t)rx*side)>>14),
          py+(int32_t)(((int64_t)fy*ahead+(int64_t)ry*side)>>14),spr->z,
          i==0 || i==3 ? u0 : u1,i<2 ? v0 : v1);
  }
  if(!rf.tilted && r_draw_quad(v,s))return;
  r_draw_v(v,4,s);
  r_draw_end(s);
  return;
 }
 {
  /* 6.2: vertical extent of face and wall sprites. */
  int32_t bottom,top,x0,y0,x1,y1;
  if(kind==CSTAT_SPRITE_ALIGNMENT_WALL && yflip)yo=-yo;
  bottom=spr->z-yo*4*spr->yrepeat;
  if(spr->cstat&CSTAT_SPRITE_YCENTER)bottom+=sy*2*spr->yrepeat+(sy&1 ? 2*spr->yrepeat : 0);
  top=bottom-sy*4*spr->yrepeat;
  if(yflip) { t=v0; v0=v1; v1=t; }
  if(kind==CSTAT_SPRITE_ALIGNMENT_FACING) {
   /* 6.3: through the position, perpendicular to the view axis; a texel is xrepeat/5 wide. */
   int32_t left=((sx/2+xo)*spr->xrepeat*16)/5,width=(sx*spr->xrepeat*16)/5;
   int32_t rx=-rf.sine,ry=rf.cosine;
   x0=px-(int32_t)(((int64_t)rx*left)>>14); y0=py-(int32_t)(((int64_t)ry*left)>>14);
   x1=x0+(int32_t)(((int64_t)rx*width)>>14); y1=y0+(int32_t)(((int64_t)ry*width)>>14);
  } else {
   /* 6.4: end 0 = position - R * (floor(sx/2) + xo) * w, w = xrepeat/4. */
   int32_t rx=sintable[spr->ang&2047],ry=-sintable[(spr->ang+512)&2047];
   int32_t left=(sx/2+xo)*spr->xrepeat*4,width=sx*spr->xrepeat*4;
   x0=px-(int32_t)(((int64_t)rx*left)>>14); y0=py-(int32_t)(((int64_t)ry*left)>>14);
   x1=x0+(int32_t)(((int64_t)rx*width)>>14); y1=y0+(int32_t)(((int64_t)ry*width)>>14);
  }
  corners(&v[0],&v[3],x0,y0,top,bottom,u0,v0,v1); corners(&v[1],&v[2],x1,y1,top,bottom,u1,v0,v1);
  /* a rectangle that needs no cut at its sector's fields (cut_draw's
   * tests): most often drawn whole at once (r_draw_quad) */
  if(!rf.tilted) {
   unsigned keep=kind==CSTAT_SPRITE_ALIGNMENT_WALL ? CSTAT_SECTOR_PARALLAX : CSTAT_SECTOR_PARALLAX|CSTAT_SECTOR_SLOPE;
   if((top>=sec->ceilingz || (sec->ceilingstat&keep)) && (bottom<=sec->floorz || (sec->floorstat&keep)) && r_draw_quad(v,s))return;
  }
  cut_draw(sec,kind==CSTAT_SPRITE_ALIGNMENT_WALL,top,bottom,v,s);
 }
}
