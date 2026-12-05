/* SPDX-License-Identifier: MIT */
/* The QW server's world side (docs/design/net-qw.md 4, 5, 8.1; host only):
 * entry keys and the per-tick change scan, the join image, the per-client
 * field tracking (4.1), the visible set (5), and one frame per client per
 * tick by priority within the budget (4.3, 4.4), with the world hash (4.7).
 * engine/net/qws.h. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "engine/net/qws.h"
#include "b64/map.h"
#include "b64/save.h"
#include "b64/code.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"

static void *zalloc(size_t n)
{
 void *p=calloc(1,n);
 if(!p)sys_error("qw-server: out of memory (%lu bytes)",(unsigned long)n);
 return p;
}
/* Scratch of the frame builder and the model's join tables. */
static uint32_t *vsec, *pin, stamp;
static int16_t *queue;
static uint8_t *tmp_present, *tmp_sx, *tmp_px, *tmp_wx, *hash_present;
static sectortype *tmp_sec; static walltype *tmp_wall; static spritetype *tmp_spr; static uint32_t *tmp_keys;
static uint8_t *wbuf;           /* exact-size writes */
#define WBUF 65536u
typedef struct { uint8_t sec, cls, op, taken, body; int32_t score, index; uint32_t fields, xmask, est; } cand_t;
static cand_t *cand, **order, **sel;
static uint32_t cand_max;
static uint32_t image_max, payload_max, frags_max;

void qws_world_alloc(void)
{
 qw_image_t im;
 memset(&im,0,sizeof(im));
 im.numsectors=QWS_SECT_MAX; im.numwalls=QWS_WALL_MAX; im.spritepool=QWS_SPR_MAX;
 im.e_sec=QWS_SX; im.e_spr=QWS_PX; im.e_wall=QWS_WX;
 image_max=qw_image_bytes(&im); payload_max=image_max+65536u; frags_max=payload_max/B64_QW_JOIN_FRAG+1u;
 qws.present=zalloc(bitmap_size(QWS_SPR_MAX)); hash_present=zalloc(bitmap_size(QWS_SPR_MAX));
 qws.keys=zalloc(QWS_SPR_MAX*4u); qws.prev_keys=zalloc(QWS_SPR_MAX*4u);
 qws.sec_x=zalloc(QWS_SECT_MAX*QWS_SX); qws.wall_x=zalloc(QWS_WALL_MAX*QWS_WX); qws.spr_x=zalloc(QWS_SPR_MAX*QWS_PX);
 qws.prev_sec_x=zalloc(QWS_SECT_MAX*QWS_SX); qws.prev_wall_x=zalloc(QWS_WALL_MAX*QWS_WX); qws.prev_spr_x=zalloc(QWS_SPR_MAX*QWS_PX);
 qws.prev_sec=zalloc(QWS_SECT_MAX*sizeof(sectortype)); qws.prev_wall=zalloc((QWS_WALL_MAX+1)*sizeof(walltype));
 qws.prev_spr=zalloc(QWS_SPR_MAX*sizeof(spritetype));
 qws.sbox=zalloc(QWS_SECT_MAX*sizeof(*qws.sbox));
 qws.b0=zalloc(image_max); qws.scratch_image=zalloc(image_max);
 if(posix_memalign((void **)&qws.work,16,B64_SAVE_CODEC_WORK))sys_error("qw-server: codec work");
 qws.box_store=zalloc(qw_boxes_bytes(QWS_SECT_MAX));
 vsec=zalloc(QWS_SECT_MAX*4u); pin=zalloc(QWS_SPR_MAX*4u); queue=zalloc(QWS_SECT_MAX*2u);
 tmp_present=zalloc(bitmap_size(QWS_SPR_MAX)); tmp_keys=zalloc(QWS_SPR_MAX*4u);
 tmp_sx=zalloc(QWS_SECT_MAX*QWS_SX); tmp_px=zalloc(QWS_SPR_MAX*QWS_PX); tmp_wx=zalloc(QWS_WALL_MAX*QWS_WX);
 tmp_sec=zalloc(QWS_SECT_MAX*sizeof(sectortype)); tmp_wall=zalloc(QWS_WALL_MAX*sizeof(walltype));
 tmp_spr=zalloc(QWS_SPR_MAX*sizeof(spritetype));
 wbuf=zalloc(WBUF);
 cand_max=QWS_SECT_MAX+QWS_WALL_MAX+2u*QWS_SPR_MAX+QWS_EV_RING+QWS_REL_RING+QWS_RECS;
 cand=zalloc(cand_max*sizeof(*cand)); order=zalloc(cand_max*sizeof(*order)); sel=zalloc(cand_max*sizeof(*sel));
}
void qws_track_alloc(qws_client_t *c)
{
 qws_track_t *t=&c->t;
 t->sv=zalloc(QWS_SECT_MAX*QW_S_COUNT*4u); t->sf=zalloc(QWS_SECT_MAX*QW_S_COUNT*2u);
 t->sxv=zalloc(QWS_SECT_MAX*QWS_SX); t->sxf=zalloc(QWS_SECT_MAX*QWS_SX*2u);
 t->wv=zalloc(QWS_WALL_MAX*QW_W_COUNT*4u); t->wf=zalloc(QWS_WALL_MAX*QW_W_COUNT*2u);
 t->wxv=zalloc(QWS_WALL_MAX*QWS_WX); t->wxf=zalloc(QWS_WALL_MAX*QWS_WX*2u);
 t->pv=zalloc(QWS_SPR_MAX*QW_P_COUNT*4u); t->pf=zalloc(QWS_SPR_MAX*QW_P_COUNT*2u);
 t->pxv=zalloc(QWS_SPR_MAX*QWS_PX); t->pxf=zalloc(QWS_SPR_MAX*QWS_PX*2u);
 t->pkey=zalloc(QWS_SPR_MAX*4u); t->pres=zalloc(QWS_SPR_MAX); t->presf=zalloc(QWS_SPR_MAX*2u);
 t->schk=zalloc(QWS_SECT_MAX); t->wchk=zalloc(QWS_WALL_MAX); t->pchk=zalloc(QWS_SPR_MAX);
 t->sdef=zalloc(QWS_SECT_MAX*2u); t->wdef=zalloc(QWS_WALL_MAX*2u); t->pdef=zalloc(QWS_SPR_MAX*2u);
 t->srun=zalloc(QWS_SECT_MAX*4u); t->wrun=zalloc(QWS_WALL_MAX*4u); t->prun=zalloc(QWS_SPR_MAX*4u);
 c->image=zalloc(image_max); c->payload=zalloc(payload_max);
 c->frag_acked=zalloc(frags_max); c->frag_at=zalloc(frags_max*4u);
 c->rel=zalloc(QWS_REL_RING*sizeof(qws_rel_t));
 c->hist=zalloc((B64_NET_MSG_MAX+1u)*4u);
}
int qws_applied(const qws_client_t *c, uint16_t f) { return c->t.applied[f>>3]>>(f&7)&1; }

