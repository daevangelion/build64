/* SPDX-License-Identifier: MIT */
/* Code unit `mapload` (engine/res/mapload.h): what the game and the engine
 * take from a custom map's overlay (docs/specs/net-custommaps.md 6, 5;
 * docs/formats/n64-custom.md 4), checked in the slot before anything is
 * mounted: the tile set's directory, metadata and mask directory as the
 * tile and mask binds read them, the map's core as mapload_map reads it,
 * and the game's records against the rules of the spec's section 6. Every
 * overlay section is stored as used (no compression), so each record is
 * read in place through three small windows on the slot: nothing is
 * allocated, nothing recurses, and every count, index and offset is
 * bounded before it is used. Part of b64_overlay_check, so the fuzz test
 * (engine/res/test/overlay-fuzz.c) runs it too. */
#include <string.h>
#include "b64/pack.h"
#include "b64/res.h"
#include "b64/map.h"
#include "engine/res/overlay.h"
#define WINDOW 256u
#define MAP_VERSION 4u
#define MAP_HEADER 144u
#define MAP_WIDE 1u
#define RECORDS_VERSION 4u
#define RECORDS_HEADER 48u
#define TILE_VERSION 7u
#define MASK_VERSION 2u
#define TILE_MAX 0x7e00u           /* B64_TILE_MODEL_BASE */
#define SECTORS_MAX 4096u
#define WALLS_MAX 16384u
#define SPRITES_MAX 1472u          /* the pool of 2,048 less the 576 the game grows into */
#define XSPRITES_MAX 1471u
#define SPRITE_POOL 2048u
#define PSKYBITS_MAX 4u            /* the core holds 16 sky offsets */
#define PATHS_MAX 1024u            /* path markers: their data1 kept in the caller's 2 KiB */
typedef struct { uint32_t base, bytes; uint8_t b[WINDOW] __attribute__((aligned(16))); } window_t;
typedef struct {
 b64_overlay_read_fn read; void *context; uint32_t end;
 window_t w[3];
} rd_t;
typedef struct { uint32_t at, size; } part_t;
/* bytes [off, off + n) of the slot (n <= WINDOW - 16, inside the overlay) through window k. */
static const uint8_t *get(rd_t *r, unsigned k, uint32_t off, uint32_t n)
{
 window_t *w=&r->w[k];
 if(off<w->base || off+n>w->base+w->bytes) {
  w->base=off&~15u; w->bytes=r->end-w->base<WINDOW ? r->end-w->base : WINDOW;
  r->read(w->b,w->base,w->bytes,r->context);
 }
 return w->b+(off-w->base);
}
static uint32_t be16(const uint8_t *p) { return (uint32_t)p[0]<<8|p[1]; }
static int32_t se16(const uint8_t *p) { return (int16_t)(uint16_t)be16(p); }
/* A little-endian bit field of an extension record (src-map.md 2), width <= 32. */
static uint32_t bits(const uint8_t *rec, uint32_t at, uint32_t width)
{
 uint64_t v=0; uint32_t k,first=at>>3,last=(at+width-1u)>>3;
 for(k=last+1u;k-->first;)v=v<<8|rec[k];
 v>>=at&7u;
 return (uint32_t)(width<32u ? v&((1u<<width)-1u) : v);
}
static int zero_bits(const uint8_t *rec, const uint16_t (*f)[2], uint32_t n)
{
 uint32_t i;
 for(i=0;i<n;++i)if(bits(rec,f[i][0],f[i][1]))return 0;
 return 1;
}
/* Run-time fields and padding of the extension records: zero in every
 * stock record (src-map.md 9.5-9.7; tools/cook/n64_custom.RUNTIME). */
static const uint16_t zero_xsector[][2]={{144,8},{179,1},{182,1},{193,1},{218,2}};
static const uint16_t zero_xwall[][2]={{58,6},{129,1},{136,2},{156,4},{160,32}};
static const uint16_t zero_xsprite[][2]={{90,2},{92,2},{94,1},{106,1},{117,2},{176,13},{190,2},{210,6},{224,12},
                                         {240,16},{256,32},{288,32},{320,32},{352,32},{384,32},{416,32}};
