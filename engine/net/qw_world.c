/* SPDX-License-Identifier: MIT */
/* The world side of the QW layer (docs/design/net-qw.md 4.2, 4.3, 4.7,
 * 8.1): the networked fields of the world tables, the sector reference
 * boxes, the join image and the world hash. Shared by client and server
 * (engine/net/qw.h). Every byte layout is member-wise little endian, so
 * host and cart agree. */
#include <string.h>
#include "engine/net/qw.h"
#include "engine/core/sys.h"

/* ---- fields ---- */
const uint8_t qw_sector_width[QW_S_COUNT]={4,4,2,2,2,2, 2,1,1,1,1, 2,1,1,1,1, 1,1, 2,2,2};
const uint8_t qw_wall_width[QW_W_COUNT]={4,4, 2, 2,2,1,1,1,1,1,1, 2,2,2};
const uint8_t qw_sprite_width[QW_P_COUNT]={4,4,4, 2, 2,2, 2,2,1,1,1, 1,1,1,1,1, 2,2,2,2,2,2,2};
int32_t qw_sector_field(const sectortype *s, unsigned f)
{
 switch(f) {
 case QW_S_CEILINGZ: return s->ceilingz;
 case QW_S_FLOORZ: return s->floorz;
 case QW_S_CEILINGSTAT: return s->ceilingstat;
 case QW_S_FLOORSTAT: return s->floorstat;
 case QW_S_CEILINGHEINUM: return s->ceilingheinum;
 case QW_S_FLOORHEINUM: return s->floorheinum;
 case QW_S_FLOORPICNUM: return s->floorpicnum;
 case QW_S_FLOORSHADE: return s->floorshade;
 case QW_S_FLOORPAL: return s->floorpal;
 case QW_S_FLOORXPAN: return s->floorxpanning;
 case QW_S_FLOORYPAN: return s->floorypanning;
 case QW_S_CEILINGPICNUM: return s->ceilingpicnum;
 case QW_S_CEILINGSHADE: return s->ceilingshade;
 case QW_S_CEILINGPAL: return s->ceilingpal;
 case QW_S_CEILINGXPAN: return s->ceilingxpanning;
 case QW_S_CEILINGYPAN: return s->ceilingypanning;
 case QW_S_VISIBILITY: return s->visibility;
 case QW_S_FOGPAL: return s->fogpal;
 case QW_S_LOTAG: return s->lotag;
 case QW_S_HITAG: return s->hitag;
 case QW_S_EXTRA: return s->extra;
 default: sys_error("qw: sector field %u",f);
 }
}
void qw_sector_set(sectortype *s, unsigned f, int32_t v)
{
 switch(f) {
 case QW_S_CEILINGZ: s->ceilingz=v; break;
 case QW_S_FLOORZ: s->floorz=v; break;
 case QW_S_CEILINGSTAT: s->ceilingstat=(uint16_t)v; break;
 case QW_S_FLOORSTAT: s->floorstat=(uint16_t)v; break;
 case QW_S_CEILINGHEINUM: s->ceilingheinum=(int16_t)v; break;
 case QW_S_FLOORHEINUM: s->floorheinum=(int16_t)v; break;
 case QW_S_FLOORPICNUM: s->floorpicnum=(int16_t)v; break;
 case QW_S_FLOORSHADE: s->floorshade=(int8_t)v; break;
 case QW_S_FLOORPAL: s->floorpal=(uint8_t)v; break;
 case QW_S_FLOORXPAN: s->floorxpanning=(uint8_t)v; break;
 case QW_S_FLOORYPAN: s->floorypanning=(uint8_t)v; break;
 case QW_S_CEILINGPICNUM: s->ceilingpicnum=(int16_t)v; break;
 case QW_S_CEILINGSHADE: s->ceilingshade=(int8_t)v; break;
 case QW_S_CEILINGPAL: s->ceilingpal=(uint8_t)v; break;
 case QW_S_CEILINGXPAN: s->ceilingxpanning=(uint8_t)v; break;
 case QW_S_CEILINGYPAN: s->ceilingypanning=(uint8_t)v; break;
 case QW_S_VISIBILITY: s->visibility=(uint8_t)v; break;
 case QW_S_FOGPAL: s->fogpal=(uint8_t)v; break;
 case QW_S_LOTAG: s->lotag=(int16_t)v; break;
 case QW_S_HITAG: s->hitag=(int16_t)v; break;
 case QW_S_EXTRA: s->extra=(int16_t)v; break;
 default: sys_error("qw: sector field %u",f);
 }
}
int32_t qw_wall_field(const walltype *w, unsigned f)
{
 switch(f) {
 case QW_W_X: return w->x;
 case QW_W_Y: return w->y;
 case QW_W_CSTAT: return w->cstat;
 case QW_W_PICNUM: return w->picnum;
 case QW_W_OVERPICNUM: return w->overpicnum;
 case QW_W_SHADE: return w->shade;
 case QW_W_PAL: return w->pal;
 case QW_W_XREPEAT: return w->xrepeat;
 case QW_W_YREPEAT: return w->yrepeat;
 case QW_W_XPAN: return w->xpanning;
 case QW_W_YPAN: return w->ypanning;
 case QW_W_LOTAG: return w->lotag;
 case QW_W_HITAG: return w->hitag;
 case QW_W_EXTRA: return w->extra;
 default: sys_error("qw: wall field %u",f);
 }
}
void qw_wall_set(walltype *w, unsigned f, int32_t v)
{
 switch(f) {
 case QW_W_X: w->x=v; break;
 case QW_W_Y: w->y=v; break;
 case QW_W_CSTAT: w->cstat=(uint16_t)v; break;
 case QW_W_PICNUM: w->picnum=(int16_t)v; break;
 case QW_W_OVERPICNUM: w->overpicnum=(int16_t)v; break;
 case QW_W_SHADE: w->shade=(int8_t)v; break;
 case QW_W_PAL: w->pal=(uint8_t)v; break;
 case QW_W_XREPEAT: w->xrepeat=(uint8_t)v; break;
 case QW_W_YREPEAT: w->yrepeat=(uint8_t)v; break;
 case QW_W_XPAN: w->xpanning=(uint8_t)v; break;
 case QW_W_YPAN: w->ypanning=(uint8_t)v; break;
 case QW_W_LOTAG: w->lotag=(int16_t)v; break;
 case QW_W_HITAG: w->hitag=(int16_t)v; break;
 case QW_W_EXTRA: w->extra=(int16_t)v; break;
 default: sys_error("qw: wall field %u",f);
 }
}
int32_t qw_sprite_field(const spritetype *s, unsigned f)
{
 switch(f) {
 case QW_P_X: return s->x;
 case QW_P_Y: return s->y;
 case QW_P_Z: return s->z;
 case QW_P_ANG: return s->ang;
 case QW_P_SECTNUM: return s->sectnum;
 case QW_P_STATNUM: return s->statnum;
 case QW_P_PICNUM: return s->picnum;
 case QW_P_CSTAT: return s->cstat;
 case QW_P_SHADE: return s->shade;
 case QW_P_PAL: return s->pal;
 case QW_P_BLEND: return s->blend;
 case QW_P_CLIPDIST: return s->clipdist;
 case QW_P_XREPEAT: return s->xrepeat;
 case QW_P_YREPEAT: return s->yrepeat;
 case QW_P_XOFFSET: return s->xoffset;
 case QW_P_YOFFSET: return s->yoffset;
 case QW_P_OWNER: return s->owner;
 case QW_P_XVEL: return s->xvel;
 case QW_P_YVEL: return s->yvel;
 case QW_P_ZVEL: return s->zvel;
 case QW_P_LOTAG: return s->lotag;
 case QW_P_HITAG: return s->hitag;
 case QW_P_EXTRA: return s->extra;
 default: sys_error("qw: sprite field %u",f);
 }
}
void qw_sprite_set(spritetype *s, unsigned f, int32_t v)
{
 switch(f) {
 case QW_P_X: s->x=v; break;
 case QW_P_Y: s->y=v; break;
 case QW_P_Z: s->z=v; break;
 case QW_P_ANG: s->ang=(int16_t)v; break;
 case QW_P_SECTNUM: s->sectnum=(int16_t)v; break;
 case QW_P_STATNUM: s->statnum=(int16_t)v; break;
 case QW_P_PICNUM: s->picnum=(int16_t)v; break;
 case QW_P_CSTAT: s->cstat=(uint16_t)v; break;
 case QW_P_SHADE: s->shade=(int8_t)v; break;
 case QW_P_PAL: s->pal=(uint8_t)v; break;
 case QW_P_BLEND: s->blend=(uint8_t)v; break;
 case QW_P_CLIPDIST: s->clipdist=(uint8_t)v; break;
 case QW_P_XREPEAT: s->xrepeat=(uint8_t)v; break;
 case QW_P_YREPEAT: s->yrepeat=(uint8_t)v; break;
 case QW_P_XOFFSET: s->xoffset=(int8_t)v; break;
 case QW_P_YOFFSET: s->yoffset=(int8_t)v; break;
 case QW_P_OWNER: s->owner=(int16_t)v; break;
 case QW_P_XVEL: s->xvel=(int16_t)v; break;
 case QW_P_YVEL: s->yvel=(int16_t)v; break;
 case QW_P_ZVEL: s->zvel=(int16_t)v; break;
 case QW_P_LOTAG: s->lotag=(int16_t)v; break;
 case QW_P_HITAG: s->hitag=(int16_t)v; break;
 case QW_P_EXTRA: s->extra=(int16_t)v; break;
 default: sys_error("qw: sprite field %u",f);
 }
}
uint32_t qw_excl_fields(uint32_t excl)
{
 /* spritetype members in declaration order (b64/game.h excl_sprite) */
 static const uint8_t decl[23]={QW_P_X,QW_P_Y,QW_P_Z,QW_P_CSTAT,QW_P_PICNUM,QW_P_SHADE,QW_P_PAL,QW_P_CLIPDIST,
  QW_P_BLEND,QW_P_XREPEAT,QW_P_YREPEAT,QW_P_XOFFSET,QW_P_YOFFSET,QW_P_SECTNUM,QW_P_STATNUM,QW_P_ANG,QW_P_OWNER,
  QW_P_XVEL,QW_P_YVEL,QW_P_ZVEL,QW_P_LOTAG,QW_P_HITAG,QW_P_EXTRA};
 uint32_t m=0; unsigned n;
 for(n=0;n<23u;++n)if(excl>>n&1u)m|=1u<<decl[n];
 return m;
}

