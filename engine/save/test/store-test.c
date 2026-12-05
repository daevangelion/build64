/* SPDX-License-Identifier: MIT */
/* save-unit: the slot store (engine/save/save_store.c) and the settings
 * record (engine/save/save_settings.c) over the host medium
 * (plat/host/save.c) at $B64_SAVE_FILE: empty medium, sizes, overwrites,
 * a power cut at every operation of safe overwrites and of an overwrite
 * that reclaims the slot's own copy, corruption, forged and damaged
 * headers, refusals; the settings record: none, round trip, damaged,
 * another cart or version, and the save slots' bytes left as they were.
 * Prints `save-unit: PASS (N checks)`; exit 1 on the first failing group.
 * log_printf and sys_time_us are stand-ins here. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "engine/save/store.h"
#include "engine/core/log.h"
#include "engine/core/sys.h"
#include "b64/res.h"
#define MEDIUM (8u*16384u)
#define SECTOR 16384u
#define PAGE 128u
static char logbuf[16384];
static size_t loglen;
static unsigned checks, failures;
static const char *path;
#define MAX 49024u
static uint8_t snap[MEDIUM], image[MEDIUM];
static uint8_t src[MAX + 64] __attribute__((aligned(16)));
static uint8_t dst[MAX + 64] __attribute__((aligned(16)));
void log_printf(const char *fmt, ...)
{
 va_list ap; int n;
 va_start(ap, fmt);
 if (loglen < sizeof(logbuf)) {
  n = vsnprintf(logbuf + loglen, sizeof(logbuf) - loglen, fmt, ap);
  if (n > 0) loglen += (size_t)n < sizeof(logbuf) - loglen ? (size_t)n : sizeof(logbuf) - loglen - 1;
 }
 va_end(ap);
}
uint32_t sys_time_us(void)
{
 struct timespec t;
 clock_gettime(CLOCK_MONOTONIC, &t);
 return (uint32_t)((uint64_t)t.tv_sec * 1000000u + (uint64_t)t.tv_nsec / 1000u);
}
#define CHECK(c, ...) do { ++checks; if (!(c)) { ++failures; printf("save-unit: FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
static void group_end(const char *name)
{
 if (!failures) return;
 printf("save-unit: group %s failed; log:\n%s", name, logbuf);
 exit(1);
}
static int logged(const char *s) { return strstr(logbuf, s) != NULL; }
/* Payload bytes of `seed`; blank (all 0xFF) page 1 when `blank`. */
static void pattern(uint8_t *p, uint32_t n, uint32_t seed, int blank)
{
 uint32_t i, x = seed * 2654435761u + 12345u;
 for (i = 0; i < n; ++i) { x = x * 1103515245u + 12345u; p[i] = (uint8_t)(x >> 16); }
 if (blank && n > 2u * PAGE) memset(p + PAGE, 0xFF, PAGE);
}
static void info_of(uint8_t *info, uint32_t seed) { uint32_t i; for (i = 0; i < B64_SAVE_INFO_BYTES; ++i) info[i] = (uint8_t)(seed + i * 7u); }
static int mount(void) { loglen = 0; logbuf[0] = 0; return store_mount(); }
static int pump_all(void)
{
 int r = 1; unsigned i;
 for (i = 0; i < 1000000u && r == 1; ++i) r = store_pump(1000);
 return r;
}
/* Write `bytes` of pattern `seed` to `slot` (payload at src + skew). */
static int write_slot(uint32_t slot, uint32_t seed, uint32_t bytes, uint32_t skew, int blank)
{
 uint8_t info[B64_SAVE_INFO_BYTES];
 pattern(src + skew, bytes, seed, blank); info_of(info, seed);
 if (store_write_begin(slot, info, src + skew, bytes)) return -2;
 return pump_all();
}
/* The slot holds exactly pattern `seed` of `bytes`. */
static int holds(uint32_t slot, uint32_t seed, uint32_t bytes, int blank)
{
 b64_save_slot_t s[B64_SAVE_SLOTS]; uint8_t info[B64_SAVE_INFO_BYTES];
 store_slots(s); info_of(info, seed);
 if (s[slot].state != B64_SAVE_OK || s[slot].bytes != bytes || memcmp(s[slot].info, info, sizeof(info))) return 0;
 memset(dst, 0xA5, sizeof(dst));
 if (store_read(slot, dst, sizeof(dst)) != (int32_t)bytes) return 0;
 pattern(src, bytes, seed, blank);
 return !memcmp(dst, src, bytes) && dst[bytes] == 0xA5;
}
static uint32_t seq_of(uint32_t slot) { b64_save_slot_t s[B64_SAVE_SLOTS]; store_slots(s); return s[slot].seq; }
static uint32_t state_of(uint32_t slot) { b64_save_slot_t s[B64_SAVE_SLOTS]; store_slots(s); return s[slot].state; }
static void file_get(uint8_t *to)
{
 FILE *f = fopen(path, "rb");
 if (!f || fread(to, 1, MEDIUM, f) != MEDIUM) { printf("save-unit: cannot read %s\n", path); exit(1); }
 fclose(f);
}
static void file_put(const uint8_t *from)
{
 FILE *f = fopen(path, "wb");
 if (!f || fwrite(from, 1, MEDIUM, f) != MEDIUM || fclose(f)) { printf("save-unit: cannot write %s\n", path); exit(1); }
}
static void fresh(void) { remove(path); }
static uint32_t be32(const uint8_t *p) { return b64_be32(p); }
static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
/* Sector whose page 0 is slot's header with sequence seq, or -1. */
static int header_sector(const uint8_t *m, uint32_t slot, uint32_t seq)
{
 unsigned s;
 for (s = 0; s < 8; ++s) {
  const uint8_t *h = m + s * SECTOR;
  if (!memcmp(h, "B64S", 4) && be32(h + 8) == slot && be32(h + 12) == seq) return (int)s;
 }
 return -1;
}
static int blank_sector(const uint8_t *m)
{
 unsigned s, i;
 for (s = 0; s < 8; ++s) {
  for (i = 0; i < SECTOR && m[s * SECTOR + i] == 0xFF; ++i) { }
  if (i == SECTOR) return (int)s;
 }
 return -1;
}
static void empty_medium(void)
{
 unsigned i;
 fresh();
 CHECK(mount() == 0, "mount of a fresh medium");
 CHECK(B64_SAVE_SLOTS == 2u, "two slots");
 CHECK(store_payload_max() == MAX, "payload max %u", (unsigned)store_payload_max());
 CHECK(logged("save: medium sectors=8 sector=16384 page=128 payload-max=49024\n"), "medium log line");
 for (i = 0; i < B64_SAVE_SLOTS; ++i) CHECK(state_of(i) == B64_SAVE_EMPTY, "slot %u empty", i);
 CHECK(logged("save: slot 1 state=empty seq=0 bytes=0\n"), "empty slot log line");
 CHECK(store_read(0, dst, sizeof(dst)) == -1, "read of an empty slot refused");
 file_get(image);
 for (i = 0; i < MEDIUM && image[i] == 0xFF; ++i) { }
 CHECK(i == MEDIUM, "fresh medium all 0xFF");
 group_end("empty");
}
static void sizes(void)
{
 static const uint32_t size[] = {1, 127, 128, 129, 16000, 16255, 16256, 16257, 32640, 32641, MAX};
 unsigned i, calls;
 int r;
 for (i = 0; i < sizeof(size)/sizeof(size[0]); ++i) {
  uint32_t skew = i & 1u ? 1u : 0u, seq0 = seq_of(0);
  CHECK(write_slot(0, 100 + i, size[i], skew, i == 4) == 0, "write slot 0 of %u", (unsigned)size[i]);
  CHECK(seq_of(0) > seq0, "sequence grows");
  CHECK(holds(0, 100 + i, size[i], i == 4), "slot 0 holds %u bytes before mount", (unsigned)size[i]);
  CHECK(mount() == 0 && holds(0, 100 + i, size[i], i == 4), "slot 0 holds %u bytes after mount", (unsigned)size[i]);
  CHECK(state_of(1) == B64_SAVE_EMPTY, "slot 1 empty");
 }
 CHECK(store_read(0, dst, MAX - 1) == -1, "read into a short buffer refused");
 CHECK(store_read(0, dst + 8, sizeof(dst) - 8) == -1, "read into an unaligned buffer refused");
 /* Budget 0: one operation per pump call; 3 erases, 383 pages, 1 header. */
 pattern(src, MAX, 7, 0);
 CHECK(store_write_begin(0, NULL, src, MAX) == 0, "begin");
 for (calls = 0, r = 1; r == 1 && calls < 100000u; ++calls) r = store_pump(0);
 CHECK(r == 0 && calls == 388, "budget-0 write took %u calls (want 387 operations + 1)", calls);
 CHECK(logged("ops=387\n"), "commit log names 387 operations");
 group_end("sizes");
}
static void fill_all(void)
{
 unsigned round, slot;
 for (round = 0; round < 5; ++round)
  CHECK(write_slot(0, 200 + round, 1000 + round * 5000u, 0, 0) == 0, "overwrite slot 0 round %u", round);
 CHECK(mount() == 0 && holds(0, 204, 21000, 0), "slot 0 after overwrites");
 /* Both slots at the maximum: 6 sectors held, every rewrite reclaims. */
 for (round = 0; round < 12; ++round) {
  for (slot = 0; slot < B64_SAVE_SLOTS; ++slot)
   CHECK(write_slot(slot, 300 + round * 3u + slot, MAX, slot, 0) == 0, "max write round %u slot %u", round, slot);
  CHECK(mount() == 0, "mount");
  for (slot = 0; slot < B64_SAVE_SLOTS; ++slot)
   CHECK(holds(slot, 300 + round * 3u + slot, MAX, 0), "round %u slot %u after mount", round, slot);
 }
 loglen = 0;
 CHECK(write_slot(1, 399, MAX, 0, 0) == 0 && logged("save: slot 1 write reclaims its own copy (not power-cut safe)\n"),
  "a rewrite with too few free sectors reclaims and says so");
 /* Mixed sizes round the medium. */
 for (round = 0; round < 20; ++round)
  CHECK(write_slot(round & 1u, 900 + round, 1000u + round * 2400u, round & 3u, 0) == 0, "mixed write %u", round);
 CHECK(mount() == 0 && holds(0, 918, 1000u + 18u * 2400u, 0) && holds(1, 919, 1000u + 19u * 2400u, 0), "mixed after mount");
 group_end("fill");
}
static void refusals(void)
{
 uint8_t info[B64_SAVE_INFO_BYTES] = {0};
 pattern(src, MAX + 1, 9, 0);
 CHECK(store_write_begin(B64_SAVE_SLOTS, info, src, 10) == -1, "bad slot refused");
 CHECK(store_write_begin(0, info, src, MAX + 1) == -1, "payload over max refused");
 CHECK(store_write_begin(0, info, NULL, 10) == -1, "NULL payload refused");
 CHECK(store_write_begin(1, info, src, 5000) == 0, "begin");
 CHECK(store_write_begin(0, info, src, 10) == -1, "write while busy refused");
 CHECK(store_read(0, dst, sizeof(dst)) == -1, "read while busy refused");
 CHECK(store_test_corrupt(0, 0) == -1, "corrupt while busy refused");
 CHECK(pump_all() == 0, "write completes");
 CHECK(store_pump(1000) == 0, "pump after the end repeats the result");
 CHECK(store_test_corrupt(1, 5000) == -1, "corrupt past the payload refused");
 group_end("refusals");
}
/* Known state: slot 0 A (2 sectors), slot 1 B2 (2 sectors, B1 stale beside
 * it): 4 sectors free, every overwrite of slot 1 is safe. */
