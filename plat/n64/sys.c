/* SPDX-License-Identifier: MIT */
/* Ported from MIT tr64 fee7054 (platform mechanisms originally from ac3n64
 * 04134cc). */
#include <libdragon.h>
#include <stdarg.h>
#include <string.h>
#include <unistd.h>
#include "b64/mem.h"
#include "b64/io.h"
#include <stdlib.h>
#include "b64/route.h"
#include "b64/code.h"
#include "engine/core/sys.h"
#include "engine/core/frame.h"
#include "engine/core/fmt.h"
#include "engine/core/log.h"
#include "plat/n64/harness.h"
#include "build_id.h"
#include "plat/n64/fatal.h"
#include "b64/gpu.h"
#include "plat/n64/gpu.h"
#include "plat/n64/surfaces.h"
extern char __bss_end[];
extern uintptr_t sys_fb_base(void),sys_stack_base(void);
static surface_t *last;
#ifdef B64_FBRING
/* Diagnostic builds (make B64_FBRING=1): online play's frames, each as it
 * is shown, into a ring in the SummerCart64's SDRAM above the cart (from
 * the cart's content end rounded up to 1 MiB to the SC64's save area at
 * 0x3FE0000, slots of FR_SLOT bytes: the picture, then 8 header words:
 * magic, seq, time us, width << 16 | height, stride, ring base, frame_us,
 * slots), written by PI DMA after the frame has finished.
 * The SC64's ROM writes are enabled by its config command (id 1). START
 * freezes the ring: the frames before it stay for tools/net/fbring.py
 * (`sc64deployer dump` after the session). Coexists with the online
 * link's bridge: the link moves its frames through the SC64's buffer,
 * this ring goes to SDRAM. */
#include "engine/net/link.h"
#include "b64/in.h"
#define FR_SLOT 0x28000u
/* Initialized (in .data): a new .bss byte can move the resident image's
 * .bss by its 8 KiB step. state: 2 not set up, 1 recording, -1 off. */
static struct { uint32_t head[8]; int32_t state; uint32_t frozen, seq, last_us, base, slots; } fr __attribute__((aligned(16)))={{0},2,0,0,0,0,0};
static void fr_settle(void) { while(*(volatile uint32_t *)0xA4600010u&3u) { } }
static void fr_frame(const surface_t *s)
{
 volatile uint32_t *scr=(volatile uint32_t *)0xBFFF0000u;
 uint32_t bytes=(uint32_t)s->stride*s->height,at,now=sys_time_us(),t;
 if(fr.state<0 || fr.frozen || !b64_net_on || bytes+32u>FR_SLOT)return;
 if(fr.state==2) {
  fr.base=(sys_cart_size()+0xFFFFFu)&~0xFFFFFu;
  fr.slots=fr.base<0x3FE0000u ? (0x3FE0000u-fr.base)/FR_SLOT : 0u;
  /* the link's open unlocked the SC64; CONFIG_SET ROM_WRITE_ENABLE 1 */
  fr_settle(); scr[1]=1u; fr_settle(); scr[2]=1u; fr_settle(); scr[0]='C'; fr_settle();
  t=sys_time_us();
  while((scr[0]&0x80000000u) && sys_time_us()-t<10000u)fr_settle();
  fr.state=(scr[0]&0xC0000000u) || fr.slots<2u ? -1 : 1;
  log_printf("fbring: rom writes %s (scr %08lx) ring at %08lx slots %lu\n",fr.state>0 ? "on" : "refused",(unsigned long)scr[0],
             (unsigned long)fr.base,(unsigned long)fr.slots);
  if(fr.state<0)return;
 }
 at=0x10000000u+fr.base+(fr.seq%fr.slots)*FR_SLOT;
 fr.head[0]=0x46425247u; fr.head[1]=fr.seq; fr.head[2]=now; fr.head[3]=(uint32_t)s->width<<16|s->height;
 fr.head[4]=s->stride; fr.head[5]=fr.base; fr.head[6]=now-fr.last_us; fr.head[7]=fr.slots;
 data_cache_hit_writeback(fr.head,sizeof(fr.head));
 fr_settle();
 dma_wait_finished(dma_write_raw_async(s->buffer,at,bytes));
 dma_wait_finished(dma_write_raw_async(fr.head,at+FR_SLOT-32u,32u));
 ++fr.seq; fr.last_us=now;
}
#endif
static uint64_t ticket;
static uint64_t read_started,total_bus_us;
static int active;
static uint32_t cart_base,cart_size;
static uint32_t clock_offset;
/* Private, allocation-free SDK ABI: d0ec7bdec src/rompak_internal.h.
 * Walk only the ROM's own bundle directory. */