#define N(a) (sizeof(a)/sizeof(a[0]))
static int in(uint32_t v, uint32_t lo, uint32_t hi) { return v>=lo && v<=hi; }
static int enemy(uint32_t t) { return in(t,201,230) || in(t,239,242) || in(t,244,253); }
static int item(uint32_t t) { return in(t,41,50) || in(t,60,79) || in(t,100,146); }
/* Spec 6.6: the status and type pairs a file may hold; 1: allowed, 2: and needs an extension record. */
static int pair(uint32_t status, uint32_t type)
{
 switch(status) {
 case 0: return in(type,0,2) || type==6 || type==7 || in(type,9,14) || in(type,18,23) || type==30 || type==32 ||
                in(type,700,709) || type==711;
 case 3: return item(type) ? 2 : 0;
 case 4: return in(type,400,435) ? 2 : 0;
 case 6: return enemy(type) ? 2 : 0;
 case 10: return in(type,3,5) || type==8;
 case 11: return in(type,452,459) ? 2 : 0;
 case 12: return type==710;
 case 16: return type==15 ? 2 : 0;
 default: return 0;
 }
}
/* The markers a sector type owns: marker0's type, marker1's (0 none). */
static uint32_t marker0_of(uint32_t lotag)
{
 return lotag==604u ? 8u : lotag==613u || lotag==615u || lotag==617u ? 5u : lotag==614u || lotag==616u ? 3u : 0u;
}
static uint32_t marker1_of(uint32_t lotag) { return lotag==614u || lotag==616u ? 4u : 0u; }
static int find(const uint8_t *table, uint32_t tb, uint32_t id, part_t *p)
{
 uint32_t i;
 for(i=0;B64_FILE_HEADER+B64_FILE_ENTRY*(i+1u)<=tb;++i) {
  const uint8_t *e=table+B64_FILE_HEADER+B64_FILE_ENTRY*i;
  if(b64_be32(e)==id) { p->at=B64_SLOT_HEADER+b64_be32(e+4); p->size=b64_be32(e+8); return 1; }
 }
 p->at=p->size=0;
 return 0;
}
static uint32_t pad16(uint32_t n) { return (n+15u)&~15u; }
/* The tile set: directory (as mapload_tiles_bind), metadata (sizes, and
 * every animation range inside the table), mask directory (as
 * b64_masks_bind and b64_mask_check). *tiles: the table's count. */
