/* SPDX-License-Identifier: MIT */
/* The slot store (engine/save/store.h, docs/formats/n64-save.md section 2),
 * code unit `save` text; its state below is resident bss. A copy is
 * ceil((payload + page) / sector) sectors, 1..K_MAX, listed in its header,
 * the first page of its first sector; the payload follows in the listed
 * sectors. A write erases free sectors, programs the payload pages and
 * programs the header LAST, one medium operation at a time: until the
 * header lands the slot's previous copy is the newest valid one, so a power
 * cut at any point leaves either copy whole. When the free sectors are too
 * few the write also takes the target slot's own copy (free sectors erased
 * first, then that copy's header sector): a cut then leaves the slot empty
 * or its previous copy untouched, never another slot's loss. A copy is
 * valid when its header and payload CRCs match; mount takes per slot the
 * newest header that shares no sector with a newer accepted copy. Store
 * slot 2 (B64_SAVE_SETTINGS) is the settings record's: a copy with no
 * payload, its record in the header's info (docs/formats/n64-save.md 4);
 * the slot calls below serve the two save slots only. */
#include <string.h>
#include "engine/save/store.h"
#include "engine/save/medium.h"
#include "engine/core/sys.h"
#include "engine/core/log.h"
#include "b64/res.h"
#define PAGE 128u          /* header = one page; the medium's page must be this */
#define SECTORS_MAX 32u    /* sectors the tables hold */
#define LIST 8u            /* sector numbers a header lists */
#define K_MAX 3u           /* sectors a copy takes at most */
#define NONE 0xFFu
#define STORE_SLOTS (B64_SAVE_SLOTS + 1u)   /* the save slots and the settings record */
/* Header offsets (big endian words). */
enum { H_MAGIC = 0, H_VERSION = 4, H_SLOT = 8, H_SEQ = 12, H_BYTES = 16, H_PCRC = 20, H_K = 24, H_LIST = 25,
 H_RES0 = 33, H_INFO = 36, H_RES1 = 116, H_CRC = 124 };
#define VERSION 1u
typedef struct { uint32_t seq, bytes, crc; uint8_t slot, k, list[LIST]; } copy_t;
enum { W_IDLE, W_RUN, W_DONE };
static b64_medium_t med;
static int present;
static uint32_t kmax, pmax, max_seq, alloc_next;
static copy_t cand[SECTORS_MAX];          /* mount: the header page 0 of each sector holds */
static copy_t cur[STORE_SLOTS];           /* each slot's current copy (seq 0 none) */
static uint8_t owner[SECTORS_MAX];        /* slot whose current copy holds the sector, NONE free */
static b64_save_slot_t slots[STORE_SLOTS];
/* Staging for every program and read through the store: the medium wants
 * 16-byte aligned pages, the caller's payload need not be. Untouched while
 * a program from it runs (the chip may load it late). */
