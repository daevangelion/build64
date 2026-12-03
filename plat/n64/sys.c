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
#include "engine/core/sys.h"
#include "engine/core/frame.h"
#include "engine/core/fmt.h"
#include "engine/core/log.h"
#include "plat/n64/harness.h"
#include "build_id.h"
#include "plat/n64/fatal.h"
extern char __bss_end[];
extern uintptr_t sys_fb_base(void),sys_stack_base(void);
static surface_t *last;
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
 if(base>=sys_fb_base())sys_error("image overlaps fixed surfaces");
 mem_boot_carve((void *)base,(uint32_t)(sys_fb_base()-base));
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
  checked=1024u*1024u;
  for(i=0;i<checked;++i)if(high[i]!=0x6d306734u)++changed;
 }
#endif
 log_printf("placement: hardware_rdram=%lu sdk_rdram=%lu guard_checked=%u guard_changed=%u\n",(unsigned long)sys_hardware_rdram,(unsigned long)get_memory_size(),checked,changed);
 if(changed)sys_error("highmem guard changed words=%u",changed);
 b64_mem_log();
 log_printf("placement: stack=%08lx end=%08lx sp=%08lx highest_owned=%08lx\n",(unsigned long)sys_stack_base(),(unsigned long)(sys_stack_base()+B64_BYTES_stack-1),(unsigned long)sp,(unsigned long)(sys_stack_base()+B64_BYTES_stack-1));
 log_printf("vi: late_vblank_interrupts=%lu\n",(unsigned long)sys_vi_late);
 sys_heap_report(); log_flush();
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
void sys_sdk_log_write(const char *s,uint32_t n)
{
 uint32_t room,take;
 if(!interrupt_exception_frame) { sys_log_write(s,n); return; }
 room=(uint32_t)sizeof(isr_text)-isr_len; take=n<room?n:room;
 memcpy(isr_text+isr_len,s,take); isr_len+=take; isr_lost+=n-take;
}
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
int sys_read_start(void *dst,uint32_t off,uint32_t n)
{
 if(active || !n || n>B64_IO_PIECE || n>cart_size || off>cart_size-n)return -1;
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
 last=surface;display_show(surface);
}
int sys_shot(const char *path)
{
 (void)path;
 if(!last || !th_present())return 1;
 th_screenshot(last->buffer,B64_WIDTH,B64_HEIGHT,2); return 0;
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
 } else sys_error("unknown cart probe %u",probe);
#else
 sys_error("cart test probe %u requires B64_TEST=1",probe);
#endif
}
