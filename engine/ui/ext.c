/* SPDX-License-Identifier: MIT */
/* The front end's version 2 helpers (docs/formats/n64-ui.md 6), resident:
 * the extension tables' check, menu looks, sounds, animated pictures, the
 * end screen's figure and the lines' texts, read from the cooked UI
 * section. They live outside code unit `front` so that it keeps its four
 * pages: a map start keeps the frames of `front` and `save` free for the
 * pause (a Twin Dragon map keeps 25 of 32). Nothing here calls into a code
 * unit. Compiled out of builds without B64_UI_EXT (Blood's). */
#include "b64/ui.h"
#include "b64/eng.h"
#include "b64/snd.h"
#include "b64/build.h"
#include "b64/tiles.h"
#include "engine/ui/front.h"
#include "engine/test/play.h"
#if B64_UI_EXT
/* the section's check and preload, resident with the version 2 features */
#include "engine/ui/check.h"
#define HEADER 32u
#define HEADER_EXT 64u
static uint32_t be16(const uint8_t *p) { return (uint32_t)p[0]<<8|p[1]; }
static const uint8_t *section(void) { return b64_ui.section; }
/* Record sizes of the extension tables (FX_*). */
static const uint8_t ext_size[FX_COUNT] = { 20, 12, 8, 12, 8, 4 };
const uint8_t *front_ext(unsigned table,uint32_t *count)
{
 const uint8_t *s=section();
 if(be16(s+4)!=2u) { *count=0; return NULL; }
 *count=be16(s+HEADER+4u*table+2u);
 return s+be16(s+HEADER+4u*table);
}
/* A text of a version 2 table at section offset o: NUL-terminated, at most
 * 40 characters; FRONT_NONE is no text. */