extern void rompak_walk(bool (*callback)(void *,const char *,pi_addr_t,size_t),void *);
static uint32_t rom_extent;
static bool extent_entry(void *context,const char *name,pi_addr_t address,size_t bytes)
{
 uint32_t *end=context,offset;
 (void)name;
 if(address<0x10000000u || bytes>B64_CART_BYTES) { *end=UINT32_MAX; return false; }
 offset=address-0x10000000u;
 if(offset>B64_CART_BYTES-bytes) { *end=UINT32_MAX; return false; }
 if(offset+bytes>*end)*end=offset+(uint32_t)bytes;
 return true;
}
static uint32_t rom_content_extent(void)
{
 if(!rom_extent) {
  uint32_t end=0;
  rompak_walk(extent_entry,&end);
  if(end==UINT32_MAX)return 0;
  rom_extent=end; /* The linked ROM bundle is immutable for this boot. */
 }
 return rom_extent;
}
uint32_t sys_hardware_rdram;
void sys_stack_check(void)
{
 /* Leave the first cache lines for libdragon kernel_init's stack cookie. */
 volatile uint32_t *guard=(volatile uint32_t *)(sys_stack_base()+64u); unsigned i;
 for(i=0;i<16;++i)if(guard[i]!=0x7374616bu)sys_error("pool stack guard corrupted");
}
void sys_boot_ctors(void)
{
 typedef void (*ctor_t)(void);
 extern ctor_t __CTOR_LIST__[],__CTOR_END__[];
 volatile uint32_t *guard=(volatile uint32_t *)(sys_stack_base()+64u); unsigned i,count;
 sys_fatal_install();
 for(i=0;i<16;++i)guard[i]=0x7374616bu;
#if B64_TEST
 if(sys_hardware_rdram==8u*1024u*1024u) {
  volatile uint32_t *high=(volatile uint32_t *)0xa0400000u;
  for(i=0;i<1024u*1024u;++i)high[i]=0x6d306734u;
 }
#endif
 /* Equivalent C-only ctor traversal with checked GCC sentinels. The SDK
  * wrapper's __register_frame_info is deliberately omitted: no C++,
  * exceptions or DWARF unwinding are used; libdragon backtrace uses code. */
 count=(unsigned)(((uintptr_t)__CTOR_END__-(uintptr_t)__CTOR_LIST__)/sizeof(ctor_t));
 if(count<2 || (uintptr_t)__CTOR_LIST__[0]!=UINT32_MAX || __CTOR_LIST__[count-1])
  sys_error("invalid C constructor sentinels");
 for(i=count-1;i>1;) {
  --i; if(!__CTOR_LIST__[i])sys_error("empty constructor entry"); __CTOR_LIST__[i]();
 }
}
void sys_memory_boot(void)
{
 uintptr_t base=((uintptr_t)__bss_end+4095u)&~(uintptr_t)4095u,sp;
 if(mem_is_booted())return;
 __asm__ volatile("move %0,$sp":"=r"(sp));
 if(get_memory_size()!=B64_RDRAM_BYTES || sp<sys_stack_base() || sp>=0x80400000u)
  sys_error("pool stack placement outside stock RDRAM");
#ifdef B64_POOLS_STOCK_DEF
 /* the Pak's table with an Expansion Pak, else the stock one (mem.h) */
 mem_select(sys_hardware_rdram==8u*1024u*1024u);
#endif
 if(base>=sys_fb_base())sys_error("image overlaps fixed surfaces");
 mem_boot_carve((void *)base,(uint32_t)(sys_fb_base()-base)); if(B64_PAK_TABLE)sys_memory_boot_pak();
 mem_fixed(B64_MEM_stack,(void *)sys_stack_base(),B64_BYTES_stack);
 mem_fixed(B64_MEM_image,(void *)0x80000000u,(uint32_t)((uintptr_t)__bss_end-0x80000000u));
}
void sys_memory_report(void)
{
 uintptr_t sp; unsigned changed=0,checked=0;
 __asm__ volatile("move %0,$sp":"=r"(sp));
 sys_stack_check();
 if(sp<sys_stack_base() || sp>=0x80400000u)sys_error("pool stack overflow");
#if B64_TEST
 unsigned i;
 if(sys_hardware_rdram==8u*1024u*1024u) {
  volatile uint32_t *high=(volatile uint32_t *)0xa0400000u;
  /* the Pak's display (architecture D27) owns the guard from PAK_FB0 up */
  checked=sys_display_pak ? (PAK_FB0-0x80400000u)/4u : 1024u*1024u;
  for(i=0;i<checked;++i)if(high[i]!=0x6d306734u)++changed;
 }
#endif
 log_printf("placement: hardware_rdram=%lu sdk_rdram=%lu guard_checked=%u guard_changed=%u\n",(unsigned long)sys_hardware_rdram,(unsigned long)get_memory_size(),checked,changed);
 if(changed)sys_error("highmem guard changed words=%u",changed);
 b64_mem_log();
 log_printf("placement: stack=%08lx end=%08lx sp=%08lx highest_owned=%08lx\n",(unsigned long)sys_stack_base(),(unsigned long)(sys_stack_base()+B64_BYTES_stack-1),(unsigned long)sp,(unsigned long)(sys_stack_base()+B64_BYTES_stack-1));
 log_printf("vi: late_vblank_interrupts=%lu\n",(unsigned long)sys_vi_late);
 sys_heap_report(); log_flush();
#ifdef B64_RDPQ_DEBUG
 { extern void sys_rdpq_report(void); sys_rdpq_report(); }
#endif
 log_report();
}
/* The log goes to one shared ISViewer buffer (libdragon debug.c copies a
 * piece in, then writes its length), so a write from an interrupt handler
 * in the middle of the main program's write tears both: libdragon's
 * "VI WARNING" debugf from __vblank_interrupt did that to cart trace lines
 * (CampaignScenes smoke a7700a2, e2m4 tick 94). SDK text printed while an
 * interrupt is handled (inthandler.S sets interrupt_exception_frame for the
 * handler's duration) is held here and written by the main program at the
 * next line end of the log, so it neither tears nor splits a line. Engine
 * writes, the fatal report included, are never held. */
