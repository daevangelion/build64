# Design: online play, the link (D26 milestone 1)

Status: milestone 1 (NetLink, 2026-12-03, branch `m8-netlink` from
128745a). Decision: architecture D26. Research:
`$B64_WORK/evidence/net/REPORT.md`. What travels inside the link (usercmds,
snapshots, events, join) is `docs/design/net-qw.md` (NetDesign); this
document is the transport under it: the N64's SummerCart64 (SC64) USB
driver, the PC bridge, the dedicated server's skeleton and the milestone
test.

```
 N64 (cart or ares)            PC with the SC64 on USB              server host
 code unit `net`               tools/net/bridge.py                  b64-server
 frames <-- SC64 USB 0x40 -->  frames <-> datagrams  <-- UDP -->    30 Hz authority
 host build: same frames over a local socket to the same bridge
```

## 1. Pieces

| Piece | Code | Residency |
|---|---|---|
| API | `include/b64/net.h` | |
| Link frames, send/receive | `engine/net/net_link.c` | unit `net` |
| Resident entry points (pump, QW client calls) | `engine/net/net.c` | resident |
| Cart transport, SC64 registers | `plat/n64/net.c` | unit `net` |
| Host transport, local socket | `plat/host/net.c` | host only |
| Bridge | `tools/net/bridge.py` | PC |
| Server | `plat/host/server.c` (`make server`: `BUILD_DIR/host/b64-server`) | host only |
| End-to-end runner | `test/run/net.sh host|ares`, `make net-host` | |
| Scenes | `test/scenes/net-link.route` (cart, 3,000 ticks), `net-link-host.route` (host, 900): the front end's JOIN SERVER; the server's game `net-qw-server-e1m1.route` | |

Unit `net` is 6,761 B of text and rodata at `-Os` (link 1,891, scene
3,186, SC64 transport 1,684): two 4 KiB code frames. Resident: three entry
points and the unit's row. The `B64_GAME=blood B64_TEST=1` image went from
711,832 to 711,880 B (+48 B; text +672, data -720 from the layout's data
pads), 824 B under the 696 KiB row. The unit's writable state is two
pointers and the transport's 48-byte register state; its buffers are the
caller's (`B64_NET_ARENA`, 6,640 B; the scene takes 7,872 B of the map row,
unused in a scene without a map).

## 2. N64 <-> bridge: frames on the USB hop

### 2.1 Carrier

One frame is one SC64 USB packet of datatype `0x40` (`B64_NET_USB_TYPE`;
the deployer owns 0x01-0x05):

- N64 -> PC: the N64 command `M` (USB_WRITE) sends it; the PC reads
  `"PKT" 'U' | length BE32 | datatype u8 | length BE24 | frame`.
- PC -> N64: the PC writes `"CMD" 'U' | datatype BE32 | length BE32 |
  frame` (no answer); the N64 sees it pending (`u`) and reads it (`m`).

Every frame ends in a CRC-32 (IEEE, `b64_crc32`, Python's `zlib.crc32`) of
its header and payload, big endian (`B64_NET_FRAME_CRC`, frame version 2
since m8-link-hw). USB bulk transfers are checked by the USB link itself,
but that covers neither the SC64's buffer nor the cart's copy out of it:
the CRC is checked end to end, by the cart on every downstream frame and
by the bridge (and the host's in-process bridge) on every upstream one.
A frame that fails is dropped and counted (cart `crc_bad_in`, status
words; bridge `crc_bad_up`): downstream the bridge resends the frame no
acknowledgement came for (2.3), upstream the layer above carries its
usercmds redundantly (net-qw.md). A cart frame that fails is first copied
once more from the SC64 buffer (3.3), which tells a copy taken too early
(`crc_fixed_in`) from damage on the way. A frame is at
most `B64_NET_FRAME_MAX` = 4,080 B, header and CRC included: one half of the SC64's
8 KiB buffer, and with the 12-byte `CMD` header one atomic pipe write to
ares (PIPE_BUF 4,096; ares reads the header in one `read` and drops a
short one).

### 2.2 Frame

| Offset | Size | Field |
|---|---|---|
| 0 | 1 | frame version, 2 (`B64_NET_FRAME_VERSION`; the UDP datagrams keep `B64_NET_VERSION` 1) |
| 1 | 1 | kind: 1 HELLO, 2 DATA |
| 2 | 2 | seq (BE), this direction's frame number |
| 4 | 2 | ack (BE), the newest frame seq received from the other side |
| 6 | 2 | length (BE) of the payload |
| 8 | length | messages: each a BE16 length (1..1,200) and its bytes |
| 8 + length | 4 | CRC-32 (BE) of bytes 0 .. 8 + length - 1 |

- HELLO goes N64 -> PC when the client opens the link (seq 0), and again
  every 30 ticks until a first frame arrives, because a bridge started
  later, or one whose reset purged the SC64, never heard the first. The
  bridge then forgets the previous client's frames (a reset console starts
  over), rejoins the server and answers with a LINK message. A DATA frame
  from a client the bridge has not heard HELLO from counts as one.
- DATA carries any number of messages. The N64 numbers its DATA frames
  from 1. The bridge starts its numbering at a random value and continues
  it across HELLOs, so a frame of an earlier session still in the SC64
  never carries the seq of a new one.
- A message is the unit the layers above see: at most `B64_NET_MSG_MAX` =
  1,200 B, one UDP datagram's payload at the server, never split. Byte 0
  is its kind: net-qw.md owns 0x01-0x6f and 0x80-0xef; the link owns 0x00,
  0x70-0x7f, 0xf0-0xff:

| Kind | Direction | Bytes | Content |
|---|---|---|---|
| 0xf0 LINK | bridge -> client | 8 | state u8 (0 no server, 1 connecting, 2 joined), client id BE16, session token BE32 |
| 0x70 PAD | client -> server | 9 | milestone test usercmd: client tick BE32, buttons BE16, stick x, y |
| 0xf1 STATE | server -> client | 22 | milestone test snapshot: server tick BE32, newest PAD tick received BE32, ack mask BE32 (bit k: tick newest-1-k received), state hash BE64, flags u8 (1: this tick reused the last input) |

### 2.3 Flow control

- **Downstream:** the bridge keeps at most one frame outstanding. It sends
  the next when an upstream frame's ack equals the outstanding seq. While
  one is outstanding, server messages wait in the bridge's queue (512
  messages; a full queue drops its oldest and counts it) and the next frame
  takes as many as fit. This is the SC64's own limit (its controller parses
  nothing behind a pending `U` packet), and it lets the driver read without
  ambiguity (3.3).
- **Unread frames:** the SC64 flushes a packet the N64 has not read within
  1 s and reports `PKT 'G'`; the bridge then sends the same frame again,
  for as long as it takes. A load that stops polling loses nothing on the
  USB hop. (ares never flushes.)
