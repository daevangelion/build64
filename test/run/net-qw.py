#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""The online play tests of docs/design/net-qw.md section 11.2, on the host:
b64-server, optionally tools/net/relay.py, and N host clients
(`b64-host --client`, B64_NET_UDP), each a process; their stdout collected
(LOG raw, LOG.t with the harness's time per line); the shared-contract log
lines judged; a JSON and text summary with the 11.3 metrics.

    test/run/net-qw.py [options] TEST [TEST...]

TEST: exact-1, exact-4, exact-4-oracle, loss, desync, budget, join,
mapchange, timeouts, angle, gain, leave, all (every one of these), n64 (1 ares client +
3 host clients; prepared for the integrator, not part of `all`), selftest
(log parsing and process handling on synthetic logs and dummy commands).
`net-qw.py table DIR...` prints one markdown row per result.json below the
DIRs (verdict, prediction share, hashes, substitutions, failed checks).

Binaries come from BUILD_DIR (env or --build-dir): host/b64-server,
host/b64-host and the cart image build64.z64 (`--build` makes them first:
make B64_GAME=blood B64_PACK=... host server). Routes are compiled from
test/scenes into the run's directory. Evidence: $B64_WORK/evidence/net/
NetEngine/<test>/<case>/ (--evidence), summary.json and summary.txt there.

--ticks N shortens every client route to N ticks (fast smoke runs; the
tests that need a tick, such as desync at 500 or join at 15,000, keep the
ticks they need). --case NAME (repeatable) picks cases of a test. --fake
runs the whole thing against test/run/net_qw_fake.py (a stand-in server
and client speaking their own UDP protocol through the relay): it tests
the harness, not the engine.
"""
import argparse
import json
import os
import pathlib
import re
import shutil
import signal
import socket
import subprocess
import sys
import time

sys.dont_write_bytecode = True
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import net_qw_lib as lib  # noqa: E402

ROOT = pathlib.Path(__file__).resolve().parents[2]
WORK = pathlib.Path(os.environ.get("B64_WORK", pathlib.Path.home() / "work/build64"))
TICK_S = 1 / 30.0
MARGIN = 150                  # server ticks beyond the clients' routes
MARGIN_IMPAIRED = 300         # ... under loss (interrupted spells, rejoins)
MARGIN_FAULT = 900            # ... around a pause or a 10 s link cut and the rejoin after it

# 11.2 thresholds (blood-net.md 1, measured)
FLOOR = {"e1m1": 82.67, "cp09": 84.63, "bb1": 95.70}
LOSS_CASES = {}
for lat in (50, 100, 200):
    for loss in (1, 5, 20):
        LOSS_CASES[f"lat{lat}-loss{loss}"] = dict(latency_ms=lat, jitter_ms=20, loss=loss / 100, dup=0.01,
                                                  reorder=0.01)
LOSS_CASES["lat100-burst5"] = dict(latency_ms=100, jitter_ms=20, loss=0.05, burst=(2, 10), dup=0.01, reorder=0.01)
LOSS_CASES["lat100-burst20"] = dict(latency_ms=100, jitter_ms=20, loss=0.20, burst=(2, 10), dup=0.01, reorder=0.01)
ANGLE_IMPAIR = dict(latency_ms=100, jitter_ms=20, loss=0.20, burst=(2, 10))


def free_port():
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.bind(("127.0.0.1", 0))
    port = s.getsockname()[1]
    s.close()
    return port


class Harness:
    def __init__(self, ns):
        self.ns = ns
        self.runs = []
        self.evidence = pathlib.Path(ns.evidence)
        self.t0 = time.monotonic()
        if ns.fake:
            fake = [sys.executable, "-u", str(ROOT / "test/run/net_qw_fake.py")]
            self.server_cmd, self.client_cmd, self.rom = fake + ["server"], fake + ["client"], "/dev/null"
        else:
            b = pathlib.Path(ns.build_dir or "")
            self.server_cmd, self.client_cmd = [str(b / "host/b64-server")], [str(b / "host/b64-host")]
            self.rom = str(b / "build64.z64")
            if ns.drop_packs:
                self.server_cmd.append("--drop-packs")

    def ticks(self, default):
        return min(default, self.ns.ticks) if self.ns.ticks else default

    def cases(self, all_cases):
        if not self.ns.case:
            return list(all_cases)
        return [c for c in all_cases if c in self.ns.case]


class Run:
    """One server, its clients and maybe a relay; evidence in its own directory."""

    def __init__(self, h, test, case):
        self.h, self.test, self.case = h, test, case
        self.dir = h.evidence / test / case
        if self.dir.exists():
            shutil.rmtree(self.dir)
        (self.dir / "routes").mkdir(parents=True)
        self.t0 = time.monotonic()
        self.server = self.relay = None
        self.clients = {}
        self.port = None
        self.v = lib.Verdict()
        self.info = {}
        print(f"net-qw: {test}/{case}: {self.dir}", flush=True)

    # routes ------------------------------------------------------------------------------------------------
    def route(self, name, ticks=None):
        """test/scenes/NAME.route compiled (shortened to `ticks`: the ticks
        line, and pad events and shots from that tick on dropped)."""
        src = ROOT / "test/scenes" / f"{name}.route"
        text = src.read_text()
        if ticks is not None:
            out = []
            for line in text.splitlines():
                w = line.split()
                if w[:1] == ["ticks"]:
                    line = f"ticks {ticks}"
                elif w[:1] == ["at"] and len(w) > 1 and int(w[1], 0) >= ticks:
                    continue
                out.append(line)
            text = "\n".join(out) + "\n"
        tag = f"{name}-{ticks}" if ticks is not None else name
        source = self.dir / "routes" / f"{tag}.route"
        source.write_text(text)
        rbc = self.dir / "routes" / f"{tag}.rbc"
        if not rbc.exists():
            subprocess.run([sys.executable, str(ROOT / "tools/routec/routec.py"), str(source), "-o", str(rbc)],
                           check=True, cwd=ROOT)
        return str(rbc)

    def route_ticks(self, name):
        for line in (ROOT / "test/scenes" / f"{name}.route").read_text().splitlines():
            if line.split()[:1] == ["ticks"]:
                return int(line.split()[1])
        raise SystemExit(f"net-qw: {name}.route has no ticks line")

    # processes ---------------------------------------------------------------------------------------------
    def env(self, extra=None):
        e = {k: v for k, v in os.environ.items() if not k.startswith(("B64_NET_", "B64_QW_", "B64_SHOT"))}
        e["B64_QW_SNDLOG"] = "1"   # every sound start (lib.check_sounds)
        e.update(extra or {})
        return e

    def start_server(self, route, ticks, wait_clients, slots=None, frame_bytes=None, extra=()):
        self.port = free_port()
        cmd = self.h.server_cmd + ["--cart", self.h.rom, "--route", route, "--port", str(self.port), "--ticks",
                                   str(ticks), "--wait-clients", str(wait_clients),
                                   "--cmdlog", str(self.dir / "server.cmdlog")]
        if slots:
            cmd += ["--slots", str(slots)]
        if frame_bytes:
            cmd += ["--frame-bytes", str(frame_bytes)]
        if self.h.ns.tick_us:
            cmd += ["--tick-us", str(self.h.ns.tick_us)]
        cmd += list(extra)
        self.server = lib.Proc("server", cmd, self.env(), str(self.dir / "server.log"), self.t0)
        self.server_ticks = ticks
        if not self.server.wait_line(r"^qw-server: start ", 60):
            raise RuntimeError("server did not start (server.log)")
        self.target = ("127.0.0.1", self.port)

    def start_relay(self, **impair):
        listen = free_port()
        cmd = [sys.executable, "-u", str(ROOT / "tools/net/relay.py"), "--listen", str(listen), "--server",
               f"127.0.0.1:{self.port}", "--seed", str(self.h.ns.seed), "--stats", "10"]
        for k, v in impair.items():
            if v is None:
                continue
            flag = "--" + k.replace("_", "-")
            cmd += [flag, f"{v[0]},{v[1]}" if isinstance(v, tuple) else str(v)]
        self.relay = lib.Proc("relay", cmd, self.env(), str(self.dir / "relay.log"), self.t0)
        if not self.relay.wait_line(r"relay: listen ", 10):
            raise RuntimeError("relay did not start (relay.log)")
        self.target = ("127.0.0.1", listen)
        self.info["relay"] = {k: v for k, v in impair.items()}

    def start_client(self, k, route, env=None, extra=(), direct=False):
        port = self.port if direct else self.target[1]
        e = self.env({"B64_NET_UDP": f"127.0.0.1:{port}", **(env or {})})
        cmd = self.h.client_cmd + ["--cart", self.h.rom, "--route", route, "--client", "--name", f"c{k}"] + list(extra)
        self.clients[k] = lib.Proc(f"client-{k}", cmd, e, str(self.dir / f"client-{k}.log"), self.t0)
        return self.clients[k]

    def wall(self, ticks):
        scale = (self.h.ns.tick_us or 33333) / 33333.0
        return ticks * TICK_S * scale + 120

    def finish(self, client_timeout):
        """Wait for the clients, then the server; stop the relay; parse."""
        end = time.monotonic() + client_timeout
        self.rc = {}
        for k, p in self.clients.items():
            rc = p.wait(max(1.0, end - time.monotonic()))
            if rc is None:
                self.v.check(f"client {k} finished in time", False, f"{client_timeout:.0f} s")
                rc = p.stop()
            self.rc[k] = rc
        rc = self.server.wait(max(10.0, self.wall(self.server_ticks) - (time.monotonic() - self.t0)))
        if rc is None:
            self.v.check("server finished in time", False, "")
            rc = self.server.stop()
        self.server_rc = rc
        if self.relay:
            self.relay.stop()
        for p in list(self.clients.values()) + [self.server]:
            p.stop()
        self.s = lib.parse_server(self.server.text())
        self.c = {k: lib.parse_client(p.text()) for k, p in self.clients.items()}
        self.ids = {k: self.link_id(k) for k in self.clients}
        if self.relay:
            self.info["relay_paths"] = {f"{a}-{b}": d for (a, b), d in lib.parse_relay(self.relay.text()).items()}

    def link_id(self, k):
        """The server's client id of client k (the transport's WELCOME)."""
        for _, line in self.clients[k].text():
            m = re.match(r"net: udp welcome client=(\d+)", line)
            if m:
                return int(m.group(1))
        return None

    # verdicts ----------------------------------------------------------------------------------------------
    def common(self, killed=(), need_checks=True):
        lib.check_server(self.v, self.s, self.server_rc, [self.ids[k] for k in self.clients
                                                          if k not in killed and self.ids[k] is not None])
        for k in self.clients:
            if k not in killed:
                lib.check_client_clean(self.v, k, self.c[k], self.rc[k], need_checks=need_checks)

    def record(self):
        metrics = {k: lib.client_metrics(self.c[k], self.s["clients"].get(self.ids.get(k)),
                                         self.s["costs"].get(self.ids.get(k))) for k in self.clients}
        ticks = [d for _, d in self.s["ticks"]]
        server = {"end": self.s["end"], "joins": [d for _, d in self.s["joins"]],
                  "mapchanges": [d for _, d in self.s["mapchanges"]], "timeouts": [d for _, d in self.s["timeouts"]],
                  "drops": [d for _, d in self.s["drops"]],
                  "tick_us_max": max((d.get("tick_us_max", 0) for d in ticks), default=None)}
        run = {"test": self.test, "case": self.case, "ok": self.v.ok, "dir": str(self.dir), "checks": self.v.items,
               "verdict_lines": self.v.lines(), "metrics": metrics, "server": server, "info": self.info,
               "wall_s": time.monotonic() - self.t0, "shortened": self.h.ns.ticks}
        with open(self.dir / "result.json", "w") as f:
            json.dump(run, f, indent=1, sort_keys=True, default=str)
        self.h.runs.append(run)
        print(f"net-qw: {self.test}/{self.case}: {'PASS' if run['ok'] else 'FAIL'}", flush=True)
        for line in run["verdict_lines"]:
            if not line.startswith("  ok"):
                print(line, flush=True)
        return run

    def abort(self, error):
        self.v.check("run", False, error)
        for p in list(self.clients.values()) + [x for x in (self.server, self.relay) if x]:
            p.stop()
        self.s = lib.parse_server(self.server.text()) if self.server else lib.parse_server([])
        self.c = {k: lib.parse_client(p.text()) for k, p in self.clients.items()}
        self.ids = {k: self.link_id(k) for k in self.clients}
        return self.record()


# ---- the tests ------------------------------------------------------------------------------------------------

def standard(h, test, case, server_route, client_route, n, ticks, relay=None, frame_bytes=None,
             slots=None, server_extra=(), client_env=None, during=None, margin=MARGIN):
    """A server and n clients on the same route from the start; `during`
    acts on the run while it plays. The run to judge, or None when it was
    aborted (and recorded as failed)."""
    r = Run(h, test, case)

    def body():
        route = r.route(client_route, ticks)
        r.start_server(r.route(server_route), ticks + margin, n, slots=slots, frame_bytes=frame_bytes,
                       extra=server_extra)
        if relay is not None:
            r.start_relay(**relay)
        for k in range(n):
            r.start_client(k, route, env=(client_env or {}).get(k))
        if during:
            during(r)
        r.finish(r.wall(ticks + margin))
    try:
        body()
    except (RuntimeError, subprocess.CalledProcessError, OSError) as error:
        r.abort(str(error))
        return None
    return r


def judge_standard(r, floor, full_ticks):
    """The clean checks, the duplicate sound starts (lib.check_sounds) and
    the prediction share; the 11.2 floor is judged
    on every client's player ticks pooled (as measured, blood-net.md 1),
    each client's share noted, on full-length runs only (a run shortened by
    --ticks is dominated by the map start: CP09's coffin carrier is in its
    first 150 ticks)."""
    r.common()
    full = not r.h.ns.ticks or r.h.ns.ticks >= full_ticks
    if floor is not None and not full:
        r.v.note("prediction floor", f"{floor}% not applied: run shortened to {r.h.ns.ticks} of {full_ticks} ticks")
    for k in r.clients:
        lib.check_pred(r.v, k, r.c[k])
        r.info.setdefault("sounds", {})[k] = lib.check_sounds(r.v, k, r.server.text(), r.ids[k], r.clients[k].text())
    r.info["mispredicted_pooled_per_1000"] = lib.check_mispredicted_pooled(r.v, list(r.info["sounds"].values()))
    if floor is not None and full:
        lib.check_pred_pooled(r.v, [r.c[k] for k in r.clients], floor)
    return r.record()


def t_exact1(h):
    for case in h.cases(("e1m1", "cp09")):
        r = standard(h, "exact-1", case, f"net-qw-server-{case}", f"net-qw-{case}", 1, h.ticks(3000))
        if r:
            judge_standard(r, FLOOR[case], 3000)


def t_exact4(h):
    for case in h.cases(("bb1", "cpbb03")):
        r = standard(h, "exact-4", case, f"net-qw-server-{case}", f"net-qw-{case}-pads", 4, h.ticks(20000))
        if r:
            judge_standard(r, FLOOR.get(case), 20000)


def t_exact4_oracle(h):
    for case, route in (("bb1-dm4", "mp-bb1-dm4"), ("cpbb03-dm4", "mp-cpbb03-dm4")):
        if case not in h.cases(("bb1-dm4", "cpbb03-dm4")):
            continue
        r = standard(h, "exact-4-oracle", case, route, route, 4, h.ticks(3000))
        if r:
            judge_standard(r, FLOOR["bb1"] if case == "bb1-dm4" else None, 3000)


def hash_tick_reached(proc, tick, timeout):
    return proc.wait_line(r"^qw-hash: .*\btick=(\d+)", timeout, pred=lambda m: int(m.group(1)) >= tick)


def t_loss(h):
    for case in h.cases(LOSS_CASES):
        ticks = h.ticks(20000)
        clean_from = max(ticks - 600, ticks // 2)

        def during(r, clean_from=clean_from):
            hit = hash_tick_reached(r.clients[0], clean_from, r.wall(clean_from))
            r.relay.send(signal.SIGUSR2)
            r.info["impairment_end"] = {"t": time.monotonic() - r.t0, "tick": int(hit[2].group(1)) if hit else None}
        r = standard(h, "loss", case, "net-qw-server-bb1", "net-qw-bb1-pads", 4, ticks, relay=LOSS_CASES[case],
                     during=during, margin=MARGIN_IMPAIRED)
        if r is None:
            continue
        r.common()
        end = (r.info.get("impairment_end") or {}).get("t")
        r.v.check("impairment ended before the end", end is not None, r.info.get("impairment_end"))
        for k in r.clients:
            if end is not None:
                after = [x for x in r.c[k]["hashes"] if x[0] >= end]
                r.v.check(f"client {k} every dirty item delivered after the loss stopped",
                          after and all(x[3] == 1 for x in after),
                          f"{len(after)} hash checks after it (a hash goes only on a frame carrying every dirty "
                          f"field), first at tick {after[0][2] if after else None}")
            lib.check_pred(r.v, k, r.c[k])
            sv = r.s["clients"].get(r.ids[k], {})
            r.v.note(f"client {k} deferred max ticks per class", sv.get("deferred"))
            check_usercmds(r, k, LOSS_CASES[case])
        r.record()


def check_usercmds(r, k, impair):
    """Main, 2026-12-04: late usercmds (a copy arrived after its tick: the
    lead does not cover the round trip) at most 2% after convergence at
    every latency; lost ones (substituted, no copy ever came) at most 2%
    where the loss is independent and 1-5%, and for the burst cases at
    100 ms (bursts of 2-10 datagrams, within the 12-usercmd redundancy the
    client sends while it sees loss, 3.3); reported otherwise. Recovered
    usercmds (a copy came after its tick only because its first carriers
    were lost) are neither: they are substituted, reported with the
    substituted share."""
    share = lib.subst_share(r.s, r.ids[k])
    if share is None:
        r.v.check(f"client {k} usercmd counts", False, "no qw-server-client or qw-server: cmds line")
        return
    subst, late, recovered, due, basis = share
    lost = lib.lost_share(share)
    r.v.check(f"client {k} late usercmds <= 2%", late is not None and late <= 2.0,
              f"{late}% of {due} due ticks ({basis})")
    r.v.note(f"client {k} substituted / recovered usercmds", f"{subst}% / {recovered}% of {due} due ticks ({basis})")
    if impair.get("burst"):
        within = impair.get("latency_ms") == 100 and impair["burst"][1] <= 10
        what = "bursts of 2-10 within the 12-usercmd redundancy"
    else:
        within = 0.01 <= impair.get("loss", 0) <= 0.05
        what = "independent loss within the redundancy"
    if within:
        r.v.check(f"client {k} lost usercmds <= 2% ({what})",
                  lost is not None and lost <= 2.0, f"{lost}% of {due} due ticks ({basis})")
    else:
        r.v.note(f"client {k} lost usercmds", f"{lost}% of {due} due ticks ({basis})")


def t_desync(h):
    for case in h.cases(("world", "predict", "clean")):
        ticks = max(h.ticks(1200), 700)
        env = {0: {"B64_QW_FAULT": f"{case}:500"}} if case != "clean" else None
        r = standard(h, "desync", case, "net-qw-server-e1m1", "net-qw-e1m1", 1, ticks, client_env=env)
        if r is None:
            continue
        c = r.c[0]
        lib.check_server(r.v, r.s, r.server_rc, [r.ids[0]])
        r.v.check("client 0 exit", r.rc[0] == 0, f"rc={r.rc[0]}")
        before = [x for x in c["hashes"] if isinstance(x[2], int) and x[2] < 500]
        r.v.check("hashes equal before the fault", before and all(x[3] == 1 for x in before), f"{len(before)} checks")
        bad = [x for x in c["hashes"] if x[3] != 1]
        miss = [p for p in c["preds"] if isinstance(p[1], int) and 500 <= p[1] <= 502 and p[2] == 0]
        if case == "world":
            r.v.check("world hash fails within 30 ticks of 500", bad and isinstance(bad[0][2], int)
                      and 500 <= bad[0][2] <= 530, f"first mismatch tick={bad[0][2] if bad else None}")
        elif case == "predict":
            r.v.check("prediction miss recorded at 500", miss, f"{[p[1:] for p in miss]}")
            r.v.note("hash checks after the fault", f"{sum(1 for x in c['hashes'] if x[3] == 1)} ok, {len(bad)} not")
        else:
            r.v.check("no hash mismatch without a fault", not bad, f"{len(bad)}")
            r.v.check("no prediction miss at 500..502 without a fault", not miss,
                      f"{[p[1:] for p in miss]} (else the predict case is inconclusive)")
            r.v.check("hash checks", c["hashes"], f"{len(c['hashes'])}")
        r.record()


def t_budget(h):
    for case in h.cases(("f1200", "f400", "f300")):
        budget = int(case[1:])
        r = standard(h, "budget", case, "net-qw-server-bb1", "net-qw-bb1-gibs", 4, h.ticks(1000),
                     frame_bytes=budget)
        if r is None:
            continue
        # stress budgets: a client whose frames never carry every dirty
        # field gets no world hash; mismatches still fail
        r.common(need_checks=budget == 1200)
        for k in r.clients:
            sv = r.s["clients"].get(r.ids[k], {})
            cost = r.s["costs"].get(r.ids[k], {})
            d = sv.get("deferred") or []
            essential = cost.get("cut_essential")
            backlog = r.s["backlog"].get(r.ids[k], [])
            drain = lib.storm_drain(backlog)
            drain_text = ("no frame cut" if drain is None else
                          f"last cut at tick {drain[0]}, backlog empty at tick {drain[1]}"
                          + (f" (+{drain[1] - drain[0]})" if drain[1] is not None else " (never)"))
            r.v.check(f"client {k} no frame over the 1,200 B cap", isinstance(sv.get("bytes_down_max"), int)
                      and sv["bytes_down_max"] <= 1200, f"max {sv.get('bytes_down_max')} B, cut {sv.get('frames_cut')}")
            if budget != 1200:
                # 11.2's criterion is the 1,200 B frame; smaller budgets are
                # stress cases, recorded only. Classes 1-2 are never deferred
                # by --frame-bytes: when they alone exceed it the frame goes
                # over the budget (over_budget), up to the cap.
                r.v.note(f"client {k} stress {budget} B", f"max frame {sv.get('bytes_down_max')} B, over_budget "
                         f"{cost.get('over_budget')}, cut_essential {essential}, deferred max ticks per class {d}, "
                         f"{drain_text}")
                continue
            # 11.2: near sprites (classes 1-2) never deferred; every deferred
            # item delivered within 10 ticks after the storm stops: from the
            # client's last cut frame to its empty backlog (`qw-server:
            # backlog` lines). The during-storm worst delay is a note.
            r.v.check(f"client {k} near items never deferred (classes 1-2)",
                      len(d) == 7 and d[0] == 0 and d[1] == 0 and not essential, f"deferred {d[:2]}, cut_essential {essential}")
            if drain is None:
                # no cut frame logged: nothing may have been deferred (else
                # the server lacks its backlog lines)
                r.v.check(f"client {k} nothing deferred without a cut frame", len(d) == 7 and max(d) == 0,
                          f"deferred {d}, {len(backlog)} backlog lines")
            else:
                r.v.check(f"client {k} every deferred item delivered within 10 ticks after the storm",
                          drain[1] is not None and drain[1] - drain[0] <= 10, drain_text)
            r.v.note(f"client {k} deferred max ticks per class during the storm", d)
        r.record()


def t_join(h):
    for case in h.cases(("t1000", "t5000", "t15000")):
        at = int(case[1:])
        late = h.ticks(900)
        r = Run(h, "join", case)
        try:
            def body():
                early = r.route("net-qw-bb1-pads", at + late + 300)
                r.start_server(r.route("net-qw-server-bb1"), at + late + 300 + MARGIN, 3, slots=4)
                for k in range(3):
                    r.start_client(k, early)
                if not hash_tick_reached(r.clients[0], at, r.wall(at)):
                    raise RuntimeError(f"tick {at} never reached")
                r.info["late_start_t"] = time.monotonic() - r.t0
                r.start_client(3, r.route("net-qw-bb1-pads", late))
                r.finish(r.wall(at + late + 300 + MARGIN))
            body()
        except (RuntimeError, subprocess.CalledProcessError, OSError) as error:
            r.abort(str(error))
            continue
        r.common()
        c = r.c[3]
        playing = lib.state_times(c, "PLAYING")
        first = lib.first_hash_after(c, playing[0]) if playing else None
        r.v.check("late client: hash equal at the first check after READY", first and first[3] == 1,
                  f"first check {first[1:] if first else None}")
        sj = [d for _, d in r.s["joins"] if d.get("client") == r.ids[3]]
        r.v.check("late client: join logged (server)", sj, sj[-1] if sj else "")
        r.v.check("late client: join logged (client)", c["join"], c["join"])
        r.info["join"] = {"server": sj[-1] if sj else None, "client": c["join"]}
        r.record()


def t_mapchange(h):
    for case in h.cases(("coop-exit", "matchend")):
        if case == "coop-exit":
            r = standard(h, "mapchange", case, "net-qw-server-e1m1", "net-qw-e1m1", 2, max(h.ticks(1500), 1200),
                         slots=2, server_extra=("--exit-at", "600"), margin=MARGIN_FAULT)
        else:
            r = standard(h, "mapchange", case, "net-qw-server-bb1-matchend", "net-qw-bb1-pads", 4,
                         max(h.ticks(2400), 2100), margin=MARGIN_FAULT)
        if r is None:
            continue
        r.common()
        mc = r.s["mapchanges"]
        r.v.check("server map change", mc, [d for _, d in mc])
        if case == "coop-exit":
            r.v.note("co-op exit", "server-forced (b64-server --exit-at 600), not a game exit")
        if mc:
            for k in r.clients:
                c = r.c[k]
                # The client's own order (processes' logs are not flushed
                # in step): PLAYING, then LOADING_MAP for the new map, then
                # PLAYING again.
                first = lib.state_times(c, "PLAYING")
                load = [x for x in lib.state_times(c, "LOADING_MAP") if first and x > first[0]]
                again = [x for x in lib.state_times(c, "PLAYING") if load and x > load[0]]
                r.v.check(f"client {k} rejoined after the map change", again, [s[1] for s in c["states"]])
                loads = [x for x in lib.state_times(c, "LOADING_MAP") if first and x > first[0]]
                r.v.note(f"client {k} map loads after its first PLAYING",
                         f"{len(loads)} (server map changes {len(mc)}, the last ones may come after the client ended)")
                if again:
                    lib.check_hashes(r.v, k, c, after=again[0])
        r.record()


def t_timeouts(h):
    for case in h.cases(("client-kill", "client-pause", "link-cut", "server-kill")):
        ticks = max(h.ticks(1800), 1500)
        n = 1 if case == "server-kill" else 2
        r = Run(h, "timeouts", case)
        try:
            def body():
                route = r.route("net-qw-bb1-pads", ticks)
                r.start_server(r.route("net-qw-server-bb1"), ticks + MARGIN_FAULT, n, slots=n)
                if case == "link-cut":
                    r.start_relay(cut_for=10)
                for k in range(n):
                    r.start_client(k, route)
                victim = r.clients[n - 1]
                if not hash_tick_reached(victim, 300, r.wall(300)):
                    raise RuntimeError("tick 300 never reached")
                r.info["fault_t"] = time.monotonic() - r.t0
                if case == "client-kill":
                    victim.send(signal.SIGKILL)
                elif case == "client-pause":
                    victim.send(signal.SIGSTOP)
                    time.sleep(3.0)
                    victim.send(signal.SIGCONT)
                elif case == "link-cut":
                    r.relay.send(signal.SIGUSR1)
                else:
                    r.server.send(signal.SIGKILL)
                if case == "server-kill":
                    rc = victim.wait(40)
                    r.rc = {0: rc if rc is not None else victim.stop()}
                    r.server_rc = r.server.wait(5)
                    for p in (victim, r.server):
                        p.stop()
                    r.s = lib.parse_server(r.server.text())
                    r.c = {0: lib.parse_client(victim.text())}
                    r.ids = {0: r.link_id(0)}
                else:
                    r.finish(r.wall(ticks + MARGIN_FAULT))
            body()
        except (RuntimeError, subprocess.CalledProcessError, OSError) as error:
            r.abort(str(error))
            continue
        ft = r.info["fault_t"]
        if case == "client-kill":
            r.common(killed=(1,))
            vid = r.ids[1]
            to = [(t, d) for t, d in r.s["timeouts"] if d.get("client") == vid]
            dr = [(t, d) for t, d in r.s["drops"] if d.get("client") == vid]
            r.v.check("server: killed client timed out after 20 s", to and 18.0 <= to[0][0] - ft <= 23.0,
                      f"{to[0][0] - ft:.1f} s after the kill" if to else "no timeout line")
            # 8.3: a timeout is handled as BYE with DROP "timed out" to the
            # (dead) client; the contract's `timeout` line is the evidence,
            # a `drop` line is optional
            r.v.note("server: drop line for the killed client", dr[0][1] if dr else "none (the timeout line stands)")
        elif case == "client-pause":
            r.common()
            vid = r.ids[1]
            r.v.check("server: no timeout or drop for the paused client",
                      not [1 for _, d in r.s["timeouts"] + r.s["drops"] if d.get("client") == vid], "")
            sub = r.s["clients"].get(vid, {}).get("subst")
            r.v.check("server: input substituted while paused (no CMD for 2 s)", isinstance(sub, int) and sub >= 60,
                      f"subst={sub}")
            lib.check_hashes(r.v, 1, r.c[1], after=ft + 3.0)
        elif case == "link-cut":
            r.common()
            r.v.check("server: no timeout during a 10 s cut", not r.s["timeouts"], [d for _, d in r.s["timeouts"]])
            for k in r.clients:
                c = r.c[k]
                it = [t for t in lib.state_times(c, "INTERRUPTED") if t >= ft]
                r.v.check(f"client {k} connection problem after 1 s", it and 0.5 <= it[0] - ft <= 3.0,
                          f"{it[0] - ft:.1f} s" if it else "no INTERRUPTED")
                back = [t for t in lib.state_times(c, "PLAYING") if t >= ft + 10.0]
                r.v.check(f"client {k} playing again after the cut", back and back[0] - (ft + 10.0) <= 10.0,
                          f"{back[0] - ft - 10.0:.1f} s after the restore" if back else "never")
                if back:
                    lib.check_hashes(r.v, k, c, after=back[0])
        else:
            c = r.c[0]
            r.v.check("client exited", r.rc[0] is not None and r.rc[0] >= 0, f"rc={r.rc[0]}")
            it = [t for t in lib.state_times(c, "INTERRUPTED") if t >= ft]
            r.v.check("client: connection problem after 1 s", it and 0.5 <= it[0] - ft <= 3.0,
                      f"{it[0] - ft:.1f} s" if it else "no INTERRUPTED")
            dr = [t for t in lib.state_times(c, "DROPPED") if t >= ft]
            r.v.check("client: to the title after 15 s", dr and 13.0 <= dr[0] - ft <= 18.0,
                      f"{dr[0] - ft:.1f} s" if dr else "no DROPPED")
            reason = (c.get("end") or {}).get("drop_reason", "")
            r.v.check("client: reason 'server not responding'", "not responding" in reason, reason)
        r.record()


def t_angle(h):
    for case in h.cases(("bb1-turn",)):
        r = standard(h, "angle", case, "net-qw-server-bb1", "net-qw-bb1-turn", 4, h.ticks(20000),
                     relay=ANGLE_IMPAIR, margin=MARGIN_IMPAIRED)
        if r is None:
            continue
        r.common()
        for k in r.clients:
            lib.angle_check(r.v, k, r.c[k], r.s["alive"].get(r.ids[k]))
            check_usercmds(r, k, ANGLE_IMPAIR)
        r.record()


def t_n64(h):
    """1 ares client (SC64 USB through tools/net/bridge.py --fifo) + 3 host
    clients, BB1, 5,000 ticks, the server's tick stretched for ares (ares
    ran the cart at 0.57x real time: 660 ticks in 38.5 s, hence 58,000 us).
    The host clients start once the bridge reports the cart's link joined
    (ares boots for over a minute), so that all four are present when the
    server's clock starts."""
    ns = h.ns
    if not ns.n64_route:
        raise SystemExit("net-qw: n64 needs --n64-route ROUTE (the cart's online client scene)")
    ticks = h.ticks(5000)
    tick_us = ns.tick_us or 58000
    r = Run(h, "n64", "bb1")
    ns.tick_us = tick_us
    try:
        def body():
            route = r.route("net-qw-bb1-pads", ticks)
            r.start_server(r.route("net-qw-server-bb1"), ticks + MARGIN, 4, slots=4)
            fin, fout = str(r.dir / "usb-in"), str(r.dir / "usb-out")
            bridge = lib.Proc("bridge", [sys.executable, "-u", str(ROOT / "tools/net/bridge.py"), "--server",
                                         f"127.0.0.1:{r.port}", "--fifo", fin, fout], r.env(),
                              str(r.dir / "bridge.log"), r.t0)
            r.bridge = bridge
            for _ in range(50):
                if os.path.exists(fout):
                    break
                time.sleep(0.1)
            ares_env = r.env({"ARES_SC64": "1", "ARES_SC64_USB_IN": fin, "ARES_SC64_USB_OUT": fout,
                              "ARES_TIMEOUT": str(int(ticks * tick_us / 1e6 * 3 + 600))})
            ares = lib.Proc("ares", [str(ROOT / "test/run/scene.sh"), "--ares", ns.n64_route], ares_env,
                            str(r.dir / "ares.log"), r.t0, cwd=str(ROOT))
            r.clients[0] = ares
            if bridge.wait_line(r"bridge: link joined", 900) is None:
                raise RuntimeError("the cart's link never joined the bridge")
            for k in range(1, 4):
                r.start_client(k, route, direct=True, extra=("--tick-us", str(tick_us)))
            r.finish(r.wall(ticks + MARGIN) * 4 + 900)
            bridge.stop()
        body()
    except (RuntimeError, subprocess.CalledProcessError, OSError) as error:
        r.abort(str(error))
        return
    scene = None
    for line in (ROOT / ns.n64_route).read_text().splitlines():
        if line.split()[:1] == ["scene"]:
            scene = line.split()[1]
    log = pathlib.Path(os.environ.get("BUILD_DIR", ns.build_dir or "")) / "scenes/ares" / (scene or "") / "engine.log"
    if log.exists():
        shutil.copy(log, r.dir / "ares-engine.log")
        text = log.read_text(errors="replace").splitlines()
        r.c[0] = lib.parse_client([(0.0, x) for x in text])
        # engine/core/eng.c pace windows (1 s) once the client plays (the join's
        # windows hold the map load): the average frame period of the worst one
        playing = next((i for i, x in enumerate(text) if x.startswith("qw-client: state=PLAYING")), len(text))
        end = next((i for i, x in enumerate(text) if x.startswith("qw-client: end")), len(text))
        # The first window after PLAYING still holds the map load and the join (loading, not play).
        windows = [x for x in text[playing:end] if x.startswith("pace: tick=")][1:]
        periods = [d["window_us"] / d["frames"] for d in (lib.kv(x) for x in windows)
                   if isinstance(d.get("frames"), int) and d["frames"]]
        r.v.check("ares frame time within the 50 ms gate (worst 1 s window while PLAYING)", periods and max(periods) <= 50000,
                  f"worst {max(periods):.0f} us, mean {sum(periods) / len(periods):.0f} us over {len(periods)} windows"
                  if periods else "no pace lines")
    else:
        r.v.check("ares client log", False, str(log))
    r.ids[0] = next((d.get("client") for _, d in r.s["joins"]
                     if d.get("client") not in [r.ids[k] for k in (1, 2, 3)]), None)
    lib.check_server(r.v, r.s, r.server_rc, [i for i in r.ids.values() if i is not None])
    r.v.check("ares client scene", r.rc[0] == 0, f"rc={r.rc[0]}")
    for k in r.clients:
        lib.check_client_clean(r.v, k, r.c[k], r.rc[k])
    st = r.c[0].get("stats") or {}
    for key in ("us_receive_avg", "us_apply_avg", "us_reconcile_avg", "us_interp_avg", "us_receive", "us_apply",
                "us_reconcile", "us_interp", "row_peak", "row_engine", "row_game"):
        r.v.note(f"ares {key}", st.get(key))
    row = 256 * 1024   # include/b64/pools.def: the `state` row
    r.v.check(f"ares game state row peak fits the state row ({row} B)",
              isinstance(st.get("row_peak"), int) and st["row_peak"] <= row, st.get("row_peak"))
    r.v.note("ares game state row peak vs the 158 KB estimate (net-qw.md 9.5)",
             f"{st.get('row_peak')} of {158 * 1024}")
    # usercmds after convergence, reported (ares does not run the cart at
    # the server's rate, so late usercmds here measure ares as well)
    for k in sorted(r.ids):
        share = lib.subst_share(r.s, r.ids[k]) if r.ids[k] is not None else None
        if share:
            r.v.note(f"client {k} usercmds substituted / late / recovered / lost %",
                      f"{share[0]} / {share[1]} / {share[2]} / {lib.lost_share(share)} of {share[3]} due ticks ({share[4]})")
    r.record()


