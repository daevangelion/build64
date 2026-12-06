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
#define FONT 104u       /* 8 bytes and 96 glyph widths */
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
uint32_t front_count(unsigned field) { return be16(b64_ui.section+field); }
#if !B64_UI_EXT
/* the section's check and preload in this unit (engine/ui/check.h) */
#include "engine/ui/check.h"
const uint8_t *front_ext(unsigned table,uint32_t *count) { (void)table; *count=0; return NULL; }
#define front_frame_of(p,tile) (tile)
#endif
const char *front_string(unsigned id) { return (const char *)b64_ui.section+be16(at(24)+2u*id); }
int32_t front_layout(unsigned id) { return (int16_t)be16(at(20)+2u*id); }
/* SCREEN EDGE Y (b64_draw2d_inset) for the screens: what lies within ZONE
 * rows of the top or bottom (titles, banners, prompts, the cart's title
 * line) moves down or up by the view's inset; rows `top`..`bottom`. The
 * lists and values lie further in. */
#define ZONE 40
int32_t front_edge_dy(int32_t top,int32_t bottom)
{
 int32_t e[4];
 b64_draw2d_inset(e);
 return top<ZONE ? e[1] : bottom>B64_HEIGHT-ZONE ? -e[3] : 0;
}
void front_picture_at(unsigned id,int32_t as,int32_t dx,int32_t dy)
{
 const uint8_t *p=at(12)+PICTURE*id; int32_t tile=(int16_t)be16(p),layer=p[8];
 int32_t y=(int16_t)be16(p+4)+dy;
 if(tile<0)return;
 /* full-screen pictures (the view layer) on the virtual screen and still;
  * a HUD picture in the 320x240 layout, at its own place by its anchor's
  * row (one placed beside a row, dx or dy given, by the caller) */
 if(layer!=ENG_2D_VIEW) { if(!dx && !dy)y+=front_edge_dy(y,y); layer|=B64_DRAW2D_PLACED; }
 eng_rotatesprite(layer,((int32_t)(int16_t)be16(p+2)+dx)<<16,y<<16,(int32_t)be32(p+12),0,as>=0 ? as : front_frame_of(p,tile),
                  (int8_t)p[6],p[7],(int32_t)be16(p+10),0,0,319,layer==ENG_2D_VIEW ? 199 : 239);
}
void front_picture(unsigned id) { front_picture_at(id,-1,0,0); }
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
 if((align&3)==FRONT_CENTRE)x-=front_width(s,small,text)>>1;
 else if((align&3)==FRONT_RIGHT)x-=front_width(s,small,text);
 /* SCREEN EDGE: the whole text inside the inset across (the VI's hidden
  * columns at least), and in the top and bottom zones moved in */
 {
  int32_t e[4],w=front_width(s,small,text);
  b64_draw2d_inset(e);
  if(x+w>B64_WIDTH-e[2])x=B64_WIDTH-e[2]-w;
  if(x<e[0])x=e[0];
 }
 if(!(align&FRONT_STILL))y+=front_edge_dy(y,y+f[4]);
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
