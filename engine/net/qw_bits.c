/* SPDX-License-Identifier: MIT */
/* Bit streams of the QW layer (docs/design/net-qw.md 2): least significant
 * bit first; v = 4-bit groups each followed by a continue bit, low group
 * first; zv = zigzag then v; escape = bit 0 + u(w) of the offset from a
 * base, or bit 1 + s(F). Shared by client and server (engine/net/qw.h). */
#include <string.h>
#include "engine/net/qw.h"
void qw_bw_init(qw_bw_t *w, uint8_t *buf, uint32_t bytes)
{ w->p=buf; w->cap=bytes*8u; w->at=0; w->over=0; memset(buf,0,bytes); }
void qw_br_init(qw_br_t *r, const uint8_t *buf, uint32_t bytes)
{ r->p=buf; r->end=bytes*8u; r->at=0; r->bad=0; }
uint32_t qw_bw_bytes(const qw_bw_t *w) { return (w->at+7u)>>3; }
void qw_put(qw_bw_t *w, uint32_t v, unsigned n)
{
 unsigned k;
 if(w->over || w->at+n>w->cap) { w->over=1; return; }
 if(n<32u)v&=(1u<<n)-1u;
 for(k=0;k<n;) {
  uint32_t at=w->at, room=8u-(at&7u), take=n-k<room ? n-k : room;
  w->p[at>>3]|=(uint8_t)((v>>k)<<(at&7u));
  w->at+=take; k+=take;
 }
}
void qw_puts(qw_bw_t *w, int32_t v, unsigned n) { qw_put(w,(uint32_t)v,n); }
void qw_putv(qw_bw_t *w, uint32_t v)
{
 do { qw_put(w,v&15u,4); v>>=4; qw_put(w,v!=0,1); } while(v);
}
static uint32_t zig(int32_t v) { return ((uint32_t)v<<1)^(uint32_t)(v>>31); }
void qw_putzv(qw_bw_t *w, int32_t v) { qw_putv(w,zig(v)); }
void qw_putesc(qw_bw_t *w, int32_t v, int32_t base, unsigned width, unsigned f)
{
 uint32_t d=(uint32_t)v-(uint32_t)base;
 /* Within the box: the offset fits the width (no wrap past int32). */
 if((int64_t)v-(int64_t)base>=0 && (width>=32u || d<(1u<<width))) { qw_put(w,0,1); qw_put(w,d,width); }
 else { qw_put(w,1,1); qw_puts(w,v,f); }
}
uint32_t qw_get(qw_br_t *r, unsigned n)
{
 uint32_t v=0; unsigned k;
 if(r->bad || r->at+n>r->end) { r->bad=1; return 0; }
 for(k=0;k<n;) {
  uint32_t at=r->at, room=8u-(at&7u), take=n-k<room ? n-k : room;
  v|=(uint32_t)((r->p[at>>3]>>(at&7u))&((1u<<take)-1u))<<k;
  r->at+=take; k+=take;
 }
 return v;
}
int32_t qw_gets(qw_br_t *r, unsigned n)
{
 uint32_t v=qw_get(r,n);
 if(n && n<32u && (v>>(n-1u))&1u)v|=~0u<<n;
 return (int32_t)v;
}
uint32_t qw_getv(qw_br_t *r)
{
 uint32_t v=0; unsigned s=0;
 for(;;) {
  uint32_t g=qw_get(r,4);
  if(s<32u)v|=g<<s;
  s+=4u;
  if(!qw_get(r,1) || r->bad)break;
  if(s>=36u) { r->bad=1; break; }
 }
 return v;
}
int32_t qw_getzv(qw_br_t *r) { uint32_t v=qw_getv(r); return (int32_t)(v>>1)^-(int32_t)(v&1u); }
int32_t qw_getesc(qw_br_t *r, int32_t base, unsigned width, unsigned f)
{
 if(!qw_get(r,1))return (int32_t)((uint32_t)base+qw_get(r,width));
 return qw_gets(r,f);
}
unsigned qw_bits_v(uint32_t v) { unsigned n=0; do { n+=5u; v>>=4; } while(v); return n; }
unsigned qw_bits_zv(int32_t v) { return qw_bits_v(zig(v)); }
