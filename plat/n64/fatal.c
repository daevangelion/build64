/* SPDX-License-Identifier: MIT */
/* Ported from MIT tr64 fee7054; entry-time BadVAddr and the screen layout
 * beside the QR symbol as tr64 919541d. The crash record and its QR symbol
 * are libdragon's (crashqr.h; reading one: docs/BUILDING.md "Reading a crash"). */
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
#include "b64/mem.h"
#include "engine/core/log.h"
#include "engine/core/sys.h"
#include "engine/core/unwind.h"
#include "plat/n64/fatal.h"
#include "plat/n64/harness.h"
#include "plat/n64/surfaces.h"
/* Resident diagnostic code: size over speed. */
#pragma GCC optimize ("Os")
_Static_assert(offsetof(reg_block_t,gpr)==0 && offsetof(reg_block_t,sr)==272 && offsetof(reg_block_t,badvaddr)==544,"SDK exception ABI");
extern uintptr_t sys_fb_base(void),sys_stack_base(void);
extern void (*__assert_func_ptr)(const char *,int,const char *,const char *);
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
static const char glyph_names[]="0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ-/: _.,=+!?()[]<>*&|%#\\\"';^~@${}`";
static const uint16_t glyph_bits[]={
 31599,11415,29671,29647,23497,31183,31215,29257,31727,31695,
 11245,27566,31015,27502,31207,31204,31083,23533,29847,4718,
 23469,18727,24429,24445,31599,31716,31609,31661,31183,29842,
 23407,23402,23421,23213,23186,29351,448,4772,1040,
 0,7,2,20,3640,1488,9346,29378,5265,17556,13459,25750,5393,17492,2728,
 10923,9362,21157,24445,18569,23040,9216,1044,10752,1920,31719,15602,13715,25814,17408
};
_Static_assert(sizeof(glyph_bits)/sizeof(glyph_bits[0])==sizeof(glyph_names)-1,"glyph table");
/* 3x5 rows top to bottom, 3 bits each, high bit left; anything else is '?'. */
static uint16_t glyph(unsigned char c)
{
 const char *p;if(c>='a' && c<='z')c=(unsigned char)(c-'a'+'A');
 p=strchr(glyph_names,c);
 return glyph_bits[p && c ? p-glyph_names : 46];
}
/* The screen in the mode shown (architecture D27): its buffer, size and
 * the layout below scaled by 1 << kx, 1 << ky: 320 by lh pixels, 240, or
 * on the 640x400 screen 200 (Blood's 320x200 at exactly 2x); qs, the QR
 * module's side in layout pixels (3; 2 in the 200-row layout). */
static struct { uint16_t *fb;unsigned w,h,kx,ky,lh,qs; } scr;
/* The QR symbol fills the bottom right corner (77 modules, the quiet zone
 * included); text stays in the strip left of it. */
