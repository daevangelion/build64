/* SPDX-License-Identifier: MIT */
/* Code unit `init` (engine/code/boot.h): the sound service's boot
 * (engine/snd/snd.c b64_snd_boot, docs/formats/n64-snd.md, n64-music.md):
 * the effect table (SFXT) or the name-keyed sample directory (SNDN, section
 * 3.1) and the music directory read and checked, the arena laid out, the
 * resident samples read. Run once at boot. */
#include <string.h>
#include "b64/snd.h"
#include "b64/pack.h"
#include "b64/io.h"
#include "b64/res.h"
#include "engine/snd/sndint.h"
#include "engine/code/boot.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"
/* SNDN (n64-snd.md 3.1) against SFXB's size: names sorted and unique, each
 * naming a sample; samples 16-aligned spans inside SFXB, shift 0 or 1, a
 * rate, reserved bytes 0. */
static void check_sndn(const snd_state_t *g,uint32_t sfxb)
{
 uint32_t i;
 for(i=0;i<g->name_count;++i) {
  const uint8_t *n=g->names+16u*i;
  if(be16(n+12)>=g->sample_count || be16(n+14) || !n[0] || (i && memcmp(n-16,n,12)>=0))
   sys_error("snd: sample name %lu entry",(unsigned long)i);
 }
 for(i=0;i<g->sample_count;++i) {
  const uint8_t *s=g->samples+16u*i; uint32_t off=be32(s),bytes=((be32(s+4)+15u)>>4)*(1u+2u*g->bits);
  if((off&15u) || !be32(s+4) || !be16(s+8) || s[10]>1u || s[11] || off>sfxb || bytes>sfxb-off)
   sys_error("snd: sample %lu entry",(unsigned long)i);
 }
}
void init_snd_boot(void)
{
 static uint8_t head[32] __attribute__((aligned(16))),mhead[32] __attribute__((aligned(16)));
 snd_state_t *const g=snd_state();
 b64_file_t ft,fb,md={0,0,0,0,0,0},mb={0,0,0,0,0,0}; uint32_t table,arena,musd=0,i,j,count,streams; uint8_t *p,*base;
 int named;
 if(g->on)sys_error("snd: duplicate boot");
 init_pack_mount();   /* inside unit init: its part, not b64_pack_mount's code_run */
 if(!b64_pack_present() || !b64_pack_has(ID_SFXT)) { log_printf("snd: off (no sound sections)\n"); return; }
 b64_pack_find(ID_SFXT,&ft); b64_pack_find(ID_SFXB,&fb);
 b64_pack_load_part(&ft,0,head,32);
 named=!memcmp(head,"SNDN",4);
 if(named) {
  /* "SNDN", version 1, codec, bits, samples S, names N, 8 bytes 0. */
  if(be32(head+4)!=1u || be32(head+8)!=CODEC_B64A || (be32(head+12)!=4u && be32(head+12)!=3u) || be32(head+24) ||
     be32(head+28))
   sys_error("snd: sample directory header");
  g->bits=be32(head+12); g->sample_count=be32(head+16); g->name_count=be32(head+20);
  table=ALIGN16(32u+16u*g->name_count+16u*g->sample_count);
  if(table!=ALIGN16(ft.size) || g->sample_count>=65535u || g->name_count>=65535u)
   sys_error("snd: sample directory size %lu expected %lu",(unsigned long)ft.size,(unsigned long)table);
 } else {
  if(memcmp(head,"SFXT",4) || be32(head+4)!=2u || be32(head+8)!=CODEC_B64A || (be32(head+12)!=4u && be32(head+12)!=3u))
   sys_error("snd: effect table header");
  g->bits=be32(head+12); g->effect_count=be32(head+16); g->sample_count=be32(head+20); g->loop_count=be32(head+24);
  g->resident_bytes=be32(head+28);
  table=32u+16u*g->effect_count+16u*g->sample_count+ALIGN16(4u*g->sample_count)+32u*g->loop_count;
  if(table!=ft.size || g->effect_count>65535u || g->sample_count>=65535u || g->loop_count>=65535u)
   sys_error("snd: effect table size %lu expected %lu",(unsigned long)ft.size,(unsigned long)table);
 }
 if(b64_pack_has(ID_MUSD)) {
  b64_pack_find(ID_MUSD,&md); b64_pack_find(ID_MUSB,&mb);
  b64_pack_load_part(&md,0,mhead,32);
  if(memcmp(mhead,"MUSD",4) || be32(mhead+4)!=1u || be32(mhead+8)!=CODEC_B64A ||
     (be32(mhead+12)!=4u && be32(mhead+12)!=3u) || !be32(mhead+16) || be32(mhead+24)%PIECE ||
     be32(mhead+24)>B64_IO_PIECE || md.size!=32u+16u*be32(mhead+20))
   sys_error("snd: music directory header");
  g->mbits=be32(mhead+12); g->mrate=be32(mhead+16); g->track_count=be32(mhead+20); g->mpiece=be32(mhead+24);
  g->musb_rom=b64_pack_rom(&mb,0); musd=ALIGN16(md.size);
 }
 /* Piece slots, the mixer's two accumulator banks, its decode run and the
  * decoder states. */
 streams=VOICES*SLOTS*PIECE+SLOTS*g->mpiece+2u*B64_SND_MIX_MAX*4u+ALIGN16(GATHER*2u)+(VOICES+1u)*sizeof(b64_snd_dec_t);
 arena=ALIGN16(table)+musd+g->resident_bytes+streams;
 base=p=sys_snd_boot(arena);
 if(((uintptr_t)base&15u))sys_error("snd: arena alignment");
 g->rate=sys_snd_rate(); g->arena_bytes=arena;
 b64_pack_load(ID_SFXT,p,ALIGN16(table)); g->table=p; p+=ALIGN16(table);
 g->sfxb_rom=b64_pack_rom(&fb,0);
 if(named) {
  g->names=g->table+32; g->samples=g->names+16u*g->name_count;
  check_sndn(g,fb.size);
 } else {
  g->effects=g->table+32; g->samples=g->effects+16u*g->effect_count; g->srcbytes=g->samples+16u*g->sample_count;
  g->loops=g->srcbytes+ALIGN16(4u*g->sample_count);
 }
 for(i=1;i<g->effect_count;++i)if(be16(g->effects+16u*i)<=be16(g->effects+16u*(i-1u)))sys_error("snd: effect ids unordered");
 for(i=0;i<g->effect_count;++i) {
  const uint8_t *e=g->effects+16u*i; uint32_t sample=be16(e+2),loop=be16(e+12);
  if(sample==0xffffu ? loop!=0xffffu : sample>=g->sample_count ||
     (loop!=0xffffu && (loop>=g->loop_count || be32(g->loops+32u*loop)>=be32(g->samples+16u*sample+8u))))
   sys_error("snd: effect %lu entry",(unsigned long)be16(e));
 }
 if(musd) { b64_pack_load(ID_MUSD,p,musd); g->musd=p; p+=musd; }
 for(i=0,count=0;!named && i<g->sample_count;++i) {
  const uint8_t *s=g->samples+16u*i; uint32_t bytes;
  bytes=ALIGN16(((be32(s+8)+15u)>>4)*(1u+2u*g->bits));
  /* n64-snd.md section 3: 16-aligned spans inside SFXB, storage shift 0 or
   * 1, reserved fields 0. */
  if((be32(s)&15u) || be32(s+4) || s[12]>1u || s[13] || (be16(s+14)&~1u) || be32(s)>fb.size || bytes>fb.size-be32(s))
   sys_error("snd: sample %lu entry",(unsigned long)i);
  if(!(be16(s+14)&1u))continue;
  if(count==RESIDENTS)sys_error("snd: more than %u resident samples",RESIDENTS);
  if((uint32_t)(p-base)+bytes>arena-streams)
   sys_error("snd: resident samples exceed %lu bytes",(unsigned long)g->resident_bytes);
  b64_pack_load_part(&fb,be32(s),p,bytes);
  g->resident_sample[count]=(uint16_t)i; g->resident_data[count++]=p; p+=bytes;
 }
 g->resident_count=count;
 for(i=0;i<g->track_count;++i) {
  const uint8_t *t=g->musd+32u+16u*i;
  if((be32(t+4)&15u) || be32(t+12) || be32(t+4)+((be32(t+8)+15u)>>4)*(1u+2u*g->mbits)>mb.size)
   sys_error("snd: music track %lu entry",(unsigned long)i);
 }
 for(i=0;i<VOICES;++i) {
  for(j=0;j<SLOTS;++j) { g->voice[i].s.slot[j].data=p; p+=PIECE; }
  g->voice[i].ambient=-1;
 }
 if(g->mpiece)for(j=0;j<SLOTS;++j) { g->music.slot[j].data=p; p+=g->mpiece; }
 g->accm=(int32_t *)(void *)p; p+=B64_SND_MIX_MAX*4u; g->accd=(int32_t *)(void *)p; p+=B64_SND_MIX_MAX*4u;
 g->gather=(int16_t *)(void *)p; p+=ALIGN16(GATHER*2u);
 g->dec=(b64_snd_dec_t *)(void *)p; p+=(VOICES+1u)*sizeof(b64_snd_dec_t);
 memset(g->dec,0,(VOICES+1u)*sizeof(b64_snd_dec_t));
 for(i=0;i<VOICES;++i)g->voice[i].s.dec=g->dec+i;
 g->music.dec=g->dec+VOICES;
 if((uint32_t)(p-base)>arena)sys_error("snd: arena layout");
 g->read_cap=g->credit=READ_CAP; g->fx=255; g->mus=255; g->music_gain=255*16;
 sys_snd_lock(); g->on=1; sys_snd_unlock();
 sys_snd_start();
 log_printf("snd: voices=%u rate=%lu codec=%u bits=%lu effects=%lu names=%lu samples=%lu loops=%lu resident=%lu/%lu "
  "music_tracks=%lu music_rate=%lu music_bits=%lu arena=%lu\n",VOICES,(unsigned long)g->rate,CODEC_B64A,
  (unsigned long)g->bits,(unsigned long)g->effect_count,(unsigned long)g->name_count,(unsigned long)g->sample_count,
  (unsigned long)g->loop_count,
  (unsigned long)count,(unsigned long)g->resident_bytes,(unsigned long)g->track_count,(unsigned long)g->mrate,
  (unsigned long)g->mbits,(unsigned long)arena);
}
