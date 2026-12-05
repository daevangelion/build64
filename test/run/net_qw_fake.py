#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""A stand-in for b64-server and `b64-host --client` (test/run/net-qw.py
--fake): the same command lines and the shared contract's log lines, a toy
protocol of its own over UDP (so the relay's loss, cuts, kills and pauses
reach it), no game. It tests the harness's process handling, timing and
verdicts, never the engine.

    net_qw_fake.py server --cart R --route R --port P --ticks N --wait-clients W [--slots S]
                          [--frame-bytes B] [--tick-us U] [--cmdlog F] [--exit-at T[:MAP]]
    net_qw_fake.py client --cart R --route R --client [--name N] [--input-slot K]   (B64_NET_UDP)

Toy protocol: client H (hello), C tick, B (bye); server W id, T tick, M
reason (map change), D reason (drop). Faults: B64_QW_FAULT world:T (a hash
mismatch at the first check from T), predict:T (a prediction miss at T).
A gap in the server ticks received gives a qw-angle line (equal angles).
NET_QW_FAKE_EXACT_PCT (default 100) sets the client's prediction exact share.
"""
import argparse
import os
import pathlib
import socket
import sys
import time

STATS = ("frames_applied frames_late frames_lost bytes_down bytes_up bytes_down_max hash_checks hash_mismatches "
         "refreshes pred_ticks pred_exact pred_substituted pred_snaps replays pred_err_p50 pred_err_p95 pred_err_max "
         "events events_stale reliable_applied reliable_peak slack_min slack_max render_delay_q16 join_bytes "
         "join_resent join_us us_receive us_apply us_reconcile us_interp row_peak row_engine row_game").split()


def out(text):
    print(text, flush=True)


def route_value(route, key):
    """A line's value in the route's source (the .route beside the .rbc)."""
    src = pathlib.Path(route).with_suffix(".route")
    for line in src.read_text().splitlines() if src.exists() else ():
        w = line.split()
        if w[:1] == [key]:
            return w[1]
        if key == "time" and w[:1] == ["match"] and "time" in w:
            return w[w.index("time") + 1]
    return None


def server(ns):
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.bind(("127.0.0.1", ns.port))
    s.setblocking(False)
    budget = ns.frame_bytes or 1200
    out(f"qw-server: start map=fake slots={ns.slots or ns.wait_clients} port={ns.port} frame_bytes={budget}")
    clients, ever, seen, tick, started, nxt = {}, {}, {}, 0, False, 0.0
    tick_s = (ns.tick_us or 33333) / 1e6
    match_time = route_value(ns.route, "time")
    exit_at = int(ns.exit_at.split(":")[0]) if ns.exit_at else None
    while tick < ns.ticks:
        now = time.monotonic()
        while True:
            try:
                d, a = s.recvfrom(2048)
            except BlockingIOError:
                break
            w = d.decode().split()
            if w[0] == "H":
                if a not in clients:
                    cid = len(ever)
                    clients[a] = cid
                    ever[cid] = {"cmds": 0, "subst": 0}
                    out(f"qw-server: join client={cid} slot={cid} base_crc=0badf00d bytes=3000 fragments=3 resent=0 "
                        f"us=500 tick={tick}")
                    out(f"qw-server: ready client={cid} tick={tick}")
                s.sendto(f"W {clients[a]}".encode(), a)
                seen[a] = now
            elif w[0] == "C" and a in clients:
                seen[a] = now
                ever[clients[a]]["cmds"] += 1
            elif w[0] == "B" and a in clients:
                out(f"qw-server: bye client={clients.pop(a)}")
        if not started and len(clients) >= ns.wait_clients:
            started, nxt = True, now
        if not started or now < nxt:
            time.sleep(0.001)
            continue
        nxt += tick_s
        tick += 1
        for a, cid in list(clients.items()):
            if now - seen[a] > 20.0:
                out(f"qw-server: timeout client={cid}")
                out(f"qw-server: drop client={cid} reason=timed out")
                del clients[a]
                continue
            if now - seen[a] > 2 * tick_s:
                ever[cid]["subst"] += 1
            try:
                s.sendto(f"T {tick}".encode(), a)
            except OSError:
                pass
            if tick % 30 == 0:
                out(f"qw-server: hash client={cid} frame={tick} tick={tick} hash=0123456789abcdef")
                out(f"qws-snd: tick={tick} client={cid} sfx=1 owner=0 flags=0 seq={tick // 30} sent=yes again=0")
        if tick % 300 == 0:
            out(f"qw-server: tick={tick} tick_us_avg=900 tick_us_max=3000")
        reason = "EXIT" if exit_at == tick else "MATCH_END" if match_time and int(match_time) == tick else None
        if reason:
            out(f"qw-server: mapchange map=fake reason={reason} tick={tick}")
            for a in clients:
                s.sendto(f"M {reason}".encode(), a)
    for a in clients:
        for _ in range(3):
            s.sendto(b"D shutdown", a)
    out(f"qw-server: end ticks={tick}")
    for cid, e in ever.items():
        out(f"qw-server-client: client={cid} frames={tick} bytes_down_mean=400 bytes_down_p95=700 "
            f"bytes_down_max={min(budget, 1100)} frames_cut=0 deferred=0,0,1,2,0,0,0 cmds={e['cmds']} "
            f"subst={e['subst']} late=0 dropped=0 events_stale=0 reliable_peak=100 hashes={tick // 30} us_vis=40 "
            f"us_track=30 us_enc=20")


def client(ns):
    host, _, port = os.environ["B64_NET_UDP"].rpartition(":")
    peer = (host, int(port))
    out(f"net: udp server {host}:{port}")
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.setblocking(False)
    ticks = int(route_value(ns.route, "ticks"))
    fault = os.environ.get("B64_QW_FAULT", "")
    kind, _, at = fault.partition(":")
    at = int(at) if at else None
    state, tick, last_t, last_hello, last_frame, checks, faulted = "IDLE", 0, 0, 0.0, None, 0, False

    def go(name):
        nonlocal state
        if state != name:
            state = name
            out(f"qw-client: state={name} tick={tick}")

    def end(reason=""):
        try:
            s.sendto(b"B", peer)
        except OSError:
            pass
        out(f"qw-client: end slot={cid if cid is not None else -1} state={state} drop_reason={reason}")
        vals = dict.fromkeys(STATS, 0)
        exact = tick * int(os.environ.get("NET_QW_FAKE_EXACT_PCT", "100")) // 100
        vals.update(hash_checks=checks, pred_ticks=tick, pred_exact=exact, frames_applied=last_t, row_peak=150000)
        out("qw-client-stats: " + " ".join(f"{k}={v}" for k, v in vals.items()))
        out("net: udp summary udp_out=1 udp_in=1 server_seq_gaps=0 reconnects=0")
        sys.exit(0)

    cid = None
    nxt = time.monotonic()
    while True:
        now = time.monotonic()
        if cid is None and now - last_hello > 1.0:
            last_hello = now
            s.sendto(b"H", peer)
        while True:
            try:
                d = s.recv(2048).decode().split()
            except (BlockingIOError, ConnectionRefusedError):
                break
            if d[0] == "W" and cid is None:
                cid = int(d[1])
                out(f"net: udp welcome client={cid} server_tick=0")
                go("LOADING_MAP")
                go("JOINING")
                out("qw-join: bytes=3000 fragments=3 resent=0 us=80000")
                go("PLAYING")
                last_frame = now
            elif d[0] == "T" and cid is not None:
                t = int(d[1])
                last_frame = now
                if state == "INTERRUPTED":
                    go("PLAYING")
                if t > last_t + 1 and last_t:
                    out(f"qw-angle: tick={t} server={t * 1000} predicted={t * 1000}")
                if t > last_t and t % 30 == 0:
                    out(f"qw-snd: tick={t} path=server kind=play sfx=1 owner=0 flags=0 seq={t // 30} again=0")
                for h in range(last_t + 1, t + 1):
                    if h % 30 == 0:
                        checks += 1
                        bad = kind == "world" and at is not None and h >= at and not faulted
                        faulted = faulted or bad
                        out(f"qw-hash: frame={h} tick={h} ok={0 if bad else 1}")
                last_t = max(last_t, t)
            elif d[0] == "M":
                go("LOADING_MAP")
                go("JOINING")
                go("PLAYING")
            elif d[0] == "D":
                go("DROPPED")
                end(" ".join(d[1:]))
        if last_frame is not None and state == "PLAYING" and now - last_frame > 1.0:
            go("INTERRUPTED")
        if last_frame is not None and now - last_frame > 15.0:
            go("DROPPED")
            end("server not responding")
        if state == "PLAYING" and now >= nxt:
            nxt += 1 / 30.0
            tick += 1
            if kind == "predict" and tick == at:
                out(f"qw-pred: tick={tick} exact=0 err=1 subst=0")
            try:
                s.sendto(f"C {tick}".encode(), peer)
            except OSError:
                pass
            if tick >= ticks:
                end()
        elif state != "PLAYING":
            nxt = now
        time.sleep(0.002)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("role", choices=("server", "client"))
    ap.add_argument("--cart")
    ap.add_argument("--route", required=True)
    ap.add_argument("--port", type=int)
    ap.add_argument("--ticks", type=int)
    ap.add_argument("--wait-clients", type=int, default=1)
    ap.add_argument("--slots", type=int)
    ap.add_argument("--frame-bytes", type=int)
    ap.add_argument("--tick-us", type=int)
    ap.add_argument("--cmdlog")
    ap.add_argument("--exit-at")
    ap.add_argument("--client", action="store_true")
    ap.add_argument("--name")
    ap.add_argument("--input-slot", type=int)
    ns = ap.parse_args()
    (server if ns.role == "server" else client)(ns)


if __name__ == "__main__":
    main()