/* ---- sector reference boxes ---- */
uint32_t qw_boxes_bytes(int32_t sectors) { return ((uint32_t)sectors*sizeof(qw_box_t)+15u)&~15u; }
static uint8_t width_of(int64_t extent)
{
 uint8_t w=0;
 while(w<32u && extent>=((int64_t)1<<w))++w;
 return w;
}
void qw_boxes_build(qw_boxes_t *b, void *storage)
{
 int32_t s,k;
 b->box=storage; b->sectors=numsectors; b->walls=numwalls; b->sorted=1;
 for(s=0;s<numsectors;++s) {
  const sectortype *sec=&sector[s]; qw_box_t *x=&b->box[s];
  int64_t x0=INT32_MAX,x1=INT32_MIN,y0=INT32_MAX,y1=INT32_MIN,z0,z1;
  for(k=sec->wallptr;k<sec->wallptr+sec->wallnum && k>=0 && k<numwalls;++k) {
   if(wall[k].x<x0)x0=wall[k].x;
   if(wall[k].x>x1)x1=wall[k].x;
   if(wall[k].y<y0)y0=wall[k].y;
   if(wall[k].y>y1)y1=wall[k].y;
  }
  if(x0>x1)x0=x1=y0=y1=0;
  z0=sec->ceilingz<sec->floorz ? sec->ceilingz : sec->floorz;
  z1=sec->ceilingz<sec->floorz ? sec->floorz : sec->ceilingz;
  x0-=1024; x1+=1024; y0-=1024; y1+=1024; z0-=16384; z1+=16384;
  if(x0<INT32_MIN)x0=INT32_MIN;
  if(y0<INT32_MIN)y0=INT32_MIN;
  if(z0<INT32_MIN)z0=INT32_MIN;
  x->x0=(int32_t)x0; x->y0=(int32_t)y0; x->z0=(int32_t)z0;
  x->wx=width_of(x1-x0); x->wy=width_of(y1-y0); x->wz=width_of(z1-z0); x->pad=0;
  if(s && sec->wallptr<sector[s-1].wallptr)b->sorted=0;
 }
}
const qw_box_t *qw_box(const qw_boxes_t *b, int32_t sect)
{
 static const qw_box_t none={0,0,0,0,0,0,0};
 return sect>=0 && sect<b->sectors ? &b->box[sect] : &none;
}
int32_t qw_wall_sector(const qw_boxes_t *b, int32_t w)
{
 int32_t lo=0,hi=b->sectors-1,s;
 if(w<0 || w>=b->walls)return -1;
 if(!b->sorted) {
  for(s=0;s<b->sectors;++s)if(w>=sector[s].wallptr && w<sector[s].wallptr+sector[s].wallnum)return s;
  return -1;
 }
 while(lo<hi) { int32_t mid=(lo+hi+1)/2; if(sector[mid].wallptr<=w)lo=mid; else hi=mid-1; }
 return w>=sector[lo].wallptr && w<sector[lo].wallptr+sector[lo].wallnum ? lo : -1;
}