static int text_ok(uint32_t o,uint32_t bytes)
{
 uint32_t start=o;
 if(o==FRONT_NONE)return 1;
 while(o<bytes && section()[o])++o;
 return o<bytes && o-start<=40u;
}
uint32_t front_ext_check(uint32_t bytes)
{
 const uint8_t *s=section(),*r;
 uint32_t t,i,n,pictures=be16(s+14),styles=be16(s+18),strings=be16(s+26),sounds,frames;
 if(bytes<HEADER_EXT)return 11;
 for(t=0;t<FX_COUNT;++t) {
  uint32_t off=be16(s+HEADER+4u*t),count=be16(s+HEADER+4u*t+2u);
  if(count && (off<HEADER_EXT || off+ext_size[t]*count>bytes))return 11;
 }
 (void)front_ext(FX_SOUNDS,&sounds); (void)front_ext(FX_FRAMES,&frames);
 for(r=front_ext(FX_NAMES,&n),i=0;i<n;++i,r+=12)if(!text_ok(be16(r+2),bytes) || !text_ok(be16(r+4),bytes))return 12;
 for(r=front_ext(FX_SOUNDS,&n),i=0;i<n;++i,r+=8)if(!text_ok(be16(r),bytes))return 12;
 for(r=front_ext(FX_MENUS,&n),i=0;i<n;++i,r+=20)
  if((int8_t)r[0]>=(int32_t)pictures || (int8_t)r[1]>=(int32_t)pictures || r[3]>=styles || r[4]>=styles ||
     r[5]>=styles || r[6]>=styles)return 13;
 for(r=front_ext(FX_LINES,&n),i=0;i<n;++i,r+=12)
  if(r[1]>=styles || r[3]>6u || (be16(r+8)!=FRONT_NONE && be16(r+8)>=strings))return 13;
 for(r=front_ext(FX_SEQUENCES,&n),i=0;i<n;++i,r+=8)
  if(!r[2] || be16(r)+r[2]>frames || (r[4]!=255u && r[4]>=sounds))return 14;
 return 0;
}
/* A version 2 layout number, -1 when the section has none. */
static int32_t layout(unsigned id)
{ const uint8_t *s=section(); return id<be16(s+22) ? (int16_t)be16(s+be16(s+20)+2u*id) : -1; }
int front_has_picture(unsigned id)
{ const uint8_t *s=section(); return id<be16(s+14) && (int16_t)be16(s+be16(s+12)+16u*id)>=0; }
uint32_t front_preload_frames(void)
{
 uint32_t n,i,refused=0; const uint8_t *f=front_ext(FX_FRAMES,&n);
 for(i=0;i<n;++i)if(!b64_tile_preload((int32_t)be16(f+4u*i)))++refused;
 return refused;
}
unsigned front_line_count(unsigned screen)
{
 uint32_t n,i; const uint8_t *r=front_ext(FX_LINES,&n); unsigned k=0;
 for(i=0;i<n;++i)k+=r[12u*i]==screen;
 return k;
}
int front_listed(unsigned e)
{
 uint32_t n,i; const uint8_t *r=front_ext(FX_NAMES,&n);
 if((b64_ui.absent>>e)&1u)return 0;
 for(i=0;i<n;++i,r+=12)if(r[0]==FRONT_NAME_MATCH_ONLY && e>=r[1])return 0;
 return 1;
}
static const char *string(unsigned id) { const uint8_t *s=section(); return (const char *)s+be16(s+be16(s+24)+2u*id); }
void front_look_apply(unsigned id,front_look_t *l)
{
 uint32_t n; const uint8_t *r=front_ext(FX_MENUS,&n);
 if(id>=n)return;
 r+=20u*id;
 l->header=(int8_t)r[0]; l->cursor=(int8_t)r[1]; l->flags=r[2]; l->item=r[3]; l->select=r[4]; l->off=r[5]; l->sub=r[6];
 l->sub_dy=(int16_t)be16(r+16);
 if(l->flags&FRONT_MF_PLACED) {
  l->x=(int16_t)be16(r+8); l->y=(int16_t)be16(r+10); l->step=(int16_t)be16(r+12); l->value_x=(int16_t)be16(r+14);
 }
}
/* ---- animated pictures (picture flag 1: the tile's picanm by the UI clock) ---- */
int32_t front_frame_count(const uint8_t *p,int32_t tile)
{ return (p[9]&1u) && tile<numtiles ? 1+picanm[tile].num : 1; }
int32_t front_frame_of(const uint8_t *p,int32_t tile)
{
 int32_t n=front_frame_count(p,tile)-1,k;
 if(n<=0)return tile;
 k=b64_ui.clock>>(picanm[tile].sf&PICANM_ANIMSPEED_MASK);
 switch(picanm[tile].sf&PICANM_ANIMTYPE_MASK) {
 case PICANM_ANIMTYPE_OSC: k%=2*n; return tile+(k<n ? k : 2*n-k);
 case PICANM_ANIMTYPE_FWD: return tile+k%(n+1);
 case PICANM_ANIMTYPE_BACK: return tile-k%(n+1);
 default: return tile;
 }
}
/* ---- sounds (n64-ui.md 6.4): handles kept in the front's state bytes ---- */
static int32_t get32(unsigned at)
{ const uint8_t *p=b64_ui.menu+at; return (int32_t)((uint32_t)p[0]<<24|(uint32_t)p[1]<<16|(uint32_t)p[2]<<8|p[3]); }
static void put32(unsigned at,int32_t v)
{ uint8_t *p=b64_ui.menu+at; p[0]=(uint8_t)((uint32_t)v>>24); p[1]=(uint8_t)((uint32_t)v>>16); p[2]=(uint8_t)((uint32_t)v>>8); p[3]=(uint8_t)v; }
static uint32_t rnd(void)
{ uint32_t s=(uint32_t)get32(FRONT_M_RNG)*1103515245u+12345u; put32(FRONT_M_RNG,(int32_t)s); return s>>16; }
void front_sounds_reset(void)
{
 unsigned k;
 for(k=0;k<FRONT_SL_COUNT;++k)put32(FRONT_M_SND+4u*k,-1);
 b64_ui.menu[FRONT_M_WAIT]=0; b64_ui.menu[FRONT_M_MOVE]=0;
}
int front_slot_playing(unsigned slot) { return eng_snd_voice_playing(get32(FRONT_M_SND+4u*slot))!=0; }
/* Sound `id` as a listener sound (sw-audio.md 3.1: both channels at the
 * record's level, its priority) at a pitch drawn from its range in cents,
 * 2^(c/1200) to the second order; the play's handle, or -1. */
