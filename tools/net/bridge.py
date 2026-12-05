#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""build64 online bridge (docs/design/net.md section 4, architecture D26).

The N64 runs no network stack: this process, on the PC the SummerCart64 is
plugged into, owns UDP, the server address, reconnects and keepalives. It
relays the client's link frames (SC64 USB datatype 0x40) to and from the
dedicated server (b64-server).

    bridge.py [--server HOST:PORT] [--master URL] [--lan ADDR]... [--lan-port N] DEVICE
              [--isv OFFSET] [--log FILE] [--stats S]
              [--cart ROM [--host-bin B64HOST] [--map-cache DIR]]
    bridge.py --probe [--usb auto|SERIAL|BUS:DEV]

DEVICE, one of:
    --usb auto|SERIAL|BUS:DEV
                        a real SC64 (FTDI 0403:6014) through libftdi on its
                        USB node /dev/bus/usb/BUS/DEV: `auto` takes the first
                        one, SERIAL (e.g. SC64xxxxxxx) or BUS:DEV picks one.
                        Detaches the kernel serial driver (re-attached on
                        exit), sets the FT232H latency timer to 1 ms, resets
                        the link (DTR/DSR) and checks the identifier.
    --fifo IN OUT       ares' SC64 USB model (ARES_SC64_USB_IN=IN,
                        ARES_SC64_USB_OUT=OUT); FIFOs made if missing.
    --listen PATH       host clients (plat/host/net.c, B64_NET_SOCKET=PATH),
                        one at a time.

--probe opens the SC64 (--usb, default auto), resets the link, prints its
identifier, firmware version and latency timer, and the cart's last status
words (`cart` line, net.md 3.7) when a session left them, and closes it.

A device another program holds (the SC64 right after `sc64deployer
upload`) is tried again every 0.5 s for about 5 s, then the bridge exits
with the reason. Once the device is claimed (and the SC64 identified) the
log has a `bridge: ready` line (tools/net/hw-run.sh waits for it).
B64_BRIDGE_FAKE_BUSY=N (tests): --listen finds its device busy N times.