extern void *interrupt_exception_frame;
static char isr_text[256];
static volatile uint32_t isr_len,isr_lost;
static char log_last='\n';
static void isr_flush(void)
{
 char msg[64]; int n;
 if(!isr_len && !isr_lost)return;
 disable_interrupts();
 if(isr_len) {
  (void)write(2,isr_text,isr_len);
  if(isr_text[isr_len-1]!='\n')(void)write(2,"\n",1);
  isr_len=0;
 }
 if(isr_lost) {
  n=b64_snprintf(msg,sizeof(msg),"log: %lu interrupt-handler bytes dropped\n",(unsigned long)isr_lost);
  isr_lost=0;
  if(n>0)(void)write(2,msg,(uint32_t)n);
 }
 enable_interrupts();
}
void sys_log_write(const char *s,uint32_t n)
{
 if(!n)return;
 if(log_last=='\n')isr_flush();
 (void)write(2,s,n); log_last=s[n-1];
 if(log_last=='\n')isr_flush();
}
static void sdk_write(const char *s,uint32_t n)
{
 uint32_t room,take;
 if(!interrupt_exception_frame) { sys_log_write(s,n); return; }
 room=(uint32_t)sizeof(isr_text)-isr_len; take=n<room?n:room;
 memcpy(isr_text+isr_len,s,take); isr_len+=take; isr_lost+=n-take;
}
#ifdef B64_RDPQ_DEBUG
/* Diagnostic builds (make B64_RDPQ_DEBUG=1): the RDP validator's reports
 * (rdpq_debug, from the DP interrupt) would overflow the held text, so the
 * SDK's text is taken a line at a time and each distinct report is tallied
 * with the command line printed before its first one; sys_rdpq_report
 * prints the tally, its last line with the count of textured triangles
 * drawn under a combiner that reads no texel (textured_flat: a stand-in's
 * flat colour, test/run/rdpq-online.sh). Other lines pass as before. */
