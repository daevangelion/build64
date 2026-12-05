#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""The server list's host test (docs/specs/net-master.md 4, item 2), and the
port mapping against stand-in gateways.

    test/run/net-master.py [--build-dir DIR] [--evidence DIR] [browse] [portmap] [selftest] [pconly] [n64]
                           [pconly-n64]

browse: a local master (tools/master/local.js: the Worker's logic on the
in-memory KV, run by bun) and three servers on a free block of four UDP
ports P..P+3:
  P    "Public Server", --public: heartbeats to the local master, its port
       mapped on a stand-in UPnP gateway (B64_UPNP_SSDP);
  P+1  "LAN Server", not public;
  P+2  "Old Version", not public, --test-protocol 3;
and one dead entry: a heartbeat for port P+3 from 127.0.0.2, where no server
runs. Then three clients, one after the other, open the SERVER BROWSER and
join its first row:
  pc       b64-host with the PC's in-process search (B64_NET_BROWSE),
           test/scenes/net-master-browse.route;
  bridge   b64-host as the cart's thin client (B64_NET_SOCKET) through
           tools/net/bridge.py --listen, without --server, the same route;
  b64-pc   the PC client itself on a virtual display (xvfb-run), its server
           screen's SERVER BROWSER (test/scenes/net-master-browse-pc.route).
Each searches the master and the LAN (loopback broadcast 127.255.255.255,
ports P..P+3). Pass: each lists exactly the four addresses (the two
servers of this protocol answering, with pings, first and by ping; the old
version greyed; the dead entry unreachable last), joins its first row and
reaches PLAYING with world hash checks and no mismatch; the public server's
heartbeat was taken (HTTP 200) and its port mapped and removed.
Each client takes a picture of its browser (pc-00.ppm, bridge-00.ppm,
b64-pc-00.ppm).

pconly: two LAN servers, "Custom Map Server" (--test-flags 3: CUSTOM and
PC_ONLY) and "LAN Server". The cart's thin client through the bridge
(test/scenes/net-master-pconly.route) lists LAN Server first and the
PC-only server after it, greyed with PC ONLY; its cursor passes over that
row and it joins row 0. Then b64-pc, with only the PC-only server up,
lists it joinable and joins it.

portmap: three short public servers (--no-master) against stand-in
gateways: UPnP-IGD (SSDP, description, SOAP), NAT-PMP, PCP; and one with no
gateway answering (not mapped, not fatal).

selftest: the verdict code on synthetic client logs, with negative
controls (a missing, an extra and a misordered entry fail).

n64 (item 3; one ares slot): the browse setup with the servers' tick
stretched to ares's pace (--tick-us, default 58,000 us), the bridge on
ares's SC64 FIFOs (--fifo, no --server), and the cart playing
test/scenes/net-master-browse.route (test/run/scene.sh --ares, ARES_SC64=1;
B64_PACK the pack of BUILD_DIR's build64.z64): the same list, the join of
its first row, PLAYING, hashes equal.

pconly-n64 (one ares slot): pconly's cart half on ares (servers at
--tick-us), its pictures (ares-test-*.ppm) the browser with a PC ONLY row.

dup: one server at two addresses (include/b64/net.h STATUS_REPLY's server
id): "Public Server" (--public, port P, listed by the local master at
127.0.0.1) and "LAN Server" (P+1), searched on the LAN at 127.255.255.255
and at this host's LAN address (both answer from each address). The PC's
search and the cart's thin client through the bridge each list each server
once (2 rows from 4 addresses: the search logs 2 merges), each server's row
the lower-ping address, and join row 0. dup-n64 (one ares slot): the
bridge's list on ares, the same checks.

