/* SPDX-License-Identifier: MIT */
/* The QW layer's messages (docs/design/net-qw.md 2, 3.2, 4.3, 8.1): one
 * coder for both sides (engine/net/qw.h).
 *
 * FRAME: kind 0x81, frame u16 LE, server tick u32 LE; then bits:
 * zv(tick - cmd tick), substituted u(1), slack s(6), reliable-up ack u(8),
 * flags u(4), key base v; then the seven sections in order, each a present
 * bit; a present list section is items each led by a 1 bit and ended by a
 * 0 bit; the records section is the flagged records (global, move, HUD);
 * then the hash u(32) when flagged.
 * Item gaps: v(index - previous - 1), the first from -1. Field masks: a
 * group mask, then each present group's field mask (extras: the byte
 * mask). A sprite place has no masks: every field but the excluded ones
 * and every extra byte. Sprite values: the sector group first (sectnum,
 * statnum, then the key as zv(key - key base) when sectnum is carried or
 * the item is a place), then the position against the box of the
 * sprite's sector, then the other groups. */
#include <string.h>
#include "engine/net/qw.h"
#include "engine/core/sys.h"

static const uint8_t sec_group_first[QW_SG_COUNT+1]={0,6,11,16,18,21,21};
static const uint8_t wall_group_first[QW_WG_COUNT+1]={0,2,3,11,14,14};
static const uint8_t spr_group_first[QW_PG_COUNT+1]={0,3,4,6,11,16,23,23};
static uint32_t field_mask(uint32_t fields, unsigned first, unsigned end) { return (fields>>first)&((1u<<(end-first))-1u); }

/* ---- value coders: the same function writes, sizes and reads ---- */
enum { MODE_PUT, MODE_SIZE, MODE_GET };
typedef struct { int mode; qw_bw_t *w; qw_br_t *r; uint32_t bits; } coder_t;
static int32_t c_u(coder_t *c, int32_t v, unsigned n)
{
 if(c->mode==MODE_PUT)qw_put(c->w,(uint32_t)v,n);
 else if(c->mode==MODE_SIZE)c->bits+=n;
 else v=(int32_t)qw_get(c->r,n);
 return v;
}
static int32_t c_s(coder_t *c, int32_t v, unsigned n)
{
 if(c->mode==MODE_PUT)qw_puts(c->w,v,n);
 else if(c->mode==MODE_SIZE)c->bits+=n;
 else v=qw_gets(c->r,n);
 return v;
}
static uint32_t c_v(coder_t *c, uint32_t v)
{
 if(c->mode==MODE_PUT)qw_putv(c->w,v);
 else if(c->mode==MODE_SIZE)c->bits+=qw_bits_v(v);
 else v=qw_getv(c->r);
 return v;
}
static int32_t c_zv(coder_t *c, int32_t v)
{
 if(c->mode==MODE_PUT)qw_putzv(c->w,v);
 else if(c->mode==MODE_SIZE)c->bits+=qw_bits_zv(v);
 else v=qw_getzv(c->r);
 return v;
}
static int32_t c_esc(coder_t *c, int32_t v, int32_t base, unsigned w, unsigned f)
{
 if(c->mode==MODE_PUT)qw_putesc(c->w,v,base,w,f);
 else if(c->mode==MODE_SIZE) {
  int64_t d=(int64_t)v-base;
  c->bits+=1u+(d>=0 && (w>=32u || d<((int64_t)1<<w)) ? w : f);
 }
 else v=qw_getesc(c->r,base,w,f);
 return v;
}
/* Table-width coders by field. */
static int32_t c_pic(coder_t *c, int32_t v) { return c_esc(c,v,0,15,16); }

