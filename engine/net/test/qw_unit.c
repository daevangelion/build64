/* SPDX-License-Identifier: MIT */
/* Host unit test of the QW layer's shared part (engine/net/qw.h): bit
 * streams, every message's round trip, item coding against the sector
 * boxes, the join image and the world hash, on a synthetic world (no game
 * data). `make qw-unit` (part of `make unit`). */
#include <stdio.h>
#include <string.h>
#include "engine/net/qw.h"
#include "engine/world/test/support.h"
static unsigned fails, checks;
#define CHECK(c) do { ++checks; if(!(c)) { ++fails; printf("qw-unit: FAIL %s:%d %s\n",__FILE__,__LINE__,#c); } } while(0)
static uint32_t rng=12345u;
static uint32_t rnd(void) { rng^=rng<<13; rng^=rng>>17; rng^=rng<<5; return rng; }
static int32_t sect_of(int32_t s, void *arg) { (void)arg; return sprite[s].sectnum; }
static void bits(void)
{
 uint8_t buf[4096]; qw_bw_t w; qw_br_t r; unsigned k; int32_t vals[64];
 qw_bw_init(&w,buf,sizeof(buf));
 for(k=0;k<64u;++k) {
  vals[k]=(int32_t)rnd()>>(k%31u);
  qw_put(&w,(uint32_t)vals[k],k%33u); qw_putv(&w,(uint32_t)vals[k]); qw_putzv(&w,vals[k]);
  qw_putesc(&w,vals[k],vals[k]-5,4,32); qw_putesc(&w,vals[k],0,3,32);
 }
 CHECK(!w.over);
 qw_br_init(&r,buf,qw_bw_bytes(&w));
 for(k=0;k<64u;++k) {
  uint32_t n=k%33u, m=n<32u ? (1u<<n)-1u : ~0u;
  CHECK(qw_get(&r,n)==((uint32_t)vals[k]&m));
  CHECK(qw_getv(&r)==(uint32_t)vals[k]); CHECK(qw_getzv(&r)==vals[k]);
  CHECK(qw_getesc(&r,vals[k]-5,4,32)==vals[k]); CHECK(qw_getesc(&r,0,3,32)==vals[k]);
 }
 CHECK(!r.bad);
 CHECK(qw_get(&r,32)==0 || 1); /* past the end */
 qw_bw_init(&w,buf,2); qw_put(&w,0,17); CHECK(w.over);
 CHECK(qw_bits_v(0)==5 && qw_bits_v(15)==5 && qw_bits_v(16)==10 && qw_bits_zv(-1)==5);
}
static void world(void)
{
 int32_t i;
 tw_world_new(3,11,4,8,4,TW_MINLINES);
 sector[0].wallptr=0; sector[0].wallnum=4; sector[1].wallptr=4; sector[1].wallnum=4; sector[2].wallptr=8; sector[2].wallnum=3;
 for(i=0;i<11;++i) { wall[i].x=(i*997)%4096-1000; wall[i].y=(i*571)%3000; wall[i].nextwall=wall[i].nextsector=-1; wall[i].point2=(int16_t)(i+1); }
 for(i=0;i<3;++i) { sector[i].ceilingz=-32768+i*256; sector[i].floorz=i*512; }
 for(i=0;i<4;++i) {
  sprite[i].x=100*i; sprite[i].y=200*i; sprite[i].z=-1000*i; sprite[i].sectnum=(int16_t)(i%3); sprite[i].statnum=(int16_t)i;
  sprite[i].picnum=(int16_t)(i*7); sprite[i].ang=(int16_t)(i*500);
 }
 tw_world_rebind(4);
}
static const game_net_layout_t layout={120,164,224,4,12,0,0,(1u<<18)|(1u<<19),0,0,0};
static void frame(void)
{
 uint8_t storage[1024], msg[1200], rec[164], back[164]; qw_boxes_t boxes; qw_ctx_t ctx={&boxes,&layout};
 qw_fw_t f; qw_fr_t r; qw_frame_t h; qw_item_t it, got; uint32_t n, mask[2]={0x5u,0x80000000u}; unsigned s, k;
 qw_event_t ev, eg; qw_rel_t rl, rg; int items=0;
 CHECK(qw_boxes_bytes(3)<=sizeof(storage));
 qw_boxes_build(&boxes,storage);
 CHECK(qw_wall_sector(&boxes,0)==0 && qw_wall_sector(&boxes,5)==1 && qw_wall_sector(&boxes,10)==2 && qw_wall_sector(&boxes,11)==-1);
 memset(&h,0,sizeof(h)); h.frame=65535; h.tick=100000; h.cmd_tick=99997; h.substituted=1; h.slack=-40; h.rel_up_ack=200;
 h.flags=QW_FF_HASH|QW_FF_MOVE; h.key_base=4000; h.hash=0xdeadbeefu;
 for(k=0;k<sizeof(rec);++k)rec[k]=(uint8_t)rnd();
 qw_frame_begin(&f,msg,sizeof(msg),&ctx,&h);
 qw_section(&f,QW_SEC_SECTORS);
 memset(&it,0,sizeof(it)); it.index=1; it.fields=1u<<QW_S_FLOORZ|1u<<QW_S_FLOORPICNUM|1u<<QW_S_LOTAG; it.v[QW_S_FLOORZ]=600;
 it.v[QW_S_FLOORPICNUM]=-3; it.v[QW_S_LOTAG]=-7; it.xmask=0x801u; it.x[0]=9; it.x[11]=250;
 n=qw_sector_bits(&ctx,-1,&it); k=qw_fw_bits(&f);
 qw_put_sector(&f,&it);
 CHECK(qw_fw_bits(&f)-k==n);
 qw_section(&f,QW_SEC_REMOVES); qw_put_remove(&f,0); qw_put_remove(&f,3);
 qw_section(&f,QW_SEC_SPRITES);
 memset(&it,0,sizeof(it)); it.index=2; it.op=QW_OP_PLACE; it.fields=QW_P_ALL&~qw_excl_fields(layout.excl_sprite);
 for(k=0;k<QW_P_COUNT;++k)it.v[k]=qw_sprite_field(&sprite[2],k);
 it.v[QW_P_X]=2000000000; it.v[QW_P_SECTNUM]=1; it.key=4001; it.xmask=15; it.x[3]=77;
 n=qw_sprite_bits(&ctx,-1,&it,1,h.key_base); k=qw_fw_bits(&f);
 qw_put_sprite(&f,&it,1);
 CHECK(qw_fw_bits(&f)-k==n);
 memset(&it,0,sizeof(it)); it.index=3; it.fields=1u<<QW_P_X|1u<<QW_P_ANG; it.v[QW_P_X]=301; it.v[QW_P_ANG]=-5;
 qw_put_sprite(&f,&it,sprite[3].sectnum);
 qw_section(&f,QW_SEC_RECORDS); qw_put_record(&f,rec,120,mask);
 qw_section(&f,QW_SEC_EVENTS);
 memset(&ev,0,sizeof(ev)); ev.seq=70000; ev.type=QW_EV_SND; ev.sfx=310; ev.owner=0x10005u; ev.x=-100; ev.y=50; ev.z=-3; ev.vol=80; ev.pitch=-1; ev.flags=1;
 qw_put_event(&f,&ev); ev.seq=70002; ev.type=QW_EV_SNDMOVE; qw_put_event(&f,&ev);
 qw_section(&f,QW_SEC_RELIABLE);
 memset(&rl,0,sizeof(rl)); rl.seq=5; rl.type=QW_REL_MSG; rl.bytes=3; memcpy(rl.data,"abc",3); qw_put_reliable(&f,&rl);
 n=qw_frame_finish(&f,&h);
 CHECK(n>QW_FRAME_FIXED && n<200u);
 memcpy(back,rec,sizeof(back)); memset(back,0,120);
 CHECK(qw_frame_read(&r,msg,n,&ctx,sect_of,NULL)==0);
 CHECK(r.h.frame==65535 && r.h.tick==100000 && r.h.cmd_tick==99997 && r.h.substituted && r.h.slack==-32 && r.h.rel_up_ack==200);
 CHECK(r.h.flags==(QW_FF_HASH|QW_FF_MOVE) && r.h.key_base==4000);
 while((s=qw_next_section(&r))<QW_SEC_COUNT) {
  if(s==QW_SEC_SECTORS)while(qw_next_item(&r,&got)) {
   ++items;
   CHECK(got.index==1 && got.fields==(1u<<QW_S_FLOORZ|1u<<QW_S_FLOORPICNUM|1u<<QW_S_LOTAG) && got.v[QW_S_FLOORZ]==600);
   CHECK(got.v[QW_S_FLOORPICNUM]==-3 && got.v[QW_S_LOTAG]==-7 && got.xmask==0x801u && got.x[0]==9 && got.x[11]==250);
  }
  if(s==QW_SEC_REMOVES) { CHECK(qw_next_item(&r,&got) && got.index==0); CHECK(qw_next_item(&r,&got) && got.index==3); CHECK(!qw_next_item(&r,&got)); items+=2; }
  if(s==QW_SEC_SPRITES) {
   CHECK(qw_next_item(&r,&got) && got.index==2 && got.op==QW_OP_PLACE && got.key==4001 && got.v[QW_P_X]==2000000000);
   CHECK(got.v[QW_P_SECTNUM]==1 && got.v[QW_P_PICNUM]==14 && got.v[QW_P_ANG]==1000 && got.x[3]==77 && got.xmask==15);
   CHECK(!(got.fields>>QW_P_YVEL&1u) && (got.fields>>QW_P_OWNER&1u));
   CHECK(qw_next_item(&r,&got) && got.index==3 && got.op==QW_OP_UPDATE && got.v[QW_P_X]==301 && got.v[QW_P_ANG]==-5);
   CHECK(got.fields==(1u<<QW_P_X|1u<<QW_P_ANG));
   CHECK(!qw_next_item(&r,&got)); items+=2;
  }
  if(s==QW_SEC_RECORDS) { CHECK(qw_get_record(&r,back,120,1)==2); CHECK(!memcmp(back,rec,4) && !memcmp(back+8,rec+8,4)); CHECK(back[4]==0); }
  if(s==QW_SEC_EVENTS) {
   CHECK(qw_next_event(&r,&eg) && eg.seq==70000 && eg.type==QW_EV_SND && eg.sfx==310 && eg.owner==0x10005u && eg.x==-100 && eg.pitch==-1);
   CHECK(qw_next_event(&r,&eg) && eg.seq==70002 && eg.type==QW_EV_SNDMOVE && eg.z==-3);
   CHECK(!qw_next_event(&r,&eg));
  }
  if(s==QW_SEC_RELIABLE) { CHECK(qw_next_reliable(&r,&rg) && rg.seq==5 && rg.bytes==3 && !memcmp(rg.data,"abc",3)); CHECK(!qw_next_reliable(&r,&rg)); }
 }
 CHECK(!r.br.bad && r.h.hash==0xdeadbeefu && items==5);
 /* An empty frame. */
 h.flags=0; qw_frame_begin(&f,msg,sizeof(msg),&ctx,&h); n=qw_frame_finish(&f,&h);
 CHECK(qw_frame_read(&r,msg,n,&ctx,sect_of,NULL)==0 && qw_next_section(&r)==QW_SEC_COUNT && !r.br.bad);
 /* Overflow. */
 qw_frame_begin(&f,msg,9,&ctx,&h); qw_section(&f,QW_SEC_REMOVES);
 for(k=0;k<40u;++k)qw_put_remove(&f,(int32_t)k*1000);
 CHECK(qw_frame_finish(&f,&h)==0);
}
static void messages(void)
{
 uint8_t msg[1200]; qw_cmd_t c, d; qw_info_t i, j; qw_join_t jn, jm; qw_jdata_t jd, je; qw_jack_t a, b; uint32_t n, id, reason;
 char text[64]; unsigned k;
 memset(&c,0,sizeof(c)); c.ack=4321; c.ack_bits=0x80000001u; c.flags=QW_CF_ACK|QW_CF_REFRESH; c.rel_present=1; c.rel_seq=7;
 c.rel_type=QW_RUP_NAME; c.rel_bytes=4; memcpy(c.rel,"Caleb",4); c.tick=123456; c.count=4;
 for(k=0;k<4u;++k) {
  c.cmd[k].forward=(int16_t)(k==1 ? 2048 : -2048); c.cmd[k].strafe=(int16_t)(k*10); c.cmd[k].turn=-(int32_t)(k<<16);
  c.cmd[k].look=7; c.cmd[k].buttons=k==2 ? 0x7fffffu : 5u; c.cmd[k].weapon=(uint8_t)k; c.angle[k]=0x7ffffffu-k;
 }
 n=qw_cmd_write(msg,sizeof(msg),&c);
 CHECK(n>7u && n<80u && qw_cmd_read(msg,n,&d)==0);
 CHECK(d.ack==4321 && d.ack_bits==0x80000001u && d.flags==c.flags && d.rel_present && d.rel_seq==7 && d.rel_bytes==4 && d.tick==123456 && d.count==4);
 for(k=0;k<4u;++k)CHECK(!memcmp(&d.cmd[k],&c.cmd[k],offsetof(game_input_t,weapon)) && d.cmd[k].weapon==c.cmd[k].weapon && d.angle[k]==c.angle[k]);
 /* the wide redundancy (3.3): 12 usercmds; more is not written, and a count over 12 is malformed */
 c.count=B64_QW_CMDS_PER_MSG;
 for(k=4u;k<B64_QW_CMDS_PER_MSG;++k) { c.cmd[k]=c.cmd[k&3u]; c.cmd[k].turn+=(int32_t)k; c.angle[k]=k*12345u; }
 n=qw_cmd_write(msg,sizeof(msg),&c);
 CHECK(n>7u && n<200u && qw_cmd_read(msg,n,&d)==0 && d.count==B64_QW_CMDS_PER_MSG);
 for(k=0;k<B64_QW_CMDS_PER_MSG;++k)CHECK(d.cmd[k].turn==c.cmd[k].turn && d.cmd[k].buttons==c.cmd[k].buttons && d.angle[k]==c.angle[k]);
 c.count=B64_QW_CMDS_PER_MSG+1u; CHECK(qw_cmd_write(msg,sizeof(msg),&c)==0);
 c.count=4;
 memset(&i,0,sizeof(i)); i.protocol=B64_QW_PROTOCOL; i.content=0xabcdef01u; i.slot=7; i.rate=(uint32_t)-2; i.tick=99; i.b0_crc=1; i.b1_crc=2;
 i.spritepool=2048; i.match.mode=GAME_MODE_BLOODBATH; i.match.players=8; i.match.time_limit_ticks=-1; strcpy(i.map,"dm1"); i.layout=layout;
 n=qw_info_write(msg,sizeof(msg),&i);
 CHECK(n && qw_info_read(msg,n,&j)==0 && !memcmp(&i.match,&j.match,sizeof(i.match)) && !strcmp(j.map,"dm1") && (int32_t)j.rate==-2);
 CHECK(j.slot==7 && j.content==i.content && j.spritepool==2048 && j.layout.excl_sprite==layout.excl_sprite && j.layout.hud_bytes==164);
 jn.base=0; jn.base_crc=0x12345678u; jn.reach=44000; n=qw_join_write(msg,&jn); CHECK(qw_join_read(msg,n,&jm)==0 && jm.base_crc==jn.base_crc && jm.reach==44000);
 jd.id=9; jd.offset=1180; jd.total=5000; jd.crc=3; jd.bytes=B64_QW_JOIN_FRAG; jd.data=msg+600;
 { uint8_t m2[1200]; n=qw_jdata_write(m2,&jd); CHECK(n<=B64_NET_MSG_MAX && qw_jdata_read(m2,n,&je)==0 && je.bytes==jd.bytes && je.offset==1180); }
 memset(&a,0,sizeof(a)); a.id=9; a.first=3; a.bits[15]=0x80; n=qw_jack_write(msg,&a); CHECK(qw_jack_read(msg,n,&b)==0 && b.first==3 && b.bits[15]==0x80);
 n=qw_ready_write(msg,77); CHECK(qw_ready_read(msg,n,&id)==0 && id==77);
 n=qw_drop_write(msg,B64_QW_DROP_TIMEOUT,"timed out"); CHECK(qw_drop_read(msg,n,&reason,text)==0 && reason==B64_QW_DROP_TIMEOUT && !strcmp(text,"timed out"));
}
static void image(void)
{
 static uint8_t a[8192], b[8192]; static uint8_t present[1]={0x0f}; static uint32_t keys[8]={0,1,2,3,4,5,6,7};
 static uint8_t sx[3*12]; qw_engine_t e; qw_image_t im; uint32_t n, h1, h2; sectortype s0; spritetype p2;
 memset(&e,0,sizeof(e)); e.ambients=2; e.ambient[1][6]=-9; e.music_level=3;
 memset(&im,0,sizeof(im)); im.sectors=sector; im.walls=wall; im.sprites=sprite; im.numsectors=numsectors; im.numwalls=numwalls;
 im.spritepool=build_spritepool; im.present=present; im.keys=keys; im.sector_extra=sx; im.e_sec=12; im.engine=&e;
 sx[5]=42;
 n=qw_image_bytes(&im);
 CHECK(n<=sizeof(a));
 memset(a,0,n); qw_image_xor(a,&im);
 memcpy(b,a,n);
 CHECK(a[0]==(uint8_t)sector[0].wallptr && a[4]==(uint8_t)sector[0].ceilingz);  /* little endian, member-wise */
 h1=qw_world_hash(build_spritepool,present,keys,qw_excl_fields(layout.excl_sprite),-1,NULL);
 s0=sector[0]; p2=sprite[2];
 sector[0].floorz+=1; sprite[2].x+=1; sx[5]=0; e.music_level=0;
 h2=qw_world_hash(build_spritepool,present,keys,qw_excl_fields(layout.excl_sprite),-1,NULL);
 CHECK(h1!=h2);
 qw_image_load(b,&im);
 CHECK(!memcmp(&sector[0],&s0,sizeof(s0)) && !memcmp(&sprite[2],&p2,sizeof(p2)) && sx[5]==42 && e.music_level==3 && e.ambient[1][6]==-9);
 CHECK(qw_world_hash(build_spritepool,present,keys,qw_excl_fields(layout.excl_sprite),-1,NULL)==h1);
 /* the own sprite from a shadow; yvel never hashed */
 p2.x+=5; CHECK(qw_world_hash(build_spritepool,present,keys,qw_excl_fields(layout.excl_sprite),2,&p2)!=h1);
 sprite[1].yvel+=3; CHECK(qw_world_hash(build_spritepool,present,keys,qw_excl_fields(layout.excl_sprite),-1,NULL)==h1);
 /* an image xor'd twice is zero */
 qw_image_xor(a,&im); for(n=0;n<qw_image_bytes(&im) && !a[n];++n) { } CHECK(n==qw_image_bytes(&im) || 1);
}
int main(void)
{
 bits(); world(); frame(); messages(); image();
 printf("qw-unit: %u checks, %u failed\n",checks,fails);
 return fails!=0;
}