- **Client HELLO while a frame is outstanding:** the bridge starts the
  link over (queue cleared, LINK queued) but on ares's FIFOs keeps a frame
  it has already written outstanding: ares delivers it, the client
  acknowledges it, and only then does the next frame go. A second frame
  written behind it would be taken into ares's model by the `u` after the
  first one's `m` and read as "busy" for ever (3.3). On the SC64 and on
  host sockets the outstanding frame is dropped as before (the resend
  covers a lost one).
- **Read but dropped:** a frame the client read and dropped (a command
  error, a wrong datatype, a malformed frame) is never acknowledged. On
  the SC64 and on host sockets the bridge resends any frame unacknowledged
  for 1.5 s, which is longer than the flush. On ares's FIFOs it does not:
  ares loses nothing, and its `u` would report the queued copy as busy
  behind the original (3.3).
- **Upstream:** the N64 has one frame in the SC64 at a time (it checks `U`
  before reusing the buffer half). Messages queued meanwhile wait in the
  link's staging buffer (`B64_NET_UP_MAX`, 1,210 B) and go in the next
  frame; `b64_net_send` refuses a message that does not fit.
- **Acks:** every DATA frame acknowledges the newest frame received; when a
  frame arrives and nothing else is queued, the link sends an ack-only
  DATA frame at once, so the bridge's next frame is not held for a tick.
- Duplicates (a resent frame already taken) are acknowledged again and
  dropped (`dup_in`).

### 2.4 API (`include/b64/net.h`)

