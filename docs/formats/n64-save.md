# Native format: saved games

Status: M5 (FrontStore, 2026-11-18). Medium `plat/n64/save.c` (cart) and
`plat/host/save.c` (host) behind `engine/save/medium.h`; store
`engine/save/save_store.c` behind `engine/save/store.h`; public calls
`include/b64/save.h`. Host test: `make save-unit`.

## 1. Medium

The save medium is an array of erase sectors programmed in pages, with
flash semantics: an erase sets every byte of one sector to 0xFF; a page
program can only clear bits (the new page is the old page AND the
programmed data). Reads are synchronous; erase and program only start the
operation, and a poll reports busy, finished, or failed.

| | Cart | Host |
|---|---|---|
| Device | the cart's FlashRAM, 1 Mibit | a file |
| Sectors | 8 x 16,384 B | 8 x 16,384 B |
| Page | 128 B | 128 B |
| Total | 131,072 B | 131,072 B |
| Present | the chip's silicon ID word 0 reads 0x11118001 | the file opens and has the right size |
| Busy | erase and program run on the chip; the poll reads its status | every operation completes when it starts; the poll is always "finished" |

Cart. The chip sits on PI domain 2: the array and status window at bus
address 0x08000000, the command register at 0x08010000. The protocol and
the table of known parts (Macronix MX29L0000, MX29L0001, MX29L1100,
MX29L1101 A/B/C; Matsushita MN63F8MPN) are libdragon's `src/flashram.c` as
ported by hl64 30fec65. Three parts address the array in 16-bit words: the
driver halves the bus offset for them. Array reads are DMAs split at every
0x8000 logical bytes; a tail under 16 bytes goes through a 16-byte bounce
line. A program loads the chip's page buffer by DMA from a 16-byte aligned
page in RDRAM, then issues the program command; the page in RDRAM must
stay unchanged until the poll reports the end (ares executes the operation
there). When the poll finds the operation ended it clears the status
latch and returns the chip to read mode. Probing a cart whose header
declares no FlashRAM finds no ID and reports no medium.

