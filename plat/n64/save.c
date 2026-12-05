/* SPDX-License-Identifier: MIT */
/* Ported from MIT hl64 30fec65 (plat/n64/flash.c); its protocol and chip
 * table are libdragon's src/flashram.c (fork, 0822b98). */
/* The cart's FlashRAM behind engine/save/medium.h (docs/formats/n64-save.md
 * section 1): 1 Mibit, 8 sectors of 16 KiB, 128-byte pages, on PI domain 2:
 * array / status window at 0x08000000, command register at +0x10000 (32-bit
 * words: opcode << 24 | page), array data moved by DMA. Erase and program
 * only START the operation; sys_save_poll reads the status register, and
 * when the operation ended clears the status latch and restores read mode
 * (where ares executes the operation). Commands go twice where libdragon's
 * do (status and silicon-ID mode).
 *
 * PI ownership: engine/io keeps at most one ROM DMA in flight, launched from
 * the main loop only (plat/n64/sys.c sys_read_start); nothing launches PI
 * DMA from an interrupt (plat/n64/snd.c drives the AI only). Every call here
 * runs on the main loop and first drains the PI queue (dma_wait: a ROM piece
 * in flight lands, engine/io's poll then sees its ticket finished). A DMA
 * starts only once the PI is idle (fl_settle: libdragon's queue starts a
 * DMA enqueued while a CPU bus write is still in flight only on a PI
 * interrupt, and that write raises none), and every call leaves the PI idle
 * for the same reason, so engine/io's next ROM piece starts at once. */
#include <stdint.h>
#include <string.h>
#include <libdragon.h>
#include "engine/save/medium.h"
#include "engine/core/log.h"
#include "engine/core/sys.h"
#define FL_BASE 0x08000000u
#define FL_CMD (FL_BASE|0x00010000u)
#define FL_TYPE_ID 0x11118001u /* silicon ID word 0 of every known part */
#define FL_CMD_STATUS 0xD2000000u
#define FL_CMD_ID 0xE1000000u
#define FL_CMD_READ 0xF0000000u
#define FL_CMD_ERASE_AT 0x4B000000u /* | page: arm the sector holding it */
#define FL_CMD_ERASE 0x78000000u    /* start the armed erase */
#define FL_CMD_LOAD 0xB4000000u     /* DMA the page buffer next */
#define FL_CMD_PROGRAM 0xA5000000u  /* | page: program the buffer into it */
#define FL_ST_PROG_BUSY 0x01u
#define FL_ST_ERASE_BUSY 0x02u
#define FL_ST_PROG_OK 0x04u
#define FL_ST_ERASE_OK 0x08u
#define FL_PAGE 128u
#define FL_SECTOR (128u*FL_PAGE)
#define FL_SECTORS 8u
#define FL_BYTES (FL_SECTORS*FL_SECTOR)
#define FL_DMA_SPAN 0x8000u /* logical bytes one DMA must not cross */
/* Domain 2 timings of libdragon's flashram_init; the PI page size at its
 * maximum so the PI never splits a DMA (word-indexed parts cannot express
 * the split; the driver splits at FL_DMA_SPAN). */