static const char *tileset(rd_t *r, const uint8_t *table, uint32_t tb, const b64_overlay_limits_t *lim, uint32_t *tiles)
{
 part_t dir,meta,mask,ext; const uint8_t *h; uint32_t count,bytes,store,anims,t,end,bits_size;
 find(table,tb,B64_ID_TILEDIR,&dir); find(table,tb,B64_ID_TILEMETA,&meta); find(table,tb,20u,&mask);
 if(dir.size<32u || meta.size<16u || mask.size<16u)return "custom map: tile set";
 h=get(r,0,dir.at,32); count=b64_be32(h+8); bytes=pad16(dir.size);
 store=find(table,tb,B64_ID_TEXELS_EXT,&ext) ? pad16(lim->texels)+ext.size : lim->texels;
 if(memcmp(h,"B64T",4) || b64_be32(h+4)!=TILE_VERSION || !count || count>TILE_MAX || count>bytes/8u || 16u+8u*count+8u>bytes ||
    b64_be32(h+12)!=store)return "custom map: tile directory";
 if(b64_be32(get(r,0,dir.at+16u+8u*count,4))>(bytes-16u-8u*count-8u)/12u)return "custom map: tile directory";
 h=get(r,0,meta.at,16); anims=16u+pad16(4u*count);
 if(memcmp(h,"B64I",4) || b64_be32(h+4)!=TILE_VERSION || b64_be32(h+8)!=count || meta.size<anims+5u*count)
  return "custom map: tile sizes";
 h=get(r,0,mask.at,16);
 end=find(table,tb,B64_ID_MASKS_EXT,&ext) ? ((pad16(lim->mbits)+63u)&~63u)+ext.size : lim->mbits;
 bits_size=b64_be32(h+12);
 if(memcmp(h,"B64K",4) || b64_be32(h+4)!=MASK_VERSION || b64_be32(h+8)!=count || mask.size!=pad16(16u+4u*count) ||
    bits_size>end)return "custom map: tile masks";
 for(t=0;t<count;++t) {
  const uint8_t *a=get(r,1,meta.at+anims+5u*t,5),*s=get(r,0,meta.at+16u+4u*t,4);
  int32_t w=se16(s),hh=se16(s+2); uint32_t n=a[0],type=a[3]>>6,e,area;
  if(n && type && (type==3u ? n>t : n>=count-t))return "custom map: tile animation outside the tile table";
  e=b64_be32(get(r,2,mask.at+16u+4u*t,4));
  area=w>0 && hh>0 ? (uint32_t)w*(uint32_t)hh : 0u;
  if(e && (!area || (e!=1u && (e<16u || e>bits_size || (area+7u)/8u>bits_size-e))))return "custom map: tile mask";
 }
 *tiles=count;
 return NULL;
}
typedef struct {
 part_t core, rec;
 uint32_t sectors, walls, sprites, tiles, pskybits, polyentries, polycount, tilecount, links, wide;
 uint32_t off[8], link_at, xat[3], xcount[3];
 int32_t sky[16];
} map_t;
static int tile_ok(const map_t *m, int32_t num) { return num>=0 && (uint32_t)num<m->tiles; }
/* The core header and the records header (n64-map.md 1, 5; as mapload_map and mapload_game_map). */
static const char *headers(rd_t *r, map_t *m)
{
 static const uint32_t rec[3]={60u,24u,56u};
 const uint8_t *h; uint32_t i,at,startsect,version,mark;
 if(m->core.size<MAP_HEADER || m->rec.size<RECORDS_HEADER)return "custom map: map sections";
 h=get(r,0,m->core.at,MAP_HEADER);
 m->sectors=b64_be32(h+16); m->walls=b64_be32(h+20); m->sprites=b64_be32(h+24);
 m->pskybits=b64_be32(h+40); startsect=b64_be32(h+64);
 for(i=0;i<8;++i)m->off[i]=b64_be32(h+68u+4u*i);
 for(i=0;i<16;++i)m->sky[i]=se16(h+100u+2u*i);
 m->link_at=b64_be32(h+132); m->links=b64_be32(h+136); m->polycount=b64_be32(h+140);
 m->polyentries=m->off[5]; m->tilecount=m->off[7]; m->wide=b64_be32(h+12)&MAP_WIDE;
 if(memcmp(h,"B64M",4) || b64_be32(h+4)!=MAP_VERSION || b64_be32(h+8)!=m->core.size || (b64_be32(h+12)&~MAP_WIDE))
  return "custom map: not a map";
 if(!in(m->sectors,1,SECTORS_MAX) || !in(m->walls,1,WALLS_MAX))return "custom map: too many sectors or walls";
 if(m->sprites>SPRITES_MAX)return "custom map: too many sprites";
 if(b64_be32(h+28)!=SPRITE_POOL || b64_be32(h+44))return "custom map: sprite pool or tile set";
 if(m->pskybits>PSKYBITS_MAX)return "custom map: sky";
 if(startsect>=m->sectors)return "custom map: start sector";
 if(m->off[0]!=MAP_HEADER || m->off[1]!=m->off[0]+pad16(40u*m->sectors) || m->off[3]!=m->off[1]+pad16(32u*(m->walls+1u)) ||
    m->off[4]!=m->off[3]+pad16(2u*(m->sectors+1u)) || m->polyentries>65535u ||
    m->off[6]!=m->off[4]+pad16((m->wide ? 2u : 1u)*m->polyentries) || m->tilecount>m->tiles ||
    m->link_at!=m->off[6]+pad16(2u*m->tilecount) || m->links>2u*m->sectors+m->walls ||
    m->off[2]!=m->link_at+pad16(20u*m->links) || m->core.size!=m->off[2]+pad16(44u*m->sprites))
  return "custom map: map layout";
 h=get(r,0,m->rec.at,RECORDS_HEADER);
 version=b64_be32(h+28); mark=b64_be32(h+32);
 if(memcmp(h,"B64X",4) || b64_be32(h+4)!=RECORDS_VERSION || b64_be32(h+8)!=m->rec.size || b64_be32(h+44) ||
    (version!=0x0700u && version!=0x0603u) ||
    !(mark==0u || (version==0x0700u && (mark==0x7474614Du || mark==0x4D617474u))))
  return "custom map: map records header";
 at=RECORDS_HEADER;
 for(i=0;i<3;++i) {
  m->xcount[i]=b64_be32(h+12u+4u*i);
  if(m->xcount[i]>(i==0 ? m->sectors : i==1 ? m->walls : m->sprites))return "custom map: map records";
  m->xat[i]=m->rec.at+at; at+=pad16(rec[i]*m->xcount[i]);
 }
 if(at!=m->rec.size)return "custom map: map records";
 if(m->xcount[2]>XSPRITES_MAX || b64_be32(h+24)>SPRITE_POOL-1u-m->xcount[2])return "custom map: too many sprite records";
 return NULL;
}
#define SECTOR(i) get(r,0,m->core.at+m->off[0]+40u*(i),40)
/* Sectors and their walls: consecutive wall ranges covering the table,
 * point2 inside the sector, neighbours valid, tiles and sky in the table;
 * then the wall records. */