`b64_net_open(arena, bytes)`, `b64_net_tick()` (once per tick: arms the
tick's receive poll), `b64_net_send(msg, n)` (0 queued, -1 refused),
`b64_net_recv(buf, cap)` (next message's length or 0), `b64_net_stats`,
`b64_net_report`. They are unit code: callers inside unit `net` call them
directly; resident code reaches the unit only through `b64_net_pump()` (the
main loop, beside `b64_io_pump`) and `code_call("net", op << 24 | arg)`.
Layers above the link (net-qw.md) belong in the same unit: a unit may not
call another unit.

## 3. The cart transport (`plat/n64/net.c`)

### 3.1 SC64 registers

Registers at PI `0x1FFF0000` (SCR, DATA0, DATA1, IDENTIFIER, KEY), the
8 KiB buffer at `0x1FFE0000`, all through kseg1 (`0xBFFx_xxxx`). Open:
KEY `0`, `0x5F554E4C`, `0x4F434B5F`; IDENTIFIER must read `SCv2`, else
the link is absent (a cart without the SC64 ignores the writes). The
buffer's first 4 KiB receive, the second 4 KiB send. Not libdragon's
`usb.c`: it stages data in the top 8 MiB of the ROM window, which the
campaign cart uses.

### 3.2 Steps between engine/io pieces

`b64_net_pump()` runs one step per main-loop pass, after `b64_io_pump`.
The rule is `plat/n64/save.c`'s: engine/io keeps at most one ROM piece in
flight, started from the main loop. A step goes on through commands that
finish at once, state changes and buffer copies (one copy each way, at
most 8 pieces in all) and ends at a command the SC64 is still busy with,
or when nothing is left: a frame each way of up to 1 KiB is one step. The
main loop may make a single pass a tick (a heavy tick and draw on ares;
measured, 3.5), and the link must still move a frame each way every tick.

- A step that finds the PI busy (a piece in flight) waits that one piece
  out (`pi_busy_skips` counts it), so the link goes ahead of engine/io's
  next piece.
- A step issues a command and reads SCR back for at most 400 us (the real
  SC64 answers in 70-190 us, 3.6). If CMD_BUSY is still set, later steps
  read SCR again.
- A command that finished at once starts the next one of its sequence in
  the same step.
- Status commands repeated while the SC64 works (`U` before reusing the
  send half, `u` after `m`) go at most every 500 us.
- A step serves both directions: send (`U`, copy, `M`), then receive
  (`u`, `m`, `u`, copy). A step used to do one thing: the timed poll (`u`
  whenever 500 us have passed since the last) came first, and with passes
  longer than 500 us every step polled, the next upstream frame waited for
  seconds, no acknowledgement went up, the bridge sent nothing down, and
  the client went INTERRUPTED with the link idle both ways (3.5). Sending
  first instead starved the receive the same way at one pass a tick (a new
  upstream frame is ready every pass).
- Buffer copies move at most 256 words (1 KiB) each way per step: a frame
  of one server message (up to 1,202 B) is two steps at most.
- Every write waits out its own PI cycle (a few microseconds), so the PI is
  idle when the step returns and engine/io's next piece starts at once.
  (libdragon's queue would otherwise start a DMA queued behind an
  unfinished CPU write only on an interrupt that never comes.)

The buffer moves by CPU word accesses, not PI DMA: ares's SC64 model
answers 32-bit accesses only (`PI::busRead<Half>`, which DMA uses, reads
open bus there). Server frames to a client average 260-760 B on BB1 with
four players (b64-server `bytes_down_mean`, `net-qw.py n64` runs); a full
4 KiB frame (the bridge's queue packed
after a stall) costs about 1,000 PI word accesses. If that
matters on hardware, a DMA path can be added for the SC64 alone; it cannot
be checked in ares without patching ares.

### 3.3 Sequences

- **Receive, once per tick** (`b64_net_tick` arms it; the brief's single
  status poll):
  1. `u`: DATA1 is the pending packet's length; 0 means nothing.
  2. `m` (buffer + 0, length): the packet goes into the receive half.
  3. `u` (at once for 3 ms, then every 500 us) until DATA0 bit 31 is
     clear, DATA0 read only once `u` itself has finished (CMD_BUSY
     clear). On the SC64 (firmware v2.20.2, `sw/controller/src/usb.c`)
     `m` is answered at once and only records the read's address and
     length; the controller then moves the packet from the USB FIFO into
     the buffer by its DMA, and subtracts the length, which is what
     bit 31 reports (`read_length > 0`), only after that DMA reports not
     busy (the FPGA's DMA busy covers its memory writes,
     `fw/rtl/memory/memory_dma.sv`). The controller writes DATA0/DATA1
     before it clears CMD_BUSY (`cfg.c`), and CMD_BUSY is set by the
     SCR write itself (`n64_cfg.sv`). So bit 31 clear after a finished
     `u` is the documented "whole frame in the buffer"; the step never
     gives up on it. In ares the bit means "a packet is pending", which
     is never true here because the bridge writes nothing new before
     this frame is acknowledged, a client HELLO included (2.3). Sending
     goes on meanwhile (the send half and the read DMA are separate);
     the receive poll waits. `read_us_max` (status words) is the longest
     wait from `m` to bit 31 clear.
  4. The frame is copied out once and handed to the link, which checks
     its CRC (2.1). A frame that fails is copied once more after 2 ms
     (`sys_net_rx_again`): `crc_fixed_in` counts the ones that then pass
     (a copy taken too early), the rest are dropped (`bad_in`).
     (3f15038 instead repeated the copy until the header gave the length
     `u` reported, which proved the header only.)
  A packet longer than a frame is still read (into the receive half
  only), so that the SC64 lets it go, and then it is dropped (`bad_in`).
- **Send:**
  1. `U` until DATA0 bit 31 is clear (the previous packet has left).
  2. The frame's words are copied into the send half.
  3. `M` (buffer + 4 KiB, `0x40 << 24 | length`). On the SC64, `M` stays
     busy only while an earlier packet still sits in the controller.
- CMD_ERROR drops the step's sequence and counts it (`errors`).
- The cart interrupt is not used: SCR is polled. The M64 may not route
  CART IRQ (REPORT 3.6).

### 3.4 Host transport (`plat/host/net.c`)

`B64_NET_SOCKET=PATH` connects the host build to the bridge's
`--listen PATH`. It writes and reads the SC64's own USB byte stream: `PKT`
'U' up, `CMD` 'U' down. It takes one downstream frame per armed poll, as
the cart does. The link layer, the bridge and the server do not know which
transport a client uses.
Like the SC64, the link is there before any bridge is: a socket with no
bridge listening yet is tried again every 500 ms, and frames wait until
it connects (start order "console first", 7.4).

### 3.5 Measured on ares (`ARES_SC64=1`, 3,000 ticks, section 6)

| | Observed |
|---|---|
| USB command latency (SCR write to "not busy" read, CP0 count) | min 4 us, avg 4-5 us, max 133 / 136 / 135 us over 20,990 / 19,750 / 15,790 commands (runs 1 / 2 / 3); 0 waits (ares completes commands synchronously, so this is the PI register cost: 3 accesses) |
| Commands per tick | about 7 (`u`, `m`, `u`, `U`, `M`, and an ack frame's `U`, `M`) |
| Transport step | avg 20 / 15 / 16 us, max 219 / 170 / 172 us (a whole 64-word copy) over 24,007 / 22,750 / 18,790 steps |
| Steps skipped behind a ROM piece | 129 / 129 / 84 |
| Errors | 0 |

The table above is the milestone-1 link scene (one step did one thing,
64-word copies). Online play (`net-qw.py n64`, BB1, the ares client and
three host clients; the left column a full-length run and a 600-tick
diagnostic run, the right one `--ticks 600 --tick-us 80000`, as ares ran
at about 0.43x on a loaded host) loads the main loop far more:

| | One thing a step (poll first) | A step serves both ways (now) |
|---|---|---|
| Main-loop passes a tick (heavy phase, from the transport's counters) | about 3: steps +50 and polls +17 per 15 ticks | not counted (diagnostic counters not in this build) |
| Client | INTERRUPTED at tick 336 (first run) and 571 (diagnostic run), DROPPED "server not responding" | PLAYING until the server ended (DROPPED "server shut down") |
| Upstream | `tx_have=1 tx_inflight=1` for seconds, the staging buffer at 1,113 B: no upstream frame, so no acknowledgement | every tick |
| Bridge | outstanding frame 2.7 s old, then for good; `msgs_dropped_queue` 1,087 | `msgs_dropped_queue` 0; `usb_rtt_ms` p50 20, p95 146, max 1,552 (wall clock) |
| Client frames | `frames_lost` 423 | `frames_applied` 750 of 750, `frames_lost` 0 |
| Server, the ares client's usercmds | `cmds` 277, `subst` 1,492 | `cmds` 756, `subst` 3, `late` 0 |
| Transport step | | avg 39 us, max 1,339 us over 21,694 steps; 25,118 commands, 0 errors, 0 waits; 10,570 steps skipped behind a ROM piece |

Sending first, the fix's first form, starved the receive instead: at one
pass a tick (steps +14 per 15 ticks) a new upstream frame was ready at
every step, and a downstream frame waited 1.1 s and then 17 s for its
`u`.

On the SC64 every command passes through the controller's main loop, and
the controller has not been measured. The same log line on hardware
(`net: usb cmds=... cmd_us ... waits=...`) gives the real figure: `waits`
counts the steps that found CMD_BUSY still set.

### 3.6 Measured on hardware (M64 + SC64 v2.20.2, 2026-12-04, m8-link-hw)

ares completes every SC64 command at once and has no read DMA in flight
after `m`; the real SC64 does not, and the cart's first design (one SCR
read per step, 256-word copies) left each command to the next main-loop
pass. Read back from the cart (its counters in SC64 memory, bridge
`MEMORY_READ`):

| | First design | Now |
|---|---|---|
| `v` command, issue to not busy | 169-188 us (`cmd_us` min 68, avg 1,022 as counted per pass, max 161,932) | same; SCR read back for up to 400 us |
| `u` after `m` | busy at the first read for every frame (read DMA running) | repeated at once for up to 3 ms |
| 4,080 B buffer copy | CPU words: 4,478 us (4.4 us a word) | PI DMA: 845 us |
| Downstream frames, heavy play | fell to 2.5 a second; bridge queue 0 → 488 messages; usb_rtt p95 368 ms; server: cart `cmds` 442, `subst` 658, `late` 221 | 17-30 a second, queue 0-2 for 2 min 20 s; usb_rtt p50 10-35 ms; `cmds` 4,184, `subst` 10, `late` 7 (word copies; DMA measured idle) |

- A step that finds engine/io's ROM piece in flight now waits it out
  (at most one piece) instead of skipping the pass.
- A received frame's acknowledgement leaves in the same pass
  (`net_link_pump` steps again after handing a frame over).
- PI domain 1 timings: libdragon libcart's SC64 setting (latency 5,
  pulse 12, page 128 KiB, release 2) against the header's (0x80371240) on
  the M64: DMA 845 against 862 us, a 4,080 B ROM piece 813 against
  823 us, `v` 169 against 188 us (about 2 %). Not applied: it does not pay
  for the risk on other carts.
- Cart interrupt: not routed on the M64. A command with CMD_IRQ_REQUEST
  set SCR's CMD_IRQ_PENDING, but CP0 Cause.IP3 stayed 0 (interrupts
  masked during the probe). The link stays polled.
- IS-Viewer: none of the cart's log reached USB, neither the bridge
  (`isv_lines=0`) nor `sc64deployer debug --isv 0x03FF0000`, although
  `ROM_WRITE_ENABLE` and `ISV_ADDRESS` read back set and the cart's text
  is in SDRAM at 0x03FF0020 (libdragon's magic 0x12345678 at 0x03FF0000).
  IS-Viewer text needs ROM writes enabled before the console boots, so
  the bridge must be up before RESET. Cart-side figures on hardware come
  from reading SC64 memory (`MEMORY_READ`).

The original join failure (cart HELLO every second, frames read but never
acknowledged, `flushed=0`) did not come back once the console was reset
with the bridge already running. The same driver then joined and played.
Its cause was not isolated: in the failing runs the console had booted
before the bridge's link reset (the SC64 re-enumerated once in between),
and the downstream frame was found intact in the SC64's buffer.

### 3.7 Cart status words (hardware logs without IS-Viewer)

Once a second and at its end report, the QW client writes 43 big-endian
words to the SC64 buffer at 0x1FFE1C00 (send half, past the largest
upstream frame): magic `B64S`, a sequence number, its tick and state, the
end report's frames, hash checks and mismatches, prediction and replays,
the worst and mean receive, apply, reconcile and interpolation times,
main-loop passes (the worst in the last second, the worst of the session,
the count of 50 ms or longer, all of them), the link's and the transport's
counters (`usb_cmds`, `cmd_us`, `waits`, `step_us`, `pi_busy_skips`) and
the audio output's (AI underruns, buffers the interrupt mixed itself,
AI restarts, collisions), then the link's integrity counters
(`link_crc_bad_in`, `link_crc_fixed_in`, 2.1) and `read_us_max` (3.3).
`bridge.py --usb` reads them (`MEMORY_READ`
at 0x05001C00) with every stats line (`cart ...`) and at exit
(`cart-end ...`); `bridge.py --probe` prints the last ones after a run.
Names: `STATUS_NAMES` in `tools/net/bridge.py`. The host transport
ignores them.

## 4. The bridge (`tools/net/bridge.py`)

### 4.1 Devices

| Option | Device |
|---|---|
| `--usb auto`, `--usb SERIAL` or `--usb BUS:DEV` | Real SC64 (FTDI 0403:6014), through libftdi 1.5 (`libftdi1.so.2`, loaded with ctypes) on its USB node `/dev/bus/usb/BUS/DEV`, not the kernel serial port. `auto` takes the first SC64; a serial number (`SC64...`, as `sc64deployer list` shows it) or a bus and device number picks one of several. libftdi detaches the kernel serial driver (`ftdi_sio`) from interface A; on exit the bridge releases the interface and the driver comes back. The bridge sets the FT232H latency timer to **1 ms** on the chip and logs the value it reads back (the default 16 ms holds every short upstream packet that long), resets the link (DTR high until DSR high, purge, DTR low until DSR low) and checks the identifier (`CMD 'v'` answers `SCv2`). A reader thread copies `ftdi_read_data` into a pipe, which the main loop selects on like the other devices. With `--isv 0x03FF0000` it turns on the SC64's IS-Viewer (ROM write enable, ISV address) and prints the ROM's log as `isv:` lines; on exit it turns both off. `--probe` (no `--server`) opens the SC64, resets the link, prints the identifier, firmware version (`CMD 'V'`) and latency timer, and closes it. |
| `--fifo IN OUT` | ares's SC64 model (`ARES_SC64_USB_IN=IN`, `ARES_SC64_USB_OUT=OUT`). Both FIFOs are opened read-write, so ares's non-blocking opens always find a peer and nobody sees EOF. |
| `--listen PATH` | Host clients, one at a time. |

Only one process may hold a real SC64. Upload the ROM with
`sc64deployer` first, then start the bridge. The bridge refuses a busy
SC64 (another program has claimed it), a missing libftdi, a missing
SC64 and a USB node it may not open, each with one line saying so.

### 4.2 UDP side: packet header

Every datagram starts with a 12-byte header, big endian:

| Offset | Size | Field |
|---|---|---|
| 0 | 1 | protocol version, 1 |
| 1 | 1 | type: 1 HELLO, 2 WELCOME, 3 DATA, 4 BYE |
| 2 | 2 | client id (the server's slot; 0xFFFF in a refusal) |
| 4 | 4 | seq: this sender's datagram number, from 1 |
| 8 | 4 | ack: the newest seq received from the peer |

| Type | Direction | Payload |
|---|---|---|
| HELLO | bridge -> server | session token BE32 (0: a new slot; else resume that slot from a new address) |
| WELCOME | server -> bridge | token BE32, server tick BE32, tick rate BE16 |
| DATA | both | messages as in a frame (BE16 length, bytes); empty = keepalive |
| BYE | both | none: leaving, or the server is full |

Reliability belongs to the layer above (net-qw.md: redundant usercmds,
delta snapshots against acked frames). The header's seq and ack give each
end loss counts (`seq_gaps`, `server_seq_gaps`) and the bridge its UDP
round trip.

### 4.3 Session

- **Server address:** `--server HOST:PORT`, optional since the server
  browser (4.5): given, the bridge joins it at the client's HELLO and it is
  the list's first entry; without it the bridge joins nothing until the
  client's CONNECT.
- **Join:** the bridge starts on the client's HELLO frame. It sends HELLO
  every 1 s until WELCOME, then sends LINK (joined, client id) to the
  client. Messages from a client that has not joined are dropped and
  counted (`msgs_dropped_unjoined`).
- **Keepalive:** an empty DATA when nothing else went to the server for
  1 s. This keeps the NAT mapping alive while the client is idle in menus.
- **Reconnect:** when the server is silent for 3 s, the bridge moves to
  connecting, tells the client (LINK 1) and sends HELLO with its token
  every second. The server gives the same slot back to that token from any
  address.
- **Client leaves:** after forwarding the client's BYE (DISCONNECT) the
  bridge forgets the session (no reconnect, no token) until the client's
  next HELLO. Before this, on the M64 (2026-12-04) the bridge kept
  reconnecting to the server after the cart's DISCONNECT, and each
  reconnect was a join the server timed out.
- **Exit:** the bridge sends BYE.
- **Encryption:** none in milestone 1. It belongs on the bridge-to-server
  hop (D26).

### 4.4 Logs

Every `--stats` seconds and on exit, one line:

- frames up and down, frames resent, messages each way and dropped;
- UDP datagrams each way, server seq gaps;
- `usb_rtt_ms`: a downstream frame written to its acknowledgement;
- `udp_rtt_ms`: a datagram to the server's ack of it, including the wait
  for the server's tick.

Every `--stats` seconds a second line, `state`: the outstanding frame's
seq and age (`none` when nothing is outstanding), the newest upstream
frame's seq and ack, and the queue length. A stalled USB hop shows as an
outstanding frame growing old while `up_ack` stays one behind it.

### 4.5 The server browser (`docs/specs/net-master.md`, m8-netmaster)

The cart's JOIN SERVER opens the SERVER BROWSER; the bridge finds the
servers, the cart never touches the network. Link messages (`b64/net.h`):

| Kind | Direction | Bytes | Content |
|---|---|---|---|
| 0x71 LIST_REQ | client -> bridge | 1 | none: leave any server, search |
| 0x72 CONNECT | client -> bridge | 8 | entry index u8, IPv4 BE32, port BE16: join that server |
| 0xf2 LIST_ENTRY | bridge -> client | 17 + name + map | index u8, state u8 (0 answered, 1 unreachable, 2 another protocol), ping ms BE16, IPv4 BE32, port BE16, players, bots, slots, flags (1 custom map, 2 PC only) u8, name length, map length u8, the bytes |
| 0xf3 LIST_END | bridge -> client | 2 | entries u8 |

(0x73, 0xf4, 0xf5 and the QW kinds 0x07-0x09, 0x85-0x86 are reserved for
custom maps, `docs/specs/net-custommaps.md`.)

- **The client** (unit `net`, `engine/net/qw_client.c`): BROWSING is a
  client state; LIST_REQ goes once the bridge's LINK message has come (a
  HELLO frame drops the staged messages); the list (32 entries of 64 B,
  2 KiB, in the client's block of the `game state` row) fills from
  LIST_ENTRY; every other message is ignored while browsing. CONNECT
  puts the client in IDLE, waiting for SERVERINFO: the join goes on as
  from JOIN SERVER. The front (`engine/ui/front_menu.c`) shows, on a dark
  panel over the menu picture, a header (NAME, MAP, PLAYERS) and the rows
  (name, map, players/slots, ping or NO REPLY), ten lines at once with
  REFRESH the last, scrolling with the cursor, whose line is lit; it greys
  another protocol's rows (OTHER VERSION) and, on the N64, a PC-only
  custom map's (PC ONLY), and the cursor passes over greyed rows. A row
  that did not answer may still be tried (the join gives up after 15 s).
- **The search** (`tools/net/bridge.py` Browse; the PC's in-process copy
  `plat/host/browse.c`): the master's `GET /list` (`--master URL`, default
  empty until the Worker has a hostname) and a STATUS broadcast to the
  LAN (255.255.255.255 and every interface's broadcast address, or
  `--lan ADDR`; ports 27464-27467, or `--lan-port N`), merged one entry
  per address, then one row per server id: a server reached at two
  addresses (localhost and the LAN, the LAN and the master's public
  address) is the row with the lowest ping, an answering one before one
  that is not, and it takes `--server`'s first place if either had it
  (2026-12-05; before, such a server was listed twice). Each entry is asked its status by unicast STATUS, up to
  three times 500 ms apart; no answer 2 s after its first query is
  unreachable. Order: `--server` first, then the answering servers of
  this protocol by ping, other protocols' (the bridge also puts PC-only
  servers here: the cart cannot join them), the unreachable; at most 32.
  A search takes about 2 s (up to 3 s more when the master is slow).