/* ---- items ---- */
/* Masks: group mask over `groups` then each present group's mask. */
static void c_masks(coder_t *c, qw_item_t *it, const uint8_t *first, unsigned groups, unsigned extra_group, unsigned extras)
{
 uint32_t gm=0; unsigned g;
 if(c->mode!=MODE_GET) {
  for(g=0;g<groups;++g)if(g==extra_group ? (it->xmask!=0) : field_mask(it->fields,first[g],first[g+1])!=0)gm|=1u<<g;
 }
 gm=(uint32_t)c_u(c,(int32_t)gm,groups);
 if(c->mode==MODE_GET) { it->fields=0; it->xmask=0; }
 for(g=0;g<groups;++g) {
  if(!(gm>>g&1u))continue;
  if(g==extra_group) {
   uint32_t m=(uint32_t)c_u(c,(int32_t)it->xmask,extras);
   if(c->mode==MODE_GET)it->xmask=m;
  } else {
   unsigned n=first[g+1]-first[g];
   uint32_t m=(uint32_t)c_u(c,(int32_t)field_mask(it->fields,first[g],first[g+1]),n);
   if(c->mode==MODE_GET)it->fields|=m<<first[g];
  }
 }
}
static void c_extras(coder_t *c, qw_item_t *it, unsigned extras)
{
 unsigned b;
 for(b=0;b<extras;++b)if(it->xmask>>b&1u)it->x[b]=(uint8_t)c_u(c,it->x[b],8);
}
static void c_gap(coder_t *c, int32_t prev, qw_item_t *it)
{
 uint32_t g=(uint32_t)c_v(c,(uint32_t)(it->index-prev-1));
 if(c->mode==MODE_GET)it->index=prev+1+(int32_t)g;
}
static void c_sector(coder_t *c, const qw_ctx_t *x, int32_t prev, qw_item_t *it)
{
 const qw_box_t *b; unsigned f;
 c_gap(c,prev,it);
 c_masks(c,it,sec_group_first,QW_SG_COUNT,QW_SG_EXTRAS,x->layout->sector_extra);
 b=qw_box(x->boxes,it->index);
 for(f=0;f<QW_S_COUNT;++f) {
  int32_t *v=&it->v[f];
  if(!(it->fields>>f&1u))continue;
  switch(f) {
  case QW_S_CEILINGZ: case QW_S_FLOORZ: *v=c_esc(c,*v,b->z0,b->wz,32); break;
  case QW_S_CEILINGSTAT: case QW_S_FLOORSTAT: *v=c_u(c,*v,16); break;
  case QW_S_CEILINGHEINUM: case QW_S_FLOORHEINUM: *v=c_s(c,*v,16); break;
  case QW_S_FLOORPICNUM: case QW_S_CEILINGPICNUM: *v=c_pic(c,*v); break;
  case QW_S_FLOORSHADE: case QW_S_CEILINGSHADE: *v=c_s(c,*v,8); break;
  case QW_S_LOTAG: case QW_S_HITAG: case QW_S_EXTRA: *v=c_s(c,*v,16); break;
  default: *v=c_u(c,*v,8); break;
  }
 }
 c_extras(c,it,x->layout->sector_extra);
}
static void c_wall(coder_t *c, const qw_ctx_t *x, int32_t prev, qw_item_t *it)
{
 const qw_box_t *b; unsigned f;
 c_gap(c,prev,it);
 c_masks(c,it,wall_group_first,QW_WG_COUNT,QW_WG_EXTRAS,x->layout->wall_extra);
 b=qw_box(x->boxes,qw_wall_sector(x->boxes,it->index));
 for(f=0;f<QW_W_COUNT;++f) {
  int32_t *v=&it->v[f];
  if(!(it->fields>>f&1u))continue;
  switch(f) {
  case QW_W_X: *v=c_esc(c,*v,b->x0,b->wx,32); break;
  case QW_W_Y: *v=c_esc(c,*v,b->y0,b->wy,32); break;
  case QW_W_CSTAT: *v=c_u(c,*v,16); break;
  case QW_W_PICNUM: case QW_W_OVERPICNUM: *v=c_pic(c,*v); break;
  case QW_W_SHADE: *v=c_s(c,*v,8); break;
  case QW_W_LOTAG: case QW_W_HITAG: case QW_W_EXTRA: *v=c_s(c,*v,16); break;
  default: *v=c_u(c,*v,8); break;
  }
 }
 c_extras(c,it,x->layout->wall_extra);
}
/* `sectnum`: writer's sector of the sprite after the item; the reader
 * asks sectnum_of when the item does not carry it. */
