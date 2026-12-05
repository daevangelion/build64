/* SPDX-License-Identifier: MIT */
/* The QW client's frames (docs/design/net-qw.md 4.1, 4.6, 4.7, 6, 7, 9.3),
 * code unit `net`: apply a frame to the world tables in the order of 9.3,
 * keep the own player's sprite in a shadow (the table holds the
 * prediction), check the world hash, reconcile the prediction (6.3) and
 * smooth it (6.4); record the interpolation samples and draw other
 * sprites, moving sectors and moved walls at the render time (7). */
#include <string.h>
#include "b64/net.h"
#include "b64/eng.h"
#include "b64/snd.h"
#include "engine/net/qw_client.h"
#include "engine/snd/snd_sys.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"
#define TICK_US 33333
#define NOLERP_DIST 2048

static int bit(const uint8_t *b, int32_t i) { return b[i>>3]>>(i&7)&1; }
static int32_t iabs(int32_t v) { return v<0 ? -v : v; }
static int32_t sectnum_of(int32_t i, void *arg)
{
 const qwc_map_t *m=arg;
 if(i<0 || i>=m->pool)return -1;
 return i==m->own ? m->shadow.sectnum : sprite[i].sectnum;
}

/* ---- interpolation samples (7.2) ---- */
static qwc_sent_t *spr_entry(int32_t i)
{
 qwc_map_t *m=qwc->m; uint32_t k;
 if(m->sprmap[i]!=QWC_NOSAMPLE)return &m->spr[m->sprmap[i]];
 for(k=0;k<QWC_SPR;++k) {
  uint32_t at=(m->spr_cursor+k)%QWC_SPR; qwc_sent_t *e=&m->spr[at];
  if(e->index>=0 && e->n && qwc->frame_tick-e->s[e->n-1].tick<8u)continue;
  if(e->index>=0)m->sprmap[e->index]=QWC_NOSAMPLE;
  e->index=(int16_t)i; e->n=0; m->sprmap[i]=(uint8_t)at; m->spr_cursor=at+1u;
  return e;
 }
 return NULL;
}
static void spr_free(int32_t i)
{
 qwc_map_t *m=qwc->m;
 if(m->sprmap[i]==QWC_NOSAMPLE)return;
 m->spr[m->sprmap[i]].index=-1; m->spr[m->sprmap[i]].n=0;
 m->sprmap[i]=QWC_NOSAMPLE;
}
/* A sample at `tick`; prime: the values before a frame's write, one tick
 * back, into a history that is new or ends before that tick (the value was
 * held since), so a mover's first step after a stop is drawn moving. */
#define PRIMED(e, tick) ((e)->n && (int32_t)((tick)-(e)->s[(e)->n-1].tick)<=0)
static void spr_sample(int32_t i, int nolerp, uint32_t tick, int prime)
{
 qwc_sent_t *e=spr_entry(i); qwc_ssamp_t *s;
 if(!e || (prime && PRIMED(e,tick)))return;
 if(nolerp)e->n=0;
 if(e->n && e->s[e->n-1].tick==tick)--e->n;
 if(e->n==3) { e->s[0]=e->s[1]; e->s[1]=e->s[2]; e->n=2; }
 s=&e->s[e->n++];
 s->tick=tick; s->x=sprite[i].x; s->y=sprite[i].y; s->z=sprite[i].z; s->ang=sprite[i].ang;
}
/* An entry of a linear table (sectors, walls): found, else a free or stale one. */
#define ENTRY(table, count, cursor, idx, out) do { \
 uint32_t k_, at_; out=NULL; \
 for(k_=0;k_<(count);++k_)if((table)[k_].index==(idx)) { out=&(table)[k_]; break; } \
 for(k_=0;!out && k_<(count);++k_) { \
  at_=((cursor)+k_)%(count); \
  if((table)[at_].index>=0 && (table)[at_].n && qwc->frame_tick-(table)[at_].s[(table)[at_].n-1].tick<8u)continue; \
  out=&(table)[at_]; out->index=(int16_t)(idx); out->n=0; (cursor)=at_+1u; \
 } } while(0)
static void sec_sample(int32_t i, uint32_t tick, int prime)
{
 qwc_map_t *m=qwc->m; qwc_cent_t *e; qwc_csamp_t *s;
 ENTRY(m->sec,QWC_SEC,m->sec_cursor,i,e);
 if(!e || (prime && PRIMED(e,tick)))return;
 if(e->n && e->s[e->n-1].tick==tick)--e->n;
 if(e->n==3) { e->s[0]=e->s[1]; e->s[1]=e->s[2]; e->n=2; }
 s=&e->s[e->n++];
 s->tick=tick; s->cz=sector[i].ceilingz; s->fz=sector[i].floorz;
 s->ch=sector[i].ceilingheinum; s->fh=sector[i].floorheinum;
}
static void wall_sample(int32_t i, uint32_t tick, int prime)
{
 qwc_map_t *m=qwc->m; qwc_went_t *e; qwc_wsamp_t *s;
 ENTRY(m->wall,QWC_WALL,m->wall_cursor,i,e);
 if(!e || (prime && PRIMED(e,tick)))return;
 if(e->n && e->s[e->n-1].tick==tick)--e->n;
 if(e->n==3) { e->s[0]=e->s[1]; e->s[1]=e->s[2]; e->n=2; }
 s=&e->s[e->n++];
 s->tick=tick; s->x=wall[i].x; s->y=wall[i].y;
}

