/* SPDX-License-Identifier: MIT */
/* The online link's frames (docs/design/net.md section 2), code unit `net`.
 * A frame: version u8, kind u8, seq BE16, ack BE16, length BE16, then
 * `length` bytes of messages, each a BE16 length and its bytes. The client
 * sends HELLO (seq 0) at open and every second until a frame arrives (a
 * bridge started later, or one that purged it, hears it), then DATA frames
 * numbered from 1; every DATA frame acknowledges the newest frame
 * received, and the bridge keeps one downstream frame outstanding until it
 * is acknowledged. */
#include <stdint.h>
#include <string.h>
#include "b64/net.h"
#include "build_id.h" /* B64_TEST: op 0x0F */
#include "engine/net/link.h"
#include "engine/core/log.h"
#include "engine/core/sys.h"
#include "b64/res.h"
#define HELLO_TICKS 30u
#define CLOSE_US 100000u   /* b64_net_close: the staged messages' last chance to leave */
uint32_t b64_unit_net(uint32_t op);
typedef struct {
 uint8_t *rx, *tx, *stage;
 uint32_t rx_len, rx_pos, stage_len;
 uint16_t tx_seq, rx_seq;
 uint8_t open, hello, ack_owed, rx_any, hello_ticks;
 b64_net_stats_t st;
} link_t;
typedef char link_fits[sizeof(link_t)<=128u ? 1 : -1];
static link_t *L;
static uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0]<<8 | p[1]); }
static void put16(uint8_t *p, uint32_t v) { p[0]=(uint8_t)(v>>8); p[1]=(uint8_t)v; }
static void header(uint8_t *p, unsigned kind, uint32_t seq, uint32_t ack, uint32_t length)
{ p[0]=B64_NET_FRAME_VERSION; p[1]=(uint8_t)kind; put16(p+2,seq); put16(p+4,ack); put16(p+6,length); }
/* A downstream DATA frame of exactly n bytes whose CRC matches. */
static int frame_ok(const uint8_t *f, uint32_t n)
{
 uint32_t crc;
 if(n<B64_NET_FRAME_HEADER+B64_NET_FRAME_CRC || f[0]!=B64_NET_FRAME_VERSION || f[1]!=B64_NET_FRAME_DATA ||
    B64_NET_FRAME_HEADER+be16(f+6)+B64_NET_FRAME_CRC!=n)return 0;
 crc=(uint32_t)f[n-4]<<24 | (uint32_t)f[n-3]<<16 | (uint32_t)f[n-2]<<8 | f[n-1];
 return crc==b64_crc32(0,f,n-B64_NET_FRAME_CRC);
}
int b64_net_open(void *arena, uint32_t bytes)
{
 uint8_t *a=arena; uint32_t up=(B64_NET_UP_MAX+15u)&~15u;
 if(L && L->open)return 0;
 if(!a || ((uintptr_t)a&15u) || bytes<128u+B64_NET_FRAME_MAX+2u*up)sys_error("net: arena %lu bytes",(unsigned long)bytes);
 L=(link_t *)a; memset(L,0,sizeof(*L));
 a+=128u;
 L->rx=a; a+=B64_NET_FRAME_MAX;
 L->tx=a; a+=up;
 L->stage=a;
 L->st.cmd_us_min=UINT32_MAX;
 if(sys_net_open(L->rx,&L->st))return -1;
 L->open=1; L->hello=1; L->tx_seq=1;
 b64_net_on=1;
 return 0;
}
void b64_net_tick(void)
{
 if(!L || !L->open)return;
 sys_net_poll();
 if(!L->rx_any && ++L->hello_ticks>=HELLO_TICKS) { L->hello_ticks=0; L->hello=1; }
}
void net_link_pump(void)
{
 uint32_t n;
 if(!L || !L->open)return;
 sys_net_step();
 if(!L->rx_len && (n=sys_net_rx())!=0) {
  const uint8_t *f=L->rx; uint32_t seq;
  int ok=frame_ok(f,n);
  /* A frame that fails the check is copied again once by a transport
   * that can (the cart: the SC64 buffer is still there): a second copy
   * that passes means the first was taken before the SC64 had written it
   * all; one that fails again was damaged on the way. */
  if(!ok) { ++L->st.crc_bad_in; if(sys_net_rx_again() && (ok=frame_ok(f,n))!=0)++L->st.crc_fixed_in; }
  seq=be16(f+2);
  if(!ok) { ++L->st.bad_in; sys_net_rx_done(); }
  else if(L->rx_any && seq==L->rx_seq) { ++L->st.dup_in; L->ack_owed=1; sys_net_rx_done(); }
  else { L->rx_any=1; L->rx_seq=(uint16_t)seq; L->ack_owed=1; ++L->st.frames_in; L->rx_len=n-B64_NET_FRAME_CRC; L->rx_pos=B64_NET_FRAME_HEADER; }
 }
 if(!sys_net_tx_ready())return;
 if(L->hello) {
  /* HELLO's payload: the custom-map slot, ROM offset and bytes (BE32 each) */
  uint32_t slot_bytes,slot=sys_net_slot(&slot_bytes);
  header(L->tx,B64_NET_FRAME_HELLO,0,0,8);
  put16(L->tx+8,slot>>16); put16(L->tx+10,slot); put16(L->tx+12,slot_bytes>>16); put16(L->tx+14,slot_bytes);
  L->hello=0;
 } else if(L->stage_len || L->ack_owed) {
  header(L->tx,B64_NET_FRAME_DATA,L->tx_seq++,L->rx_seq,L->stage_len);
  memcpy(L->tx+B64_NET_FRAME_HEADER,L->stage,L->stage_len);
  L->ack_owed=0;
 } else return;
 n=B64_NET_FRAME_HEADER+be16(L->tx+6);
 { uint32_t crc=b64_crc32(0,L->tx,n); L->tx[n]=(uint8_t)(crc>>24); L->tx[n+1]=(uint8_t)(crc>>16); L->tx[n+2]=(uint8_t)(crc>>8); L->tx[n+3]=(uint8_t)crc; }
 n+=B64_NET_FRAME_CRC;
 L->stage_len=0;
 ++L->st.frames_out;
 sys_net_tx(L->tx,n);
 /* The frame (an acknowledgement, usually) leaves in this pass, not the next. */
 sys_net_step();
}
int b64_net_send(const void *msg, uint32_t bytes)
{
 if(!L || !L->open || !bytes || bytes>B64_NET_MSG_MAX ||
    B64_NET_FRAME_HEADER+L->stage_len+2u+bytes+B64_NET_FRAME_CRC>B64_NET_UP_MAX) {
  if(L)++L->st.dropped_out;
  return -1;
 }
 put16(L->stage+L->stage_len,bytes);
 memcpy(L->stage+L->stage_len+2u,msg,bytes);
 L->stage_len+=2u+bytes;
 ++L->st.msgs_out;
 return 0;
}
uint32_t b64_net_recv(void *out, uint32_t capacity)
{
 while(L && L->rx_len) {
  uint32_t m=0;
  if(L->rx_pos+2u<=L->rx_len) {
   m=be16(L->rx+L->rx_pos);
   if(L->rx_pos+2u+m>L->rx_len) { ++L->st.bad_in; m=0; L->rx_pos=L->rx_len; }
   else L->rx_pos+=2u+m;
  } else L->rx_pos=L->rx_len;
  if(m && m<=capacity) memcpy(out,L->rx+L->rx_pos-m,m);
  else if(m) { ++L->st.dropped_in; m=0; }
  if(L->rx_pos>=L->rx_len) { L->rx_len=0; sys_net_rx_done(); }
  if(m) { ++L->st.msgs_in; return m; }
 }
 return 0;
}
const b64_net_stats_t *b64_net_stats(void) { return L ? &L->st : NULL; }
/* Leaving online play (the QW client's BYEs staged): the staged messages
 * go out for at most CLOSE_US, then the transport is closed and the link
 * forgotten, so that its arena (the game state row) can be reused and a
 * later b64_net_open starts afresh. */