/* ---- the join image ---- */
/* Member widths of the records in declaration order (no padding: the
 * sizes are b64/build.h's asserted 40, 32 and 44). */
static const uint8_t sec_members[]={2,2,4,4,2,2,2,2,1,1,1,1,2,2,1,1,1,1,1,1,2,2,2};
static const uint8_t wall_members[]={4,4,2,2,2,2,2,2,1,1,1,1,1,1,2,2,2};
static const uint8_t spr_members[]={4,4,4,2,2,1,1,1,1,1,1,1,1,2,2,2,2,2,2,2,2,2,2};
static uint32_t native(const uint8_t *p, unsigned w)
{
 if(w==4) { uint32_t v; memcpy(&v,p,4); return v; }
 if(w==2) { uint16_t v; memcpy(&v,p,2); return v; }
 return *p;
}
static void put_native(uint8_t *p, unsigned w, uint32_t v)
{
 if(w==4)memcpy(p,&v,4);
 else if(w==2) { uint16_t h=(uint16_t)v; memcpy(p,&h,2); }
 else *p=(uint8_t)v;
}
/* Record `rec` member-wise LE xor'd into out; returns the bytes. */
static uint32_t rec_xor(uint8_t *out, const uint8_t *rec, const uint8_t *m, unsigned n)
{
 unsigned k,b; uint32_t at=0;
 for(k=0;k<n;++k) {
  uint32_t v=native(rec+at,m[k]);
  for(b=0;b<m[k];++b)out[at+b]^=(uint8_t)(v>>(8u*b));
  at+=m[k];
 }
 return at;
}
static uint32_t rec_load(const uint8_t *in, uint8_t *rec, const uint8_t *m, unsigned n)
{
 unsigned k,b; uint32_t at=0;
 for(k=0;k<n;++k) {
  uint32_t v=0;
  for(b=0;b<m[k];++b)v|=(uint32_t)in[at+b]<<(8u*b);
  put_native(rec+at,m[k],v);
  at+=m[k];
 }
 return at;
}
#define NSEC (sizeof(sec_members))
#define NWALL (sizeof(wall_members))
#define NSPR (sizeof(spr_members))
uint32_t qw_image_bytes(const qw_image_t *im)
{
 uint32_t p=(uint32_t)im->spritepool;
 return (uint32_t)im->numsectors*(40u+im->e_sec)+(uint32_t)im->numwalls*(32u+im->e_wall)+p*(44u+4u+im->e_spr)+
        bitmap_size(p)+4u+QW_AMBIENTS*28u+16u;
}
static void xor_bytes(uint8_t *out, const uint8_t *src, uint32_t n)
{ uint32_t k; if(src)for(k=0;k<n;++k)out[k]^=src[k]; }
static void xor_u32(uint8_t *out, uint32_t v) { out[0]^=(uint8_t)v; out[1]^=(uint8_t)(v>>8); out[2]^=(uint8_t)(v>>16); out[3]^=(uint8_t)(v>>24); }
void qw_image_xor(uint8_t *out, const qw_image_t *im)
{
 int32_t k; uint32_t p=(uint32_t)im->spritepool,j;
 for(k=0;k<im->numsectors;++k)out+=rec_xor(out,(const uint8_t *)&im->sectors[k],sec_members,NSEC);
 for(k=0;k<im->numwalls;++k)out+=rec_xor(out,(const uint8_t *)&im->walls[k],wall_members,NWALL);
 for(j=0;j<p;++j)out+=rec_xor(out,(const uint8_t *)&im->sprites[j],spr_members,NSPR);
 xor_bytes(out,im->present,bitmap_size(p)); out+=bitmap_size(p);
 for(j=0;j<p;++j,out+=4)xor_u32(out,im->keys ? im->keys[j] : 0u);
 xor_bytes(out,im->sector_extra,(uint32_t)im->numsectors*im->e_sec); out+=(uint32_t)im->numsectors*im->e_sec;
 xor_bytes(out,im->sprite_extra,p*im->e_spr); out+=p*im->e_spr;
 xor_bytes(out,im->wall_extra,(uint32_t)im->numwalls*im->e_wall); out+=(uint32_t)im->numwalls*im->e_wall;
 if(im->engine) {
  const qw_engine_t *e=im->engine;
  xor_u32(out,e->ambients);
  for(j=0;j<QW_AMBIENTS;++j)for(k=0;k<7;++k)xor_u32(out+4u+28u*j+4u*(uint32_t)k,(uint32_t)e->ambient[j][k]);
  out+=4u+QW_AMBIENTS*28u;
  xor_u32(out,(uint32_t)e->snd_track); xor_u32(out+4,(uint32_t)e->snd_loop);
  xor_u32(out+8,(uint32_t)e->music_episode); xor_u32(out+12,(uint32_t)e->music_level);
 }
}
static uint32_t rd32le(const uint8_t *p) { return qw_rd32(p); }
void qw_image_load(const uint8_t *in, const qw_image_t *im)
{
 int32_t k; uint32_t p=(uint32_t)im->spritepool,j;
 for(k=0;k<im->numsectors;++k) {
  if(im->sectors)rec_load(in,(uint8_t *)&im->sectors[k],sec_members,NSEC);
  in+=40;
 }
 for(k=0;k<im->numwalls;++k) {
  if(im->walls)rec_load(in,(uint8_t *)&im->walls[k],wall_members,NWALL);
  in+=32;
 }
 for(j=0;j<p;++j) {
  if(im->sprites)rec_load(in,(uint8_t *)&im->sprites[j],spr_members,NSPR);
  in+=44;
 }
 if(im->present)memcpy(im->present,in,bitmap_size(p));
 in+=bitmap_size(p);
 for(j=0;j<p;++j,in+=4)if(im->keys)im->keys[j]=rd32le(in);
 if(im->sector_extra)memcpy(im->sector_extra,in,(uint32_t)im->numsectors*im->e_sec);
 in+=(uint32_t)im->numsectors*im->e_sec;
 if(im->sprite_extra)memcpy(im->sprite_extra,in,p*im->e_spr);
 in+=p*im->e_spr;
 if(im->wall_extra)memcpy(im->wall_extra,in,(uint32_t)im->numwalls*im->e_wall);
 in+=(uint32_t)im->numwalls*im->e_wall;
 if(im->engine) {
  qw_engine_t *e=im->engine;
  e->ambients=rd32le(in);
  if(e->ambients>QW_AMBIENTS)e->ambients=QW_AMBIENTS;
  for(j=0;j<QW_AMBIENTS;++j)for(k=0;k<7;++k)e->ambient[j][k]=(int32_t)rd32le(in+4u+28u*j+4u*(uint32_t)k);
  in+=4u+QW_AMBIENTS*28u;
  e->snd_track=(int32_t)rd32le(in); e->snd_loop=(int32_t)rd32le(in+4);
  e->music_episode=(int32_t)rd32le(in+8); e->music_level=(int32_t)rd32le(in+12);
 }
}