static uint8_t page[PAGE] __attribute__((aligned(16)));
static uint32_t cut_next;
static struct {
 const uint8_t *src;
 copy_t copy;
 uint8_t info[B64_SAVE_INFO_BYTES];
 uint32_t next, npages, ops, cut;
 uint8_t phase, inflight, lost; /* lost: an erase reached the slot's own copy */
 int result;
} wr;
static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
/* Medium offset of byte `pos` of a copy (pos 0 = its header). */
static uint32_t copy_off(const copy_t *c, uint32_t pos) { return c->list[pos / med.sector_bytes] * med.sector_bytes + pos % med.sector_bytes; }
static int zero(const uint8_t *p, uint32_t n) { while (n--) if (*p++) return 0; return 1; }
/* A header page found at page 0 of `sector`: 1 and *c filled when sane. */
static int parse(const uint8_t *h, uint32_t sector, copy_t *c)
{
 uint32_t i, j, seen = 0;
 if (memcmp(h + H_MAGIC, "B64S", 4) || b64_be32(h + H_VERSION) != VERSION ||
     b64_crc32(0, h, H_CRC) != b64_be32(h + H_CRC) || !zero(h + H_RES0, H_INFO - H_RES0) ||
     !zero(h + H_RES1, H_CRC - H_RES1)) return 0;
 c->slot = (uint8_t)b64_be32(h + H_SLOT); c->seq = b64_be32(h + H_SEQ); c->bytes = b64_be32(h + H_BYTES);
 c->crc = b64_be32(h + H_PCRC); c->k = h[H_K];
 if (b64_be32(h + H_SLOT) >= STORE_SLOTS || !c->seq || !c->k || c->k > kmax || h[H_LIST] != sector ||
     c->bytes > c->k * med.sector_bytes - PAGE) return 0;
 for (i = 0; i < LIST; ++i) {
  j = h[H_LIST + i]; c->list[i] = (uint8_t)j;
  if (i >= c->k) { if (j != NONE) return 0; continue; }
  if (j >= med.sectors || (seen >> j & 1u)) return 0;
  seen |= 1u << j;
 }
 return 1;
}
static uint32_t mask(const copy_t *c) { uint32_t m = 0, i; for (i = 0; i < c->k; ++i) m |= 1u << c->list[i]; return m; }
/* Read `n` bytes of copy byte `pos` (page-aligned, n <= PAGE, within one
 * page) into page[]; an odd tail is read as a whole even pair. */