static void known_state(void)
{
 fresh();
 CHECK(mount() == 0, "mount");
 CHECK(write_slot(0, 400, 20000, 0, 1) == 0, "A");
 CHECK(write_slot(1, 401, 32640, 0, 0) == 0, "B1");
 CHECK(write_slot(1, 402, 32640, 1, 0) == 0, "B2");
 CHECK(mount() == 0, "mount");
 file_get(snap);
}
static int known_holds(void) { return holds(0, 400, 20000, 1) && holds(1, 402, 32640, 0); }
/* Cut the overwrite of slot 1 by `seed` after every operation count until
 * the write commits; returns its operation count. */
static uint32_t cut_series(uint32_t seed, uint32_t bytes, int blank)
{
 uint32_t n, seqs[B64_SAVE_SLOTS], s;
 for (n = 1; n < 1000; ++n) {
  int r;
  file_put(snap);
  CHECK(mount() == 0 && known_holds(), "known state before cut %u", (unsigned)n);
  for (s = 0; s < B64_SAVE_SLOTS; ++s) seqs[s] = seq_of(s);
  store_test_cut(n);
  loglen = 0;
  r = write_slot(1, seed, bytes, 3, blank);
  CHECK(!logged("reclaims"), "overwrite with room is safe");
  if (r == 0) {
   CHECK(holds(1, seed, bytes, blank), "committed at %u operations", (unsigned)n);
   CHECK(mount() == 0 && holds(1, seed, bytes, blank) && holds(0, 400, 20000, 1), "new copy after remount");
   return n;
  }
  CHECK(r == -1 && logged("failed (cut)"), "cut %u fails the write (r=%d)", (unsigned)n, r);
  CHECK(seq_of(1) == seqs[1], "slot table unchanged by the cut write");
  CHECK(mount() == 0, "power-on after cut %u", (unsigned)n);
  CHECK(known_holds(), "cut after %u operations: previous payloads stand", (unsigned)n);
  for (s = 0; s < B64_SAVE_SLOTS; ++s) CHECK(seq_of(s) == seqs[s], "cut %u: slot %u sequence", (unsigned)n, (unsigned)s);
  if (failures) { printf("save-unit: cut series %u stopped at operation %u\n", (unsigned)seed, (unsigned)n); return 0; }
 }
 return 0;
}
/* Slot 0 holds 3 sectors, slot 1 holds 3 (its older 1-sector copy stale in
 * a free sector): 2 free, so a 3-sector overwrite of slot 1 reclaims its
 * own copy. A cut anywhere leaves slot 0 whole and slot 1 either its
 * previous copy (before the erase reaches it) or empty: never the stale
 * older copy, never data reported OK that is not a written payload. */