static void c_sprite(coder_t *c, const qw_ctx_t *x, int32_t prev, qw_item_t *it, int32_t sectnum, uint32_t key_base,
                     int32_t (*sectnum_of)(int32_t, void *), void *arg)
{
 const qw_box_t *b; unsigned f; uint32_t excl=qw_excl_fields(x->layout->excl_sprite);
 unsigned extras=x->layout->sprite_extra;
 c_gap(c,prev,it);
 it->op=(uint32_t)c_u(c,(int32_t)it->op,2);
 if(it->op>QW_OP_PLACE) { if(c->r)c->r->bad=1; return; }
 if(it->op==QW_OP_PLACE) {
  if(c->mode==MODE_GET) { it->fields=QW_P_ALL&~excl; it->xmask=extras ? (1u<<extras)-1u : 0u; }
 } else c_masks(c,it,spr_group_first,QW_PG_COUNT,QW_PG_EXTRAS,extras);
 if(it->fields>>QW_P_SECTNUM&1u)it->v[QW_P_SECTNUM]=c_s(c,it->v[QW_P_SECTNUM],16);
 if(it->fields>>QW_P_STATNUM&1u)it->v[QW_P_STATNUM]=c_s(c,it->v[QW_P_STATNUM],16);
 if(it->op==QW_OP_PLACE || (it->fields>>QW_P_SECTNUM&1u))
  it->key=(uint32_t)c_zv(c,(int32_t)(it->key-key_base))+key_base;
 if(c->mode==MODE_GET)sectnum=it->fields>>QW_P_SECTNUM&1u ? it->v[QW_P_SECTNUM] : sectnum_of ? sectnum_of(it->index,arg) : -1;
 b=qw_box(x->boxes,sectnum);
 for(f=0;f<QW_P_COUNT;++f) {
  int32_t *v=&it->v[f];
  if(!(it->fields>>f&1u) || f==QW_P_SECTNUM || f==QW_P_STATNUM)continue;
  switch(f) {
  case QW_P_X: *v=c_esc(c,*v,b->x0,b->wx,32); break;
  case QW_P_Y: *v=c_esc(c,*v,b->y0,b->wy,32); break;
  case QW_P_Z: *v=c_esc(c,*v,b->z0,b->wz,32); break;
  case QW_P_ANG: *v=c_esc(c,*v,0,11,16); break;
  case QW_P_PICNUM: *v=c_pic(c,*v); break;
  case QW_P_CSTAT: *v=c_u(c,*v,16); break;
  case QW_P_SHADE: case QW_P_XOFFSET: case QW_P_YOFFSET: *v=c_s(c,*v,8); break;
  case QW_P_PAL: case QW_P_BLEND: case QW_P_CLIPDIST: case QW_P_XREPEAT: case QW_P_YREPEAT: *v=c_u(c,*v,8); break;
  default: *v=c_s(c,*v,16); break;
  }
 }
 c_extras(c,it,extras);
}
static void c_event(coder_t *c, uint32_t prev_seq, int first, qw_event_t *e)
{
 uint32_t d=(uint32_t)c_v(c,first ? e->seq : e->seq-prev_seq-1u);
 if(c->mode==MODE_GET)e->seq=first ? d : prev_seq+1u+d;
 e->type=(uint32_t)c_u(c,(int32_t)e->type,2);
 e->owner=(uint32_t)c_v(c,e->owner);
 e->x=c_zv(c,e->x); e->y=c_zv(c,e->y); e->z=c_zv(c,e->z);
 if(e->type==QW_EV_SND) {
  e->sfx=c_zv(c,e->sfx); e->vol=c_zv(c,e->vol); e->pitch=c_zv(c,e->pitch);
  e->flags=(uint32_t)c_v(c,e->flags);
 }
}
static void c_rel(coder_t *c, uint32_t prev_seq, int first, qw_rel_t *r)
{
 uint32_t d=(uint32_t)c_v(c,first ? r->seq : r->seq-prev_seq-1u), k;
 if(c->mode==MODE_GET)r->seq=first ? d : prev_seq+1u+d;
 r->type=(uint32_t)c_u(c,(int32_t)r->type,4);
 r->bytes=(uint32_t)c_v(c,r->bytes);
 if(r->bytes>QW_REL_BYTES_MAX) { if(c->r)c->r->bad=1; r->bytes=0; }
 for(k=0;k<r->bytes;++k)r->data[k]=(uint8_t)c_u(c,r->data[k],8);
}

