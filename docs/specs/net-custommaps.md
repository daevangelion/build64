# Custom maps served by an online server

Scope: playing a map the cart does not carry (D26), designed with and
approved by the user on 2026-12-04. Written by Main as requirements for the
clean side, plus one question for the game side (section 6).

## 1. Content

- **A custom map** is a Build MAP file (the versions the cook reads) plus,
  optionally, its own ART tiles. Sounds stay stock.
- **Limits:** map file at most 4 MiB, art at most 16 MiB in all.
- **The server** takes them with `b64-server --map FILE.MAP [--art DIR]`.
  - It validates both with the same readers the clients use, and refuses to
    start on bad input.
  - It announces the map's name, SHA-256 hash, size, and art size and hash in
    the join reply.
  - Status and heartbeat replies (`docs/specs/net-master.md`) set the
    custom-map flag.

## 2. Download

- **Inside the game protocol,** while a client is joining and never during
  play.
  - Chunks of at most 1,024 bytes, numbered, acknowledged and resent like
    reliable messages.
  - The client verifies the SHA-256 of the whole file before using it.
- **Progress:** a bar on the PC client and the N64, with bytes and percent.
- **Cache:** stored by hash, in a cache directory for the PC client and the
  bridge. A join to a map already cached skips the download.

## 3. PC client

The PC client cooks the map and art locally into its own format and plays
it.

## 4. N64

- **Fetch and cook.** The bridge downloads the map and cooks it, with the
  cart's own cook steps, into the cart's map, texture and list formats.
- **Custom-map slot.** The bridge writes the cooked result over USB into the
  slot: the SummerCart64 memory between the end of the ROM image and
  0x03FE0000. The SC64 keeps FlashRAM and SRAM saves at 0x03FE0000-0x03FFFFFF
  (SC64 memory map), and the debug window (IS-Viewer at 0x03FF0000) is inside
  that range.
  - The cart reports the slot's offset and size in its HELLO. The slot is
    about 8-9 MiB on cart 1, and varies per cart.
- **Loading.** The cart checks the cooked file's header, its sizes and its
  hash, then loads it as it loads a built-in map. A failed check refuses the
  join with a message, never a crash.
- **Power-off.** The slot does not survive power-off. The bridge keeps the
  cooked copy in its cache and writes it again.
- **Too big.**
  - The bridge first cooks a reduced version: textures downscaled by the
    cook's own steps, the same for every client of that cart.
  - It then checks the map memory, the texture cache and the list budgets
    with the cook's own fit proof.
  - If it still does not fit, the N64 is refused with `MAP TOO LARGE FOR
    N64`, and the server browser shows the server as `PC ONLY` to N64
    clients. PC clients always get the full map.
- **ares.** If ares's SC64 model cannot take the slot write, an ares patch
  (in `tools/ares/`) is part of the work.

## 5. Safety

- Every byte of a custom map or art is hostile input: the server's check,
  the cooker, and the PC and cart loaders.
- **Rules:**
  - a bound on every count, index, offset and size before use;
  - no recursion on file data;
  - no allocation from a file's size before the size is checked against the
    limits.
- **Fuzz tests** of the map and art readers and of the cart loader's checks:
  corrupt, truncated and oversized files. A failure is a clean refusal,
  never a crash or a hang.

## 6. What the game needs from a custom map (C1, answered 2026-12-04)

Answered by the game side (GameMapQ, `m8-gamemapq` 1129216). These are the
facts the clean side needs; game internals are left out.

1. **No game change is needed for the defaults.**
   - A map name the game's level tables do not know plays as episode 1,
     slot 9, the same on every peer.
   - It gets the map name as its title, no messages and no music.
   - A level exit reloads the custom map.
   - It plays in BloodBath, teams and co-op; the match settings decide the
     rest.
   - Sky, visibility and the start position come from the map file.
2. **The map file's stored CRC-32** (its last 4 bytes) seeds the game's random
   numbers. Every cooked or reduced copy keeps it unchanged.
3. **Map name:** 1-12 characters of `a-z 0-9 _ -`. It must not equal a stock
   name (`e1m1`..., `bb1`-`bb8`, `dm1`-`dm3`, `cp01`-`cp09`, `cpsl`,
   `cpbb01`-`cpbb04`); the server refuses one that does.
