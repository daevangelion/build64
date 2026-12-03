/* SPDX-License-Identifier: MIT */
/* Ported from MIT tr64 fee7054; entry-time BadVAddr as tr64 919541d. */
/* Diagnostic3x5 glyphs: MIT ac3n64 04134cc, as used by tr64's boot card.
 * VI timing/register layout reference: libdragon61d9cab77966 vi.c/exception.h.
 * No display/console/inspector, symbolizer, queues or heap on the fatal path. */
#include <libdragon.h>
#include <vi.h>
#include <stddef.h>
#include "engine/core/fmt.h"
#include <string.h>
#include "build_id.h"
#include "b64/limits.h"
#include "engine/core/log.h"
#include "engine/core/sys.h"
#include "engine/core/unwind.h"
#include "plat/n64/fatal.h"
#include "plat/n64/harness.h"
typedef struct { uint64_t gpr[32];uint32_t sr,cr,epc; } fatal_regs_t;
_Static_assert(offsetof(fatal_regs_t,sr)==256 && offsetof(fatal_regs_t,epc)==264,"fatal capture ABI");
_Static_assert(offsetof(reg_block_t,gpr)==0 && offsetof(reg_block_t,sr)==272 && offsetof(reg_block_t,badvaddr)==544,"SDK exception ABI");
extern void sys_fatal_capture(fatal_regs_t *);
extern uintptr_t sys_fb_base(void),sys_stack_base(void);
extern void (*__assert_func_ptr)(const char *,int,const char *,const char *);
static fatal_regs_t live;
extern uint32_t inthandler[],inthandler_end[];
static unsigned reporting;
/* exception.o's diagnostic name arrays otherwise extract inspector.o before
 * section GC, including its kept constructor. Supply the exact SDK ABI here;
 * unused dump tables can then be collected without pulling an interactive UI. */
