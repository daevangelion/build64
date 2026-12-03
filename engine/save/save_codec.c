/* SPDX-License-Identifier: MIT */
/* The save codec (docs/formats/n64-save.md section 3), code unit `save`:
 * LZ77 with an adaptive binary range coder, over the image's difference
 * stream (the game's save stream XOR its map-start stream: long runs of
 * zeros, short changed stretches, records of a few dozen bytes).
 * Tokens, each after an `is_match` bit (context: the last token's kind and
 * the position mod 4):
 *   literal    8 bits through a bit tree; context: position mod 4 and
 *              whether the previous byte is 0
 *   zero run   `is_zero` 1, length - 2 (Elias gamma, adaptive)
 *   repeat     `is_zero` 0, `is_rep` 1: a copy at the last copy distance,
 *              length - 2
 *   copy       `is_zero` 0, `is_rep` 0: length - 3, distance - 1 (gamma)
 * then an end token: a copy with distance 0. The coder keeps a 33-bit low
 * and a 32-bit range, 11-bit probabilities adapting by 1/32, and emits
 * bytes with carry propagation; the decoder reads 5 bytes to start. The
 * encoder is greedy (zero run, repeat, else the longest of up to CHAIN
 * earlier positions with the same 3-byte hash in `work`). Integer only; no
 * state outside the arguments and the stack. */
#include <string.h>
#include "engine/save/call.h"
#define HASH_BITS 12u
#define HASH_SIZE (1u<<HASH_BITS)
#define RING (1u<<13)
#define CHAIN 24u
#define MAX_LEN (1u<<24)
#define PROB_BITS 11u
#define PROB_ONE (1u<<PROB_BITS)
#define MOVE 5u
#define TOP (1u<<24)
#define GAMMA 25u          /* gamma prefix bits */
#define GAMMA_HI 4u        /* mantissa bits coded with probabilities, the rest direct */
enum { K_LIT, K_ZERO, K_REP, K_COPY };
typedef uint16_t prob_t;
typedef struct { prob_t pre[GAMMA], man[GAMMA][1u<<GAMMA_HI]; } gamma_t;
typedef struct {
 prob_t is_match[4][4], is_zero[4], is_rep[4];
 prob_t lit[8][256];
 gamma_t zero_len, rep_len, copy_len, dist;
} model_t;
static void model_init(model_t *m)
{
 prob_t *p=(prob_t *)(void *)m; uint32_t i,n=sizeof(*m)/sizeof(prob_t);
 for(i=0;i<n;++i)p[i]=(prob_t)(PROB_ONE/2u);
}
/* ---- encoder ---- */
typedef struct { uint64_t low; uint32_t range, cache_size, at, capacity; uint8_t cache; uint8_t *dst; int full; } enc_t;
static void shift_low(enc_t *e)
{
 if((uint32_t)e->low<0xff000000u || (e->low>>32)) {
  uint8_t carry=(uint8_t)(e->low>>32),b=e->cache;
  do {
   if(e->at>=e->capacity)e->full=1; else e->dst[e->at++]=(uint8_t)(b+carry);
   b=0xff;
  } while(--e->cache_size);
  e->cache=(uint8_t)(e->low>>24);
 }
 ++e->cache_size;
 e->low=(e->low&0x00ffffffu)<<8;
}
static void enc_bit(enc_t *e,prob_t *p,uint32_t bit)
{
 uint32_t bound=(e->range>>PROB_BITS)*(*p);
 if(!bit) { e->range=bound; *p=(prob_t)(*p+((PROB_ONE-*p)>>MOVE)); }
 else { e->low+=bound; e->range-=bound; *p=(prob_t)(*p-(*p>>MOVE)); }
 while(e->range<TOP) { e->range<<=8; shift_low(e); }
}
static void enc_direct(enc_t *e,uint32_t bit)
{
 e->range>>=1;
 if(bit)e->low+=e->range;
 while(e->range<TOP) { e->range<<=8; shift_low(e); }
}
/* v >= 0: k = bits of v + 1 after the leading one, as k ones and a zero,
 * then the k bits below the leading one, high first. */
