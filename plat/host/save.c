/* SPDX-License-Identifier: MIT */
/* Ported from MIT hl64 30fec65 (plat/host/flash_host.c). */
/* The host's save medium (engine/save/medium.h, docs/formats/n64-save.md
 * section 1): a file of the cart FlashRAM's geometry, 8 sectors of 16 KiB in
 * 128-byte pages, at $B64_SAVE_FILE (default $TMPDIR/b64-save.fla, TMPDIR
 * default /tmp), created all 0xFF (an erased chip) when absent. Erase fills
 * the sector with 0xFF, program ANDs the page into the file. Every operation
 * completes when it starts and is written through unbuffered, so a process
 * killed between operations leaves what a power cut would; sys_save_poll is
 * 0, or busy for the test scenes' chip timing (sys_save_test_busy_us).
 * sys_save_init reopens the file (a mount is a power-on). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "engine/save/medium.h"
#include "engine/core/log.h"
#include "engine/core/sys.h"
#define FL_PAGE 128u
#define FL_SECTOR (128u*FL_PAGE)
#define FL_SECTORS 8u
#define FL_BYTES (FL_SECTORS*FL_SECTOR)
static FILE *fl;
static uint8_t fill[FL_SECTOR];
/* The test scenes' real-chip timing (sys_save_test_busy_us): the operation
 * started at t0 is busy for `hold` microseconds. */
static uint32_t t0, hold;
static int busy(void) { return hold && sys_time_us() - t0 < hold; }
static void started(int erase) { if (sys_save_test_busy_us) { t0 = sys_time_us(); hold = sys_save_test_busy_us(erase); } }
static int fl_write(uint32_t off, const void *src, uint32_t bytes)
{
 return fseek(fl, (long)off, SEEK_SET) || fwrite(src, 1, bytes, fl) != bytes || fflush(fl) ? -1 : 0;
}
int sys_save_init(b64_medium_t *out)
{
 char path[1024]; const char *env = getenv("B64_SAVE_FILE"), *tmp = getenv("TMPDIR"); unsigned s;
 if (fl) { fclose(fl); fl = NULL; }
 hold = 0;
 if (env && *env) snprintf(path, sizeof(path), "%s", env);
 else snprintf(path, sizeof(path), "%s/b64-save.fla", tmp && *tmp ? tmp : "/tmp");
 fl = fopen(path, "r+b");
 if (!fl) {
  if (!(fl = fopen(path, "w+b"))) { log_printf("save: host medium %s cannot be created\n", path); return -1; }
  setvbuf(fl, NULL, _IONBF, 0);
  memset(fill, 0xFF, sizeof(fill));
  for (s = 0; s < FL_SECTORS; ++s)
   if (fl_write(s * FL_SECTOR, fill, FL_SECTOR)) {
    log_printf("save: host medium %s cannot be written\n", path); fclose(fl); fl = NULL; return -1;
   }
 } else setvbuf(fl, NULL, _IONBF, 0);
 if (fseek(fl, 0, SEEK_END) || ftell(fl) != (long)FL_BYTES) {
  log_printf("save: host medium %s is not %u bytes\n", path, FL_BYTES); fclose(fl); fl = NULL; return -1;
 }
 out->sectors = FL_SECTORS; out->sector_bytes = FL_SECTOR; out->page_bytes = FL_PAGE;
 return 0;
}
int sys_save_read(uint32_t off, void *dst, uint32_t bytes)
{
 if (!fl || ((off | bytes) & 1u) || off > FL_BYTES || bytes > FL_BYTES - off || ((uintptr_t)dst & 15u)) return -1;
 return fseek(fl, (long)off, SEEK_SET) || fread(dst, 1, bytes, fl) != bytes ? -1 : 0;
}
int sys_save_erase(uint32_t sector)
{
 if (!fl || sector >= FL_SECTORS || busy()) return -1;
 started(1);
 memset(fill, 0xFF, sizeof(fill));
 return fl_write(sector * FL_SECTOR, fill, FL_SECTOR);
}
int sys_save_program(uint32_t page, const void *src)
{
 const uint8_t *in = src; unsigned i;
 if (!fl || page >= FL_BYTES / FL_PAGE || ((uintptr_t)src & 15u) || busy() ||
     fseek(fl, (long)(page * FL_PAGE), SEEK_SET) || fread(fill, 1, FL_PAGE, fl) != FL_PAGE) return -1;
 started(0);
 for (i = 0; i < FL_PAGE; ++i) fill[i] &= in[i];
 return fl_write(page * FL_PAGE, fill, FL_PAGE);
}
int sys_save_poll(void) { return busy(); }