const char *__mips_gpr[34]={
 "zr","at","v0","v1","a0","a1","a2","a3","t0","t1","t2","t3","t4","t5","t6","t7",
 "s0","s1","s2","s3","s4","s5","s6","s7","t8","t9","k0","k1","gp","sp","s8","ra","lo","hi"
};
const char *__mips_fpreg[32]={
 "$f0","$f1","$f2","$f3","$f4","$f5","$f6","$f7","$f8","$f9","$f10","$f11","$f12","$f13","$f14","$f15",
 "$f16","$f17","$f18","$f19","$f20","$f21","$f22","$f23","$f24","$f25","$f26","$f27","$f28","$f29","$f30","$f31"
};
static const char glyph_names[]="0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ-/:";
static const uint16_t glyph_bits[]={
 31599,11415,29671,29647,23497,31183,31215,29257,31727,31695,
 11245,27566,31015,27502,31207,31204,31083,23533,29847,4718,
 23469,18727,24429,24445,31599,31716,31609,31661,31183,29842,
 23407,23402,23421,23213,23186,29351,448,4772,1040
};
#define G(a,b,c,d,e) ((a)<<12|(b)<<9|(c)<<6|(d)<<3|(e))
static uint16_t glyph(unsigned char c)
{
 const char *p;if(c>='a' && c<='z')c=(unsigned char)(c-'a'+'A');
 p=strchr(glyph_names,c);if(p && c)return glyph_bits[p-glyph_names];
 switch(c) {
 case ' ':return 0;case '_':return G(0,0,0,0,7);case '.':return G(0,0,0,0,2);
 case ',':return G(0,0,0,2,4);case '=':return G(0,7,0,7,0);case '+':return G(0,2,7,2,0);
 case '!':return G(2,2,2,0,2);case '?':return G(7,1,3,0,2);case '(':return G(1,2,2,2,1);
 case ')':return G(4,2,2,2,4);case '[':return G(3,2,2,2,3);case ']':return G(6,2,2,2,6);
 case '<':return G(1,2,4,2,1);case '>':return G(4,2,1,2,4);case '*':return G(0,5,2,5,0);
 case '&':return G(2,5,2,5,3);case '|':return G(2,2,2,2,2);case '%':return G(5,1,2,4,5);
 case '#':return G(5,7,5,7,5);case '\\':return G(4,4,2,1,1);case '"':return G(5,5,0,0,0);
 case '\'':return G(2,2,0,0,0);case ';':return G(0,2,0,2,4);case '^':return G(2,5,0,0,0);
 case '~':return G(0,3,6,0,0);case '@':return G(7,5,7,4,7);case '$':return G(3,6,3,6,2);
 case '{':return G(3,2,6,2,3);case '}':return G(6,2,3,2,6);case '`':return G(4,2,0,0,0);
 default:return G(7,1,3,0,2);
 }
}
#undef G
static unsigned text(uint16_t *fb,unsigned y,const char *s,unsigned rows,uint16_t colour)
{
 unsigned x=4,end=y+6*rows;
 for(unsigned n=0;s && *s && n<512 && y<end && y+5<B64_HEIGHT;++s,++n) {
  unsigned char c=(unsigned char)*s;uint16_t bits;
  if(c=='\r')continue;
  if(c=='\n' || x+3>B64_WIDTH-4) { x=4;y+=6;if(c=='\n')continue; }
  if(y>=end || y+5>=B64_HEIGHT)break;
  bits=glyph(c=='\t' ? ' ' : c);
  for(unsigned r=0;r<5;++r)for(unsigned col=0;col<3;++col)
   if(bits&(1u<<(14-r*3-col)))fb[(y+r)*B64_WIDTH+x+col]=colour;
  x+=4;
 }
 return y+6;
}
static int read_word(void *opaque,uint32_t at,int code,uint32_t *word)
{
 (void)opaque;
 if((at&3u) || (code ? !tlbcode_address_valid(at) :
    at<sys_stack_base() || at>0x80400000u-4u))return 0;
 *word=*(const volatile uint32_t *)(uintptr_t)at;return 1;
}
static void show_vi(uint16_t *fb)
{
 const vi_timing_preset_t *p=&VI_TIMING_NTSC;int tv=get_tv_type();
 if(tv==TV_PAL)p=&VI_TIMING_PAL;else if(tv==TV_MPAL)p=&VI_TIMING_MPAL;
 /* Fatal context cannot allocate callback nodes or wait on an interrupt/RSP.
  * Program the same public SDK timing preset directly, in progressive16bpp. */
 *VI_CTRL=0;*VI_ORIGIN=PhysicalAddr(fb);*VI_WIDTH=B64_WIDTH;*VI_V_INTR=2;
 *VI_BURST=p->vi_burst;*VI_V_TOTAL=p->vi_v_total;*VI_H_TOTAL=p->vi_h_total;
 *VI_H_TOTAL_LEAP=p->vi_h_total_leap;*VI_V_BURST=p->vi_v_burst;
 *VI_H_VIDEO=VI_H_VIDEO_SET(p->display.x0,p->display.x0+p->display.width);
 *VI_V_VIDEO=VI_V_VIDEO_SET(p->display.y0,p->display.y0+p->display.height);
 *VI_X_SCALE=(B64_WIDTH<<10)/p->display.width;
 *VI_Y_SCALE=(B64_HEIGHT<<11)/p->display.height;
 /* Same NTSC320/16bpp no-AA workaround as SDK display.c. */
 if(p->display.x0<128 && *VI_X_SCALE==0x200)*VI_X_SCALE=0x201;
 __asm__ volatile("sync":::"memory");
 *VI_CTRL=VI_PIXEL_ADVANCE_DEFAULT|VI_AA_MODE_NONE|VI_CTRL_TYPE_16_BPP;
}
static void show(const char *message,const uint64_t *gpr,uint32_t pc,uint32_t sr,
                 uint32_t cause,uint32_t origin,int interrupted,int saved,uint32_t saved_badvaddr) __attribute__((noreturn));
/* saved: an exception, whose BadVAddr the SDK saved at entry (saved_badvaddr;
 * the live register can have been overwritten since by a nested TLB or
 * address error). Otherwise the live register is reported. */