Binaries from BUILD_DIR (env or --build-dir): host/b64-server, host/b64-host,
build64.z64 (make B64_GAME=blood B64_PACK=... host server). Evidence:
$B64_WORK/evidence/net/NetMaster/<test>/, summary.txt there.
"""
import argparse
import http.client
import http.server
import json
import os
import pathlib
import re
import shutil
import socket
import struct
import subprocess
import sys
import threading
import time

ROOT = pathlib.Path(__file__).resolve().parents[2]
WORK = pathlib.Path(os.environ.get("B64_WORK", pathlib.Path.home() / "work/build64"))
OK, UNREACHABLE, PROTOCOL = 0, 1, 2
LIST_RE = re.compile(r"^qw-client: list (\d+) state=(\d+) ping=(\d+) addr=([\d.]+):(\d+) players=(\d+) bots=(\d+) "
                     r"slots=(\d+) flags=(\d+) map=(\S*) name=(.*)$")


def free_tcp():
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    p = s.getsockname()[1]
    s.close()
    return p


def free_udp_block(n=4):
    """A base port with n free consecutive UDP ports (and n more after them,
    for the stand-in gateways)."""
    for base in range(31000, 60000, 37):
        socks = []
        try:
            for p in range(base, base + 2 * n):
                s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
                s.bind(("0.0.0.0", p))
                socks.append(s)
            return base
        except OSError:
            continue
        finally:
            for s in socks:
                s.close()
    raise SystemExit("net-master: no free UDP port block")


class Proc:
    def __init__(self, name, cmd, log, env=None):
        self.name, self.log = name, log
        self.f = open(log, "w")
        self.p = subprocess.Popen(cmd, stdout=self.f, stderr=subprocess.STDOUT, env={**os.environ, **(env or {})},
                                  cwd=ROOT)

    def text(self):
        self.f.flush()
        return pathlib.Path(self.log).read_text(errors="replace")

    def wait_for(self, pattern, timeout):
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            if re.search(pattern, self.text(), re.M):
                return True
            if self.p.poll() is not None:
                return bool(re.search(pattern, self.text(), re.M))
            time.sleep(0.1)
        return False

    def stop(self, timeout=15):
        if self.p.poll() is None:
            self.p.terminate()
            try:
                self.p.wait(timeout)
            except subprocess.TimeoutExpired:
                self.p.kill()
                self.p.wait()
        self.f.close()
        return self.p.returncode


class Verdict:
    def __init__(self, name):
        self.name, self.items = name, []

    def check(self, what, ok, detail=""):
        self.items.append((bool(ok), what, str(detail)))
        return ok

    def ok(self):
        return all(i[0] for i in self.items)

    def text(self):
        return "\n".join([f"{self.name}: {'PASS' if self.ok() else 'FAIL'}"] +
                         [f"  {'ok  ' if ok else 'FAIL'} {w}: {d}" for ok, w, d in self.items])


# --- stand-in gateways -----------------------------------------------------------------------------------------
class FakeIgd:
    """SSDP on udp_port answering with a description on an HTTP server whose
    WANIPConnection:1 control URL takes AddPortMapping, GetExternalIPAddress,
    DeletePortMapping (recorded in calls)."""
    SERVICE = "urn:schemas-upnp-org:service:WANIPConnection:1"

    def __init__(self, udp_port):
        self.calls = []
        igd = self

        class Handler(http.server.BaseHTTPRequestHandler):
            def log_message(self, *args):
                pass

            def do_GET(self):
                body = ("<?xml version=\"1.0\"?><root><device><deviceList><device><serviceList><service>"
                        "<serviceType>urn:schemas-upnp-org:service:WANCommonInterfaceConfig:1</serviceType>"
                        "<controlURL>/common</controlURL></service><service>"
                        f"<serviceType>{igd.SERVICE}</serviceType><controlURL>/ctl</controlURL></service>"
                        "</serviceList></device></deviceList></device></root>").encode()
                self.send_response(200)
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)

            def do_POST(self):
                data = self.rfile.read(int(self.headers.get("Content-Length", "0"))).decode()
                action = self.headers.get("SOAPAction", "").strip('"').split("#")[-1]
                igd.calls.append((action, data))
                inner = "<NewExternalIPAddress>203.0.113.9</NewExternalIPAddress>" if action == "GetExternalIPAddress" else ""
                body = (f"<?xml version=\"1.0\"?><s:Envelope><s:Body><u:{action}Response xmlns:u=\"{igd.SERVICE}\">"
                        f"{inner}</u:{action}Response></s:Body></s:Envelope>").encode()
                self.send_response(200 if self.path == "/ctl" else 404)
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)

        self.http = http.server.HTTPServer(("127.0.0.1", 0), Handler)
        self.udp = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.udp.bind(("127.0.0.1", udp_port))
        self.udp.settimeout(0.2)
        self.stop_flag = False
        threading.Thread(target=self.http.serve_forever, daemon=True).start()
        self.thread = threading.Thread(target=self.ssdp, daemon=True)
        self.thread.start()

    def ssdp(self):
        while not self.stop_flag:
            try:
                d, src = self.udp.recvfrom(2048)
            except OSError:
                continue
            if d.startswith(b"M-SEARCH") and b"InternetGatewayDevice" in d:
                self.calls.append(("M-SEARCH", d.decode(errors="replace")))
                loc = f"http://127.0.0.1:{self.http.server_port}/desc.xml"
                self.udp.sendto(f"HTTP/1.1 200 OK\r\nCACHE-CONTROL: max-age=120\r\nLOCATION: {loc}\r\n"
                                "ST: urn:schemas-upnp-org:device:InternetGatewayDevice:1\r\n\r\n".encode(), src)

    def close(self):
        self.stop_flag = True
        self.http.shutdown()
        self.thread.join()      # its socket is freed only once its last recvfrom returned
        self.udp.close()


class FakePmp:
    """A NAT-PMP (mode natpmp) or PCP-only (mode pcp) gateway on udp_port."""
    def __init__(self, udp_port, mode):
        self.mode, self.calls, self.stop_flag = mode, [], False
        self.udp = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.udp.bind(("127.0.0.1", udp_port))
        self.udp.settimeout(0.2)
        self.thread = threading.Thread(target=self.serve, daemon=True)
        self.thread.start()

    def serve(self):
        while not self.stop_flag:
            try:
                d, src = self.udp.recvfrom(2048)
            except OSError:
                continue
            if d[0] == 0 and len(d) >= 2:
                op = d[1]
                if self.mode != "natpmp":
                    self.udp.sendto(bytes([0, 128 + op, 0, 1]) + bytes(4), src)   # UNSUPP_VERSION
                    continue
                self.calls.append(("natpmp", op, d))
                if op == 0:
                    self.udp.sendto(struct.pack(">BBHI4s", 0, 128, 0, 1, socket.inet_aton("203.0.113.7")), src)
                elif op == 1 and len(d) >= 12:
                    internal, external, life = struct.unpack(">HHI", d[4:12])
                    self.udp.sendto(struct.pack(">BBHIHHI", 0, 129, 0, 1, internal, external, life), src)
            elif d[0] == 2 and len(d) >= 60 and self.mode == "pcp":
                self.calls.append(("pcp", d[1], d))
                life = struct.unpack(">I", d[4:8])[0]
                r = bytearray(60)
                r[0], r[1], r[3] = 2, 0x81, 0
                r[4:8] = struct.pack(">I", life)
                r[8:12] = struct.pack(">I", 1)
                r[24:60] = d[24:60]
                r[52:60] = bytes([0, 0, 0xFF, 0xFF]) + socket.inet_aton("203.0.113.8")
                self.udp.sendto(bytes(r), src)

    def close(self):
        self.stop_flag = True
        self.thread.join()
        self.udp.close()


# --- verdicts on logs --------------------------------------------------------------------------------------------
def listed(text):
    return [dict(index=int(m[1]), state=int(m[2]), ping=int(m[3]), addr=(m[4], int(m[5])), players=int(m[6]),
                 slots=int(m[8]), flags=int(m[9]), map=m[10], name=m[11])
            for m in (LIST_RE.match(line) for line in text.splitlines()) if m]


def check_list(v, who, entries, expect):
    """expect: {(ip, port): state}. Exactly those addresses; this protocol's
    answering servers first by ping, then other protocols', then the
    unreachable."""
    got = {e["addr"]: e["state"] for e in entries}
    v.check(f"{who} lists exactly the expected addresses", got == expect,
            f"got {sorted(got.items())} want {sorted(expect.items())}")
    order = [e["state"] for e in entries]
    v.check(f"{who} order: answering ({OK}) by ping, other protocol ({PROTOCOL}), unreachable ({UNREACHABLE})",
            order == sorted(order, key=lambda s: (OK, PROTOCOL, UNREACHABLE).index(s)) and
            [e["ping"] for e in entries if e["state"] == OK] == sorted(e["ping"] for e in entries if e["state"] == OK),
            [(e["state"], e["ping"]) for e in entries])
    v.check(f"{who} answering servers have pings under 2 s", all(0 <= e["ping"] < 2000 for e in entries if e["state"] == OK),
            [e["ping"] for e in entries if e["state"] == OK])
    v.check(f"{who} answering servers carry live fields (map, slots)",
            all(e["map"] and e["slots"] for e in entries if e["state"] != UNREACHABLE),
            [(e["name"], e["map"], e["slots"]) for e in entries])


def check_join(v, who, text, rc):
    hashes = re.findall(r"^qw-hash: frame=\d+ tick=\d+ ok=(\d)", text, re.M)
    v.check(f"{who} exit 0", rc == 0, rc)
    v.check(f"{who} no fatal", not re.search(r"^(fatal|sys_error|.*: error)", text, re.M), "")
    v.check(f"{who} connected to row 0", re.search(r"^qw-client: connect 0 ", text, re.M), "")
    v.check(f"{who} reached PLAYING", re.search(r"^qw-client: state=PLAYING", text, re.M), "")
    v.check(f"{who} world hash checks, 0 mismatches", hashes and "0" not in hashes,
            f"{len(hashes)} checks, {hashes.count('0')} mismatches")


# --- tests ---------------------------------------------------------------------------------------------------------
class Run:
    def __init__(self, ns, name):
        self.ns, self.dir = ns, pathlib.Path(ns.evidence) / name
        shutil.rmtree(self.dir, ignore_errors=True)
        self.dir.mkdir(parents=True)
        b = pathlib.Path(ns.build_dir)
        self.server, self.host, self.rom = str(b / "host/b64-server"), str(b / "host/b64-host"), str(b / "build64.z64")
        self.procs = []

    def route(self, name):
        out = self.dir / f"{name}.rbc"
        subprocess.run([sys.executable, str(ROOT / "tools/routec/routec.py"), str(ROOT / f"test/scenes/{name}.route"),
                        "-o", str(out)], check=True)
        return str(out)

    def start(self, name, cmd, env=None):
        p = Proc(name, cmd, str(self.dir / f"{name}.log"), env)
        self.procs.append(p)
        return p

    def stop_all(self):
        for p in reversed(self.procs):
            p.stop()


def heartbeat(master_port, source, body):
    c = http.client.HTTPConnection("127.0.0.1", master_port, timeout=5, source_address=(source, 0))
    c.request("POST", "/heartbeat", json.dumps(body), {"content-type": "application/json"})
    r = c.getresponse()
    return r.status, r.read().decode()


class Setup:
    """The local master, the three servers and the dead entry (see browse)."""
    def __init__(self, r, v, tick_us=None):
        self.r, self.v = r, v
        self.base = base = free_udp_block()
        self.ssdp = base + 4
        self.mport = free_tcp()
        self.master = f"http://127.0.0.1:{self.mport}"
        self.igd = FakeIgd(self.ssdp)
        srv_route = r.route("net-qw-server-e1m1")
        self.expect = {("127.0.0.1", base): OK, ("127.0.0.1", base + 1): OK, ("127.0.0.1", base + 2): PROTOCOL,
                       ("127.0.0.2", base + 3): UNREACHABLE}
        m = r.start("master", [r.ns.js, str(ROOT / "tools/master/local.js"), "--port", str(self.mport)])
        v.check("local master up", m.wait_for(r"^master: listening", 10), "")
        common = ["--cart", r.rom, "--route", srv_route, "--slots", "4", "--ticks", "20000"]
        if tick_us:
            common += ["--tick-us", str(tick_us)]
        self.pub = r.start("server-public", [r.server] + common + ["--port", str(base), "--name", "Public Server",
                                                                    "--public", "--master", self.master],
                           {"B64_UPNP_SSDP": f"127.0.0.1:{self.ssdp}", "B64_PORTMAP_GATEWAY": f"127.0.0.1:{base + 5}"})
        r.start("server-lan", [r.server] + common + ["--port", str(base + 1), "--name", "LAN Server"])
        r.start("server-old", [r.server] + common + ["--port", str(base + 2), "--name", "Old Version",
                                                     "--test-protocol", "3"])
        st, answer = heartbeat(self.mport, "127.0.0.2", dict(port=base + 3, name="Dead Server", map="e1m1", mode=1,
                                                           players=0, bots=0, slots=4, custom_map=False, protocol=2))
        v.check("dead entry's heartbeat (from 127.0.0.2) accepted", st == 200, f"{st} {answer}")
        v.check("public server's heartbeat taken (HTTP 200)", self.pub.wait_for(r"^master: heartbeat 200", 30), "")
        v.check("public server's port mapped (UPnP stand-in)",
                self.pub.wait_for(r"^portmap: upnp mapped UDP %d" % base, 15), "")
        lst = json.loads(urlopen(f"{self.master}/list"))
        v.check("master lists the public server and the dead entry",
                sorted((s["ip"], s["port"]) for s in lst["servers"]) == [("127.0.0.1", base), ("127.0.0.2", base + 3)],
                lst)

    def bridge(self, *device):
        return self.r.start("bridge", [sys.executable, "-u", str(ROOT / "tools/net/bridge.py"), *device, "--master",
                                       self.master, "--lan", "127.255.255.255", "--lan-port", str(self.base),
                                       "--stats", "0"])

    def finish(self):
        """Stop everything; the UPnP stand-in's record checked."""
        self.r.stop_all()
        self.igd.close()
        v, calls = self.v, [c[0] for c in self.igd.calls]
        v.check("UPnP stand-in saw M-SEARCH, AddPortMapping, DeletePortMapping at the server's end",
                "M-SEARCH" in calls and "AddPortMapping" in calls and calls[-1:] == ["DeletePortMapping"], calls)
        add = next((d for c, d in self.igd.calls if c == "AddPortMapping"), "")
        v.check("AddPortMapping names UDP, the port, a lease", f"<NewExternalPort>{self.base}</NewExternalPort>" in add and
                "<NewProtocol>UDP</NewProtocol>" in add and "<NewLeaseDuration>3600</NewLeaseDuration>" in add,
                add[:400])