#define RDPQ_KINDS 24u
static char rdpq_msg[RDPQ_KINDS][120],rdpq_first[RDPQ_KINDS][120],rdpq_ctx[120];
static uint32_t rdpq_count[RDPQ_KINDS],rdpq_kinds,rdpq_other,rdpq_textured_flat;
static void rdpq_copy(char *to,const char *from,uint32_t len)
{ if(len>119u)len=119u; memcpy(to,from,len); to[len]=0; }
void sys_sdk_log_write(const char *s,uint32_t n)
{
 static char line[160]; static uint32_t len; uint32_t i,k;
 for(i=0;i<n;++i) {
  if(s[i]!='\n') { if(len<sizeof(line)-2u)line[len++]=s[i]; continue; }
  line[len]=0;
  if(!strncmp(line,"[0x",3))rdpq_copy(rdpq_ctx,line,len);
  else if(!strncmp(line,"[RDPQ_VALIDATION]",17)) {
   if(strstr(line,"textured primitive drawn but the color combiner does not use"))++rdpq_textured_flat;
   for(k=0;k<rdpq_kinds && strncmp(rdpq_msg[k],line,119u);++k) { }
   if(k==rdpq_kinds && k<RDPQ_KINDS) {
    rdpq_copy(rdpq_msg[k],line,len); memcpy(rdpq_first[k],rdpq_ctx,sizeof(rdpq_ctx)); ++rdpq_kinds;
   }
   if(k<RDPQ_KINDS)++rdpq_count[k]; else ++rdpq_other;
  } else { line[len++]='\n'; sdk_write(line,len); }
  len=0;
 }
}
void sys_rdpq_report(void)
{
 uint32_t k;
 for(k=0;k<rdpq_kinds;++k)log_printf("rdpq-validate: count=%lu %s | first after %s\n",(unsigned long)rdpq_count[k],rdpq_msg[k],rdpq_first[k]);
 log_printf("rdpq-validate: kinds=%lu other=%lu textured_flat=%lu\n",(unsigned long)rdpq_kinds,(unsigned long)rdpq_other,
            (unsigned long)rdpq_textured_flat);
 log_flush();
}
#else
void sys_sdk_log_write(const char *s,uint32_t n) { sdk_write(s,n); }
#endif
void sys_error(const char *fmt,...)
{
 char line[256]; va_list ap;
 va_start(ap,fmt);int n=b64_vsnprintf(line,sizeof(line),fmt,ap);va_end(ap);
 if(n<0)b64_snprintf(line,sizeof(line),"INVALID FATAL FORMAT: %s",fmt);
 sys_fatal_message(line,(uint32_t)(uintptr_t)__builtin_return_address(0));
}
void sys_cache_writeback(void *p,uint32_t n) { data_cache_hit_writeback(p,n); }
/* The four pads sampled at every vertical blank (60 Hz), so that the ticks
 * a loop runs back to back each see the pads of their own due time. The
 * joypad library starts a read of every port at each blank; the sample is
 * the last read completed. Only this handler polls the library after boot.
 * One ring of samples (time, connected ports, four pads), one read cursor
 * per port. */