def t_gain(h):
    """Sound gains online against local play: the client route played
    online (B64_SND_GAINLOG) and the same route played locally by b64-host
    in this run's directory (local.log); lib.check_gains."""
    for case in h.cases(("e1m1",)):
        ticks = h.ticks(3000)
        r = standard(h, "gain", case, f"net-qw-server-{case}", f"net-qw-{case}", 1, ticks,
                     client_env={0: {"B64_SND_GAINLOG": "1"}})
        if not r:
            continue
        r.common()
        if h.ns.fake:
            r.v.note("gains", "not judged with --fake (the stand-in has no sound)")
            r.record()
            continue
        local = r.dir / "local.log"
        with open(local, "w") as out:
            rc = subprocess.run(h.client_cmd + ["--cart", h.rom, "--route", r.route(f"net-qw-{case}", ticks)],
                                env=r.env({"B64_SND_GAINLOG": "1"}), stdout=out, stderr=subprocess.STDOUT,
                                timeout=r.wall(ticks)).returncode
        r.v.check("local run", rc == 0, f"exit {rc}, {local}")
        r.info["gains"] = lib.check_gains(r.v, 0, lib.gain_starts(local.read_text(errors="replace").splitlines()),
                                          lib.gain_starts(line for _, line in r.clients[0].text()))
        r.record()