static const char *walls(rd_t *r, const map_t *m)
{
 uint32_t s,w,ptr=0,nx=0,k,sky=1u<<m->pskybits;
 for(s=0;s<m->sectors;++s) {
  const uint8_t *p=SECTOR(s); int32_t wp=se16(p),wn=se16(p+2),pic[2],stat[2]; uint32_t j;
  pic[0]=se16(p+16); pic[1]=se16(p+24); stat[0]=(int32_t)be16(p+12); stat[1]=(int32_t)be16(p+14);
  if(wp!=(int32_t)ptr || wn<1 || (uint32_t)wn>m->walls-ptr)return "custom map: sector walls";
  for(j=0;j<2;++j) {
   if(!tile_ok(m,pic[j]))return "custom map: sector tile";
   if(stat[j]&1)for(k=0;k<sky;++k)if(!tile_ok(m,pic[j]+m->sky[k]))return "custom map: sky tile";
  }
  for(w=ptr;w<ptr+(uint32_t)wn;++w) {
   const uint8_t *q=get(r,1,m->core.at+m->off[1]+32u*w,32);
   int32_t p2=se16(q+8),nw=se16(q+10),ns=se16(q+12),over=se16(q+18);
   if(p2<(int32_t)ptr || p2>=(int32_t)(ptr+(uint32_t)wn))return "custom map: wall point2";
   if(!((nw==-1 && ns==-1) || (nw>=0 && (uint32_t)nw<m->walls && ns>=0 && (uint32_t)ns<m->sectors)))
    return "custom map: wall neighbour";
   if(!tile_ok(m,se16(q+16)) || (over!=-1 && !tile_ok(m,over)))return "custom map: wall tile";
   if(se16(q+30)>0)++nx;
  }
  ptr+=(uint32_t)wn;
 }
 if(ptr!=m->walls || nx!=m->xcount[1])return "custom map: walls";
 for(k=0;k<m->xcount[1];++k) {
  const uint8_t *x=get(r,1,m->xat[1]+24u*k,24);
  if(bits(x,74,8)>95u || !zero_bits(x,zero_xwall,N(zero_xwall)))return "custom map: wall record";
 }
 return NULL;
}
/* Sprites and their records: status and type, sector, tile, owner,
 * the record fields of spec 6.6; path markers' data1 into `paths`. */
