/* SPDX-License-Identifier: MIT */
#ifndef B64_UI_CHECK_H
#define B64_UI_CHECK_H
/* front_check and front_preload (engine/ui/front.h), defined by the one
 * file that includes this: code unit `front` (engine/ui/front_text.c) in a
 * build without B64_UI_EXT, else the resident engine/ui/ext.c, so that the
 * version 2 features leave `front` within its four pages (a map start
 * keeps the frames of `front` and `save` free for the pause). */
#include "b64/ui.h"
#include "b64/tiles.h"
#include "engine/core/sys.h"
#include "engine/ui/front.h"
#define UIC_VERSION 1u
#define UIC_VERSION_EXT 2u
#define UIC_HEADER 32u
#define UIC_FONT 104u
#define UIC_GLYPHS 96u
#define UIC_PICTURE 16u
#define UIC_STYLE 8u
static uint32_t uic_be16(const uint8_t *p) { return (uint32_t)p[0]<<8|p[1]; }
static const uint8_t *uic_at(uint32_t field) { return b64_ui.section+uic_be16(b64_ui.section+field); }
static const uint8_t *uic_font(unsigned f) { return uic_at(8)+UIC_FONT*f; }
static const uint8_t *uic_style(unsigned s) { return uic_at(16)+UIC_STYLE*s; }
/* Per header table (fonts, pictures, styles, layout, strings): entry size
 * and the entries the unit's ids need. */
static const uint16_t uic_tables[10] = { UIC_FONT, 1, UIC_PICTURE, PIC_COUNT, UIC_STYLE, ST_COUNT, 2, L_COUNT, 2, S_COUNT };
/* The failed check's number is in the message (docs/formats/n64-ui.md 2). */
void front_check(void)
{
 const uint8_t *s=b64_ui.section; uint32_t bytes=0,i,fonts=0,why=0,longest=31u;
 if(!s || b64_ui.section_bytes<UIC_HEADER || uic_be16(s)!=0x4236u || uic_be16(s+2)!=0x3455u)why=1;
 else if((uic_be16(s+4)!=UIC_VERSION && (!B64_UI_EXT || uic_be16(s+4)!=UIC_VERSION_EXT)) ||
         (bytes=uic_be16(s+6))>b64_ui.section_bytes)why=2;
 if(!why && uic_be16(s+4)==UIC_VERSION_EXT)longest=40u;
 for(i=0;!why && i<5u;++i) {
  uint32_t off=uic_be16(s+8+4*i),count=uic_be16(s+10+4*i);
  if(count<uic_tables[2*i+1] || off<UIC_HEADER || off+uic_tables[2*i]*count>bytes)why=3+i;
 }
 if(!why)fonts=uic_be16(s+10);
 for(i=0;!why && i<fonts;++i)if(uic_font(i)[2]>UIC_GLYPHS)why=8;
 for(i=0;!why && i<uic_be16(s+18);++i)if(uic_style(i)[0]>=fonts)why=9;
 for(i=0;!why && i<uic_be16(s+26);++i) {
  uint32_t o=uic_be16(uic_at(24)+2u*i),start=o;
  while(o<bytes && s[o])++o;
  if(o>=bytes || o-start>longest)why=10;
 }
#if B64_UI_EXT
 if(!why && uic_be16(s+4)==UIC_VERSION_EXT)why=front_ext_check(bytes);
#endif
 if(why)sys_error("front: bad UI section (check %lu)",(unsigned long)why);
}
uint32_t front_preload(void)
{
 const uint8_t *s=b64_ui.section;
 uint32_t refused=0,pictures=B64_UI_EXT ? uic_be16(s+14) : PIC_COUNT,styles=B64_UI_EXT ? uic_be16(s+18) : ST_COUNT;
 unsigned i,g; int32_t k;
 for(i=0;i<pictures;++i) {
  const uint8_t *p=uic_at(12)+UIC_PICTURE*i; int32_t tile=(int16_t)uic_be16(p);
#if B64_UI_EXT
  for(k=0;tile>=0 && k<front_frame_count(p,tile);++k)if(!b64_tile_preload(tile+k))++refused;
#else
  for(k=0;tile>=0 && k<1;++k)if(!b64_tile_preload(tile+k))++refused;
#endif
 }
#if B64_UI_EXT
 refused+=front_preload_frames();   /* the sequences' frames (n64-ui.md 6.6) */
#endif
 /* Font by style: a font named twice is already resident the second time. */
 for(i=0;i<styles;++i) {
  const uint8_t *f=uic_font(uic_style(i)[0]);
  for(g=0;g<f[2];++g)if(f[8+g] && !b64_tile_preload((int32_t)uic_be16(f)+(int32_t)g))++refused;
 }
 return refused;
}
#endif