#define QR_X (B64_WIDTH-CRASHQR_EDGE*scr.qs)
#define QR_Y (scr.lh-CRASHQR_EDGE*scr.qs)
#define STRIP (QR_X-4u)
/* Pixel (x, y) of the layout (the same pixel up to four times). */
static void dot(unsigned x,unsigned y,uint16_t colour)
{
 uint16_t *p=scr.fb+(y<<scr.ky)*scr.w+(x<<scr.kx),*q=p+(scr.ky ? scr.w : 0);
 p[0]=p[scr.kx]=q[0]=q[scr.kx]=colour;
}
static unsigned text(unsigned y,const char *s,unsigned rows,uint16_t colour)
{
 unsigned x=4,end=y+6*rows;
 for(unsigned n=0;s && *s && n<512 && y<end && y+5<scr.lh;++s,++n) {
  unsigned char c=(unsigned char)*s;uint16_t bits;
  if(c=='\r')continue;
  if(c=='\n' || x+3>STRIP) { x=4;y+=6;if(c=='\n')continue; }
  if(y>=end || y+5>=scr.lh)break;
  bits=glyph(c=='\t' ? ' ' : c);
  for(unsigned r=0;r<5;++r)for(unsigned col=0;col<3;++col)
   if(bits&(1u<<(14-r*3-col)))dot(x+col,y+r,colour);
  x+=4;
 }
 return y+6;
}
static unsigned row(unsigned y,uint16_t colour,const char *fmt,...) __attribute__((format(printf,3,4)));
static unsigned row(unsigned y,uint16_t colour,const char *fmt,...)
{
 char line[40];va_list ap;
 va_start(ap,fmt);b64_vsnprintf(line,sizeof(line),fmt,ap);va_end(ap);
 return text(y,line,1,colour);
}
static __attribute__((noinline)) void qr_paint(const crashqr_t *rec)
{
 char symbol[CRASHQR_CHARS+1];unsigned n=crashqr_text(symbol,rec);
 crashqr_draw(scr.fb,scr.w,QR_X<<scr.kx,QR_Y<<scr.ky,scr.qs<<scr.kx,scr.qs<<scr.ky,symbol,n,0x0001u,0xffffu);
 log_printf("fatal-qr: %s\n",symbol);log_flush();
}
static int read_word(void *opaque,uint32_t at,int code,uint32_t *word)
{
 (void)opaque;
 if((at&3u) || (code ? !tlbcode_address_valid(at) :
    at<sys_stack_base() || at>0x80400000u-4u))return 0;
 *word=*(const volatile uint32_t *)(uintptr_t)at;return 1;
}
/* Progressive in every mode: the 400-row screen at a Y scale of 400/240
 * (each layout pixel is two rows high, so every one is on some line), so
 * the still screen needs no field changes. The output area is the one the
 * display last set (SCREEN EDGE's borders, plat/n64/display.c; the SDK's
 * copy of the registers), else, before the display's boot, the preset's
 * whole area; resampled as the display does when it is not the whole. */
static void show_vi(void)
{
 const vi_timing_preset_t *p=&VI_TIMING_NTSC;int tv=get_tv_type();
 uint32_t h=vi_read(VI_H_VIDEO),v=vi_read(VI_V_VIDEO),x0,y0,w,ht;int whole;
 if(tv==TV_PAL)p=&VI_TIMING_PAL;else if(tv==TV_MPAL)p=&VI_TIMING_MPAL;
 if(!h || !v) {
  h=VI_H_VIDEO_SET(p->display.x0,p->display.x0+p->display.width);
  v=VI_V_VIDEO_SET(p->display.y0,p->display.y0+p->display.height);
 }
 x0=h>>16&0x3ffu;w=(h&0x3ffu)-x0;y0=v>>16&0x3ffu;ht=(v&0x3ffu)-y0;
 whole=x0==(uint32_t)p->display.x0 && w==(uint32_t)p->display.width && y0==(uint32_t)p->display.y0 &&
       ht==(uint32_t)p->display.height;
 /* Fatal context cannot allocate callback nodes or wait on an interrupt/RSP.
  * Program the same public SDK timing preset directly, in progressive16bpp. */
 *VI_CTRL=0;*VI_ORIGIN=PhysicalAddr(scr.fb);*VI_WIDTH=scr.w;*VI_V_INTR=2;
 *VI_BURST=p->vi_burst;*VI_V_TOTAL=p->vi_v_total;*VI_H_TOTAL=p->vi_h_total;
 *VI_H_TOTAL_LEAP=p->vi_h_total_leap;*VI_V_BURST=p->vi_v_burst;
 *VI_H_VIDEO=h;*VI_V_VIDEO=v;
 *VI_X_SCALE=(scr.w<<10)/w;
 *VI_Y_SCALE=(scr.h<<11)/ht;
 /* Same NTSC320/16bpp no-AA workaround as SDK display.c. */
 if(whole && p->display.x0<128 && *VI_X_SCALE==0x200)*VI_X_SCALE=0x201;
 __asm__ volatile("sync":::"memory");
 *VI_CTRL=VI_PIXEL_ADVANCE_DEFAULT|(whole ? VI_AA_MODE_NONE : VI_AA_MODE_RESAMPLE)|VI_CTRL_TYPE_16_BPP;
}
/* kind: CRASHQR_EXCEPTION (regs are the exception's), _ASSERT or _ERROR
 * (regs are the `break` exception's, fatal_message; origin is the failing
 * call's return address). message is the screen's and the log's; detail the
 * record's. */