def t_browse(ns):
    r, v = Run(ns, "browse"), Verdict("browse")
    s = None
    try:
        s = Setup(r, v)
        client_route = r.route("net-master-browse")
        lan = {"B64_NET_LAN": "127.255.255.255", "B64_NET_LAN_PORT": str(s.base), "B64_NET_MASTER": s.master}
        # the PC's in-process search
        pc = r.start("client-pc", [r.host, "--cart", r.rom, "--route", client_route, "--shot", str(r.dir / "pc.ppm")],
                     {**lan, "B64_NET_BROWSE": "1"})
        rc = pc.p.wait(ns.client_timeout)
        text = pc.text()
        check_list(v, "pc", listed(text), s.expect)
        check_join(v, "pc", text, rc)
        # the cart's thin client through the bridge (its own search; the
        # client's environment points nowhere)
        sock = str(r.dir / "bridge.sock")
        br = s.bridge("--listen", sock)
        time.sleep(1)
        th = r.start("client-bridge", [r.host, "--cart", r.rom, "--route", client_route, "--shot", str(r.dir / "bridge.ppm")],
                     {"B64_NET_SOCKET": sock, "B64_NET_MASTER": "", "B64_NET_LAN": "192.0.2.1"})
        rc = th.p.wait(ns.client_timeout)
        text = th.text()
        check_list(v, "bridge", listed(text), s.expect)
        check_join(v, "bridge", text, rc)
        v.check("bridge searched (master and LAN)", re.search(r"browse: done entries=4 ", br.text()), "")
        # the PC client itself (b64-pc on a virtual display): JOIN SERVER, its
        # server screen's SERVER BROWSER
        pcbin = pathlib.Path(ns.build_dir) / "pc/b64-pc"
        if v.check("b64-pc built and xvfb-run present", pcbin.exists() and shutil.which("xvfb-run"), pcbin):
            sdl = r.start("client-b64-pc", ["xvfb-run", "-a", str(pcbin), "--cart", r.rom, "--route",
                                            r.route("net-master-browse-pc"), "--nosound", "--shot",
                                            str(r.dir / "b64-pc.ppm")], lan)
            rc = sdl.p.wait(ns.client_timeout)
            text = sdl.text()
            check_list(v, "b64-pc", listed(text), s.expect)
            check_join(v, "b64-pc", text, rc)
    finally:
        if s:
            s.finish()
        else:
            r.stop_all()
    return v