The server browser (docs/specs/net-master.md 3): the client's LIST_REQ
makes the bridge leave any server and search: the master's list (--master
URL, default DEFAULT_MASTER; empty: none) merged with the LAN's servers
(a STATUS broadcast to --lan ADDR, default 255.255.255.255 and every
interface's broadcast address, on ports --lan-port N, default 27464, and
the next three), one entry per address, each asked its status (up to three
STATUS queries 500 ms apart; no answer 2 s after the first: unreachable).
The entries go to the client as LIST_ENTRY messages, --server first, then
this protocol's servers by ping, the ones the cart cannot join (another
protocol, or a custom map only the PC loads: flag PC_ONLY), the
unreachable; then LIST_END. Entries with one server id (one server at two
addresses: localhost and the LAN, the LAN and the master's public address)
are one row, the one with the lowest ping (an answering one before one
that is not). The client's CONNECT makes the bridge join the
server it names.
Without --server the bridge joins nothing until a CONNECT.

All three carry the SC64's own USB byte stream: the bridge writes `CMD`
packets, the device answers `CMP`/`ERR` and sends `PKT` packets. Only one
process may own a real SC64: upload the ROM with sc64deployer first, then
start the bridge (it prints IS-Viewer text itself with --isv).

Flow control on the USB hop: at most one downstream frame outstanding, the
next one sent when an upstream frame acknowledges it; resent when the SC64
reports it flushed (PKT 'G') or when no acknowledgement came within
RESEND_AFTER (a frame the client read but dropped). Server messages wait
in a queue and are packed into the next frame. On exit (SIGINT, SIGTERM) a
summary line.

Custom maps (docs/specs/net-custommaps.md, docs/formats/n64-custom.md):
the server's MAPINFO starts the bridge's download (MAPREQ, MAPCHUNK,
MAPACK on the client's session; the chunks never reach the client), each
file checked by SHA-256 and kept in the cache by hash (--map-cache, else
B64_MAP_CACHE, else ~/.cache/build64/maps); the cook (--cart: the ROM the
console runs; the pinned interpreter in B64_COOK, else this one) makes the
N64 slot image with the fit proof against the slot the cart reported in
its HELLO (--host-bin: b64-host for the map pool proof); MEMORY_WRITE puts
it in the slot; MAPREADY tells the client (progress, then the slot), or
MAPREFUSE why not (`MAP TOO LARGE FOR N64`). The cooked image stays in the
cache: a later join, or the same map after a power cycle, is written
again without a download or a cook.
"""
import argparse
import collections
import ctypes
import errno
import hashlib
import os
import pathlib
import random
import select
import shlex
import signal
import socket
import stat
import struct
import subprocess
import sys
import threading
import time
import zlib

USB_TYPE = 0x40
VERSION = 1                    # UDP datagrams (include/b64/net.h B64_NET_VERSION)
FRAME_VERSION = 2              # USB link frames (B64_NET_FRAME_VERSION): header, payload, CRC-32 BE
FRAME_HEADER = 8
FRAME_CRC = 4                  # B64_NET_FRAME_CRC: zlib.crc32 of header and payload
FRAME_MAX = 4080               # include/b64/net.h B64_NET_FRAME_MAX
MSG_MAX = 1200                 # include/b64/net.h B64_NET_MSG_MAX
UDP_HEADER = 12
F_HELLO, F_DATA = 1, 2
T_HELLO, T_WELCOME, T_DATA, T_BYE = 1, 2, 3, 4
MSG_LINK = 0xF0                # include/b64/net.h B64_NET_MSG_LINK
MSG_LIST_REQ, MSG_CONNECT = 0x71, 0x72          # B64_NET_MSG_LIST_REQ, _CONNECT (client -> bridge)
MSG_LIST_ENTRY, MSG_LIST_END = 0xF2, 0xF3       # B64_NET_MSG_LIST_ENTRY, _END (bridge -> client)
T_STATUS, T_STATUS_REPLY = 5, 6                 # B64_NET_UDP_STATUS, _REPLY
STATUS_FIXED, STATUS_ID_BYTES = 11, 8                       # B64_NET_STATUS_FIXED, B64_NET_STATUS_ID_BYTES
STATUS_QUERY_BYTES = 12 + 11 + 32 + 15 + STATUS_ID_BYTES    # B64_NET_STATUS_QUERY_BYTES
QW_PROTOCOL = 2               # include/b64/net.h B64_QW_PROTOCOL
LIST_MAX = 32                 # B64_NET_LIST_MAX
LIST_OK, LIST_UNREACHABLE, LIST_PROTOCOL = 0, 1, 2
STATUS_PC_ONLY = 0x02         # B64_NET_STATUS_PC_ONLY
GAME_PORT, LAN_PORTS = 27464, 4   # B64_NET_PORT, B64_NET_LAN_PORTS
# The master's URL built in (tools/master/README.md; the Makefile's
# B64_MASTER_URL): empty until the Worker has the user's hostname.
DEFAULT_MASTER = ""
QW_BYE = b"\x00\x01\x05"       # the client's BYE message (B64_QW_BYE) with its length
# Custom maps (engine/net/custom.h): QW kinds and the bridge's link messages.
QW_MAPREQ, QW_MAPACK, QW_MAPCHUNK, QW_MAPINFO = 0x07, 0x08, 0x85, 0x86
MSG_MAPREADY, MSG_MAPREFUSE = 0xF4, 0xF5
PHASE_DOWNLOAD, PHASE_COOK, PHASE_WRITE, PHASE_READY = 1, 2, 3, 4
MAP_CHUNK, MAP_MAX, ART_MAX = 1024, 4 * 1024 * 1024, 16 * 1024 * 1024 + 16 + 24 * 256
NAME_CHARS = set(b"abcdefghijklmnopqrstuvwxyz0123456789_-")
# net-custommaps.md 6.3: the stock maps' names, which a custom map may not take (tools/cook/n64_custom.STOCK_NAMES).
STOCK_NAMES = frozenset([f"e{e}m{m}" for e in range(1, 7) for m in range(1, 10)] +
                        [f"bb{k}" for k in range(1, 9)] + [f"dm{k}" for k in range(1, 4)] +
                        [f"cp{k:02d}" for k in range(1, 10)] + ["cpsl"] + [f"cpbb{k:02d}" for k in range(1, 5)])
ROOT = pathlib.Path(__file__).resolve().parents[2]
LINK_NONE, LINK_CONNECTING, LINK_JOINED = 0, 1, 2
HELLO_EVERY = 1.0              # seconds between HELLOs while connecting
KEEPALIVE_EVERY = 1.0          # an empty DATA when nothing else went to the server
SERVER_SILENT = 3.0            # no datagram for this long: reconnect
QUEUE_MAX = 512                # server messages waiting for the client
RESEND_AFTER = 1.5             # longer than the SC64's 1 s flush
# The cart's status words (net.md 3.7, engine/net/qw_client.c status_words):
# 43 BE32 at SC64 buffer offset 0x1C00 (internal 0x05001C00).
STATUS_ADDR, STATUS_MAGIC = 0x05001C00, 0x42363453
STATUS_NAMES = (
    "magic", "seq", "ticks", "state", "frames_applied", "frames_late", "frames_lost", "hash_checks",
    "hash_mismatches", "pred_ticks", "pred_exact", "replays", "us_receive", "us_apply", "us_reconcile",
    "us_interp", "us_receive_avg", "us_apply_avg", "us_reconcile_avg", "us_interp_avg", "pass_max_us",
    "pass_max_all_us", "passes_over_50ms", "passes", "link_frames_in", "link_frames_out", "link_bad_in",
    "usb_cmds", "usb_errors", "usb_waits", "cmd_us_avg", "cmd_us_max", "steps", "step_us_avg", "step_us_max",
    "pi_busy_skips", "snd_underruns", "snd_late", "snd_restarts", "snd_collisions", "link_crc_bad_in",
    "link_crc_fixed_in", "read_us_max")


def log(*parts):
    print(time.strftime("%H:%M:%S"), "bridge:", *parts, file=LOG, flush=True)


LOG = sys.stdout


class Busy(Exception):
    """The device is held by another program (Usb.open: libftdi -5, e.g. sc64deployer not yet released)."""


BUSY_RETRY_S, BUSY_RETRY_EVERY_S = 5.0, 0.5
FAKE_BUSY = int(os.environ.get("B64_BRIDGE_FAKE_BUSY") or 0)   # --listen only: Listen.__init__


def open_device(make):
    """make() retried while it raises Busy, for about BUSY_RETRY_S seconds (a
    device the deployer has just released is taken), then the reason as the
    exit message."""
    end = time.monotonic() + BUSY_RETRY_S
    while True:
        try:
            return make()
        except Busy as busy:
            if time.monotonic() >= end:
                raise SystemExit(str(busy))
            log(f"{busy}: retrying")
            time.sleep(BUSY_RETRY_EVERY_S)


def lan_broadcasts():
    """255.255.255.255 and the broadcast address of every IPv4 interface that
    is up (Linux ioctls SIOCGIFFLAGS, SIOCGIFBRDADDR)."""
    found = ["255.255.255.255"]
    try:
        import fcntl
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        for _, name in socket.if_nameindex():
            req = struct.pack("256s", name.encode()[:15])
            try:
                flags = struct.unpack("H", fcntl.ioctl(s, 0x8913, req)[16:18])[0]
                if flags & 0x3 != 0x3:       # IFF_UP | IFF_BROADCAST
                    continue
                addr = socket.inet_ntoa(fcntl.ioctl(s, 0x8919, req)[20:24])
            except OSError:
                continue
            if addr not in found and addr != "0.0.0.0":
                found.append(addr)
        s.close()
    except (ImportError, OSError):
        pass
    return found


class Browse:
    """One server-list search (docs/specs/net-master.md 3; plat/host/browse.c
    is the PC's): run by step() until it returns False, then entries()."""
    TRIES, TRY_S, ANSWER_S, MASTER_S = 3, 0.5, 2.0, 3.0

    def __init__(self, master, lan, lan_port, first):
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
        self.sock.setblocking(False)
        self.nonce = random.randrange(1 << 28)
        self.t0 = time.monotonic()
        self.cands = {}               # (ip, port) -> dict
        self.lan = lan or lan_broadcasts()
        self.lan_port = lan_port
        self.lan_sent = []
        self.first = first
        if first:
            self.cand(*first)["first"] = True
        self.lan_query()
        self.master_list = None
        self.master_done = not master
        if master:
            threading.Thread(target=self.fetch, args=(master.rstrip("/") + "/list",), daemon=True).start()
        log(f"browse: start master={master or '-'} lan={','.join(self.lan)} first="
            f"{'%s:%d' % first if first else '-'}")

    def fetch(self, url):
        import json
        import urllib.request
        try:
            with urllib.request.urlopen(url, timeout=self.MASTER_S) as r:
                self.master_list = json.loads(r.read(1 << 20).decode()).get("servers", [])
        except Exception as error:      # any failure: LAN only
            log(f"browse: master {url}: {error}")
            self.master_list = []
        self.master_done = True

    def cand(self, ip, port):
        key = (ip, port)
        if key not in self.cands:
            self.cands[key] = dict(ip=ip, port=port, first=False, master=False, answered=False, sent=[], first_t=None,
                                   ping=0, status=None, info=None)
        return self.cands[key]

    def query(self, ip, port, kind, attempt):
        q = struct.pack(">BBHII", VERSION, T_STATUS, 0xFFFF, self.nonce << 4 | kind << 2 | attempt, 0)
        try:
            self.sock.sendto(q.ljust(STATUS_QUERY_BYTES, b"\0"), (ip, port))
        except OSError:
            pass

    def lan_query(self):
        attempt = len(self.lan_sent)
        for addr in self.lan:
            for p in range(LAN_PORTS):
                self.query(addr, self.lan_port + p, 1, attempt)
        self.lan_sent.append(time.monotonic())

    def receive(self):
        while True:
            try:
                d, (ip, sport) = self.sock.recvfrom(2048)
            except (BlockingIOError, ConnectionRefusedError):
                return
            except OSError:
                continue
            now = time.monotonic()
            if len(d) < 12 + STATUS_FIXED or d[0] != VERSION or d[1] != T_STATUS_REPLY:
                continue
            nonce = struct.unpack(">I", d[4:8])[0]
            kind, attempt = nonce >> 2 & 3, nonce & 3
            if nonce >> 4 != self.nonce:
                continue
            p = d[12:]
            protocol, _, players, bots, slots, flags, mode, nl, ml = struct.unpack(">HHBBBBBBB", p[:STATUS_FIXED])
            if nl > 32 or ml > 15 or STATUS_FIXED + nl + ml > len(p):
                continue
            # The address that answered, not the game port the reply names: they differ behind a relay
            # or a port mapping (test/run/net.sh NET_RELAY), and a reply keyed by the named port made a
            # candidate never queried, which kept the search open for good. A direct query's reply
            # from an address not queried is dropped for the same reason.
            if not kind and (ip, sport) not in self.cands:
                continue
            c = self.cand(ip, sport)
            sent = self.lan_sent if kind else c["sent"]
            if c["answered"] or attempt >= len(sent):
                continue
            at = STATUS_FIXED + nl + ml
            sid = struct.unpack(">Q", p[at:at + STATUS_ID_BYTES])[0] if len(p) >= at + STATUS_ID_BYTES else 0
            c.update(answered=True, ping=int((now - sent[attempt]) * 1000 + 0.5),
                     status=dict(protocol=protocol, players=players, bots=bots, slots=slots, flags=flags,
                                 name=p[STATUS_FIXED:STATUS_FIXED + nl], map=p[STATUS_FIXED + nl:at], id=sid))
            c["first_t"] = c["first_t"] or sent[attempt]

    def take_master(self):
        n = 0
        for s in self.master_list or []:
            try:
                ip, port = str(s["ip"]), int(s["port"])
                socket.inet_aton(ip)
            except (KeyError, ValueError, TypeError, OSError):
                continue
            if not 0 < port < 65536:
                continue
            c = self.cand(ip, port)
            c["master"] = True
            try:
                sid = int(str(s.get("id", "0")), 16)
            except ValueError:
                sid = 0
            c["info"] = dict(protocol=int(s.get("protocol", 0)), players=int(s.get("players", 0)),
                             bots=int(s.get("bots", 0)), slots=int(s.get("slots", 0)),
                             flags=(1 if s.get("custom_map") else 0) | (2 if s.get("pc_only") else 0),
                             name=str(s.get("name", "")).encode("ascii", "replace")[:32],
                             map=str(s.get("map", "")).encode("ascii", "replace")[:15], id=sid)
            n += 1
        self.master_list = None
        log(f"browse: master listed {n}")

    def step(self):
        """Advance; True while searching."""
        self.receive()
        if self.master_done and self.master_list is not None:
            self.take_master()
        now = time.monotonic()
        if len(self.lan_sent) < self.TRIES and now - self.lan_sent[-1] >= self.TRY_S:
            self.lan_query()
        for c in self.cands.values():
            if c["answered"] or len(c["sent"]) >= self.TRIES or not (c["first"] or c["master"]):
                continue
            if c["sent"] and now - c["sent"][-1] < self.TRY_S:
                continue
            c["sent"].append(now)
            c["first_t"] = c["first_t"] or now
            self.query(c["ip"], c["port"], 0, len(c["sent"]) - 1)
        if not self.master_done or now - self.t0 < self.ANSWER_S:
            return True
        return any(not c["answered"] and (c["first_t"] is None or now - c["first_t"] < self.ANSWER_S)
                   for c in self.cands.values())

    def merged(self):
        """The candidates, one per server id (rows without one kept): of one
        id the answering one with the lowest ping, which takes `first`."""
        keep = {}
        rows = []
        for c in self.cands.values():
            sid = (c["status"] or c["info"] or {}).get("id", 0)
            if not sid:
                rows.append(c)
                continue
            k = keep.get(sid)
            if k is None:
                keep[sid] = c
                continue
            win, lose = (c, k) if (not c["answered"], c["ping"]) < (not k["answered"], k["ping"]) else (k, c)
            win["first"] = win["first"] or lose["first"]
            keep[sid] = win
            log(f"browse: id {sid:016x} at {lose['ip']}:{lose['port']} merged into {win['ip']}:{win['port']}")
        return rows + list(keep.values())

    def entries(self):
        """LIST_ENTRY messages (with their length words), then LIST_END."""
        def rank(c):
            s = c["status"]
            cls = (0 if c["first"] else 3 if not c["answered"] else
                   1 if s["protocol"] == QW_PROTOCOL and not s["flags"] & STATUS_PC_ONLY else 2)
            return cls, c["ping"]
        out = []
        chosen = sorted(self.merged(), key=rank)[:LIST_MAX]
        for i, c in enumerate(chosen):
            s = c["status"] or c["info"] or dict(protocol=0, players=0, bots=0, slots=0, flags=0, name=b"", map=b"")
            state = LIST_UNREACHABLE if not c["answered"] else LIST_OK if s["protocol"] == QW_PROTOCOL else LIST_PROTOCOL
            body = struct.pack(">BBBH4sHBBBBBB", MSG_LIST_ENTRY, i, state, min(c["ping"], 65535),
                               socket.inet_aton(c["ip"]), c["port"], s["players"] & 255, s["bots"] & 255,
                               s["slots"] & 255, s["flags"] & 255, len(s["name"]), len(s["map"])) + s["name"] + s["map"]
            out.append(struct.pack(">H", len(body)) + body)
            log(f"browse: entry {i} state={state} ping={c['ping']} {c['ip']}:{c['port']} "
                f"players={s['players']}/{s['slots']} protocol={s['protocol']} "
                f"name={s['name'].decode(errors='replace')!r} map={s['map'].decode(errors='replace')}")
        out.append(struct.pack(">HBB", 2, MSG_LIST_END, len(chosen)))
        log(f"browse: done entries={len(chosen)} candidates={len(self.cands)} "
            f"s={time.monotonic() - self.t0:.2f}")
        self.sock.close()
        return out


class Stats:
    def __init__(self):
        self.c = collections.Counter()
        self.usb_rtt = []      # downstream frame written -> acknowledged by the client, ms
        self.udp_rtt = []      # datagram sent -> acknowledged by the server, ms
        self.period_bytes = []  # this stats period: bytes of each new downstream frame
        self.period_rtt = []    # this stats period: usb_rtt samples

    @staticmethod
    def spread(values):
        if not values:
            return "n=0"
        v = sorted(values)
        return "n=%d min=%.2f avg=%.2f p50=%.2f p95=%.2f max=%.2f" % (
            len(v), v[0], sum(v) / len(v), v[len(v) // 2], v[min(len(v) - 1, (len(v) * 95) // 100)], v[-1])

    def line(self, what):
        keys = ("up_frames", "up_hello", "down_frames", "down_resent", "msgs_up", "msgs_down", "msgs_dropped_unjoined",
                "msgs_dropped_queue", "udp_out", "udp_in", "server_seq_gaps", "isv_lines", "flushed", "resync_bytes",
                "bad_up", "crc_bad_up")
        log(what, " ".join(f"{k}={self.c[k]}" for k in keys), "| usb_rtt_ms", self.spread(self.usb_rtt),
            "| udp_rtt_ms", self.spread(self.udp_rtt))
        if what == "stats":
            log("period down_bytes", self.spread(self.period_bytes), "| usb_rtt_ms", self.spread(self.period_rtt))
            self.period_bytes, self.period_rtt = [], []


# --- devices: one byte stream each -------------------------------------------------------------------------------

class FtdiContext(ctypes.Structure):
    """struct ftdi_context of libftdi 1.x (ftdi.h), up to the field set here."""
    _fields_ = [("usb_ctx", ctypes.c_void_p), ("usb_dev", ctypes.c_void_p), ("usb_read_timeout", ctypes.c_int),
                ("usb_write_timeout", ctypes.c_int), ("type", ctypes.c_int), ("baudrate", ctypes.c_int),
                ("bitbang_enabled", ctypes.c_ubyte), ("readbuffer", ctypes.c_void_p),
                ("readbuffer_offset", ctypes.c_uint), ("readbuffer_remaining", ctypes.c_uint),
                ("readbuffer_chunksize", ctypes.c_uint), ("writebuffer_chunksize", ctypes.c_uint),
                ("max_packet_size", ctypes.c_uint), ("interface", ctypes.c_int), ("index", ctypes.c_int),
                ("in_ep", ctypes.c_int), ("out_ep", ctypes.c_int), ("bitbang_mode", ctypes.c_ubyte),
                ("eeprom", ctypes.c_void_p), ("error_str", ctypes.c_char_p), ("module_detach_mode", ctypes.c_int)]


class FtdiVersion(ctypes.Structure):
    _fields_ = [("major", ctypes.c_int), ("minor", ctypes.c_int), ("micro", ctypes.c_int),
                ("version_str", ctypes.c_char_p), ("snapshot_str", ctypes.c_char_p)]


def libftdi():
    try:
        lib = ctypes.CDLL("libftdi1.so.2")
    except OSError as error:
        raise SystemExit(f"bridge: libftdi not found ({error}): install libftdi 1.5 "
                         "(Arch: pacman -S libftdi; Debian/Ubuntu: apt install libftdi1-2)")
    ctx = ctypes.POINTER(FtdiContext)
    for name, res, args in (
            ("ftdi_new", ctx, []), ("ftdi_free", None, [ctx]), ("ftdi_get_library_version", FtdiVersion, []),
            ("ftdi_get_error_string", ctypes.c_char_p, [ctx]),
            ("ftdi_set_interface", ctypes.c_int, [ctx, ctypes.c_int]),
            ("ftdi_usb_open_bus_addr", ctypes.c_int, [ctx, ctypes.c_uint8, ctypes.c_uint8]),
            ("ftdi_usb_close", ctypes.c_int, [ctx]),
            ("ftdi_set_bitmode", ctypes.c_int, [ctx, ctypes.c_ubyte, ctypes.c_ubyte]),
            ("ftdi_set_latency_timer", ctypes.c_int, [ctx, ctypes.c_ubyte]),
            ("ftdi_get_latency_timer", ctypes.c_int, [ctx, ctypes.POINTER(ctypes.c_ubyte)]),
            ("ftdi_read_data_set_chunksize", ctypes.c_int, [ctx, ctypes.c_uint]),
            ("ftdi_write_data_set_chunksize", ctypes.c_int, [ctx, ctypes.c_uint]),
            ("ftdi_tcioflush", ctypes.c_int, [ctx]),
            ("ftdi_setdtr", ctypes.c_int, [ctx, ctypes.c_int]),
            ("ftdi_poll_modem_status", ctypes.c_int, [ctx, ctypes.POINTER(ctypes.c_ushort)]),
            ("ftdi_read_data", ctypes.c_int, [ctx, ctypes.c_void_p, ctypes.c_int]),
            ("ftdi_write_data", ctypes.c_int, [ctx, ctypes.c_void_p, ctypes.c_int])):
        try:
            fn = getattr(lib, name)
        except AttributeError:
            raise SystemExit(f"bridge: libftdi1.so.2 lacks {name}: libftdi 1.5 or newer is needed")
        fn.restype, fn.argtypes = res, args
    return lib


class Usb:
    """A real SC64 through libftdi on its USB device node. libftdi detaches
    the kernel serial driver (ftdi_sio) from interface A and libusb attaches
    it again on close. A reader thread copies ftdi_read_data's bytes into a
    pipe, so the bridge selects on the pipe as on any other device."""
    resend = True
    VID, PID = "0403", "6014"
    INTERFACE_A = 1
    AUTO_DETACH, AUTO_DETACH_REATTACH = 0, 2      # enum ftdi_module_detach_mode
    BITMODE_RESET = 0                             # the mode the FT232H's EEPROM sets (the SC64's FIFO)
    MODEM_DSR = 0x20                              # ftdi_poll_modem_status, low byte
    CHUNK = 16384                                 # libftdi read and write transfer size
    SLOT_CHUNK = 1 << 20                          # a custom map's MEMORY_WRITE: 1 MiB, each answered before the next
    slot_pipelined = False

    def __init__(self, want):
        self.lib = libftdi()
        self.ctx = None
        self.opened = False
        self.thread = None
        self.error = None
        self.stopping = False
        self.port, bus, addr, self.serial = self.find(want)
        self.node = f"/dev/bus/usb/{bus:03d}/{addr:03d}"
        self.name = f"SC64 {self.serial or '(no serial)'} at {self.node}"
        if not os.access(self.node, os.R_OK | os.W_OK):
            raise SystemExit(f"bridge: no access to {self.node} ({self.name}): log in at the PC's own seat "
                             "(the uaccess udev rule libftdi installs grants it to the local session) or add "
                             "the udev rule of docs/design/net.md 7.2")
        try:
            self.open(bus, addr)
            self.reset()
        except BaseException:
            self.close()
            raise
        self.rfd, self.wfd = os.pipe()
        os.set_blocking(self.rfd, False)
        self.thread = threading.Thread(target=self.pump, name="sc64-read", daemon=True)
        self.thread.start()

    @classmethod
    def find(cls, want):
        """Every FTDI 0403:6014 in sysfs: (port, bus, address, serial)."""
        found = []
        top = "/sys/bus/usb/devices"
        for port in sorted(os.listdir(top)):
            try:
                ids = [open(f"{top}/{port}/{k}").read().strip() for k in ("idVendor", "idProduct", "busnum", "devnum")]
            except OSError:
                continue
            if ids[:2] != [cls.VID, cls.PID]:
                continue
            try:
                serial = open(f"{top}/{port}/serial").read().strip()
            except OSError:
                serial = ""
            found.append((port, int(ids[2]), int(ids[3]), serial))
        if not found:
            raise SystemExit(f"bridge: no SC64 (FTDI {cls.VID}:{cls.PID}) on USB: plug it in "
                             f"(`lsusb -d {cls.VID}:{cls.PID}` lists it)")
        listed = ", ".join(f"{s or '(no serial)'} at {b}:{a}" for _, b, a, s in found)
        if want == "auto":
            if len(found) > 1:
                log(f"{len(found)} SC64s ({listed}): taking the first; --usb SERIAL or BUS:DEV picks another")
            return found[0]
        parts = want.split(":")
        bus_dev = tuple(map(int, parts)) if len(parts) == 2 and all(p.isdigit() for p in parts) else None
        for dev in found:
            if want == dev[3] or bus_dev == dev[1:3]:
                return dev
        raise SystemExit(f"bridge: no SC64 matches --usb {want} (found {listed})")

    def driver(self):
        """The kernel driver bound to interface A, or None."""
        link = f"/sys/bus/usb/devices/{self.port}/{self.port}:1.0/driver"
        return os.path.basename(os.readlink(link)) if os.path.islink(link) else None

    def check(self, rc, what):
        if rc < 0:
            raise SystemExit(f"bridge: {self.name}: {what} failed ({rc}: {self.why()})")
        return rc

    def why(self):
        return (self.lib.ftdi_get_error_string(self.ctx) or b"").decode(errors="replace")

    def open(self, bus, addr):
        lib = self.lib
        v = lib.ftdi_get_library_version()
        self.ctx = lib.ftdi_new()
        if not self.ctx:
            raise SystemExit("bridge: ftdi_new failed (libusb could not start)")
        # 1.5 re-attaches the kernel driver on close; older versions only detach it.
        self.ctx.contents.module_detach_mode = \
            self.AUTO_DETACH_REATTACH if (v.major, v.minor) >= (1, 5) else self.AUTO_DETACH
        self.check(lib.ftdi_set_interface(self.ctx, self.INTERFACE_A), "selecting interface A")
        before = self.driver()
        rc = lib.ftdi_usb_open_bus_addr(self.ctx, bus, addr)
        if rc == -5:
            raise Busy(f"bridge: {self.name} is busy: another program holds it (sc64deployer still "
                       f"running, or another bridge?); libftdi: {self.why()}")
        if rc in (-4, -8):
            raise SystemExit(f"bridge: cannot open {self.name} ({rc}: {self.why()}): no access to the USB "
                             "node, see docs/design/net.md 7.2")
        self.check(rc, "opening")
        self.opened = True
        log(f"{self.name}: opened interface A with libftdi {v.version_str.decode()}"
            f"{f', {before} detached' if before else ''}")
        self.check(lib.ftdi_set_bitmode(self.ctx, 0xFF, self.BITMODE_RESET), "resetting the bit mode")
        # The FT232H holds a short packet until its latency timer expires (16 ms by default): 1 ms, read back.
        self.check(lib.ftdi_set_latency_timer(self.ctx, 1), "setting the latency timer")
        value = ctypes.c_ubyte()
        self.check(lib.ftdi_get_latency_timer(self.ctx, ctypes.byref(value)), "reading the latency timer")
        log(f"latency timer = {value.value} ms (read back from the FT232H)")
        if value.value != 1:
            log("latency timer is not 1 ms: upstream frames wait up to that long")
        self.check(lib.ftdi_read_data_set_chunksize(self.ctx, self.CHUNK), "setting the read chunk size")
        self.check(lib.ftdi_write_data_set_chunksize(self.ctx, self.CHUNK), "setting the write chunk size")

    def reset(self):
        """SC64 USB reset (03_usb_interface.md): DTR high until DSR high,
        purge, DTR low until DSR low."""
        status = ctypes.c_ushort()
        for level in (1, 0):
            self.check(self.lib.ftdi_setdtr(self.ctx, level), "setting DTR")
            end = time.monotonic() + 1.0
            while True:
                self.check(self.lib.ftdi_poll_modem_status(self.ctx, ctypes.byref(status)), "reading DSR")
                if bool(status.value & self.MODEM_DSR) == bool(level):
                    break
                if time.monotonic() > end:
                    raise SystemExit(f"bridge: SC64 reset timed out (DSR {'on' if level else 'off'})")
                time.sleep(0.001)
            if level:
                self.check(self.lib.ftdi_tcioflush(self.ctx), "purging the buffers")
        log(f"{self.name}: link reset")

    def pump(self):
        """Reader thread: ftdi_read_data returns within a latency period
        (the chip sends its status bytes even with no data)."""
        buf = ctypes.create_string_buffer(self.CHUNK)
        try:
            while not self.stopping:
                n = self.lib.ftdi_read_data(self.ctx, buf, self.CHUNK)
                if n < 0:
                    self.error = f"read failed ({n}: {self.why()})"
                    break
                view = memoryview(buf.raw[:n])
                while view:
                    view = view[os.write(self.wfd, view):]
        except OSError:                 # the read end closed: stopping
            pass
        finally:
            os.close(self.wfd)

    def fds(self):
        return [self.rfd]

    def read(self):
        try:
            data = os.read(self.rfd, 65536)
        except BlockingIOError:
            return b""
        if not data:
            raise SystemExit(f"bridge: {self.name}: {self.error or 'reader stopped'}")
        return data

    def write(self, data):
        buf = ctypes.create_string_buffer(bytes(data), len(data))
        done = 0
        while done < len(data):
            n = self.lib.ftdi_write_data(self.ctx, ctypes.addressof(buf) + done, len(data) - done)
            if n < 0:
                self.error = f"write failed ({n}: {self.why()})"
                raise SystemExit(f"bridge: {self.name}: {self.error}")
            done += n
        return True

    def close(self):
        """Stop the reader, release interface A (the kernel driver comes
        back) and free the context."""
        if self.thread:
            self.stopping = True
            os.close(self.rfd)
            self.thread.join()
            self.thread = None
        opened, self.opened = self.opened, False
        if opened and self.lib.ftdi_usb_close(self.ctx) < 0:
            log(f"{self.name}: close: {self.why()}")
        if self.ctx:
            self.lib.ftdi_free(self.ctx)
            self.ctx = None
        if opened:
            log(f"{self.name}: closed; interface A driver now {self.driver() or 'none'}")


class Fifo:
    """ares' SC64 model: IN carries CMD packets to the guest, OUT its PKT
    packets. Both are opened read-write so neither end ever sees EOF and
    ares' non-blocking opens always find a peer. No resend on a missing
    acknowledgement: ares loses nothing, and its `u` reports a queued copy
    as busy, which the driver would wait on behind the original."""
    resend = False
    # A MEMORY_WRITE (`CMD` 'M') is one atomic pipe write too: 12 + 4084 bytes;
    # ares takes every one waiting in the FIFO at its next poll
    # (tools/ares/sc64-slot.patch), so they go without waiting for answers.
    SLOT_CHUNK = select.PIPE_BUF - 12
    slot_pipelined = True

    def __init__(self, path_in, path_out):
        for p in (path_in, path_out):
            if not os.path.exists(p):
                os.mkfifo(p)
            elif not stat.S_ISFIFO(os.stat(p).st_mode):
                raise SystemExit(f"bridge: {p} is not a FIFO")
        self.out = os.open(path_out, os.O_RDWR | os.O_NONBLOCK)
        self.into = os.open(path_in, os.O_RDWR | os.O_NONBLOCK)
        log(f"ares FIFOs in={path_in} out={path_out}")

    def fds(self):
        return [self.out]

    def read(self):
        try:
            return os.read(self.out, 65536)
        except BlockingIOError:
            return b""

    def write(self, data):
        # One write of at most PIPE_BUF bytes is atomic: ares reads the
        # 12-byte header in one read and drops a short one.
        assert len(data) <= select.PIPE_BUF
        try:
            return os.write(self.into, data) == len(data)
        except BlockingIOError:
            return False


class Listen:
    """Host clients (plat/host/net.c): one connection at a time."""
    resend = True
    SLOT_CHUNK = 256 * 1024
    slot_pipelined = False

    def __init__(self, path):
        # B64_BRIDGE_FAKE_BUSY=N (tests, tools/net/hw-run-test.sh): the first N opens find the
        # device busy, as Usb's after an `sc64deployer upload` (open_device's retries).
        global FAKE_BUSY
        if FAKE_BUSY > 0:
            FAKE_BUSY -= 1
            raise Busy(f"bridge: {path} is busy: B64_BRIDGE_FAKE_BUSY (test)")
        if os.path.exists(path):
            os.unlink(path)
        self.server = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        self.server.bind(path)
        self.server.listen(1)
        self.client = None
        log(f"listening for host clients on {path}")

    def fds(self):
        return [self.client.fileno() if self.client else self.server.fileno()]

    def read(self):
        if not self.client:
            self.client, _ = self.server.accept()
            self.client.setblocking(False)
            log("host client connected")
            return b""
        try:
            data = self.client.recv(65536)
        except BlockingIOError:
            return b""
        if not data:
            log("host client disconnected")
            self.client.close()
            self.client = None
        return data

    def write(self, data):
        if not self.client:
            return False
        self.client.setblocking(True)
        self.client.sendall(data)
        self.client.setblocking(False)
        return True


# --- the bridge ----------------------------------------------------------------------------------------------------

def mapinfo_read(m):
    """engine/net/custom.h b64_mapinfo_read: a dict, or None for a message that breaks a rule."""
    if len(m) != 92 or m[0] != QW_MAPINFO or m[1] != 1:
        return None
    flags, map_bytes, art_bytes = m[2], *struct.unpack_from("<II", m, 4)
    name = m[76:92]
    end = name.find(b"\0")
    if end < 1 or end > 12 or any(name[end:]) or not set(name[:end]) <= NAME_CHARS or name[:end].decode() in STOCK_NAMES:
        return None
    if not 0 < map_bytes <= MAP_MAX or art_bytes > ART_MAX or bool(flags & 1) != bool(art_bytes):
        return None
    return {"flags": flags, "bytes": (map_bytes, art_bytes), "sha": (bytes(m[12:44]), bytes(m[44:76])),
            "name": name[:end].decode()}


def content_id(rom):
    """SERVERINFO's content id: the CRC-32 of the cart pack's whole file table (ROM offset 2 MiB)."""
    with open(rom, "rb") as f:
        f.seek(2 * 1024 * 1024)
        head = f.read(32)
        if head[:4] != b"B64F":
            raise SystemExit(f"bridge: {rom}: no pack at 2 MiB")
        f.seek(2 * 1024 * 1024)
        return zlib.crc32(f.read(struct.unpack_from(">I", head, 12)[0]))


class CustomMap:
    """One custom map for the client of this session: download, cook, slot write (module comment)."""
    WINDOW_ACK = 0.05
    REQ_AGAIN = 1.0
    PROGRESS = 0.25

    def __init__(self, bridge, info):
        self.b, self.info, self.state = bridge, info, "download"
        self.dir = bridge.map_cache
        self.hex = [s.hex() for s in info["sha"]]
        self.paths = [self.dir / f"{self.hex[0]}.map", self.dir / f"{self.hex[1]}.art"]
        slot_at, slot_bytes = bridge.slot
        self.out = self.dir / f"{bridge.content:08x}-{self.hex[0][:16]}-{self.hex[1][:16]}-n64-{slot_bytes}.b64c"
        self.refused = self.out.with_suffix(".refused")
        self.file, self.tries, self.data, self.got, self.next = 0, 0, None, None, 0
        self.t_req = self.t_ack = self.t_progress = 0.0
        self.cook = None
        self.image, self.at, self.answers_owed = b"", 0, 0
        log(f"custom map {info['name']}: map {self.hex[0][:16]} {info['bytes'][0]} B, art {self.hex[1][:16]} "
            f"{info['bytes'][1]} B, slot {slot_bytes} B at {slot_at:#x}")
        if not slot_bytes:
            self.refuse("NO CUSTOM MAP SLOT")
        elif not bridge.cart:
            self.refuse("BRIDGE HAS NO CART ROM")
        else:
            self.advance()

    # messages ----------------------------------------------------------------------------------------------------
    def to_client(self, m):
        self.b.queue_message(struct.pack(">H", len(m)) + m)

    def to_server(self, m):
        if self.b.link == LINK_JOINED:
            self.b.udp_send(T_DATA, struct.pack(">H", len(m)) + m)

    def ready(self, phase, done=0, total=0, rom=0, size=0):
        self.to_client(struct.pack(">BBIIII", MSG_MAPREADY, phase, done, total, rom, size))

    def refuse(self, why):
        log(f"custom map refused: {why}")
        self.to_client(bytes([MSG_MAPREFUSE]) + why.encode()[:46] + b"\0")
        self.state = "failed"

    # download ----------------------------------------------------------------------------------------------------
    def cached(self, k):
        try:
            data = self.paths[k].read_bytes()
        except OSError:
            return False
        return len(data) == self.info["bytes"][k] and hashlib.sha256(data).digest() == self.info["sha"][k]

    def advance(self):
        while self.file < 2:
            size = self.info["bytes"][self.file]
            if not size or self.cached(self.file):
                log(f"custom map: {('map', 'art')[self.file]} {'from the cache' if size else 'none'}")
                self.file += 1
                continue
            # sizes bounded by mapinfo_read before this allocation
            self.chunks = (size + MAP_CHUNK - 1) // MAP_CHUNK
            self.data, self.got, self.next, self.have = bytearray(size), bytearray(self.chunks), 0, 0
            self.state = "download"
            self.request()
            log(f"custom map: downloading {('map', 'art')[self.file]} {size} B")
            return
        if self.refused.exists():
            self.refuse(self.refused.read_text().strip()[:46] or "MAP TOO LARGE FOR N64")
        elif self.out.exists():
            log("custom map: cooked image from the cache")
            self.write_slot()
        else:
            self.start_cook()

    def request(self):
        self.to_server(struct.pack("<BBI", QW_MAPREQ, self.file, self.next))
        self.t_req = time.monotonic()

    def ack(self):
        bits = sum(1 << k for k in range(32) if self.next + 1 + k < self.chunks and self.got[self.next + 1 + k])
        self.to_server(struct.pack("<BBII", QW_MAPACK, self.file, self.next, bits))
        self.t_ack = time.monotonic()

    def chunk(self, m):
        if self.state != "download" or len(m) < 8 or m[1] != self.file:
            return
        index, n = struct.unpack_from("<IH", m, 2)
        size = self.info["bytes"][self.file]
        if index >= self.chunks or len(m) != 8 + n or self.got[index]:
            return
        if n != (size - index * MAP_CHUNK if index + 1 == self.chunks else MAP_CHUNK):
            return
        self.data[index * MAP_CHUNK:index * MAP_CHUNK + n] = m[8:]
        self.got[index] = 1
        self.have += n
        while self.next < self.chunks and self.got[self.next]:
            self.next += 1
        if self.next < self.chunks:
            return
        self.ack()
        if hashlib.sha256(self.data).digest() != self.info["sha"][self.file]:
            self.tries += 1
            log(f"custom map: {('map', 'art')[self.file]} hash mismatch ({self.tries})")
            if self.tries >= 3:
                return self.refuse("DOWNLOAD HASH MISMATCH")
            self.got, self.next, self.have = bytearray(self.chunks), 0, 0
            return self.request()
        tmp = self.paths[self.file].with_name(f"{self.paths[self.file].name}.{os.getpid()}.part")
        tmp.write_bytes(self.data)
        tmp.replace(self.paths[self.file])
        log(f"custom map: {('map', 'art')[self.file]} downloaded {size} B, hash checked")
        self.file += 1
        self.data = self.got = None
        self.advance()

    # cook and write ----------------------------------------------------------------------------------------------
    def start_cook(self):
        b = self.b
        cmd = shlex.split(os.environ.get("B64_COOK") or shlex.quote(sys.executable)) + [
            "-m", "tools.cook.n64_custom", "cook", "--rom", str(b.cart), "--map", str(self.paths[0]),
            "--target", "n64", "--slot", str(b.slot[1]), "--name", self.info["name"], "-o", str(self.out),
            "--report", str(self.out.with_suffix(".json"))]
        if self.info["bytes"][1]:
            cmd[cmd.index("--target"):cmd.index("--target")] = ["--art-blob", str(self.paths[1])]
        if b.host_bin:
            cmd += ["--host", str(b.host_bin)]
        self.cook_log = open(self.dir / "cook.log", "ab")
        self.cook = subprocess.Popen(cmd, cwd=ROOT, stdout=self.cook_log, stderr=subprocess.STDOUT)
        self.t_cook = time.monotonic()
        self.state = "cook"
        log(f"custom map: cooking for the N64 (slot {b.slot[1]} B): {' '.join(cmd)}")

    def cook_done(self, rc):
        self.cook_log.close()
        log(f"custom map: cook exit {rc} after {time.monotonic() - self.t_cook:.1f} s")
        if rc == 0:
            return self.write_slot()
        if rc == 3:
            proof = [line for line in open(self.dir / "cook.log", errors="replace").read().splitlines()
                     if line.startswith("custom: fit")][-8:]
            for line in proof:
                log(line)
            self.refused.write_text("MAP TOO LARGE FOR N64\n" + "\n".join(proof) + "\n")
            return self.refuse("MAP TOO LARGE FOR N64")
        self.refuse("CUSTOM MAP INVALID" if rc == 2 else "CUSTOM MAP COOK FAILED")

    def write_slot(self):
        self.image = self.out.read_bytes()
        if len(self.image) > self.b.slot[1]:
            return self.refuse("MAP TOO LARGE FOR N64")
        self.at, self.answers_owed, self.state = 0, 0, "write"
        self.t_write = time.monotonic()
        self.ready(PHASE_WRITE, 0, len(self.image))

    def write_step(self):
        dev, b = self.b.dev, self.b
        for a in [a for a in b.answers if a[1] == b"M"]:
            b.answers.remove(a)
            if a[0] != b"CMP":
                return self.refuse("SLOT WRITE FAILED")
            self.answers_owed -= 1
        while self.at < len(self.image) and (dev.slot_pipelined or not self.answers_owed):
            piece = self.image[self.at:self.at + dev.SLOT_CHUNK]
            if not dev.write(b"CMDM" + struct.pack(">II", b.slot[0] + self.at, len(piece)) + piece):
                return                  # the FIFO is full: the next pass
            self.at += len(piece)
            self.answers_owed += 1
        if self.at == len(self.image) and not self.answers_owed:
            log(f"custom map: slot written, {len(self.image)} B at {b.slot[0]:#x} in "
                f"{time.monotonic() - self.t_write:.2f} s")
            self.ready(PHASE_READY, len(self.image), len(self.image), b.slot[0], len(self.image))
            self.state = "done"

    def step(self):
        now = time.monotonic()
        if self.state == "download":
            done = self.info["bytes"][0] + self.have if self.file else self.have
            if now - self.t_req > self.REQ_AGAIN and not self.have:
                self.request()
            elif now - self.t_ack > self.WINDOW_ACK:
                self.ack()
            if now - self.t_progress > self.PROGRESS:
                self.ready(PHASE_DOWNLOAD, done, sum(self.info["bytes"]))
                self.t_progress = now
        elif self.state == "cook":
            if now - self.t_progress > 1.0:
                self.ready(PHASE_COOK)
                self.t_progress = now
            rc = self.cook.poll()
            if rc is not None:
                self.cook_done(rc)
        elif self.state == "write":
            if now - self.t_progress > self.PROGRESS:
                self.ready(PHASE_WRITE, self.at, len(self.image))
                self.t_progress = now
            self.write_step()

    def stop(self):
        if self.cook and self.cook.poll() is None:
            self.cook.terminate()
            self.cook.wait()


class Bridge:
    def __init__(self, device, server, stats, master="", lan=None, lan_port=GAME_PORT,
                 cart=None, host_bin=None, map_cache=None):
        self.dev, self.server, self.st = device, server, stats
        self.first = server             # --server: the server list's first entry
        self.master, self.lan, self.lan_port = master, lan, lan_port
        self.browse = None              # the server list being searched
        self.buf = b""
        self.udp = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.udp.setblocking(False)
        self.client_up = False          # the client said HELLO
        # Downstream numbering continues across the client's HELLOs and
        # starts anywhere: a frame of an earlier session (or bridge) still in
        # the SC64 never carries the seq a new frame is given.
        self.down_seq = random.randrange(0x10000)
        self.outstanding = None         # [seq, frame, time written or None: not yet taken by the device]
        self.queue = collections.deque()
        self.up_seq = 0                 # newest upstream frame seq
        self.up_ack = 0                 # newest upstream frame's ack
        self.link = LINK_NONE
        self.client_id = 0
        self.token = 0
        self.udp_seq = 0
        self.udp_ack = 0                # newest server seq
        self.sent_at = {}               # udp seq -> time
        self.last_hello = self.last_to_server = self.last_from_server = 0.0
        self.isv = b""
        self.answers = []               # CMP/ERR packets: (token, command, payload)
        self.status = False             # read the cart's status words every stats line (a real SC64)
        # custom maps: the cart ROM (its pack's content id), b64-host for the fit proof, the cache,
        # the slot the client reported in its HELLO, this session's map
        self.cart, self.host_bin = cart, host_bin
        self.content = content_id(cart) if cart else 0
        self.map_cache = pathlib.Path(map_cache or os.environ.get("B64_MAP_CACHE") or
                                      pathlib.Path(os.environ.get("XDG_CACHE_HOME") or pathlib.Path.home() / ".cache")
                                      / "build64/maps")
        self.map_cache.mkdir(parents=True, exist_ok=True)
        self.slot = (0, 0)
        self.custom = None

    # USB side ----------------------------------------------------------------------------------------------------
    def command(self, cmd, arg0=0, arg1=0, data=b""):
        return self.dev.write(b"CMD" + cmd + struct.pack(">II", arg0, arg1) + data)

    def usb_in(self, data):
        self.buf += data
        while True:
            start = min((i for i in (self.buf.find(b"PKT"), self.buf.find(b"CMP"), self.buf.find(b"ERR")) if i >= 0),
                        default=-1)
            if start < 0:
                keep = 2 if len(self.buf) >= 2 else len(self.buf)
                self.st.c["resync_bytes"] += len(self.buf) - keep
                self.buf = self.buf[len(self.buf) - keep:]
                return
            if start:
                self.st.c["resync_bytes"] += start
                self.buf = self.buf[start:]
            if len(self.buf) < 8:
                return
            token, code, length = self.buf[:3], self.buf[3:4], struct.unpack(">I", self.buf[4:8])[0]
            if length > 65536:
                self.st.c["resync_bytes"] += 1
                self.buf = self.buf[1:]
                continue
            if len(self.buf) < 8 + length:
                return
            payload, self.buf = self.buf[8:8 + length], self.buf[8 + length:]
            if token == b"PKT":
                self.packet(code, payload)
            else:
                self.answers.append((token, code, payload))

    def packet(self, code, payload):
        if code == b"U" and len(payload) >= 4:
            kind, size = payload[0], int.from_bytes(payload[1:4], "big")
            data = payload[4:4 + size]
            if kind == USB_TYPE:
                self.frame_up(data)
            else:
                log(f"usb datatype {kind:#x}: {data[:80]!r}")
        elif code == b"I":
            self.isv += payload
            while b"\n" in self.isv:
                line, self.isv = self.isv.split(b"\n", 1)
                self.st.c["isv_lines"] += 1
                log("isv:", line.decode(errors="replace"))
        elif code == b"G":
            # The client did not read the downstream frame within 1 s.
            self.st.c["flushed"] += 1
            if self.outstanding:
                seq, frame, _ = self.outstanding
                self.outstanding = None
                self.write_down(seq, frame)
                self.st.c["down_resent"] += 1

    def client_hello(self, why):
        """A (re)started client, or one heard for the first time: it joins
        again (a new slot, or with the token its old one, whose pad ticks the
        server starts over) and gets the link state first."""
        log(f"client {why}: link frames reset")
        self.client_up = True
        # A frame already in ares' FIFO is still read and acknowledged; a
        # second one written behind it would keep `u` busy after the first
        # one's `m` (net.md 3.3) and stop the client's receive for good.
        if self.dev.resend or not (self.outstanding and self.outstanding[2] is not None):
            self.outstanding = None
        self.up_seq = 0
        self.queue.clear()
        self.link = LINK_CONNECTING if self.server else LINK_NONE
        self.last_hello = 0.0
        log("link connecting" if self.server else "link none: no server until the client's CONNECT")
        self.queue.append(self.link_message())
        if self.custom:
            self.custom.stop()
            self.custom = None

    def list_request(self):
        """LIST_REQ: leave any server, search (Browse); the entries follow."""
        if self.link == LINK_JOINED:
            self.udp_send(T_BYE)
        self.server, self.token, self.client_id = None, 0, 0
        self.queue.clear()
        self.set_link(LINK_NONE)
        if self.custom:                 # the server left: its map's download too
            self.custom.stop()
            self.custom = None
        self.browse = Browse(self.master, self.lan, self.lan_port, self.first)

    def connect(self, m):
        """CONNECT: index u8, IPv4 BE32, port BE16: a new session there."""
        if len(m) < 8:
            return
        self.server = (socket.inet_ntoa(m[2:6]), struct.unpack(">H", m[6:8])[0])
        self.token, self.client_id, self.udp_ack, self.last_hello = 0, 0, 0, 0.0
        log(f"connect {self.server[0]}:{self.server[1]} (entry {m[1]})")
        self.set_link(LINK_CONNECTING)

    def frame_up(self, f):
        if len(f) < FRAME_HEADER + FRAME_CRC or f[0] != FRAME_VERSION:
            self.st.c["bad_up"] += 1
            return
        if struct.unpack(">I", f[-FRAME_CRC:])[0] != zlib.crc32(f[:-FRAME_CRC]):
            self.st.c["crc_bad_up"] += 1
            return
        f = f[:-FRAME_CRC]
        kind, seq, ack, length = f[1], *struct.unpack(">HHH", f[2:8])
        if kind == F_HELLO:
            self.st.c["up_hello"] += 1
            # its payload: the custom-map slot, ROM offset and bytes (docs/formats/n64-custom.md 4)
            if length >= 8 and len(f) >= FRAME_HEADER + 8:
                slot = struct.unpack(">II", f[FRAME_HEADER:FRAME_HEADER + 8])
                if slot != self.slot:
                    log(f"client slot {slot[1]} B at {slot[0]:#x}")
                self.slot = slot
            self.client_hello("HELLO")
            return
        if kind != F_DATA or FRAME_HEADER + length != len(f):
            self.st.c["bad_up"] += 1
            return
        if not self.client_up:
            # Its HELLO went before this bridge listened (or was purged).
            self.client_hello("DATA before HELLO")
        self.st.c["up_frames"] += 1
        self.up_seq = seq
        self.up_ack = ack
        if self.outstanding and self.outstanding[2] is not None and ack == self.outstanding[0]:
            self.st.usb_rtt.append((time.monotonic() - self.outstanding[2]) * 1000.0)
            self.st.period_rtt.append(self.st.usb_rtt[-1])
            self.outstanding = None
        at, msgs = FRAME_HEADER, []
        while at + 2 <= len(f):
            n = struct.unpack(">H", f[at:at + 2])[0]
            if not n or at + 2 + n > len(f):
                break
            msgs.append(f[at:at + 2 + n])
            at += 2 + n
        self.st.c["msgs_up"] += len(msgs)
        # the browser's messages are the bridge's own
        for m in [m for m in msgs if m[2] in (MSG_LIST_REQ, MSG_CONNECT)]:
            msgs.remove(m)
            if m[2] == MSG_LIST_REQ:
                self.list_request()
            else:
                self.connect(m[2:])
        if self.link != LINK_JOINED:
            self.st.c["msgs_dropped_unjoined"] += len(msgs)
            return
        payload = b""
        for m in msgs:
            if len(payload) + len(m) > MSG_MAX + 2:
                self.udp_send(T_DATA, payload)
                payload = b""
            payload += m
        if payload:
            self.udp_send(T_DATA, payload)
        if QW_BYE in msgs:
            # The client left (DISCONNECT): no reconnecting on the server's
            # silence (each would be a join the server times out) until its
            # next HELLO.
            log("client BYE: left")
            self.client_up = False
            self.link = LINK_NONE
            self.token = 0
            self.outstanding = None
            self.queue.clear()

    def write_down(self, seq, frame):
        """Hand the frame to the device; one the device cannot take now
        (a full pipe, no host client) stays outstanding and is retried."""
        self.outstanding = [seq, frame, None]
        if self.dev.write(b"CMDU" + struct.pack(">II", USB_TYPE, len(frame)) + frame):
            self.outstanding[2] = time.monotonic()
            self.st.c["down_frames"] += 1

    def pump_down(self):
        if self.client_up and self.outstanding and self.outstanding[2] is None:
            self.write_down(*self.outstanding[:2])
        elif self.dev.resend and self.outstanding and self.outstanding[2] is not None and \
                time.monotonic() - self.outstanding[2] > RESEND_AFTER:
            self.st.c["down_resent"] += 1
            self.write_down(*self.outstanding[:2])
        if not self.client_up or self.outstanding or not self.queue:
            return
        payload = b""
        while self.queue and FRAME_HEADER + len(payload) + len(self.queue[0]) + FRAME_CRC <= FRAME_MAX:
            payload += self.queue.popleft()
        seq = (self.down_seq + 1) & 0xFFFF
        self.down_seq = seq
        frame = struct.pack(">BBHHH", FRAME_VERSION, F_DATA, seq, self.up_seq, len(payload)) + payload
        frame += struct.pack(">I", zlib.crc32(frame))
        self.st.period_bytes.append(len(frame))
        self.write_down(seq, frame)

    def queue_message(self, m):
        if len(m) > MSG_MAX + 2:
            self.st.c["msgs_dropped_size"] += 1
            return
        if len(self.queue) >= QUEUE_MAX:
            self.queue.popleft()
            self.st.c["msgs_dropped_queue"] += 1
        self.queue.append(m)

    def link_message(self):
        body = struct.pack(">BBHI", MSG_LINK, self.link, self.client_id, self.token)
        return struct.pack(">H", len(body)) + body

    def set_link(self, state):
        if state != self.link:
            self.link = state
            log(f"link {['none', 'connecting', 'joined'][state]} client={self.client_id}")
            if self.client_up:
                self.queue_message(self.link_message())

    # UDP side ----------------------------------------------------------------------------------------------------
    def udp_send(self, kind, payload=b""):
        if not self.server:
            return
        self.udp_seq += 1
        now = time.monotonic()
        self.sent_at[self.udp_seq] = now
        if len(self.sent_at) > 256:
            for s in sorted(self.sent_at)[:-128]:
                del self.sent_at[s]
        try:
            self.udp.sendto(struct.pack(">BBHII", VERSION, kind, self.client_id, self.udp_seq, self.udp_ack) + payload,
                            self.server)
            self.st.c["udp_out"] += 1
        except OSError as error:
            if error.errno not in (errno.ECONNREFUSED, errno.ENETUNREACH, errno.EAGAIN):
                raise
        self.last_to_server = now

    def udp_in(self):
        while True:
            try:
                d, source = self.udp.recvfrom(65536)
            except (BlockingIOError, ConnectionRefusedError):
                return
            if len(d) < UDP_HEADER or d[0] != VERSION:
                continue
            if source != self.server:
                continue                # a server left for the browser may still send
            kind, cid, seq, ack = d[1], *struct.unpack(">HII", d[2:12])
            now = time.monotonic()
            self.st.c["udp_in"] += 1
            self.last_from_server = now
            if self.udp_ack and seq > self.udp_ack + 1:
                self.st.c["server_seq_gaps"] += seq - self.udp_ack - 1
            self.udp_ack = max(self.udp_ack, seq)
            if ack in self.sent_at:
                self.st.udp_rtt.append((now - self.sent_at[ack]) * 1000.0)
                for s in [s for s in self.sent_at if s <= ack]:
                    del self.sent_at[s]
            if kind == T_WELCOME and len(d) >= UDP_HEADER + 10:
                self.token = struct.unpack(">I", d[12:16])[0]
                self.client_id = cid
                log(f"WELCOME client={cid} server_tick={struct.unpack('>I', d[16:20])[0]}")
                self.set_link(LINK_JOINED)
            elif kind == T_BYE:
                log("server refused or ended the session")
                self.token = 0
                self.set_link(LINK_CONNECTING)
            elif kind == T_DATA and self.link == LINK_JOINED:
                at = UDP_HEADER
                while at + 2 <= len(d):
                    n = struct.unpack(">H", d[at:at + 2])[0]
                    if not n or at + 2 + n > len(d):
                        break
                    m = d[at + 2:at + 2 + n]
                    if m[0] == QW_MAPCHUNK:
                        if self.custom:     # the bridge's own download: never queued to the client
                            self.custom.chunk(m)
                    else:
                        if m[0] == QW_MAPINFO and self.client_up:
                            info = mapinfo_read(m)
                            if info and not (self.custom and self.custom.info["sha"] == info["sha"]):
                                if self.custom:
                                    self.custom.stop()
                                self.custom = CustomMap(self, info)
                        self.queue_message(d[at:at + 2 + n])
                        self.st.c["msgs_down"] += 1
                    at += 2 + n

    def timers(self):
        now = time.monotonic()
        if not self.client_up:
            return
        if self.link == LINK_JOINED and now - self.last_from_server > SERVER_SILENT:
            log("server silent: reconnecting")
            self.set_link(LINK_CONNECTING)
        if self.link == LINK_CONNECTING and self.server and now - self.last_hello > HELLO_EVERY:
            self.last_hello = now
            self.last_from_server = now
            self.udp_send(T_HELLO, struct.pack(">I", self.token))
        elif self.link == LINK_JOINED and now - self.last_to_server > KEEPALIVE_EVERY:
            self.udp_send(T_DATA)

    def run(self, stats_every, stop):
        last_stats = time.monotonic()
        while not stop():
            browse = [self.browse.sock] if self.browse else []
            ready, _, _ = select.select(self.dev.fds() + [self.udp] + browse, [], [], 0.002)
            if self.udp in ready:
                self.udp_in()
            if self.browse and not self.browse.step():
                for m in self.browse.entries():
                    self.queue_message(m)
                self.browse = None
            for fd in self.dev.fds():
                if fd in ready:
                    data = self.dev.read()
                    if data:
                        self.usb_in(data)
            self.timers()
            if self.custom:
                self.custom.step()
            self.pump_down()
            if stats_every and time.monotonic() - last_stats >= stats_every:
                last_stats = time.monotonic()
                self.st.line("stats")
                o = self.outstanding
                log("state outstanding=%s age_s=%s up_seq=%d up_ack=%d queue=%d" % (
                    o[0] if o else "none", "%.2f" % (time.monotonic() - o[2]) if o and o[2] else "-",
                    self.up_seq, self.up_ack, len(self.queue)))
                if self.status:
                    self.command(b"m", STATUS_ADDR, 4 * len(STATUS_NAMES))
            for a in [a for a in self.answers if a[1] == b"m"]:
                self.answers.remove(a)
                cart_status(a[2])
        if self.link == LINK_JOINED:
            self.udp_send(T_BYE)


def address(text):
    host, _, port = text.rpartition(":")
    return socket.gethostbyname(host or "127.0.0.1"), int(port)


def main():
    global LOG
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--server", type=address, help="HOST:PORT of b64-server: joined at the client's HELLO, and the "
                                                   "server list's first entry")
    ap.add_argument("--master", default=DEFAULT_MASTER, metavar="URL",
                    help="the master server for the server list (default %r; empty: LAN only)" % DEFAULT_MASTER)
    ap.add_argument("--lan", action="append", metavar="ADDR",
                    help="broadcast address of the LAN search (repeatable; default 255.255.255.255 and every "
                         "interface's)")
    ap.add_argument("--lan-port", type=int, default=GAME_PORT, metavar="N",
                    help="first port of the LAN search (it asks %d ports from it)" % LAN_PORTS)
    dev = ap.add_mutually_exclusive_group()
    dev.add_argument("--usb", metavar="auto|SERIAL|BUS:DEV")
    dev.add_argument("--fifo", nargs=2, metavar=("IN", "OUT"))
    dev.add_argument("--listen", metavar="PATH")
    ap.add_argument("--probe", action="store_true",
                    help="open the SC64 (--usb, default auto), reset the link, print its identifier, firmware "
                         "version and latency timer, close")
    ap.add_argument("--isv", type=lambda s: int(s, 0), metavar="OFFSET",
                    help="real SC64: print the ROM's IS-Viewer log (ROM offset, usually 0x03FF0000)")
    ap.add_argument("--log", metavar="FILE")
    ap.add_argument("--stats", type=float, default=10.0, metavar="SECONDS", help="stats line period (0: none)")
    ap.add_argument("--cart", metavar="ROM", help="custom maps: the ROM the console runs (its pack is the cook's base)")
    ap.add_argument("--host-bin", metavar="B64HOST", help="custom maps: b64-host of that pack, for the map pool proof")
    ap.add_argument("--map-cache", metavar="DIR", help="custom maps: the cache (default B64_MAP_CACHE or "
                    "~/.cache/build64/maps)")
    ns = ap.parse_args()
    if ns.probe:
        if ns.fifo or ns.listen:
            ap.error("--probe takes a real SC64 (--usb)")
        ns.usb = ns.usb or "auto"
    elif not (ns.usb or ns.fifo or ns.listen):
        ap.error("one of --usb, --fifo, --listen is required")
    if ns.log:
        LOG = open(ns.log, "a", buffering=1)
    stopping = []
    signal.signal(signal.SIGINT, lambda *_: stopping.append(1))
    signal.signal(signal.SIGTERM, lambda *_: stopping.append(1))
    device = open_device(lambda: Usb(ns.usb) if ns.usb else Fifo(*ns.fifo) if ns.fifo else Listen(ns.listen))
    try:
        stats = Stats()
        bridge = Bridge(device, ns.server, stats, ns.master, ns.lan, ns.lan_port,
                        ns.cart, ns.host_bin, ns.map_cache)
        if ns.probe:
            identify(bridge)
            version(bridge)
            bridge.command(b"m", STATUS_ADDR, 4 * len(STATUS_NAMES))
            cart_status(answer(bridge, b"m"))
            return
        log(f"server {'%s:%d' % ns.server if ns.server else 'none (the client chooses)'} master {ns.master or '-'}")
        if ns.usb:
            identify(bridge)
            bridge.status = True
            if ns.isv is not None:
                config(bridge, 1, 1)               # ROM_WRITE_ENABLE
                config(bridge, 4, ns.isv)          # ISV_ADDRESS
                log(f"IS-Viewer at ROM offset {ns.isv:#010x}")
        # tools/net/hw-run.sh waits for this line (or the bridge's exit) before it tells the player anything
        log("ready")
        try:
            bridge.run(ns.stats, lambda: bool(stopping))
        finally:
            if ns.usb and ns.isv is not None and not device.error:
                config(bridge, 4, 0)
                config(bridge, 1, 0)
            if ns.usb and not device.error:
                bridge.command(b"m", STATUS_ADDR, 4 * len(STATUS_NAMES))
                cart_status(answer(bridge, b"m"), "cart-end")
            stats.line("summary")
    finally:
        if ns.usb:
            device.close()


def answer(bridge, cmd, seconds=1.0):
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        for i, (token, code, payload) in enumerate(bridge.answers):
            if code == cmd:
                del bridge.answers[i]
                if token != b"CMP":
                    raise SystemExit(f"bridge: SC64 command {cmd!r} failed")
                return payload
        ready, _, _ = select.select(bridge.dev.fds(), [], [], 0.05)
        if ready:
            bridge.usb_in(bridge.dev.read())
    raise SystemExit(f"bridge: no answer from the SC64 to {cmd!r}")


def identify(bridge):
    bridge.command(b"v")
    ident = answer(bridge, b"v")
    if ident != b"SCv2":
        raise SystemExit(f"bridge: identifier {ident!r}, not SCv2")
    log("SC64 identifier SCv2")


def version(bridge):
    bridge.command(b"V")
    v = answer(bridge, b"V")
    if len(v) < 8:
        raise SystemExit(f"bridge: version answer {v!r} is short")
    log("SC64 firmware v%d.%d.%d" % struct.unpack(">HHI", v[:8]))


def config(bridge, ident, value):
    bridge.command(b"C", ident, value)
    answer(bridge, b"C")


def cart_status(data, what="cart"):
    """One `cart` log line of the cart's status words, when they are there."""
    if len(data) < 4 * len(STATUS_NAMES):
        return
    words = struct.unpack(">%dI" % len(STATUS_NAMES), data[:4 * len(STATUS_NAMES)])
    if words[0] == STATUS_MAGIC:
        log(what, " ".join(f"{k}={v}" for k, v in zip(STATUS_NAMES[1:], words[1:])))


if __name__ == "__main__":
    main()