static int read_page(const copy_t *c, uint32_t pos, uint32_t n) { return sys_save_read(copy_off(c, pos), page, (n + 1u) & ~1u); }
static int payload_ok(const copy_t *c)
{
 uint32_t done = 0, n, crc = 0;
 while (done < c->bytes) {
  n = c->bytes - done; if (n > PAGE) n = PAGE;
  if (read_page(c, PAGE + done, n)) return 0;
  crc = b64_crc32(crc, page, n); done += n;
 }
 return crc == c->crc;
}
static void idle_medium(void) { while (sys_save_poll() > 0) { } }
int store_mount(void)
{
 static const char *const names[] = {"empty", "ok", "corrupt"};
 uint32_t s, i, used = 0, done = 0;
 if (wr.phase == W_RUN) { if (wr.inflight) idle_medium(); wr.phase = W_DONE; wr.result = -1; }
 wr.inflight = 0;
 present = 0; kmax = pmax = max_seq = alloc_next = 0;
 memset(cur, 0, sizeof(cur)); memset(owner, NONE, sizeof(owner)); memset(slots, 0, sizeof(slots));
 memset(cand, 0, sizeof(cand));
 if (sys_save_init(&med)) { log_printf("save: no medium\n"); return -1; }
 if (med.page_bytes != PAGE || med.sector_bytes % PAGE || med.sector_bytes < 2u * PAGE || med.sectors > SECTORS_MAX ||
     med.sectors < K_MAX) {
  log_printf("save: medium unsupported sectors=%lu sector=%lu page=%lu\n", (unsigned long)med.sectors,
   (unsigned long)med.sector_bytes, (unsigned long)med.page_bytes);
  return -1;
 }
 kmax = K_MAX;
 pmax = kmax * med.sector_bytes - PAGE;
 for (s = 0; s < med.sectors; ++s)
  if (sys_save_read(s * med.sector_bytes, page, PAGE) || !parse(page, s, &cand[s])) cand[s].seq = 0;
  else if (cand[s].seq > max_seq) max_seq = cand[s].seq;
 /* Newest first; a copy sharing a sector with a newer accepted one lost
  * those sectors to it and is not a copy any more. */
 for (;;) {
  copy_t *c = NULL;
  for (s = 0; s < med.sectors; ++s)
   if (cand[s].seq && !(done >> s & 1u) && (!c || cand[s].seq > c->seq)) c = &cand[s];
  if (!c) break;
  done |= 1u << c->list[0];
  if (mask(c) & used) continue;
  used |= mask(c);
  if (!cur[c->slot].seq) cur[c->slot] = *c;
 }
 for (i = 0; i < STORE_SLOTS; ++i) {
  copy_t *c = &cur[i];
  if (c->seq) {
   for (s = 0; s < c->k; ++s) owner[c->list[s]] = (uint8_t)i;
   slots[i].seq = c->seq; slots[i].bytes = c->bytes;
   if (!read_page(c, 0, PAGE)) memcpy(slots[i].info, page + H_INFO, B64_SAVE_INFO_BYTES);
   slots[i].state = payload_ok(c) ? B64_SAVE_OK : B64_SAVE_CORRUPT;
  }
 }
 present = 1;
 log_printf("save: medium sectors=%lu sector=%lu page=%lu payload-max=%lu\n", (unsigned long)med.sectors,
  (unsigned long)med.sector_bytes, (unsigned long)med.page_bytes, (unsigned long)pmax);
 for (i = 0; i < B64_SAVE_SLOTS; ++i)
  log_printf("save: slot %lu state=%s seq=%lu bytes=%lu\n", (unsigned long)i, names[slots[i].state],
   (unsigned long)slots[i].seq, (unsigned long)slots[i].bytes);
 log_printf("save: settings state=%s seq=%lu\n", names[slots[B64_SAVE_SETTINGS].state],
  (unsigned long)slots[B64_SAVE_SETTINGS].seq);
 return 0;
}
uint32_t store_payload_max(void) { return present ? pmax : 0; }
void store_slots(b64_save_slot_t out[B64_SAVE_SLOTS]) { memcpy(out, slots, B64_SAVE_SLOTS * sizeof(slots[0])); }
int store_settings_info(uint8_t info[B64_SAVE_INFO_BYTES])
{
 if (!present || slots[B64_SAVE_SETTINGS].state != B64_SAVE_OK) return -1;
 memcpy(info, slots[B64_SAVE_SETTINGS].info, B64_SAVE_INFO_BYTES);
 return 0;
}
static int begin(uint32_t slot, const uint8_t *info, const uint8_t *payload, uint32_t bytes)
{
 uint32_t k, n = 0, i, s, nfree;
 if (!present || wr.phase == W_RUN || bytes > pmax || (bytes && !payload)) return -1;
 k = (PAGE + bytes + med.sector_bytes - 1u) / med.sector_bytes;
 memset(&wr.copy, 0, sizeof(wr.copy)); memset(wr.copy.list, NONE, LIST);
 /* Free = no slot's current copy, the rewritten slot's included; the
  * first free sector after the last allocation spreads the wear. */
 for (i = 0; i < med.sectors && n < k; ++i) {
  s = (alloc_next + i) % med.sectors;
  if (owner[s] == NONE) wr.copy.list[n++] = (uint8_t)s;
 }
 nfree = n;
 /* Too few: the slot's own copy, its header sector first. Listed (and so
  * erased) after every free sector: until its header sector's erase the
  * previous copy stands and no stale copy of the slot is left to win. */
 for (i = 0; i < cur[slot].k && n < k; ++i) wr.copy.list[n++] = cur[slot].list[i];
 log_printf("save: slot %lu write bytes=%lu k=%lu free=%lu sectors=%u,%u,%u,%u\n", (unsigned long)slot, (unsigned long)bytes,
  (unsigned long)k, (unsigned long)nfree, wr.copy.list[0], wr.copy.list[1], wr.copy.list[2], wr.copy.list[3]);
 if (n < k) return -1;
 if (nfree < k) log_printf("save: slot %lu write reclaims its own copy (not power-cut safe)\n", (unsigned long)slot);
 if (nfree) alloc_next = (wr.copy.list[nfree - 1] + 1u) % med.sectors;
 wr.copy.slot = (uint8_t)slot; wr.copy.k = (uint8_t)k; wr.copy.bytes = bytes;
 if (info) memcpy(wr.info, info, B64_SAVE_INFO_BYTES); else memset(wr.info, 0, B64_SAVE_INFO_BYTES);
 wr.src = payload; wr.npages = (bytes + PAGE - 1u) / PAGE;
 wr.next = wr.ops = 0; wr.cut = cut_next; cut_next = 0;
 wr.inflight = wr.lost = 0; wr.phase = W_RUN; wr.result = 1;
 return 0;
}
int store_write_begin(uint32_t slot, const uint8_t *info, const uint8_t *payload, uint32_t bytes)
{ return slot < B64_SAVE_SLOTS ? begin(slot, info, payload, bytes) : -1; }
int store_settings_begin(const uint8_t info[B64_SAVE_INFO_BYTES]) { return begin(B64_SAVE_SETTINGS, info, NULL, 0); }
static int finish(int result, const char *why)
{
 uint32_t i, slot = wr.copy.slot;
 wr.phase = W_DONE; wr.inflight = 0; wr.result = result;
 if (result && wr.lost) {
  /* The slot's own copy is partly erased: the slot is empty now. */
  for (i = 0; i < cur[slot].k; ++i) owner[cur[slot].list[i]] = NONE;
  memset(&cur[slot], 0, sizeof(cur[slot])); memset(&slots[slot], 0, sizeof(slots[slot]));
 }
 if (result) {
  log_printf("save: write slot %lu failed (%s) ops=%lu\n", (unsigned long)slot, why, (unsigned long)wr.ops);
  return result;
 }
 for (i = 0; i < cur[slot].k; ++i) owner[cur[slot].list[i]] = NONE;
 cur[slot] = wr.copy;
 for (i = 0; i < wr.copy.k; ++i) owner[wr.copy.list[i]] = (uint8_t)slot;
 slots[slot].state = B64_SAVE_OK; slots[slot].seq = wr.copy.seq; slots[slot].bytes = wr.copy.bytes;
 memcpy(slots[slot].info, wr.info, B64_SAVE_INFO_BYTES);
 log_printf("save: write slot %lu committed seq=%lu bytes=%lu ops=%lu\n", (unsigned long)slot,
  (unsigned long)wr.copy.seq, (unsigned long)wr.copy.bytes, (unsigned long)wr.ops);
 return 0;
}
/* Start the write's next operation: the k erases, the payload pages (all
 * 0xFF pages skipped: the erase left them so), the header. 1 started, 0 the
 * medium refused, -1 nothing left. */