#define PI_DOM2_LAT ((volatile uint32_t *)0xA4600024u)
#define PI_DOM2_PWD ((volatile uint32_t *)0xA4600028u)
#define PI_DOM2_PGS ((volatile uint32_t *)0xA460002Cu)
#define PI_DOM2_RLS ((volatile uint32_t *)0xA4600030u)
#define FL_PI_STATUS ((volatile uint32_t *)0xA4600010u)
#define FL_PI_BUSY 0x3u /* DMA busy | IO busy */
typedef struct { uint16_t mfr, dev; uint8_t word; const char *name; } model_t;
/* libdragon's table: the addressing is a property of the silicon. */
static const model_t models[] = {
 {0x00C2,0x0000,1,"MX29L0000"}, {0x00C2,0x0001,1,"MX29L0001"}, {0x00C2,0x001E,1,"MX29L1100"},
 {0x00C2,0x001D,0,"MX29L1101_A"}, {0x00C2,0x0084,0,"MX29L1101_B"}, {0x00C2,0x008E,0,"MX29L1101_C"},
 {0x0032,0x00F1,0,"MN63F8MPN"},
};
enum { OP_NONE, OP_ERASE, OP_PROGRAM };
/* t0, hold: the test scenes' real-chip timing (sys_save_test_busy_us). */
static struct { uint8_t present, word, op; uint32_t t0, hold; } fl;
static uint32_t id_buf[4] __attribute__((aligned(16)));
static void fl_settle(void) { while (*FL_PI_STATUS & FL_PI_BUSY) { } }
static void fl_cmd(uint32_t cmd) { io_write(FL_CMD, cmd); }
static void fl_cmd2(uint32_t cmd) { io_write(FL_CMD, cmd); io_write(FL_CMD, cmd); }
/* Word-indexed parts address 16-bit words. */
static uint32_t fl_pi(uint32_t off) { return FL_BASE + (off >> fl.word); }
static void geometry(b64_medium_t *out) { out->sectors = FL_SECTORS; out->sector_bytes = FL_SECTOR; out->page_bytes = FL_PAGE; }
int sys_save_init(b64_medium_t *out)
{
 uint32_t mfr, dev; const char *name = "unknown"; unsigned i;
 if (fl.present) { geometry(out); return 0; }
 memset(&fl, 0, sizeof(fl));
 dma_wait();
 disable_interrupts();
 *PI_DOM2_LAT = 0x05; *PI_DOM2_PWD = 0x0C; *PI_DOM2_PGS = 0x0F; *PI_DOM2_RLS = 0x02;
 enable_interrupts();
 /* The ID needs a DMA: a CPU read of the window returns word 0 twice. */
 fl_cmd2(FL_CMD_ID);
 memset(id_buf, 0, sizeof(id_buf));
 data_cache_hit_writeback_invalidate(id_buf, sizeof(id_buf));
 fl_settle();
 dma_read_raw_async(id_buf, FL_BASE, 8);
 dma_wait();
 fl_cmd(FL_CMD_READ);
 fl_settle();
 mfr = id_buf[1] >> 16; dev = id_buf[1] & 0xFFFFu;
 if (id_buf[0] != FL_TYPE_ID) {
  log_printf("save: flash no chip id=%08lx %08lx\n", (unsigned long)id_buf[0], (unsigned long)id_buf[1]);
  return -1;
 }
 for (i = 0; i < sizeof(models)/sizeof(models[0]); ++i)
  if (models[i].mfr == mfr && models[i].dev == dev) { name = models[i].name; fl.word = models[i].word; break; }
 fl.present = 1;
 log_printf("save: flash chip=%s mfr=%04lx dev=%04lx index=%s\n", name, (unsigned long)mfr, (unsigned long)dev,
  fl.word ? "word" : "byte");
 geometry(out);
 return 0;
}
int sys_save_read(uint32_t off, void *dst, uint32_t bytes)
{
 uint8_t bounce[16] __attribute__((aligned(16)));
 uint8_t *out = dst; uint32_t done = 0;
 if (!fl.present || fl.op != OP_NONE || ((off | bytes) & 1u) || off > FL_BYTES || bytes > FL_BYTES - off ||
     ((uintptr_t)dst & 15u)) return -1;
 if (!bytes) return 0;
 dma_wait();
 fl_cmd(FL_CMD_READ);
 while (done < bytes) {
  uint32_t at = off + done, n = bytes - done, span = FL_DMA_SPAN - (at & (FL_DMA_SPAN - 1u)), direct;
  if (n > span) n = span;
  direct = n & ~15u;
  if (direct) {
   /* Whole cache lines straight into the caller's buffer. */
   data_cache_hit_writeback_invalidate(out + done, direct);
   fl_settle();
   dma_read_raw_async(out + done, fl_pi(at), direct);
   dma_wait();
   done += direct;
   continue;
  }
  /* A tail under 16 bytes: its own line (the invalidate must not reach the
   * caller's neighbouring data), then copied. */
  data_cache_hit_writeback_invalidate(bounce, sizeof(bounce));
  fl_settle();
  dma_read_raw_async(bounce, fl_pi(at), n);
  dma_wait();
  memcpy(out + done, bounce, n);
  done += n;
 }
 return 0;
}
int sys_save_erase(uint32_t sector)
{
 if (!fl.present || fl.op != OP_NONE || sector >= FL_SECTORS) return -1;
 dma_wait();
 fl_cmd(FL_CMD_ERASE_AT | (sector * (FL_SECTOR / FL_PAGE)));
 fl_cmd(FL_CMD_ERASE);
 fl_settle();
 fl.op = OP_ERASE;
 if (sys_save_test_busy_us) { fl.t0 = sys_time_us(); fl.hold = sys_save_test_busy_us(1); }
 return 0;
}
/* The chip loads its page buffer from src at the DMA (ares: when the
 * operation executes, at the poll that ends it): src stays untouched until
 * sys_save_poll reports the end. */
int sys_save_program(uint32_t page, const void *src)
{
 if (!fl.present || fl.op != OP_NONE || page >= FL_BYTES / FL_PAGE || ((uintptr_t)src & 15u)) return -1;
 dma_wait();
 fl_cmd(FL_CMD_LOAD);
 data_cache_hit_writeback(src, FL_PAGE);
 fl_settle();
 dma_write_raw_async(src, FL_BASE, FL_PAGE);
 dma_wait();
 fl_cmd(FL_CMD_PROGRAM | page);
 fl_settle();
 fl.op = OP_PROGRAM;
 if (sys_save_test_busy_us) { fl.t0 = sys_time_us(); fl.hold = sys_save_test_busy_us(0); }
 return 0;
}
int sys_save_poll(void)
{
 uint32_t busy, ok, st;
 if (fl.op == OP_NONE) return 0;
 if (fl.hold && sys_time_us() - fl.t0 < fl.hold) return 1;
 busy = fl.op == OP_ERASE ? FL_ST_ERASE_BUSY : FL_ST_PROG_BUSY;
 ok = fl.op == OP_ERASE ? FL_ST_ERASE_OK : FL_ST_PROG_OK;
 dma_wait();
 st = io_read(FL_BASE) & 0xFFu;
 if (st & busy) return 1;
 /* Ended: clear the status latch, back to read mode for the next read. */
 fl_cmd2(FL_CMD_STATUS);
 io_write(FL_BASE, 0);
 fl_cmd(FL_CMD_READ);
 fl_settle();
 if ((st & ok) != ok) {
  log_printf("save: flash %s ended without its ok bit status=%02lx\n", fl.op == OP_ERASE ? "erase" : "program",
   (unsigned long)st);
  fl.op = OP_NONE;
  return -1;
 }
 fl.op = OP_NONE;
 return 0;
}
