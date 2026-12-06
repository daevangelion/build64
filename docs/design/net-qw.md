# Design: online play, QuakeWorld model (D26)

Status: built on m8-netengine (section 14 records the differences); design by NetDesign, 2026-12-03, updated to
the game side's answers (`docs/specs/blood-net.md`, main fed9426), with
the game interface declared in `include/b64/game.h` and `eng.h`. Decision
D26 (`docs/architecture.md` section 11). The link underneath (SC64 USB
bridge, UDP, sessions, reconnects, `b64_net_send` / `b64_net_recv` /
`b64_net_pump`) belongs to `docs/design/net.md` (NetLink). This document
is the layer above it: usercmds, snapshots, events, prediction,
interpolation, join, and the interfaces the engine and the game implement.
The engine's own API (the QW part of `b64/net.h`, the `build.h`
additions) is still a draft: `docs/design/net-qw-api.h.txt` (not
compiled). Research and the estimates it starts from:
`$B64_WORK/evidence/net/REPORT.md` section 7 (NetResearch).

The game is described only through `include/b64/game.h`,
`include/b64/build.h`, `include/b64/eng.h`, `include/b64/snd.h`,
`docs/specs/` (Blood's answers for online play: `blood-net.md`) and
`docs/architecture.md`. What is still open for the game side is 10.4.

Tags: **[EST]** estimate with its basis; **[INFERENCE]** derived, not
measured; **[UNVERIFIED]** recalled, not checked against a source.

## 0. Key choices

1. **The client's world tables are the client's only copy of the world.**
   There is no frame ring and no per-entity baseline on the client. The
   server sends *absolute* values for every field the client might not
   have, and tracks exactly what each client holds (section 4.1). A lost,
   late or out-of-order snapshot never needs a full refresh.
2. **World-table values are exact on the wire.** Prediction runs the
   engine's collision on them and the desync check hashes them; only
   presentation is quantised (sound positions). Interpolation happens at
   draw time and never writes back into the tables (section 7).
3. **Every sprite the client holds is current or absent.** A sprite that
   leaves the client's visible set and then changes on the server is
   removed from the client, never left stale (4.2).
4. **The client's per-sector sprite order equals the server's** for every
   sprite it holds, through an entry key per slot, because `clipmove` and
   `getzrange` depend on that order (4.2.4).
5. **The engine intercepts its own sound, music and message services**
   on the server and turns them into events. The game needs no event code
   for sounds and messages (4.6).
6. **The thin client never runs the game's simulation, not even its map
   start.** Its join base is the map pack's cooked tables (B0), so the
   `game state` row is not filled by the simulation in online play and
   holds the client's network memory and the game's thin state instead:
   no new row (8.1, 9.5).
7. **Each datagram is one self-contained snapshot frame** of at most
   1,200 B. A tick over budget defers its lowest-priority items to the
   next ticks; nothing is fragmented (4.4).

## 1. Roles, clocks and loops

- **Server**: the host build with `--server`, headless, the only
  authority. It runs `game_tick` at 30 Hz on its own clock with one
  usercmd per player slot per tick, then builds one snapshot per client.
- **Client**: the N64 (SC64 bridge) or the PC client (SDL2 + GL). It sends
  one usercmd per client tick, applies snapshots to its world tables,
  predicts its own player, and draws.
- **Server tick** `T` (u32, 0 at the map's start, 30 Hz): the game's tick
  count. Every snapshot names the server tick it shows.
- **Frame** (u16, per client, wrapping, compared mod 2^16): the sequence
  number of a snapshot datagram to that client. Usually one frame per tick
  (30 Hz); a client may ask for 15 Hz (every second tick).
- **Usercmd tick**: the server tick a usercmd is meant for (3.3).

Server loop, per tick: receive messages; for each active slot take the
usercmd for `T` or substitute one (3.4); `game_tick`; collect the engine
service calls the tick made into events (4.6); for each client, compute
its visible set (5) and send one frame (4).

Client loop (the D22 loop with the game tick replaced), per loop:
`b64_net_pump`; read all received datagrams and apply each frame newer
than the newest applied (4.1); for each client tick due: read the pad,
make the usercmd, predict it (6), send the usercmd message; if a frame
was applied: reconcile the prediction (6.3); draw once at the render time
(7). The N64 draws at most one frame per client tick; the PC draws as often
as it can and interpolates (7.3).

## 2. Messages

Byte 0 of every link message is its kind. Kinds 0x00, 0x70-0x7F and
0xF0-0xFF are reserved for link and test use; NetLink uses 0xF0 LINK
(the bridge's session state to the client), 0x70 PAD and 0xF1 STATE (its
test usercmd and test snapshot), defined in `docs/design/net.md`. A
message is at most 1,200 B (`B64_NET_MSG_MAX`, NetLink); the link's UDP
and USB headers are not counted here.

| Kind | Direction | Name | Contents | Delivery |
|---|---|---|---|---|
| 0x01 | up | CMD | acks, last 4 usercmds (12 while the client sees loss), reliable-up block (3) | every client tick |
| 0x02 | up | JOIN | base choice, base CRC, join tick wanted (8.1) | repeated until JOIN_DATA flows |
| 0x03 | up | LOADING | client is loading a map; server holds frames | repeated 1/s while loading |
| 0x04 | up | READY | join image installed at tick T_j (8.1) | repeated until the first frame |
| 0x05 | up | BYE | leaving | sent 3 times |
| 0x06 | up | JOIN_ACK | received join fragments bitmap | every 100 ms during a join |
| 0x81 | down | FRAME | one snapshot frame (4) | every tick (or every second tick) |
| 0x82 | down | SERVERINFO | protocol, content id, match, map, slot, base CRCs, layout (8.1) | repeated until JOIN |
| 0x83 | down | JOIN_DATA | one fragment of the encoded join image (8.1) | paced, resent on JOIN_ACK |
| 0x84 | down | DROP | reason code and text | sent 3 times |

All multi-byte fields of the fixed headers are little endian; the bodies
are bit streams, least significant bit first, with these codings:

- `u(n)`: n bits unsigned; `s(n)`: n bits two's complement.
- `v`: variable length, groups of 4 bits plus a continue bit (5 bits per
  group), low group first; `zv`: zigzag then `v`.
- **Escape coding** for a value with a usual width w and a full width F:
  a bit 0 then `u(w)` (or `s(w)`), or a bit 1 then `s(F)`. Used for
  positions, angles and anything whose range is usually small but not
  bounded by the specification.

## 3. Usercmd

### 3.1 Contents

One usercmd = one `game_input_t` (`include/b64/game.h`, 20 B in memory) for
one usercmd tick. No duration field ("msec"): the simulation's tick is
fixed (30 Hz) and the server consumes exactly one usercmd per slot per
tick, so a client cannot speed itself up.

### 3.2 Coding

The CMD message:

| Field | Coding | Notes |
|---|---|---|
| kind | byte 0x01 | |
| frame ack | u16 | newest FRAME the client applied |
| ack bits | u32 | bit i: frame `ack - 1 - i` was applied (4.1) |
| reliable-up | u8 seq + block | client's reliable messages (name, team, chat); empty block = 1 bit |
| usercmd tick | u32 | tick of the newest usercmd in the message |
| count | u(4) + 1 | usercmds in the message, newest first; 4 normally, 12 while the client sees loss (3.3); over 12 is malformed |
| usercmd newest | field mask u(6) + fields, angle u(27) | fields changed against an all-zero input |
| usercmd k (older) | field mask u(6) + fields, angle u(27) | fields changed against usercmd k-1 (the next newer) |

Field codings: `forward`, `strafe` `s(13)` (-2048..2048: 2047 and 2048
give different results in the game, `blood-net.md` 5, so the wire carries
both and the client predicts with exactly the value it sends); `turn`,
`look` `zv` of the 16.16 value; `buttons` `u(23)`; `weapon` `u(8)`.
**angle**: the client's predicted view angle before this usercmd
(`game_net_player_angle` after the previous usercmd's prediction), 16.16
Build units modulo 2^27 (one turn); used only after a substitution (3.4).

Size: a typical message is 3-4 B of header, 6 B of acks, 1 bit of
reliable-up, 4 B of tick, 6-10 B for the newest usercmd and 1-4 B for each
older one, 3.4 B of angle each: **38-48 B**, about **2.0-2.3 KB/s** up with
28 B of UDP and IP per datagram at 30 Hz **[EST]**. With 12 usercmds
(while the client sees loss) about 8 x 5-7 B more.

### 3.3 Redundancy, acks and the usercmd lead

- Each CMD repeats the last 4 usercmds, so 3 lost CMDs in a row lose
  nothing. **Adaptive:** while the client sees loss (a FRAME missing from
  the sequence, or a FRAME reporting its usercmd substituted) it repeats
  the last 12 (`B64_QW_CMDS_PER_MSG`), until `B64_QW_LOSS_HOLD` (300)
  client ticks pass without loss; protocol 2. The server uses the first
  copy of each usercmd tick it gets and ignores later copies. A copy that
  comes after its tick is counted **recovered** when no earlier CMD
  carried it, it is not new in the CMD it came in (a CMD adds at most 2
  new usercmds), and its first carrier, about `i` ticks earlier for the
  `i`-th usercmd of the CMD, would have been in time; **late** otherwise
  (the lead did not cover the round trip). Both stay substituted; a
  usercmd of which no copy ever comes is **lost**.
- The client stamps usercmds for the server tick at which they should be
  used: its estimate of the server's current tick plus a **lead**. Each
  FRAME reports the **slack** of this client's newest usercmd: how many
  ticks before its tick it arrived (signed, `s(6)`). The client keeps the
  slack between 1 and 1 + the 95th percentile of the arrival jitter in
  ticks. Too much slack for 1 s: the client merges two pad samples into
  one usercmd (sums `turn` and `look`, ORs `buttons`, keeps the newest
  sticks and the first non-zero `weapon`). Negative slack (late usercmds,
  substituted): it sends one extra usercmd made from the same pad sample
  for the next tick. Prediction runs per usercmd, so both are invisible to
  it.
- The server accepts usercmds for ticks up to 16 ahead of its tick;
  further ones are dropped (counted).

### 3.4 Substitution and validation

- No usercmd for tick `T` when `T` is due: the server repeats that slot's
  last usercmd with the held buttons kept, the layout's `oneshot_buttons`
  cleared, `weapon` 0, and `turn` and `look` 0 (`blood-net.md` 5), and
  marks the slot substituted for `T`. A copy that arrives later is
  dropped. FRAME reports the newest usercmd tick the server used for this
  client and whether it was substituted; prediction corrects the
  difference (6.3).
- **Angle restoration.** A substituted tick loses the client's `turn`. The
  first real usercmd the server uses after one or more substituted ticks
  gets `turn += wrap(angle - game_net_player_angle(player))`, where
  `angle` is the usercmd's own angle field and `wrap` takes the difference
  modulo 2^27 into -2^26..2^26-1: once, so the server's view angle after
  that tick is the client's predicted one and the client's aim never
  jumps. No other usercmd uses the angle field. Since `turn` is not
  limited anyway, this gives a client no power over its angle that it did
  not have.
- Validation before `game_tick`: `forward` and `strafe` clamped to
  -2048..2048 (the game does not clamp them); `turn` not limited (the game
  takes any value); `look` passed as is (the game clamps it); `buttons`
  masked to the defined bits and the layout's `strip_buttons` removed
  (pause and restart: pause is the client's menu, restart is not an
  online action; use while dead respawns); `weapon` above the game's
  largest weapon number set to 0.
- A slot with no player (not yet joined, left) gets a zero input.

## 4. Snapshot

### 4.1 The client model and why the client keeps no frame ring

**Items.** The networked state is a set of items: each sector, each wall,
each sprite slot `0..P-1` (P = the map pack's sprite pool, D16), each
player's movement state and HUD state, and one global record. An item has
fields (table fields, or 32-bit words of a game record).

**What the client holds.** Its world tables (plus the game's records) are
the only copy. Applying a frame writes the fields it carries; nothing else
changes.

**What the server tracks, per client and per field:** the frame that last
carried the field (u16) and the value it carried. Per client: the set of
frames the client applied, from the CMD's frame ack and its 32 ack bits.
A client applies a frame only if it is newer than every frame it applied
before; an older frame that arrives late is dropped and its bit stays 0.
So "applied" in the ack bits means applied, in frame order.

**The rule.** A field is **clean** for a client when the frame that last
carried it is known applied and the value it carried equals the current
value. Every field that is not clean is **dirty**, and a frame carries
dirty fields with their **current absolute value**. A field never carried
since the join is clean while it equals the join image (8.1).

Why this is correct: the client's value of a field is the value of the
newest applied frame that carried it (frames are applied in order and each
overwrites what it carries). If that frame is the last one that carried
the field and it was applied, the server knows the client's value exactly.
In every other case (the last carrying frame lost, dropped as late, or not
yet acked) the server does not know, the field is dirty, and the next
frame sends the current value, which is right whatever the client has.
Loss, duplication and reordering need no other handling; a frame does not
depend on any earlier frame.

**What the leaner option of keeping only the tables breaks, and the
alternatives.**

| Option | Client keeps | What breaks | Client RAM [EST] |
|---|---|---|---:|
| A. QuakeWorld frame ring | the last N frames' entity states (QW: 64 frames, at most 64 entities each [UNVERIFIED]); the server deltas against the frame named in the client's ack; a frame older than the ring means "send without delta" and the client asks for it | nothing, but RAM and a full update after a long loss burst. The report's figure: per-entity acked baseline 12 KB (512 networked) to 48 KB (2,048), two interpolation frames 16 KB, usercmds 1.5 KB, RX 8 KB | **40-75 KB** |
| B. Tables as the baseline, differences against the last ack | nothing beyond the tables | the server's delta base is the last *acked* frame F, but the client may already have applied F+1 or F+2 (the ack is a round trip behind): a difference against F added to the F+2 value is wrong. Also wrong: a late F-1 after F, and any frame after a lost one. QW avoided this only because the client kept F (option A) | ~20 KB, but incorrect |
| C. Tables as the client model, absolute values of dirty fields (this design) | the tables; a ring of the last 32 applied frame numbers (the ack bits); per drawn entity the previous positions (7); the entry keys (4.2.4) | nothing. Cost: movers are sent as absolute positions, about 8-11 B instead of 7-9 (4.4); the server keeps the per-field tracking (host RAM, 9.6) | **43-48 KB**, in the `game state` row (9.5) |

QuakeWorld's own answer [UNVERIFIED, recalled]: the client kept a ring of
64 frames of entity states; the server's entity message named the frame it
was delta-coded from; if that frame was no longer valid on the client, the
client asked for a non-delta update and the server sent every visible
entity against its spawn baseline. Option C needs neither the ring nor the
baselines because the server, not the client, carries the history, and the
server is a PC.

### 4.2 What is networked

#### 4.2.1 Field classes

| Class | Fields | Sent to a client | Precision |
|---|---|---|---|
| **geometry** | sector `ceilingz`, `floorz`, `ceilingstat`, `floorstat`, `ceilingheinum`, `floorheinum`; wall `x`, `y`, `cstat` | always, to every client, whether in its visible set or not (by priority, 4.4) | exact: prediction's `clipmove`, `getzrange` and `pushmove` read them |
| **sprite** | every `spritetype` field except the layout's `excl_sprite` (Blood: `yvel`, `zvel`) | while the sprite is in the client's visible set (5); out of the set, see 4.2.3 | exact: prediction reads `x`, `y`, `z`, `cstat`, `clipdist`, `picnum`, the repeats and offsets and `ang` (wall- and floor-aligned sprites), `sectnum`, `statnum` (passive statuses); the game's view code reads the rest |
| **sector extras** | E_sec = 12 B per sector (Blood: lighting, conveyor and wind state, floor and ceiling velocities; `blood-net.md` 4) | as geometry: prediction reads the conveyor, wind and velocities (lifts, water) | exact bytes |
| **sprite extras** | E_s = 4 B per sprite (Blood: what the view reads of a sprite's extension) | with the sprite | exact bytes |
| **wall extras** | E_w (Blood: 0; wall panning is in the wall's own fields) | as display | exact bytes |
| **display** | sector picnums, shades, pals, pans, `visibility`, `fogpal`; wall `picnum`, `overpicnum`, `shade`, `pal`, repeats, pans | only for sectors in the visible set and walls of those sectors; may be stale out of the set | exact (they are table fields; the game's view writes over shade and pal and takes it out again in `game_net_unview`, 9.3) |
| **tag** | sector and wall `lotag`, `hitag`, `extra` | only if the layout's `tags` says they change in play, as display (Blood: never; the join base's map values are final) | exact |
| **records** | move state of the client's own player; HUD state of the player it views; the global record | every frame while dirty | exact bytes |
| **never** | sector `wallptr`, `wallnum`; wall `point2`, `nextwall`, `nextsector` | never: the topology is the map's. The server checks after every tick in host test builds and stops naming the field when one changed | |

The world tables on the client are never quantised: a quantised value
would make prediction and the desync check disagree with the server for
no visible gain. Presentation values the engine derives itself are
quantised (sound positions, 4.6); interpolated draw positions are made on
the client (7).

#### 4.2.2 Sectors and walls

Geometry goes to every client because a door or lift the client cannot
see can come into view or under its feet in one tick, and the tables must
never hold stale geometry; D25 measured that 97.9% of sectors and 97.3%
of walls never change geometry after map start, so this is cheap. Wall
points written by a frame are followed by `build_wall_moved` for each wall
(or `build_walls_moved` once when more than 16 walls moved in the frame).

#### 4.2.3 Sprites: present, absent and the visible set

On the client a sprite slot `i < P` is **present** (linked in its
sector's and status's lists) or **absent** (in no list, not on the free
list). Invariant: **a present sprite is in the client's visible set or
equal, in every networked field, to the server's current sprite.** The
server keeps it:

- In the set: dirty fields are sent (4.1).
- Out of the set and clean: nothing is sent; the client's copy is current
  (static decorations far away stay present and cost nothing).
- Out of the set and dirty (it changed, or is uncertain): the frame
  carries a **remove** for it; the client unlinks it. From then on the
  server's model of the slot is "absent" and nothing more is sent while
  it stays out of the set.
- A sprite deleted on the server: **remove**, whether in the set or not.
- An absent sprite entering the set, or a new sprite in the set: **place**
  with every field (all fields count as dirty against "absent").

Removes have the priority of the sprite they remove (4.4), with one rule:
a remove of a sprite whose last client value was within the prediction
radius (6.2) of the client's player goes with the geometry.

#### 4.2.4 Sprite order in a sector

`clipmove` collects clip lines sector by sector and within a sector in
sprite chain order (`build-collision-clipmove.md` 2.2, 2.5), and
`getzrange` tests sprites in chain order (`build-collision-zrange.md` 6).
Ties make the result depend on that order, so prediction is exact only if
the client's chains list its present sprites in the server's order.

Blood uses the tail discipline (`build.h` `BUILD_LISTS_TAIL`, D13): a
sprite entering a sector (insert or sector change) goes to the chain's
tail, so a chain is ordered by entry time. The server's net layer gives
every slot an **entry key** (u32): at map load key = slot index (the load
links in index order, `build-sprites.md` 4.6); after each tick it walks
the chains of the sectors whose membership changed and gives each sprite
that entered this tick the next key in chain order (counter starting at
P). A place, and every record that changes `sectnum`, carries the key
(`zv` of key minus the frame's first key). The client links a placed or
moved sprite into its sector's chain at the position its key gives
(normally the tail: a scan from the tail). The order of status lists is
not reproduced: no engine query depends on it, and no thin-mode game code
walks the status or sector lists (`blood-net.md` 5).

#### 4.2.5 Client-only sprite slots

The client binds its world with P + C slots, C = the layout's
`client_sprites` (Blood: 0, it makes no local sprites in thin mode); slots
P and up are the client's own, for any sprite the game makes locally.
`insertsprite` on the client hands out only those; slots below P are
placed and removed by the snapshot only (`build_net_reserve`, 9.4).

### 4.3 Frame coding

FRAME layout:

| Part | Coding |
|---|---|
| kind | 0x81 |
| frame | u16 |
| server tick | u32 |
| usercmd tick used for this client | `zv` of (server tick - it); bit: substituted; `s(6)` slack (3.3) |
| reliable-up ack | u8 |
| flags | u(4): world hash present, global record present, move record present, HUD record present |
| key base | `v` (first new entry key in this frame) |
| sections | in this order, each with a 1-bit present flag: sectors, walls, sprite removes, sprites, records, events, reliable |
| world hash | u32 when flagged (4.7) |

Item lists are sorted by index and coded as `v` of the gap from the
previous index (first: from -1). Each item has a field mask, coded as a
group mask then one mask per present group:

- sector groups: geometry (6 fields), floor display, ceiling display,
  other display (`visibility`, `fogpal`), tags, extras;
- wall groups: points (x, y), cstat, display, tags, extras;
- sprite: op `u(2)` (update, place, reserved, reserved; removes are their
  own section), then groups: position (x, y, z), angle, sector and status
  (with key), picture (`picnum`, `cstat`, `shade`, `pal`, `blend`),
  shape (`clipdist`, repeats, offsets), game fields (`owner`, `xvel`,
  `yvel`, `zvel`, `lotag`, `hitag`, `extra`), extras. A place sends every
  group with full masks.

Values:

- **Positions** of sprites, escape-coded against the **sector reference
  box** of the sprite's sector (after its `sectnum` in the same record):
  the box of the sector's wall points and of its floor and ceiling at map
  load (B0), widened by 1,024 in x and y and by 16,384 in z; w = bits of
  the box's extent. Both sides compute the boxes from B0 at map load, so
  they agree whatever moves later. Coordinates need full `int32`
  (`build-world.md` 1), hence F = 32.
- Wall points: escape-coded against the box of the wall's sector, likewise.
- Heights: `ceilingz`, `floorz` escape-coded against the sector's box
  (z part); `heinum` `s(16)`.
- `ang`: escape-coded, w = 11 unsigned (0..2047), F = 16 (1,407 map
  sprites hold `ang` outside 0..2047, `build-world.md` 1).
- Other fields at their table width, except `picnum` and `overpicnum`
  `u(15)` (tile numbers below 30,720).
- Records and extras: per 32-bit word (extras: per byte) a mask bit, then
  the changed words.

### 4.4 Size and budget per tick

Record sizes with the coding above **[EST]** (sector boxes of 1,000-4,000
units give 11-13 bits per coordinate on the wire):

| Record | Bits | Bytes |
|---|---:|---:|
| moving sprite: gap 4-8, op 2, group mask 8, x 12, y 12, z 16, angle 12 | 66-70 | **~9** |
| moving sprite with a picture change (animation): + mask 5 + `picnum` 15 | ~90 | ~11 |
| sprite changing sector: + `sectnum` 13, `statnum` 0-11, key 4-8 | ~95 | ~12 |
| place (every field) | 220-300 | **28-38** |
| remove | 6-10 | ~1 |
| sector height | ~40 | ~5 |
| wall point | ~45 | ~6 |
| move record (30 words): mask 30 bits + the words dirty since the last applied frame that carried them; 12.7-13.8 words change per tick, at most 23 (`blood-net.md` 3); with frames in flight the union over the round trip [EST: 15-23 words] | | 64-96 |
| HUD record (41 words): mask 41 bits + 1.2-2.3 words per tick, at most 9 (union over the round trip [EST: 2-9]) | | 13-42 |
| sector extras of a moving sector (12 B, velocities) | ~110 | ~14 |
| sound event (4.6) | ~70 | ~9 |
| header | ~110 | ~14 |

One client in a 4-player BloodBath (the report's cases, 7.2):

| Case | Content | Bytes |
|---|---|---:|
| typical | header 14 + 30 movers x 10 + 3 places x 33 + 3 removes + 2 sectors x 5 + records 95 + 4 sounds x 9 | **~560** |
| worst (explosion and gibs in view) | 14 + 150 x 10 + 60 x 33 + 40 walls x 6 + records 140 + 25 x 9 | **~4,150** |

So option C costs about 40% more than the report's 400 B typical (it
assumed differences against an acked base), and the worst case is higher
than its 3 KB because places carry every field. Downlink at 30 Hz with UDP
and IP: typical **~18 KB/s**, capped at 1,228 B a tick = 37 KB/s.

**Budget.** One FRAME of at most 1,200 B per tick (or per second tick at
15 Hz). A client may raise its rate to two frames per tick (PC clients on
fast links); the N64 keeps one, which is also a bound on its decode time
(9.5). Nothing is fragmented: a frame that does not fit is cut.

**Over budget.** Items are written in priority order until the frame is
full; what does not fit stays dirty and goes in a later frame, and an item
is written whole or not at all. Priority, highest first:

1. header, the client's move and HUD records, the reliable section;
2. geometry, sector extras and removes within the prediction region of
   the client's player (R_p and the far ends of links, 6.2), and every
   sprite in that region (blocking ones first);
3. sound events, by their volume at the client's player;
4. other in-set sprites: score = distance band (1,024-unit bands from the
   player) minus 2 x ticks deferred, lower first; sprites with a
   passive status (`build_sprite_status_passive`, the game's effects)
   one band further, as the renderer cuts them first (`render.md` 10);
5. other geometry (out of the set), by distance;
6. display fields and extras, by distance;
7. the global record (every 30 ticks at least it is moved to class 1).

The worst case above drains over about 4 ticks at one frame per tick: the
near sprites arrive in the first frame, far gibs up to 133 ms late
**[EST]**. Test metrics (11.3) record the staleness per class.

### 4.5 Player records and the global record

The game defines three records (32-bit words, little endian, built field
by field, every bit defined, so host and cart produce the same bytes;
sizes from `blood-net.md` 3):

- **move record** of a player, 120 B (30 words): what the player's
  movement reads and writes besides the world tables and the extras.
  Prediction starts from it (6). Sent only to that player's client.
- **HUD record** of a player, 164 B (41 words): the status bar, the weapon
  layer and the effects on the view. Results the client never predicts
  (triggers, pickups, weapons, items, power-up timers) reach it here.
  Sent to that player's client (and to a spectator following that
  player).
- **global record**, 224 B (56 words): team scores, co-op counters,
  per-slot frags and appearance, for every client.

The game clock is in no record: it is the frame's server tick, which the
engine passes to `game_net_client_tick`.

All three are word-masked like any item, so an unchanged record costs
one bit.

### 4.6 Events

**Engine-made events.** On the server, while `game_tick` or
`game_map_start` runs, the engine records the calls of its own services
instead of (also) performing them, and sends them to clients:

| Call (`snd.h`, `eng.h`) | Event | Sent to | Delivery |
|---|---|---|---|
| `eng_snd_play` with `ENG_SND_3D` | SND (sfx, owner, x, y, z, volume, pitch, flags) | clients whose player hears it: volume from the engine's distance rule (`snd.h`, relVol*80/max(64,(r>>2)+(r>>3))) at least 1 at that player | transient |
| `eng_snd_play` without 3D | SND | the player named by `eng_net_origin(player, ENG_NET_ONLY)` around the call (Blood: 8 call sites, `blood-net.md` 5), else all | transient |
| `eng_snd_move` | SNDMOVE (owner, x, y, z), the last per owner per tick | clients that received a SND of that owner in the last 10 s | transient, coalesced |
| `eng_snd_set_volume`, `eng_snd_stop`, `eng_snd_end_loop`, `eng_snd_stop_all` | SNDCTL | as SNDMOVE (`stop_all`: all) | reliable |
| `eng_snd_ambient`, `eng_snd_ambient_clear` | engine state: the ambient table | in the join (8.1), changes reliable | reliable |
| `eng_snd_music`, `eng_music_play`, `eng_music_stop` | engine state: the music | in the join, changes reliable | reliable |
| `eng_msg` | MSG (text, pal, priority) | all | reliable |
| `eng_msg_to(player, ...)` | MSG | that player | reliable |

The server performs none of them (it has no audio output); it keeps the
voice table model the host build already has, so `eng_snd_playing` and
`eng_snd_sample_bytes` answer the game as in local play.
The model is mixed after every tick as the host's local play mixes it
(tick, then pump), so voices end when their samples end; before
2026-12-04 it was never mixed, no voice ended, the table filled, and the
game's looped channels (`ENG_SND_RAWVOL | ENG_SND_LOOPALL`) were refused,
found not playing and started again every tick (BB1, 3,000 ticks: 12,300
SND per client, 2,600 after). The model still hears with up to 4 players
and steals by its own rule, so it can lose a loop a client still plays:
a client given a looped SND (`ENG_SND_LOOP` or `ENG_SND_LOOPALL`) for an
owner and effect whose voice still loops keeps that voice and takes the
start's volume and position, instead of restarting the loop from its
first sample or stacking a copy (the "repeating" effects heard on the cart,
2026-12-04).

SNDCTL is reliable and SND transient, so a frame loses their order within
a tick. The client applies a frame's reliable events before its transient
ones (9.3 step 6; before 2026-12-04 it applied the transient section
first, so the game's usual stop-then-start of a channel cut the new sound
at once: about 900 starts per client in BB1's 20,000 ticks). A control
the server records after a start of the same owner in the same tick is
folded into that start, which is not sent yet: a stop or `stop_all` drops
it, an end of loop clears its loop flags, a volume replaces its volume
(a relVol-scale 0, silence, cannot be written into a start and is left).
Under loss a frame can carry the reliable events of a later tick than its
transient ones; their order is then not kept.

Sound positions are quantised: x, y to 16 units, z to 256 (`>> 4`, `>> 8`) **[INFERENCE:
below what the volume and pan rule resolves]**; `owner` is passed through
exact so later SNDCTL events find the voice.

**Game events.** v1 has one: a player's name, which the engine makes
itself from `game_net_player_slot`'s `name` (and sends for every slot to
a joining client), reliable, handed to `game_net_event` as
`GAME_NET_EV_NAME` (`game.h`). A later `eng_net_event` service for events
the game makes itself is left out until a game needs one.

**Delivery.**

- **Transient** events carry a per-client sequence number. A frame carries
  every transient event not yet known applied that is at most 4 ticks old;
  older ones are dropped (counted). The client presents each sequence
  number once (a 64-bit window).
- **Reliable** events carry a per-client reliable sequence. Every frame
  carries the reliable events from the oldest not known applied, in order,
  as far as the budget allows (class 1). The client applies them strictly
  in sequence order and skips duplicates. More than 4 KiB of reliable data
  unacknowledged for a client drops it (`DROP` "reliable overflow").
  A volume SNDCTL for an owner whose newest queued SNDCTL is a volume not
  yet written into any frame (and with no start of that owner sent
  since) replaces that one's value instead of queueing another
  (2026-12-05): a client that stops acknowledging (killed, cut off)
  otherwise gathers one per looped channel per tick (BB1: 452 in 13 s,
  4,104 B) and is dropped for overflow before its 20 s timeout (8.3).
- **Predicted** events: a sound the client already made when predicting
  its own movement (6.4) must not come back from the server. The game
  marks such calls with `eng_net_origin(player, 0)` ... `eng_net_origin(-1,
  0)` (10.1); events recorded while an origin is set skip that player's
  client.

Deaths and frags are not separate events: the scores are in the global
record and the obituary is the game's `eng_msg` line.

### 4.7 World hash

Every 30th frame (and on request) carries a CRC-32 (`Bcrc32`) of the
server's **model of that client**: every sector's and wall's networked
fields, every present sprite's networked fields with its slot and entry
key, in index order, member-wise little endian. The client computes the
same over its tables after applying the frame. A difference means the
apply path, the tracking or the client's tables are wrong: the client
logs it, counts it and asks for a refresh (a CMD flag); the server marks
every field of that client dirty. Display fields are left out of the hash
while out of the set (they may be stale by design).

## 5. Server visibility

The server chooses, per client per tick, the **visible set** V of sectors;
the client's sprites in the set are those linked in V's sectors plus the
always-included ones. Build maps have no precomputed visibility, and the
data that exists is the world tables and the map pack's linked surfaces
(`n64-map.md` 3), so the server floods:

1. Start: the sector of the client's player sprite
   (`game_net_player_sprite`, 10.1). Blood's camera is always first person
   at the body, also while dead (`blood-net.md` 5); where `game_view`
   moves it through a water or stacked-sector link, step 2's flood through
   linked floors and ceilings covers the far side.
2. Flood through every two-sided wall whose opening is open at the
   current heights (the higher ceiling below the lower floor at either
   end of the wall, slopes evaluated with `getzsofslope` at the wall's
   two points), any direction (the client turns without delay), and
   through linked floors and ceilings to their targets. A mirror needs
   nothing: its view floods from the mirror's own sector (`render.md` 3).
3. Stop at walls farther than R_v from the player (`getwalldist`):
   R_v = 22,000 for the N64 (D21's surface distance; sprites past it are
   not drawn) and 44,000 for the PC client.
4. Margin: closed openings within 2,048 units of the player are crossed
   one sector deep, so a door that opens while the client is ahead of the
   server by its round trip does not show an empty room.
5. Always in the set: the client's own player sprite; the **prediction
   region** (6.2): every sprite within R_p of the player whatever the
   openings, and every sprite within R_p of the far end of each linked
   floor or ceiling (`n64-map.md` 3) that lies within R_p of the player,
   measured with the link's displacement.

Sounds use their own audibility test (4.6), not V.

Cost on the host **[EST]**: the flood visits at most the map's sectors
and walls (BloodBath maps: 42-358 sectors, 388-2,742 walls,
`src-map-census.md`); about 50 ns per wall test gives at most 0.14 ms per
client, typically under 0.03 ms. The per-client field comparison: at most
2,048 sprites x 23 fields plus the changed geometry, about 0.05 ms; once
per tick for all clients, a copy-and-compare of the tables against the
previous tick (about 200 KB) finds what changed, about 0.02 ms. Encoding
about 0.02 ms. **At most about 0.3 ms per client per tick, 2.5 ms for 8
clients**, against a host `game_tick` of an estimated 1-8 ms (the cart's
5-84 ms, `architecture.md` 4.2, scaled by about 10 for a PC; not
measured).

## 6. Client prediction

### 6.1 What runs

The client predicts only its own player's movement. Per usercmd, the game's
`game_net_predict(player, cmd, first)` (10.1) runs one tick of that
player's movement against the client's world tables and the move record
the game holds, and writes only:

- the player's sprite (`x`, `y`, `z`, `ang`, `sectnum` through
  `changespritesect` or `setsprite`, and whatever other sprite fields the
  movement changes, such as `cstat` while crouching);
- the move record.

The engine calls it uses are those of movement: `clipmove`, `pushmove`,
`getzrange`, `updatesector`, `updatesectorz`, `getzsofslope`,
`getflorzofslope`, `getceilzofslope`, `inside`, the math. It never calls
`hitscan`, `neartag` or the random generators (`krand`, `wrand`): firing,
using and pickups are the server's.

Blood's answer (`blood-net.md` 1): prediction is the server's own
movement code behind a flag, with no side effect outside the player, and
it gives the server's position, velocity and sector whenever nothing else
touched the player in that tick. Measured at zero latency: exact on
82.67% of player ticks on E1M1, 84.63% on CP09, 95.70% on BB1 with 4
players; from the server's own state at the start of the move it gave the
server's result on 557 of 557 mismatching ticks, so every miss has an
outside cause: explosion pushes, moving sectors carrying the player,
doors and lifts that moved earlier in the tick, other sprites, damage,
death, respawn, touches and teleports (corrected by the server; respawns
and teleports snap), and the eye-height reset when some weapons fire
(corrected, smoothed like the position). Triggers, pickups, weapons,
items and power-up timers are never predicted; their results come in the
HUD record. Water, goo and stacked-sector crossings, conveyors, wind and
landing on a moving floor are predicted from the sector extras.

### 6.2 What it needs to be exact

- The world tables and sector extras near the player exact: guaranteed by
  4.2 (geometry and sector extras to everyone, the prediction region in the
  set, entry keys for chain order).
- **The prediction radius** (`blood-net.md` 2): a player runs at most 192
  units a tick straight and 272 diagonally; its collision reach is 192 for
  `clipmove` and `pushmove` and 208 for `getzrange`. A client predicting
  k usercmds ahead of the newest frame needs R_p = 272 k + 208, so
  **R_p = max(2,048, 272 k + 208)**: 2,048 covers k up to 6 (200 ms at
  30 Hz); the server takes k from the client's usercmd lead plus its
  round trip in ticks. Larger single-tick jumps are respawns and link
  crossings.
- **The link rule:** a water, goo or stacked-sector link can move the
  player anywhere on the map in one tick, so the region also covers R_p
  around the far end of every link within R_p (5, step 5).
- The move record exact: it is the server's bytes.
- `build_bind_clipscratch` already bound (the engine does it at boot).

Known inexactness, by design: the client predicts the player at its
newest usercmd tick against the world at the newest *server* tick. A lift,
door or other player that moves in between is where it was. QuakeWorld has
the same error; the correction handles it. The worst case measured is a
moving sector carrying the player (CP09's sliding coffin, about 276 units
a tick): in v1 the client visibly lags the carrier and is corrected; v2
extrapolates the carrier's last per-tick move (the sector extras carry its
velocities).

### 6.3 Reconciliation

The client keeps a ring of its last 32 usercmds, and for each the move
record and the sprite position its first prediction produced. When a frame
with a move record for usercmd tick `U` is applied:

1. **Desync check:** compare the server's move record and the player's
   sprite position with the ring's for `U`; equal or not is counted
   (11.3). A substituted `U` is counted apart. The zero-latency exact rate
   of 6.1 is the reference the test runs compare with.
2. If they are equal, the current prediction stands (no replay): the usual
   case, and it saves the replay's CPU on the N64. As built, "equal" also
   needs every own-sprite field a replay restores to equal the prediction
   (the ring keeps the whole predicted sprite), and it
   excludes a substituted `U`, the first real `U` after a substituted run
   (3.4), a refresh in progress, an own body the frame placed or switched,
   and usercmds after `U` not yet predicted (held by 8.3's 16-usercmd
   limit). A world change near the player does not force a replay: the
   kept chain was predicted against the older world, and if that changes
   the player's movement the next frame's `U` misses and replays (measured
   in 14).
3. Otherwise: `game_net_set_move_record` (the server's bytes; the sprite
   fields came with the frame), then `game_net_predict(first = 0)` for each
   usercmd after `U` in the ring, in order. 0-6 replays at 0-200 ms round
   trip; one move is about 0.1-1 ms on the cart **[EST, report 7.3]**, so
   0-6 ms in the worst frame.
4. The error e = predicted position before step 3 minus after it, at the
   newest usercmd tick.

### 6.4 Smoothing

The tables always hold the exact prediction. The **display offset** o
(x, y, z, integers) is added only where the view is made: to the camera
(`game_view`'s output, after the game wrote it) and to the local player's
sprite copy in the draw list. After each reconciliation o += e; each client
tick o -= o >> 2 (a quarter per tick, half gone after about 2.4 ticks,
80 ms). If |e| exceeds 1,024 in x or y, or 8,192 in z (teleport, respawn),
o = 0 (snap). Angles are not smoothed: `turn` is the client's own input; a
correction of the angle (spin, teleport) snaps. The camera's step 10 of
`blood-view.md` 1.2 (keeping it inside its sector) runs on the smoothed
camera, in the game.

Sounds of the local player's own movement (jump, landing, falling, water)
are made by `game_net_predict` on a usercmd's first prediction only; on
the server the game wraps them in `eng_net_origin(player, 0)`, so they are
not sent back to that client (4.6). The eye-height reset some weapons make
is corrected through the move record. Smoothing it like the position
(`blood-net.md` 1) needs the camera before and after the replay: the
engine calls `game_view` for the local player once before step 3 of 6.3
and once after, and adds the difference of the two cameras' z, minus the
sprite's own z error, to o.z. That needs `game_view` to be callable
outside a drawn frame without side effects; until the game side confirms
it (10.4, N1), v1 shows the correction as the view springs' own step.
Firing is not predicted in
v1; a later step (about 100-150 lines on the game side) starts the fire
animation locally on the fire press when the weapon is ready and adopts
the server's weapon state from the HUD record when it arrives.

## 7. Interpolation and render time

### 7.1 Render time

The client draws other entities at **render time** T_r = (estimated
current server tick) - D, in 16.16 ticks. The estimate advances on the
client's clock from the arrival of the newest frame. D = 1 tick plus the
95th percentile of frame arrival jitter, rounded up to a tick, clamped to
1..4 ticks (33-133 ms); measured per client over the last 2 s. On a LAN
D = 1.

### 7.2 What is interpolated, and how

- **Sprites** in the set that moved: the engine keeps per such sprite the
  last 3 (tick, x, y, z, ang) samples it applied. At draw time the
  renderer's copies (`tsprite`, `owner` = slot) of those sprites get the
  position and angle at T_r, linear between the two samples around T_r,
  the angle by the shortest arc, before `game_view_sprites` sees them.
  The tables are not written. A sample marked **no-lerp** (the server sets
  it when a sprite moved more than 2,048 units in one tick, or was placed)
  starts a new history; past the newest sample the copy holds the newest
  (no extrapolation beyond one tick).
- **Moving sectors** (`ceilingz`, `floorz`, the heinums) and **moved wall
  points**: the same 3 samples. These are drawn from the tables, so the
  engine writes the interpolated values into the tables just before the
  frame is drawn and restores the exact ones right after
  (`b64_qw_present_begin` and `_end`, 9.3), with `build_wall_moved` both
  times for each moved wall. Sectors whose floor or ceiling the local
  player stands on or touches are left at the newest values (the sector of
  its sprite and the sectors sharing a moved wall with it), so the
  predicted camera never sinks into a lift drawn D ticks late.
- **The local player**: not interpolated by T_r; drawn at its prediction
  plus the offset of 6.4.
- **Display fields** (pans, shades): newest values. Panning moves at most a
  few texels a tick.

The original blends previous and current tick values for the same list of
fields (`blood-view.md` 1.3); this is the same set, at a delayed time.

### 7.3 Per platform

- N64: one drawn frame per client tick, T_r advances one tick a frame, so
  with whole-tick D the samples are used as they are (no blending). A
  frame that takes longer than a tick still lands T_r on the right tick.
- PC: frames between ticks blend with the fraction of T_r, and the local
  player between its last two predicted ticks (blood-view.md 1.3's f).

## 8. Join, map change, disconnect and timeouts

### 8.1 Join

The session itself (HELLO, token, slot, reconnect) is NetLink's. Then:

1. **SERVERINFO** (server, repeated until JOIN): protocol version; content
   id (the ROM's cook key and the map pack's CRC: a mismatch is refused
   with DROP "different game data"); `game_match_t`; map name; the
   client's player slot; frame rate; the CRC of B0 and of B1 (below);
   the game's net layout (10.1), which must equal the client's.
2. **The client loads the map** (sending LOADING once a second): the map
   load binds the tables with P + C sprite slots; the engine computes the
   B0 image CRC, resets the `game state` row and allocates its net part
   there (9.5), and computes the sector reference boxes (4.3) into it; the
   game runs `game_net_thin_map_start(map, match, slot)` (10.1), not
   `game_new_match` and `game_map_start`.
3. **JOIN** with base = B0 and the client's CRC of it (or base = B1, see
   below).
4. **JOIN_DATA**: at tick T_j the server serialises the **join image**:
   sector and wall tables, the sprite table of slots 0..P-1, one present
   bit and the entry key per slot, the extras, the ambient table and the
   music state; XOR against the base's image over the same layout;
   encoded with the save codec (`n64-save.md` 3.2: LZ77 tokens and the
   adaptive range coder). Sent in fragments of up to 1,180 B (offset,
   total, CRC of the whole), 8 a tick, resent on gaps in JOIN_ACK.
5. **The client installs it**: borrows the tile arena (`b64_tiles_borrow`,
   as save and load do; the screen shows LOADING), loads the `save` code
   unit, assembles and decodes, XORs into the base image, writes the
   tables, relinks every present slot by its key (`build_net_relink`,
   9.4), `build_walls_moved`, `build_sprites_restored`, hands the extras
   to the game (`game_net_set_*_extra`), starts the ambients and music,
   returns the arena, sends READY(T_j).
6. **The server** initialises that client's model as the join image with
   every field clean, and from the next tick sends frames normally: the
   first ones carry everything that changed since T_j, by priority, the
   records (all words dirty) and the names of every slot (reliable). Then
   `game_net_player_slot(slot, 1, name)` puts the player into the running
   match as a respawn does, which reaches every client as ordinary state.
7. **The client's first frame** places its player (PLAYING): the start
   view's tiles are read then (`b64_play_warm`, as a local map load does),
   before that view is drawn, so the first frames draw few stand-ins; the
   state change restarts the frame loop's clock.

**B0 or B1.** B0 is the map pack's world tables as `b64_map_load` binds
them, before any game code: pure data, identical on every machine with the
same ROM, needs no game. B1 is the state after `game_new_match` and
`game_map_start`: smaller differences (Blood's map start changes many
sprites), but the client must run the game's full map start, which needs
the `game state` row and must give the server's B1 to the byte (D23's
co-op carries player state across maps, so B1 is not a function of the
map alone). **The thin client uses B0.** B1 stays as an option for a
client that has the full game resident and whose B1 CRC equals the
server's.

Sizes and time **[EST]**: the join image is about 14 KB of sectors, 88 KB
of walls and 90 KB of sprites on the largest BloodBath map (CPBB04: 358
sectors, 2,742 walls, P = 2,048). Its difference from B0 is the game's map
start plus play so far; the measured save deltas against B1 (`n64-save.md`
3.4, the whole game stream) are 0.7-1.4 KB on E1M1 and 8-40 KB on heavy
maps; against B0, add the map start's changes, guessed at 1-4 KB.
Expect 2-6 KB on BloodBath maps, up to 40 KB on heavy co-op maps (2-34
fragments). Time on the N64: map load and the thin map start (no game
start: well under the save path's 574 ms of base rebuild, which includes
`game_map_start`), decode about 30-60 ms, install about 20 ms: **under a
second**. The SC64 drops a downstream packet the N64 leaves unread for
1 s (report 3.4), but the bridge never loses one on the USB hop: it keeps
one frame outstanding until the client's next upstream frame acks it,
re-sends it after a flush, and queues later messages (NetLink,
`docs/design/net.md`). So JOIN_DATA survives a load of any length; only
the UDP hop is lossy. LOADING is for the server (hold frames, longer
timeout), not for the link.

The save codec is reused because the join is the one place where a large
byte image is moved once, while the client is loading anyway. Per-tick
frames do not use it: its bit-wise range decoding is too slow for every
tick and frames are small.

### 8.2 Map change

When the server's game stops the level (`game_stop_info`: EXIT, RESTART,
EPISODE_END), the server loads the next map and starts it, and sends a
reliable **MAPCHANGE** (map name, match settings, reason) in its last
frames of the old map; clients run 8.1 from step 2 with the new map,
keeping their slot. MATCH_END (D23 frag or time limit): a reliable
**MATCHEND** with the final global record; clients show the match-end
screen from it; after 10 s the server calls `game_new_match` with the same
settings and changes map as above. Players keep their slots and names.

### 8.3 Disconnect and timeouts

| Event | Server | Client |
|---|---|---|
| BYE | `game_net_player_slot(slot, 0, NULL)`, the empty name to all, slot free | to the title |
| no CMD for 2 s | the slot's input is zero (substituted); flag in the global record ("connection problem" next to the name) | |
| no CMD for 20 s (60 s while LOADING) | as BYE, DROP "timed out" | |
| no FRAME for 1 s | | "connection problem" overlay; prediction runs on at most 16 usercmds past the last frame, then holds |
| no FRAME for 15 s | | to the title, "server not responding" |
| reconnect by the link within 20 s (NetLink's token) | same slot; the client model is reset | a new join (8.1 from step 1) without reloading the map if it is the same: base B0 read again from the cart |
| DROP | | to the title with the reason |

## 9. Engine interface

### 9.1 Layers

```
game (thin mode on the client)      game_net_* (10)
engine/net/qw: client and server    b64_qw_*  (this document, net-qw-api.h.txt)
engine/net link                     b64_net_* (NetLink, docs/design/net.md)
plat/n64 SC64 driver | plat/host UDP and loopback
```

The QW layer is shared by the N64, the PC client and the server; the
server parts (visibility, client models, encoding) are built only into the
host build.

### 9.2 Client API

| Call | When | Does |
|---|---|---|
| `b64_qw_client_start(const b64_qw_join_t *)` | after the link's session is up | SERVERINFO, load, JOIN, install (8.1); returns when READY was sent or on failure |
| `b64_qw_client_receive()` | each loop, after `b64_net_pump` | reads datagrams, applies frames (9.3), events, reliable messages |
| `b64_qw_client_cmd(const game_input_t *)` | each client tick | stamps, predicts (`first` 1), queues, sends CMD |
| `b64_qw_client_view(game_view_t *)` | after `game_view` | adds the display offset (6.4) |
| `b64_qw_present_begin()` / `_end()` | around the frame's drawing | interpolated sectors and walls in, exact back (7.2) |
| `b64_qw_view_sprites(spritetype *, int32_t count)` | by the renderer, before `game_view_sprites` | interpolated positions into the copies (7.2) |
| `b64_qw_client_state()` | any time | loading, playing, interrupted, dropped (and why) |
| `b64_qw_client_stats(b64_qw_client_stats_t *)` | scene end, tests | the metrics of 11.3 |
| `b64_qw_client_stop()` | leaving | BYE |

### 9.3 Where frames touch the world tables

Only in `b64_qw_client_receive`, between ticks, never while drawing,
predicting or inside a game call. Order within a frame:

1. `game_net_unview()`: the game removes what its view code wrote into the
   tables (the lighting wave's shade and pal offsets, `blood-view.md`
   3.1), so the frame's values are written over clean tables.
2. Sectors (heights, then display fields), walls (points with
   `build_wall_moved`, then the rest).
3. Sprite removes (`build_net_sprite_clear`), then places and updates in
   index order (`build_net_sprite_set` for a new sector or status, at the
   key's place), then field writes.
4. Extras to the game (`game_net_set_*_extra`), records
   (`game_net_set_move_record`, `game_net_set_hud_record`,
   `game_net_set_global_record`).
5. Interpolation samples recorded (7.2).
6. Events: reliable in order, then transient; SND after the positions are
   written (3D sounds use them); `game_net_event` for game events.
7. World hash check (4.7), reconciliation (6.3).

### 9.4 Additions to `b64/build.h` (engine/world; header owner's call)

- `build_net_reserve(int32_t first_local)`: after binding: slots below
  `first_local` belong to the network; `insertsprite` hands out only
  slots from `first_local` up; the reserved slots start present or absent
  as bound.
- `build_net_sprite_set(index, sectnum, statnum, key)`: make reserved slot
  `index` present in `sectnum`'s chain at the position its key gives and
  in `statnum`'s list, or move it there; keeps the passive per-sector
  lists.
- `build_net_sprite_clear(index)`: unlink it; absent.
- `build_net_relink(const uint8_t *present, const uint32_t *keys)`: after
  a join image is written: rebuild every list from the present bits, the
  keys (chain order) and the stored `sectnum` and `statnum`.
- The host build's list checks learn "absent" (a reserved slot in no
  list).

### 9.5 RAM on the N64 client: the `game state` row per mode

**Requirement (user, 2026-12-03): online play adds no row.** The thin
client's network memory lives in the `game state` row (256 KiB,
`architecture.md` 4.1; `pools.def` row `state`), which thin mode does not
fill with the simulation.

**Mechanism: the row's existing bump allocator and reset**, nothing new.
The row is carved at boot like every row (`mem_boot_carve`); today the
game fills it through `eng_game_state_alloc` (= `b64_mem_alloc` on
`B64_MEM_state`). The row's contents are chosen per mode at the one point
where the mode can change, the map load that starts a match or a join:

| Mode | At that map load | Row contents |
|---|---|---|
| **local** (single player, split-screen match, and the server) | as today; only if the row holds thin-mode contents: `b64_mem_reset(B64_MEM_state)` and `game_set_mode(GAME_RUN_LOCAL)`, in which the game allocates its full state again (what `game_init` allocates today) | the game's full state (235,858 B measured on CP09) |
| **online client** (thin) | `b64_mem_reset(B64_MEM_state)`; the engine allocates its net part (sized by the map: P, C, sectors); `game_set_mode(GAME_RUN_THIN)`; then `game_net_thin_map_start`, in which the game allocates its thin state with `eng_game_state_alloc` | the net part, then the game's thin state |

In thin mode the row is reset at every map load (join and map change):
the client carries nothing across maps, the server sends it. In local mode
it is never reset between maps (co-op and the campaign carry player state
across maps), only when the mode changes back. The danger of a reset is a
live pointer into the row: the game keeps none across `game_set_mode`, and
its `game_init` allocation can be run again after a reset (`blood-net.md`
5); the engine keeps none outside the net client.

**Row split in thin mode** (engine part [EST], game part from
`blood-net.md` 3-5):

| Part | Bytes | Basis |
|---|---:|---|
| entry keys, (P + C) x 4 | 8,192 | P = 2,048 (D16), C = 0 (Blood's `client_sprites`) |
| sector reference boxes, 12 B per sector | 4,296-9,456 | 358 sectors (CPBB04) to 788 (largest map) |
| interpolation samples: 192 sprites x 3 x 16 B, 64 sectors x 3 x 12, 128 walls x 3 x 8; slot-to-sample map (P + C) x 1 | 16,640 | 7.2 |
| usercmd ring 32 x 20; predicted move records 32 x 120; predicted positions 32 x 16 | 4,992 | 6.3 |
| one received datagram, one CMD being built: 2 x 1,200 | 2,400 | 2 |
| frame and ack ring, event window, reliable state, statistics | 1,024 | 4.1, 4.6 |
| **engine net part** | **37,544-42,704; reserved 48 KiB** (49,152: the rest is margin for the interpolation caps and the PC client's 2-frame rate) | |
| game: trigonometry, the player table (the records' contents and the local player's predicted state), the weapon animations, per-sprite velocity, hit and sound tables, the extras | **about 110 KB** | `blood-net.md` 5 |
| **total in thin mode** | **about 158 KB of 262,144 B** | |

The engine allocates its part first at every thin map load, so the
game's thin state follows it at a fixed offset. About 100 KB of the row
stays unused in thin mode (rows do not lend to each other). Option A of
4.1 (the report's 40-75 KB, a frame ring) would also fit; C is chosen for
correctness under loss and for simplicity, not for RAM.

In the `map` row the thin client keeps the game's extension and lighting
tables (about 67 KB on E1M1, `blood-net.md` 5) and allocates none of the
simulation's other per-map tables (no `game_map_start`); with C = 0 the
sprite table is the map pack's P slots, as in local play. So the `map`
row needs no more than in local play [INFERENCE from the CP09 breakdown
in `architecture.md` 4.1].

What else the thin client needs: the `map` row (tables for drawing and
prediction); `game resources` (the weapon animations, the trigonometry
and surface tables movement reads; the row is loaded at boot); the
`tiles`, `render`, `audio`, `lists`, `gpu`, `io` rows unchanged; the
`code` row: the AI family units of D18 are not loaded (the thin map start
does not ask for them), which leaves frames for the `net` code unit.

Code: client decode, apply, prediction harness, interpolation and events
about 15-20 KiB of text **[EST]**, a `net` code unit resident during
online play (4-5 frames of 4 KiB), plus the `save` unit during the join
only. The game's thin-mode code is in the game's units.

CPU per client tick on the N64 **[EST]**: receive and apply 0.2-0.5 ms
typical, 2-3 ms at a full 1,200 B frame of places; reconciliation 0-6 ms
(6.3); interpolation under 0.3 ms; the driver 0.04 ms (report 3.3). No
`game_tick` (5-84 ms in local play).

### 9.6 Server (host)

`engine/net/qw` server part, host build only:

| Call | Does |
|---|---|
| `b64_qw_server_start(const b64_qw_server_cfg_t *)` | slots, rates, the match; carves the client models at start for the map pack maxima |
| `b64_qw_server_tick()` | one tick: receive, usercmds into the game's input array, `game_tick`, events, frames |
| `b64_qw_server_stats(int32_t client, ...)` | metrics (11.3) |

The server is the host build in local mode: its `game state` row holds the
game's full state as in local play, and its pools are the cart's
(`architecture.md` 4.1: the host carves the same rows at the same sizes),
so the simulation meets the same limits as on the cart. The server's own
memory is not a pool row and has no N64 limit: the host-only server code
allocates it once at server start, before the first map, sized by the
slot count and the world maxima: per client, per networked field of every
sector, wall and sprite slot, the last carrying frame (u16) and the
carried value (for 4,096 sectors, 16,384 walls and 16,384 sprites,
`build-world.md` Limits, about 2.5 MB per client, 20 MB for 8); the
previous-tick copy of the tables (about 1.4 MB at those maxima); the event
queues; the join images (a few hundred KB each, for a join's duration).
The cart never links this code.

## 10. Game interface

The interface is committed: the online section of `include/b64/game.h`
(`GAME_NET_PLAYERS_MAX`, `game_net_layout_t`, `GAME_RUN_*`,
`GAME_NET_EV_NAME` and the `game_net_*` and `game_set_mode` calls) and
`eng_net_origin` with `ENG_NET_ONLY` in `include/b64/eng.h`. The header
comments give each call's semantics; what Blood provides behind them
(measurements, record sizes, extras, the answers to G1-G16) is
`docs/specs/blood-net.md`. Nothing here assumes how the game is written.

### 10.1 Who calls what

| Call | Side | When |
|---|---|---|
| `game_net_layout` | both | at boot; compared at the join (8.1) |
| `game_net_move_record`, `game_net_hud_record`, `game_net_global_record` | server; client (move record only) | server: after each tick; client: after each first prediction, for the desync check (6.3) |
| `game_net_sprite_extra`, `_sector_extra`, `_wall_extra` | server | once per tick for items that may be sent |
| `game_net_player_sprite` | both | visibility (5), the local player's copy (7.2) |
| `game_net_player_angle` | both | client: the usercmd's angle (3.2); server: angle restoration (3.4) |
| `game_net_player_slot(player, active, name)` | server | after `game_map_start` (0 for every empty slot), at READY (1), at BYE and timeouts (0) |
| `eng_net_origin(player, flags)` | the game, on the server | around its own movement sounds (flags 0) and its sounds for one player (`ENG_NET_ONLY`) |
| `game_set_mode` | client and back to local | after the engine reset the `game state` row (9.5) |
| `game_net_thin_map_start(map, match, player)` | client | every map load in thin mode, instead of `game_new_match` and `game_map_start` |
| `game_net_set_*` | client | while applying a frame (9.3, step 4) |
| `game_net_unview` | client | before applying a frame (9.3, step 1) |
| `game_net_predict(player, cmd, first)` | client | each usercmd (first = 1) and each replay (first = 0) (6) |
| `game_net_event` | client | reliable game events; v1: names (4.6) |
| `game_net_client_tick(tick)` | client | once per client tick after prediction; `tick` = the server tick the view shows (view clock, shake, roll) |
| `game_view`, `game_view_sprites`, `game_draw_2d`, `game_match_stats` | client | as in local play, reading the tables, records and extras |

In thin mode the engine never calls `game_new_match`, `game_new`,
`game_session`, `game_map_start`, `game_tick`, `game_save`,
`game_save_sink`, `game_load` or `game_state_hash`. The server runs the
game as in local play (`game_new_match` with `players` = the slots,
`game_map_start`, `game_tick`, `game_stop_info`) plus the server calls
above.

### 10.2 Blood's layout (`blood-net.md` 3, 4, 5)

| Field | Value |
|---|---|
| `move_bytes`, `hud_bytes`, `global_bytes` | 120, 164, 224 |
| `sprite_extra`, `sector_extra`, `wall_extra` | 4, 12, 0 |
| `tags` | 0 (sector and wall tags never change in play) |
| `excl_sprite` | `yvel`, `zvel` |
| `client_sprites` | 0 |
| `oneshot_buttons` | use, item and weapon selection, holster, centring, the 180-degree turn, last weapon, inventory hotkeys (`weapon` is cleared too) |
| `strip_buttons` | pause, restart |

### 10.3 What stays the engine's

Visibility, the item tracking, coding, budgets, the apply path, the entry
keys, interpolation, smoothing, sound and message events, player names,
join and map change. The game never sees frames, items or ack state.

### 10.4 Questions still open for the game side

G1-G16 are answered in `blood-net.md`. Remaining:

| # | Question |
|---|---|
| N1 | Can `game_view` be called for the local player outside a drawn frame (twice around a replay) without side effects, so the engine can smooth eye-height corrections (6.4)? |
| N2 | v2 carrier extrapolation (6.2): which sector-extra velocities give a carrier's per-tick move, and may prediction move the player by it? |

## 11. Test plan

### 11.1 Harness

- **Processes**: one server and N clients as separate host-build processes
  (`--server`, `--client --slot k`): the engine and game keep their state in
  globals, so two clients cannot share a process. A test client draws
  nothing by default (`--draw` for picture checks) and reads its usercmds
  from a route (the existing route VM gives `game_input_t` per tick).
- **Impairment relay**: a host process between the clients and the server
  on the loopback link (UDP on 127.0.0.1, NetLink's host back end): fixed
  latency, jitter (uniform or a recorded trace), loss (independent and
  bursts of 2-10), duplication, reordering; seeded, logged.
- **Server replay**: the server writes every usercmd it used per tick;
  replaying the log through `game_tick` without clients must give the same
  `game_state_hash` every tick (the server stays deterministic).
- **N64**: one client in ares (`ARES_SC64=1` with the bridge on FIFOs,
  report 3.7) against the host server, through `test/run/ares.sh`; a second
  stage on the M64 with an SC64.

### 11.2 Tests and their pass conditions

| Test | Setup | Pass |
|---|---|---|
| exact-1 | 1 client, no impairment, the E1M1 and CP09 sessions of `blood-net.md` 1 in co-op | world hash equal at every check; prediction exact on at least the measured share (E1M1 82.67%, CP09 84.63%) and every miss on a tick where the server's log names one of the outside causes of `blood-net.md` 1 |
| exact-4 | 4 clients, BloodBath BB1 and CPBB03, routes with every weapon, 20,000 ticks, no impairment | world hash equal at every check, every client; prediction exact on at least 95.70% of BB1 player ticks |
| loss | as exact-4 with 50/100/200 ms latency, 20 ms jitter, 1/5/20% loss, bursts, 1% duplication and reordering | zero world-hash mismatches; every dirty item delivered within (its class's) bound after the loss stops (11.3) |
| desync control | as exact-1; at tick 500 the client changes one sprite's `x` by 1 behind the apply path; separately, the game's prediction made wrong by one unit | the world hash fails within 30 ticks; the prediction counter records the mismatch at that tick; without the fault, both stay clean (negative control) |
| budget | a scene with an explosion and gib storm in view (worst case) at one frame per tick | no frame over 1,200 B; near sprites never deferred; all deferred items delivered within 10 ticks after the storm |
| join | a client joins at tick 1,000, 5,000 and 15,000 of a running exact-4 match | world hash equal at the first check after READY; join payload bytes and time logged |
| map change | an exit in co-op and a MATCH_END in BloodBath | all clients rejoin; hashes equal after |
| timeouts | client killed, client paused 3 s, link cut 10 s and restored, server killed | the table of 8.3 |
| angle | as loss with 20% loss in bursts and a route that turns every tick | after each substituted run the server's angle equals the client's predicted angle at the first real usercmd (3.4) |
| N64 | 1 ares client + 3 host clients, BB1, 5,000 ticks | hashes equal; per-tick decode/apply/predict times and the `game state` row's peak in thin mode (at most 158 KB expected) logged; frame time within the 50 ms gate |

The prediction floors (exact-1, exact-4, exact-4-oracle) are judged on the
exact share of every client's player ticks pooled, as `blood-net.md` 1
measured them (BB1: 95.70% of 12,000 player ticks, 4 players x 3,000
ticks); each client's own share, raw and excluding carrier ticks, is
reported beside the pooled one (Main, 2026-12-04). On BB1-DM4 replaying
only on a miss (422fc6a) costs 5 to 19 exact ticks per player: player 0
95.36% against 96.00% before, pooled 97.09% (a trade Main accepted).

exact-1, exact-4 and exact-4-oracle also fail on a duplicate sound start
(2026-12-04). The harness sets `B64_QW_SNDLOG=1`: the server logs every
start the game makes per client (`qws-snd`: sent with its sequence number,
or skipped by origin or distance, with its voice model's count of the same
owner and effect already on) and every SNDCTL (`qws-sndctl`); the client
logs every start and stop request of its voice table with the path that
made it (server event, reliable, prediction, replay, client tick, join,
other) and the same count (`qw-snd`), and each loop it kept
(`kind=loop-kept`). Duplicates (`net_qw_lib.sound_starts`): an event
started twice, a server-path start the server never sent, a predicted own
sound the server also sent (a start of the same effect sent within 4
ticks, unless the server made it with another client as its origin: that
is the other player's own sound, sent to this one as theirs; 2026-12-05,
BB1-DM4 client 3 had a misprediction 3 ticks after another player's own
movement sound and was counted as an echo), a sound from a replay, a start from any other
client path, and a looped start while that owner's loop of that effect
still plays. Also failed: a start the client made before a stop or end of
loop of the same frame that the server made before the start. Kept loops
and the server's looped restarts without a stop are counted, not failed;
a dropped log line fails the check.

A predicted own sound the server never made (no start of that effect with
this client as origin within 4 ticks) is a misprediction: heard once, but
heard. Each client's count and rate per 1,000 predicted own starts and
the pooled rate are reported, with two bounds (Main, 2026-12-05). Pooled
per case over every client's predicted own starts, as the prediction floors
are judged: at most 30 per 1,000 (measured worst pooled 3 of 229 = 13.1
on BB1-DM4 at ddf9b07, x2 = 26, rounded up). Per client: at most 4 per
case (measured worst 3), so one client going bad still fails. Measured on
the 20 exact-* results of 7851dbc and ddf9b07 (72 client runs of 36 to 76
predicted starts each): 0 in 69 runs, 1 of 57 twice (CPBB03-DM4), 3 of 76
once (BB1-DM4 client 3). A per-client rate bound does not work at these
sample sizes: one event in 57 is 17.5 per 1,000.

The sound listener online: the thin game runs no tick that sets it, so the
client sets it at each usercmd tick's start (`eng_snd_listener`: the own
body sprite's x, y, z and angle, which is what local play's listener
measures at the tick's start). Before this every 3D voice of an online
client took its gain from the map origin (the user, M64, 2026-12-04:
"non-ambient sounds much quieter"; host E1M1: median 3D gain 32 against
400 locally, mean 38 against 488). The `gain` test plays the exact-1 E1M1 client route online
and the same route locally (`B64_SND_GAINLOG=1`: an `snd-gain` line per
start with its gains and the listener count) and fails when an online 3D
start has no listener or the median or mean 3D gain differs from local
play's by more than 15% (fixed: 400 / 400 and 517 / 488; the negative
control, the listener call removed, fails both).

### 11.3 Metrics (per client, logged at the end and as a time series)

- bytes per tick down and up: mean, 95th percentile, maximum; frames cut by
  budget; items deferred per class and their worst delay in ticks;
- prediction: share of usercmd ticks where the move record and position
  equal the server's (substituted ticks apart); position error at
  reconciliation (50th, 95th percentile, maximum); snaps; replays per
  frame;
- world-hash checks and mismatches (must be 0); refreshes requested;
- usercmds substituted, late, dropped; slack distribution; render delay D;
- events: transient dropped as stale, reliable bytes queued (maximum);
- join: payload bytes, fragments resent, time from SERVERINFO to READY;
- server: microseconds per tick for visibility, tracking and encoding per
  client; client (ares): microseconds per tick for receive, apply,
  reconcile, interpolation; the `game state` row's peak bytes, engine part
  and game part.

## 12. Work split and order [EST]

| Side | Part | Lines |
|---|---|---:|
| engine | server: visibility, per-client tracking, priority and budget, encoder, event capture of the services, usercmd queue and substitution | 2,500-3,500 |
| engine | client: decoder, apply path, entry keys, `build_net_*` in engine/world | 1,200-1,800 |
| engine | prediction harness, reconciliation, smoothing, interpolation, render hooks | 800-1,200 |
| engine | join (image, codec reuse, fragments), map change, timeouts, the `game state` row per mode | 800-1,200 |
| engine | test harness: impairment relay, multi-process runner, replay log, metrics | 1,000-1,500 |
| **engine total** | | **6,300-9,200** |
| game (`blood-net.md` 7) | the prediction flag in the shared movement code | 250-350 |
| game | records and extras | 450-600 |
| game | thin mode | 300-400 |
| game | player slots, names, sound origins, the angle | 150-250 |
| game | tests | 400-500 |
| **game total** | | **1,550-2,100** |

About **four fifths engine, one fifth game**. The game side's answer to
G1 (prediction is its own movement code behind a flag, measured) removed
most of the risk the first draft gave it.

Order: (1) server with one spectator client: frames, tracking, apply path,
world hash, join (the report's N5 "spectator" stage; the game needs only
the layout, extras and records as zeros, and thin map start); (2) records
and the HUD; (3) prediction and angle restoration; (4) events with origins,
interpolation polish, budget tuning against the metrics; (5) N64 on ares,
then M64 and SC64.

## 13. Open points for Main

- The `game state` row per mode (9.5) uses the row's existing reset; the
  row's line in `architecture.md` 4.1 should say what it holds in thin
  mode.
- The `build.h` additions (9.4) need the header owner.
- Online matches use `GAME_NET_PLAYERS_MAX` 8 (`game.h`); split screen
  keeps `GAME_PLAYERS_MAX` 4. `eng_msg_to` takes 0..7 online.
- `eng_net_origin` is declared but not defined: the game's calls to it
  link only when the engine side defines it (a no-op in local play is
  enough until the server exists).
- The `net` code unit's frames during online play.
- The PC client's word size: this protocol is byte-order and word-size
  free; the game records must be too (10.1).

## 14. As built (m8-netengine, NetEngine, 2026-12-03)

Where the implementation differs from or adds to the sections above. The
code is the reference; these are the decisions a reader of 1-13 needs.

**Files.** Shared coder `engine/net/qw.h`, `qw_bits.c`, `qw_wire.c`,
`qw_world.c` (test: `make qw-unit`); client `engine/net/qw_client*.c`,
`engine/world/net_lists.c` (`build_net_*`), resident entry points in
`engine/net/net.c`, the online loop `b64_play_online_*` in
`engine/test/trace.c` (test: `qwc-loop` in `make unit`); server
`engine/net/qws_*.c` and `plat/host/server.c` (host only); direct UDP
transport `plat/host/net.c` (`B64_NET_UDP=HOST:PORT`, the bridge's
session in-process; the PC client and the host test clients use it);
relay `tools/net/relay.py`; harness `test/run/net-qw.py` (`make net-qw`);
front end: MULTIPLAYER > ONLINE in the main menu, `b64-pc --connect`.

**Wire (4.3) details.**
- `picnum` and `overpicnum` are escape-coded (w 15, F 16), so a negative
  tile number survives.
- A list section's items each follow a 1 bit; the section ends with a 0
  bit (no counts). The records section is the flagged records in the
  order global, move, HUD.
- A sprite place carries no masks (every field but `excl_sprite`, every
  extra byte). In a sprite item the sector group comes first, then the key
  (`zv` against the key base), then the position against the box of the
  sector the receiver will have.
- CMD has a 4-bit flags field after the acks: ack valid, refresh request,
  rate. JOIN carries the client's R_v (`reach`) in place of a wanted
  tick; the server picks T_j.
- SERVERINFO's content id is the CRC-32 of the pack's whole file table;
  `b0_crc` is the CRC-32 of the B0 image (`qw_image_xor` of the tables as
  the map load binds them, present = statnum != MAXSTATUS, key = slot,
  extras and engine state zero); B1 is not offered.

**World hash (4.7).** Geometry fields of every sector and wall (display
and tag fields never: the client cannot know the server's visible set),
and every non-excluded field of every present reserved slot with its index
and key, at natural width, little endian. The server sends it only on a
frame that carried every field not known clean, so the client's tables
then equal the server's world in those fields.

**The own player sprite.** Frames write it into a shadow of the server's
sprite (with its key); the table holds the prediction. The hash uses the
shadow; reconciliation restores the sprite from the shadow (relinked by
key when the sector differs) before a replay.

**In-flight rule (4.1, changed).** Re-sending every field whose last
carrying frame is not yet acknowledged keeps every field dirty for a whole
round trip, so with a round trip above one frame nothing ever became clean
and frames stayed full. As built, a field whose current value is already
in a frame still in flight waits until that frame is known applied (clean)
or known lost (dirty again, sent); frames that carry the world hash send
everything not clean. Correctness is unchanged: a field's value on the
client is still either known or about to be resent.

**Client code placement (cart).** Unit `net` holds the link, the QW
client, `build_net_*` and the game's `net.o` (`docs/design/net.md` 8).
`game_set_mode` and `game_net_thin_map_start` run game unit code
themselves, so resident code calls them through pointers into the loaded
unit (net.md 8, Main's conditions).

**Priority classes (4.4, changed; m8-netengine-server 81a7c61).** Sprites
with a passive status (`build_sprite_status_passive`, the game's effects)
inside the prediction region go in class 4, not class 2: they never
block and prediction never reads them. So 11.2's "near sprites never
deferred" holds for class 2 (blocking near sprites, geometry) and the
records of class 1; near effect sprites may be deferred like any other
in-set sprite. Classes 1-2 are never deferred by a smaller `--frame-bytes`:
a frame whose classes 1-2 alone exceed it goes over that budget, up to
the 1,200 B cap (`over_budget` in `qw-server-cost`).

**Conditional replay (6.3 step 2, changed; m8-netengine-replay).** The
region condition is gone: an exact frame keeps the predicted chain
whatever the frame changed near the player, and the replay runs only on a
miss or when the comparison cannot be made (no prediction for `U`,
substitution, the angle restoration after one, refresh, own body placed or
switched, an own-sprite field other than the counted ones, usercmds held by
8.3). `qw-client-stats` counts the usercmds not replayed
(`replays_skipped`). Measured against c2a576e on the same host: hashes
equal everywhere. E1M1 exact-1 2,806 against 2,811 exact of 2,998 ticks
(the 5 extra misses fall in fights, where a monster or door moved after
the kept chain was predicted; the next frame replays). BB1 exact-4 at
3,000 ticks: one slot 2 ticks lower, three identical. Replays per client
1,800-2,300 down to 45-161 on the host; on ares (net-qw.py n64, one run
each) 4.87 down to 1.49 per applied frame and `us_reconcile_avg` 3,089 us
down to 1,153 us. Keeping the old region rule without passive sprites
restored the host share exactly but left 4.26 replays per applied frame on
ares: BB1's other players are inside the region almost every frame.

**Usercmd lead at long round trips (3.3, changed).** The slack counts a
usercmd that arrived too late to be used (the server still substitutes
it): before, only used usercmds moved it, so with every usercmd late the
slack fell to -32 (no feedback) and the client never caught up. The
client keeps the estimated server tick each usercmd was made at; a frame
gives the round trip as its tick minus that estimate for its newest
usercmd (tick + slack). The lead's upper bound against the estimated
server tick is that round trip + 12 (the estimate lags the server by half
a round trip, and the usercmd arrives half a round trip later), not 12.
loss lat200-loss1 at 5,000 ticks: late usercmds per client about 4,415 to
48-51, all within the first 53 ticks (the lead catching up after the
join); lat50-loss1, two runs each: late usercmds (all clients) 20 and
149 before, 68 and 93 after, after the change all within the first 34
ticks.

**Adaptive usercmd redundancy (3.3, changed).** 12 usercmds per CMD
while the client sees loss, else 4; the server counts recovered copies
apart from late ones. 100 ms, bursts of 2-10 datagrams, 20,000 ticks,
after convergence (per client): burst5 lost 0.0-0.05%, substituted
1.6-1.9%, nearly all of it recovered; burst20 lost 0.21-0.47% (with 4
usercmds: 7.7-10.6%), substituted 7.7-8.0%, late at most 0.005%. A
recovered usercmd is still substituted: copies help only within the
slack, and the slack (1 to 1 + jitter) is shorter than most bursts.
Independent 20% loss at 100 and 200 ms: substituted at most 0.13%, lost 0.

**N64 on the merge-ready head (e0b830a, NetEngine4, 2026-12-04).** Code
placement on the cart: the server (`qws_*.c`) is host only and the
cart link drops the shared coder's server writers (`qw_frame_begin`,
`qw_put_*`, `qw_info_write`, `qw_cmd_read`, ...). Unit `net` is 52,499 B,
13 pages of 4 KiB: link (`net_link`, `net_scene`, the SC64 transport)
9,979 B, shared coder 14,016, client (`qw_client*`, `net_lists`) 21,828,
the game's `net.o` 6,676. Code pool in play: 17 frames of 32 online (net
13, bake 3, mp 1; peak 25 while the front and save units are loaded
beside it at the join), 6 in local split-screen play of the same pads
(peak 13). `net-qw.py n64`, BB1, 5,000 ticks, three runs: hashes equal
everywhere; apply 2.3-3.0 ms per applied frame, reconcile 0.18-0.48 ms
(4.7 ms before the conditional replay), interpolation 0.27-0.36 ms;
row peak 168,640 B. Play-window period mean 33.4-34.7 ms; worst 41.8
ms (50,000 us server tick) and 35.3 ms (70,000) pass the 50 ms gate,
55.8 ms (65,000) fails it in 4 of 166 windows, all render-bound
(frame_us 37-47 ms). Ares never runs the cart at the server's rate on
this host: at 50,000 us the cart applied 3,931 frames of 5,150 server
ticks (14.1% of its usercmds never arrived, 0.24% late); at 65,000 and
70,000 it ran ahead, merged pad samples and left early (21-23% of its
due ticks substituted, 0 late); the host clients lost and delayed none.
Sprites in view (one frame each 30 ticks, scratch instrumentation):
online one view p50 42, max 224, render p50 13.6 ms; local 4-player
split-screen of the same pads, four views summed, p50 107, max 532,
render p50 34.7 ms, period mean 51.2 ms with 91 of 164 windows over 50 ms
(their sprites mean 184 against 114). Online play costs less than local
split-screen on the same match; its slow windows are the renderer's, as
in split-screen.

**Not built.** The "connection problem" flag in the global record after 2 s
without usercmds (the game has no call to set it; the input is zeroed as
designed). The 11.2 rule that every exact-1 miss falls on a tick where
the server names an outside cause (the game logs no causes).