/* ---- apply (9.3) ---- */
static void own_switch(int32_t own)
{
 qwc_map_t *m=qwc->m;
 if(own==m->own)return;
 /* the old body's table gets the server's values; the new one's shadow is its table */
 if(m->own>=0 && m->own<m->pool && m->shadow.statnum!=MAXSTATUS && bit(m->present,m->own)) {
  if(sprite[m->own].sectnum!=m->shadow.sectnum || sprite[m->own].statnum!=m->shadow.statnum)
   build_net_sprite_set((int16_t)m->own,m->shadow.sectnum,m->shadow.statnum);
  sprite[m->own]=m->shadow;
 }
 m->own=own>=0 && own<m->pool ? own : -1;
 if(m->own>=0)m->shadow=sprite[m->own];
 memset(qwc->off,0,sizeof(qwc->off));
 qwc->own_reset=1;
}
static void patch_extra(const qw_item_t *it, uint32_t n, void (*get)(int32_t, uint8_t *), void (*set)(int32_t, const uint8_t *))
{
 uint8_t b[QW_EXTRA_MAX]; uint32_t k;
 if(!it->xmask || !n)return;
 get(it->index,b);
 for(k=0;k<n;++k)if(it->xmask>>k&1u)b[k]=it->x[k];
 set(it->index,b);
}
static int sector_item(const qw_item_t *it)
{
 unsigned f; sectortype *s;
 if(it->index<0 || it->index>=numsectors)return -1;
 s=&sector[it->index];
 if(it->fields&QW_S_GEOM_MASK)sec_sample(it->index,qwc->frame_tick-1u,1);
 for(f=0;f<QW_S_COUNT;++f)if(it->fields>>f&1u)qw_sector_set(s,f,it->v[f]);
 if(it->fields&QW_S_GEOM_MASK)sec_sample(it->index,qwc->frame_tick,0);
 if(it->xmask)patch_extra(it,qwc->layout.sector_extra,game_net_sector_extra,game_net_set_sector_extra);
 return 0;
}
static int wall_item(const qw_item_t *it, int16_t *moved, uint32_t *nmoved)
{
 unsigned f; walltype *w;
 if(it->index<0 || it->index>=numwalls)return -1;
 w=&wall[it->index];
 if(it->fields&(1u<<QW_W_X | 1u<<QW_W_Y))wall_sample(it->index,qwc->frame_tick-1u,1);
 for(f=0;f<QW_W_COUNT;++f)if(it->fields>>f&1u)qw_wall_set(w,f,it->v[f]);
 if(it->fields&(1u<<QW_W_X | 1u<<QW_W_Y)) {
  if(*nmoved<16u)moved[*nmoved]=(int16_t)it->index;
  ++*nmoved;
  wall_sample(it->index,qwc->frame_tick,0);
 }
 patch_extra(it,qwc->layout.wall_extra,game_net_wall_extra,game_net_set_wall_extra);
 return 0;
}
static int remove_item(int32_t i)
{
 qwc_map_t *m=qwc->m;
 if(i<0 || i>=m->pool)return -1;
 if(!bit(m->present,i))return 0;     /* re-sent while its first is not known applied */
 if(i==m->own) { m->shadow.statnum=MAXSTATUS; m->shadow.sectnum=-1; }
 build_net_sprite_clear((int16_t)i);
 m->present[i>>3]&=(uint8_t)~(1u<<(i&7));
 spr_free(i);
 return 0;
}
static int sprite_item(const qw_item_t *it)
{
 qwc_map_t *m=qwc->m; int32_t i=it->index; unsigned f; spritetype *s; int was,nolerp=0;
 int32_t ox,oy;
 if(i<0 || i>=m->pool)return -1;
 was=bit(m->present,i);
 if(it->op!=QW_OP_PLACE && !was)return 0;    /* nothing to update (absent here) */
 if(it->op==QW_OP_PLACE || it->fields>>QW_P_SECTNUM&1u)m->keys[i]=it->key;
 if(i==m->own) {
  s=&m->shadow;
  for(f=0;f<QW_P_COUNT;++f)if(it->fields>>f&1u)qw_sprite_set(s,f,it->v[f]);
  if(!was) {
   /* a placed body: the table takes it too */
   if(s->sectnum<0 || s->sectnum>=numsectors || s->statnum<0 || s->statnum>=MAXSTATUS)return -1;
   build_net_sprite_set((int16_t)i,s->sectnum,s->statnum);
   sprite[i]=*s;
   m->present[i>>3]|=(uint8_t)(1u<<(i&7));
   qwc->own_reset=1;
  }
 } else {
  s=&sprite[i]; ox=s->x; oy=s->y;
  if(was && it->fields&(1u<<QW_P_X | 1u<<QW_P_Y | 1u<<QW_P_Z | 1u<<QW_P_ANG))spr_sample(i,0,qwc->frame_tick-1u,1);
  if(it->op==QW_OP_PLACE || it->fields&(1u<<QW_P_SECTNUM | 1u<<QW_P_STATNUM)) {
   int32_t sect=it->fields>>QW_P_SECTNUM&1u ? it->v[QW_P_SECTNUM] : s->sectnum;
   int32_t stat=it->fields>>QW_P_STATNUM&1u ? it->v[QW_P_STATNUM] : s->statnum;
   if(sect<0 || sect>=numsectors || stat<0 || stat>=MAXSTATUS)return -1;
   build_net_sprite_set((int16_t)i,(int16_t)sect,(int16_t)stat);
  }
  for(f=0;f<QW_P_COUNT;++f)
   if(it->fields>>f&1u && f!=QW_P_SECTNUM && f!=QW_P_STATNUM)qw_sprite_set(s,f,it->v[f]);
  m->present[i>>3]|=(uint8_t)(1u<<(i&7));
  nolerp=!was || iabs(s->x-ox)>NOLERP_DIST || iabs(s->y-oy)>NOLERP_DIST;
  if(it->op==QW_OP_PLACE || it->fields&(1u<<QW_P_X | 1u<<QW_P_Y | 1u<<QW_P_Z | 1u<<QW_P_ANG))
   spr_sample(i,nolerp,qwc->frame_tick,0);
 }
 patch_extra(it,qwc->layout.sprite_extra,game_net_sprite_extra,game_net_set_sprite_extra);
 return 0;
}