def t_n64(ns):
    r, v = Run(ns, "n64"), Verdict("n64")
    s = None
    try:
        s = Setup(r, v, ns.tick_us)
        fin, fout = str(r.dir / "usb-in"), str(r.dir / "usb-out")
        br = s.bridge("--fifo", fin, fout)
        for _ in range(50):
            if os.path.exists(fout):
                break
            time.sleep(0.1)
        env = {"ARES_SC64": "1", "ARES_SC64_USB_IN": fin, "ARES_SC64_USB_OUT": fout, "ARES_TIMEOUT": str(ns.ares_timeout),
               "BUILD_DIR": ns.build_dir, "B64_GAME": "blood"}
        if ns.pack:
            env["B64_PACK"] = ns.pack
        ares = r.start("ares", [str(ROOT / "test/run/scene.sh"), "--ares", "test/scenes/net-master-browse.route"], env)
        rc = ares.p.wait(ns.ares_timeout + 900)
        log = pathlib.Path(ns.build_dir) / "scenes/ares/net-master-browse/engine.log"
        text = log.read_text(errors="replace") if log.exists() else ""
        if log.exists():
            shutil.copy(log, r.dir / "ares-engine.log")
        for shot in log.parent.glob("ares-test-*.ppm"):
            shutil.copy(shot, r.dir / shot.name)
        v.check("ares scene passed (its observe log pattern)", rc == 0, f"rc={rc}")
        check_list(v, "n64", listed(text), s.expect)
        check_join(v, "n64", text, 0)
        v.check("bridge searched (master and LAN)", re.search(r"browse: done entries=4 ", br.text()), "")
    finally:
        if s:
            s.finish()
        else:
            r.stop_all()
    return v