/* ---- the world ---- */
static void image_of(qw_image_t *im, sectortype *s, walltype *w, spritetype *p, uint8_t *present, uint32_t *keys,
                     uint8_t *sx, uint8_t *px, uint8_t *wx, qw_engine_t *e)
{
 memset(im,0,sizeof(*im));
 im->sectors=s; im->walls=w; im->sprites=p; im->numsectors=numsectors; im->numwalls=numwalls; im->spritepool=build_spritepool;
 im->present=present; im->keys=keys; im->sector_extra=sx; im->sprite_extra=px; im->wall_extra=wx;
 im->e_sec=qws.layout.sector_extra; im->e_spr=qws.layout.sprite_extra; im->e_wall=qws.layout.wall_extra; im->engine=e;
}
static void present_bits(void)
{
 int32_t i;
 memset(qws.present,0,bitmap_size(build_spritepool));
 for(i=0;i<build_spritepool;++i)if(sprite[i].statnum!=MAXSTATUS)qws.present[i>>3]|=(uint8_t)(1u<<(i&7));
}
static void boxes_now(void)
{
 int32_t s,k;
 for(s=0;s<numsectors;++s) {
  int32_t *b=qws.sbox[s];
  b[0]=b[1]=INT32_MAX; b[2]=b[3]=INT32_MIN;
  for(k=sector[s].wallptr;k<sector[s].wallptr+sector[s].wallnum && k<numwalls;++k) {
   if(wall[k].x<b[0])b[0]=wall[k].x;
   if(wall[k].y<b[1])b[1]=wall[k].y;
   if(wall[k].x>b[2])b[2]=wall[k].x;
   if(wall[k].y>b[3])b[3]=wall[k].y;
  }
  if(b[0]>b[2])b[0]=b[1]=b[2]=b[3]=0;
 }
}
/* Every live client looks at item `i` of kind 0 sector, 1 wall, 2 sprite. */
static void chk_all(int kind, int32_t i)
{
 int32_t k;
 for(k=0;k<qws.slots;++k) {
  qws_client_t *c=qws.c[k];
  if(c->state==QWS_FREE)continue;
  if(kind==0)c->t.schk[i]=1; else if(kind==1)c->t.wchk[i]=1; else c->t.pchk[i]=1;
 }
}
void qws_world_bind(void)
{
 int32_t i; qw_image_t im;
 if(numsectors>QWS_SECT_MAX || numwalls>QWS_WALL_MAX || build_spritepool>QWS_SPR_MAX)
  sys_error("qw-server: map %s exceeds the server's maxima",qws.map);
 qw_boxes_build(&qws.boxes,qws.box_store);
 qws.ctx.boxes=&qws.boxes; qws.ctx.layout=&qws.layout;
 for(i=0;i<build_spritepool;++i)qws.keys[i]=(uint32_t)i;
 qws.key_next=qws.key_base=(uint32_t)build_spritepool;
 present_bits();
 /* B0: the tables as the load bound them, key = slot, no extras, no engine state */
 image_of(&im,sector,wall,sprite,qws.present,qws.keys,NULL,NULL,NULL,NULL);
 qws.image_bytes=qw_image_bytes(&im);
 memset(qws.b0,0,qws.image_bytes);
 qw_image_xor(qws.b0,&im);
 qws.b0_crc=Bcrc32(qws.b0,(int)qws.image_bytes,0);
 memset(&qws.engine,0,sizeof(qws.engine));
 qws.engine.music_episode=qws.engine.music_level=-1;
 memcpy(qws.prev_sec,sector,(size_t)numsectors*sizeof(sectortype));
 memcpy(qws.prev_wall,wall,(size_t)numwalls*sizeof(walltype));
 memcpy(qws.prev_spr,sprite,(size_t)build_spritepool*sizeof(spritetype));
 memcpy(qws.prev_keys,qws.keys,(size_t)build_spritepool*4u);
 memset(qws.sec_x,0,QWS_SECT_MAX*QWS_SX); memset(qws.wall_x,0,QWS_WALL_MAX*QWS_WX); memset(qws.spr_x,0,QWS_SPR_MAX*QWS_PX);
 memset(qws.prev_sec_x,0,QWS_SECT_MAX*QWS_SX); memset(qws.prev_wall_x,0,QWS_WALL_MAX*QWS_WX);
 memset(qws.prev_spr_x,0,QWS_SPR_MAX*QWS_PX);
 boxes_now();
}
void qws_world_after(void)
{
 int32_t s,i,w,P=build_spritepool;
 uint32_t es=qws.layout.sector_extra,ep=qws.layout.sprite_extra,ew=qws.layout.wall_extra;
 /* Entry keys (4.2.4): along each sector chain keys ascend; a sprite that
  * entered this tick (new, or from another sector) or breaks the order
  * gets the next key, and so does every sprite after it in the chain
  * (the tail discipline puts entries at the tail, in entry order). */
 qws.key_base=qws.key_next;
 for(s=0;s<numsectors;++s) {
  uint32_t last=0; int any=0,renew=0;
  for(i=headspritesect[s];i>=0;i=nextspritesect[i]) {
   const spritetype *p=&qws.prev_spr[i];
   if(!renew && ((any && qws.keys[i]<=last) || p->statnum==MAXSTATUS || p->sectnum!=s))renew=1;
   if(renew)qws.keys[i]=qws.key_next++;
   last=qws.keys[i]; any=1;
  }
 }
 present_bits();
 /* the game's extras of this tick */
 if(es && game_net_sector_extra)for(s=0;s<numsectors;++s)game_net_sector_extra(s,qws.sec_x+(uint32_t)s*es);
 if(ew && game_net_wall_extra)for(w=0;w<numwalls;++w)game_net_wall_extra(w,qws.wall_x+(uint32_t)w*ew);
 if(ep && game_net_sprite_extra)for(i=0;i<P;++i) {
  if(sprite[i].statnum!=MAXSTATUS)game_net_sprite_extra(i,qws.spr_x+(uint32_t)i*ep);
  else memset(qws.spr_x+(uint32_t)i*ep,0,ep);
 }
 /* what changed since the last look, for every client's tracking */
 for(s=0;s<numsectors;++s) {
  const sectortype *a=&sector[s],*b=&qws.prev_sec[s];
  if(!memcmp(a,b,sizeof(*a)) && !memcmp(qws.sec_x+(uint32_t)s*es,qws.prev_sec_x+(uint32_t)s*es,es))continue;
  if(a->wallptr!=b->wallptr || a->wallnum!=b->wallnum)
   sys_error("qw-server: sector %ld topology changed (wallptr/wallnum are never sent)",(long)s);
  chk_all(0,s);
  qws.prev_sec[s]=*a; memcpy(qws.prev_sec_x+(uint32_t)s*es,qws.sec_x+(uint32_t)s*es,es);
 }
 for(w=0;w<numwalls;++w) {
  const walltype *a=&wall[w],*b=&qws.prev_wall[w];
  if(!memcmp(a,b,sizeof(*a)) && !memcmp(qws.wall_x+(uint32_t)w*ew,qws.prev_wall_x+(uint32_t)w*ew,ew))continue;
  if(a->point2!=b->point2 || a->nextwall!=b->nextwall || a->nextsector!=b->nextsector)
   sys_error("qw-server: wall %ld topology changed (point2/nextwall/nextsector are never sent)",(long)w);
  chk_all(1,w);
  qws.prev_wall[w]=*a; memcpy(qws.prev_wall_x+(uint32_t)w*ew,qws.wall_x+(uint32_t)w*ew,ew);
 }
 for(i=0;i<P;++i) {
  if(!memcmp(&sprite[i],&qws.prev_spr[i],sizeof(spritetype)) && qws.keys[i]==qws.prev_keys[i] &&
     !memcmp(qws.spr_x+(uint32_t)i*ep,qws.prev_spr_x+(uint32_t)i*ep,ep))continue;
  chk_all(2,i);
  qws.prev_spr[i]=sprite[i]; qws.prev_keys[i]=qws.keys[i];
  memcpy(qws.prev_spr_x+(uint32_t)i*ep,qws.spr_x+(uint32_t)i*ep,ep);
 }
 boxes_now();
}