static const char *sprites(rd_t *r, const map_t *m, uint16_t *paths, uint32_t *npaths, uint32_t *owned)
{
 uint32_t i,k=0;
 *npaths=0; *owned=0;
 for(i=0;i<m->sprites;++i) {
  const uint8_t *p=get(r,0,m->core.at+m->off[2]+44u*i,44);
  int32_t sect=se16(p+24),owner=se16(p+30),extra=se16(p+42); uint32_t status=be16(p+26),type=be16(p+38),rule=pair(status,type);
  if(!rule)return "custom map: sprite type";
  if(sect<0 || (uint32_t)sect>=m->sectors)return "custom map: sprite sector";
  if(!tile_ok(m,se16(p+14)))return "custom map: sprite tile";
  if(rule==2 && extra<=0)return "custom map: sprite without its record";
  if(status==10u) {
   const uint8_t *o;
   if(owner<0 || (uint32_t)owner>=m->sectors)return "custom map: marker owner";
   o=get(r,2,m->core.at+m->off[0]+40u*(uint32_t)owner,40);
   /* a marker its owner's type needs (the owner has a record) */
   if(se16(o+38)>0 && (marker0_of(be16(o+34))==type || marker1_of(be16(o+34))==type))++*owned;
  } else if(owner!=-1)return "custom map: sprite owner";
  if(extra>0) {
   const uint8_t *x; int32_t data1;
   if(k>=m->xcount[2])return "custom map: sprite records";
   x=get(r,1,m->xat[2]+56u*k,56); ++k;
   data1=(int16_t)(uint16_t)bits(x,128,16);
   if(bits(x,52,8)>95u || !zero_bits(x,zero_xsprite,N(zero_xsprite)))return "custom map: sprite record";
   if(bits(x,96,8) && !item(bits(x,96,8)))return "custom map: drop item";
   if(bits(x,216,8)>31u)return "custom map: lock message";
   if(status==0u && type==2u && !in((uint32_t)data1,0,7))return "custom map: start marker";
   if(status==0u && type==18u && data1 && (data1<0 || !enemy((uint32_t)data1)))return "custom map: spawn marker";
   if(status==16u && data1>=0) {
    if(*npaths>=PATHS_MAX)return "custom map: too many path markers";
    paths[(*npaths)++]=(uint16_t)data1;
   }
  }
 }
 if(k!=m->xcount[2])return "custom map: sprite records";
 return NULL;
}
/* Sector records: fields, the markers each type owns (exactly one each:
 * the record's marker names an owned one of the type, and the owned
 * markers number the needed), a path sector's path. */
