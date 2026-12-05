/* SPDX-License-Identifier: MIT */
/* Code unit `front`: the cooked UI section (docs/formats/n64-ui.md) read in
 * place, and text in its tile fonts (docs/specs/blood-view.md 6) drawn
 * through the 2D layer. Read-only: no writable state in this unit. */
#include "b64/ui.h"
#include "b64/eng.h"
#include "b64/tiles.h"
#include "b64/render.h"
#include "b64/limits.h"
#include "engine/ui/front.h"
#define VERSION 1u
#define HEADER 32u
#define FONT 104u       /* 8 bytes and 96 glyph widths */
#define GLYPHS 96u
#define PICTURE 16u
#define STYLE 8u
#define TEXT_STAT 26    /* 16 + 8 + 2: corner origin (blood-view.md 5.1) */
#define SHADOW_SHADE 127
enum { F_SHADOW = 1, F_PULSE = 2, F_BLINK = 4 };
static uint32_t be16(const uint8_t *p) { return (uint32_t)p[0]<<8|p[1]; }
static uint32_t be32(const uint8_t *p) { return be16(p)<<16|be16(p+2); }
static const uint8_t *at(uint32_t header_field) { return b64_ui.section+be16(b64_ui.section+header_field); }
static const uint8_t *font(unsigned f) { return at(8)+FONT*f; }
static const uint8_t *style(unsigned s) { return at(16)+STYLE*s; }
/* Per header table (fonts, pictures, styles, layout, strings): entry size
 * and the entries the unit's ids need. */
static const uint16_t tables[10] = { FONT, 1, PICTURE, PIC_COUNT, STYLE, ST_COUNT, 2, L_COUNT, 2, S_COUNT };
/* SCREEN EDGE (b64_draw2d_edge) for the screens: what lies within ZONE
 * rows of the top or bottom (titles, banners, prompts, the cart's title
 * line) moves down or up by the view's inset; rows `top`..`bottom`. The
 * lists and values lie further in. */
