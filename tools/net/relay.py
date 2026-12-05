#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""build64 UDP impairment relay (docs/design/net-qw.md section 11.1).

Sits between online clients (host clients with B64_NET_UDP, or the bridge)
and b64-server on the loopback link:

    clients --UDP--> 127.0.0.1:LISTEN  relay  --UDP--> SERVER (one socket per client)

Every client address gets its own socket towards the server, so the server
sees one address per client. Each direction of each client is one path with
its own seeded random stream (seed, client index, direction), so a run is
repeatable for the same order of datagrams.

A path, in this order, for every datagram:
  - cut: during a link cut (--cut-at S for --cut-for S seconds after the
    relay starts, or SIGUSR1: a cut of --cut-for seconds from now) every
    datagram is dropped (`cut`);
  - loss: independent with probability --loss P; with --burst MIN,MAX the
    loss comes in episodes of MIN..MAX datagrams (uniform), whose start
    probability keeps the long-run loss share at P (`lost`, `bursts`);
  - delay: --latency-ms plus uniform -jitter..+jitter (--jitter-ms),
    never below 0; delays keep the path's order (a datagram never leaves
    before an earlier one);
  - duplication: with probability --dup P a second copy leaves with it
    (`dup`);
  - reordering: with probability --reorder P the datagram is held and
    leaves right after the next one on its path, or 50 ms after its own
    time if none follows (`reordered`).