static uint32_t reclaim_series(void)
{
 static uint8_t start[MEDIUM];
 uint32_t n, seq0, seq1, nfree = 2;
 fresh();
 CHECK(mount() == 0 && write_slot(0, 450, MAX, 0, 0) == 0, "slot 0 at 3 sectors");
 CHECK(write_slot(1, 451, 1000, 0, 0) == 0, "slot 1 older copy, 1 sector");
 CHECK(write_slot(1, 452, 40000, 1, 1) == 0, "slot 1 at 3 sectors");
 CHECK(mount() == 0 && holds(0, 450, MAX, 0) && holds(1, 452, 40000, 1), "reclaim start state");
 file_get(start);
 CHECK(header_sector(start, 1, seq_of(1) - 1) >= 0, "the stale older copy of slot 1 is on the medium");
 seq0 = seq_of(0); seq1 = seq_of(1);
 for (n = 1; n < 1000; ++n) {
  int r;
  file_put(start);
  CHECK(mount() == 0, "mount before cut %u", (unsigned)n);
  store_test_cut(n);
  loglen = 0;
  r = write_slot(1, 453, MAX, 2, 0);
  CHECK(logged("save: slot 1 write reclaims its own copy (not power-cut safe)\n"), "reclaim logged");
  if (r == 0) {
   CHECK(mount() == 0 && holds(1, 453, MAX, 0) && holds(0, 450, MAX, 0), "reclaim commit after remount");
   return n;
  }
  CHECK(r == -1, "cut %u fails the write", (unsigned)n);
  CHECK(n <= nfree ? holds(1, 452, 40000, 1) : state_of(1) == B64_SAVE_EMPTY, "cut %u: slot 1 table", (unsigned)n);
  CHECK(mount() == 0 && holds(0, 450, MAX, 0) && seq_of(0) == seq0, "cut %u: slot 0 whole", (unsigned)n);
  if (n <= nfree) CHECK(holds(1, 452, 40000, 1) && seq_of(1) == seq1, "cut %u: slot 1 previous copy untouched", (unsigned)n);
  else CHECK(state_of(1) == B64_SAVE_EMPTY, "cut %u: slot 1 empty, not its stale copy (state %u seq %u)", (unsigned)n,
   (unsigned)state_of(1), (unsigned)seq_of(1));
  if (failures) { printf("save-unit: reclaim series stopped at operation %u\n", (unsigned)n); return 0; }
 }
 return 0;
}
static void power_cuts(void)
{
 uint32_t ops;
 known_state();
 ops = cut_series(500, MAX, 0);
 CHECK(ops == 387, "3-sector overwrite: %u operations (3 erases + 383 pages + header)", (unsigned)ops);
 known_state();
 ops = cut_series(501, 1000, 1);
 CHECK(ops == 9, "1000-byte overwrite with a blank page: %u operations (1 erase + 7 pages + header)", (unsigned)ops);
 ops = reclaim_series();
 CHECK(ops == 387, "reclaiming overwrite: %u operations", (unsigned)ops);
 group_end("power cuts");
}
static void corruption(void)
{
 uint32_t seq1;
 file_put(snap);
 CHECK(mount() == 0 && known_holds(), "known state");
 seq1 = seq_of(1);
 CHECK(store_test_corrupt(1, 1234) == 0, "corrupt slot 1 byte 1234");
 CHECK(store_read(1, dst, sizeof(dst)) == -1, "read verifies the payload again");
 CHECK(mount() == 0 && state_of(1) == B64_SAVE_CORRUPT && seq_of(1) == seq1, "slot 1 corrupt after mount");
 CHECK(logged("save: slot 1 state=corrupt"), "corrupt log line");
 CHECK(store_read(1, dst, sizeof(dst)) == -1, "corrupt slot refused");
 CHECK(holds(0, 400, 20000, 1), "slot 0 unaffected");
 CHECK(write_slot(1, 600, 32640, 0, 0) == 0 && holds(1, 600, 32640, 0), "corrupt slot rewritten");
 CHECK(mount() == 0 && holds(1, 600, 32640, 0) && holds(0, 400, 20000, 1), "after remount");
 /* A byte whose bit 0 is clear: a neighbour with bit 0 set is flipped. */
 memset(src, 0x02, 64); src[10] = 0x00; src[13] = 0x81;
 CHECK(store_write_begin(0, NULL, src, 64) == 0 && pump_all() == 0, "even payload written");
 CHECK(store_test_corrupt(0, 10) == 0 && logged("save: test corrupt slot 0 byte=13\n"), "flip lands on byte 13");
 CHECK(mount() == 0 && state_of(0) == B64_SAVE_CORRUPT, "neighbour flip makes the slot corrupt");
 memset(src, 0x02, 64);
 CHECK(store_write_begin(0, NULL, src, 64) == 0 && pump_all() == 0, "all-even payload written");
 CHECK(store_test_corrupt(0, 10) == -1, "no byte with bit 0 set: refused");
 group_end("corruption");
}
static void headers(void)
{
 uint8_t h[PAGE]; int s;
 uint32_t seq;
 /* A damaged newest header: the slot falls back to its previous copy. */
 file_put(snap);
 CHECK(mount() == 0, "mount");
 CHECK(write_slot(0, 700, 3000, 0, 0) == 0, "slot 0 rewritten");
 seq = seq_of(0);
 file_get(image);
 s = header_sector(image, 0, seq);
 CHECK(s >= 0, "header of the new copy found");
 if (s >= 0) image[s * SECTOR + 124] ^= 0x01;
 file_put(image);
 CHECK(mount() == 0 && holds(0, 400, 20000, 1) && seq_of(0) != seq, "bad header CRC ignored: previous copy stands");
 /* A forged header, newest of all, in a blank sector: ignored with a bad
  * CRC; with a good one it is read (positive control: slot 0 corrupt). */
 fresh();
 CHECK(mount() == 0 && write_slot(0, 800, 1000, 0, 0) == 0, "slot 0 written");
 seq = seq_of(0);
 file_get(image);
 s = blank_sector(image);
 CHECK(s >= 0, "blank sector found");
 memset(h, 0, sizeof(h)); memcpy(h, "B64S", 4); put32(h + 4, 1); put32(h + 8, 0); put32(h + 12, 0x7FFFFFF0u);
 put32(h + 16, 100); put32(h + 20, 0x12345678u); h[24] = 1; memset(h + 25, 0xFF, 8); h[25] = (uint8_t)s;
 put32(h + 124, b64_crc32(0, h, 124) ^ 0x80u);
 memcpy(image + s * SECTOR, h, PAGE);
 file_put(image);
 CHECK(mount() == 0 && holds(0, 800, 1000, 0) && seq_of(0) == seq, "forged header with a bad CRC ignored");
 put32(h + 124, b64_crc32(0, h, 124));
 memcpy(image + s * SECTOR, h, PAGE);
 file_put(image);
 CHECK(mount() == 0 && state_of(0) == B64_SAVE_CORRUPT && seq_of(0) == 0x7FFFFFF0u, "control: the same header with a good CRC is read");
 CHECK(write_slot(1, 801, 2000, 0, 0) == 0 && seq_of(1) == 0x7FFFFFF1u, "next sequence above every valid header");
 group_end("headers");
}
/* The settings record: 16 bytes of `seed` for cart `cart`, written whole. */
static int write_settings(uint32_t cart, uint32_t seed)
{
 uint8_t d[B64_SAVE_SETTINGS_BYTES];
 pattern(d, sizeof(d), seed, 0);
 if (settings_write(cart, d)) return -2;
 return pump_all();
}
static int settings_hold(uint32_t cart, uint32_t seed)
{
 uint8_t d[B64_SAVE_SETTINGS_BYTES], want[B64_SAVE_SETTINGS_BYTES];
 pattern(want, sizeof(want), seed, 0); memset(d, 0xA5, sizeof(d));
 return settings_read(cart, d) == 0 && !memcmp(d, want, sizeof(d));
}
/* The sectors of slot `slot`'s current copy (its header lists them). */
static uint32_t copy_mask(const uint8_t *m, uint32_t slot)
{
 int s = header_sector(m, slot, seq_of(slot)); uint32_t i, mask = 0;
 if (s < 0) return 0;
 for (i = 0; i < m[s * SECTOR + 24]; ++i) mask |= 1u << m[s * SECTOR + 25 + i];
 return mask;
}
/* The sector of the newest settings header on medium image m, or -1. */
static int settings_sector(const uint8_t *m)
{
 int s, best = -1;
 for (s = 0; s < 8; ++s) {
  const uint8_t *h = m + s * SECTOR;
  if (!memcmp(h, "B64S", 4) && be32(h + 8) == B64_SAVE_SETTINGS && (best < 0 || be32(h + 12) > be32(m + best * SECTOR + 12)))
   best = s;
 }
 return best;
}
static void settings(void)
{
 uint8_t d[B64_SAVE_SETTINGS_BYTES], h[PAGE]; int s; uint32_t i, saves;
 /* None: a fresh medium, and a medium of saves only (as written before
  * the record existed), read as no record. */
 fresh();
 CHECK(mount() == 0 && settings_read(7, d) == -1, "fresh medium: no record");
 CHECK(logged("save: settings state=empty seq=0\n"), "settings log line");
 file_put(snap);
 CHECK(mount() == 0 && known_holds() && settings_read(7, d) == -1, "saves only: no record, both slots hold");
 /* Round trip, newest wins, before and after a mount. */
 CHECK(write_settings(7, 1000) == 0 && settings_hold(7, 1000), "record written");
 CHECK(logged("save: write slot 2 committed"), "settings commit log line");
 CHECK(mount() == 0 && settings_hold(7, 1000) && known_holds(), "record and saves after mount");
 CHECK(write_settings(7, 1001) == 0 && mount() == 0 && settings_hold(7, 1001), "rewritten record after mount");
 /* The save slots untouched: their copies' sectors byte-equal to the
  * medium before any record, and the record in a sector of neither. */
 file_get(image);
 saves = copy_mask(snap, 0) | copy_mask(snap, 1);
 CHECK(saves && copy_mask(image, 0) == copy_mask(snap, 0) && copy_mask(image, 1) == copy_mask(snap, 1), "slots' sectors kept");
 for (i = 0; i < 8; ++i)
  if (saves >> i & 1u) CHECK(!memcmp(image + i * SECTOR, snap + i * SECTOR, SECTOR), "save sector %u unchanged", (unsigned)i);
 s = settings_sector(image);
 CHECK(s >= 0 && !(saves >> s & 1u) && be32(image + s * SECTOR + 16) == 0 && image[s * SECTOR + 24] == 1,
  "record: one sector of its own, no payload");
 /* Another cart's record: none for this cart. */
 CHECK(settings_read(8, d) == -1, "another cart's record refused");
 /* Saves after the record: written and kept beside it, also when both
  * slots hold 3 sectors (a rewrite then reclaims its own copy). */
 CHECK(write_slot(0, 1100, MAX, 0, 0) == 0 && write_slot(1, 1101, MAX, 1, 0) == 0 && write_slot(0, 1102, MAX, 0, 0) == 0,
  "3-sector saves beside the record");
 CHECK(mount() == 0 && holds(0, 1102, MAX, 0) && holds(1, 1101, MAX, 0) && settings_hold(7, 1001), "saves and record after mount");
 CHECK(write_settings(7, 1002) == 0 && mount() == 0 && settings_hold(7, 1002) && holds(0, 1102, MAX, 0) && holds(1, 1101, MAX, 0),
  "record rewritten beside full slots");
 /* Damaged: a header byte (header CRC fails) with no older record left:
  * none. A record whose own CRC fails under a good header CRC: none. */
 fresh();
 CHECK(mount() == 0 && write_settings(7, 1200) == 0, "single record");
 file_get(image);
 s = settings_sector(image);
 CHECK(s >= 0, "record header found");
 if (s >= 0) {
  memcpy(h, image + s * SECTOR, PAGE);
  image[s * SECTOR + 36 + 10] ^= 0x10;
  file_put(image);
  CHECK(mount() == 0 && settings_read(7, d) == -1, "damaged record header: no record");
  memcpy(h + 36 + 10, image + s * SECTOR + 36 + 10, 1); put32(h + 124, b64_crc32(0, h, 124));
  memcpy(image + s * SECTOR, h, PAGE);
  file_put(image);
  CHECK(mount() == 0 && settings_read(7, d) == -1, "record CRC fails under a good header CRC: no record");
  /* Another version, its CRCs good: none. Positive control: the
   * untouched record reads. */
  memcpy(h, image + s * SECTOR, PAGE); h[36 + 10] ^= 0x10; h[36 + 4] = 2;
  put32(h + 36 + 76, b64_crc32(0, h + 36, 76)); put32(h + 124, b64_crc32(0, h, 124));
  memcpy(image + s * SECTOR, h, PAGE);
  file_put(image);
  CHECK(mount() == 0 && settings_read(7, d) == -1, "record of version 2: no record");
  h[36 + 4] = 1; put32(h + 36 + 76, b64_crc32(0, h + 36, 76)); put32(h + 124, b64_crc32(0, h, 124));
  memcpy(image + s * SECTOR, h, PAGE);
  file_put(image);
  CHECK(mount() == 0 && settings_hold(7, 1200), "control: the restored record reads");
 }
 /* A damaged newest record with an older one standing: the older one. */
 CHECK(write_settings(7, 1201) == 0, "newer record");
 file_get(image);
 s = settings_sector(image);
 if (s >= 0) image[s * SECTOR + 124] ^= 0x01;
 file_put(image);
 CHECK(s >= 0 && mount() == 0 && settings_hold(7, 1200), "damaged newest record: the older record stands");
 group_end("settings");
}
int main(void)
{
 static char def[1024];
 path = getenv("B64_SAVE_FILE");
 if (!path || !*path) {
  const char *t = getenv("TMPDIR");
  snprintf(def, sizeof(def), "%s/b64-store-test.fla", t && *t ? t : "/tmp");
  if (setenv("B64_SAVE_FILE", def, 1)) return 1;
  path = def;
 }
 empty_medium();
 sizes();
 fill_all();
 refusals();
 power_cuts();
 corruption();
 headers();
 settings();
 remove(path);
 printf("save-unit: PASS (%u checks)\n", checks);
 return 0;
}