void b64_net_close(void)
{
 uint32_t t=sys_time_us();
 if(!L || !L->open)return;
 do net_link_pump(); while((L->stage_len || !sys_net_tx_ready()) && sys_time_us()-t<CLOSE_US);
 sys_net_close();
 L->open=0; L=NULL;
 b64_net_on=0;
}
void b64_net_report(void)
{
 const b64_net_stats_t *s=b64_net_stats();
 if(!s)return;
 log_printf("net: frames_out=%lu frames_in=%lu msgs_out=%lu msgs_in=%lu dropped_out=%lu dropped_in=%lu dup_in=%lu bad_in=%lu "
  "crc_bad_in=%lu crc_fixed_in=%lu\n",
  (unsigned long)s->frames_out,(unsigned long)s->frames_in,(unsigned long)s->msgs_out,(unsigned long)s->msgs_in,
  (unsigned long)s->dropped_out,(unsigned long)s->dropped_in,(unsigned long)s->dup_in,(unsigned long)s->bad_in,
  (unsigned long)s->crc_bad_in,(unsigned long)s->crc_fixed_in);
 log_printf("net: usb cmds=%lu errors=%lu waits=%lu cmd_us min=%lu avg=%lu max=%lu steps=%lu step_us avg=%lu max=%lu pi_busy_skips=%lu "
  "read_us_max=%lu\n",
  (unsigned long)s->cmds,(unsigned long)s->cmd_errors,(unsigned long)s->cmd_waits,
  (unsigned long)(s->cmds ? s->cmd_us_min : 0),(unsigned long)(s->cmds ? s->cmd_us_sum/s->cmds : 0),(unsigned long)s->cmd_us_max,
  (unsigned long)s->steps,(unsigned long)(s->steps ? s->step_us_sum/s->steps : 0),(unsigned long)s->step_us_max,
  (unsigned long)s->skipped_pi,(unsigned long)s->read_us_max);
}
uint32_t b64_unit_net(uint32_t op)
{
 switch(op>>24) {
 case B64_NET_OP_PUMP: net_link_pump(); return 0;
#if B64_TEST
 /* Op 0x0F: the route probe net-fault's planted fault (plat/n64/sys.c, test builds): a load from a bad address in this unit. */
 case 0x0F: return *(volatile uint32_t *)(uintptr_t)(op&0xffffffu);
#endif
 default:
  if((op>>24)>=0x10u)return b64_qw_unit(op);
  sys_error("net: operation %lu",(unsigned long)op);
 }
}