/* Transient events once per sequence number (a 64-bit window). */
static int event_new(uint32_t seq)
{
 qwc_t *c=qwc; int32_t d;
 if(!c->ev_init) { c->ev_init=1; c->ev_top=seq; c->ev_bits[0]=1; c->ev_bits[1]=0; return 1; }
 d=(int32_t)(seq-c->ev_top);
 if(d>0) {
  if(d>=64) { c->ev_bits[0]=c->ev_bits[1]=0; }
  else if(d>=32) { c->ev_bits[1]=c->ev_bits[0]<<(d-32); c->ev_bits[0]=0; }
  else { c->ev_bits[1]=c->ev_bits[1]<<d | (d ? c->ev_bits[0]>>(32-d) : 0); c->ev_bits[0]<<=d; }
  c->ev_bits[0]|=1u; c->ev_top=seq;
  return 1;
 }
 d=-d;
 if(d>=64)return 0;
 if(c->ev_bits[d>>5]>>(d&31)&1u)return 0;
 c->ev_bits[d>>5]|=1u<<(d&31);
 return 1;
}
static void event(const qw_event_t *e)
{
 if(!event_new(e->seq)) { ++qwc->st.events_stale; return; }
 ++qwc->st.events;
 QWC_SND_PATH(QWC_SND_SERVER,qwc->frame_tick,e->seq);
 if(e->type==QW_EV_SND && e->owner && (e->flags&(ENG_SND_LOOP|ENG_SND_LOOPALL)) && b64_snd_looping(e->owner,e->sfx)) {
  /* A loop this client still plays: the server's voice table (up to 4
   * players as listeners, its own steals) lost or refused it, so the game
   * found it not playing and started it again. Another start would
   * restart the loop from its first sample (every tick while the server
   * keeps refusing) or stack a second copy; the voice takes the start's
   * volume and position instead. */
  if(e->vol>0 || (e->flags&ENG_SND_RAWVOL))eng_snd_set_volume(e->owner,e->vol);
  eng_snd_move(e->owner,e->x*16,e->y*16,e->z*256);
#ifdef B64_HOST
  if(qwc->snd_log) {
   log_printf("qw-snd: tick=%lu path=server kind=loop-kept sfx=%ld owner=%lx flags=%lx seq=%lu again=1 looping=1\n",(unsigned long)qwc->frame_tick,
              (long)e->sfx,(unsigned long)e->owner,(unsigned long)e->flags,(unsigned long)e->seq);
   log_flush();
  }
#endif
 } else if(e->type==QW_EV_SND)
  (void)eng_snd_play(e->sfx,e->owner,e->x*16,e->y*16,e->z*256,e->vol,e->pitch,e->flags);
 else if(e->type==QW_EV_SNDMOVE)eng_snd_move(e->owner,e->x*16,e->y*16,e->z*256);
 QWC_SND_PATH(QWC_SND_OTHER,qwc->frame_tick,0);
}
static int32_t le(const uint8_t *p) { return (int32_t)qw_rd32(p); }
/* One reliable event (4.6), in sequence order; MAPCHANGE ends the map. */
static void reliable(const qw_rel_t *r)
{
 qwc_t *c=qwc; const uint8_t *d=r->data; char text[84]; uint32_t n;
 QWC_SND_PATH(QWC_SND_RELIABLE,c->frame_tick,r->seq);
 switch(r->type) {
 case QW_REL_MSG:
  if(r->bytes<9u)break;
  n=r->bytes-9u; if(n>80u)n=80u;
  memcpy(text,d+9,n); text[n]=0;
  eng_msg_to((int8_t)d[0]<0 ? -1 : (int32_t)(int8_t)d[0],text,le(d+1),le(d+5));
  break;
 case QW_REL_SNDCTL:
  if(r->bytes<9u)break;
  switch(d[0]) {
  case B64_QW_SNDCTL_VOLUME: eng_snd_set_volume(qw_rd32(d+1),le(d+5)); break;
  case B64_QW_SNDCTL_STOP: eng_snd_stop(qw_rd32(d+1)); break;
  case B64_QW_SNDCTL_END_LOOP: eng_snd_end_loop(qw_rd32(d+1)); break;
  case B64_QW_SNDCTL_STOP_ALL: eng_snd_stop_all(); break;
  default: break;
  }
  break;
 case QW_REL_AMBIENT:
  if(r->bytes>=28u)(void)eng_snd_ambient(le(d),le(d+4),le(d+8),le(d+12),le(d+16),le(d+20),le(d+24));
  break;
 case QW_REL_AMBIENT_CLEAR: eng_snd_ambient_clear(); break;
 case QW_REL_SNDMUSIC: if(r->bytes>=8u)eng_snd_music(le(d),le(d+4)); break;
 case QW_REL_MUSIC:
  if(r->bytes<8u)break;
  if(le(d)<0)eng_music_stop(); else eng_music_play(le(d),le(d+4));
  break;
 case QW_REL_NAME: game_net_event(d,r->bytes); break;
 case QW_REL_MAPCHANGE:
  if(r->bytes<72u)break;
  memcpy(c->info.map,d,16); c->info.map[15]=0;
  for(n=0;n<13u;++n)(&c->info.match.mode)[n]=le(d+16+4u*n);
  c->mapchange=1;
  log_printf("qw-client: mapchange map=%s reason=%ld\n",c->info.map,(long)le(d+68));
  break;
 case QW_REL_MATCHEND:
  if(r->bytes>=qwc->layout.global_bytes) {
   memcpy(c->m->global,d,qwc->layout.global_bytes);
   game_net_set_global_record(c->m->global);
  }
  log_printf("qw-client: matchend tick=%lu\n",(unsigned long)c->frame_tick);
  break;
 default: break;
 }
 QWC_SND_PATH(QWC_SND_OTHER,c->frame_tick,0);
}