def t_leave(h):
    """Online play left from the front end, then local play in the same
    process (net.md 7.4): the front-end scene (b64-host --route, no
    --client) through the in-process bridge (B64_NET_UDP), against co-op
    E1M1. disconnect: DISCONNECT twice, LOAD GAME and two NEW GAMEs after
    (net-qw-leave-disconnect); server-end, server-kill: the server ends
    (DROP) or dies (15 s, "server not responding"), then two NEW GAMEs
    (net-qw-leave-drop). Verdict: the scene's own log pattern and exit 0
    (no crash in the local games), the online hash checks all equal."""
    for case in h.cases(("disconnect", "server-end", "server-kill")):
        name = "net-qw-leave-disconnect" if case == "disconnect" else "net-qw-leave-drop"
        r = Run(h, "leave", case)
        try:
            def body():
                route = r.route(name)
                ticks = r.route_ticks(name)
                server_ticks = 600 if case == "server-end" else 20000
                r.start_server(r.route("net-qw-server-e1m1"), server_ticks, 1, slots=1)
                e = r.env({"B64_NET_UDP": f"127.0.0.1:{r.port}"})
                c = lib.Proc("client-0", h.client_cmd + ["--cart", h.rom, "--route", route], e,
                             str(r.dir / "client-0.log"), r.t0)
                r.clients[0] = c
                if case == "server-kill":
                    if not hash_tick_reached(c, 200, r.wall(200)):
                        raise RuntimeError("tick 200 never reached")
                    r.info["fault_t"] = time.monotonic() - r.t0
                    r.server.send(signal.SIGKILL)
                rc = c.wait(r.wall(ticks) + 60)
                r.rc = {0: rc if rc is not None else c.stop()}
                r.server.stop()
                r.s = lib.parse_server(r.server.text())
                r.c = {0: lib.parse_client(c.text())}
                r.ids = {0: r.link_id(0)}
            body()
        except (RuntimeError, subprocess.CalledProcessError, OSError) as error:
            r.abort(str(error))
            continue
        text = "\n".join(line for _, line in r.clients[0].text())
        pattern = next(line.split(" ", 2)[2].strip("'") for line in (ROOT / "test/scenes" / f"{name}.route")
                       .read_text().splitlines() if line.startswith("observe log "))
        c = r.c[0]
        r.v.check("client exit (the scene ran to its end)", r.rc[0] == 0, f"rc={r.rc[0]}")
        r.v.check("client no fatal", not c["fatal"], "; ".join(c["fatal"])[:200])
        r.v.check("client scene line", re.search(r"^scene: ticks=", text, re.M), "")
        r.v.check("the scene's log pattern", re.search(pattern, text, re.M), pattern[:120])
        lib.check_hashes(r.v, 0, c)
        if case == "disconnect":
            left = [line for _, line in r.server.text() if line.startswith("qw-server: bye ")]
            r.v.check("server: the client left twice (BYE)", len(left) >= 2, left)
        else:
            reason = "shut down" if case == "server-end" else "not responding"
            r.v.check(f"client dropped: {reason}", re.search(rf"^ui: online end dropped=1 .*{reason}", text, re.M | re.I),
                      "")
        r.record()