--only up|down applies the impairment to one direction (the other passes
untouched apart from cuts, which take both). --impair-for S ends the
impairment S seconds after the relay starts, SIGUSR2 at once (cuts apart):
the loss test's clean tail, in which every deferred item must arrive.
--impair-at S starts it S seconds after the first datagram the relay takes
(the session's start, however long the client took to build and boot:
test/run/net.sh's negative control, the acks stop mid-session). Log: one
line per path every
--stats seconds and a `relay: summary` line per path at exit (SIGTERM,
SIGINT), key=value; its delays are those of the impaired time only.

--selftest checks the path statistics against their parameters on
synthetic traffic with a fixed seed, and the seed's repeatability.
"""
import argparse
import heapq
import os
import random
import select
import signal
import socket
import sys
import time

HOLD_MAX = 0.050          # a held (reordered) datagram leaves at most this late
LOG = sys.stdout


def log(*parts):
    print(time.strftime("%H:%M:%S"), "relay:", *parts, file=LOG, flush=True)


class Impair:
    def __init__(self, latency_ms=0.0, jitter_ms=0.0, loss=0.0, burst=None, dup=0.0, reorder=0.0):
        self.latency, self.jitter = latency_ms / 1000.0, jitter_ms / 1000.0
        self.loss, self.burst, self.dup, self.reorder = loss, burst, dup, reorder
        self.start_p = loss
        if burst and loss > 0:
            mean = (burst[0] + burst[1]) / 2.0
            self.start_p = loss / (mean * (1.0 - loss) + loss)

    @classmethod
    def none(cls):
        return cls()


class Path:
    """One direction of one client: datagrams in, (time, datagram) out."""

    KEYS = ("in", "sent", "lost", "bursts", "dup", "reordered", "cut")

    def __init__(self, name, impair, rng):
        self.name, self.p, self.rng = name, impair, rng
        self.heap, self.order = [], 0
        self.last_t = 0.0
        self.burst_left = 0
        self.held = None                  # (time, datagram, copies)
        self.c = dict.fromkeys(self.KEYS, 0)
        self.burst_lens, self.delays = [], []

    def _schedule(self, t, data, copies=1):
        for _ in range(copies):
            heapq.heappush(self.heap, (t, self.order, data))
            self.order += 1

    def push(self, now, data, cut=False, active=True):
        p, r = (self.p if active else NONE), self.rng
        self.c["in"] += 1
        if cut:
            self.c["cut"] += 1
            return
        if not active:
            self.burst_left = 0
        if self.burst_left:
            self.burst_left -= 1
            self.c["lost"] += 1
            return
        if p.start_p and r.random() < p.start_p:
            self.c["lost"] += 1
            if p.burst:
                n = r.randint(p.burst[0], p.burst[1])
                self.burst_left = n - 1
                self.c["bursts"] += 1
                self.burst_lens.append(n)
            return
        delay = p.latency + (r.uniform(-p.jitter, p.jitter) if p.jitter else 0.0)
        t = max(now + max(delay, 0.0), self.last_t)
        self.last_t = t
        if active:
            self.delays.append(t - now)
        copies = 2 if p.dup and r.random() < p.dup else 1
        self.c["dup"] += copies - 1
        if self.held is None and p.reorder and r.random() < p.reorder:
            self.c["reordered"] += 1
            self.held = (t, data, copies)
            return
        self._schedule(t, data, copies)
        if self.held is not None:
            ht, hd, hc = self.held
            self.held = None
            self._schedule(max(t, ht) + 1e-4, hd, hc)
            self.last_t = max(self.last_t, t + 1e-4)

    def due(self, now):
        if self.held is not None and now >= self.held[0] + HOLD_MAX:
            ht, hd, hc = self.held
            self.held = None
            self._schedule(ht + HOLD_MAX, hd, hc)
        out = []
        while self.heap and self.heap[0][0] <= now:
            out.append(heapq.heappop(self.heap)[2])
        self.c["sent"] += len(out)
        return out

    def next_time(self):
        times = [self.heap[0][0]] if self.heap else []
        if self.held is not None:
            times.append(self.held[0] + HOLD_MAX)
        return min(times) if times else None

    def line(self, what):
        d = sorted(self.delays)
        delay = "delay_ms_min=%.1f delay_ms_avg=%.1f delay_ms_max=%.1f" % (
            d[0] * 1e3, sum(d) / len(d) * 1e3, d[-1] * 1e3) if d else "delay_ms_min=0 delay_ms_avg=0 delay_ms_max=0"
        bl = self.burst_lens
        burst = "burst_len_min=%d burst_len_max=%d" % (min(bl), max(bl)) if bl else "burst_len_min=0 burst_len_max=0"
        log(what, self.name, " ".join(f"{k}={v}" for k, v in self.c.items()), burst, delay)


def rng_for(seed, index, direction):
    return random.Random(f"{seed}:{index}:{direction}")


NONE = Impair.none()


class Relay:
    def __init__(self, ns):
        self.ns = ns
        self.server = ns.server
        self.listen = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.listen.bind((ns.bind, ns.listen))
        self.listen.setblocking(False)
        self.clients = {}                 # address -> [index, upstream socket, up path, down path]
        self.by_sock = {}
        self.start = time.monotonic()
        self.cut_until = 0.0
        self.first = None                 # the first datagram's time (--impair-at)
        self.impair_started = ns.impair_at is None
        self.impair_ended = False
        self.impair_stop = False
        self.impair = Impair(ns.latency_ms, ns.jitter_ms, ns.loss, ns.burst, ns.dup, ns.reorder)

    def cut(self, now):
        t = now - self.start
        if self.ns.cut_at is not None and self.ns.cut_at <= t < self.ns.cut_at + self.ns.cut_for:
            return True
        return now < self.cut_until

    def cut_now(self):
        self.cut_until = time.monotonic() + self.ns.cut_for
        log(f"cut for {self.ns.cut_for:.1f} s (signal)")

    def client(self, address):
        c = self.clients.get(address)
        if c is None:
            k = len(self.clients)
            s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            s.bind((self.ns.bind, 0))
            s.setblocking(False)
            up = self.impair if self.ns.only in (None, "up") else Impair.none()
            down = self.impair if self.ns.only in (None, "down") else Impair.none()
            c = [k, s, Path(f"client={k} dir=up", up, rng_for(self.ns.seed, k, "up")),
                 Path(f"client={k} dir=down", down, rng_for(self.ns.seed, k, "down")), address]
            self.clients[address] = c
            self.by_sock[s] = c
            log(f"client={k} from {address[0]}:{address[1]} via port {s.getsockname()[1]}")
        return c

    def lines(self, what):
        for c in sorted(self.clients.values(), key=lambda c: c[0]):
            c[2].line(what)
            c[3].line(what)

    def run(self, stop):
        last_stats = time.monotonic()
        was_cut = False
        while not stop():
            now = time.monotonic()
            nexts = [t for c in self.clients.values() for t in (c[2].next_time(), c[3].next_time()) if t is not None]
            wait = 0.05 if not nexts else min(0.05, max(0.0, min(nexts) - now))
            socks = [self.listen] + list(self.by_sock)
            try:
                ready, _, _ = select.select(socks, [], [], wait)
            except InterruptedError:
                ready = []
            now = time.monotonic()
            cut = self.cut(now)
            if cut != was_cut:
                log("link cut" if cut else "link restored")
                was_cut = cut
            active = not self.impair_stop and (self.ns.impair_for is None or now - self.start < self.ns.impair_for) \
                and (self.ns.impair_at is None or (self.first is not None and now - self.first >= self.ns.impair_at))
            if active and not self.impair_started:
                self.impair_started = True
                log("impairment started")
            if not active and self.impair_started and not self.impair_ended:
                self.impair_ended = True
                log("impairment ended")
            for s in ready:
                while True:
                    try:
                        data, source = s.recvfrom(65536)
                    except (BlockingIOError, ConnectionRefusedError):
                        break
                    if self.first is None:
                        self.first = now
                    if s is self.listen:
                        self.client(source)[2].push(now, data, cut, active)
                    else:
                        self.by_sock[s][3].push(now, data, cut, active)
            for c in self.clients.values():
                for data in c[2].due(now):
                    try:
                        c[1].sendto(data, self.server)
                    except OSError:
                        pass
                for data in c[3].due(now):
                    try:
                        self.listen.sendto(data, c[4])
                    except OSError:
                        pass
            if self.ns.stats and now - last_stats >= self.ns.stats:
                last_stats = now
                self.lines("stats")


def address(text):
    host, _, port = text.rpartition(":")
    return socket.gethostbyname(host or "127.0.0.1"), int(port)


def burst_arg(text):
    lo, _, hi = text.partition(",")
    lo, hi = int(lo), int(hi or lo)
    if not 1 <= lo <= hi:
        raise argparse.ArgumentTypeError("MIN,MAX with 1 <= MIN <= MAX")
    return lo, hi


def prob(text):
    v = float(text)
    if not 0.0 <= v < 1.0:
        raise argparse.ArgumentTypeError("probability in [0, 1)")
    return v


def loss_prob(text):
    """--loss: 1 loses every datagram (test/run/net.sh's negative controls: --only up)."""
    v = float(text)
    if not 0.0 <= v <= 1.0:
        raise argparse.ArgumentTypeError("probability in [0, 1]")
    return v


# --- self-test: path statistics on synthetic traffic -----------------------------------------------------------

def simulate(impair, seed, n=200000, spacing=1 / 30.0):
    path = Path("test", impair, rng_for(seed, 0, "up"))
    out, now = [], 0.0
    for i in range(n):
        path.push(now, i)
        out += [(now, d) for d in path.due(now)]
        now += spacing
    while path.next_time() is not None:
        now = max(now, path.next_time())
        out += [(now, d) for d in path.due(now)]
    return path, out


def selftest():
    fails = []

    def check(what, ok, detail):
        print(f"relay selftest: {what}: {'ok' if ok else 'FAIL'} ({detail})")
        if not ok:
            fails.append(what)

    n = 200000
    p, out = simulate(Impair(loss=0.05), 1, n)
    share = p.c["lost"] / n
    check("loss 5%", abs(share - 0.05) < 0.003, f"lost {p.c['lost']} of {n} = {share:.4f}")
    check("loss keeps order", [d for _, d in out] == sorted(d for _, d in out), "order")

    p, out = simulate(Impair(loss=0.20, burst=(2, 10)), 2, n)
    share = p.c["lost"] / n
    lens = p.burst_lens
    check("burst loss 20%", abs(share - 0.20) < 0.01, f"lost {p.c['lost']} of {n} = {share:.4f}")
    check("burst lengths 2..10", min(lens) == 2 and max(lens) == 10, f"{len(lens)} bursts, {min(lens)}..{max(lens)}")
    check("burst mean 6", abs(sum(lens) / len(lens) - 6.0) < 0.15, f"mean {sum(lens) / len(lens):.2f}")
    got = set(d for _, d in out)
    runs, run = [], 0
    for i in range(n):
        if i in got:
            if run:
                runs.append(run)
            run = 0
        else:
            run += 1
    check("losses come in runs of >= 2", min(runs) >= 2, f"shortest run {min(runs)}")

    p, out = simulate(Impair(latency_ms=100, jitter_ms=20), 3, 20000)
    d = sorted(p.delays)
    avg = sum(d) / len(d)
    check("latency 100 +- 20 ms", 0.080 <= d[0] and d[-1] <= 0.1201 and abs(avg - 0.100) < 0.002,
          f"min {d[0] * 1e3:.1f} avg {avg * 1e3:.1f} max {d[-1] * 1e3:.1f} ms")
    check("jitter keeps order", [x for _, x in out] == sorted(x for _, x in out), "order")

    p, out = simulate(Impair(dup=0.01), 4, n)
    check("dup 1%", abs(p.c["dup"] / n - 0.01) < 0.001 and len(out) == n + p.c["dup"],
          f"dup {p.c['dup']} of {n}, out {len(out)}")

    p, out = simulate(Impair(reorder=0.01), 5, n)
    seq = [x for _, x in out]
    inversions = sum(1 for a, b in zip(seq, seq[1:]) if b < a)
    check("reorder 1%", abs(p.c["reordered"] / n - 0.01) < 0.001 and inversions == p.c["reordered"]
          and sorted(seq) == list(range(n)), f"reordered {p.c['reordered']} of {n}, inversions {inversions}")

    a = simulate(Impair(50, 20, 0.05, (2, 10), 0.01, 0.01), 7, 20000)[1]
    b = simulate(Impair(50, 20, 0.05, (2, 10), 0.01, 0.01), 7, 20000)[1]
    c = simulate(Impair(50, 20, 0.05, (2, 10), 0.01, 0.01), 8, 20000)[1]
    check("same seed, same run", a == b, f"{len(a)} datagrams")
    check("other seed, other run", a != c, f"{len(a)} vs {len(c)} datagrams")

    path = Path("cut", Impair.none(), rng_for(0, 0, "up"))
    for i in range(10):
        path.push(float(i), i, cut=5 <= i < 8)
    check("cut drops", path.c["cut"] == 3 and len(path.due(100.0)) == 7, f"cut {path.c['cut']}")
    print("relay selftest:", "PASS" if not fails else "FAIL " + ", ".join(fails))
    return 1 if fails else 0


def main():
    global LOG
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--listen", type=int, metavar="PORT", help="UDP port the clients send to")
    ap.add_argument("--bind", default="127.0.0.1")
    ap.add_argument("--server", type=address, metavar="HOST:PORT")
    ap.add_argument("--latency-ms", type=float, default=0.0)
    ap.add_argument("--jitter-ms", type=float, default=0.0, help="uniform -J..+J around the latency")
    ap.add_argument("--loss", type=loss_prob, default=0.0)
    ap.add_argument("--burst", type=burst_arg, metavar="MIN,MAX", help="loss in episodes of MIN..MAX datagrams")
    ap.add_argument("--dup", type=prob, default=0.0)
    ap.add_argument("--reorder", type=prob, default=0.0)
    ap.add_argument("--only", choices=("up", "down"), help="impair one direction only")
    ap.add_argument("--seed", type=int, default=0)
    ap.add_argument("--cut-at", type=float, metavar="S", help="cut the link S seconds after start")
    ap.add_argument("--cut-for", type=float, default=10.0, metavar="S", help="cut length (also SIGUSR1's)")
    ap.add_argument("--impair-for", type=float, metavar="S", help="impairment only for the first S seconds")
    ap.add_argument("--impair-at", type=float, metavar="S", help="impairment from S seconds after the first datagram")
    ap.add_argument("--stats", type=float, default=10.0, metavar="SECONDS", help="stats line period (0: none)")
    ap.add_argument("--log", metavar="FILE")
    ap.add_argument("--selftest", action="store_true")
    ns = ap.parse_args()
    if ns.selftest:
        sys.exit(selftest())
    if ns.listen is None or ns.server is None:
        ap.error("--listen and --server are required")
    if ns.log:
        LOG = open(ns.log, "a", buffering=1)
    stopping = []
    relay = Relay(ns)
    signal.signal(signal.SIGINT, lambda *_: stopping.append(1))
    signal.signal(signal.SIGTERM, lambda *_: stopping.append(1))
    signal.signal(signal.SIGUSR1, lambda *_: relay.cut_now())
    signal.signal(signal.SIGUSR2, lambda *_: setattr(relay, "impair_stop", True))
    log(f"listen {ns.bind}:{ns.listen} server {ns.server[0]}:{ns.server[1]} latency_ms={ns.latency_ms} "
        f"jitter_ms={ns.jitter_ms} loss={ns.loss} burst={ns.burst} dup={ns.dup} reorder={ns.reorder} "
        f"only={ns.only} seed={ns.seed} cut_at={ns.cut_at} cut_for={ns.cut_for} impair_for={ns.impair_for} "
        f"impair_at={ns.impair_at} "
        f"pid={os.getpid()}")
    try:
        relay.run(lambda: bool(stopping))
    finally:
        relay.lines("summary")


if __name__ == "__main__":
    main()