static void show(const char *message,const uint64_t *gpr,uint32_t pc,uint32_t sr,
                 uint32_t cause,uint32_t origin,int interrupted,int saved,uint32_t saved_badvaddr)
{
 uint16_t *fb;char line[112];
 uint32_t trace[B64_UNWIND_FRAMES],count=0,sp_status,dp_status,badvaddr,ai_before,ai_stopped;
 unsigned y=4;disable_interrupts();
 if(++reporting>2)for(;;)__asm__ volatile("nop");
 fb=UncachedAddr((void *)sys_fb_base());
 /* Stop DMA immediately, without audio_close's wait/free/IRQ machinery.
  * Keep the DAC clock: ares emits zero for disabled DMA; DACRATE=0 would
  * instead request a ~48MHz audio stream while the fatal screen is shown. */
 ai_before=*(volatile uint32_t *)0xa450000cu;
 *(volatile uint32_t *)0xa4500008u=0;
 *(volatile uint32_t *)0xa450000cu=0;
 __asm__ volatile("sync":::"memory");
 ai_stopped=*(volatile uint32_t *)0xa4500004u;
 if(reporting==2) {
  static const char nested[]="fatal-nested: first report retained; backtrace aborted\n";
  text(fb,B64_HEIGHT-8,"NESTED FATAL - FIRST REPORT RETAINED",1,0xf801u);
  log_flush();sys_log_write(nested,sizeof(nested)-1);
  show_vi(fb);
  if(th_present()) { th_screenshot(fb,B64_WIDTH,B64_HEIGHT,2);th_exit(1); }
  for(;;)__asm__ volatile("nop");
 }
 if(saved)badvaddr=saved_badvaddr;
 else __asm__ volatile("mfc0 %0,$8":"=r"(badvaddr));
 sp_status=*SP_STATUS;dp_status=*DP_STATUS;
 *SP_STATUS=SP_WSTATUS_SET_HALT;*DP_STATUS=DP_WSTATUS_SET_FREEZE|DP_WSTATUS_SET_FLUSH;
 log_flush();
 for(unsigned i=0;i<B64_WIDTH*B64_HEIGHT;++i)fb[i]=0x1001u;
 y=text(fb,y,"B64 FATAL",1,0xf801u);
 y=text(fb,y,"BUILD " B64_BUILD_ID,1,0xffffu);
 y=text(fb,y,message,8,0xffffu);
 b64_snprintf(line,sizeof(line),"PC %08lX SR %08lX CAUSE %08lX",(unsigned long)pc,(unsigned long)sr,(unsigned long)cause);
 y=text(fb,y,line,1,0xafffu);
 b64_snprintf(line,sizeof(line),"BADVADDR %08lX ORIGIN %08lX",(unsigned long)badvaddr,(unsigned long)origin);
 y=text(fb,y,line,1,0xafffu);
 b64_snprintf(line,sizeof(line),"SPSTAT %08lX DPSTAT %08lX",(unsigned long)sp_status,(unsigned long)dp_status);
 y=text(fb,y,line,1,0xafffu);
 log_printf("b64 fatal: %s\nfatal-context: pc=%08lx origin=%08lx sr=%08lx cause=%08lx badvaddr=%08lx sp_status=%08lx dp_status=%08lx\n",
  message,(unsigned long)pc,(unsigned long)origin,(unsigned long)sr,(unsigned long)cause,(unsigned long)badvaddr,(unsigned long)sp_status,(unsigned long)dp_status);
 for(unsigned i=0;i<32;i+=2) {
  if(i==26)b64_snprintf(line,sizeof(line),"R26 NOT SAVED R27 NOT SAVED");
  else b64_snprintf(line,sizeof(line),"R%02u %016llX R%02u %016llX",i,(unsigned long long)gpr[i],i+1,(unsigned long long)gpr[i+1]);
  y=text(fb,y,line,1,0xffffu);log_printf("fatal-register: %s\n",line);
 }
 show_vi(fb);log_flush();
 {
  b64_unwind_context_t c={pc,(uint32_t)gpr[29],(uint32_t)gpr[30],(uint32_t)gpr[31],
   (uint32_t)sys_stack_base(),0x80400000u,interrupted,
   (uint32_t)(uintptr_t)inthandler,(uint32_t)(uintptr_t)inthandler_end};
  count=b64_unwind(&c,read_word,NULL,trace,B64_UNWIND_FRAMES);
 }
 y=text(fb,y,"BACKTRACE ADDRESSES - BEST EFFORT",1,0xafffu);
 for(uint32_t i=0;i<count;++i) {
  b64_snprintf(line,sizeof(line),"%lu %08lX",(unsigned long)i,(unsigned long)trace[i]);
  y=text(fb,y,line,1,0xffffu);log_printf("fatal-backtrace: frame=%lu pc=%08lx\n",(unsigned long)i,(unsigned long)trace[i]);
 }
 if(!count)text(fb,y,"UNAVAILABLE: INVALID STACK",1,0xffffu);
 log_flush();
 log_printf("fatal-audio: status_before=%08lx status_after=%08lx length_stopped=%lu length_done=%lu\n",
  (unsigned long)ai_before,(unsigned long)*(volatile uint32_t *)0xa450000cu,
  (unsigned long)ai_stopped,(unsigned long)*(volatile uint32_t *)0xa4500004u);
 log_printf("fatal-screen: buffer=%08lx vi_origin=%08lx width=%lu frames=%lu\n",
  (unsigned long)(uintptr_t)fb,(unsigned long)*VI_ORIGIN,(unsigned long)*VI_WIDTH,(unsigned long)count);log_flush();
 log_report();
 if(th_present()) { th_screenshot(fb,B64_WIDTH,B64_HEIGHT,2);th_exit(1); }
 for(;;)__asm__ volatile("nop");
}
void sys_fatal_message(const char *message,uint32_t origin)
{
 if(reporting)show(NULL,NULL,0,0,0,0,0,0,0);
 disable_interrupts();sys_fatal_capture(&live);show(message,live.gpr,live.epc,live.sr,live.cr,origin,0,0,0);
}
void sys_fatal_exception(exception_t *ex)
{
 if(reporting)show(NULL,NULL,0,0,0,0,0,0,0);
 char message[256];uint32_t pc=ex->regs->epc;
 b64_snprintf(message,sizeof(message),"EXCEPTION %u EPC %08lX: %s",(unsigned)ex->code,(unsigned long)pc,ex->info);
 /* Exception frames are8-byte aligned by inthandler.S; gpr is the initial
  * uint64_t array. No incompatible-struct alias or copy of unused FPRs. */
 show(message,(const uint64_t *)(const void *)ex->regs,
      pc+((ex->regs->cr&0x80000000u)?4u:0u),ex->regs->sr,ex->regs->cr,pc,1,1,(uint32_t)ex->regs->badvaddr);
}
void exception_default_handler(exception_t *ex) { sys_fatal_exception(ex); }
void __inspector_exception(exception_t *ex) { sys_fatal_exception(ex); }
static void diagnostic(char *dst,size_t capacity,const char *fmt,va_list ap)
{
 if(!fmt) { dst[0]=0;return; }
 if(b64_debug_vsnprintf(dst,capacity,fmt,ap)<0)
  b64_snprintf(dst,capacity,"UNSUPPORTED SDK FORMAT: %s",fmt);
}
void __inspector_assertion(const char *expression,const char *fmt,va_list ap)
{
 char detail[160],message[256];diagnostic(detail,sizeof(detail),fmt,ap);
 b64_snprintf(message,sizeof(message),"ASSERT %s\n%s",expression,detail);
 sys_fatal_message(message,(uint32_t)(uintptr_t)__builtin_return_address(0));
}
void __wrap_debug_assert_func_f(const char *file,int number,const char *function,
                              const char *expression,const char *fmt,...)
{
 char detail[128],message[256];va_list ap;
 va_start(ap,fmt);diagnostic(detail,sizeof(detail),fmt,ap);va_end(ap);
 b64_snprintf(message,sizeof(message),"%s:%d %s\nASSERT %s\n%s",file,number,function?function:"",expression,detail);
 sys_fatal_message(message,(uint32_t)(uintptr_t)__builtin_return_address(0));
}
static void assertion(const char *file,int number,const char *function,const char *expression)
{ __wrap_debug_assert_func_f(file,number,function,expression,NULL); }
void sys_fatal_install(void) { __assert_func_ptr=assertion; }
void __rsp_crash(const char *file,int number,const char *function,const char *fmt,...)
{
 char detail[128],message[256];va_list ap;
 va_start(ap,fmt);diagnostic(detail,sizeof(detail),fmt,ap);va_end(ap);
 b64_snprintf(message,sizeof(message),"RSP FATAL %s:%d %s\n%s",file,number,function?function:"",detail);
 sys_fatal_message(message,(uint32_t)(uintptr_t)__builtin_return_address(0));
}