static int start_next(void)
{
 uint32_t k = wr.copy.k, i;
 while (wr.next < k + wr.npages) {
  uint32_t at = wr.next++, o, n;
  if (at < k) {
   if (owner[wr.copy.list[at]] == wr.copy.slot) wr.lost = 1;
   return sys_save_erase(wr.copy.list[at]) ? 0 : 1;
  }
  o = (at - k) * PAGE; n = wr.copy.bytes - o; if (n > PAGE) n = PAGE;
  memcpy(page, wr.src + o, n); memset(page + n, 0xFF, PAGE - n);
  wr.copy.crc = b64_crc32(wr.copy.crc, page, n);
  for (i = 0; i < PAGE && page[i] == 0xFF; ++i) { }
  if (i == PAGE) continue;
  return sys_save_program(copy_off(&wr.copy, PAGE + o) / PAGE, page) ? 0 : 1;
 }
 if (wr.next > k + wr.npages) return -1;
 ++wr.next;
 /* The header: a new sequence even if this program fails, so that a
  * partial header never ties a later one. */
 wr.copy.seq = ++max_seq;
 memset(page, 0, PAGE);
 memcpy(page + H_MAGIC, "B64S", 4); put32(page + H_VERSION, VERSION); put32(page + H_SLOT, wr.copy.slot);
 put32(page + H_SEQ, wr.copy.seq); put32(page + H_BYTES, wr.copy.bytes); put32(page + H_PCRC, wr.copy.crc);
 page[H_K] = wr.copy.k; memcpy(page + H_LIST, wr.copy.list, LIST);
 memcpy(page + H_INFO, wr.info, B64_SAVE_INFO_BYTES);
 put32(page + H_CRC, b64_crc32(0, page, H_CRC));
 return sys_save_program(wr.copy.list[0] * med.sector_bytes / PAGE, page) ? 0 : 1;
}
int store_pump(uint32_t budget_us)
{
 uint32_t t0 = sys_time_us();
 int r;
 if (wr.phase != W_RUN) return wr.phase == W_IDLE ? -1 : wr.result;
 for (;;) {
  if (wr.inflight) {
   r = sys_save_poll();
   if (r > 0) { if (sys_time_us() - t0 >= budget_us) return 1; continue; }
   wr.inflight = 0; ++wr.ops;
   if (r < 0) return finish(-1, "medium");
   if (wr.next > wr.copy.k + wr.npages) return finish(0, NULL);
  }
  /* The test controls' power cut: after `cut` operations nothing more. */
  if (wr.cut && wr.ops >= wr.cut) return finish(-1, "cut");
  r = start_next();
  if (r <= 0) return finish(-1, "medium refused");
  wr.inflight = 1;
  if (sys_time_us() - t0 >= budget_us) return 1;
 }
}
int32_t store_read(uint32_t slot, uint8_t *dst, uint32_t capacity)
{
 const copy_t *c; uint32_t done = 0, pos, n, even, crc;
 if (!present || wr.phase == W_RUN || slot >= B64_SAVE_SLOTS || slots[slot].state != B64_SAVE_OK || !dst ||
     ((uintptr_t)dst & 15u)) return -1;
 c = &cur[slot];
 if (c->bytes > capacity || c->bytes > 0x7FFFFFFFu) return -1;
 /* Per sector one read: the first sector's run (sector - page) is a
  * multiple of 16, so every run starts 16-aligned in dst. */
 while (done < c->bytes) {
  pos = PAGE + done; n = med.sector_bytes - pos % med.sector_bytes;
  if (n > c->bytes - done) n = c->bytes - done;
  even = n & ~1u;
  if (even && sys_save_read(copy_off(c, pos), dst + done, even)) return -1;
  if (n & 1u) {
   if (sys_save_read(copy_off(c, pos + even), page, 2)) return -1;
   dst[done + even] = page[0];
  }
  done += n;
 }
 crc = b64_crc32(0, dst, c->bytes);
 if (crc != c->crc) { log_printf("save: slot %lu payload check failed on read\n", (unsigned long)slot); return -1; }
 return (int32_t)c->bytes;
}
void store_test_cut(uint32_t operations) { cut_next = operations; }
int store_test_corrupt(uint32_t slot, uint32_t offset)
{
 const copy_t *c; uint32_t d, o = 0, base = 0xFFFFFFFFu; int found = 0, r;
 if (!present || wr.phase == W_RUN || slot >= B64_SAVE_SLOTS || !cur[slot].seq || offset >= cur[slot].bytes) return -1;
 c = &cur[slot];
 /* The byte at `offset`, else the nearest one whose bit 0 is set. */
 for (d = 0; d < c->bytes && !found; ++d) {
  int side;
  for (side = 0; side < 2 && !found; ++side) {
   uint32_t pg;
   if (side ? d > offset : offset + d >= c->bytes) continue;
   if (side && !d) continue;
   o = side ? offset - d : offset + d;
   pg = o & ~(PAGE - 1u);
   if (pg != base) { if (read_page(c, PAGE + pg, PAGE)) return -1; base = pg; }
   found = page[o - pg] & 1u;
  }
 }
 if (!found) return -1;
 memset(page, 0xFF, PAGE); page[o - base] = 0xFE;
 if (sys_save_program(copy_off(c, PAGE + base) / PAGE, page)) return -1;
 while ((r = sys_save_poll()) > 0) { }
 log_printf("save: test corrupt slot %lu byte=%lu\n", (unsigned long)slot, (unsigned long)o);
 return r;
}
