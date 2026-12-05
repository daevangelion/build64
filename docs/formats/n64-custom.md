# Native format: custom maps (online)

Status: version 1 (NetCustom, 2026-12-04, `m8-netcustom`). Requirements:
`docs/specs/net-custommaps.md`. Writer `tools/cook/n64_custom.py`;
readers `engine/res/mapload_overlay.c` (the slot check,
`mapload_overcheck.c`, `mapload_mapcheck.c`),
`engine/res/pack.c` (the overlay), `engine/res/tilecache.c`,
`engine/res/masks.c`; protocol `engine/net/custom.h`, server
`engine/net/qws_custom.c`, host bridge `plat/host/custom.c`, bridge
`tools/net/bridge.py`. Tests: `test/run/net-custom.py` (host, ares),
`test/run/custom-fuzz.py` (the readers' fuzz tests).

## 1. Content

A custom map is a Blood MAP file (versions 6.03, 7.00; `src-map.md`) of at
most 4 MiB and optionally ART files (`TILESnnn.ART`) of at most 16 MiB in
all. Its name is the file name, lower case, without the extension (the
rule below). Its ART replaces tile set 0's tiles by number, a later
file over an earlier one, every number in a file's range (`src-art.md`):
numbers must be below the tile set's count. Sounds stay the cart's.

Every byte is hostile. The readers (`blood_map.read`, `src_art.parse`)
check every field they read; `n64_custom` adds: the file sizes before
reading, at most 4,096 sectors and 16,384 walls, the start sector in range,
at most 256 ART files, an ART file's tile range within its own directory
bytes before `parse` reads it, tile sides at most 2,048, and the game's
rules of the spec's section 6 (`game_rules`, `tile_rules`): pskybits at
most 4 (the core holds 16 sky offsets; the spec allows 8, so a map with
5-8 is refused rather than drawn wrong), at most 1,472 sprites and 1,471
sprite records, the status and type pairs of 6.6 (types 231-238 refused,
the record where the table needs one), `owner` -1 except on markers (whose
owner is a sector), the records' run-time fields and padding zero
(`RUNTIME`), commands at most 95, lock messages at most 31, a drop item 0
or an item type, a BloodBath start's data1 0-7, a spawn marker's data1 0
or an enemy type, each sector type's owned markers (604: one type 8; 613,
615, 617: one type 5; 614, 616: one type 3 and one type 4) and a path
sector's path marker (612: a type-15 marker whose data1 is the sector
record's data), every tile number, sky tile and animation range inside the
tile table. The sector rules apply to sectors with a record: CP02 719, 720,
CP03 447 and CP07 410 have a type and no record, and the game acts on a
type only through the record. A spawn marker's data1 0 occurs in E2M8
(sprite 136). All 69 stock maps pass every rule.
`n64_custom.py check` is the server's validation (`b64-server --map`).

The name is 1-12 of `a-z 0-9 _ -` and not a stock map's (`e1m1`..`e6m9`,
`bb1`-`bb8`, `dm1`-`dm3`, `cp01`-`cp09`, `cpsl`, `cpbb01`-`cpbb04`): the
server's readers refuse it (`b64-server` does not start), and the
clients' MAPINFO readers (`engine/net/custom.h`, `bridge.py`) and the slot
check (`b64_custom_name_ok`) refuse it too.

## 2. Download (inside the game protocol)

Ids: NetMaster's allocation (`include/b64/net.h` on `m8-netmaster`).
Fixed headers little endian.