/* ---- frame writer ---- */
enum { LIST_NONE=-1 };
static int is_list(unsigned s) { return s!=QW_SEC_RECORDS; }
void qw_frame_begin(qw_fw_t *f, uint8_t *buf, uint32_t bytes, const qw_ctx_t *ctx, const qw_frame_t *h)
{
 int32_t slack=h->slack<-32 ? -32 : h->slack>31 ? 31 : h->slack;
 if(bytes<QW_FRAME_FIXED)sys_error("qw: frame buffer %lu",(unsigned long)bytes);
 f->buf=buf; f->ctx=ctx; f->prev=-1; f->section=-1; f->seq_prev=0; f->seq_any=0; f->key_base=h->key_base;
 buf[0]=B64_QW_FRAME; qw_le16(buf+1,h->frame); qw_le32(buf+3,h->tick);
 qw_bw_init(&f->bw,buf+QW_FRAME_FIXED,bytes-QW_FRAME_FIXED);
 qw_putzv(&f->bw,(int32_t)(h->tick-h->cmd_tick));
 qw_put(&f->bw,h->substituted!=0,1);
 qw_puts(&f->bw,slack,6);
 qw_put(&f->bw,h->rel_up_ack,8);
 qw_put(&f->bw,h->flags,4);
 qw_putv(&f->bw,h->key_base);
}
static void close_section(qw_fw_t *f)
{
 if(f->section>=0 && is_list((unsigned)f->section))qw_put(&f->bw,0,1);
}
void qw_section(qw_fw_t *f, unsigned s)
{
 if((int32_t)s<=f->section || s>=QW_SEC_COUNT)sys_error("qw: section %u after %ld",s,(long)f->section);
 close_section(f);
 while(++f->section<(int32_t)s)qw_put(&f->bw,0,1);
 qw_put(&f->bw,1,1);
 f->prev=-1; f->seq_any=0;
}
static void lead(qw_fw_t *f, unsigned s)
{
 if(f->section!=(int32_t)s)sys_error("qw: item outside section %u",s);
 qw_put(&f->bw,1,1);
}
uint32_t qw_sector_bits(const qw_ctx_t *x, int32_t prev, const qw_item_t *it)
{ coder_t c={MODE_SIZE,NULL,NULL,1}; qw_item_t t=*it; c_sector(&c,x,prev,&t); return c.bits; }
uint32_t qw_wall_bits(const qw_ctx_t *x, int32_t prev, const qw_item_t *it)
{ coder_t c={MODE_SIZE,NULL,NULL,1}; qw_item_t t=*it; c_wall(&c,x,prev,&t); return c.bits; }
uint32_t qw_sprite_bits(const qw_ctx_t *x, int32_t prev, const qw_item_t *it, int32_t sectnum, uint32_t key_base)
{ coder_t c={MODE_SIZE,NULL,NULL,1}; qw_item_t t=*it; c_sprite(&c,x,prev,&t,sectnum,key_base,NULL,NULL); return c.bits; }
void qw_put_sector(qw_fw_t *f, const qw_item_t *it)
{
 coder_t c={MODE_PUT,&f->bw,NULL,0}; qw_item_t t=*it;
 lead(f,QW_SEC_SECTORS); c_sector(&c,f->ctx,f->prev,&t); f->prev=it->index;
}
void qw_put_wall(qw_fw_t *f, const qw_item_t *it)
{
 coder_t c={MODE_PUT,&f->bw,NULL,0}; qw_item_t t=*it;
 lead(f,QW_SEC_WALLS); c_wall(&c,f->ctx,f->prev,&t); f->prev=it->index;
}
void qw_put_remove(qw_fw_t *f, int32_t index)
{
 lead(f,QW_SEC_REMOVES); qw_putv(&f->bw,(uint32_t)(index-f->prev-1)); f->prev=index;
}
void qw_put_sprite(qw_fw_t *f, const qw_item_t *it, int32_t sectnum)
{
 coder_t c={MODE_PUT,&f->bw,NULL,0}; qw_item_t t=*it;
 lead(f,QW_SEC_SPRITES); c_sprite(&c,f->ctx,f->prev,&t,sectnum,f->key_base,NULL,NULL); f->prev=it->index;
}
void qw_put_record(qw_fw_t *f, const uint8_t *bytes, uint32_t nbytes, const uint32_t *wordmask)
{
 uint32_t words=(nbytes+3u)/4u,k;
 if(f->section!=QW_SEC_RECORDS)sys_error("qw: record outside its section");
 for(k=0;k<words;++k)qw_put(&f->bw,wordmask[k>>5]>>(k&31u)&1u,1);
 for(k=0;k<words;++k)if(wordmask[k>>5]>>(k&31u)&1u) {
  uint32_t v=0,b;
  for(b=0;b<4u && 4u*k+b<nbytes;++b)v|=(uint32_t)bytes[4u*k+b]<<(8u*b);
  qw_put(&f->bw,v,32);
 }
}
void qw_put_event(qw_fw_t *f, const qw_event_t *e)
{
 coder_t c={MODE_PUT,&f->bw,NULL,0}; qw_event_t t=*e;
 lead(f,QW_SEC_EVENTS); c_event(&c,f->seq_prev,!f->seq_any,&t); f->seq_prev=e->seq; f->seq_any=1;
}
void qw_put_reliable(qw_fw_t *f, const qw_rel_t *r)
{
 coder_t c={MODE_PUT,&f->bw,NULL,0}; qw_rel_t t=*r;
 lead(f,QW_SEC_RELIABLE); c_rel(&c,f->seq_prev,!f->seq_any,&t); f->seq_prev=r->seq; f->seq_any=1;
}
uint32_t qw_fw_bits(const qw_fw_t *f) { return QW_FRAME_FIXED*8u+f->bw.at; }
uint32_t qw_frame_finish(qw_fw_t *f, const qw_frame_t *h)
{
 close_section(f);
 while(++f->section<QW_SEC_COUNT)qw_put(&f->bw,0,1);
 if(h->flags&QW_FF_HASH)qw_put(&f->bw,h->hash,32);
 return f->bw.over ? 0u : QW_FRAME_FIXED+qw_bw_bytes(&f->bw);
}

