/* SPDX-License-Identifier: MIT */
/* Host-only change logger of the world's render inputs (StaticSplit study,
 * m8-staticsplit). With B64_STATLOG=PREFIX set, every map played writes
 * PREFIX<map>.txt: for each sector and wall whose render fields the game
 * changed, which fields changed between the map as loaded and its first
 * checked state (the game's map start: `start`), and during play (every
 * check after that: after each game tick, after the frame's camera and
 * after its drawing), with the number of checks that saw a change of the
 * geometry fields and of the texture/shade fields. It observes the tables
 * only (build.h); nothing in the simulation or the picture changes. */
#ifdef B64_HOST
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "b64/build.h"
#include "statlog.h"

/* Sector field bits: geometry below 8, texture and shade 8..19, game-only 20. */
enum {
 S_CZ=0, S_FZ, S_CHEI, S_FHEI, S_CSLOPE, S_FSLOPE, S_LOOP,
 S_CPIC=8, S_FPIC, S_CSHADE, S_FSHADE, S_CPAL, S_FPAL, S_CPAN, S_FPAN, S_CSTAT, S_FSTAT, S_VIS, S_FOG,
 S_GAME=20
};
/* Wall field bits: geometry below 8, texture and shade 8..15, game-only 16. */
enum {
 W_X=0, W_Y, W_P2, W_NW, W_NS,
 W_PIC=8, W_OPIC, W_SHADE, W_PAL, W_REP, W_XPAN, W_YPAN, W_CSTAT,
 W_GAME=16
};
#define GEOM 0xffu
#define TEX 0xfff00u
#define WTEX 0xff00u
#define MAXS 8192
#define MAXW 32767
typedef struct { uint32_t start, play, ngeom, ntex; } rec_t;
static struct {
 int on, have, first;
 char map[16];
 const char *prefix;
 int32_t ns, nw;
 uint32_t checks, ticks;
 sectortype s[MAXS]; walltype w[MAXW];
 rec_t rs[MAXS], rw[MAXW];
 uint8_t anim_s[MAXS], anim_w[MAXW];
} L;

