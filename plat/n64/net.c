/* SPDX-License-Identifier: MIT */
/* The online link's transport on the cart: SummerCart64 USB
 * (docs/design/net.md section 3; the SC64's public interface: registers at
 * 0x1FFF0000, an 8 KiB buffer at 0x1FFE0000, N64 commands u m U M). Code
 * unit `net`. Not libdragon's usb.c: that one stages data in the top 8 MiB
 * of the ROM window, which this cart's data uses.
 *
 * A step (one per main-loop pass) goes on through commands, state changes
 * and copies (a whole frame each way), at most STEP_WORK pieces, and ends
 * at a command the SC64 is still busy with or when nothing is left to do:
 * a frame each way is one step, so the link keeps up when the main loop
 * makes one pass a tick. engine/io keeps at most one ROM piece in flight,
 * launched from the main loop (plat/n64/save.c); a step that finds one in
 * flight waits it out, so the link goes ahead of engine/io's next piece.
 * A command's status register is read back for at most CMD_WAIT_US: the
 * real SC64 answers in 70-190 us (M64, 2026-12-04; ares at once), and a
 * command left to the next pass cost a whole pass each, 6-10 passes a
 * frame, which in heavy play fell below the server's 30 frames a second
 * (net.md 3.6). After `m`, `u` is repeated at once for READ_WAIT_US, then
 * at most every RETRY_US, as `U` is. Every write waits out its own PI
 * cycle, so the PI is idle when the step returns.
 *
 * The buffer moves by PI DMA on the SC64 (4,080 B in 845 us against
 * 4,478 us by CPU words on the M64) and by CPU word accesses where the
 * buffer does not answer DMA: ares' SC64 model answers 32-bit accesses
 * only (its DMA path, 16-bit, reads open bus). sys_net_open probes which.
 * The receive half is 0x1FFE0000, the send half 0x1FFE1000.
 *
 * Send first: `U` until the previous packet has left (bit 31 clear), the
 * words copied in, `M`. Receive: `u` at every step that finds nothing
 * else to do, at most every RETRY_US (the main loop pumps every pass, so
 * the USB-pending bit is read every pass, not once a tick), and at once
 * after sys_net_poll (the tick's); a pending packet's length is
 * DATA1 and its datatype DATA0's low byte (DATA0 bit 31 means "read DMA
 * running" on the SC64 but "packet pending" in ares, so it decides nothing
 * before `m`). `m` moves it into the buffer's receive half; `u` again
 * until bit 31 is clear; then the frame is copied out once. The SC64
 * controller (firmware v2.20.2, usb.c) answers `m` at once, setting its
 * read length; it moves the packet from the USB FIFO by DMA and clears
 * the length, which is `u`'s bit 31, only when that DMA reports not busy:
 * bit 31 clear, read after `u` itself has finished (CMD_BUSY clear: the
 * controller writes DATA0/1 before it clears CMD_BUSY), means the whole
 * frame is in the buffer. In ares bit 31 clears at once, as the bridge
 * sends nothing new before this frame is acknowledged. Every frame
 * carries a CRC (net.md 2.2), checked by the link: a frame that fails is
 * copied once more (sys_net_rx_again), which tells an early copy (the
 * second passes) from damage on the way. A send may run while the read
 * waits. A packet longer than the receive half is read (so the SC64 lets
 * it go) and dropped; the bridge sends the frame again when no
 * acknowledgement comes. */
#include <stdint.h>
#include <string.h>
#include "b64/net.h"
#include "engine/net/link.h"
#include "engine/core/sys.h"
#include <dma.h>
#include <n64sys.h>
#define REG(o) ((volatile uint32_t *)(0xBFFF0000u+(o)))
#define SCR REG(0x00)
#define DATA0 REG(0x04)
#define DATA1 REG(0x08)
#define IDENT REG(0x0C)
#define KEY REG(0x10)
#define BUF_PI 0x1FFE0000u
#define BUF ((volatile uint32_t *)0xBFFE0000u)
#define RX_OFF 0x0000u
#define TX_OFF 0x1000u
#define PI_STAT ((volatile uint32_t *)0xA4600010u)
#define PI_BUSY 0x3u               /* DMA busy | IO busy */
#define CMD_BUSY 0x80000000u
#define CMD_ERROR 0x40000000u
#define USB_BUSY 0x80000000u
#define SC64_ID 0x53437632u        /* "SCv2" */
#define STEP_WORK 32u              /* pieces of work per step, at most */
#define RETRY_US 500u
#define CMD_WAIT_US 400u           /* a command's SCR read back for at most this long */
#define READ_WAIT_US 3000u         /* `u` repeated at once for this long after `m` */
#define AGAIN_US 2000u             /* sys_net_rx_again: the wait before the second copy */
enum { J_NONE, J_POLL, J_READ, J_READ_DONE, J_SENT, J_WRITE };
static struct {
 uint8_t present, dma, job, poll, reread, rx_bad, rx_ready, rx_copy, tx_have, tx_copy, tx_inflight;
 uint32_t t0, rx_len, tx_len, reread_t0, sent_t0, poll_t0, read_t0;
 uint8_t *rx; const uint8_t *tx; b64_net_stats_t *st;
} n;
static void settle(void) { while(*PI_STAT & PI_BUSY) { } }
static void wr(volatile uint32_t *r, uint32_t v) { settle(); *r=v; settle(); }
static uint32_t rd(volatile uint32_t *r) { settle(); return *r; }
/* SCR, read back until CMD_BUSY clears or CMD_WAIT_US pass. */
static uint32_t scr_wait(void)
{
 uint32_t t=sys_time_us(), scr;
 while(((scr=rd(SCR))&CMD_BUSY) && sys_time_us()-t<CMD_WAIT_US) { }
 return scr;
}
/* One PI DMA between RDRAM (8-byte aligned, whole cache lines owned by the
 * caller) and the buffer, waited out: libdragon's queue is empty here
 * (engine/io's one piece has ended), so it starts at once. */