/* ---- join (8.1) ---- */
uint32_t qws_join_build(qws_client_t *c)
{
 qw_image_t im; uint32_t k,n=qws.image_bytes; int32_t coded;
 image_of(&im,sector,wall,sprite,qws.present,qws.keys,qws.sec_x,qws.spr_x,qws.wall_x,&qws.engine);
 if(qw_image_bytes(&im)!=n)sys_error("qw-server: join image %lu bytes, B0 %lu",(unsigned long)qw_image_bytes(&im),(unsigned long)n);
 memset(c->image,0,n);
 qw_image_xor(c->image,&im);
 for(k=0;k<n;++k)qws.scratch_image[k]=(uint8_t)(c->image[k]^qws.b0[k]);
 code_loading_begin(); if(!code_is_loaded("save"))code_load("save"); code_loading_end();
 coded=b64_save_encode(qws.scratch_image,n,c->payload,payload_max,qws.work);
 code_loading_begin(); code_unload("save"); code_loading_end();
 if(coded<=0)sys_error("qw-server: join image encode %ld",(long)coded);
 c->payload_bytes=(uint32_t)coded;
 c->frags=(c->payload_bytes+B64_QW_JOIN_FRAG-1u)/B64_QW_JOIN_FRAG;
 memset(c->frag_acked,0,c->frags); memset(c->frag_at,0,c->frags*4u);
 c->frags_acked=c->frag_next=c->join_resent=c->join_sent=0;
 return c->payload_bytes;
}
void qws_model_init(qws_client_t *c)
{
 qws_track_t *t=&c->t; qw_image_t im; int32_t s,w,i; unsigned f,b; uint16_t fr;
 uint32_t es=qws.layout.sector_extra,ep=qws.layout.sprite_extra,ew=qws.layout.wall_extra;
 image_of(&im,tmp_sec,tmp_wall,tmp_spr,tmp_present,tmp_keys,tmp_sx,tmp_px,tmp_wx,NULL);
 qw_image_load(c->image,&im);
 fr=c->init_frame=c->frame;
 c->ack_newest=fr; c->hash_next=0;
 c->move_acked_any=0; c->body_acked=-1;
 for(b=0;b<256u;++b)c->frame_body[b]=-2;
 memset(t->applied,0,sizeof(t->applied));
 t->applied[fr>>3]|=(uint8_t)(1u<<(fr&7));
 for(s=0;s<numsectors;++s) {
  for(f=0;f<QW_S_COUNT;++f) { t->sv[s*QW_S_COUNT+(int32_t)f]=qw_sector_field(&tmp_sec[s],f); t->sf[s*QW_S_COUNT+(int32_t)f]=fr; }
  for(b=0;b<es;++b) { t->sxv[s*QWS_SX+(int32_t)b]=tmp_sx[(uint32_t)s*es+b]; t->sxf[s*QWS_SX+(int32_t)b]=fr; }
  t->schk[s]=1; t->sdef[s]=0;
 }
 for(w=0;w<numwalls;++w) {
  for(f=0;f<QW_W_COUNT;++f) { t->wv[w*QW_W_COUNT+(int32_t)f]=qw_wall_field(&tmp_wall[w],f); t->wf[w*QW_W_COUNT+(int32_t)f]=fr; }
  for(b=0;b<ew;++b) { t->wxv[w*QWS_WX+(int32_t)b]=tmp_wx[(uint32_t)w*ew+b]; t->wxf[w*QWS_WX+(int32_t)b]=fr; }
  t->wchk[w]=1; t->wdef[w]=0;
 }
 for(i=0;i<build_spritepool;++i) {
  for(f=0;f<QW_P_COUNT;++f) { t->pv[i*QW_P_COUNT+(int32_t)f]=qw_sprite_field(&tmp_spr[i],f); t->pf[i*QW_P_COUNT+(int32_t)f]=fr; }
  for(b=0;b<ep;++b) { t->pxv[i*QWS_PX+(int32_t)b]=tmp_px[(uint32_t)i*ep+b]; t->pxf[i*QWS_PX+(int32_t)b]=fr; }
  t->pkey[i]=tmp_keys[i]; t->pres[i]=(uint8_t)(tmp_present[i>>3]>>(i&7)&1u); t->presf[i]=fr;
  t->pchk[i]=1; t->pdef[i]=0;
 }
 /* records: every word dirty (they are not in the image) */
 for(f=0;f<QWS_RECS;++f) { for(b=0;b<QWS_REC_WORDS;++b) { t->rv[f][b]=0; t->rf[f][b]=(uint16_t)(fr-1u); } t->rdef[f]=0; }
 c->since_hash=0; c->hash_due=1;
}
void qws_model_refresh(qws_client_t *c)
{
 qws_track_t *t=&c->t;
 memset(t->applied,0,sizeof(t->applied));
 memset(t->schk,1,(size_t)numsectors); memset(t->wchk,1,(size_t)numwalls); memset(t->pchk,1,(size_t)build_spritepool);
 c->hash_due=1;
}

/* ---- visibility (5) ---- */
typedef struct { int32_t x, y; } pt_t;
static pt_t far_pt[QWS_LINKS+1]; static int32_t far_n; static int64_t rp2;
static int64_t d2pt(int32_t x, int32_t y, const pt_t *p) { int64_t dx=(int64_t)x-p->x,dy=(int64_t)y-p->y; return dx*dx+dy*dy; }
static int64_t d2box(const int32_t *b, const pt_t *p)
{
 int64_t dx=p->x<b[0] ? (int64_t)b[0]-p->x : p->x>b[2] ? (int64_t)p->x-b[2] : 0;
 int64_t dy=p->y<b[1] ? (int64_t)b[1]-p->y : p->y>b[3] ? (int64_t)p->y-b[3] : 0;
 return dx*dx+dy*dy;
}
/* Within the prediction region: R_p of the player or of a link's far end. */
static int in_region(int32_t x, int32_t y)
{ int32_t k; for(k=0;k<far_n;++k)if(d2pt(x,y,&far_pt[k])<=rp2)return 1; return 0; }
static int sect_in_region(int32_t s)
{ int32_t k; for(k=0;k<far_n;++k)if(d2box(qws.sbox[s],&far_pt[k])<=rp2)return 1; return 0; }
static int open_at(int32_t s, int32_t ns, int32_t x, int32_t y)
{
 int32_t c1,f1,c2,f2;
 getzsofslope((int16_t)s,x,y,&c1,&f1); getzsofslope((int16_t)ns,x,y,&c2,&f2);
 return (c1>c2 ? c1 : c2)<(f1<f2 ? f1 : f2);
}
static void flood(int32_t start, pt_t p, int32_t reach)
{
 const b64_map_t *m=b64_map_current(); uint32_t head=0,tail=0,l; vec2_t v;
 v.x=p.x; v.y=p.y;
 vsec[start]=stamp; queue[tail++]=(int16_t)start;
 while(head<tail) {
  int32_t s=queue[head++],w;
  for(w=sector[s].wallptr;w<sector[s].wallptr+sector[s].wallnum && w<numwalls;++w) {
   int32_t ns=wall[w].nextsector,d;
   if(ns<0 || ns>=numsectors || vsec[ns]==stamp)continue;
   d=getwalldist(v,w);
   if(d>reach)continue;
   if(open_at(s,ns,wall[w].x,wall[w].y) || open_at(s,ns,wall[wall[w].point2].x,wall[wall[w].point2].y)) {
    vsec[ns]=stamp; queue[tail++]=(int16_t)ns;
   } else if(d<=2048)vsec[ns]=stamp;   /* the margin: one sector deep */
  }
  if(m)for(l=0;l<m->linkcount;++l) {
   const b64_link_t *k=&m->links[l];
   if(k->ceiling>1u || k->sector!=s || k->target<0 || k->target>=numsectors || vsec[k->target]==stamp)continue;
   vsec[k->target]=stamp; queue[tail++]=k->target;
  }
 }
}