static uint32_t sector_diff(const sectortype *a, const sectortype *b)
{
 uint32_t m=0;
 if(a->ceilingz!=b->ceilingz)m|=1u<<S_CZ;
 if(a->floorz!=b->floorz)m|=1u<<S_FZ;
 if(a->ceilingheinum!=b->ceilingheinum)m|=1u<<S_CHEI;
 if(a->floorheinum!=b->floorheinum)m|=1u<<S_FHEI;
 if((a->ceilingstat^b->ceilingstat)&CSTAT_SECTOR_SLOPE)m|=1u<<S_CSLOPE;
 if((a->floorstat^b->floorstat)&CSTAT_SECTOR_SLOPE)m|=1u<<S_FSLOPE;
 if(a->wallptr!=b->wallptr || a->wallnum!=b->wallnum)m|=1u<<S_LOOP;
 if(a->ceilingpicnum!=b->ceilingpicnum)m|=1u<<S_CPIC;
 if(a->floorpicnum!=b->floorpicnum)m|=1u<<S_FPIC;
 if(a->ceilingshade!=b->ceilingshade)m|=1u<<S_CSHADE;
 if(a->floorshade!=b->floorshade)m|=1u<<S_FSHADE;
 if(a->ceilingpal!=b->ceilingpal)m|=1u<<S_CPAL;
 if(a->floorpal!=b->floorpal)m|=1u<<S_FPAL;
 if(a->ceilingxpanning!=b->ceilingxpanning || a->ceilingypanning!=b->ceilingypanning)m|=1u<<S_CPAN;
 if(a->floorxpanning!=b->floorxpanning || a->floorypanning!=b->floorypanning)m|=1u<<S_FPAN;
 if((a->ceilingstat^b->ceilingstat)&~(uint16_t)CSTAT_SECTOR_SLOPE)m|=1u<<S_CSTAT;
 if((a->floorstat^b->floorstat)&~(uint16_t)CSTAT_SECTOR_SLOPE)m|=1u<<S_FSTAT;
 if(a->visibility!=b->visibility)m|=1u<<S_VIS;
 if(a->filler!=b->filler)m|=1u<<S_FOG;
 if(a->lotag!=b->lotag || a->hitag!=b->hitag || a->extra!=b->extra)m|=1u<<S_GAME;
 return m;
}
static uint32_t wall_diff(const walltype *a, const walltype *b)
{
 uint32_t m=0;
 if(a->x!=b->x)m|=1u<<W_X;
 if(a->y!=b->y)m|=1u<<W_Y;
 if(a->point2!=b->point2)m|=1u<<W_P2;
 if(a->nextwall!=b->nextwall)m|=1u<<W_NW;
 if(a->nextsector!=b->nextsector)m|=1u<<W_NS;
 if(a->picnum!=b->picnum)m|=1u<<W_PIC;
 if(a->overpicnum!=b->overpicnum)m|=1u<<W_OPIC;
 if(a->shade!=b->shade)m|=1u<<W_SHADE;
 if(a->pal!=b->pal)m|=1u<<W_PAL;
 if(a->xrepeat!=b->xrepeat || a->yrepeat!=b->yrepeat)m|=1u<<W_REP;
 if(a->xpanning!=b->xpanning)m|=1u<<W_XPAN;
 if(a->ypanning!=b->ypanning)m|=1u<<W_YPAN;
 if(a->cstat!=b->cstat)m|=1u<<W_CSTAT;
 if(a->lotag!=b->lotag || a->hitag!=b->hitag || a->extra!=b->extra)m|=1u<<W_GAME;
 return m;
}
/* 1: the tile shown changes with the clock (picanm). */
static int animated(int32_t pic)
{
 return picanm && pic>=0 && pic<numtiles && picanm[pic].num && (picanm[pic].sf&PICANM_ANIMTYPE_MASK);
}
static void note_anim(void)
{
 int32_t i;
 for(i=0;i<L.ns;++i)L.anim_s[i]|=(uint8_t)(animated(sector[i].ceilingpicnum)|animated(sector[i].floorpicnum)<<1);
 for(i=0;i<L.nw;++i)L.anim_w[i]|=(uint8_t)(animated(wall[i].picnum)|animated(wall[i].overpicnum)<<1);
}
static void dump(void)
{
 char path[512]; FILE *f; int32_t i;
 if(!L.have)return;
 L.have=0;
 snprintf(path,sizeof(path),"%s%s.txt",L.prefix,L.map);
 f=fopen(path,"w");
 if(!f) { fprintf(stderr,"statlog: cannot write %s\n",path); return; }
 fprintf(f,"map %s sectors %ld walls %ld checks %lu ticks %lu\n",L.map,(long)L.ns,(long)L.nw,(unsigned long)L.checks,
         (unsigned long)L.ticks);
 for(i=0;i<L.ns;++i)
  if(L.rs[i].start || L.rs[i].play || L.anim_s[i])
   fprintf(f,"s %ld %lx %lx %lu %lu %u\n",(long)i,(unsigned long)L.rs[i].start,(unsigned long)L.rs[i].play,
           (unsigned long)L.rs[i].ngeom,(unsigned long)L.rs[i].ntex,(unsigned)L.anim_s[i]);
 for(i=0;i<L.nw;++i)
  if(L.rw[i].start || L.rw[i].play || L.anim_w[i])
   fprintf(f,"w %ld %lx %lx %lu %lu %u\n",(long)i,(unsigned long)L.rw[i].start,(unsigned long)L.rw[i].play,
           (unsigned long)L.rw[i].ngeom,(unsigned long)L.rw[i].ntex,(unsigned)L.anim_w[i]);
 fclose(f);
}
static void at_exit(void) { dump(); }
void b64_statlog_load(const char *map)
{
 static int init;
 if(!init) {
  init=1;
  L.prefix=getenv("B64_STATLOG");
  L.on=L.prefix!=NULL;
  if(L.on)atexit(at_exit);
 }
 if(!L.on)return;
 dump();
 if(numsectors>MAXS || numwalls>=MAXW) { fprintf(stderr,"statlog: map too large\n"); exit(1); }
 memset(L.rs,0,sizeof(L.rs)); memset(L.rw,0,sizeof(L.rw));
 memset(L.anim_s,0,sizeof(L.anim_s)); memset(L.anim_w,0,sizeof(L.anim_w));
 strncpy(L.map,map,sizeof(L.map)-1u); L.map[sizeof(L.map)-1u]=0;
 L.ns=numsectors; L.nw=numwalls; L.checks=L.ticks=0; L.first=1; L.have=1;
 memcpy(L.s,sector,(size_t)L.ns*sizeof(sectortype));
 memcpy(L.w,wall,(size_t)L.nw*sizeof(walltype));
}
void b64_statlog_check(int tick)
{
 int32_t i;
 if(!L.have)return;
 if(numsectors!=L.ns || numwalls!=L.nw) { fprintf(stderr,"statlog: table counts changed\n"); exit(1); }
 L.ticks+=tick!=0;
 if(L.first) {
  /* the map as loaded against its first state: the game's map start */
  for(i=0;i<L.ns;++i)L.rs[i].start=sector_diff(&L.s[i],&sector[i]);
  for(i=0;i<L.nw;++i)L.rw[i].start=wall_diff(&L.w[i],&wall[i]);
  L.first=0;
 } else {
  ++L.checks;
  for(i=0;i<L.ns;++i) {
   uint32_t m;
   if(!memcmp(&L.s[i],&sector[i],sizeof(sectortype)))continue;
   m=sector_diff(&L.s[i],&sector[i]);
   L.rs[i].play|=m; L.rs[i].ngeom+=(m&GEOM)!=0; L.rs[i].ntex+=(m&TEX)!=0;
  }
  for(i=0;i<L.nw;++i) {
   uint32_t m;
   if(!memcmp(&L.w[i],&wall[i],sizeof(walltype)))continue;
   m=wall_diff(&L.w[i],&wall[i]);
   L.rw[i].play|=m; L.rw[i].ngeom+=(m&GEOM)!=0; L.rw[i].ntex+=(m&WTEX)!=0;
  }
 }
 memcpy(L.s,sector,(size_t)L.ns*sizeof(sectortype));
 memcpy(L.w,wall,(size_t)L.nw*sizeof(walltype));
 note_anim();
}
#endif