static void dma_buf(void *ram, uint32_t pi, uint32_t bytes, int to_buf)
{
 uint32_t even=(bytes+1u)&~1u, lines=(even+15u)&~15u;
 uint64_t t;
 if(to_buf) { data_cache_hit_writeback(ram,lines); t=dma_write_raw_async(ram,pi,even); }
 else { data_cache_hit_writeback_invalidate(ram,lines); t=dma_read_raw_async(ram,pi,even); }
 dma_wait_finished(t);
}
/* Does the buffer answer PI DMA both ways? 16 bytes at the start of the
 * receive half, written and read back each way. */
static int dma_probe(void)
{
 static uint32_t v[4] __attribute__((aligned(16)));
 wr(BUF,0x5A5AC3C3u); wr(BUF+1u,0x0F1E2D3Cu);
 v[0]=v[1]=0; dma_buf(v,BUF_PI,8u,0);
 if(v[0]!=0x5A5AC3C3u || v[1]!=0x0F1E2D3Cu)return 0;
 v[2]=0xA55A3CC3u; v[3]=0xC3D2E1F0u; dma_buf(v+2,BUF_PI+8u,8u,1);
 return rd(BUF+2u)==0xA55A3CC3u && rd(BUF+3u)==0xC3D2E1F0u;
}
int sys_net_open(uint8_t *rx, b64_net_stats_t *stats)
{
 memset(&n,0,sizeof(n));   /* a session after a closed one starts afresh */
 n.rx=rx; n.st=stats;
 /* Unlock (the registers read 0 until then); a cart without the SC64
  * ignores these writes above its ROM. */
 wr(KEY,0); wr(KEY,0x5F554E4Cu); wr(KEY,0x4F434B5Fu);
 n.present=rd(IDENT)==SC64_ID;
 if(n.present)n.dma=(uint8_t)dma_probe();
 return n.present ? 0 : -1;
}
static void done(uint32_t scr);
static void issue(uint8_t job, uint32_t cmd, uint32_t a0, uint32_t a1)
{
 uint32_t scr;
 wr(DATA0,a0); wr(DATA1,a1);
 n.job=job; n.t0=sys_profile_ticks();
 wr(SCR,cmd);
 ++n.st->cmds;
 scr=scr_wait();
 if(scr&CMD_BUSY)++n.st->cmd_waits; else done(scr);
}
/* The command of the current job has finished. */
static void done(uint32_t scr)
{
 uint32_t us=sys_profile_us(sys_profile_ticks()-n.t0), job=n.job, d0, d1;
 n.job=J_NONE;
 if(us<n.st->cmd_us_min)n.st->cmd_us_min=us;
 if(us>n.st->cmd_us_max)n.st->cmd_us_max=us;
 n.st->cmd_us_sum+=us;
 if(scr&CMD_ERROR) { ++n.st->cmd_errors; return; }
 switch(job) {
 case J_POLL:
  if(!(d1=rd(DATA1)&0xFFFFFFu))return;
  d0=rd(DATA0);
  /* Longer than a frame (never from our bridge): read into the receive
   * half only, then dropped. The datatype decides nothing: the frame's
   * own header is checked after the copy (net.md 3.6, the M64 join). */
  (void)d0;
  n.rx_bad=d1>B64_NET_FRAME_MAX;
  n.rx_len=d1;
  n.read_t0=sys_time_us();
  issue(J_READ,'m',BUF_PI+RX_OFF,d1>TX_OFF-RX_OFF ? TX_OFF-RX_OFF : d1);
  return;
 case J_READ:
  issue(J_READ_DONE,'u',0,0);
  return;
 case J_READ_DONE:
  if(rd(DATA0)&USB_BUSY) { n.reread=1; n.reread_t0=sys_time_us(); return; }
  { uint32_t us=sys_time_us()-n.read_t0; if(us>n.st->read_us_max)n.st->read_us_max=us; }
  if(n.rx_bad) { ++n.st->bad_in; return; }
  n.rx_copy=1;
  return;
 case J_SENT:
  if(rd(DATA0)&USB_BUSY)n.sent_t0=sys_time_us();
  else n.tx_inflight=0;
  return;
 case J_WRITE:
  n.tx_inflight=1; n.tx_have=0;
  return;
 }
}
/* The receive half's frame into rx. */
static void copy_rx(void)
{
 uint32_t i, words=(n.rx_len+3u)/4u;
 if(n.dma)dma_buf(n.rx,BUF_PI+RX_OFF,n.rx_len,0);
 else for(i=0;i<words;++i) { uint32_t w=rd(BUF+RX_OFF/4u+i); memcpy(n.rx+4u*i,&w,4); }
}
/* One piece of a step's work: 1 = a command that finished, a state change
 * or a copy (the step goes on), 2 = the SC64 still busy (the step ends),
 * 0 = nothing to do now. A step serves both directions: when the main loop
 * passes are long (a heavy tick and draw, down to one pass a tick), a step
 * that did one direction only starved the other, and the bridge sends
 * nothing down until an upstream frame acknowledges the last one. The send
 * half and the read DMA are independent: a send goes on while a read
 * finishes. */