int32_t front_sound(unsigned id,unsigned slot)
{
 uint32_t n; const uint8_t *r=front_ext(FX_SOUNDS,&n); int32_t h=get32(FRONT_M_SND+4u*slot),sample,lo,hi,c,x;
 if(id>=n || be16(r+8u*id)==FRONT_NONE || (h>=0 && eng_snd_voice_playing(h)))return -1;
 r+=8u*id;
 if((sample=eng_snd_sample((const char *)section()+be16(r)))<0)return -1;
 lo=(int16_t)be16(r+2); hi=(int16_t)be16(r+4);
 c=lo+(int32_t)(rnd()%(uint32_t)(hi-lo+1)); x=c*37856/1000;
 h=eng_snd_voice_play(sample,r[6],r[6],65536+x+x*x/131072,r[7],0);
 put32(FRONT_M_SND+4u*slot,h);
 eng_log("front: sound %u %s cents=%ld handle=%ld\n",id,(const char *)section()+be16(r),(long)c,(long)h);
 return h;
}
/* ---- the end screen's figure (n64-ui.md 6.6) ---- */
/* Sequence s: its record (NULL when none) and length in clock units. */
static const uint8_t *sequence(int32_t s,int32_t *units)
{
 uint32_t n,k; const uint8_t *r=front_ext(FX_SEQUENCES,&n),*f;
 if(s<0 || (uint32_t)s>=n)return NULL;
 r+=8u*(uint32_t)s; f=front_ext(FX_FRAMES,&k)+4u*be16(r);
 for(*units=0,k=0;k<r[2];++k)*units+=(int32_t)be16(f+4u*k+2u);
 return r;
}
/* Its frame at time t (the last after its end). */
static unsigned frame_at(const uint8_t *r,int32_t t)
{
 uint32_t n; const uint8_t *f=front_ext(FX_FRAMES,&n)+4u*be16(r); unsigned k;
 for(k=0;k+1u<r[2] && t>=(int32_t)be16(f+4u*k+2u);++k)t-=(int32_t)be16(f+4u*k+2u);
 return k;
}
int front_figure_start(void)
{
 int32_t moves=layout(LX_FIGURE_MOVE_COUNT),units;
 if(moves<=0 || !sequence(layout(LX_FIGURE_MOVES),&units))return 0;
 b64_ui.menu[FRONT_M_MOVE]=(uint8_t)(1u+rnd()%(uint32_t)moves); put32(FRONT_M_MOVE_T,b64_ui.clock);
 b64_ui.menu[FRONT_M_CUED]=0;
 return 1;
}
int front_figure_step(void)
{
 int32_t units,t=b64_ui.clock-get32(FRONT_M_MOVE_T);
 const uint8_t *r=sequence(layout(LX_FIGURE_MOVES)+b64_ui.menu[FRONT_M_MOVE]-1,&units);
 if(!r || t>=units) { b64_ui.menu[FRONT_M_MOVE]=0; return 1; }
 if(r[3]!=255u && !b64_ui.menu[FRONT_M_CUED] && frame_at(r,t)>=r[3]) {
  b64_ui.menu[FRONT_M_CUED]=1; (void)front_sound(r[4],FRONT_SL_CUE);
 }
 return 0;
}
int32_t front_figure_tile(void)
{
 int32_t units=0,t; const uint8_t *r; unsigned m=b64_ui.menu[FRONT_M_MOVE]; uint32_t n;
 if(m) { r=sequence(layout(LX_FIGURE_MOVES)+(int32_t)m-1,&units); t=b64_ui.clock-get32(FRONT_M_MOVE_T); }
 else { r=sequence(layout(LX_FIGURE_IDLE),&units); t=units>0 ? b64_ui.clock%units : 0; }
 return r ? (int32_t)be16(front_ext(FX_FRAMES,&n)+4u*(be16(r)+frame_at(r,t))) : -1;
}
/* ---- the lines' texts (n64-ui.md 6.5) ---- */
static char *copy(char *p,const char *s) { while(*s)*p++=*s++; *p=0; return p; }
static char *number(char *p,uint32_t v,unsigned digits)
{
 char tmp[10]; unsigned n=0;
 do { tmp[n++]=(char)('0'+v%10u); v/=10u; } while(v || n<digits);
 while(n)*p++=tmp[--n];
 *p=0; return p;
}
/* "m : ss" (TIME_SEP between), the minutes padded to two characters. */
static char *clock_text(char *p,uint32_t seconds)
{
 if(seconds<600u)*p++=' ';
 p=number(p,seconds/60u,1); p=copy(p,string(SS_TIME_SEP)); return number(p,seconds%60u,2);
}
static char *fraction(char *p,int32_t a,int32_t b)
{ p=copy(number(p,a<0 ? 0u : (uint32_t)a,1),string(S_OF)); return number(p,b<0 ? 0u : (uint32_t)b,1); }
enum { FIELD_NONE, FIELD_LEVEL, FIELD_TIME, FIELD_BEST, FIELD_PAR, FIELD_SECRETS, FIELD_KILLS };
const uint8_t *front_line(uint32_t i,unsigned screen,char *text)
{
 uint32_t n; const uint8_t *r=front_ext(FX_LINES,&n); int32_t best,par; char *p=text;
 if(i>=n || (r+=12u*i)[0]!=screen)return NULL;
 if(be16(r+8)!=FRONT_NONE)p=copy(p,string(be16(r+8)));
 switch(r[3]) {
 case FIELD_LEVEL: copy(p,b64_ui.level_title); break;
 case FIELD_TIME: clock_text(p,b64_ui.level_ticks<0 ? 0u : (uint32_t)b64_ui.level_ticks/30u); break;
 case FIELD_BEST: case FIELD_PAR:
  (void)b64_ui_name(FRONT_NAME_LEVEL,0,b64_play_map(),&best,&par);
  if(r[3]==FIELD_BEST)par=best;
  if(par<0)return NULL;   /* a level without that time: the line is left out */
  clock_text(p,(uint32_t)par); break;
 case FIELD_SECRETS: fraction(p,b64_ui.secrets,b64_ui.secrets_total); break;
 case FIELD_KILLS: fraction(p,b64_ui.kills,b64_ui.kills_total); break;
 default: *p=0; break;
 }
 return r;
}
#else
typedef int ext_unused;   /* ISO C: no empty translation unit */
#endif