#define PAD_RING 16u   /* 16 blanks, 267 ms: more than a batch and its frame */
#define PADS 4u
static volatile struct { uint32_t us, connected; b64_pad_t pad[PADS]; } pad_ring[PAD_RING];
static volatile uint32_t pad_written;
static uint32_t pad_read[PADS];
static b64_pad_t pad_last[PADS];
static void pad_sample(void *context)
{
 uint32_t at=pad_written%PAD_RING,k,connected=0;
 (void)context;
 joypad_poll();
 pad_ring[at].us=sys_time_us();
 /* port 1 as before M7; ports 2-4 read only with a controller in them */
 for(k=0;k<PADS;++k) {
  joypad_inputs_t in;
  if(joypad_get_style((joypad_port_t)k)!=JOYPAD_STYLE_NONE)connected|=1u<<k;
  else if(k) { pad_ring[at].pad[k].buttons=0; pad_ring[at].pad[k].x=pad_ring[at].pad[k].y=0; continue; }
  in=joypad_get_inputs((joypad_port_t)k);
  pad_ring[at].pad[k].buttons=in.btn.raw; pad_ring[at].pad[k].x=in.stick_x; pad_ring[at].pad[k].y=in.stick_y;
 }
 pad_ring[at].connected=connected;
 ++pad_written;
}
void sys_pad_boot(void)
{
 joypad_init();
 disable_interrupts(); pad_sample(NULL); enable_interrupts();
 vi_install_vblank_handler(pad_sample,NULL);
}
void sys_pad_read(unsigned port,b64_pad_t *p)
{
 uint32_t written,i,due=b64_tick_due_us; uint16_t held=0; int any=0;
 if(port>=PADS)sys_error("pad: port %u",port);
 disable_interrupts();
 written=pad_written;
 /* Samples lost to a stall longer than the ring are skipped. */
 if(written-pad_read[port]>PAD_RING)pad_read[port]=written-PAD_RING;
 for(i=pad_read[port];i!=written;++i) {
  const volatile b64_pad_t *s=&pad_ring[i%PAD_RING].pad[port];
  /* A sample after the tick's due time belongs to a later tick. */
  if((uint32_t)(pad_ring[i%PAD_RING].us-due)-1u<0x7fffffffu)break;
  held|=s->buttons; pad_last[port].buttons=s->buttons; pad_last[port].x=s->x; pad_last[port].y=s->y; any=1;
 }
 pad_read[port]=i;
 enable_interrupts();
 *p=pad_last[port];
 if(any)p->buttons=held;
#ifdef B64_FBRING
 if(p->buttons&B64_PAD_START && fr.state>0 && !fr.frozen) { fr.frozen=1; log_printf("fbring: frozen at seq %lu\n",(unsigned long)fr.seq); }
#endif
}
uint32_t sys_pad_connected(void)
{
 uint32_t c;
 disable_interrupts(); c=pad_ring[(pad_written-1u)%PAD_RING].connected; enable_interrupts();
 return c;
}
uint32_t sys_cart_size(void)
{
 /* Bound once: the whole ROM content, addressed by ROM offset. */
 if(!cart_size) { cart_base=0x10000000u; cart_size=rom_content_extent(); }
 return cart_size;
}
uint32_t sys_slot(uint32_t *bytes)
{
 uint32_t base=(sys_cart_size()+0xffffu)&~0xffffu;
 *bytes=sys_cart_size() && base<B64_SLOT_END ? B64_SLOT_END-base : 0u;
 return *bytes ? base : 0u;
}
int sys_read_start(void *dst,uint32_t off,uint32_t n)
{
 uint32_t slot,bytes;
 if(active || !n || n>B64_IO_PIECE)return -1;
 if(n>cart_size || off>cart_size-n) {
  slot=sys_slot(&bytes);
  if(!bytes || off<slot || n>bytes || off-slot>bytes-n)return -1;
 }
 data_cache_hit_writeback_invalidate(dst,n);
 read_started=get_ticks();
 ticket=dma_read_async(dst,cart_base+off,n); active=1; return 0;
}
int sys_read_poll(void)
{
 if(!active || !dma_finished(ticket))return 0;
 total_bus_us+=TICKS_TO_US(get_ticks()-read_started);
 active=0; return 1;
}
uint64_t sys_io_total_us(void) { return total_bus_us; }
void sys_present(const uint16_t *p)
{
 surface_t *fb=display_get();
 memcpy(fb->buffer,p,B64_WIDTH*B64_HEIGHT*2u);
 last=fb;display_show(fb);
}
/* Publish a display_get() framebuffer after GPU completion: no pixel copy;
 * the same surface is the guest screenshot source. */