static const char *sectors(rd_t *r, const map_t *m, const uint16_t *paths, uint32_t npaths, uint32_t owned)
{
 uint32_t s,k=0,need=0,j;
 for(s=0;s<m->sectors;++s) {
  const uint8_t *p=SECTOR(s),*x; uint32_t lotag=be16(p+34),want[2],marker[2],param;
  if(se16(p+38)<=0)continue;
  if(k>=m->xcount[0])return "custom map: sector records";
  x=get(r,1,m->xat[0]+60u*k,60); ++k;
  if(bits(x,74,8)>95u || !zero_bits(x,zero_xsector,N(zero_xsector)))return "custom map: sector record";
  want[0]=marker0_of(lotag); want[1]=marker1_of(lotag); marker[0]=bits(x,352,16); marker[1]=bits(x,368,16);
  param=bits(x,32,16);
  for(j=0;j<2;++j) {
   const uint8_t *q;
   if(!want[j])continue;
   if(marker[j]>=m->sprites)return "custom map: sector marker";
   q=get(r,2,m->core.at+m->off[2]+44u*marker[j],44);
   if(be16(q+26)!=10u || be16(q+38)!=want[j] || se16(q+30)!=(int32_t)s)return "custom map: sector marker";
   ++need;
  }
  if(lotag==612u) {
   for(j=0;j<npaths && paths[j]!=param;++j) { }
   if(j==npaths)return "custom map: path sector without its path";
  }
 }
 if(k!=m->xcount[0])return "custom map: sector records";
 if(need!=owned)return "custom map: sector markers";
 return NULL;
}
/* Polygons (as mapload_map's check_polygons), linked surfaces, the tile list. */
static const char *shapes(rd_t *r, const map_t *m)
{
 uint32_t s,at,end,n,k,j,walls,count=0,corner[B64_MAP_POLY_MAX],prev=0;
 const uint32_t first=m->core.at+m->off[3],polys=m->core.at+m->off[4],es=m->wide ? 2u : 1u;
 if(be16(get(r,0,first,2)) || be16(get(r,0,first+2u*m->sectors,2))!=m->polyentries)return "custom map: polygon index";
 for(s=0;s<m->sectors;++s) {
  at=be16(get(r,0,first+2u*s,2)); end=be16(get(r,0,first+2u*s+2u,2));
  walls=(uint32_t)se16(SECTOR(s)+2);
  if(end<at || end>m->polyentries)return "custom map: polygon index";
  while(at<end) {
   const uint8_t *e=get(r,1,polys+es*at,es);
   n=m->wide ? be16(e) : e[0];
   if(n<3u || n>B64_MAP_POLY_MAX || n>=end-at)return "custom map: polygon";
   for(k=0;k<n;++k) {
    e=get(r,1,polys+es*(at+1u+k),es);
    corner[k]=m->wide ? be16(e) : e[0];
    if(corner[k]>=walls)return "custom map: polygon";
    for(j=0;j<k;++j)if(corner[j]==corner[k])return "custom map: polygon";
   }
   at+=n+1u; ++count;
  }
 }
 if(count!=m->polycount)return "custom map: polygon count";
 for(k=0;k<m->links;++k) {
  const uint8_t *l=get(r,0,m->core.at+m->link_at+20u*k,20),*p;
  int32_t sect=se16(l),target=se16(l+2); uint32_t ceiling=be16(l+4);
  if(sect<0 || (uint32_t)sect>=m->sectors || target<0 || ceiling>B64_LINK_MIRROR)return "custom map: linked surface";
  p=SECTOR((uint32_t)sect);
  if(ceiling==B64_LINK_MIRROR ? target<se16(p) || target>=se16(p)+se16(p+2) : (uint32_t)target>=m->sectors)
   return "custom map: linked surface";
 }
 for(k=0;k<m->tilecount;++k) {
  uint32_t t=be16(get(r,0,m->core.at+m->off[6]+2u*k,2));
  if(t>=m->tiles || (k && t<=prev))return "custom map: tile list";
  prev=t;
 }
 return NULL;
}
const char *b64_overlay_map_check(const b64_overlay_limits_t *lim, b64_overlay_read_fn read, void *context, uint32_t end,
                                  const uint8_t *table, uint32_t tb, uint16_t *paths)
{
 rd_t r; map_t m; const char *why; uint32_t npaths,owned;
 memset(&r,0,sizeof(r)); memset(&m,0,sizeof(m));
 r.read=read; r.context=context; r.end=end;
 if((why=tileset(&r,table,tb,lim,&m.tiles)))return why;
 find(table,tb,B64_ID_MAP,&m.core); find(table,tb,B64_ID_MAP+1u,&m.rec);
 if((why=headers(&r,&m)) || (why=walls(&r,&m)) || (why=sprites(&r,&m,paths,&npaths,&owned)) ||
    (why=sectors(&r,&m,paths,npaths,owned)) || (why=shapes(&r,&m)))return why;
 return NULL;
}