PI sharing. engine/io keeps at most one ROM DMA in flight, launched only
from the main loop; nothing launches PI DMA from an interrupt. Every medium
call runs on the main loop, first drains the PI queue (the ROM piece in
flight lands and engine/io's next poll sees it finished), starts each of
its own DMAs only when the PI is idle, and returns with the PI idle, so
the next ROM piece starts at once.

Host. The file is `$B64_SAVE_FILE`, default `$TMPDIR/b64-save.fla`
(`/tmp` without TMPDIR). A missing file is created all 0xFF (an erased
chip); a file of another size is no medium. Every erase and program is
written through unbuffered before the call returns, so a process killed
between operations leaves the file as a power cut leaves the chip. Every
mount reopens the file.

## 2. Store

### 2.1 Copies and slots

There are 2 slots. A slot's save is a copy of exactly
ceil((payload + 128) / 16,384) sectors, 1 to K_MAX = 3. The first page of
the copy's first sector is its header; the payload follows the header in
the first sector and continues through the copy's other sectors in the
order the header lists them. The largest payload is 3 x 16,384 - 128 =
49,024 B. Payloads up to 16,256 B take 1 sector, up to 32,640 B 2.

The size follows measurement (integrator, M5): compressed saves of E1M1
are 0.7 to 1.4 KB; heavy maps (CP09, E1M6, E2M5, E3M1, 72 points) average
28.2 KB with a maximum of 40.5 KB, of which 2 need 1 sector, 54 need 2 and
16 need 3.

### 2.2 Header

128 bytes, words big endian.

| Offset | Size | Field |
|---:|---:|---|
| 0 | 4 | magic "B64S" |
| 4 | 4 | version, 1 |
| 8 | 4 | slot, 0..1 |
| 12 | 4 | sequence: larger is newer, over all slots; never 0 |
| 16 | 4 | payload bytes |
| 20 | 4 | CRC-32 of the payload |
| 24 | 1 | sector count k, 1..3 |
| 25 | 8 | the k sector numbers in payload order, the first being this sector; unused entries 0xFF |
| 33 | 3 | 0 |
| 36 | 80 | info: the slot description, opaque to the store |
| 116 | 8 | 0 |
| 124 | 4 | CRC-32 of bytes 0..123 |

The CRC is the common reflected CRC-32 (polynomial 0xEDB88320, initial and
final value inverted), `b64_crc32` of `include/b64/res.h`.

A header page is sane when the magic, version and header CRC match, the
reserved bytes are 0, the slot is below 2, the sequence is not 0, k is
1..3, the sector list holds k distinct sectors of the medium starting with
the sector the header was found in followed by 0xFF entries, and the
payload fits k sectors less the header page.

### 2.3 Write order

Free sectors are those of no slot's current copy, valid or corrupt. When
at least k are free, the write takes the k free sectors that follow the
last allocation (wear spreads round the medium) and touches no current
copy, including the one of the slot it replaces: power-cut safe. Otherwise
(only when the two slots hold 6 sectors and the new copy needs 3) it takes
every free sector and then the target slot's own current copy, its header
sector first, and logs `save: slot N write reclaims its own copy (not
power-cut safe)`; it is refused only when even that is too few, which two
slots of at most 3 sectors cannot reach. The write then runs one medium
operation at a time:

1. erase each of the k sectors (one operation each);
2. program the payload pages in order, each copied into the store's own
   aligned page first, the last one padded with 0xFF; pages that are all
   0xFF are skipped (the erase left them so);
3. program the header page LAST, with the sequence one above the largest
   seen on the medium or written since.

The write commits when the header program finishes: the slot's table entry
switches to the new copy and the old copy's sectors become free. They are
not erased then; a later write erases them when it reuses them. Until the
header lands, the slot's previous copy is the newest valid one of that
slot, so a power cut at any operation leaves either the previous or the
new copy whole.

A reclaiming write lists, and so erases, every free sector before the
slot's own copy, and that copy's header sector before its others. Free
sectors may hold stale older copies of the slot; they are gone before the
slot's current header is. A power cut therefore leaves the other slot
whole and the target slot either its previous copy untouched (cut before
the erase of that header sector) or empty, never an older copy and never
a payload that fails its check. The table reports the slot empty once
that erase has started and the write fails.

A maximal payload costs 3 erases, 383 page programs and the header: 387
operations; a 2-sector one 258.

`store_pump(budget)` polls the operation in flight and starts the next
one until the write commits, fails, or the budget in microseconds (time
since the call began) is spent; a budget of 0 advances one operation per
call. It returns 1 while writing, 0 when committed, -1 when failed (a
medium error or the test cut); after the end it repeats that result. A
write is refused when there is no medium, a write is running, the slot is
out of range, or the payload exceeds the maximum. Reads, the corruption
control and new writes are refused while a write runs.

### 2.4 Mount

Mount (boot, and the simulated power-on of the test controls) probes the
medium and reads page 0 of every sector. Sane headers are candidates. They
are taken newest first; a candidate is accepted only when none of its
sectors belongs to a copy accepted before it. Per slot the first accepted
copy (the newest) is the current one. Its payload is read and checked
against the payload CRC: OK when it matches, CORRUPT when not; a slot with
no accepted copy is EMPTY. A header whose own CRC fails is not a candidate
at all, so a slot whose newest header is damaged falls back to its
previous copy when that still stands. Mount logs:

    save: medium sectors=8 sector=16384 page=128 payload-max=49024
    save: slot N state=ok|empty|corrupt seq=S bytes=B

or `save: no medium`. A medium whose page is not 128 bytes, or with more
than 32 or fewer than 3 sectors, is reported as unsupported and treated as
no medium.

`store_read` refuses a slot that is not OK, a destination that is not
16-byte aligned or too small, and checks the payload CRC again on the
bytes it read.

### 2.5 Sizes

| Item | Bytes |
|---|---:|
| header | 128 |
| largest payload | 49,024 |
| largest copy | 49,152 (3 sectors) |
| sectors held by current copies | at most 6 of 8 |
| store state (resident bss) | 1,328 on the cart (gcc 16.2, M5): one 128-byte page, per-sector candidate table, per-slot copies and slot table, write state; the cart medium adds 19 |

### 2.6 Test controls

- `store_test_cut(n)`: the next write stops for good after n operations
  (the n-th finishes), never programs its header, and its pump returns -1,
  as a power cut; the caller then mounts again. 0 is no cut. A cut at n
  equal to the write's operation count lets it commit.
- `store_test_corrupt(slot, offset)`: clears bit 0 of payload byte
  `offset` of the slot's current copy on the medium by one page program
  (all 0xFF except that byte). When that bit is already 0 it uses the
  nearest payload byte whose bit 0 is 1 (searching outwards, later bytes
  first); when no byte has it, it refuses. The next mount reports the slot
  CORRUPT, and `store_read` refuses it at once.

`make save-unit` runs `engine/save/test/store-test.c` over the host
medium: an empty medium; payloads of 1, 127, 128, 129, 16,000, 16,255,
16,256, 16,257, 32,640, 32,641 and 49,024 bytes from aligned and unaligned
sources; repeated overwrites, twelve rounds of both slots at the maximum
(every rewrite reclaims) and twenty of mixed sizes; the refusals; a power
cut after every operation count of two safe overwrites of slot 1 (slot 0
and slot 1 at 2 sectors each, 4 free: a 3-sector overwrite of 387
operations and a 1-sector one of 9; after each cut and power-on both slots
hold their previous payloads exactly); a power cut after every operation
count of a reclaiming overwrite (both slots at 3 sectors, a stale older
copy of slot 1 in a free sector: slot 0 always whole, slot 1 its previous
copy for cuts after 1 or 2 operations and empty after 3 or more, never the
stale copy); corruption; a damaged newest header (the previous copy
stands); and a forged newest header in a blank sector (ignored with a bad
header CRC; read, and the slot CORRUPT, with a good one).

## 3. Image

Writer and reader `engine/ui/ui.c` (snapshot, load) and
`engine/save/save_codec.c` (codec, code unit `save`). Status: M5 (Front,
2026-11-18).

### 3.1 What a copy holds

The game's save stream (`game_save`, include/b64/game.h: the world
tables, sprite lists, generators and every game table, fixed layout with
the event queue last) is hundreds of KiB: 372,957 B on E1M1, 675,312 B on
CP09 at the 2,048 sprite pool. The cart can rebuild the stream the same
map gives right after `game_new(episode, skill)` and `game_map_start` (the
base: byte-identical whenever it is rebuilt, GameLead's contract), so a
copy stores

    payload = encode(S XOR B)

where S is the stream at the save and B the base, XOR taken over S's
length (B's bytes past it ignored; B shorter: zeros). Most of S equals B,
so the difference is long runs of zeros.

The 80-byte info block of the copy (section 2.2, offset 36 of the header),
big endian:

| Offset | Size | Field |
|---:|---:|---|
| 0 | 16 | map name (the pack's, lower case, NUL padded) |
| 16 | 1 | episode, 0-based |
| 17 | 1 | level in the episode's table, 255 when the map is not listed |
| 18 | 1 | skill, 0-based |
| 19 | 1 | info version: 1, or 2 when the copy carries picanm records |
| 20 | 4 | game ticks since the new game (30 Hz) |
| 24 | 4 | stream bytes (S's length) |
| 28 | 4 | CRC-32 of the base stream B (all of it) |
| 32 | 4 | CRC-32 of S |
| 36 | 32 | the level's title, NUL terminated (for the slot list) |
| 68 | 4 | cart id of the UI section that wrote it (`n64-ui.md` 2; 0 before the two-cart set and on the whole-game and shareware carts) |
| 72 | 4 | picanm records after S (below): 0 in version 1, not 0 in version 2 |
| 76 | 4 | 0 |

A save whose cart id is not this cart's is listed as OTHER CART (its map
and time on the detail line) and cannot be chosen in the load list; the
driver also refuses its load before touching the map (`ui: load refused
slot K: a save of cart C, this is cart D`). Saving over it is allowed. On
a console each cart has its own FlashRAM; the check is for media moved
between carts (emulators, flash carts).

**picanm records** (docs/specs/sw-sim.md 5.1). The game may write the
tile animation table `picanm` during play (Shadow Warrior clears the
animation type of keys and of sprites it animates itself); the table is
not in the game's stream and not in the state hash. A copy carries every
record that differs from the bound tile set's cooked table (tile numbers
past the set's: from 0 x 0 with no animation, `n64-tiles.md` 4), 7 bytes
each: the tile number (2, big endian), then the record's 5 bytes (frames,
x offset, y offset, speed | type << 6, view bits), ascending by tile
number. They follow S in the stream the codec encodes:

    payload = encode(F(S XOR B) || R)

R plain (the base covers S alone; B's bytes past S's length are ignored
as before). Offset 24 stays S's length and offset 32 S's CRC; the payload
decodes to S's length plus 7 x the count at offset 72. Writer: the
snapshot lists R after `game_save` and the free scan, while S is live
(`b64_save_anim_diff`, resident, `engine/save/anim.c`: code unit `save`
keeps its 3 pages; the set's TMET read again into
the arena below the codec's scratch, `b64_tiles_cooked`), and once the
game is back on S' writes the table back (the base's map start may write
`picanm` too) with the TMET read into the arena's top: the top kept free
of stream and payload is the larger of the codec's scratch and the TMET's
room (`b64_tiles_cooked_room`), so S's room is that much smaller when the
TMET's room passes 32 KiB. Reader: after `game_load(S)` the table becomes
the cooked one, then R (`b64_save_anim_restore`, the TMET read past the
decoded stream), before
the first draw; a record out of range or out of order, or no room for the
TMET, refuses the load after the map was touched. Both steps are skipped
when the live table's CRC-32 equals the bind's (`b64_tiles_anims_changed`)
and the copy has no records: a game that never writes `picanm` (Blood)
reads no TMET and writes copies of version 1, byte for byte as before.
An older reader (version 1 only) refuses a copy of version 2 at its
version check, never misreads it. Log lines `ui: save
picanm records=N` and `ui: load picanm records=N` when N is not 0.

**Free records** (docs/specs/build-world.md "Free slots and saved games":
what a free slot holds never reaches the game). The game lists the tables
of its stream whose free records need not be kept (`game_save_tables`,
include/b64/game.h: offset in the stream, record size, count, up to 4
byte ranges a free record keeps) and says which records are free in the
live state (`game_save_free`). Blood lists six: the sprite table (keeping
`sectnum` and `statnum`), the per-sprite xvel, yvel and zvel, the
extension-record table and its hit table. A copy stores

    payload = encode(F(S XOR B))

where F clears every free record's bytes but its keep ranges: there the
copy holds the base's bytes. The snapshot lists the free records while S
is live (`b64_save_free_scan`: the tables and one bitmap per table in the
codec's scratch) and applies F after the XOR (`b64_save_free_apply`). The
game then goes on from S' = B XOR F(S XOR B), S with its free records as
the base's, and the info's CRC of S (offset 32) is that of S': a load gives
exactly the state the game went on from. `game_state_hash` does not cover
what free records hold, so the hash before and after a save is the same.
A table that does not lie inside the stream, or a game without the two
services, gives no free records (the copy is S XOR B).

A payload over the store's largest copy (49,024 B on the FlashRAM, section
2.5) is not written: the pause menu shows SAVE TOO LARGE (string 73,
`n64-ui.md` 2) in place of SAVE FAILED, the log `ui: save too large:
payload over 49024 bytes`, the game goes on from S' and the slot's
previous copy stands. Host sweep (engine/test/scene-saves.c: the save
every 100 game ticks and after tick 2999 of each of the 68 campaign
sessions, 2,108 points): before the rule 17 maps went over (99 points;
E4M7 at game tick 1800: 57,764 B at 2e009d2, SAVE FAILED); with it the
largest is 34,445 B (E2M2 at 2700; E4M7 1800 34,060, E2M3 1600 33,599,
E6M6 2600 32,968, E6M9 2600 32,666), none over 49,024 B, 5 over the
2-sector 32,640 B, E1M6 at most 30,439 B. `make save-late`
(test/run/save-late.py) saves E4M7 at game tick 1800 on the host, loads
it and runs on 600 ticks: every tick's state hash equals the run without
the save, and the same save with the free records left as they are is
refused as too large. On ares (4 MiB, the SummerCart64's FlashRAM timing,
test/scenes/save-late-*-cart.route) the loaded state's hash equals the
saved one at E4M7 1800 and E2M2 2700.

### 3.2 Codec

LZ77 tokens coded with an adaptive binary range coder (no static tables;
the model starts flat on every stream).

- Coder: low 33 bits, range 32 bits, renormalised below 2^24 by a byte;
  probabilities of a 0 in 11 bits, starting at one half, moved by 1/32 of
  the distance to 0 or 2,048 after each bit; bits without a probability
  halve the range. The encoder flushes 5 bytes; its first output byte is
  always 0. The decoder reads 5 bytes to start and must end having read
  exactly the stream.
- Token = an `is_match` bit (context: kind of the previous token, position
  mod 4); a literal is 8 bits through a 255-node bit tree (context:
  position mod 4, and whether the previous byte is 0); otherwise an
  `is_zero` bit and, for a copy, an `is_rep` bit (both in the context of
  the previous token's kind):
  - zero run: length - 2 zeros follow;
  - repeat: length - 2 bytes copied from the last copy's distance;
  - copy: length - 3, then distance - 1 (the copy may overlap itself).
- Lengths and distances: Elias gamma of v + 1: k ones and a zero (k = bits
  after the leading one, each with its own probability), then the k bits
  below the leading one, high first: the top 4 with probabilities indexed
  by k and the bits so far, the rest without.
- End: a copy with length - 3 = 0 and distance 0.
- Encoder (greedy): at each position a zero run of at least 2 that is at
  least as long as the repeat match; else a repeat match of at least 2
  unless a copy is more than one byte longer; else the longest of up to 24
  earlier positions with the same 3-byte hash (4,096 heads, an 8,192
  position link ring: 32 KiB of scratch) if at least 3 long; else a
  literal.

`make codec-unit` checks round trips (empty, tiny, 1 MiB of zeros,
random, sparse, periodic, mixed), the capacity refusal, truncated and
trailing bytes, and 2,000 random streams that must never write past the
decoder's capacity.

### 3.3 Snapshot and load on the cart

There is no RAM row for two streams; the tile cache's arena (1,037,680 B
at M5, host and cart) is lent whole for the operation (`b64_tiles_borrow`,
between frames, after every read in flight landed; the screen keeps the
last frame, which shows SAVING or LOADING). While it is lent the cache
reads nothing (a map start's kept tiles are listed and read at the
return; its hints read nothing); given back, it holds the kept tiles, the
driver reads the menu's tiles and the game view's (`b64_play_warm`), and
the next frames read the rest they draw. The m5 gate checks that refill:
the round trip's picture of
game tick 260 (59 ticks after the load) is identical to the straight
run's, on the host and on ares (`m5-checks.py picture`).

Save: S by `game_save` into the arena; its free records listed into the
codec's scratch (3.1); the code units `front` and `save` unloaded;
`game_new` and the map loaded and started (B is live; tile hints read
nothing while the arena is lent); B streamed through `game_save_sink` XOR
into S in place; the units loaded; the free records' difference cleared;
the difference encoded into the arena after it; B streamed again XOR (S'
back, its CRC taken for the info); `game_load(S')` puts the saved state
back over the base; the payload written to the slot a few milliseconds per
frame (section 2.3); the arena given back when the write ends.

Load: the payload read (CRC checked) to the arena's end and decoded to
its start (refused unless it decodes to exactly the stream bytes of the
info); `game_new` and the map loaded and started; B streamed XOR into the
difference; refused unless B's and S's CRCs equal the info's; then
`game_load(S)`. A refusal after the map was loaded drops to the title.

### 3.4 Measured sizes

Streams dumped by the game's host harness (`blood-trace --save-dump`) on
the oracle's input scripts, against the map-start stream of the same run;
`make save-sizes SAVE_BASE=... SAVE_DUMPS=...` prints one line per save.
Bytes:

| Map, input | Ticks | Stream | Changed | Payload |
|---|---|---:|---:|---:|
| E1M1 walk | 150 / 300 / 600 | 372,921..373,017 | 478 / 700 / 1,525 | 739 / 864 / 1,379 |
| CP09 s1-s3 | 1,500, 3,000 .. 9,000 (18 points) | 675,312..676,368 | 12,553..45,153 | 8,494..31,031, mean 24,158 |
| E1M6 s1-s3 | likewise | 583,374..583,818 | 41,308..53,997 | 19,931..35,636, mean 27,814 |
| E2M5 s1-s3 | likewise | 641,974..643,462 | 36,304..50,871 | 18,764..35,754, mean 27,671 |
| E3M1 s1-s3 | likewise | 450,106..451,474 | 50,826..64,662 | 23,938..40,520, mean 33,342 |

On the host (E1M1, the m5 gate's save at game tick 201 of a walk) the
snapshot found 596 changed bytes and wrote a 810 B payload in one frame.
On ares the same save found 599 changed bytes (792 B payload): the game's
stream differs from the host's in a few bytes the state hash does not
cover; each machine's save loads back to its own run exactly.

Over the 72 heavy-map points: mean 28,246 B, largest 40,520 B (E3M1 s1 at
4,500); 2 fit one sector, 54 two, 16 three. For comparison on the largest:
zlib -9 46,527 B, xz -9 37,461 B, tuned raw LZMA 35,261 B; the first codec
(plain LZ77 with varint tokens) gave 67,747 B. The changes sit mostly in
the sprite pool and the per-sprite tables, much of it freed slots holding
their last occupant's bytes; since M8 (SaveLate) a copy keeps the base's
bytes there instead (3.1).

### 3.5 Medium choice

| Medium | Bytes | Saves of the measured sizes |
|---|---:|---|
| SRAM | 32 KiB | E1M1 yes; 16 of 72 heavy-map saves exceed 32 KiB on their own |
| Controller Pak | 31.5 KiB usable per Pak | as SRAM |
| FlashRAM | 128 KiB | every measured save; 2 slots of copies up to 3 sectors (49,024 B) |

FlashRAM, 2 slots (section 2): two slots of up to 3 sectors each leave 2
sectors free, so every save of up to 2 sectors (all E1M1 saves and 56 of
the 72 heavy-map ones) is written power-cut safe; a 3-sector save is safe
when the other slot holds at most 2. A third slot would leave no room for
three 3-sector saves at all.

### 3.6 Time on the cart

Measured on ares at 4 MiB by the m5 gate (E1M1, `sys_time_us`, emulated
time; the steps from the `ui: save snapshot`, `ui: save done` and `ui: load
done` lines). The request-to-done totals come from one gate run with an
extra log line at the menu's request and at the result, since removed: it
made the resident image 624 B larger, which alone moved the M1 gate's
worst cart frame (E1M1 pose 0) from 47.7 to 51.4 ms by D-cache placement.

| Step | Save at game tick 201 (792 B) | Load of it |
|---|---:|---:|
| capture: `game_save` into the arena (372,921 B) | 98.7 ms | |
| base: `game_new`, map load and start, XOR | 574.3 ms | 637.2 ms (with the XOR, checks and `game_load`) |
| encode / read and decode | 61.5 ms | 31.2 ms |
| restore: XOR back, CRC, `game_load` | 270.9 ms | |
| FlashRAM: 1 erase, 7 payload pages, header | 5.2 ms, 1 frame | |
| request to done | **1,029 ms, 2 frames** | **692 ms, 1 frame** |

The saves at game tick 101 (609 B) took 1,028..1,049 ms, the load 689 ms.
ares completes a FlashRAM erase or program at the next status read, so the
flash line is the driver's cost only; a real chip's erase (tens of ms per
sector) and page programs would add frames to the write, which runs a
budget of 8 ms per frame (`WRITE_BUDGET_US`, section 2.3) with the pause
menu showing SAVING. The time is the map load and the stream passes: it
grows with the map, not with the payload.

### 3.7 Code unit `save`

`engine/save/save_codec.c`, `save_store.c`, `save_entry.c` and
`plat/n64/save.c` (the cart's FlashRAM driver): 13,536 B of text and 894 B
of read-only data, 4 pages of 4 KiB (16,384 B; 1,954 B spare). It is
loaded with `front` (`n64-ui.md` 5) at the title and while the game is
paused, never during play.

## 4. Settings record

Writer and reader `engine/save/save_settings.c` (code unit `save`),
`include/b64/save.h` `b64_save_settings`; used by `engine/ui/ui.c` (M8
TexFilter, 2026-12-03). The front end's options persist in a copy of the
store's slot 2 (`B64_SAVE_SETTINGS`), beside the two save slots: a header
of section 2.2 with slot 2, payload 0 bytes, k = 1 (one sector of its
own), the record in the header's 80-byte info block. Mount, the newest
sane header per slot, the write order and the power-cut rule of section 2
apply unchanged; the save slots' headers, payloads and info blocks
(sections 2, 3) are untouched. ROMs before this read a slot-2 header as
not sane (slot 2 or more), treat its sector as free and may erase it: the
settings then read as none.

Record (big endian):

| Offset | Size | Field |
|---:|---:|---|
| 0 | 4 | magic "B64O" |
| 4 | 1 | record version, 1 |
| 5 | 1 | data bytes, 16 |
| 6 | 2 | 0 |
| 8 | 16 | data: fx, music, layout, turn, look, textures, SCREEN EDGE X (`b64_ui_options_t` in member order), DROP PACKS (0 off, 1 on: the MULTIPLAYER screen's, `B64_UI_SETTINGS_DROP`), RESOLUTION (`B64_UI_SETTINGS_RESOLUTION`), 0x80 \| SCREEN EDGE Y (`B64_UI_SETTINGS_EDGE_Y`; 0 in a record written before it: SCREEN EDGE X is both), 0x80 \| CROSSHAIR mode (data byte 10, `B64_UI_SETTINGS_CROSSHAIR`: 0 OFF, 1 ORIGINAL, 2 WHITE, 3 CONTRAST; a byte with no 0x80 takes the game's default, `game_decl_t.crosshair`), CROSSHAIR SIZE (data byte 11, `B64_UI_SETTINGS_CROSSHAIR_SIZE`: 0 NORMAL, 1 LARGE, 2 XL; old records have 0), then 4 zero bytes |
| 24 | 44 | 0 |
| 68 | 4 | cart id of the UI section that wrote it (`n64-ui.md` 2), as a save's info offset 68 |
| 72 | 4 | 0 |
| 76 | 4 | CRC-32 of bytes 0..75 |

Read at boot after the mount: a record is taken only when its header is
sane (header CRC), its magic, version, byte count and own CRC match and
its cart id is this cart's; the front unit then takes the options only
when every value lies in its range. Otherwise (no medium, no record, a
damaged one, another version, another cart's, a value out of range) every
option has its default (fx 12, music 12, layout 0, turn 5, look 5,
textures 0 SMOOTH, edge 0) and nothing is written until the player
changes one. A damaged newest record with an older one still standing
gives the older one (section 2.4).

Written when the player leaves the options menu (B) with a value changed
since the record was read or written, or leaves the MULTIPLAYER screen (B,
or START to the join screen) with DROP PACKS changed: one erase and the header page, two
medium operations, pumped by the menu ticks as a save's write and
finished before a save or a load uses the store and before play unloads
unit `save`. Logs `ui: settings read|defaults`, `ui: settings
written|write failed|write refused`, and at mount `save: settings
state=ok|empty|corrupt seq=S`.

The record's sector counts among the copies' sectors (section 2.3): with
both slots at 3 sectors and the record, one sector is free, so a
3-sector rewrite of a slot reclaims its own copy (as before with 6 of 8
held it had two free); a record write always finds a free sector.

`make save-unit` also checks: no record on a fresh medium and on a medium
of saves only; a round trip before and after a mount; the save slots'
sectors byte-equal to the medium before any record; another cart's
record refused; saves of 3 sectors written and kept beside the record; a
damaged record header, a record CRC failing under a good header CRC and
a version-2 record all read as none, the restored record reads (control);
a damaged newest record gives the older one.