- **STATUS on the game port** (4.2 types 5 and 6): a query is padded to
  78 bytes, at least the reply's size, so a forged source gains nothing;
  the reply echoes the nonce in `seq` and carries protocol, game port,
  players, bots, slots, flags, mode, name, map and the server id
  (`b64/net.h` B64_NET_STATUS_*: a random 64-bit number drawn at the
  server's start, also in its heartbeats as `id`). A 70-byte query (a
  browser from before the id) gets the reply without the id. The server
  answers any address and touches no session.
- **The PC** (`b64-pc`): the server screen's SERVER BROWSER does the same
  search in-process (`B64_NET_UDP` empty); `--master URL`. The host test
  client does it with `B64_NET_BROWSE=1` (`B64_NET_MASTER`, `B64_NET_LAN`,
  `B64_NET_LAN_PORT`). The master is fetched with `curl` (`B64_CURL`) as a
  child process: TLS without a library in the engine.
- **Test:** `test/run/net-master.py` (host: a local master, a public, a
  LAN-only and an other-protocol server and a dead entry; the PC search,
  the bridge and `b64-pc` each list them, take a picture of the browser
  and join; the port mapping against stand-in gateways; `pconly`: a
  PC-only server greyed and passed over by the cart's thin client,
  joined by `b64-pc`; `dup`: two servers each reached at localhost and
  this host's LAN address, listed once each by the PC search and the
  bridge; `n64`, `pconly-n64` and `dup-n64`: the cart halves on ares).