typedef struct { int kind;const char *message,*detail;const reg_block_t *regs;uint32_t origin;int interrupted; } fatal_t;
static void show(const fatal_t *f) __attribute__((noreturn));
static void show(const fatal_t *f)
{
 crashqr_t rec;
 uint32_t trace[B64_UNWIND_FRAMES],count=0,sp_status,dp_status,ai_before,ai_stopped;
 unsigned y=4;disable_interrupts();
 if(++reporting>2)for(;;)__asm__ volatile("nop");
 /* the Pak's first buffer at the mode's size (display_get_width: the mode
  * last set; 0 before the display's boot), else the stock fb row's; a
  * Pak-only build (no fb row) stopped without its Pak draws over the top
  * of the carve, below the stack the walk reads */
 scr.fb=UncachedAddr((void *)(B64_POOL_BYTES(fb) ? sys_fb_base() : sys_stack_base()-B64_WIDTH*B64_HEIGHT*2u));
 scr.w=B64_WIDTH;scr.h=B64_HEIGHT;
 if(sys_display_pak && display_get_width()) {
  scr.fb=UncachedAddr((void *)PAK_FB0);scr.w=display_get_width();scr.h=display_get_height();
 }
 scr.kx=scr.w>B64_WIDTH;scr.ky=scr.h>B64_HEIGHT;
 scr.lh=scr.ky ? 200u : B64_HEIGHT;scr.qs=scr.ky ? 2u : 3u;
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
  text(scr.lh-14,"NESTED FATAL -",1,0xf801u);
  text(scr.lh-8,"FIRST REPORT KEPT",1,0xf801u);
  log_flush();sys_log_write(nested,sizeof(nested)-1);
  show_vi();
  if(th_present()) { th_screenshot(scr.fb,scr.w,scr.h,2);th_exit(1); }
  for(;;)__asm__ volatile("nop");
 }
 /* The record first: it reads CP0 and the TLB before anything else does. */
 crashqr_capture(&rec,f->kind,f->regs,f->detail);
 if(f->kind!=CRASHQR_EXCEPTION)rec.ra=f->origin;
 sp_status=*SP_STATUS;dp_status=*DP_STATUS;
 *SP_STATUS=SP_WSTATUS_SET_HALT;*DP_STATUS=DP_WSTATUS_SET_FREEZE|DP_WSTATUS_SET_FLUSH;
 log_flush();
 for(unsigned i=0;i<scr.w*scr.h;++i)scr.fb[i]=0x1001u;
 y=text(y,"B64 FATAL",1,0xf801u);
 y=text(y,"BUILD " B64_BUILD_ID,1,0xffffu);
 y=row(y,0xffffu,"ELF %02X%02X%02X%02X%02X%02X%02X%02X",rec.build_id[0],rec.build_id[1],rec.build_id[2],
  rec.build_id[3],rec.build_id[4],rec.build_id[5],rec.build_id[6],rec.build_id[7]);
 y=text(y,f->message,5,0xffffu);
 y=row(y,0xafffu,"PC %08lX",(unsigned long)rec.pc);
 y=row(y,0xafffu,"RA %08lX",(unsigned long)rec.ra);
 y=row(y,0xafffu,"SP %08lX",(unsigned long)rec.gpr[29]);
 y=row(y,0xafffu,"SR %08lX",(unsigned long)rec.sr);
 y=row(y,0xafffu,"CAUSE %08lX",(unsigned long)rec.cause);
 y=row(y,0xafffu,"BVA %016llX",(unsigned long long)rec.badvaddr);
 y=row(y,0xafffu,"EHI %016llX",(unsigned long long)rec.entryhi);
 /* The vector is a stash fact (exceptions the stash matched): V- otherwise. */
 y=row(y,0xafffu,"V%c N%u T%u U%02X F%02X",(rec.flags&CRASHQR_F_STASH) ? (char)('0'+rec.vec) : '-',
  (unsigned)rec.count,(unsigned)rec.tlb_valid,(unsigned)rec.unit,(unsigned)rec.flags);
 y=row(y,0xffffu,"E %08lX %08lX",(unsigned long)rec.epc_words[0],(unsigned long)rec.epc_words[1]);
 y=row(y,0xffffu,"E %08lX %08lX",(unsigned long)rec.epc_words[2],(unsigned long)rec.epc_words[3]);
 y=row(y,0xafffu,"SPSTAT %08lX",(unsigned long)sp_status);
 y=row(y,0xafffu,"DPSTAT %08lX",(unsigned long)dp_status);
 log_printf("b64 fatal: %s\nfatal-context: pc=%08lx origin=%08lx sr=%08lx cause=%08lx badvaddr=%08lx sp_status=%08lx dp_status=%08lx\n",
  f->message,(unsigned long)rec.pc,(unsigned long)f->origin,(unsigned long)rec.sr,(unsigned long)rec.cause,(unsigned long)rec.badvaddr,(unsigned long)sp_status,(unsigned long)dp_status);
 /* The log keeps all 64 bits of every register; the record (fatal-qr: its
  * text) the low halves and the CP0, TLB and word facts. */
 for(unsigned i=0;i<32;i+=2) {
  if(i==26) { log_printf("fatal-register: R26 NOT SAVED R27 NOT SAVED\n");continue; }
  log_printf("fatal-register: R%02u %016llX R%02u %016llX\n",i,(unsigned long long)f->regs->gpr[i],i+1,(unsigned long long)f->regs->gpr[i+1]);
 }
 show_vi();log_flush();
 /* The QR symbol first carries every fact but the walk, so a fault inside the
  * unwinder (nested fatal) still leaves a decodable first report. */
 qr_paint(&rec);
 {
  b64_unwind_context_t c={rec.pc,rec.gpr[29],rec.gpr[30],rec.gpr[31],
   (uint32_t)sys_stack_base(),0x80400000u,f->interrupted,
   (uint32_t)(uintptr_t)inthandler,(uint32_t)(uintptr_t)inthandler_end};
  count=b64_unwind(&c,read_word,NULL,trace,B64_UNWIND_FRAMES);
 }
 y=text(y,"BACKTRACE (GUESS)",1,0xafffu);
 for(uint32_t i=0;i<count;++i) {
  y=row(y,0xffffu,"%lu %08lX",(unsigned long)i,(unsigned long)trace[i]);
  log_printf("fatal-backtrace: frame=%lu pc=%08lx\n",(unsigned long)i,(unsigned long)trace[i]);
 }
 if(!count)text(y,"UNAVAILABLE: INVALID STACK",1,0xffffu);
 if(count>1) {
  /* trace[0] is the PC already in the record; the rest are call sites. An
   * error's or assert's start at its origin's (origin - 8): the fatal
   * plumbing before it would take slots. */
  uint32_t first=1;
  if(f->kind!=CRASHQR_EXCEPTION)
   for(uint32_t i=1;i<count;++i)if(trace[i]==f->origin-8u) { first=i;break; }
  for(uint32_t i=first;i<count && rec.nframes<CRASHQR_FRAMES;++i)rec.frames[rec.nframes++]=trace[i];
  qr_paint(&rec);
 }
 log_flush();
 log_printf("fatal-audio: status_before=%08lx status_after=%08lx length_stopped=%lu length_done=%lu\n",
  (unsigned long)ai_before,(unsigned long)*(volatile uint32_t *)0xa450000cu,
  (unsigned long)ai_stopped,(unsigned long)*(volatile uint32_t *)0xa4500004u);
 log_printf("fatal-screen: buffer=%08lx vi_origin=%08lx width=%lu frames=%lu\n",
  (unsigned long)(uintptr_t)scr.fb,(unsigned long)*VI_ORIGIN,(unsigned long)*VI_WIDTH,(unsigned long)count);log_flush();
 log_report();
 if(th_present()) { th_screenshot(scr.fb,scr.w,scr.h,2);th_exit(1); }
 for(;;)__asm__ volatile("nop");
}
/* An error or an assert raises a breakpoint exception: the SDK's handler
 * saves the registers as they are at the `break` (sys_fatal_exception). */