/* ---- reconciliation (6.3) and smoothing (6.4) ---- */
static void restore_own(void)
{
 qwc_map_t *m=qwc->m; spritetype *t; int32_t own=m->own; unsigned f;
 if(own<0 || m->shadow.statnum==MAXSTATUS)return;
 t=&sprite[own];
 if(t->sectnum!=m->shadow.sectnum || t->statnum!=m->shadow.statnum)
  build_net_sprite_set((int16_t)own,m->shadow.sectnum,m->shadow.statnum);
 for(f=0;f<QW_P_COUNT;++f)
  if(f!=QW_P_SECTNUM && f!=QW_P_STATNUM && !(qwc->excl>>f&1u))qw_sprite_set(t,f,qw_sprite_field(&m->shadow,f));
}
/* The server's own sprite equals the predicted one in every field a replay
 * starts from (restore_own's, with the sector and status). */
static int own_equal(const spritetype *p)
{
 const spritetype *s=&qwc->m->shadow; unsigned f;
 for(f=0;f<QW_P_COUNT;++f)if(!(qwc->excl>>f&1u) && qw_sprite_field(s,f)!=qw_sprite_field(p,f))return 0;
 return 1;
}
static void reconcile(const qw_frame_t *h)
{
 qwc_t *c=qwc; qwc_map_t *m=c->m; uint32_t u=h->cmd_tick,t,first,last,mb=c->layout.move_bytes;
 qwc_ring_t *e=&m->ring[u%QWC_RING]; int32_t own=m->own,err=0,ex=0,ey=0,ez=0,bx=0,by=0,bz=0;
 int restore=h->substituted!=0;   /* 3.4: the server's next real usercmd restores the angle */
 int have=c->cmds_on && e->valid && e->tick==u && e->predicted, exact=0, angle_line=0, views=0, held=0, run_dead=c->run_dead;
 game_view_t vb,va;
 if(have && own>=0)
  exact=!memcmp(m->move,m->ring_move+(u%QWC_RING)*mb,mb) && m->shadow.x==e->spr.x && m->shadow.y==e->spr.y &&
        m->shadow.z==e->spr.z && m->shadow.sectnum==e->spr.sectnum;
 if(have && own>=0 && (!c->pred_any || (int32_t)(u-c->pred_u)>0)) {
  c->pred_any=1; c->pred_u=u;
  err=iabs(m->shadow.x-e->spr.x); if(iabs(m->shadow.y-e->spr.y)>err)err=iabs(m->shadow.y-e->spr.y);
  ++c->err_hist[(uint32_t)err/8u<64u ? (uint32_t)err/8u : 63u];
  if((uint32_t)err>c->st.pred_err_max)c->st.pred_err_max=(uint32_t)err;
  if(h->substituted)++c->st.pred_substituted;
  else { ++c->st.pred_ticks; c->st.pred_exact+=exact; }
  if(!exact) {
   /* what differs: the first move record word (-1 none), z, the sector */
   const uint8_t *a=m->move,*b=m->ring_move+(u%QWC_RING)*mb; int32_t word=-1; uint32_t k;
   /* carrier: the predicted sector's floor or ceiling moved between the
   * world the prediction ran against and the server's after U (net-qw.md
   * 6.2's known inexactness, larger with the lead) */
   int32_t ps=e->spr.sectnum;
   int carrier=ps>=0 && ps<numsectors && (sector[ps].floorz!=e->fz || sector[ps].ceilingz!=e->cz);
   for(k=0;k<mb;++k)if(a[k]!=b[k]) { word=(int32_t)(k/4u); break; }
   log_printf("qw-pred: tick=%lu exact=0 err=%ld subst=%lu word=%ld dz=%ld sect=%d buttons=%lx carrier=%d\n",(unsigned long)u,(long)err,
              (unsigned long)h->substituted,(long)word,(long)(m->shadow.z-e->spr.z),m->shadow.sectnum!=ps,
             (unsigned long)e->in.buttons,carrier);
  }
  angle_line=!h->substituted && c->prev_subst;
 }
 if((int32_t)(u-c->last_u)>0 || !c->cmds_on)c->last_u=u;
 if(c->cmds_on && !h->substituted && (int32_t)(u-c->acked_newest)>0)c->acked_newest=u;
 c->prev_subst=h->substituted!=0;
 if(!h->substituted)c->run_dead=0;
 /* usercmds made while prediction held (8.3) are predicted by this replay
  * even when U is exact: skipping them would leave the prediction (and the
  * angles later usercmds carry, 3.2) without their moves and turns */
 if(c->cmds_on && (int32_t)(c->newest_cmd-u)>0)
  for(t=c->newest_cmd-u>QWC_RING ? c->newest_cmd-QWC_RING+1u : u+1u;(int32_t)(c->newest_cmd-t)>=0;++t) {
   const qwc_ring_t *r=&m->ring[t%QWC_RING];
   if(r->valid && r->tick==t && !r->predicted) { held=1; break; }
  }
 /* replay the usercmds after U (at most 16 past it, 8.3) */
 first=u+1u; last=c->newest_cmd;
 if(!c->cmds_on || (int32_t)(last-u)<0)last=u;
 if(last-u>16u)last=u+16u;
 if(last-first+1u>QWC_RING && last>=first)first=last-QWC_RING+1u;
 /* 6.3 step 2: U as predicted (move record, position, sector, and every
  * field a replay restores), not substituted, no angle restoration, no
  * refresh, the own body's table not rewritten, and every usercmd after U
  * predicted (none held by 8.3): the chain stands. A world change it did
  * not see shows as the next frame's miss, which replays. */
 if(exact && !held && !h->substituted && !angle_line && !c->refresh && !c->own_reset && own_equal(&e->spr)) {
  uint32_t n=0;
  for(t=first;(int32_t)(last-t)>=0;++t) {
   const qwc_ring_t *r=&m->ring[t%QWC_RING];
   if(r->valid && r->tick==t)++n;
  }
  c->replays_skipped+=n; return;
 }
 c->own_reset=0;
 if(own>=0) {
  bx=sprite[own].x; by=sprite[own].y; bz=sprite[own].z;
  if(last>=first) { game_view(c->slot,GAME_LAYOUT_FULL,&vb); views=1; }
 }
 restore_own();
 game_net_set_move_record(c->slot,m->move);
 {
  /* alive (blood-net.md 6): at U and at every substituted frame of the run
   * before it */
  int alive=game_net_player_alive(c->slot)!=0;
  if(h->substituted && !alive)c->run_dead=1;
  if(angle_line)
   log_printf("qw-angle: tick=%lu server=%ld predicted=%ld alive=%d\n",(unsigned long)u,(long)game_net_player_angle(c->slot),
              (long)e->ang_after,alive && !run_dead);
 }
 for(t=first;(int32_t)(last-t)>=0;++t) {
  qwc_ring_t *r=&m->ring[t%QWC_RING];
  if(!r->valid || r->tick!=t)continue;
  QWC_SND_PATH(QWC_SND_REPLAY,t,0);
  if(restore) {
   /* replay the server's angle restoration (3.4) on the first usercmd
    * after the substituted U, so the client keeps its own aim */
   game_input_t in=r->in;
   in.turn+=(int32_t)((r->angle-(uint32_t)game_net_player_angle(c->slot))<<5)>>5;
   game_net_predict(c->slot,&in,0); restore=0;
  } else game_net_predict(c->slot,&r->in,0);
  QWC_SND_PATH(QWC_SND_OTHER,c->frame_tick,0);
  if(c->fault_on && t==c->fault_tick && own>=0)sprite[own].x+=1;   /* the fault is part of that usercmd's prediction */
  r->predicted=1;
  r->ang_after=game_net_player_angle(c->slot);
  (void)game_net_move_record(c->slot,m->ring_move+(t%QWC_RING)*mb);
  if(own>=0) {
   r->spr=sprite[own];
   if(r->spr.sectnum>=0 && r->spr.sectnum<numsectors) { r->fz=sector[r->spr.sectnum].floorz; r->cz=sector[r->spr.sectnum].ceilingz; }
  }
  ++c->st.replays;
 }
 /* the usercmds still held carry the angle on from the replayed ones */
 if(held && c->cmds_on && (int32_t)(c->newest_cmd-last)>0)
  for(t=last+1u;(int32_t)(c->newest_cmd-t)>=0;++t) {
   qwc_ring_t *r=&m->ring[t%QWC_RING],*p=&m->ring[(t-1u)%QWC_RING];
   if(!r->valid || r->tick!=t || r->predicted || !p->valid || p->tick!=t-1u)continue;
   r->angle=(uint32_t)p->ang_after;
   r->ang_after=(int32_t)((r->angle+(uint32_t)r->in.turn)&0x7ffffffu);
  }
 if(own<0)return;
 ex=bx-sprite[own].x; ey=by-sprite[own].y; ez=bz-sprite[own].z;
 if(iabs(ex)>1024 || iabs(ey)>1024 || iabs(ez)>8192) {
  if(c->off[0] || c->off[1] || c->off[2] || ex || ey || ez)++c->st.pred_snaps;
  memset(c->off,0,sizeof(c->off));
  return;
 }
 c->off[0]+=ex; c->off[1]+=ey;
 if(views) { game_view(c->slot,GAME_LAYOUT_FULL,&va); c->off[2]+=vb.z-va.z; }
 else c->off[2]+=ez;
}
void qwc_decay(void)
{
 int k;
 for(k=0;k<3;++k)qwc->off[k]-=qwc->off[k]>>2;
}