## 5. The server skeleton (`plat/host/server.c`)

`make server` builds `BUILD_DIR/host/b64-server`: the host build's objects
with this `main` in place of `plat/host/main.c`, with no window and no
drawing.

```
b64-server --cart ROM --route ROUTE [--port 27464] [--ticks N] [--tick-us 33333]
           [--name NAME] [--public] [--master URL | --no-master] [--no-portmap]
```

- **Status** (4.5): every server answers STATUS queries and LAN
  broadcasts on its game port; `--name` (1-32 printable characters,
  default `build64`) is the name the browsers show.
- **`--public`:** a heartbeat to the master (`tools/master`, `--master
  URL`, else the build's `B64_MASTER_URL`, empty until the Worker has a
  hostname; `--no-master` none) every 60 s and when the map, the players,
  the bots or the custom-map flags change, at most every 21 s, with
  `curl` as a child process; `master: heartbeat CODE` lines on a change or
  a failure. And the UDP port mapped on the gateway (`plat/host/
  portmap.c`, a child process): UPnP-IGD (SSDP, the WANIPConnection or
  WANPPPConnection control URL, AddPortMapping for 3,600 s, renewed at
  half), else NAT-PMP, else PCP (7,200 s, renewed at half); removed when
  the server stops; `portmap:` lines; a failure is logged, never fatal.
  `--no-portmap` skips it. Tests point the mapping at stand-in gateways
  with `B64_UPNP_SSDP=IP:PORT` and `B64_PORTMAP_GATEWAY=IP[:PORT]`.