/* ---- frame reader ---- */
int qw_frame_read(qw_fr_t *r, const uint8_t *msg, uint32_t bytes, const qw_ctx_t *ctx,
                  int32_t (*sectnum_of)(int32_t, void *), void *arg)
{
 memset(&r->h,0,sizeof(r->h));
 if(bytes<QW_FRAME_FIXED || msg[0]!=B64_QW_FRAME)return -1;
 r->ctx=ctx; r->sectnum_of=sectnum_of; r->arg=arg; r->prev=-1; r->section=-1; r->done=1;
 r->h.frame=qw_rd16(msg+1); r->h.tick=qw_rd32(msg+3);
 qw_br_init(&r->br,msg+QW_FRAME_FIXED,bytes-QW_FRAME_FIXED);
 r->h.cmd_tick=r->h.tick-(uint32_t)qw_getzv(&r->br);
 r->h.substituted=qw_get(&r->br,1);
 r->h.slack=qw_gets(&r->br,6);
 r->h.rel_up_ack=qw_get(&r->br,8);
 r->h.flags=qw_get(&r->br,4);
 r->h.key_base=qw_getv(&r->br);
 return r->br.bad ? -1 : 0;
}
unsigned qw_next_section(qw_fr_t *r)
{
 /* Every section is read to its end before the next. */
 if(r->section>=0 && r->section<QW_SEC_COUNT && !r->done)
  sys_error("qw: section %ld left unread",(long)r->section);
 for(;;) {
  if(++r->section>=QW_SEC_COUNT) {
   r->section=QW_SEC_COUNT;
   if(r->h.flags&QW_FF_HASH)r->h.hash=qw_get(&r->br,32);
   return QW_SEC_COUNT;
  }
  if(qw_get(&r->br,1) || r->br.bad) {
   r->prev=-1; r->seq_any=0;
   /* The records section is done when the caller read the flagged records. */
   r->done=r->section==QW_SEC_RECORDS && !(r->h.flags&(QW_FF_GLOBAL|QW_FF_MOVE|QW_FF_HUD));
   if(r->br.bad) { r->section=QW_SEC_COUNT; r->done=1; }
   return (unsigned)r->section;
  }
 }
}
static int more(qw_fr_t *r)
{
 if(r->done)return 0;
 if(!qw_get(&r->br,1) || r->br.bad) { r->done=1; return 0; }
 return 1;
}
int qw_next_item(qw_fr_t *r, qw_item_t *it)
{
 coder_t c={MODE_GET,NULL,&r->br,0};
 if(!more(r))return 0;
 memset(it,0,sizeof(*it));
 switch(r->section) {
 case QW_SEC_SECTORS: c_sector(&c,r->ctx,r->prev,it); break;
 case QW_SEC_WALLS: c_wall(&c,r->ctx,r->prev,it); break;
 case QW_SEC_REMOVES: it->index=r->prev+1+(int32_t)qw_getv(&r->br); break;
 case QW_SEC_SPRITES: c_sprite(&c,r->ctx,r->prev,it,-1,r->h.key_base,r->sectnum_of,r->arg); break;
 default: sys_error("qw: item in section %ld",(long)r->section);
 }
 if(r->br.bad) { r->done=1; return 0; }
 r->prev=it->index;
 return 1;
}
uint32_t qw_get_record(qw_fr_t *r, uint8_t *bytes, uint32_t nbytes, int last)
{
 uint32_t words=(nbytes+3u)/4u,k,n=0,mask[16];
 if(r->section!=QW_SEC_RECORDS || words>512u)sys_error("qw: record read outside its section");
 memset(mask,0,sizeof(mask));
 for(k=0;k<words;++k)if(qw_get(&r->br,1))mask[k>>5]|=1u<<(k&31u);
 for(k=0;k<words;++k)if(mask[k>>5]>>(k&31u)&1u) {
  uint32_t v=qw_get(&r->br,32),b;
  for(b=0;b<4u && 4u*k+b<nbytes;++b)bytes[4u*k+b]=(uint8_t)(v>>(8u*b));
  ++n;
 }
 if(last)r->done=1;
 return n;
}
int qw_next_event(qw_fr_t *r, qw_event_t *e)
{
 coder_t c={MODE_GET,NULL,&r->br,0};
 if(r->section!=QW_SEC_EVENTS || !more(r))return 0;
 memset(e,0,sizeof(*e));
 c_event(&c,r->seq_prev,!r->seq_any,e);
 if(r->br.bad) { r->done=1; return 0; }
 r->seq_prev=e->seq; r->seq_any=1;
 return 1;
}
int qw_next_reliable(qw_fr_t *r, qw_rel_t *rel)
{
 coder_t c={MODE_GET,NULL,&r->br,0};
 if(r->section!=QW_SEC_RELIABLE || !more(r))return 0;
 memset(rel,0,sizeof(*rel));
 c_rel(&c,r->seq_prev,!r->seq_any,rel);
 if(r->br.bad) { r->done=1; return 0; }
 r->seq_prev=rel->seq; r->seq_any=1;
 return 1;
}