| Kind | Direction | Bytes | Content |
|---|---|---|---|
| 0x86 MAPINFO | server -> client | 92 | 1 (version), flags (1 art, 2 too large for the N64 by the server's own fit proof), 0, map bytes, art bytes, map SHA-256, art SHA-256 (zeros: no art), name (16, NUL padded) |
| 0x07 MAPREQ | client -> server | 6 | file (0 map, 1 art), first chunk wanted |
| 0x85 MAPCHUNK | server -> client | 8 + n | file, chunk number, n (1..1,024), the bytes |
| 0x08 MAPACK | client -> server | 10 | file, next (every chunk below it received), bits (bit k: chunk next + 1 + k received) |

- The server sends MAPINFO before every SERVERINFO. MAPREQ and MAPACK
  are taken only from a client still joining (before JOIN), never in
  play, and do not count as its sign of life (LOADING does).
- The server keeps a window of 64 chunks in flight, sends at most 32 a
  service step (30 a second), and sends a chunk again when no MAPACK
  covered it 9 steps (300 ms) after it went.
- The art travels as one blob: `B64A`, version 1, file count, blob bytes
  (BE32 each), then per file its name (16, NUL padded), bytes and CRC-32
  (BE32), then the files in that order. Its SHA-256 is the art's hash.
- The receiver checks each file's SHA-256 before using it (three tries)
  and keeps it in the cache by hash: `<sha>.map`, `<sha>.art`, cooked
  `<content>-<map sha 16>-<art sha 16>-pc.b64c` (and `-n64-<slot>.b64c`
  for the bridge). Cache: `B64_MAP_CACHE`, else
  `$XDG_CACHE_HOME/build64/maps`, else `~/.cache/build64/maps`.

Bridge -> client link messages (big endian, as LINK):

| Kind | Bytes | Content |
|---|---|---|
| 0xf4 MAPREADY | 18 | phase (1 downloading, 2 cooking, 3 writing, 4 ready), bytes done, bytes total, slot ROM offset, slot image bytes |
| 0xf5 MAPREFUSE | 2..48 | the reason, NUL-terminated (e.g. `MAP TOO LARGE FOR N64`) |

The client (`engine/net/qw_client.c`) holds the join on MAPINFO until the
bridge's MAPREADY (phase 4), sends LOADING once a second meanwhile, and
shows the phases on the LOADING screen. A PC client and the host test
clients (`B64_NET_UDP`) have the bridge in their transport
(`plat/host/custom.c`), which cooks for the PC.

## 3. The overlay

A second pack (`n64-pack.md` 3, file table version 2) whose sections take
the place of the cart pack's of the same id while it is mounted
(`b64_pack_overlay_on`):

| Id | Section | Notes |
|---:|---|---|
| 4 | MAPS | one entry: the map's name, core 256, tile set 0 |
| 16 | TDIR of tile set 0 | the cart's entries with the custom numbers replaced; the second-entry table rebuilt; the store size (header) is the cart's TEXL padded to 16 plus the custom texels |
| 17 | TMET of tile set 0 | the cart's, with the custom numbers' sizes and animation words |
| 20 | MDIR of tile set 0 | the cart's entries with the custom numbers replaced; the bitmaps' bytes (header) are the cart's MBIT padded to 64 plus the custom bitmaps |
| 256, 257 | map core and records | `n64-map.md`, as the cart's own maps |
| 9 | custom texels (optional) | read by piece: a directory offset at or past TEXL padded to 16 reads here |
| 10 | custom mask bitmaps (optional) | read by 64-byte block: an offset at or past MBIT padded to 64 reads here (no block spans both) |

No other id is allowed; 4, 16, 17, 20, 256 and 257 are required. Custom
tiles are cooked by the cart's own steps (`n64_tiles.Store`), the map
by `n64_map.core` and `extension`. The tile set binds again when the
overlay changes (`b64_pack_overlay_gen`). Every section is stored as it
is used (no compression; the slot has room): the cart's check reads the
records in place. Only texels are reduced for the N64 (section 5): the
map's records, its stored CRC-32 (the game's random seed, in the records
header), the tile sizes and animation words and the masks (made from the
full ART) are the same for every client.

## 4. The slot

The SummerCart64's memory from the ROM image's end, rounded up to 64 KiB,
to 0x03FE0000: the SC64 keeps FlashRAM saves in its last 128 KiB
(0x03FE0000) and the IS-Viewer sits at 0x03FF0000. The cart reports the
slot in its link HELLO frame (payload: ROM offset, bytes; BE32 each); the
host offers a cart's slot behind the ROM file (`B64_SLOT_BYTES` sets a
smaller one). The bridge writes the slot image with the SC64's USB
MEMORY_WRITE (`CMD` 'M': address, length, data; `CMP` 'M'), the host
transport takes the same command on its socket, ares takes it with
`tools/ares/sc64-slot.patch`.

Slot image: a 128-byte header, big endian, then the overlay:

| Offset | Bytes | Field |
|---:|---:|---|
| 0 | 4 | `B64C` |
| 4 | 4 | version 1 |
| 8 | 4 | overlay bytes (a multiple of 16) |
| 12 | 4 | content id of the cart's pack (CRC-32 of its whole file table, SERVERINFO's) |
| 16 | 32 | SHA-256 of the overlay |
| 48 | 32 | SHA-256 of the map file |
| 80 | 32 | SHA-256 of the art blob (zeros: none) |
| 112 | 16 | the map's name, NUL padded |

The check (`b64_overlay_check`, unit `mapload`): the bytes written cover
the header and the overlay; magic and version; the content id the cart's;
the map and art hashes the server's MAPINFO; the name's characters; the
overlay's SHA-256 (read in 2 KiB pieces); its file table (as
`init_filetable.c`, within the overlay, 6..8 entries of the ids above);
the tile directory and metadata rooms within those the cart carved for
its own tile sets, the map's sections within the map row; then, mounted,
the map directory read back (its check word) and matched to the name. A
failure refuses the join with its reason, never a fatal error.

Before anything is mounted the check also reads, through three 256-byte
windows on the slot (`b64_overlay_map_check`, `mapload_mapcheck.c`; no
allocation, no recursion, every offset bounded first):

- every section stored as used;
- the tile set: TDIR's header as `mapload_tiles_bind` reads it (its store
  size the cart's TEXL, padded, plus section 9's), TMET's (the same
  count), MDIR's as `b64_masks_bind` (bitmaps within the cart's MBIT,
  padded to 64, plus section 10's), every tile's animation range inside
  the table and every mask entry as `b64_mask_check`;
- the core's header and layout as `mapload_map` reads them, at most 4,096
  sectors, 16,384 walls and 1,472 sprites, sprite pool 2,048, tile set 0,
  pskybits at most 4, the start sector; the records' header as
  `mapload_game_map` (version word 0x0700 or 0x0603, the mark 0 or, in
  7.00, one of the two magic values; the record counts those of the owners
  with `extra` > 0; at most 1,471 sprite records, their growth within
  2,047);
- sectors: consecutive wall ranges covering the walls, each wall's
  `point2` in its sector and its neighbours both -1 or valid; every tile
  number, sky tile (`picnum` + offset) and tile-list entry in the table;
- the rules of the spec's section 6 on the records as the cook keeps them
  (section 1): status and type pairs, records where needed, owners, the
  records' fields, each typed sector's `marker0`/`marker1` naming an owned
  marker of its type and the owned markers numbering the needed (exactly
  one each), a path sector's path among the path markers' data1 (at most
  1,024 path markers, kept in the hash pass's 2 KiB buffer);
- polygons as `mapload_map`'s check, linked surfaces, the tile list
  ascending.

So no slot a bridge writes reaches the fatal checks of the map, tile and
mask loads (a refusal instead). The PC and host clients and the server
mount their cooked copy through the same check.

## 5. The cook and the fit proof

`n64_custom.py cook --target pc` writes the full map. `--target n64
--slot BYTES [--host B64HOST]` cooks the same, then proves the fit: the
slot image within the slot; TDIR and TMET rooms within the cart's; with
`--host`, the engine's own map load of the overlay with the cart's pools
(`b64-host` with `B64_OVERLAY`, `observe pools`: the map row's peak), and
the online client's code frames (`tools/cook/codefit.py` online rows from
`b64-host --units`: the N64 plays a custom map online only, thin, with no
AI families, so they do not depend on the map; docs/design/codefit.md).
A map that fails is cooked again with its custom tiles at 1/2, then 1/4
(`artbudget.reduced`, the cart's own reduction; the same for every client
of that cart), and refused (exit 3, `MAP TOO LARGE FOR N64` and the proof)
when that still fails. Exit 2: the input broke a rule.

## 6. Tests

- `test/run/net-custom.py --build-dir B`: the host test (spec 7 item 2):
  PC-model client and host thin client through the bridge, each a second
  time from the cache, the too-large map refused for a small slot and
  played by the PC-model client, a stock name refused by the server;
  `n64` (item 3) the cart on ares with the slot patch.
- `test/run/custom-fuzz.py`: mutation fuzz tests of `read_map` with the
  whole cook, of the ART reader with the tile cook, of the art blob, and
  libFuzzer on the cart's check (`engine/res/test/overlay-fuzz.c`, its
  harness fixing the hashes and the file table's check word; built with
  clang `-fsanitize=fuzzer,address,undefined`). Seeds from the player's
  data, never committed.