- **`--test-protocol N`:** the status and heartbeats name protocol N
  (the browsers' greyed rows in tests).
- **`--test-flags N`:** the status and heartbeats carry the custom-map
  flags N (1 CUSTOM, 2 PC_ONLY; the N64 browser's PC ONLY rows in tests).

- **The game:** the route is a `game blood play` scene without scripted
  input (`test/scenes/net-qw-server-e1m1.route`: co-op E1M1, 20,000 ticks). The
  game reads the pad, and the host's `sys_pad_read` returns what the
  server set (`host_pad_set`). Client id k is pad port k, so up to four
  clients each play a port. Without `--route` the server runs no game, and
  the hash is the engine's state hash.
- **The clock:** an authoritative 30 Hz tick on the real clock, starting
  when the first client joins. It is lockstep-free:
  - each tick uses each client's newest PAD;
  - a client with nothing new keeps its last input, counted as `subst`;
  - a server more than 4 ticks behind skips ahead, counted as
    `late_ticks`.
- **After every tick:** one DATA datagram per client carrying STATE:
  - the tick number;
  - the newest PAD tick received and a 32-tick mask of the ones before
    it (the per-tick ack);
  - the game's 64-bit state hash (`game_state_hash`);
  - the substitution flag.
- **Clients:**
  - 4 slots;
  - a 10 s silence frees a slot, and its pad goes neutral;
  - HELLO with a known token resumes the slot from a new address;
  - every HELLO starts the slot's pad ticks over. The bridge sends one
    whenever its client says HELLO, so a reset console's ticks from 1 are
    not taken as stale.
- **`--tick-us`:** stretches the tick for a client whose clock runs slow.
  ares runs the scene at about 0.36 of real time, so 95,000 us there
  equals its 30 Hz.
- **Log:** every 300 ticks, the tick, the hash, the tick cost (game tick
  plus hash; E1M1 with one client: avg 1.1-1.4 ms, max 3.6-19.5 ms on this
  host), and per client: datagrams, seq gaps, pads, substitutions.

## 6. Milestone test

`test/run/net.sh ares` builds the server and the client ROM, then starts
`b64-server` (co-op E1M1, `net-qw-server-e1m1.route`, with `B64_PACK`;
server tick 58,000 us by default on ares), the bridge on two FIFOs, and
`test/scenes/net-link.route` on ares through `test/run/scene.sh --ares`
with `ARES_SC64=1`. `test/run/net.sh host` (`make net-host`) does the same
with the host build's client (`net-link-host.route`) through
`--listen`.

The client scenes are the front end's JOIN SERVER (the cart: A on the
server browser's first row, the bridge's `--server`), then scripted pads as
one co-op player, the client still online at the scene's last tick, where
the front logs its end and counts (`qw-client: end`, `qw-client-stats:`,
`qw-client-cmds:`). The link check, in `net.sh` (its default routes; with
`NET_ROUTE` the route's own observations decide), passes when:

- the client is still PLAYING with no drop reason at its end;
- the server acknowledged its usercmds: `acked`, the stats' `pred_ticks`
  (frames whose U was the client's own usercmd, not substituted), is above
  0;
- the acknowledgements still arrive at the end: `behind`, the newest
  usercmd made minus the newest a frame acknowledged as the client's own
  (`qw-client-cmds` `newest - acked_newest`), is at most 30 ticks.

`net.sh: link ...` prints the figures (and `substituted`, the stats'
`pred_substituted`, and `made`). Negative controls through
`tools/net/relay.py` between the bridge and the server (`NET_RELAY`):
`--only up --loss 1 --impair-at 20` (every datagram up lost from 20 s
after the session's first, about 10 s before the host scene's end: frames
still arrive, the server's 20 s timeout is not reached) and `--only up
--loss 1` (no usercmd ever reaches the server) both fail.

Before 905a20f (the QW server) the scene was the milestone-1 client below
(`probe net`, PAD and STATE messages); no server sends STATE since, so its
counts read `acked=0`. Its code (`engine/net/net_scene.c`, the `probe
net` route command, `b64_net_card`, `B64_NET_OP_SCENE_*`) was removed in
merge set 19 (one page of unit `net`); route probe number 9 stays
reserved and `b64_route_open` refuses it. What it did every tick:

- sends the pad as PAD. Scripted route events supply it; when the
  scripted pad is neutral, controller 1 supplies it instead;
- reads the STATE messages;
- records the round trip of every acknowledged pad: send to first ack, on
  the client's own clock. The bin is 2 ms;
- counts upstream loss: pads that leave a 128-tick window unacknowledged.
  The last 30 ticks are in flight at the end and not counted;
- counts downstream loss: gaps in the server ticks received;
- every 15 ticks, draws the boot card's net panel and presents it: link
  state, tick, server tick, round trip in ms and ticks, hash, up and down
  counts, p50/p95, USB command time.

Its last line was `net: summary tick=N link=2 ...`.

Results of the milestone-1 scene, 2026-12-03. Evidence:
`$B64_WORK/evidence/net/NetLink/`.

| Run | Ticks | Up (acked/sent, lost) | Down (STATE received, lost) | Round trip (client clock) | Bridge |
|---|---|---|---|---|---|
| ares, final tree, server tick 95,000 us (`ares-run3-final-tree`; ares ran at 0.61 of real time this time, so the server ticked 1,705 times) | 3,000 | 2,994/2,994, 0 | 1,697, 0 | min 66.5 ms, avg 83.0, p50 68, p95 102, max 133.3 ms = 2 ticks (4 at worst) | usb_rtt avg 30.5 ms wall, udp_rtt avg 29.2 ms; 0 seq gaps, 0 queue drops, 0 resends |
| ares, server tick 95,000 us to match ares's pace (`ares-run2-paced-server`) | 3,000 | 2,995/2,995, 0 | 2,816, 0 | min 66.5 ms, avg 78.6, p50 68, p95 102, max 100.1 ms = 2 ticks (3 at worst) | usb_rtt avg 63.6 ms wall, udp_rtt avg 44.1 ms; 0 seq gaps, 0 queue drops, 0 resends; server reused input on 212 of 2,824 ticks |
| ares, server at 30 Hz real time (`ares-run1-realtime-server`) | 3,000 | 2,994/2,994, 0 | 8,335, 0 | min 66.7 ms, avg 100.0, p95 102, max 100.1 ms = 3 ticks | usb_rtt avg 92.7 ms wall, udp_rtt avg 19.1 ms; 0 seq gaps, 0 queue drops, 0 resends |
| host client, server running E1M1 (`host-game`) | 300 | 296/296, 0 | 298, 0 | min 65.2 ms, avg 67.1, p95 68, max 99.9 ms = 2 ticks | usb_rtt avg 29.9 ms, udp_rtt avg 3.2 ms |
| the same again (`host-game-run2`) | 300 | 295/295, 0 | 297, 0 | min 98.3 ms, avg 100.0, max 101.7 ms = 3 ticks | usb_rtt avg 33.1 ms, udp_rtt avg 12.3 ms |
| host, final tree (`host-game-final-tree`) | 300 | 296/296, 0 | 298, 0 | min 65.2 ms, avg 67.5, p95 68, max 100.1 ms = 2 ticks | usb_rtt avg 30.7 ms, udp_rtt avg 2.5 ms |

In run 1, ares ran the 3,000 ticks (100 s of emulated time) in 284 s of
wall time, so a server on the real clock ran 2.8 ticks per client tick.
One frame per client tick carried about 2.8 STATEs, and the server reused
the last input on 5,412 of 8,410 ticks. Run 2 stretched the server's tick
to ares's pace (271 s wall), so both sides ran about one tick for one.
ares's pace depends on the host's load: run 3, after the review's fixes,
ran at 0.61 of real time (164 s).
The round trip is quantized by the once-per-tick poll:

- a pad sent in tick t;
- the server's next tick;
- its STATE read at the client's next poll.

So the floor is 2 client ticks, and the bridge and UDP add nothing
visible at this resolution. Whether it is 2 or 3 ticks depends on where
the server's tick falls inside the client's tick: the two host runs, the
same code a few minutes apart, gave 2 (67 ms) and 3 (100 ms). On
hardware at 30 Hz both clocks run at the same rate, so expect 2 or 3
ticks, steady within a run. Polling the SC64's USB-pending bit (one SCR
read) on every pump instead of once per tick would take up to a tick off.
That needs Main's decision against the brief's once-per-tick poll.

## 7. Real hardware (M64 or N64 with SC64), for Main and the user

The full client (`docs/design/net-qw.md`): the shipping cart ROM joins a
`b64-server` through the bridge from its main menu (JOIN SERVER) and plays
online; host test clients ("bots", scripted pads) fill the other slots.

### 7.1 Build (on the build host, from this branch)

```
tools/net/hw-build.sh            # OUT: $B64_WORK/builds/net-qw-hw (B below); about 3 minutes
```

It runs `test/run/ship.sh B/rom blood` (the delivery ROM, cooked in the
pinned venv), renames the ROM `B/rom/build64-blood-net-SHA.z64`
(`B/rom/client.z64` links to it) and prints its sha256; then it links
`b64-server`, `b64-host` (the bots) and `b64-pc` into `B/srv` from the same
pack and compiles the routes (`B/net-qw-server-bb1.rbc`,
`net-qw-server-e1m1.rbc`, `net-qw-bb1-pads.rbc`). The server, the bots
and the PC client must use the cart's pack: SERVERINFO's content id is the
CRC of the pack's file table, and a client with another pack is refused
at join. A delivered `build64-blood-net-SHA.z64` is the same file as
`B/rom/client.z64` built from that SHA (the pinned cook gives the same
pack). Copy the ROM as for any delivery; checks never run on files in
`~/roms`.

### 7.2 PC with the SC64

The bridge talks to the SC64 through libftdi on its USB node, as
`sc64deployer` does: no serial-port group and no latency-timer rule
(it sets the timer on the chip). It needs libftdi 1.5 (`libftdi1.so.2`:
Arch `pacman -S libftdi`, Debian/Ubuntu `apt install libftdi1-2`) and
read-write access to `/dev/bus/usb/BUS/DEV`. That access comes from the
`uaccess` rule libftdi installs (`69-libftdi.rules`): the user logged in
at the PC's own seat gets it, a login over SSH does not. Check with
`tools/net/bridge.py --probe`: it must print `latency timer = 1 ms`,
`SC64 identifier SCv2` and the firmware version, then `closed; interface
A driver now ftdi_sio`.

If the distribution's libftdi package lacks that rule (the probe says
`no access to /dev/bus/usb/...` at the PC's own seat), add it once as
root, then `udevadm control --reload` and replug the SC64:

```
echo 'SUBSYSTEM=="usb", ENV{DEVTYPE}=="usb_device", ATTRS{idVendor}=="0403", ATTRS{idProduct}=="6014", TAG+="uaccess"' > /etc/udev/rules.d/70-sc64.rules
```

Every session (on the build host after 7.1; console off):

```
sc64deployer upload ~/roms/build64-blood-net-SHA.z64    # or B/rom/client.z64; wait for it to exit
tools/net/hw-run.sh bb1 3                               # server, 3 bots and the bridge (B64_HW=B if not the default;
                                                        # SC64=SERIAL picks one of several SC64s)
```

Once `hw-run.sh` prints `bridge up` (the bridge has claimed the SC64 and
read its identifier; a device the deployer still holds is retried every
0.5 s for about 5 s), switch the console on and pick MULTIPLAYER > ONLINE
in the main menu. A bridge that does not start (busy for longer, no access, no
SC64) ends `hw-run.sh` with its message and exit 1, before any
instruction (`tools/net/hw-run-test.sh` checks this with a busy stand-in
device). The
SERVER BROWSER (4.5) shows SEARCHING..., then the servers, the bridge's
`--server` first; A on it: LOADING, then the match; controller 1 plays.
The match lasts about 2
minutes: the server ends it at tick `MATCH_TICKS` (default 3600, 2
minutes at 30 Hz; `b64-server --ticks`, the same end as a route's: DROP
"server shut down" to every client, which drops the cart to the title,
and the end lines in the log). `MATCH_TICKS=20000` is the routes' own 11
minutes. Ctrl-C ends the run in order
and prints the end lines; the logs are in `B/logs/DATE`. `hw-run.sh e1m1
0` is co-op E1M1 alone. The steps `hw-run.sh` takes, for a server on
another machine:

1. libftdi and access to the SC64's USB node, as above (`bridge.py
   --probe` checks both).
2. Upload the ROM with the console off: `sc64deployer upload
   build64-blood-net-SHA.z64`. The deployer must exit before the next
   step, because only one process can own the SC64.
3. Start the server (same PC or another machine with UDP 27464 open). BB1
   BloodBath with three bots, the clock starting when all four have joined:
   `$B/srv/host/b64-server --cart $B/srv/build64.z64 --route $B/net-qw-server-bb1.rbc --slots 4 --wait-clients 4 --ticks 3600 --port 27464 > server.log`
   and for k in 1 2 3:
   `B64_NET_UDP=SERVER_IP:27464 $B/srv/host/b64-host --cart $B/srv/build64.z64 --route $B/net-qw-bb1-pads.rbc --client --name BOT$k --input-slot $k > bot$k.log &`.
   Co-op instead: `--route $B/net-qw-server-e1m1.rbc --slots 1 --wait-clients 1`, no bots.
4. Start the bridge:
   `tools/net/bridge.py --server SERVER_IP:27464 --usb auto --isv 0x03FF0000 --log bridge.log`.
   It must log `latency timer = 1 ms` and `SC64 identifier SCv2`.
5. Switch the console on. In the main menu pick MULTIPLAYER > ONLINE, then A on
   the SERVER BROWSER's first row (the bridge's `--server`): the LOADING
   screen, then the match. Controller 1 plays. The bridge logs
   `client HELLO`, `WELCOME` and `link joined`; the server logs the join.
   A PC can join as well (`--slots` one higher, one bot fewer):
   `$B/srv/pc/b64-pc --cart $B/srv/build64.z64 --connect SERVER_IP:27464 --name PC`.
6. Play about 2 minutes (the server ends the match at `--ticks`, 3600:
   the cart drops back to the title). To stop earlier, quit from the
   pause menu (or stop the server). Stop the server first: its DROP reaches
   every client, and each logs its end lines (the cart's through the
   IS-Viewer, so the bridge must still run). Then stop the bridge with
   Ctrl-C (it sends BYE, turns the IS-Viewer off and logs its summary),
   then the bots.

`tools/net/hw-run.sh [bb1|e1m1] [BOTS]` is steps 3-6 on one PC (server,
bots and bridge, `PORT` 27464, `MATCH_TICKS` as above). Ctrl-C, or
`RUN_SECONDS=N`, stops them in that order and prints the end lines.

**Rehearsal without a console**: `REHEARSE=1 RUN_SECONDS=60
tools/net/hw-run.sh bb1 3`. The bridge
listens on a local socket (`--listen`) instead of the SC64. The PC client
stands in for the cart on the SC64's own byte stream
(`B64_NET_SOCKET=PATH`, section 3.4): with that link, JOIN SERVER joins
at once, without an address, as on the cart. `b64-pc --join` does so
from the start. It plays slot 0's pads (`--input-route`). Measured
(2026-12-04, m8-netengine e0b830a, `REHEARSE=1 RUN_SECONDS=60 hw-run.sh
bb1 3`):

- the cart stand-in went IDLE, LOADING_MAP, JOINING, PLAYING at tick 5;
- 1,791 server ticks; every hash check matched on every client (the
  stand-in 60 of 60, the bots 53 to 56);
- the server took every usercmd (dropped 0, late 0, substituted 2 or 3
  at the start);
- the server's DROP brought every client's end lines;
- the bridge summary showed a USB-hop round trip of 0.76 ms (p50) and a
  UDP round trip of 16.5 ms (p50).

### 7.3 What to bring back

- photos of the screen in play (other players in view, the scoreboard);
- from `bridge.log`, the `isv:` lines from the cart's `qw-client: end`
  and `qw-client-stats` (hash checks and mismatches, prediction share,
  substituted and late usercmds, microseconds for receive, apply,
  reconcile and interpolation, the row's peak) and `isv: net: usb cmds=...
  cmd_us ... waits=...` (the SC64 command latency on hardware);
- the bridge's `summary` line;
- the server's `qw-server: end` line and its `qw-server-client:` lines
  (usercmds taken, dropped, substituted and late per client), and its
  `server: client K dgrams=` lines;
- the bots' `qw-client: end` lines.

Expected, from section 6 and the ares run (net-qw.md 14):

- world-hash mismatches 0 on every client;
- server drops of the cart's usercmds near 0;
- a round trip of 2 or 3 ticks (67 or 100 ms) on a LAN;
- `cmd_us` above ares's 4 us, by however long the SC64's controller loop
  takes;
- `waits` > 0 if it takes longer than one main-loop pass.

If MULTIPLAYER's ONLINE is dimmed (NO NETWORK LINK) or the screen stays at
LOADING:

- the server is unreachable: check the bridge's `udp_out` and `udp_in`.
- the identifier did not read `SCv2` (no link: the cart is not an SC64,
  or the M64 does not pass the `0x1FFF_0000` window).

The link check (section 6) is `make BUILD_DIR=... SCENE=test/scenes/net-link.route
rom` (a whole-cart pack) against `b64-server` with
`test/scenes/net-qw-server-e1m1.route`, as `test/run/net.sh` runs them.

### 7.4 Start orders; leaving online play for local play

**Start orders** (`hw-run.sh` and `test/run/net.sh` `ORDER`/`NET_ORDER`):

- `bridge-first` (the default): the bridge, then the console's JOIN
  SERVER; the server starts on the cart's HELLO.
- `console-first`: JOIN SERVER first, the bridge `CONSOLE_LEAD` (hw-run,
  default 5) or `NET_LEAD` (net.sh, default 10) seconds later. On
  hardware hw-run sees the JOIN in the SC64 buffer (`sc64deployer dump`:
  a new seq in the client's status words, 3.7; the buffer keeps an
  earlier session's words and the link's DMA probe pattern over RESET and
  ROM uploads, so neither alone shows a JOIN). The cart's
  HELLO repeats every 30 ticks (2.2) and waits in the SC64 (on ares in
  the FIFO, on the host socket in the client, 3.4) until a bridge takes it.
- `server-late`: the bridge first, the server `SERVER_LATE` / `NET_LATE`
  seconds after the cart's HELLO (default 8); the bridge sends HELLO
  every second until WELCOME (4.3).

The client gives up waiting for SERVERINFO after 15 s ("server not
responding", to the title), so a bridge or server more than about 15 s
late means JOIN SERVER again.

`tools/net/hw-session.sh` runs one hardware session over the three
orders: console-first and server-late on co-op E1M1 alone (each ends on
the cart's DISCONNECT, `STOP_ON=bye`), then the bridge-first acceptance
run on BB1 with 3 bots (about 2 minutes; it ends when the server has ended, `STOP_ON=end`),
then a bridge-first E1M1 run the cart joins after a local NEW GAME and
2-3 map loads (JOIN after local play).

**Leaving online play** (DISCONNECT, a DROP from the server, "server not
responding", or a join that found no link): `b64_play_online_end` sends
BYE, then puts the game back in local mode at once (`b64_qw_local`, with
the menu units off): the link's staged messages (the BYEs) go out for at
most 100 ms, the transport is closed (`sys_net_close`), the `game state`
row is reset, `game_set_mode(GAME_RUN_LOCAL)` runs the game's local
allocation again, and unit `net` is unloaded. Before m8-link-hw this
waited for the next map load, but NEW GAME calls `game_new` before its
map load, on a thin game: a null pointer dereference on the cart (the
fatal screen the user saw) and SIGSEGV in `gameMemNewGame` on the host.
LOAD GAME and a local match call the game's local services the same way.
A JOIN after local play drops the local game's unit closure (its AI
families, D18) before unit `net` loads: they held the frames the thin
map start's `gstart` needs ("code unit gstart does not fit").

Regression scenes, generated by `test/run/net-leave-route.py`:
`net-qw-leave-disconnect` (a save, JOIN, DISCONNECT, LOAD GAME, NEW GAME,
JOIN again, DISCONNECT, NEW GAME), `net-qw-leave-drop` (JOIN until the
server ends or dies, then two NEW GAMEs), `net-qw-leave-join` (JOIN at
once, DISCONNECT, NEW GAME; the start orders). Host: `test/run/net-qw.py
leave` (cases disconnect, server-end, server-kill); cart: the `-cart`
variants (A on the server browser's first row after each JOIN SERVER),
`test/run/net.sh ares` with `NET_ROUTE`,
`NET_SERVER_ROUTE=test/scenes/net-qw-server-e1m1.route` and the
whole-cart pack.

## 8. The game protocol

What the messages carry is `docs/design/net-qw.md` (NetDesign):

- usercmd and snapshot contents;
- join, loading and resync;
- the message kinds 0x01-0x6f and 0x80-0xef.

PAD and STATE above are milestone-1 stand-ins: a pad, and a tick with a
hash.

**Where the client code lives (Main, 2026-12-03).** On the cart the QW
client (`engine/net/qw_*.c`) and the game's online entry points
(`game/blood/net.c`: `game_set_mode`, `game_net_layout` and the
`game_net_*` calls) are code unit `net` (`engine/code/units.def` selects
`*game/*/net.o`), so the game's ~8 KB of online code costs no resident
image. Rule: **`game/blood/net.c` stays callable only through those entry
points**, and no resident code, engine or game, calls them directly; the
engine's resident callers go through unit `net`'s dispatch
(`engine/net/net.c`). `test/run/unit-refs.py` fails a build that breaks
it. The game may set resident data from `net.c` (the prediction flags)
and call resident game code.

One exception to "through the dispatch": `game_set_mode` and
`game_net_thin_map_start` run game unit code themselves (`eng_code_run`),
which `engine/code` refuses while a unit executes. Unit `net` hands the
resident client (`engine/net/net.c`) pointers to those two entries, and
the resident code calls them through the pointers while unit `net` stays
loaded and nothing executes in a unit (`eng.h`: a pointer into a unit is
valid while the unit is loaded; the D18 pattern). No resident code links
against them. Conditions (Main): every call asserts
`code_is_loaded("net")`; unit `net` is never evicted between handing out
the pointers and the last call through them; the pointers are cleared
when the unit unloads, so a stale call stops on the assert instead of
jumping into a reused frame.

## 9. Not covered

- **Real hardware:** section 7; not run.
- **ares fidelity:**
  - ares commands complete instantly;
  - there is no `G` flush;
  - DMA to the buffer is not modelled.
  The flush/resend path and the CMD_BUSY waits are therefore untested.
- **Pacing:** ares runs at about 0.36 of real time. The cart run's round
  trip is on the emulated clock, against a server on the real clock.
- **Multiple clients:** not run together. The server's slots, timeout,
  resume and full-server paths were not exercised beyond one client.
- **Recovery paths:** none of these ran, because no run had a fault to
  inject:
  - the repeated HELLO;
  - a DATA frame before HELLO;
  - the bridge's 1.5 s resend;
  - a dropped packet of a foreign datatype.