def urlopen(url):
    import urllib.request
    with urllib.request.urlopen(url, timeout=5) as f:
        return f.read().decode()


class PcOnlySetup:
    """pconly: two LAN servers on ports P, P+1 (no master): "Custom Map
    Server" (--test-flags 3: CUSTOM and PC_ONLY) and "LAN Server"."""
    def __init__(self, r, tick_us=None):
        self.r = r
        self.base = base = free_udp_block()
        common = ["--cart", r.rom, "--route", r.route("net-qw-server-e1m1"), "--slots", "4", "--ticks", "20000"]
        if tick_us:
            common += ["--tick-us", str(tick_us)]
        self.custom = r.start("server-custom", [r.server] + common + ["--port", str(base), "--name", "Custom Map Server",
                                                                      "--test-flags", "3"])
        self.lan = r.start("server-lan", [r.server] + common + ["--port", str(base + 1), "--name", "LAN Server"])

    def bridge(self, *device):
        return self.r.start("bridge", [sys.executable, "-u", str(ROOT / "tools/net/bridge.py"), *device,
                                       "--lan", "127.255.255.255", "--lan-port", str(self.base), "--stats", "0"])


def check_pconly_list(v, who, entries, base):
    """The cart's list: LAN Server first, the PC-only server after it (the
    bridge ranks what the cart cannot join below what it can)."""
    got = [(e["addr"], e["state"], e["flags"]) for e in entries]
    v.check(f"{who} lists LAN Server, then Custom Map Server with flags 3 (CUSTOM, PC_ONLY)",
            got == [(("127.0.0.1", base + 1), OK, 0), (("127.0.0.1", base), OK, 3)], got)