/* ---- CMD ---- */
enum { CM_FORWARD, CM_STRAFE, CM_TURN, CM_LOOK, CM_BUTTONS, CM_WEAPON };
static void c_input(coder_t *c, game_input_t *in, const game_input_t *ref, uint32_t *angle)
{
 uint32_t m=0;
 if(c->mode!=MODE_GET) {
  m|=(uint32_t)(in->forward!=ref->forward)<<CM_FORWARD; m|=(uint32_t)(in->strafe!=ref->strafe)<<CM_STRAFE;
  m|=(uint32_t)(in->turn!=ref->turn)<<CM_TURN; m|=(uint32_t)(in->look!=ref->look)<<CM_LOOK;
  m|=(uint32_t)(in->buttons!=ref->buttons)<<CM_BUTTONS; m|=(uint32_t)(in->weapon!=ref->weapon)<<CM_WEAPON;
 } else *in=*ref;
 m=(uint32_t)c_u(c,(int32_t)m,6);
 if(m>>CM_FORWARD&1u)in->forward=(int16_t)c_s(c,in->forward,13);
 if(m>>CM_STRAFE&1u)in->strafe=(int16_t)c_s(c,in->strafe,13);
 if(m>>CM_TURN&1u)in->turn=c_zv(c,in->turn);
 if(m>>CM_LOOK&1u)in->look=c_zv(c,in->look);
 if(m>>CM_BUTTONS&1u)in->buttons=(uint32_t)c_u(c,(int32_t)in->buttons,23);
 if(m>>CM_WEAPON&1u)in->weapon=(uint8_t)c_u(c,in->weapon,8);
 *angle=(uint32_t)c_u(c,(int32_t)(*angle&0x7ffffffu),27);
}
static void c_cmd(coder_t *c, qw_cmd_t *m)
{
 static const game_input_t zero;
 uint32_t k;
 m->flags=(uint32_t)c_u(c,(int32_t)m->flags,4);
 m->rel_present=(uint32_t)c_u(c,m->rel_present!=0,1);
 if(m->rel_present) {
  m->rel_seq=(uint32_t)c_u(c,(int32_t)m->rel_seq,8);
  m->rel_type=(uint32_t)c_u(c,(int32_t)m->rel_type,4);
  m->rel_bytes=(uint32_t)c_v(c,m->rel_bytes);
  if(m->rel_bytes>sizeof(m->rel)) { if(c->r)c->r->bad=1; m->rel_bytes=0; }
  for(k=0;k<m->rel_bytes;++k)m->rel[k]=(uint8_t)c_u(c,m->rel[k],8);
 }
 m->tick=(uint32_t)c_u(c,(int32_t)m->tick,32);
 m->count=(uint32_t)c_u(c,(int32_t)(m->count-1u),4)+1u;
 if(m->count>B64_QW_CMDS_PER_MSG) { if(c->r)c->r->bad=1; m->count=0; }
 for(k=0;k<m->count;++k)c_input(c,&m->cmd[k],k ? &m->cmd[k-1u] : &zero,&m->angle[k]);
}
uint32_t qw_cmd_write(uint8_t *buf, uint32_t bytes, const qw_cmd_t *m)
{
 qw_bw_t w; coder_t c={MODE_PUT,&w,NULL,0}; qw_cmd_t t=*m;
 if(bytes<7u || !m->count || m->count>B64_QW_CMDS_PER_MSG)return 0;
 buf[0]=B64_QW_CMD; qw_le16(buf+1,m->ack); qw_le32(buf+3,m->ack_bits);
 qw_bw_init(&w,buf+7,bytes-7u);
 c_cmd(&c,&t);
 return w.over ? 0u : 7u+qw_bw_bytes(&w);
}
int qw_cmd_read(const uint8_t *msg, uint32_t bytes, qw_cmd_t *m)
{
 qw_br_t r; coder_t c={MODE_GET,NULL,&r,0};
 memset(m,0,sizeof(*m));
 if(bytes<7u || msg[0]!=B64_QW_CMD)return -1;
 m->ack=qw_rd16(msg+1); m->ack_bits=qw_rd32(msg+3);
 qw_br_init(&r,msg+7,bytes-7u);
 c_cmd(&c,m);
 return r.bad ? -1 : 0;
}