static void enc_gamma(enc_t *e,gamma_t *g,uint32_t v)
{
 uint32_t x=v+1u,k=0,i,ctx=1;
 while((x>>k)>1u)++k;
 for(i=0;i<k;++i)enc_bit(e,&g->pre[i],1);
 if(k<GAMMA)enc_bit(e,&g->pre[k],0);
 for(i=k;i-- >0;) {
  uint32_t bit=(x>>i)&1u;
  if(k-1u-i<GAMMA_HI) { enc_bit(e,&g->man[k][ctx],bit); ctx=(ctx<<1)|bit; }
  else enc_direct(e,bit);
 }
}
static void enc_literal(enc_t *e,model_t *m,uint32_t ctx,uint32_t byte)
{
 uint32_t i,node=1;
 for(i=8;i-- >0;) { uint32_t bit=(byte>>i)&1u; enc_bit(e,&m->lit[ctx][node],bit); node=(node<<1)|bit; }
}
static uint32_t hash3(const uint8_t *p)
{ return (((uint32_t)p[0]<<16|(uint32_t)p[1]<<8|p[2])*2654435761u)>>(32u-HASH_BITS); }
static void remember(const uint8_t *src,uint32_t i,uint32_t *head,uint16_t *link)
{
 uint32_t h=hash3(src+i),prev=head[h];
 link[i&(RING-1u)]=(uint16_t)(prev && i-(prev-1u)<RING ? i-(prev-1u) : 0u);
 head[h]=i+1u;
}
int32_t codec_encode(const uint8_t *src,uint32_t bytes,uint8_t *dst,uint32_t capacity,uint8_t *work)
{
 uint32_t *head=(uint32_t *)(void *)work; uint16_t *link=(uint16_t *)(void *)(work+HASH_SIZE*4u);
 model_t m; enc_t e; uint32_t i=0,last=K_LIT,rep=0,k;
 memset(work,0,HASH_SIZE*4u+RING*2u);
 model_init(&m);
 memset(&e,0,sizeof(e)); e.range=0xffffffffu; e.cache_size=1; e.dst=dst; e.capacity=capacity;
 while(i<bytes) {
  uint32_t left=bytes-i,max=left<MAX_LEN ? left : MAX_LEN,zeros=0,rlen=0,best=0,dist=0,kind;
  while(zeros<max && !src[i+zeros])++zeros;
  if(rep && rep<=i)while(rlen<max && src[i+rlen]==src[i+rlen-rep])++rlen;
  if(zeros<2u && left>=3u) {
   uint32_t cand=head[hash3(src+i)],steps=0;
   while(cand && steps++<CHAIN) {
    uint32_t p=cand-1u,len=0; uint16_t back;
    if(i-p>=RING)break;
    while(len<max && src[p+len]==src[i+len])++len;
    if(len>best) { best=len; dist=i-p; if(len==max)break; }
    back=link[p&(RING-1u)]; if(!back)break; cand=p-back+1u;
   }
  }
  if(zeros>=2u && zeros>=rlen)kind=K_ZERO;
  else if(rlen>=2u && rlen+1u>=best)kind=K_REP;
  else if(best>=3u)kind=K_COPY;
  else kind=K_LIT;
  enc_bit(&e,&m.is_match[last][i&3u],kind!=K_LIT);
  if(kind==K_LIT) {
   enc_literal(&e,&m,(i&3u)|(i && !src[i-1] ? 4u : 0u),src[i]);
   if(left>=3u)remember(src,i,head,link);
   ++i;
  } else {
   enc_bit(&e,&m.is_zero[last],kind==K_ZERO);
   if(kind==K_ZERO) { enc_gamma(&e,&m.zero_len,zeros-2u); i+=zeros; }
   else {
    uint32_t len=kind==K_REP ? rlen : best;
    enc_bit(&e,&m.is_rep[last],kind==K_REP);
    if(kind==K_REP)enc_gamma(&e,&m.rep_len,len-2u);
    else { enc_gamma(&e,&m.copy_len,len-3u); enc_gamma(&e,&m.dist,dist); rep=dist; }
    for(k=0;k<len && i+k+3u<=bytes;++k)remember(src,i+k,head,link);
    i+=len;
   }
  }
  last=kind;
  if(e.full)return -1;
 }
 /* The end: a copy with distance 0 (gamma of 0 as the distance). */
 enc_bit(&e,&m.is_match[last][i&3u],1); enc_bit(&e,&m.is_zero[last],0); enc_bit(&e,&m.is_rep[last],0);
 enc_gamma(&e,&m.copy_len,0); enc_gamma(&e,&m.dist,0);
 for(k=0;k<5;++k)shift_low(&e);
 return e.full ? -1 : (int32_t)e.at;
}
/* ---- decoder ---- */
typedef struct { const uint8_t *src; uint32_t bytes, at, range, code; int bad; } dec_t;
static uint32_t in_byte(dec_t *d) { if(d->at>=d->bytes) { d->bad=1; return 0; } return d->src[d->at++]; }
static uint32_t dec_bit(dec_t *d,prob_t *p)
{
 uint32_t bound=(d->range>>PROB_BITS)*(*p),bit;
 if(d->code<bound) { d->range=bound; *p=(prob_t)(*p+((PROB_ONE-*p)>>MOVE)); bit=0; }
 else { d->code-=bound; d->range-=bound; *p=(prob_t)(*p-(*p>>MOVE)); bit=1; }
 while(d->range<TOP) { d->range<<=8; d->code=(d->code<<8)|in_byte(d); }
 return bit;
}
static uint32_t dec_direct(dec_t *d)
{
 uint32_t bit;
 d->range>>=1;
 bit=d->code>=d->range;
 if(bit)d->code-=d->range;
 while(d->range<TOP) { d->range<<=8; d->code=(d->code<<8)|in_byte(d); }
 return bit;
}
/* UINT32_MAX for a value past 32 bits (a malformed stream). */
static uint32_t dec_gamma(dec_t *d,gamma_t *g)
{
 uint32_t k=0,i,x=1,ctx=1;
 while(k<GAMMA && dec_bit(d,&g->pre[k]))++k;
 if(k>=GAMMA-1u)return UINT32_MAX;
 for(i=0;i<k;++i) {
  uint32_t bit=i<GAMMA_HI ? dec_bit(d,&g->man[k][ctx]) : dec_direct(d);
  if(i<GAMMA_HI)ctx=(ctx<<1)|bit;
  x=(x<<1)|bit;
 }
 return x-1u;
}
int32_t codec_decode(const uint8_t *src,uint32_t bytes,uint8_t *dst,uint32_t capacity)
{
 model_t m; dec_t d; uint32_t out=0,last=K_LIT,rep=0,k;
 model_init(&m);
 memset(&d,0,sizeof(d)); d.src=src; d.bytes=bytes; d.range=0xffffffffu;
 if(in_byte(&d))return -1;
 for(k=0;k<4;++k)d.code=(d.code<<8)|in_byte(&d);
 for(;;) {
  uint32_t len,kind;
  if(d.bad)return -1;
  if(!dec_bit(&d,&m.is_match[last][out&3u])) {
   uint32_t node=1,ctx=(out&3u)|(out && !dst[out-1] ? 4u : 0u);
   if(out>=capacity)return -1;
   for(k=0;k<8;++k)node=(node<<1)|dec_bit(&d,&m.lit[ctx][node]);
   dst[out++]=(uint8_t)node; last=K_LIT; continue;
  }
  if(dec_bit(&d,&m.is_zero[last])) {
   len=dec_gamma(&d,&m.zero_len);
   if(len==UINT32_MAX || len+2u>capacity-out)return -1;
   memset(dst+out,0,len+2u); out+=len+2u; last=K_ZERO; continue;
  }
  if(dec_bit(&d,&m.is_rep[last])) { len=dec_gamma(&d,&m.rep_len); kind=K_REP; if(len!=UINT32_MAX)len+=2u; }
  else {
   uint32_t dist;
   len=dec_gamma(&d,&m.copy_len); dist=dec_gamma(&d,&m.dist);
   if(len==UINT32_MAX || dist==UINT32_MAX)return -1;
   if(!dist)break;
   len+=3u; rep=dist; kind=K_COPY;
  }
  if(len==UINT32_MAX || !rep || rep>out || len>capacity-out)return -1;
  for(k=0;k<len;++k)dst[out+k]=dst[out+k-rep];
  out+=len; last=kind;
 }
 /* The coder's flush ends exactly where the decoder stops reading. */
 return d.bad || d.at!=bytes ? -1 : (int32_t)out;
}