def t_pconly(ns):
    """The N64 browser's PC ONLY rows on the host: the cart's thin client
    (b64-host through the bridge, a build without B64_PC) lists the PC-only
    server greyed after the LAN one, its cursor passes over it and joins row
    0 (test/scenes/net-master-pconly.route); b64-pc, with only the PC-only
    server up, lists it joinable and joins it."""
    r, v = Run(ns, "pconly"), Verdict("pconly")
    try:
        s = PcOnlySetup(r)
        time.sleep(1)
        sock = str(r.dir / "bridge.sock")
        br = s.bridge("--listen", sock)
        time.sleep(1)
        th = r.start("client-bridge", [r.host, "--cart", r.rom, "--route", r.route("net-master-pconly"), "--shot",
                                       str(r.dir / "bridge.ppm")],
                     {"B64_NET_SOCKET": sock, "B64_NET_MASTER": "", "B64_NET_LAN": "192.0.2.1"})
        rc = th.p.wait(ns.client_timeout)
        text = th.text()
        check_pconly_list(v, "bridge", listed(text), s.base)
        v.check("bridge client never connected to row 1 (the greyed one)",
                not re.search(r"^qw-client: connect 1 ", text, re.M), "")
        check_join(v, "bridge", text, rc)
        v.check("bridge client joined LAN Server",
                re.search(r"^qw-client: connect 0 LAN Server$", text, re.M) and
                f"connect 127.0.0.1:{s.base + 1} (entry 0)" in br.text(), "")
        v.check("bridge client's pictures (cursor on REFRESH, then row 0)",
                (r.dir / "bridge-00.ppm").exists() and (r.dir / "bridge-01.ppm").exists(), "")
        # the PC: the PC-only server alone, joinable
        s.lan.stop()
        pcbin = pathlib.Path(ns.build_dir) / "pc/b64-pc"
        if v.check("b64-pc built and xvfb-run present", pcbin.exists() and shutil.which("xvfb-run"), pcbin):
            sdl = r.start("client-b64-pc", ["xvfb-run", "-a", str(pcbin), "--cart", r.rom, "--route",
                                            r.route("net-master-browse-pc"), "--nosound", "--shot",
                                            str(r.dir / "b64-pc.ppm")],
                          {"B64_NET_LAN": "127.255.255.255", "B64_NET_LAN_PORT": str(s.base), "B64_NET_MASTER": ""})
            rc = sdl.p.wait(ns.client_timeout)
            text = sdl.text()
            got = [(e["addr"], e["state"], e["flags"]) for e in listed(text)]
            v.check("b64-pc lists Custom Map Server alone, flags 3", got == [(("127.0.0.1", s.base), OK, 3)], got)
            check_join(v, "b64-pc", text, rc)
    finally:
        r.stop_all()
    return v


def t_pconly_n64(ns):
    """pconly on ares (one slot): the cart through the bridge on ares's SC64
    FIFOs plays test/scenes/net-master-pconly.route; its pictures are the
    browser with a PC ONLY row."""
    r, v = Run(ns, "pconly-n64"), Verdict("pconly-n64")
    try:
        s = PcOnlySetup(r, ns.tick_us)
        fin, fout = str(r.dir / "usb-in"), str(r.dir / "usb-out")
        s.bridge("--fifo", fin, fout)
        for _ in range(50):
            if os.path.exists(fout):
                break
            time.sleep(0.1)
        env = {"ARES_SC64": "1", "ARES_SC64_USB_IN": fin, "ARES_SC64_USB_OUT": fout, "ARES_TIMEOUT": str(ns.ares_timeout),
               "BUILD_DIR": ns.build_dir, "B64_GAME": "blood"}
        if ns.pack:
            env["B64_PACK"] = ns.pack
        ares = r.start("ares", [str(ROOT / "test/run/scene.sh"), "--ares", "test/scenes/net-master-pconly.route"], env)
        rc = ares.p.wait(ns.ares_timeout + 900)
        log = pathlib.Path(ns.build_dir) / "scenes/ares/net-master-pconly/engine.log"
        text = log.read_text(errors="replace") if log.exists() else ""
        if log.exists():
            shutil.copy(log, r.dir / "ares-engine.log")
        shots = sorted(log.parent.glob("ares-test-*.ppm"))
        for shot in shots:
            shutil.copy(shot, r.dir / shot.name)
        v.check("ares scene passed (its observe log pattern)", rc == 0, f"rc={rc}")
        check_pconly_list(v, "n64", listed(text), s.base)
        v.check("n64 never connected to row 1 (the greyed one)", not re.search(r"^qw-client: connect 1 ", text, re.M), "")
        check_join(v, "n64", text, 0)
        v.check("n64 pictures (cursor on REFRESH, then row 0)", len(shots) >= 2, [p.name for p in shots])
    finally:
        r.stop_all()
    return v


def t_portmap(ns):
    r, v = Run(ns, "portmap"), Verdict("portmap")
    route = r.route("net-qw-server-e1m1")
    base = free_udp_block()
    cases = (("upnp", r"^portmap: upnp mapped UDP \d+ -> [\d.]+:\d+ .*203\.0\.113\.9", r"^portmap: upnp DeletePortMapping UDP \d+: HTTP 200"),
             ("natpmp", r"^portmap: nat-pmp mapped UDP \d+ -> external 203\.0\.113\.7:\d+", r"^portmap: nat-pmp removed UDP"),
             ("pcp", r"^portmap: pcp mapped UDP \d+ -> external 203\.0\.113\.8:\d+", r"^portmap: pcp removed UDP"),
             ("none", r"^portmap: UDP \d+ not mapped", None))
    for k, (case, mapped, removed) in enumerate(cases):
        port, ssdp, gw = base, base + 4, base + 5
        fake = FakeIgd(ssdp) if case == "upnp" else FakePmp(gw, case) if case in ("natpmp", "pcp") else None
        try:
            s = r.start(f"server-{case}", [r.server, "--cart", r.rom, "--route", route, "--port", str(port),
                                           "--wait-clients", "0", "--ticks", "240", "--public", "--no-master"],
                        {"B64_UPNP_SSDP": f"127.0.0.1:{ssdp}", "B64_PORTMAP_GATEWAY": f"127.0.0.1:{gw}"})
            rc = s.p.wait(60)
            text = s.text()
        finally:
            if fake:
                fake.close()
        v.check(f"{case}: server exit 0 (mapping never fatal)", rc == 0, rc)
        v.check(f"{case}: logged", re.search(mapped, text, re.M), [l for l in text.splitlines() if "portmap" in l])
        if removed:
            v.check(f"{case}: removed at the end", re.search(removed, text, re.M), "")
        if case in ("natpmp", "pcp"):
            v.check(f"{case}: the gateway saw a map and an unmap", len(fake.calls) >= 2, [c[:2] for c in fake.calls])
    return v