/* ---- candidates ---- */
static uint8_t rec_now[QWS_RECS][QWS_REC_WORDS*4u]; static uint32_t rec_bytes[QWS_RECS];
static uint32_t rec_mask[QWS_RECS][QWS_REC_WORDS/32u];
void qws_record_now(int32_t slot)
{
 memset(rec_now,0,sizeof(rec_now));
 rec_bytes[QWS_REC_GLOBAL]=qws.layout.global_bytes; rec_bytes[QWS_REC_MOVE]=qws.layout.move_bytes;
 rec_bytes[QWS_REC_HUD]=qws.layout.hud_bytes;
 if(game_net_global_record)(void)game_net_global_record(rec_now[QWS_REC_GLOBAL]);
 if(game_net_move_record)(void)game_net_move_record(slot,rec_now[QWS_REC_MOVE]);
 if(game_net_hud_record)(void)game_net_hud_record(slot,rec_now[QWS_REC_HUD]);
}
static uint32_t rec_word(unsigned r, uint32_t k) { return qw_rd32(rec_now[r]+4u*k); }
static void sector_item(int32_t s, uint32_t fields, uint32_t xm, qw_item_t *it)
{
 unsigned f,b; uint32_t es=qws.layout.sector_extra;
 memset(it,0,sizeof(*it)); it->index=s; it->fields=fields; it->xmask=xm;
 for(f=0;f<QW_S_COUNT;++f)if(fields>>f&1u)it->v[f]=qw_sector_field(&sector[s],f);
 for(b=0;b<es;++b)if(xm>>b&1u)it->x[b]=qws.sec_x[(uint32_t)s*es+b];
}
static void wall_item(int32_t w, uint32_t fields, uint32_t xm, qw_item_t *it)
{
 unsigned f,b; uint32_t ew=qws.layout.wall_extra;
 memset(it,0,sizeof(*it)); it->index=w; it->fields=fields; it->xmask=xm;
 for(f=0;f<QW_W_COUNT;++f)if(fields>>f&1u)it->v[f]=qw_wall_field(&wall[w],f);
 for(b=0;b<ew;++b)if(xm>>b&1u)it->x[b]=qws.wall_x[(uint32_t)w*ew+b];
}
static void sprite_item(int32_t i, uint32_t op, uint32_t fields, uint32_t xm, qw_item_t *it)
{
 unsigned f,b; uint32_t ep=qws.layout.sprite_extra;
 memset(it,0,sizeof(*it)); it->index=i; it->op=op;
 if(op==QW_OP_PLACE) { fields=QW_P_ALL&~qws.excl; xm=ep ? (1u<<ep)-1u : 0u; }
 it->fields=fields; it->xmask=xm; it->key=qws.keys[i];
 for(f=0;f<QW_P_COUNT;++f)if(fields>>f&1u)it->v[f]=qw_sprite_field(&sprite[i],f);
 for(b=0;b<ep;++b)if(xm>>b&1u)it->x[b]=qws.spr_x[(uint32_t)i*ep+b];
}
static uint32_t ev_bits(uint32_t prev, int first, const qw_event_t *e)
{
 uint32_t n=1u+qw_bits_v(first ? e->seq : e->seq-prev-1u)+2u+qw_bits_v(e->owner)+qw_bits_zv(e->x)+qw_bits_zv(e->y)+qw_bits_zv(e->z);
 if(e->type==QW_EV_SND)n+=qw_bits_zv(e->sfx)+qw_bits_zv(e->vol)+qw_bits_zv(e->pitch)+qw_bits_v(e->flags);
 return n;
}
static uint32_t rel_bits(uint32_t prev, int first, const qw_rel_t *r)
{ return 1u+qw_bits_v(first ? r->seq : r->seq-prev-1u)+4u+qw_bits_v(r->bytes)+8u*r->bytes; }
static uint32_t rec_bits(unsigned r)
{
 uint32_t words=(rec_bytes[r]+3u)/4u,k,n=words;
 for(k=0;k<words;++k)if(rec_mask[r][k>>5]>>(k&31u)&1u)n+=32u;
 return n;
}
static int cmp_prio(const void *a, const void *b)
{
 const cand_t *x=*(const cand_t *const *)a,*y=*(const cand_t *const *)b;
 if(x->cls!=y->cls)return x->cls<y->cls ? -1 : 1;
 if(x->score!=y->score)return x->score<y->score ? -1 : 1;
 if(x->sec!=y->sec)return x->sec<y->sec ? -1 : 1;
 return x->index<y->index ? -1 : x->index>y->index;
}
static int cmp_wire(const void *a, const void *b)
{
 const cand_t *x=*(const cand_t *const *)a,*y=*(const cand_t *const *)b;
 if(x->sec!=y->sec)return x->sec<y->sec ? -1 : 1;
 return x->index<y->index ? -1 : x->index>y->index;
}
static uint32_t ncand;
static void add(uint8_t sec, uint8_t cls, int32_t score, int32_t index, uint32_t fields, uint32_t xm, uint8_t op)
{
 cand_t *k;
 if(ncand>=cand_max)sys_error("qw-server: candidates");
 k=&cand[ncand++];
 k->sec=sec; k->cls=cls; k->score=score; k->index=index; k->fields=fields; k->xmask=xm; k->op=op; k->taken=0; k->est=0; k->body=0;
}
/* 1,024-unit distance bands (4.4). */
static int32_t band(int64_t d2)
{
 int32_t b=0;
 while(b<64 && (int64_t)(b+1)*(b+1)*1024*1024<=d2)++b;
 return b;
}
static qws_ev_t *ev_at(qws_client_t *c, uint32_t seq) { return &c->ev[seq%QWS_EV_RING]; }
static qws_rel_t *rel_at(qws_client_t *c, uint32_t seq) { return &c->rel[seq%QWS_REL_RING]; }
static void put_records(qw_fw_t *f, uint32_t flags)
{
 unsigned r;
 qw_section(f,QW_SEC_RECORDS);
 for(r=0;r<QWS_RECS;++r)if(flags>>(r+1u)&1u)qw_put_record(f,rec_now[r],rec_bytes[r],rec_mask[r]);
}
/* Write the selected candidates (wire order) as one frame into buf. */
static uint32_t write_frame(qws_client_t *c, const qw_frame_t *h, cand_t **s, uint32_t n, uint8_t *buf, uint32_t cap)
{
 qw_fw_t f; uint32_t k; int recs=(h->flags&(QW_FF_GLOBAL|QW_FF_MOVE|QW_FF_HUD))!=0; qw_item_t it;
 qw_frame_begin(&f,buf,cap,&qws.ctx,h);
 for(k=0;k<n;++k) {
  const cand_t *x=s[k];
  if(x->sec==QW_SEC_RECORDS)continue;
  if(f.section!=(int32_t)x->sec) {
   if(recs && x->sec>QW_SEC_RECORDS) { put_records(&f,h->flags); recs=0; }
   qw_section(&f,x->sec);
  }
  switch(x->sec) {
  case QW_SEC_SECTORS: sector_item(x->index,x->fields,x->xmask,&it); qw_put_sector(&f,&it); break;
  case QW_SEC_WALLS: wall_item(x->index,x->fields,x->xmask,&it); qw_put_wall(&f,&it); break;
  case QW_SEC_REMOVES: qw_put_remove(&f,x->index); break;
  case QW_SEC_SPRITES: sprite_item(x->index,x->op,x->fields,x->xmask,&it); qw_put_sprite(&f,&it,sprite[x->index].sectnum); break;
  case QW_SEC_EVENTS: qw_put_event(&f,&ev_at(c,(uint32_t)x->index)->e); break;
  default: { qws_rel_t *r=rel_at(c,(uint32_t)x->index); qw_put_reliable(&f,&r->r); r->sent=1; } break;
  }
 }
 if(recs)put_records(&f,h->flags);
 return qw_frame_finish(&f,h);
}

/* Where frame f stands for client c: applied; lost (not applied and at or
 * before the newest applied, which the client never applies late; or
 * older than two round trips and 4 ticks; or out of the 256-frame ring);
 * else in flight. */
enum { FS_APPLIED, FS_FLIGHT, FS_LOST };
static int fstate(const qws_client_t *c, uint16_t f)
{
 if(qws_applied(c,f))return FS_APPLIED;
 if((uint16_t)(c->frame-f)>=255u || (uint16_t)(c->ack_newest-f)<0x8000u)return FS_LOST;
 if(qws.step-c->frame_tick[f&255u]>2u*c->rtt_ticks+4u)return FS_LOST;
 return FS_FLIGHT;
}
/* One field (4.1): 0 clean (its carrier applied, value equal); 1 to send
 * (changed, or its carrier lost); 2 pending (its current value is in a
 * frame in flight: sent again only when that frame is lost, or in a frame
 * that carries the world hash, `full`). */
static int fld(const qws_client_t *c, uint16_t fr, int32_t carried, int32_t now, int full)
{
 int s;
 if(carried!=now)return 1;
 s=fstate(c,fr);
 return s==FS_APPLIED ? 0 : (s==FS_LOST || full) ? 1 : 2;
}
enum { ACT_NONE, ACT_PLACE, ACT_UPDATE, ACT_REMOVE };
/* 4.2.3: a present sprite is in the set or equal to the server's; a place
 * or remove in flight is repeated only when lost or overtaken, or when
 * `fl` (all fields not clean go). */