static struct { int kind;const char *message;uint32_t origin; } pending;
static void fatal_message(int kind,const char *message,uint32_t origin) __attribute__((noreturn,noinline));
static void fatal_message(int kind,const char *message,uint32_t origin)
{
 if(reporting)show(NULL);
 pending.kind=kind;pending.origin=origin;pending.message=message;
 __asm__ volatile("break 0x52":::"memory");
 for(;;)__asm__ volatile("nop");
}
void sys_fatal_message(const char *message,uint32_t origin)
{ fatal_message(CRASHQR_ERROR,message,origin); }
void sys_fatal_exception(exception_t *ex)
{
 if(reporting)show(NULL);
 char message[256];uint32_t pc=ex->regs->epc,at=pc+((ex->regs->cr&0x80000000u)?4u:0u),op;
 const char *detail=ex->info;
 if(ex->code==EXCEPTION_CODE_BREAKPOINT && pending.message) {
  /* The record's message of an assert starts at the expression: file, line
   * and function come from the decoder (PC and RA). No strstr: it would link
   * newlib's 3 KB version into the resident image. */
  detail=pending.message;
  if(pending.kind==CRASHQR_ASSERT)for(const char *p=detail;*p;++p)
   if(p[0]=='A' && p[1]=='S' && p[2]=='S' && p[3]=='E' && p[4]=='R' && p[5]=='T' && p[6]==' ') { detail=p+7;break; }
  fatal_t f={pending.kind,pending.message,detail,ex->regs,pending.origin,0};
  show(&f);
 }
 /* A trap that is not GCC's division guard (teq rs,rt,7) is a test
  * build's failed check (a game's checks on the cart are conditional traps):
  * named with the trap's own address, which test/run/scene.py and the QR
  * decoder resolve to file:line from the build's ELF. */
 op=ex->code==EXCEPTION_CODE_TRAP ? *(const uint32_t *)(uintptr_t)at : 0u;
 if(ex->code==EXCEPTION_CODE_TRAP && !((op>>26)==0u && (op&63u)==0x34u && ((op>>6)&0x3FFu)==7u)) {
  b64_snprintf(message,sizeof(message),"CHECK FAILED AT %08lX",(unsigned long)at);
  detail="CHECK FAILED";
 }
 else b64_snprintf(message,sizeof(message),"EXCEPTION %u EPC %08lX: %s",(unsigned)ex->code,(unsigned long)pc,ex->info);
 {
  fatal_t f={CRASHQR_EXCEPTION,message,detail,ex->regs,pc,1};
  show(&f);
 }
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
 fatal_message(CRASHQR_ASSERT,message,(uint32_t)(uintptr_t)__builtin_return_address(0));
}
void __wrap_debug_assert_func_f(const char *file,int number,const char *function,
                              const char *expression,const char *fmt,...)
{
 char detail[128],message[256];va_list ap;
 va_start(ap,fmt);diagnostic(detail,sizeof(detail),fmt,ap);va_end(ap);
 b64_snprintf(message,sizeof(message),"%s:%d %s\nASSERT %s\n%s",file,number,function?function:"",expression,detail);
 fatal_message(CRASHQR_ASSERT,message,(uint32_t)(uintptr_t)__builtin_return_address(0));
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