def host_lan_ip():
    """This host's LAN address (the source of a route to a TEST-NET address;
    no datagram is sent)."""
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        s.connect(("192.0.2.1", 9))
        return s.getsockname()[0]
    except OSError:
        return None
    finally:
        s.close()


class DupSetup:
    """dup: the local master, Public Server (P, --public) and LAN Server
    (P+1); LAN targets the loopback broadcast and this host's LAN address."""
    def __init__(self, r, v, tick_us=None):
        self.r, self.v = r, v
        self.base = base = free_udp_block()
        self.ip = host_lan_ip()
        v.check("this host has a LAN address", self.ip and not self.ip.startswith("127."), self.ip)
        self.lan = ["127.255.255.255", self.ip or "127.0.0.1"]
        self.mport = free_tcp()
        self.master = f"http://127.0.0.1:{self.mport}"
        m = r.start("master", [r.ns.js, str(ROOT / "tools/master/local.js"), "--port", str(self.mport)])
        v.check("local master up", m.wait_for(r"^master: listening", 10), "")
        common = ["--cart", r.rom, "--route", r.route("net-qw-server-e1m1"), "--slots", "4", "--ticks", "20000"]
        if tick_us:
            common += ["--tick-us", str(tick_us)]
        self.pub = r.start("server-public", [r.server] + common + ["--port", str(base), "--name", "Public Server",
                                                                    "--public", "--master", self.master, "--no-portmap"])
        self.lan_srv = r.start("server-lan", [r.server] + common + ["--port", str(base + 1), "--name", "LAN Server"])
        v.check("public server's heartbeat taken (HTTP 200)", self.pub.wait_for(r"^master: heartbeat 200", 30), "")
        ids = [re.search(r"^server: id=([0-9a-f]{16})$", p.text(), re.M) for p in (self.pub, self.lan_srv)]
        self.ids = [m[1] if m else None for m in ids]
        v.check("servers logged distinct ids", all(self.ids) and self.ids[0] != self.ids[1], self.ids)
        lst = json.loads(urlopen(f"{self.master}/list"))["servers"]
        v.check("master lists the public server with its id",
                [(s["ip"], s["port"], s.get("id")) for s in lst] == [("127.0.0.1", base, self.ids[0])], lst)

    def bridge(self, *device):
        lan = [a for ip in self.lan for a in ("--lan", ip)]
        return self.r.start("bridge", [sys.executable, "-u", str(ROOT / "tools/net/bridge.py"), *device, "--master",
                                       self.master, *lan, "--lan-port", str(self.base), "--stats", "0"])


def check_dup_list(v, who, entries, base, search_log):
    """Each server once (ports P and P+1), answering; 2 merges in the search."""
    ports = sorted(e["addr"][1] for e in entries)
    v.check(f"{who} lists each server once", ports == [base, base + 1],
            [(e["addr"], e["name"], e["ping"]) for e in entries])
    v.check(f"{who} rows answer (state OK)", entries and all(e["state"] == OK for e in entries),
            [e["state"] for e in entries])
    merges = re.findall(r"browse: id [0-9a-f]{16} at [\d.]+:\d+ merged into [\d.]+:\d+$", search_log, re.M)
    v.check(f"{who} search merged 2 pairs of addresses", len(merges) == 2, merges)


def t_dup(ns):
    r, v = Run(ns, "dup"), Verdict("dup")
    try:
        s = DupSetup(r, v)
        client_route = r.route("net-master-browse")
        pc = r.start("client-pc", [r.host, "--cart", r.rom, "--route", client_route, "--shot", str(r.dir / "pc.ppm")],
                     {"B64_NET_LAN": ",".join(s.lan), "B64_NET_LAN_PORT": str(s.base), "B64_NET_MASTER": s.master,
                      "B64_NET_BROWSE": "1"})
        rc = pc.p.wait(ns.client_timeout)
        text = pc.text()
        check_dup_list(v, "pc", listed(text), s.base, text)
        check_join(v, "pc", text, rc)
        sock = str(r.dir / "bridge.sock")
        br = s.bridge("--listen", sock)
        time.sleep(1)
        th = r.start("client-bridge", [r.host, "--cart", r.rom, "--route", client_route, "--shot",
                                       str(r.dir / "bridge.ppm")],
                     {"B64_NET_SOCKET": sock, "B64_NET_MASTER": "", "B64_NET_LAN": "192.0.2.1"})
        rc = th.p.wait(ns.client_timeout)
        text = th.text()
        check_dup_list(v, "bridge", listed(text), s.base, br.text())
        check_join(v, "bridge", text, rc)
    finally:
        r.stop_all()
    return v