TESTS = {"exact-1": t_exact1, "exact-4": t_exact4, "exact-4-oracle": t_exact4_oracle, "loss": t_loss,
         "desync": t_desync, "budget": t_budget, "join": t_join, "mapchange": t_mapchange, "timeouts": t_timeouts,
         "angle": t_angle, "gain": t_gain, "leave": t_leave}


def build(ns):
    pack = ns.pack or os.environ.get("B64_PACK")
    if not pack:
        raise SystemExit("net-qw: --build needs --pack or B64_PACK")
    cmd = ["make", "--no-print-directory", "-j4", f"BUILD_DIR={ns.build_dir}", "B64_GAME=blood", f"B64_PACK={pack}",
           "host", "server"]
    print("net-qw:", " ".join(cmd), flush=True)
    subprocess.run(cmd, check=True, cwd=ROOT)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("tests", nargs="+", metavar="TEST")
    ap.add_argument("--build-dir", default=os.environ.get("BUILD_DIR"))
    ap.add_argument("--build", action="store_true", help="make host server first")
    ap.add_argument("--pack", help="B64_PACK for --build")
    ap.add_argument("--evidence", default=str(WORK / "evidence/net/NetEngine"))
    ap.add_argument("--ticks", type=int, help="shorten the client routes (smoke runs)")
    ap.add_argument("--case", action="append", help="only these cases (repeatable)")
    ap.add_argument("--seed", type=int, default=1, help="relay seed")
    ap.add_argument("--tick-us", type=int, help="server tick (b64-server --tick-us)")
    ap.add_argument("--drop-packs", action="store_true", help="every server with b64-server --drop-packs")
    ap.add_argument("--n64-route", help="n64: the cart's online client route (test/run/scene.sh --ares)")
    ap.add_argument("--fake", action="store_true", help="stand-in server and clients (tests the harness)")
    ns = ap.parse_args()
    if ns.tests == ["selftest"]:
        sys.exit(lib.selftest())
    if ns.tests[0] == "table":
        runs = [json.load(open(p)) for d in ns.tests[1:] for p in sorted(pathlib.Path(d).rglob("result.json"))]
        print(lib.results_table(runs), end="")
        sys.exit(0)
    names = []
    for t in ns.tests:
        if t == "all":
            names += list(TESTS)
        elif t in TESTS or t == "n64":
            names.append(t)
        else:
            ap.error(f"unknown test {t}; tests: {', '.join(TESTS)}, all, n64, selftest")
    if not ns.fake:
        if not ns.build_dir:
            ap.error("BUILD_DIR or --build-dir required")
        ns.build_dir = os.path.abspath(ns.build_dir)
        if ns.build:
            build(ns)
        for f in ("host/b64-server", "host/b64-host", "build64.z64"):
            if not os.path.exists(os.path.join(ns.build_dir, f)):
                raise SystemExit(f"net-qw: {ns.build_dir}/{f} missing (--build)")
    h = Harness(ns)
    h.evidence.mkdir(parents=True, exist_ok=True)
    for name in names:
        (t_n64 if name == "n64" else TESTS[name])(h)
    doc = {"runs": h.runs, "args": vars(ns), "when": time.strftime("%Y-%m-%d %H:%M:%S")}
    lib.write_summary(str(h.evidence / "summary"), doc)
    print(lib.summary_text(doc), end="")
    sys.exit(0 if h.runs and all(r["ok"] for r in h.runs) else 1)


if __name__ == "__main__":
    main()