static int work(void)
{
 if(n.job!=J_NONE) {
  uint32_t scr=scr_wait();
  if(scr&CMD_BUSY) { ++n.st->cmd_waits; return 2; }
  done(scr);
  return n.job==J_NONE ? 1 : 2;
 }
 if(n.rx_copy) {
  copy_rx();
  n.rx_copy=0; n.rx_ready=1;
  return 1;
 }
 if(n.tx_copy) {
  uint32_t i, words=(n.tx_len+3u)/4u;
  if(n.dma)dma_buf((void *)n.tx,BUF_PI+TX_OFF,n.tx_len,1);
  else for(i=0;i<words;++i) { uint32_t w; memcpy(&w,n.tx+4u*i,4); wr(BUF+TX_OFF/4u+i,w); }
  n.tx_copy=0;
  issue(J_WRITE,'M',BUF_PI+TX_OFF,(uint32_t)B64_NET_USB_TYPE<<24 | n.tx_len);
  return n.job==J_NONE ? 1 : 2;
 }
 if(n.tx_have && !n.tx_inflight) { n.tx_copy=1; return 1; }
 if(n.tx_have && n.tx_inflight && sys_time_us()-n.sent_t0>=RETRY_US) { issue(J_SENT,'U',0,0); return n.job==J_NONE ? 1 : 2; }
 if(n.reread) {
  uint32_t now=sys_time_us();
  if(now-n.read_t0>=READ_WAIT_US && now-n.reread_t0<RETRY_US)return 0;
  n.reread=0; issue(J_READ_DONE,'u',0,0);
  return n.job==J_NONE ? 1 : 2;
 }
 if(!n.rx_ready && (n.poll || sys_time_us()-n.poll_t0>=RETRY_US)) {
  n.poll=0; n.poll_t0=sys_time_us(); issue(J_POLL,'u',0,0);
  return n.job==J_NONE ? 1 : 2;
 }
 return 0;
}
void sys_net_step(void)
{
 uint32_t t=sys_profile_ticks(), us, i=0;
 int r;
 if(!n.present)return;
 if(*PI_STAT & PI_BUSY) { ++n.st->skipped_pi; settle(); }
 while((r=work())==1 && ++i<STEP_WORK) { }
 if(!r && !i)return;
 us=sys_profile_us(sys_profile_ticks()-t);
 ++n.st->steps; n.st->step_us_sum+=us;
 if(us>n.st->step_us_max)n.st->step_us_max=us;
}
void sys_net_poll(void) { n.poll=n.present; }
int sys_net_tx_ready(void) { return n.present && !n.tx_have; }
void sys_net_tx(const uint8_t *frame, uint32_t bytes) { n.tx=frame; n.tx_len=bytes; n.tx_have=1; }
uint32_t sys_net_rx(void) { return n.rx_ready ? n.rx_len : 0; }
void sys_net_rx_done(void) { n.rx_ready=0; }
int sys_net_rx_again(void)
{
 uint32_t t=sys_time_us();
 if(!n.present || !n.rx_ready)return 0;
 while(sys_time_us()-t<AGAIN_US) { }
 settle();
 copy_rx();
 return 1;
}
/* A command still running finishes first (bounded): an `m` landing in the
 * buffer later would be nobody's. */
void sys_net_close(void)
{
 uint32_t t=sys_time_us();
 if(!n.present)return;
 while(n.job!=J_NONE && (rd(SCR)&CMD_BUSY) && sys_time_us()-t<10000u) { }
 memset(&n,0,sizeof(n));
}
/* The status words at 0x1FFE1C00, in the send half past the largest
 * upstream frame (B64_NET_UP_MAX): bridge.py reads them over USB. */
void sys_net_status(const uint32_t *words, uint32_t count)
{
 uint32_t i;
 if(!n.present || count>B64_NET_STATUS_WORDS)return;
 for(i=0;i<count;++i)wr(BUF+0x1C00u/4u+i,words[i]);
}
/* The SC64's memory behind the ROM image (engine/core/sys.h). */
uint32_t sys_net_slot(uint32_t *bytes) { return sys_slot(bytes); }