/* Render delay D (7.1): 1 + the 95th percentile of the frames' arrival
 * jitter over the last 64 frames, in whole ticks, 1..4. */
static void jitter(uint32_t tick, uint32_t now)
{
 qwc_t *c=qwc; int32_t v[64]={0},mn; uint32_t n,k,j;
 if(!c->jit_n && !c->jit_base_us) { c->jit_base_us=now; c->jit_base_tick=tick; }
 c->jit[c->jit_n++%64u]=(int32_t)(now-c->jit_base_us)-(int32_t)(tick-c->jit_base_tick)*TICK_US;
 if(c->jit_n%30u)return;
 n=c->jit_n<64u ? c->jit_n : 64u;
 for(k=0;k<n;++k) {
  int32_t x=c->jit[k];
  for(j=k;j && v[j-1]>x;--j)v[j]=v[j-1];
  v[j]=x;
 }
 mn=v[0];
 k=(uint32_t)((v[(n*95u)/100u<n ? (n*95u)/100u : n-1u]-mn+TICK_US-1)/TICK_US);
 c->delay=1+(int32_t)(k<3u ? k : 3u);
}

void qwc_frame(const uint8_t *msg, uint32_t bytes)
{
 qwc_t *c=qwc; qwc_map_t *m=c->m; qw_fr_t r,evr; qw_item_t it; qw_event_t ev; qw_rel_t rel; unsigned sec;
 uint32_t t0=sys_time_us(),t1,frame,d,rel_bytes=0; int bad=0,events=0; int16_t moved[16]; uint32_t nmoved=0;
 frame=qw_rd16(msg+1);
 if(c->have_frame && (int16_t)(frame-c->newest)<=0) { ++c->st.frames_late; return; }
 if(qw_frame_read(&r,msg,bytes,&m->ctx,sectnum_of,m)) { log_printf("qw-client: bad frame %lu\n",(unsigned long)frame); return; }
 own_switch(game_net_player_sprite(c->slot));
 c->frame_tick=r.h.tick;
 game_net_unview();
 while(!bad && (sec=qw_next_section(&r))<QW_SEC_COUNT) {
  switch(sec) {
  case QW_SEC_SECTORS: while(qw_next_item(&r,&it))if(sector_item(&it)) { bad=1; break; } break;
  case QW_SEC_WALLS:
   while(qw_next_item(&r,&it))if(wall_item(&it,moved,&nmoved)) { bad=1; break; }
   if(nmoved>16u)build_walls_moved();
   else for(d=0;d<nmoved;++d)build_wall_moved(moved[d]);
   break;
  case QW_SEC_REMOVES: while(qw_next_item(&r,&it))if(remove_item(it.index)) { bad=1; break; } break;
  case QW_SEC_SPRITES: while(qw_next_item(&r,&it))if(sprite_item(&it)) { bad=1; break; } break;
  case QW_SEC_RECORDS: {
   uint32_t f=r.h.flags;
   if(f&QW_FF_GLOBAL) {
    (void)qw_get_record(&r,m->global,c->layout.global_bytes,!(f&(QW_FF_MOVE|QW_FF_HUD)));
    game_net_set_global_record(m->global);
   }
   if(f&QW_FF_MOVE)(void)qw_get_record(&r,m->move,c->layout.move_bytes,!(f&QW_FF_HUD));
   if(f&QW_FF_HUD) { (void)qw_get_record(&r,m->hud,c->layout.hud_bytes,1); game_net_set_hud_record(c->slot,m->hud); }
   break;
  }
  case QW_SEC_EVENTS:
   /* applied after the reliable section (9.3 step 6): read again from here */
   evr=r; events=1;
   while(qw_next_event(&r,&ev)) { }
   break;
  case QW_SEC_RELIABLE:
   while(qw_next_reliable(&r,&rel)) {
    if(!c->rel_init) { c->rel_init=1; c->rel_next=rel.seq; }
    if((int32_t)(rel.seq-c->rel_next)!=0)continue;   /* applied already (or not yet reachable) */
    reliable(&rel); ++c->rel_next; ++c->st.reliable_applied; rel_bytes+=rel.bytes;
   }
   break;
  default: break;
  }
  if(r.br.bad)bad=1;
 }
 if(events)while(qw_next_event(&evr,&ev))event(&ev);
 if(bad || r.br.bad) {
  /* not acknowledged: the server sends its fields again */
  log_printf("qw-client: malformed frame %lu\n",(unsigned long)frame);
  return;
 }
 /* applied: acknowledge it (4.1) */
 if(c->have_frame) {
  d=(uint16_t)(frame-c->newest);
  c->st.frames_lost+=d-1u;
  c->ack_bits=d>32u ? 0u : (d==32u ? 1u<<31 : (c->ack_bits<<d | 1u<<(d-1u)));
  /* loss seen (a frame missing, or a usercmd of ours substituted): the
   * wide usercmd redundancy for the next B64_QW_LOSS_HOLD ticks (3.3) */
  if(d>1u)c->loss_hold=B64_QW_LOSS_HOLD;
 }
 if(r.h.substituted)c->loss_hold=B64_QW_LOSS_HOLD;
 c->newest=frame; c->have_frame=1; c->t_frame=sys_time_us(); c->since_frame=0;
 ++c->st.frames_applied;
 if(bytes>c->st.bytes_down_max)c->st.bytes_down_max=bytes;
 if(rel_bytes>c->st.reliable_peak)c->st.reliable_peak=rel_bytes;
 if(r.h.rel_up_ack==1u)c->name_acked=1;
 c->slack=r.h.slack;
 if(c->cmds_on) {
  /* the round trip (3.3): the newest usercmd the server got, tick + slack,
   * was made when the server's tick was estimated at its est */
  uint32_t n=r.h.tick+(uint32_t)c->slack; const qwc_ring_t *e=&m->ring[n%QWC_RING];
  if(c->slack>-32 && c->slack<31 && e->valid && e->tick==n) {
   int32_t rt=(int32_t)(r.h.tick-e->est);
   c->rtt=(uint32_t)(rt<0 ? 0 : rt<B64_QW_CMD_AHEAD_MAX ? rt : B64_QW_CMD_AHEAD_MAX);
  }
  if(c->slack<c->st.slack_min)c->st.slack_min=c->slack;
  if(c->slack>c->st.slack_max)c->st.slack_max=c->slack;
 }
 jitter(r.h.tick,c->t_frame);
 own_switch(game_net_player_sprite(c->slot));
 if(r.h.flags&QW_FF_HASH) {
  uint32_t hash=qw_world_hash(m->pool,m->present,m->keys,c->excl,m->own,m->own>=0 ? &m->shadow : NULL);
  int ok=hash==r.h.hash;
  ++c->st.hash_checks;
  if(!ok) { ++c->st.hash_mismatches; ++c->st.refreshes; c->refresh=4; }
  log_printf("qw-hash: frame=%lu tick=%lu ok=%d\n",(unsigned long)frame,(unsigned long)r.h.tick,ok);
  log_flush();
 }
 if(c->fault_world>=0 && c->ticks>=(uint32_t)c->fault_world) {
  int32_t i;
  for(i=0;i<m->pool;++i)if(i!=m->own && bit(m->present,i)) { sprite[i].x+=1; break; }
  log_printf("qw-client: fault world tick=%lu sprite=%ld\n",(unsigned long)c->ticks,(long)i);
  c->fault_world=-1;
 }
 if(b64_qw_call.state!=B64_QW_PLAYING)qwc_set_state(B64_QW_PLAYING);
 t1=sys_time_us();
 if(t1-t0>c->st.us_apply)c->st.us_apply=t1-t0;
 c->us_sum[1]+=t1-t0; ++c->us_n[1];
 reconcile(&r.h);
 t0=sys_time_us();
 if(t0-t1>c->st.us_reconcile)c->st.us_reconcile=t0-t1;
 c->us_sum[2]+=t0-t1; ++c->us_n[2];
 if(c->mapchange==1) {
  /* 8.2: the new map from step 2 of 8.1, the slot kept */
  uint8_t mapname[16];
  c->mapchange=2;
  memcpy(mapname,c->info.map,16);
  memcpy(b64_qw_call.map,mapname,sizeof(b64_qw_call.map));
  b64_qw_call.map[15]=0; b64_qw_call.load=1;
  c->mapped=0; c->ready=0; c->cmds_on=0; c->have_frame=0;
  c->t_info=sys_time_us();   /* the rejoin's time runs from here (qw-join us=) */
  qwc_set_state(B64_QW_LOADING_MAP);
  { uint8_t b=B64_QW_LOADING; qwc_send(&b,1); }
  c->t_loading=sys_time_us();
 }
}