#define ZONE 40
static int32_t edge_dy(int32_t top,int32_t bottom)
{
 int32_t e[4];
 b64_draw2d_inset(e);
 return top<ZONE ? e[1] : bottom>B64_HEIGHT-ZONE ? -e[3] : 0;
}
/* The failed check's number is in the message (docs/formats/n64-ui.md 2). */
void front_check(void)
{
 const uint8_t *s=b64_ui.section; uint32_t bytes=0,i,fonts=0,why=0;
 if(!s || b64_ui.section_bytes<HEADER || be32(s)!=0x42363455u)why=1;
 else if(be16(s+4)!=VERSION || (bytes=be16(s+6))>b64_ui.section_bytes)why=2;
 for(i=0;!why && i<5u;++i) {
  uint32_t off=be16(s+8+4*i),count=be16(s+10+4*i);
  if(count<tables[2*i+1] || off<HEADER || off+tables[2*i]*count>bytes)why=3+i;
 }
 if(!why)fonts=be16(s+10);
 for(i=0;!why && i<fonts;++i)if(font(i)[2]>GLYPHS)why=8;
 for(i=0;!why && i<ST_COUNT;++i)if(style(i)[0]>=fonts)why=9;
 for(i=0;!why && i<S_COUNT;++i) {
  uint32_t o=be16(at(24)+2u*i),start=o;
  while(o<bytes && s[o])++o;
  if(o>=bytes || o-start>31u)why=10;
 }
 if(why)sys_error("front: bad UI section (check %lu)",(unsigned long)why);
}
const char *front_string(unsigned id) { return (const char *)b64_ui.section+be16(at(24)+2u*id); }
uint32_t front_preload(void)
{
 uint32_t refused=0; unsigned i,g;
 for(i=0;i<PIC_COUNT;++i) {
  int32_t tile=(int16_t)be16(at(12)+PICTURE*i);
  if(tile>=0 && !b64_tile_preload(tile))++refused;
 }
 /* Font by style: a font named twice is already resident the second time. */
 for(i=0;i<ST_COUNT;++i) {
  const uint8_t *f=font(style(i)[0]);
  for(g=0;g<f[2];++g)if(f[8+g] && !b64_tile_preload((int32_t)be16(f)+(int32_t)g))++refused;
 }
 return refused;
}
int32_t front_layout(unsigned id) { return (int16_t)be16(at(20)+2u*id); }
void front_picture(unsigned id)
{
 const uint8_t *p=at(12)+PICTURE*id; int32_t tile=(int16_t)be16(p),layer=p[8];
 int32_t y=(int16_t)be16(p+4);
 if(tile<0)return;
 /* full-screen pictures (the view layer) stay; a HUD picture by its anchor's row */
 if(layer!=ENG_2D_VIEW) { y+=edge_dy(y,y); layer|=B64_DRAW2D_PLACED; }
 eng_rotatesprite(layer,(int32_t)(int16_t)be16(p+2)<<16,y<<16,(int32_t)be32(p+12),0,tile,
                  (int8_t)p[6],p[7],(int32_t)be16(p+10),0,0,319,layer==ENG_2D_VIEW ? 199 : 239);
}
static const uint8_t *font_of(unsigned s,int small) { return font(style(small ? ST_DETAIL : s)[0]); }
int32_t front_height(unsigned s,int small) { return font_of(s,small)[4]; }
/* The glyph index of c, or -1 when it draws nothing (no tile: skipped). */
static int glyph(const uint8_t *f,unsigned char c)
{
 unsigned i=((unsigned)c-32u)&127u;
 return i<f[2] && f[8+i] ? (int)i : -1;
}
int32_t front_width(unsigned s,int small,const char *text)
{
 const uint8_t *f=font_of(s,small); int32_t w=0; int any=0;
 for(;*text;++text) {
  int g=glyph(f,(unsigned char)*text);
  if(g<0)continue;
  w+=f[8+g]+f[3]; any=1;
 }
 return any ? w-f[3] : 0;
}
void front_text(unsigned s,int small,int32_t x,int32_t y,const char *text,int align)
{
 const uint8_t *st=style(s),*f=font_of(s,small);
 int32_t shade=(int8_t)st[1],pal=st[2],first=(int32_t)be16(f),clock=b64_ui.clock>>st[5];
 if((st[3]&F_BLINK) && (clock&1))return;
 if(st[3]&F_PULSE) { int32_t t=clock&31; shade+=(t<16 ? t : 31-t)*(int8_t)st[4]/16; }
 if(align==FRONT_CENTRE)x-=front_width(s,small,text)>>1;
 else if(align==FRONT_RIGHT)x-=front_width(s,small,text);
 y+=edge_dy(y,y+f[4]);
 for(;*text;++text) {
  int g=glyph(f,(unsigned char)*text);
  if(g<0)continue;
  if(st[3]&F_SHADOW)
   eng_rotatesprite(ENG_2D_HUD_TOP|B64_DRAW2D_PLACED,(x+1)<<16,(y+1)<<16,65536,0,first+g,SHADOW_SHADE,pal,TEXT_STAT,0,0,
                    319,239);
  eng_rotatesprite(ENG_2D_HUD_TOP|B64_DRAW2D_PLACED,x<<16,y<<16,65536,0,first+g,shade,pal,TEXT_STAT,0,0,319,239);
  x+=f[8+g]+f[3];
 }
}
void front_text_fit(unsigned s,int32_t x,int32_t y,const char *text,int align,int32_t room)
{
 front_text(s,front_width(s,0,text)>room,x,y,text,align);
}
char *front_number(char *p,uint32_t v,unsigned digits)
{
 char tmp[10]; unsigned n=0;
 do { tmp[n++]=(char)('0'+v%10u); v/=10u; } while(v || n<digits);
 while(n)*p++=tmp[--n];
 *p=0; return p;
}
char *front_copy(char *p,const char *s)
{
 while(*s)*p++=*s++;
 *p=0; return p;
}