4. **Only texels may be reduced** in the N64 cook. Map records, the header,
   the CRC, tile sizes and offsets, animation data and opacity masks from the
   full art are the same for every client, because the simulation reads
   them.
5. **Start points:** co-op player i uses start marker type 1 with data1 = i;
   BloodBath uses the 8 type-2 markers (data1 0-7). A missing marker falls
   back to the header start: warn, do not refuse.
6. **Checks every reader enforces** (server, cook, PC and cart loaders); a
   failure refuses the map:
   - **Header:** version 7.00 or 6.03; mark 0 or one of the two magic values
     (as the cook already reads them); extension-record counts match; the
     start sector is valid; pskybits 0-4 (the map format stores 16 sky
     offsets; NetCustom2, 2026-12-05).
   - **Counts:**
     - sprites at most 1,472 (the pool is 2,048, less the 576 the game grows
       into);
     - extension records at most 1,471;
     - sectors at most 4,096 and walls at most 16,384.
     - Stock worst: sprites 1,200, extension records 908, sectors 986, walls
       8,002.
   - **Sprite status and type pairs:** only these, since anything else reads
     past the game's tables:

     | Status | Types allowed | Needs an extension record |
     |---:|---|---|
     | 0 | 0-2, 6, 7, 9-14, 18-23, 30, 32, 700-709, 711 | no |
     | 3 | 41-50, 60-79, 100-146 | yes |
     | 4 | 400-435 | yes |
     | 6 | 201-230, 239-242, 244-253 | yes |
     | 10 | 3, 4, 5, 8 | no |
     | 11 | 452-459 | yes |
     | 12 | 710 | no |
     | 16 | 15 | yes |

     Types 231-238 (player bodies) are refused in a file.
   - **Fields:**
     - owner is -1 except on markers;
     - extension records have their run-time fields zero (target, burn,
       timers, health and the like, as every stock record has);
     - type-2 marker data1 is 0-7;
     - spawn-marker types are valid enemy types;
     - a drop item is 0 or a valid item;
     - the lock message is at most 31;
     - commands are at most 95.
   - **Sector markers:**
     - a teleport sector (type 604) has exactly one owned type-8 marker;
     - a rotating sector (613, 615, 617) one type-5;
     - a slide (614, 616) one type-3 and one type-4;
     - a path sector (612) matches a path marker.

     Only markers owned by the sector count; the marker values stored in
     the file are stale. These rules apply to sectors that have an
     extension record: stock CP02 sectors 719/720, CP03 447 and CP07 410 have
     a sector type and no record, and play. A spawn marker with data1 = 0 is
     allowed (stock E2M8 sprite 136).
   - **Path markers:** at most 1,024 per map.
   - **Indices:**
     - each sector's `wallptr` plus its wall count stays inside the walls
       (three stock sectors use more walls than their own count, so check the
       sum against the total, not against the count);
     - every tile number, sky offset and animation range fits the tile table.
7. **Limits only reachable in play:** the event queue of 1,024 is fatal;
   1,024 active sequences overrun a table. The game side adds bounds checks
   that turn these into safe refusals without changing stock behaviour.
8. **Enemy code units:** every stock map's units fit. For a custom map the
   bridge's fit proof includes the code units its enemy types need, and
   refuses the N64 if they do not fit.

## 7. Acceptance

1. **Fuzzing:** at least 1 hour per reader with no crash or hang, and the
   corpus kept.
2. **Host test:** a custom BloodBath map with its own ART, served by
   `b64-server`.
   - The PC client and the host thin client (through the bridge) download,
     cook and play it with 0 hash mismatches.
   - A second join uses the cache.
   - A map that is too big is refused for the N64 and plays on the PC.
3. **ares:** the N64 joins a custom-map server and plays.
4. **Hardware:** a custom map on the user's M64.
5. **No change** to the existing online suite results.

## 8. Delivery

Last of the four online features (`docs/specs/blood-bots.md` 9). The game
side answers C1 first; then a clean agent does sections 1-5.