void sys_gpu_present(surface_t *surface)
{
 if(!surface)sys_error("video: NULL GPU surface");
#ifdef B64_FBRING
 fr_frame(surface);
#endif
 last=surface;display_show(surface);
 /* SCREEN EDGE's borders, again where a display_change applied its own
  * (plat/n64/display.c); read from the SDK's copy of the registers */
 {
  vi_borders_t b=vi_get_borders();
  if(b.left!=sys_display_borders.left || b.right!=sys_display_borders.right || b.up!=sys_display_borders.up ||
     b.down!=sys_display_borders.down)vi_set_borders(sys_display_borders);
 }
}
#ifdef B64_HWSHOT
/* Diagnostic builds (make B64_HWSHOT=1): a scene's pictures on a console
 * (no test harness) with a SummerCart64 go to tools/net/hwshot.py over its
 * USB, through the SC64's 8 KiB buffer (PI 0x1FFE0000, SC64 0x05000000):
 * 4 KiB of the picture at offset 0, then the control words at 0x1E00 (magic,
 * seq, picture, offset, bytes, total, width << 16 | height), seq written
 * last; the PC reads them and writes seq to 0x1E40, then the next piece
 * goes. No answer within 2 s to the first piece: no receiver, no pictures
 * this boot. The game waits while a picture goes (about 0.3 s). */