static int sprite_act(int pres, int S, int inv, int pst, uint32_t send, uint32_t xs, uint32_t chg, uint32_t xc, int fl)
{
 if(pres) {
  if(!S)return ACT_REMOVE;
  if(inv) {
   if(pst==FS_APPLIED)return (send || xs) ? ACT_UPDATE : ACT_NONE;
   return (pst==FS_LOST || chg || xc || fl) ? ACT_PLACE : ACT_NONE;
  }
  if(chg || xc)return ACT_REMOVE;
  if(pst==FS_APPLIED)return (send || xs) ? ACT_REMOVE : ACT_NONE;
  return (pst==FS_LOST || fl) ? ACT_REMOVE : ACT_NONE;
 }
 if(S && inv)return ACT_PLACE;
 return (pst==FS_LOST || (pst==FS_FLIGHT && fl)) ? ACT_REMOVE : ACT_NONE;
}
/* Items a hash frame (`full`) adds only to finish the world hash: in
 * flight already, so they go last and their deferral is not a deferral. */
#define CLS_HASH 8

/* One frame to client c of slot `slot` (4.3, 4.4). */
void qws_frame_send(qws_client_t *c, int32_t slot)
{
 qws_track_t *t=&c->t; uint16_t F=(uint16_t)(c->frame+1u);
 uint32_t es=qws.layout.sector_extra,ep=qws.layout.sprite_extra,ew=qws.layout.wall_extra;
 uint32_t t0=sys_time_us(),t1,t2,t3,k,nsel=0,budget,bits,bytes,used,deferred=0,cut=0,rel_first=0,rel_n=0,rel_hi=0;
 uint32_t bitems=0,bage[7]={0,0,0,0,0,0,0};   /* this frame's backlog: deferred items, oldest age per class */
 int32_t ps,psect=-1,s,w,i,P=build_spritepool,slack,kk; pt_t p={0,0};
 uint32_t disp_s=QW_S_DISPLAY_MASK|((qws.layout.tags&1u) ? QW_S_TAG_MASK : 0u);
 uint32_t disp_w=QW_W_DISPLAY_MASK|((qws.layout.tags&2u) ? QW_W_TAG_MASK : 0u);
 uint32_t all_s=QW_S_GEOM_MASK|disp_s,all_w=QW_W_GEOM_MASK|disp_w,all_p=QW_P_ALL&~qws.excl;
 qw_frame_t h; int rel_stop=0,hash=0,full;
 int move_sent=0,move_taken,withheld=0,ess=0; uint32_t nbody; int32_t bodies[64];
 const b64_map_t *m=b64_map_current();
 ++stamp;
 t->applied[F>>3]&=(uint8_t)~(1u<<(F&7));
 /* a frame that may carry the world hash carries every field not clean */
 full=(c->hash_due || c->since_hash+1u>=B64_QW_HASH_EVERY) && qws.step>=c->hash_next;
 /* the player, the region and the visible set (5) */
 ps=game_net_player_sprite ? game_net_player_sprite(slot) : -1;
 if(ps>=0 && ps<P && sprite[ps].statnum!=MAXSTATUS) { p.x=sprite[ps].x; p.y=sprite[ps].y; psect=sprite[ps].sectnum; }
 if(psect>=numsectors)psect=-1;
 slack=c->any_cmd ? (int32_t)(c->newest_cmd-qws.tick) : 0;
 kk=(int32_t)c->rtt_ticks+(slack>0 ? slack : 0);
 { int64_t r=272*(int64_t)kk+208; if(r<2048)r=2048; rp2=r*r; }
 far_n=0;
 if(psect>=0) {
  far_pt[far_n++]=p;
  if(m)for(k=0;k<m->linkcount && far_n<=QWS_LINKS;++k) {
   const b64_link_t *l=&m->links[k];
   if(l->ceiling>1u || l->sector<0 || l->sector>=numsectors || d2box(qws.sbox[l->sector],&p)>rp2)continue;
   far_pt[far_n].x=p.x+l->dx; far_pt[far_n].y=p.y+l->dy; ++far_n;
  }
  flood(psect,p,c->reach);
  for(s=0;s<numsectors;++s)if(vsec[s]==stamp)for(i=headspritesect[s];i>=0;i=nextspritesect[i])pin[i]=stamp;
  for(i=0;i<P;++i)if(sprite[i].statnum!=MAXSTATUS && pin[i]!=stamp && in_region(sprite[i].x,sprite[i].y))pin[i]=stamp;
  pin[ps]=stamp;
 } else {
  /* no body: everything is in view */
  for(s=0;s<numsectors;++s)vsec[s]=stamp;
  for(i=0;i<P;++i)if(sprite[i].statnum!=MAXSTATUS)pin[i]=stamp;
 }
 t1=sys_time_us();
 /* candidates: every item with fields to send (4.1, 4.2) */
 ncand=0;
 for(s=0;s<numsectors;++s) {
  uint32_t send=0,pend=0,xs=0,xp=0,out,real=0; unsigned f,b; int inv=vsec[s]==stamp,st;
  if(!t->schk[s])continue;
  for(f=0;f<QW_S_COUNT;++f) {
   int32_t j=s*QW_S_COUNT+(int32_t)f;
   if(!(all_s>>f&1u))continue;
   st=fld(c,t->sf[j],t->sv[j],qw_sector_field(&sector[s],f),0);
   if(st==1)real|=1u<<f; else if(st==2 && full)st=1;
   if(st==1)send|=1u<<f; else if(st==2)pend|=1u<<f;
  }
  for(b=0;b<es;++b) {
   int32_t j=s*QWS_SX+(int32_t)b;
   st=fld(c,t->sxf[j],t->sxv[j],qws.sec_x[(uint32_t)s*es+b],0);
   if(st==1)real|=1u<<31; else if(st==2 && full)st=1;
   if(st==1)xs|=1u<<b; else if(st==2)xp|=1u<<b;
  }
  if(!send && !pend && !xs && !xp) { t->schk[s]=0; continue; }
  out=send&(QW_S_GEOM_MASK|(inv ? disp_s : 0u));
  if(!out && !xs)continue;
  {
   int geo=(out&QW_S_GEOM_MASK) || xs; int64_t d=psect>=0 ? d2box(qws.sbox[s],&p) : 0;
   uint8_t cls=geo ? (psect<0 || sect_in_region(s) ? 2 : 5) : 6;
   if(!(real&((QW_S_GEOM_MASK|(inv ? disp_s : 0u))|1u<<31)))cls=CLS_HASH;
   add(QW_SEC_SECTORS,cls,band(d)-2*(int32_t)t->sdef[s],s,out,xs,0);
  }
 }
 for(w=0;w<numwalls;++w) {
  uint32_t send=0,pend=0,xs=0,xp=0,out,real=0; unsigned f,b; int32_t ws; int inv,st;
  if(!t->wchk[w])continue;
  ws=qw_wall_sector(&qws.boxes,w); inv=ws>=0 && vsec[ws]==stamp;
  for(f=0;f<QW_W_COUNT;++f) {
   int32_t j=w*QW_W_COUNT+(int32_t)f;
   if(!(all_w>>f&1u))continue;
   st=fld(c,t->wf[j],t->wv[j],qw_wall_field(&wall[w],f),0);
   if(st==1)real|=1u<<f; else if(st==2 && full)st=1;
   if(st==1)send|=1u<<f; else if(st==2)pend|=1u<<f;
  }
  for(b=0;b<ew;++b) {
   int32_t j=w*QWS_WX+(int32_t)b;
   st=fld(c,t->wxf[j],t->wxv[j],qws.wall_x[(uint32_t)w*ew+b],0);
   if(st==1 && inv)real|=1u<<31; else if(st==2 && full)st=1;
   if(st==1)xs|=1u<<b; else if(st==2)xp|=1u<<b;
  }
  if(!send && !pend && !xs && !xp) { t->wchk[w]=0; continue; }
  out=send&(QW_W_GEOM_MASK|(inv ? disp_w : 0u));
  if(!inv)xs=0;   /* wall extras go as display */
  if(!out && !xs)continue;
  {
   int64_t d=psect>=0 && ws>=0 ? d2box(qws.sbox[ws],&p) : 0;
   uint8_t cls=(out&QW_W_GEOM_MASK) ? (psect<0 || (ws>=0 && sect_in_region(ws)) ? 2 : 5) : 6;
   if(!(real&((QW_W_GEOM_MASK|(inv ? disp_w : 0u))|1u<<31)))cls=CLS_HASH;
   add(QW_SEC_WALLS,cls,band(d)-2*(int32_t)t->wdef[w],w,out,xs,0);
  }
 }
 /* Records (blood-net.md 8.2: applied whole, from one tick): when any
  * word of a record is sent, every word not known clean goes with it, at
  * this tick's value, so the client never holds words of two ticks. */
 qws_record_now(slot);
 memset(rec_mask,0,sizeof(rec_mask));
 {
  unsigned r;
  for(r=0;r<QWS_RECS;++r) {
   uint32_t words=(rec_bytes[r]+3u)/4u,pm[QWS_REC_WORDS/32u]; int any=0;
   memset(pm,0,sizeof(pm));
   for(k=0;k<words;++k) {
    int st=fld(c,t->rf[r][k],(int32_t)t->rv[r][k],(int32_t)rec_word(r,k),0);
    if(st==1) { rec_mask[r][k>>5]|=1u<<(k&31u); any=1; }
    else if(st==2)pm[k>>5]|=1u<<(k&31u);
   }
   if(!any && !(full && (pm[0]|pm[1]|pm[2]|pm[3])))continue;
   if(!(qws.test_break&1u))for(k=0;k<QWS_REC_WORDS/32u;++k)rec_mask[r][k]|=pm[k];
   else if(!any)for(k=0;k<QWS_REC_WORDS/32u;++k)rec_mask[r][k]|=pm[k];
   if(r==QWS_REC_MOVE && any)move_sent=1;
   /* whole records cannot be split: the longest deferred goes first, so a
    * large one is not starved behind the small ones under a small budget */
   add(QW_SEC_RECORDS,!any ? CLS_HASH : r==QWS_REC_GLOBAL && t->rdef[r]<30u ? 7 : 1,-(int32_t)t->rdef[r],(int32_t)r,0,0,0);
  }
 }
 /* The bodies the client's move record may name until this frame (the
  * acknowledged one, and those of move records in frames in flight): not
  * removed except in a frame that carries the move record (blood-net.md 8.1). */
 nbody=0;
 if(!(qws.test_break&2u)) {
  uint16_t f;
  if(c->move_acked_any && c->body_acked>=0)bodies[nbody++]=c->body_acked;
  for(f=c->frame;(uint16_t)(c->frame-f)<255u && nbody<64u;--f) {
   if(c->move_acked_any && (uint16_t)(f-c->move_acked_frame)>=0x8000u)break;
   if(c->move_acked_any && f==c->move_acked_frame)break;
   if(c->frame_body[f&255u]>=0 && fstate(c,f)==FS_FLIGHT)bodies[nbody++]=c->frame_body[f&255u];
   if(f==c->init_frame)break;
  }
 }
 for(i=0;i<P;++i) {
  int S=sprite[i].statnum!=MAXSTATUS,inv=pin[i]==stamp,pst,act=ACT_NONE,st,own=i==ps && !(qws.test_break&2u);
  /* the own body goes whole with the move record: never absent where the
   * record names it (blood-net.md 8.1) */
  int fl0=own && move_sent,fl=full || fl0,act0;
  uint32_t send=0,pend=0,chg=0,xs=0,xp=0,xc=0,send0=0,xs0=0; unsigned f,b;
  if(!t->pchk[i] && !inv)continue;
  pst=fstate(c,t->presf[i]);
  if(t->pres[i] && S) {
   for(f=0;f<QW_P_COUNT;++f) {
    int32_t j=i*QW_P_COUNT+(int32_t)f,now;
    if(!(all_p>>f&1u))continue;
    now=qw_sprite_field(&sprite[i],f);
    if(now!=t->pv[j])chg|=1u<<f;
    st=fld(c,t->pf[j],t->pv[j],now,fl0);
    if(st==1)send0|=1u<<f; else if(st==2 && fl)st=1;
    if(st==1)send|=1u<<f; else if(st==2)pend|=1u<<f;
   }
   /* the entry key goes with sectnum */
   if(t->pkey[i]!=qws.keys[i]) { chg|=1u<<QW_P_SECTNUM; send|=1u<<QW_P_SECTNUM; send0|=1u<<QW_P_SECTNUM; }
   /* a position is coded against the box of the receiver's sector: sent
   * with sectnum unless the client's sectnum is known (clean) */
   if((send&(7u<<QW_P_X)) && (pend>>QW_P_SECTNUM&1u))send|=1u<<QW_P_SECTNUM;
   for(b=0;b<ep;++b) {
    int32_t j=i*QWS_PX+(int32_t)b; uint8_t now=qws.spr_x[(uint32_t)i*ep+b];
    if(now!=t->pxv[j])xc|=1u<<b;
    st=fld(c,t->pxf[j],t->pxv[j],now,fl0);
    if(st==1)xs0|=1u<<b; else if(st==2 && fl)st=1;
    if(st==1)xs|=1u<<b; else if(st==2)xp|=1u<<b;
   }
  }
  act=sprite_act(t->pres[i],S,inv,pst,send,xs,chg,xc,fl);
  act0=sprite_act(t->pres[i],S,inv,pst,send0,xs0,chg,xc,fl0);
  if(act==ACT_NONE) {
   if(pst==FS_APPLIED && !(t->pres[i] && S && (send || pend || xs || xp)))t->pchk[i]=0;
   continue;
  }
  if(act==ACT_REMOVE && !move_sent) {
   uint32_t q; int named=0;
   for(q=0;q<nbody;++q)if(bodies[q]==i)named=1;
   if(named) { withheld=1; continue; }   /* waits for a frame with the move record; stays looked at */
  }
  {
   int32_t x=act==ACT_REMOVE ? t->pv[i*QW_P_COUNT+QW_P_X] : sprite[i].x,y=act==ACT_REMOVE ? t->pv[i*QW_P_COUNT+QW_P_Y] : sprite[i].y;
   int32_t stat=act==ACT_REMOVE ? t->pv[i*QW_P_COUNT+QW_P_STATNUM] : sprite[i].statnum;
   int reg=psect<0 || in_region(x,y); int64_t d=psect>=0 ? d2pt(x,y,&p) : 0; int32_t sc;
   /* Sprites of a passive status (the game's effects) never block
    * (build.h): prediction's clipmove and getzrange skip them, so in the
    * region they need not go with the geometry; class 4, one band further */
   int passive=stat>=0 && stat<MAXSTATUS && build_sprite_status_passive((int16_t)stat);
   if(passive && i!=ps)reg=0;
   if(act==ACT_REMOVE) {
    uint32_t q; int named=0;
    for(q=0;q<nbody;++q)if(bodies[q]==i)named=1;
    add(QW_SEC_REMOVES,reg ? 2 : 4,band(d)-2*(int32_t)t->pdef[i],i,0,0,0);
    cand[ncand-1].body=(uint8_t)named;   /* only with the move record in the same frame */
    if(act0==ACT_NONE)cand[ncand-1].cls=CLS_HASH;
    continue;
   }
   if(reg)sc=(sprite[i].cstat&1u) ? band(d) : 64+band(d);   /* blocking ones first */
   else sc=band(d)+(build_sprite_status_passive(sprite[i].statnum) ? 1 : 0)-2*(int32_t)t->pdef[i];
   if(own) {
    /* before everything else: the budget never defers the own body */
    add(QW_SEC_SPRITES,1,-1000,i,send,xs,act==ACT_PLACE ? QW_OP_PLACE : QW_OP_UPDATE);
    continue;
   }
   /* negative control (--selftest-break 2): the body an ordinary sprite
    * under the budget, as before blood-net.md 8.1 */
   if(i==ps) { reg=0; sc=64; }
   add(QW_SEC_SPRITES,act0==ACT_NONE ? CLS_HASH : reg ? 2 : 4,sc,i,send,xs,act==ACT_PLACE ? QW_OP_PLACE : QW_OP_UPDATE);
  }
 }
 /* transients (4.6): until applied, at most 4 ticks old; reliables: the
  * run from the oldest one not known delivered, every frame */
 {
  uint32_t q;
  while(c->ev_count) {
   /* type 0: a start a same-tick stop folded away (qws_event.c), never sent */
   qws_ev_t *e=ev_at(c,c->ev_head); int done=!e->e.type || (e->sent && qws_applied(c,e->fr));
   /* stale: too old and never sent, or its last carrier lost (one still in flight may arrive) */
   if(qws.gtick-e->tick>B64_QW_EVENT_MAX_AGE) { if(!done && (!e->sent || fstate(c,e->fr)==FS_LOST))++c->st.events_stale; }
   else if(!done)break;
   ++c->ev_head; --c->ev_count;
  }
  for(q=0;q<c->ev_count;++q) {
   qws_ev_t *e=ev_at(c,c->ev_head+q); int st=e->sent ? fstate(c,e->fr) : FS_LOST;
   if(!e->e.type || st==FS_APPLIED || (st==FS_FLIGHT && !full) || qws.gtick-e->tick>B64_QW_EVENT_MAX_AGE)continue;
   add(QW_SEC_EVENTS,st==FS_FLIGHT ? CLS_HASH : 3,-e->loud,(int32_t)e->e.seq,0,0,0);
  }
  while(c->rel_count && rel_at(c,c->rel_head)->r.seq<=c->rel_acked) {
   c->rel_bytes-=rel_at(c,c->rel_head)->r.bytes; ++c->rel_head; --c->rel_count;
  }
  rel_first=ncand; rel_n=c->rel_count;
  for(q=0;q<c->rel_count;++q)add(QW_SEC_RELIABLE,1,1+(int32_t)q,(int32_t)rel_at(c,c->rel_head+q)->r.seq,0,0,0);
 }
 t2=sys_time_us();
 /* selection by priority within the budget, then the exact size by writing */
 memset(&h,0,sizeof(h));
 h.frame=F; h.tick=qws.tick; h.key_base=qws.key_base;
 if(c->used_tick) { h.cmd_tick=c->used_tick; h.substituted=(uint32_t)c->used_subst; }
 else { h.cmd_tick=qws.tick; h.substituted=1; }
 h.slack=slack; h.rel_up_ack=c->rup_seq&0xffu;
 for(k=0;k<ncand;++k) {
  cand_t *x=&cand[k]; qw_item_t it;
  order[k]=x;
  switch(x->sec) {
  case QW_SEC_SECTORS: sector_item(x->index,x->fields,x->xmask,&it); x->est=1u+qw_sector_bits(&qws.ctx,x->index-1,&it); break;
  case QW_SEC_WALLS: wall_item(x->index,x->fields,x->xmask,&it); x->est=1u+qw_wall_bits(&qws.ctx,x->index-1,&it); break;
  case QW_SEC_REMOVES: x->est=2u; break;
  case QW_SEC_SPRITES:
   sprite_item(x->index,x->op,x->fields,x->xmask,&it);
   x->est=1u+qw_sprite_bits(&qws.ctx,x->index-1,&it,sprite[x->index].sectnum,qws.key_base); break;
  case QW_SEC_RECORDS: x->est=rec_bits((unsigned)x->index); break;
  case QW_SEC_EVENTS: x->est=ev_bits((uint32_t)x->index-1u,0,&ev_at(c,(uint32_t)x->index)->e); break;
  default: x->est=rel_bits((uint32_t)x->index-1u,0,&rel_at(c,(uint32_t)x->index)->r); break;
  }
 }
 qsort(order,ncand,sizeof(*order),cmp_prio);
 /* 4.4 with the online tests' rule: classes 1 and 2 (records, reliables,
  * the own body, the prediction region) are never deferred; the budget
  * holds the rest. When classes 1 and 2 alone pass the budget the frame
  * goes over it (up to the hard cap, B64_NET_MSG_MAX) and is logged. */
 budget=qws.cfg.frame_bytes*8u;
 used=QW_FRAME_FIXED*8u+qw_bits_zv((int32_t)(h.tick-h.cmd_tick))+1u+6u+8u+4u+qw_bits_v(h.key_base)+2u*QW_SEC_COUNT+32u;
 for(k=0;k<ncand;++k) {
  cand_t *x=order[k];
  if(x->sec==QW_SEC_RELIABLE && rel_stop)continue;
  if(used+x->est<=(x->cls<=2u ? B64_NET_MSG_MAX*8u : budget)) { x->taken=1; used+=x->est; }
  else if(x->sec==QW_SEC_RELIABLE)rel_stop=1;   /* reliables go as an unbroken run */
 }
 for(;;) {
  uint32_t over; int cap;
  /* a removed body the client's move record may name goes only with the move record */
  move_taken=0;
  for(k=0;k<ncand;++k)if(cand[k].taken && cand[k].sec==QW_SEC_RECORDS && cand[k].index==QWS_REC_MOVE)move_taken=1;
  if(!move_taken)for(k=0;k<ncand;++k)if(cand[k].body)cand[k].taken=0;
  nsel=0; h.flags=QW_FF_HASH;   /* sized with the hash; dropped below when not due */
  for(k=0;k<ncand;++k)if(order[k]->taken) {
   sel[nsel++]=order[k];
   if(order[k]->sec==QW_SEC_RECORDS)h.flags|=1u<<(order[k]->index+1);
  }
  qsort(sel,nsel,sizeof(*sel),cmp_wire);
  bytes=write_frame(c,&h,sel,nsel,wbuf,WBUF);
  if(!bytes)sys_error("qw-server: frame scratch overflow");
  bits=bytes*8u;
  if(bits<=budget)break;
  /* drop the lowest-priority taken items until their estimates cover the
   * excess: of classes 3-7 for the budget, of any class for the hard cap */
  cap=bits>B64_NET_MSG_MAX*8u;
  over=bits-(cap ? B64_NET_MSG_MAX*8u : budget);
  for(k=0;k<ncand && !cap;++k)if(order[k]->taken && order[k]->cls>2u)break;
  if(!cap && k==ncand) {
   /* classes 1 and 2 alone: over the budget, under the cap */
   ++c->essential_over;
   ess=1;
   if(c->essential_over<=20u)
    log_printf("qw-server: over-budget client=%ld frame=%lu tick=%lu bytes=%lu budget=%lu (classes 1-2 only)\n",(long)slot,
               (unsigned long)F,(unsigned long)qws.tick,(unsigned long)bytes,(unsigned long)qws.cfg.frame_bytes);
   break;
  }
  for(k=ncand;k-- && over;) {
   cand_t *x=order[k];
   if(!x->taken || (!cap && x->cls<=2u))continue;
   x->taken=0;
   over=x->est>=over ? 0u : over-x->est;
  }
 }
 for(k=0;k<ncand;++k)if(!order[k]->taken) { ++deferred; if(order[k]->cls<CLS_HASH)++cut; }
 {
  /* classes 1-2 deferred: only at the hard cap (B64_NET_MSG_MAX) or an old
   * body's remove waiting for the move record; logged */
  uint32_t ecut=0;
  for(k=0;k<ncand;++k)if(!order[k]->taken && order[k]->cls<=2u)++ecut;
  if(ecut) {
   ++c->essential_cut;
   if(c->essential_cut<=20u)
    log_printf("qw-server: cut-essential client=%ld frame=%lu tick=%lu items=%lu bytes=%lu (classes 1-2 over %u B)\n",(long)slot,
               (unsigned long)F,(unsigned long)qws.tick,(unsigned long)ecut,(unsigned long)bytes,B64_NET_MSG_MAX);
  }
 }
 if(withheld)++deferred;   /* no world hash while a remove waits */
 /* the reliables this frame carries from the oldest one: an unbroken run */
 for(k=0;k<rel_n && cand[rel_first+k].taken;++k)rel_hi=(uint32_t)cand[rel_first+k].index;
 c->frame_rel_hi[F&255u]=rel_hi;
 c->frame_body[F&255u]=(int16_t)(move_taken ? (ps>=0 && ps<P ? ps : -1) : -2);
 ++c->since_hash;
 hash=full && !deferred;
 if(!hash) {
  h.flags&=~(uint32_t)QW_FF_HASH;
  if(full)c->hash_next=qws.step+15u;   /* over budget: try again in half a second */
 }
 /* the model after this frame */
 for(k=0;k<ncand;++k) {
  cand_t *x=&cand[k]; unsigned f,b; int32_t j=x->index;
  if(!x->taken) {
   if(x->cls>=CLS_HASH)continue;   /* only finishing a hash: stays in flight, not deferred */
   uint16_t *dc=x->sec==QW_SEC_SECTORS ? &t->sdef[j] : x->sec==QW_SEC_WALLS ? &t->wdef[j] :
                (x->sec==QW_SEC_SPRITES || x->sec==QW_SEC_REMOVES) ? &t->pdef[j] : x->sec==QW_SEC_RECORDS ? &t->rdef[j] : NULL;
   uint32_t *run=x->sec==QW_SEC_SECTORS ? &t->srun[j] : x->sec==QW_SEC_WALLS ? &t->wrun[j] :
                 (x->sec==QW_SEC_SPRITES || x->sec==QW_SEC_REMOVES) ? &t->prun[j] : NULL;
   if(dc && *dc<0xffffu)++*dc;
   /* the statistic: ticks deferred in a row in this class (an item that
    * waited in class 4 and then entered the region starts again at 1) */
   if(run) {
    if(*run>>24!=x->cls)*run=(uint32_t)x->cls<<24;
    if((*run&0xffffffu)<0xffffffu)++*run;
    if((*run&0xffffffu)>c->st.deferred_max_ticks[x->cls-1])c->st.deferred_max_ticks[x->cls-1]=*run&0xffffffu;
    if((*run&0xffffffu)>bage[x->cls-1])bage[x->cls-1]=*run&0xffffffu;
   } else if(dc) {
    if(*dc>c->st.deferred_max_ticks[x->cls-1])c->st.deferred_max_ticks[x->cls-1]=*dc;
    if(*dc>bage[x->cls-1])bage[x->cls-1]=*dc;
   } else if(x->sec==QW_SEC_EVENTS) {
    uint32_t a=qws.gtick-ev_at(c,(uint32_t)j)->tick;
    if(a>bage[x->cls-1])bage[x->cls-1]=a;
   }
   ++bitems;
   continue;
  }
  switch(x->sec) {
  case QW_SEC_SECTORS:
   for(f=0;f<QW_S_COUNT;++f)if(x->fields>>f&1u) { t->sv[j*QW_S_COUNT+(int32_t)f]=qw_sector_field(&sector[j],f); t->sf[j*QW_S_COUNT+(int32_t)f]=F; }
   for(b=0;b<es;++b)if(x->xmask>>b&1u) { t->sxv[j*QWS_SX+(int32_t)b]=qws.sec_x[(uint32_t)j*es+b]; t->sxf[j*QWS_SX+(int32_t)b]=F; }
   t->schk[j]=1; t->sdef[j]=0; t->srun[j]=0; break;
  case QW_SEC_WALLS:
   for(f=0;f<QW_W_COUNT;++f)if(x->fields>>f&1u) { t->wv[j*QW_W_COUNT+(int32_t)f]=qw_wall_field(&wall[j],f); t->wf[j*QW_W_COUNT+(int32_t)f]=F; }
   for(b=0;b<ew;++b)if(x->xmask>>b&1u) { t->wxv[j*QWS_WX+(int32_t)b]=qws.wall_x[(uint32_t)j*ew+b]; t->wxf[j*QWS_WX+(int32_t)b]=F; }
   t->wchk[j]=1; t->wdef[j]=0; t->wrun[j]=0; break;
  case QW_SEC_REMOVES: t->pres[j]=0; t->presf[j]=F; t->pchk[j]=1; t->pdef[j]=0; t->prun[j]=0; break;
  case QW_SEC_SPRITES: {
   uint32_t fl=x->fields,xm=x->xmask;
   if(x->op==QW_OP_PLACE) { fl=all_p; xm=ep ? (1u<<ep)-1u : 0u; t->pres[j]=1; t->presf[j]=F; }
   for(f=0;f<QW_P_COUNT;++f)if(fl>>f&1u) { t->pv[j*QW_P_COUNT+(int32_t)f]=qw_sprite_field(&sprite[j],f); t->pf[j*QW_P_COUNT+(int32_t)f]=F; }
   if(fl>>QW_P_SECTNUM&1u)t->pkey[j]=qws.keys[j];
   for(b=0;b<ep;++b)if(xm>>b&1u) { t->pxv[j*QWS_PX+(int32_t)b]=qws.spr_x[(uint32_t)j*ep+b]; t->pxf[j*QWS_PX+(int32_t)b]=F; }
   t->pchk[j]=1; t->pdef[j]=0; t->prun[j]=0; break;
  }
  case QW_SEC_RECORDS: {
   uint32_t words=(rec_bytes[j]+3u)/4u,q;
   for(q=0;q<words;++q)if(rec_mask[j][q>>5]>>(q&31u)&1u) { t->rv[j][q]=rec_word((unsigned)j,q); t->rf[j][q]=F; }
   t->rdef[j]=0; break;
  }
  case QW_SEC_EVENTS: { qws_ev_t *e=ev_at(c,(uint32_t)j); e->fr=F; e->sent=1; break; }
  default: break;
  }
 }
 if(hash) {
  memset(hash_present,0,(size_t)bitmap_size(P));
  for(i=0;i<P;++i)if(t->pres[i])hash_present[i>>3]|=(uint8_t)(1u<<(i&7));
  h.hash=qw_world_hash(P,hash_present,qws.keys,qws.excl,-1,NULL);
  c->since_hash=0; c->hash_due=0; ++c->st.hashes;
  log_printf("qw-server: hash client=%ld frame=%lu tick=%lu hash=%08lx\n",(long)slot,(unsigned long)F,(unsigned long)qws.tick,
             (unsigned long)h.hash);
 }
 bytes=write_frame(c,&h,sel,nsel,wbuf,WBUF);
 if(!bytes || bytes>B64_NET_MSG_MAX)
  sys_error("qw-server: frame %lu bytes over %u",(unsigned long)bytes,B64_NET_MSG_MAX);
 c->frame=F; c->frame_tick[F&255u]=qws.step;
 qws_send(c,wbuf,bytes);
 t3=sys_time_us();
 ++c->st.frames; c->bytes_sum+=bytes; ++c->hist[bytes];
 if(bytes>c->st.bytes_down_max)c->st.bytes_down_max=bytes;
 if(cut || ess)++c->st.frames_cut;   /* over-budget frames of classes 1-2 count as cut */
 /* For the budget test (host): every frame that was cut or leaves a
  * backlog, and the one where the backlog drains (items=0). */
 if(cut || ess || bitems || c->backlog_prev) {
  log_printf("qw-server: backlog client=%ld tick=%lu cut=%d items=%lu age=%lu,%lu,%lu,%lu,%lu,%lu,%lu\n",(long)slot,
             (unsigned long)qws.tick,(cut || ess) ? 1 : 0,(unsigned long)bitems,(unsigned long)bage[0],(unsigned long)bage[1],
             (unsigned long)bage[2],(unsigned long)bage[3],(unsigned long)bage[4],(unsigned long)bage[5],(unsigned long)bage[6]);
 }
 c->backlog_prev=bitems;
 if(t1-t0>c->st.us_visibility)c->st.us_visibility=t1-t0;
 if(t2-t1>c->st.us_tracking)c->st.us_tracking=t2-t1;
 if(t3-t2>c->st.us_encode)c->st.us_encode=t3-t2;
 c->us_sum[0]+=t1-t0; c->us_sum[1]+=t2-t1; c->us_sum[2]+=t3-t2;
}