def t_dup_n64(ns):
    r, v = Run(ns, "dup-n64"), Verdict("dup-n64")
    try:
        s = DupSetup(r, v, ns.tick_us)
        fin, fout = str(r.dir / "usb-in"), str(r.dir / "usb-out")
        br = s.bridge("--fifo", fin, fout)
        for _ in range(50):
            if os.path.exists(fout):
                break
            time.sleep(0.1)
        env = {"ARES_SC64": "1", "ARES_SC64_USB_IN": fin, "ARES_SC64_USB_OUT": fout, "ARES_TIMEOUT": str(ns.ares_timeout),
               "BUILD_DIR": ns.build_dir, "B64_GAME": "blood"}
        if ns.pack:
            env["B64_PACK"] = ns.pack
        ares = r.start("ares", [str(ROOT / "test/run/scene.sh"), "--ares", "test/scenes/net-master-browse.route"], env)
        rc = ares.p.wait(ns.ares_timeout + 900)
        log = pathlib.Path(ns.build_dir) / "scenes/ares/net-master-browse/engine.log"
        text = log.read_text(errors="replace") if log.exists() else ""
        if log.exists():
            shutil.copy(log, r.dir / "ares-engine.log")
        for shot in log.parent.glob("ares-test-*.ppm"):
            shutil.copy(shot, r.dir / shot.name)
        v.check("ares scene passed (its observe log pattern)", rc == 0, f"rc={rc}")
        check_dup_list(v, "n64", listed(text), s.base, br.text())
        check_join(v, "n64", text, 0)
    finally:
        r.stop_all()
    return v


def t_selftest(ns):
    v = Verdict("selftest")
    good = ("qw-client: list 0 state=0 ping=3 addr=127.0.0.1:100 players=0 bots=0 slots=4 flags=0 map=e1m1 name=A\n"
            "qw-client: list 1 state=0 ping=5 addr=127.0.0.1:101 players=0 bots=0 slots=4 flags=0 map=e1m1 name=B\n"
            "qw-client: list 2 state=2 ping=1 addr=127.0.0.1:102 players=0 bots=0 slots=4 flags=0 map=e1m1 name=C\n"
            "qw-client: list 3 state=1 ping=0 addr=127.0.0.2:103 players=0 bots=0 slots=4 flags=0 map=e1m1 name=D\n")
    expect = {("127.0.0.1", 100): OK, ("127.0.0.1", 101): OK, ("127.0.0.1", 102): PROTOCOL, ("127.0.0.2", 103): UNREACHABLE}
    lines = good.splitlines(True)
    for name, text, want in (("good", good, True), ("missing", "".join(lines[:3]), False),
                             ("extra", good + lines[0].replace(":100", ":104").replace("list 0", "list 4"), False),
                             ("misordered", lines[2] + lines[0] + lines[1] + lines[3], False),
                             ("ping order", lines[1].replace("ping=5", "ping=9") + lines[0] + lines[2] + lines[3], False),
                             ("unreachable as ok", good.replace("state=1", "state=0"), False)):
        t = Verdict(name)
        check_list(t, name, listed(text), expect)
        v.check(f"verdict {name}: {'pass' if want else 'fail'}", t.ok() == want,
                "; ".join(w for ok, w, _ in t.items if not ok) or "all checks pass")
    return v


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("tests", nargs="*", default=["selftest", "browse", "portmap"])
    ap.add_argument("--build-dir", default=os.environ.get("BUILD_DIR", str(WORK / "builds/default")))
    ap.add_argument("--evidence", default=str(WORK / "evidence/net/NetMaster"))
    ap.add_argument("--js", default=os.environ.get("MASTER_JS", "bun"), help="runs tools/master/local.js")
    ap.add_argument("--client-timeout", type=float, default=120)
    ap.add_argument("--tick-us", type=int, default=58000, help="n64: the servers' tick (ares's pace)")
    ap.add_argument("--ares-timeout", type=int, default=900, help="n64: ARES_TIMEOUT seconds")
    ap.add_argument("--pack", default=os.environ.get("B64_PACK"), help="n64: B64_PACK of the cart scene's build")
    ns = ap.parse_args()
    tests = {"selftest": t_selftest, "browse": t_browse, "portmap": t_portmap, "n64": t_n64, "pconly": t_pconly,
             "pconly-n64": t_pconly_n64, "dup": t_dup, "dup-n64": t_dup_n64}
    results = []
    for t in ns.tests:
        if t not in tests:
            raise SystemExit(f"net-master: unknown test {t}")
        v = tests[t](ns)
        print(v.text(), flush=True)
        results.append(v)
    summary = "\n".join(v.text() for v in results)
    pathlib.Path(ns.evidence).mkdir(parents=True, exist_ok=True)
    (pathlib.Path(ns.evidence) / "summary.txt").write_text(summary + "\n")
    ok = all(v.ok() for v in results)
    print(f"net-master: {'PASS' if ok else 'FAIL'} ({', '.join(v.name for v in results)})")
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
