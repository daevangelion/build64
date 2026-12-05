/* SPDX-License-Identifier: MIT */
/* The pack's section decoder (engine/res/lz.h, docs/formats/n64-pack.md
 * section 4). A sequence is a token byte (high nibble literal count, low
 * nibble match length - 4; 15 continues in following bytes of 255 until a
 * smaller one), the literals, then, unless the stream ends after the
 * literals, a big-endian 16-bit match distance (1..65535) and the match
 * length's continuation bytes. The sequence is parsed whole before any of
 * its bytes is written, so the in-place rule is checked on the sequence's
 * own end: the last raw byte it writes lies before the first stored byte
 * that is still unread.
 * Fast path, for the common short sequence (both counts below 15, a
 * distance of 8 or more) while the unread input is at least 64 bytes ahead
 * of the output, 32 stored bytes and 64 raw bytes remain: the literals are
 * copied as 16 bytes and the match as 24, in 8-byte words; the bytes
 * written beyond the sequence lie before the unread input and are
 * overwritten by the sequences that follow. */
#include <string.h>
#include "engine/res/lz.h"
static uint32_t be32(const uint8_t *p)
{ return (uint32_t)p[0]<<24 | (uint32_t)p[1]<<16 | (uint32_t)p[2]<<8 | p[3]; }
static void word(uint8_t *d,const uint8_t *s) { uint64_t w; memcpy(&w,s,8); memcpy(d,&w,8); }
/* Forward copy in 8-byte words (unaligned loads and stores), then bytes.
 * Correct when d < s (each word is read before it is written, and the
 * bytes it writes lie before every byte still to be read) or d >= s + 8. */
static void copy(uint8_t *d,const uint8_t *s,uint32_t n)
{
 uint64_t w;
 for(;n>=8u;n-=8u,d+=8,s+=8) { memcpy(&w,s,8); memcpy(d,&w,8); }
 while(n--)*d++=*s++;
}
int b64_lz_begin(b64_lz_t *z,uint8_t *buf,uint32_t room,uint32_t stored,uint32_t raw,uint32_t *crc)
{
 uint32_t at,padded=(stored+15u)&~15u;
 if((room&15u) || stored<=B64_LZ_HEADER || padded<stored || padded>room || raw>room)return B64_LZ_LAYOUT;
 at=room-padded;
 if(memcmp(buf+at,"B64Z",4) || be32(buf+at+4)!=raw || be32(buf+at+8)!=room-((raw+15u)&~15u))return B64_LZ_HEAD;
 *crc=be32(buf+at+12);
 z->buf=buf; z->at=at+B64_LZ_HEADER; z->end=at+stored; z->out=0; z->raw=raw;
 return B64_LZ_OK;
}
int b64_lz_run(b64_lz_t *z,uint32_t until)
{
 uint8_t *buf=z->buf; uint32_t at=z->at,end=z->end,out=z->out,raw=z->raw;
 for(;;) {
  uint32_t token,lit,len,from,distance,b;
  if(out>=until) { z->at=at; z->out=out; return 1; }
  if(end-at>=32u && at-out>=64u && raw-out>=64u) {
   token=buf[at]; lit=token>>4; len=token&15u;
   if(lit<15u && len<15u) {
    const uint8_t *s=buf+at+1; uint8_t *d=buf+out;
    distance=(uint32_t)s[lit]<<8 | s[lit+1];
    if(distance>=8u && distance<=out+lit) {
     word(d,s); word(d+8,s+8);
     d+=lit; word(d,d-distance); word(d+8,d+8-distance); word(d+16,d+16-distance);
     at+=lit+3u; out+=lit+len+4u;
     continue;
    }
   }
  }
  token=buf[at++]; lit=token>>4; len=token&15u;
  if(lit==15u)do {
   if(at>=end)return B64_LZ_SHORT;
   b=buf[at++]; lit+=b;
   if(lit>end-at)return B64_LZ_SHORT;
  } while(b==255u);
  if(lit>end-at)return B64_LZ_SHORT;
  if(lit>raw-out)return B64_LZ_LONG;
  from=at; at+=lit;
  if(at==end) {
   if(len)return B64_LZ_END;
   /* out <= from: the previous sequence ended at or before `from`. */
   copy(buf+out,buf+from,lit); out+=lit;
   break;
  }
  if(end-at<2u)return B64_LZ_SHORT;
  distance=(uint32_t)buf[at]<<8 | buf[at+1]; at+=2;
  len+=4u;
  if(len==19u)do {
   if(at>=end)return B64_LZ_SHORT;
   b=buf[at++]; len+=b;
   if(len>raw-out-lit)return B64_LZ_LONG;
  } while(b==255u);
  if(len>raw-out-lit)return B64_LZ_LONG;
  if(!distance || distance>out+lit)return B64_LZ_OFFSET;
  if(out+lit+len>at)return B64_LZ_OVERRUN;
  if(at>=end)return B64_LZ_SHORT;  /* a stream ends with literals */
  copy(buf+out,buf+from,lit); out+=lit;
  if(distance>=8u)copy(buf+out,buf+out-distance,len);
  else { uint8_t *d=buf+out; const uint8_t *s=d-distance; uint32_t n=len; while(n--)*d++=*s++; }
  out+=len;
 }
 if(out!=raw)return B64_LZ_SIZE;
 z->at=at; z->out=out;
 return B64_LZ_OK;
}
int b64_lz_decode(uint8_t *buf,uint32_t room,uint32_t stored,uint32_t raw,uint32_t *crc)
{
 b64_lz_t z; int rc=b64_lz_begin(&z,buf,room,stored,raw,crc);
 return rc ? rc : b64_lz_run(&z,UINT32_MAX);
}