/* ---- fixed-layout messages ---- */
#define INFO_BYTES 114u
uint32_t qw_info_write(uint8_t *b, uint32_t bytes, const qw_info_t *i)
{
 const int32_t *m=&i->match.mode; unsigned k; const game_net_layout_t *l=&i->layout;
 if(bytes<INFO_BYTES)return 0;
 memset(b,0,INFO_BYTES);
 b[0]=B64_QW_SERVERINFO; b[1]=(uint8_t)i->protocol; qw_le32(b+2,i->content); b[6]=(uint8_t)i->slot; b[7]=(uint8_t)i->rate;
 qw_le32(b+8,i->tick); qw_le32(b+12,i->b0_crc); qw_le32(b+16,i->b1_crc); qw_le16(b+20,(uint32_t)i->spritepool);
 for(k=0;k<13u;++k)qw_le32(b+22+4u*k,(uint32_t)m[k]);
 memcpy(b+74,i->map,15);
 qw_le16(b+90,l->move_bytes); qw_le16(b+92,l->hud_bytes); qw_le16(b+94,l->global_bytes);
 b[96]=l->sprite_extra; b[97]=l->sector_extra; b[98]=l->wall_extra; b[99]=l->tags;
 qw_le32(b+100,l->excl_sprite); qw_le16(b+104,l->client_sprites); qw_le32(b+106,l->oneshot_buttons);
 qw_le32(b+110,l->strip_buttons);
 return INFO_BYTES;
}
int qw_info_read(const uint8_t *b, uint32_t bytes, qw_info_t *i)
{
 int32_t *m=&i->match.mode; unsigned k; game_net_layout_t *l=&i->layout;
 memset(i,0,sizeof(*i));
 if(bytes<INFO_BYTES || b[0]!=B64_QW_SERVERINFO)return -1;
 i->protocol=b[1]; i->content=qw_rd32(b+2); i->slot=b[6]; i->rate=(uint32_t)(int32_t)(int8_t)b[7];
 i->tick=qw_rd32(b+8); i->b0_crc=qw_rd32(b+12); i->b1_crc=qw_rd32(b+16); i->spritepool=(int32_t)qw_rd16(b+20);
 for(k=0;k<13u;++k)m[k]=(int32_t)qw_rd32(b+22+4u*k);
 memcpy(i->map,b+74,15); i->map[15]=0;
 l->move_bytes=(uint16_t)qw_rd16(b+90); l->hud_bytes=(uint16_t)qw_rd16(b+92); l->global_bytes=(uint16_t)qw_rd16(b+94);
 l->sprite_extra=b[96]; l->sector_extra=b[97]; l->wall_extra=b[98]; l->tags=b[99];
 l->excl_sprite=qw_rd32(b+100); l->client_sprites=(uint16_t)qw_rd16(b+104); l->oneshot_buttons=qw_rd32(b+106);
 l->strip_buttons=qw_rd32(b+110);
 return 0;
}
uint32_t qw_join_write(uint8_t *b, const qw_join_t *j)
{ b[0]=B64_QW_JOIN; b[1]=(uint8_t)j->base; qw_le32(b+2,j->base_crc); qw_le32(b+6,j->reach); return 10; }
int qw_join_read(const uint8_t *b, uint32_t bytes, qw_join_t *j)
{
 if(bytes<10u || b[0]!=B64_QW_JOIN)return -1;
 j->base=b[1]; j->base_crc=qw_rd32(b+2); j->reach=qw_rd32(b+6); return 0;
}
uint32_t qw_jdata_write(uint8_t *b, const qw_jdata_t *d)
{
 if(d->bytes>B64_QW_JOIN_FRAG)sys_error("qw: join fragment %lu",(unsigned long)d->bytes);
 b[0]=B64_QW_JOIN_DATA; qw_le32(b+1,d->id); qw_le32(b+5,d->offset); qw_le32(b+9,d->total); qw_le32(b+13,d->crc);
 memcpy(b+QW_JDATA_HEADER,d->data,d->bytes);
 return QW_JDATA_HEADER+d->bytes;
}
int qw_jdata_read(const uint8_t *b, uint32_t bytes, qw_jdata_t *d)
{
 if(bytes<QW_JDATA_HEADER || b[0]!=B64_QW_JOIN_DATA)return -1;
 d->id=qw_rd32(b+1); d->offset=qw_rd32(b+5); d->total=qw_rd32(b+9); d->crc=qw_rd32(b+13);
 d->bytes=bytes-QW_JDATA_HEADER; d->data=b+QW_JDATA_HEADER;
 return d->offset>d->total || d->bytes>d->total-d->offset ? -1 : 0;
}
uint32_t qw_jack_write(uint8_t *b, const qw_jack_t *a)
{ b[0]=B64_QW_JOIN_ACK; qw_le32(b+1,a->id); qw_le16(b+5,a->first); memcpy(b+7,a->bits,sizeof(a->bits)); return 7u+sizeof(a->bits); }
int qw_jack_read(const uint8_t *b, uint32_t bytes, qw_jack_t *a)
{
 if(bytes<7u+sizeof(a->bits) || b[0]!=B64_QW_JOIN_ACK)return -1;
 a->id=qw_rd32(b+1); a->first=qw_rd16(b+5); memcpy(a->bits,b+7,sizeof(a->bits)); return 0;
}
uint32_t qw_ready_write(uint8_t *b, uint32_t id) { b[0]=B64_QW_READY; qw_le32(b+1,id); return 5; }
int qw_ready_read(const uint8_t *b, uint32_t bytes, uint32_t *id)
{ if(bytes<5u || b[0]!=B64_QW_READY)return -1; *id=qw_rd32(b+1); return 0; }
uint32_t qw_drop_write(uint8_t *b, uint32_t reason, const char *text)
{
 uint32_t n=0;
 b[0]=B64_QW_DROP; b[1]=(uint8_t)reason;
 if(text)while(n<63u && text[n]) { b[2+n]=(uint8_t)text[n]; ++n; }
 b[2+n]=0;
 return 3u+n;
}
int qw_drop_read(const uint8_t *b, uint32_t bytes, uint32_t *reason, char text[64])
{
 uint32_t n=0;
 if(bytes<2u || b[0]!=B64_QW_DROP)return -1;
 *reason=b[1];
 while(n<63u && 2u+n<bytes && b[2+n]) { text[n]=(char)b[2+n]; ++n; }
 text[n]=0;
 return 0;
}