/* ---- world hash ---- */
static uint32_t put_field(uint8_t *b, int32_t v, unsigned w)
{
 unsigned k;
 for(k=0;k<w;++k)b[k]=(uint8_t)((uint32_t)v>>(8u*k));
 return w;
}
uint32_t qw_world_hash(int32_t spritepool, const uint8_t *present, const uint32_t *keys, uint32_t excl, int32_t own,
                       const spritetype *own_sprite)
{
 uint8_t b[96]; uint32_t crc=0,n; int32_t i; unsigned f;
 for(i=0;i<numsectors;++i) {
  for(n=0,f=0;f<QW_S_COUNT;++f)if(QW_S_GEOM_MASK>>f&1u)n+=put_field(b+n,qw_sector_field(&sector[i],f),qw_sector_width[f]);
  crc=Bcrc32(b,(int)n,crc);
 }
 for(i=0;i<numwalls;++i) {
  for(n=0,f=0;f<QW_W_COUNT;++f)if(QW_W_GEOM_MASK>>f&1u)n+=put_field(b+n,qw_wall_field(&wall[i],f),qw_wall_width[f]);
  crc=Bcrc32(b,(int)n,crc);
 }
 for(i=0;i<spritepool && i<build_spritepool;++i) {
  const spritetype *s=i==own && own_sprite ? own_sprite : &sprite[i];
  if(!(present[i>>3]>>(i&7)&1u))continue;
  n=put_field(b,i,2); n+=put_field(b+n,(int32_t)keys[i],4);
  for(f=0;f<QW_P_COUNT;++f)if(!(excl>>f&1u))n+=put_field(b+n,qw_sprite_field(s,f),qw_sprite_width[f]);
  crc=Bcrc32(b,(int)n,crc);
 }
 return crc;
}