/* ---- drawing (6.4, 7) ---- */
void qwc_view(game_view_t *v)
{
 const qwc_t *c=qwc;
 if(!c->m || c->m->own<0)return;
 v->x+=c->off[0]; v->y+=c->off[1]; v->z+=c->off[2];
}
/* Samples a and b around the render time: 1 with f (16.16) between them. */
static int32_t when(uint32_t tick)
{ return (int32_t)(((int32_t)(tick-qwc->tr_tick))*65536)-(int32_t)qwc->tr_frac; }
static uint32_t pick(const uint32_t *ticks, uint32_t stride, uint32_t n, int32_t *f)
{
 uint32_t k;
 *f=0;
 if(when(*(const uint32_t *)((const uint8_t *)ticks+(n-1u)*stride))<=0)return n-1u;
 if(when(*ticks)>=0)return 0;
 for(k=0;k+1u<n;++k) {
  int32_t a=when(*(const uint32_t *)((const uint8_t *)ticks+k*stride));
  int32_t b=when(*(const uint32_t *)((const uint8_t *)ticks+(k+1u)*stride));
  if(a<=0 && b>0) { *f=(int32_t)(((int64_t)-a<<16)/(b-a)); return k; }
 }
 return n-1u;
}
static int32_t mix(int32_t a, int32_t b, int32_t f) { return a+(int32_t)(((int64_t)(b-a)*f)>>16); }
static int excluded(int32_t s)
{
 const qwc_map_t *m=qwc->m; int32_t os,w,end;
 if(m->own<0 || s<0)return 0;
 os=sprite[m->own].sectnum;
 if(os<0 || os>=numsectors)return 0;
 if(s==os)return 1;
 for(w=sector[os].wallptr,end=w+sector[os].wallnum;w<end;++w)if(wall[w].nextsector==s)return 1;
 return 0;
}
void qwc_present_begin(int32_t frac_q16)
{
 qwc_t *c=qwc; qwc_map_t *m=c->m; uint32_t k,t0=sys_time_us(),j; int32_t f,est;
 if(!m || !c->have_frame)return;
 est=(int32_t)(c->frame_tick+c->since_frame)-c->delay;
 c->tr_tick=(uint32_t)est; c->tr_frac=(uint32_t)frac_q16&0xffffu; c->frac=frac_q16;
 for(k=0;k<QWC_SEC;++k) {
  qwc_cent_t *e=&m->sec[k]; sectortype *s;
  e->drawn=0;
  if(e->index<0 || e->n<2 || excluded(e->index))continue;
  j=pick(&e->s[0].tick,sizeof(e->s[0]),e->n,&f); s=&sector[e->index];
  if(j+1u<e->n && f) {
   s->ceilingz=mix(e->s[j].cz,e->s[j+1].cz,f); s->floorz=mix(e->s[j].fz,e->s[j+1].fz,f);
   s->ceilingheinum=(int16_t)mix(e->s[j].ch,e->s[j+1].ch,f); s->floorheinum=(int16_t)mix(e->s[j].fh,e->s[j+1].fh,f);
  } else { s->ceilingz=e->s[j].cz; s->floorz=e->s[j].fz; s->ceilingheinum=e->s[j].ch; s->floorheinum=e->s[j].fh; }
  e->drawn=1;
 }
 for(k=0;k<QWC_WALL;++k) {
  qwc_went_t *e=&m->wall[k]; walltype *w;
  e->drawn=0;
  if(e->index<0 || e->n<2 || excluded(qw_wall_sector(&m->boxes,e->index)) || excluded(wall[e->index].nextsector))continue;
  j=pick(&e->s[0].tick,sizeof(e->s[0]),e->n,&f); w=&wall[e->index];
  if(j+1u<e->n && f) { w->x=mix(e->s[j].x,e->s[j+1].x,f); w->y=mix(e->s[j].y,e->s[j+1].y,f); }
  else { w->x=e->s[j].x; w->y=e->s[j].y; }
  build_wall_moved(e->index);
  e->drawn=1;
 }
 t0=sys_time_us()-t0;
 if(t0>c->st.us_interp)c->st.us_interp=t0;
 c->us_sum[3]+=t0; ++c->us_n[3];
}
void qwc_present_end(void)
{
 qwc_map_t *m=qwc->m; uint32_t k;
 if(!m)return;
 for(k=0;k<QWC_SEC;++k) {
  qwc_cent_t *e=&m->sec[k]; sectortype *s;
  if(!e->drawn)continue;
  s=&sector[e->index]; e->drawn=0;
  s->ceilingz=e->s[e->n-1].cz; s->floorz=e->s[e->n-1].fz; s->ceilingheinum=e->s[e->n-1].ch; s->floorheinum=e->s[e->n-1].fh;
 }
 for(k=0;k<QWC_WALL;++k) {
  qwc_went_t *e=&m->wall[k];
  if(!e->drawn)continue;
  e->drawn=0;
  wall[e->index].x=e->s[e->n-1].x; wall[e->index].y=e->s[e->n-1].y;
  build_wall_moved(e->index);
 }
}
void qwc_view_sprites(spritetype *t, int32_t count)
{
 qwc_t *c=qwc; qwc_map_t *m=c->m; int32_t k,f;
 if(!m || !c->have_frame)return;
 for(k=0;k<count;++k) {
  int32_t o=t[k].owner;
  if(o<0 || o>=m->pool)continue;
  if(o==m->own) {
   /* The local body where the camera is made (game_view of the same
    * prediction, plus the same offset): a body drawn between the last two
    * predicted ticks sat in front of the camera when the player moved
    * backwards or sideways (QwFront's dm4 frames). */
   t[k].x=sprite[o].x+c->off[0]; t[k].y=sprite[o].y+c->off[1]; t[k].z=sprite[o].z+c->off[2];
   continue;
  }
  if(m->sprmap[o]!=QWC_NOSAMPLE) {
   const qwc_sent_t *e=&m->spr[m->sprmap[o]]; uint32_t j;
   if(e->n<2)continue;
   j=pick(&e->s[0].tick,sizeof(e->s[0]),e->n,&f);
   if(j+1u<e->n && f) {
    const qwc_ssamp_t *a=&e->s[j],*b=&e->s[j+1];
    t[k].x=mix(a->x,b->x,f); t[k].y=mix(a->y,b->y,f); t[k].z=mix(a->z,b->z,f);
    if((uint16_t)a->ang<2048u && (uint16_t)b->ang<2048u)
     t[k].ang=(int16_t)((a->ang+mix(0,((b->ang-a->ang+1024)&2047)-1024,f))&2047);
   } else { t[k].x=e->s[j].x; t[k].y=e->s[j].y; t[k].z=e->s[j].z; t[k].ang=e->s[j].ang; }
  }
 }
}