#define HS_REG(o) ((volatile uint32_t *)(0xBFFF0000u+(o)))
#define HS_BUF(o) ((volatile uint32_t *)(0xBFFE0000u+(o)))
#define HS_PI ((volatile uint32_t *)0xA4600010u)
static int hs_state;   /* 0 not probed, 1 sending, -1 off */
static uint32_t hs_seq;
static void hs_settle(void) { while(*HS_PI&3u) { } }
static void hs_wr(volatile uint32_t *r,uint32_t v) { hs_settle(); *r=v; hs_settle(); }
static uint32_t hs_rd(volatile uint32_t *r) { hs_settle(); return *r; }
static void hwshot(const surface_t *s,unsigned index)
{
 const volatile uint32_t *px=(const volatile uint32_t *)UncachedAddr(s->buffer);
 uint32_t total=(uint32_t)s->stride*s->height,off,i;
 if(hs_state<0)return;
 if(!hs_state) {
  hs_wr(HS_REG(0x10),0); hs_wr(HS_REG(0x10),0x5F554E4Cu); hs_wr(HS_REG(0x10),0x4F434B5Fu);
  if(hs_rd(HS_REG(0x0C))!=0x53437632u) { hs_state=-1; return; }
  hs_seq=hs_rd(HS_BUF(0x1E04)); hs_state=1;
 }
 for(off=0;off<total;off+=4096u) {
  uint32_t n=total-off<4096u ? total-off : 4096u,began=TICKS_READ();
  for(i=0;i<n;i+=4u)hs_wr(HS_BUF(i),px[(off+i)/4u]);
  hs_wr(HS_BUF(0x1E00),0x48534854u); hs_wr(HS_BUF(0x1E08),index); hs_wr(HS_BUF(0x1E0C),off);
  hs_wr(HS_BUF(0x1E10),n); hs_wr(HS_BUF(0x1E14),total);
  hs_wr(HS_BUF(0x1E18),(uint32_t)s->width<<16|s->height); hs_wr(HS_BUF(0x1E04),++hs_seq);
  while(hs_rd(HS_BUF(0x1E40))!=hs_seq)
   if(TICKS_READ()-began>TICKS_FROM_MS(off ? 10000 : 2000)) { hs_state=-1; return; }
 }
}
#endif
int sys_shot(const char *path)
{
 (void)path;
 /* the Pak's frames end before the RDP does (plat/n64/gpu.c) */
 b64_gpu_finish();
#ifdef B64_HWSHOT
 if(last) {
  /* The frames up to the next picture take the next drawing variant
   * (engine/render/geom.c b64_hw_variant), on ares as on the console:
   * picture k shows variant k % 4. */
  extern uint8_t b64_hw_variant,b64_render_sharp;
  static unsigned shots;
  int r=0;
  if(!th_present()) { hwshot(last,shots); r=1; }
  else th_screenshot(last->buffer,last->width,last->height,2);
  ++shots; b64_hw_variant=(uint8_t)(shots&3u); b64_render_sharp=b64_hw_variant!=3u;
  return r;
 }
#endif
 if(!last || !th_present())return 1;
 th_screenshot(last->buffer,last->width,last->height,2);
 /* What the VI shows the picture as (SCREEN EDGE, plat/n64/display.c):
  * its output area, scales and filter as the VI holds them now
  * (test/run/viedge-checks.py). */
 log_printf("vi: h_video=%08lx v_video=%08lx x_scale=%03lx y_scale=%03lx aa=%lu\n",(unsigned long)*VI_H_VIDEO,
            (unsigned long)*VI_V_VIDEO,(unsigned long)(*VI_X_SCALE&0xfffu),(unsigned long)(*VI_Y_SCALE&0xfffu),
            (unsigned long)(*VI_CTRL>>8&3u));
 return 0;
}
int sys_shot_index(unsigned index) { (void)index; return sys_shot(NULL); }
void sys_quit(int code)
{
 log_flush(); th_exit(code);
 for(;;) { }
}
uint32_t sys_time_us(void) { return (uint32_t)TICKS_TO_US(get_ticks())+clock_offset; }
uint32_t sys_profile_ticks(void) { return TICKS_READ(); }
uint32_t sys_profile_us(uint32_t elapsed) { return (uint32_t)TICKS_TO_US((uint64_t)elapsed); }
void sys_test_clock_rebase(uint32_t target)
{
#if B64_TEST
 clock_offset+=target-sys_time_us();
#else
 (void)target;sys_error("clock rebase requires B64_TEST=1");
#endif
}
void sys_io_frame_begin(void) { }
uint32_t sys_io_frame_us(void) { return 0; }
void sys_test_probe(unsigned probe)
{
#if B64_TEST
 if(probe==B64_PROBE_HIGHMEM) {
  if(sys_hardware_rdram!=8u*1024u*1024u)sys_error("highmem probe requires Expansion Pak");
  *(volatile uint32_t *)0xa0400000u^=1u;
 } else if(probe==B64_PROBE_HEAP) {
  volatile uint8_t *p=malloc(1); *p=1; free((void *)p);
 } else if(probe==B64_PROBE_CHECK) {
  /* A game's check on the cart: ((e) ? (void)0 : __builtin_trap()), one
   * conditional trap; this one fails (plat/n64/fatal.c CHECK FAILED). */
  volatile uint32_t one=1;
  ((one==0) ? (void)0 : __builtin_trap()); /* the check probe's site (test/run/controls.py) */
 } else if(probe==B64_PROBE_NULL_LOAD) {
  /* The fatal screen's planted faults (test/run/fatal-qr.py). */
  volatile uint32_t *volatile none=NULL;
  (void)*none; /* the null-load probe's site */
 } else if(probe==B64_PROBE_BAD_STORE) {
  volatile uint32_t *volatile bad=(volatile uint32_t *)0xc3f00000u;
  *bad=1; /* the bad-store probe's site */
 } else if(probe==B64_PROBE_NET_FAULT) {
  (void)code_run("net",0x0Fu<<24|0x44u); /* engine/net/net_link.c op 0x0F */
 } else if(probe==B64_PROBE_ASSERT) {
  volatile uint32_t one=1;
  assertf(one==0,"assert probe"); /* the assert probe's site */
 } else sys_error("unknown cart probe %u",probe);
#else
 sys_error("cart test probe %u requires B64_TEST=1",probe);
#endif
}
