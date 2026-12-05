# SPDX-License-Identifier: MIT
"""test/run/net-qw.py's parts: processes with timestamped output, the
shared-contract log lines (server `qw-server:`, client `qw-client:` ...)
parsed, the 11.2 pass conditions and the 11.3 metrics
(docs/design/net-qw.md). No game knowledge: only the log lines.
"""
import json
import os
import re
import signal
import subprocess
import threading
import time

KV = re.compile(r"([A-Za-z_][A-Za-z0-9_]*)=(\S*)")
HEX_KEYS = {"hash", "base_crc"}       # printed in hex by the contract


def kv(text):
    """key=value pairs of a line; numbers as int (hex for HEX_KEYS) or
    float where they are."""
    out = {}
    for k, v in KV.findall(text):
        out[k] = num(v, 16 if k in HEX_KEYS else 10)
    return out


def num(v, base=10):
    try:
        return int(v, base)
    except ValueError:
        pass
    try:
        return float(v)
    except ValueError:
        return v


# ---- processes -----------------------------------------------------------------------------------------------

class Proc:
    """A child with its stdout and stderr read line by line into `lines`
    as (seconds since the run's t0, text) and written to LOG (raw) and
    LOG.t (each line with its time)."""

    def __init__(self, name, cmd, env, log, t0, cwd=None):
        self.name, self.cmd, self.t0, self.log = name, cmd, t0, log
        self.lines, self.cv = [], threading.Condition()
        self.raw = open(log, "w", buffering=1)
        self.stamped = open(log + ".t", "w", buffering=1)
        self.raw.write("# " + " ".join(cmd) + "\n")
        self.p = subprocess.Popen(cmd, env=env, cwd=cwd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                  stdin=subprocess.DEVNULL, start_new_session=True)
        self.started = time.monotonic() - t0
        self.reader = threading.Thread(target=self._read, daemon=True)
        self.reader.start()
        self.events = []                  # (time, what): signals the harness sent

    def _read(self):
        last = -1.0
        for raw in iter(self.p.stdout.readline, b""):
            line = raw.decode(errors="replace").rstrip("\r\n")
            # Strictly increasing, so that times order the lines of one
            # process even when it writes a batch at once.
            t = max(time.monotonic() - self.t0, last + 1e-6)
            last = t
            with self.cv:
                self.lines.append((t, line))
                self.cv.notify_all()
            self.raw.write(line + "\n")
            self.stamped.write(f"{t:9.3f} {line}\n")
        self.p.stdout.close()
        with self.cv:
            self.cv.notify_all()

    def wait_line(self, pattern, timeout, start=0, pred=None):
        """The first line from index `start` matching `pattern` (and `pred`
        on its match): (index, time, match), or None at the timeout or when
        the process ended without one."""
        rx = re.compile(pattern)
        end = time.monotonic() + timeout
        i = start
        with self.cv:
            while True:
                while i < len(self.lines):
                    t, line = self.lines[i]
                    m = rx.search(line)
                    if m and (pred is None or pred(m)):
                        return i, t, m
                    i += 1
                left = end - time.monotonic()
                if left <= 0 or (self.p.poll() is not None and not self.reader.is_alive()):
                    return None
                self.cv.wait(min(left, 0.2))

    def send(self, sig):
        self.events.append((time.monotonic() - self.t0, signal.Signals(sig).name))
        try:
            os.kill(self.p.pid, sig)
        except ProcessLookupError:
            pass

    def wait(self, timeout):
        try:
            rc = self.p.wait(timeout)
        except subprocess.TimeoutExpired:
            return None
        self.reader.join(5)
        return rc

    def stop(self, timeout=5.0):
        """SIGTERM, then SIGKILL; the exit code (negative: the signal)."""
        if self.p.poll() is None:
            self.send(signal.SIGTERM)
            if self.wait(timeout) is None:
                self.send(signal.SIGKILL)
                self.wait(timeout)
        self.reader.join(5)
        self.raw.close()
        self.stamped.close()
        return self.p.returncode

    def text(self):
        with self.cv:
            return list(self.lines)


# ---- log parsing ---------------------------------------------------------------------------------------------

def parse_client(lines):
    """A client's log ((time, text) pairs) as its contract lines."""
    c = {"states": [], "hashes": [], "preds": [], "angles": [], "join": None, "end": None, "stats": None,
         "udp": None, "fatal": [], "seq": []}
    for t, line in lines:
        if line.startswith("qw-client: state="):
            d = kv(line)
            c["states"].append((t, d.get("state"), d.get("tick")))
        elif line.startswith("qw-hash:"):
            d = kv(line)
            c["hashes"].append((t, d.get("frame"), d.get("tick"), d.get("ok")))
        elif line.startswith("qw-pred:"):
            d = kv(line)
            c["preds"].append((t, d.get("tick"), d.get("exact"), d.get("err"), d.get("subst"), d.get("carrier")))
            c["seq"].append(("pred", d))
        elif line.startswith("qw-angle:"):
            d = kv(line)
            c["angles"].append((t, d.get("tick"), d.get("server"), d.get("predicted")))
            c["seq"].append(("angle", d))
        elif line.startswith("msg: ") and "priority=0 " in line:
            c["seq"].append(("obit", line))
        elif line.startswith("qw-join:"):
            c["join"] = kv(line)
        elif line.startswith("qw-client: end "):
            c["end"] = kv(line)
            m = re.search(r"drop_reason=(.*)$", line)
            c["end"]["drop_reason"] = m.group(1).strip() if m else ""
        elif line.startswith("qw-client-stats:"):
            c["stats"] = kv(line)
        elif line.startswith("net: udp summary"):
            c["udp"] = kv(line)
        elif line.startswith("b64 fatal:"):
            c["fatal"].append(line)
    return c


def parse_server(lines):
    s = {"start": None, "joins": [], "ready": [], "hashes": [], "drops": [], "byes": [], "timeouts": [],
         "mapchanges": [], "ticks": [], "end": None, "clients": {}, "costs": {}, "backlog": {}, "cmds": {}, "alive": {},
         "fatal": []}
    for t, line in lines:
        if not line.startswith("qw-server"):
            if line.startswith("b64 fatal:"):
                s["fatal"].append(line)
            continue
        d = kv(line)
        if line.startswith("qw-server-client:"):
            if isinstance(d.get("deferred"), str) or isinstance(d.get("deferred"), int):
                d["deferred"] = [int(x) for x in str(d["deferred"]).split(",") if x != ""]
            s["clients"][d.get("client")] = d
            continue
        if line.startswith("qw-server-cost:"):
            s["costs"][d.get("client")] = d
            continue
        what = line.split(":", 1)[1].split()[0] if " " in line else ""
        if what.startswith("start"):
            s["start"] = d
        elif what == "join":
            s["joins"].append((t, d))
        elif what == "ready":
            s["ready"].append((t, d))
        elif what == "hash":
            s["hashes"].append((t, d))
        elif what == "drop":
            s["drops"].append((t, d))
        elif what == "bye":
            s["byes"].append((t, d))
        elif what == "timeout":
            s["timeouts"].append((t, d))
        elif what == "mapchange":
            s["mapchanges"].append((t, d))
        elif what.startswith("tick="):
            s["ticks"].append((t, d))
        elif what == "end":
            s["end"] = d
        elif what == "backlog":
            s["backlog"].setdefault(d.get("client"), []).append(d)
        elif what == "cmds":
            s["cmds"].setdefault(d.get("client"), []).append(d)
        elif what == "alive":
            s["alive"].setdefault(d.get("client"), []).append((d.get("tick"), d.get("alive")))
    return s


CONVERGE_TICKS = 300      # usercmd lead settling time after a client's READY


def subst_share(server, client):
    """The share of the client's due usercmd ticks the server substituted
    (and the late and recovered shares), after convergence: from the first `qw-server:
    cmds` sample at least CONVERGE_TICKS after its READY to its last
    sample. Without samples, the whole run from the end line (stricter: it
    includes the settling). Recovered (3.3): substituted, a copy came later
    only because its first carriers were lost (0 in logs without it).
    (subst %, late %, recovered %, ticks, basis) or None."""
    ready = [d.get("tick") for _, d in server["ready"] if d.get("client") == client]
    samples = [d for d in server["cmds"].get(client, []) if isinstance(d.get("tick"), int)]
    if ready and samples:
        start = [d for d in samples if d["tick"] >= ready[0] + CONVERGE_TICKS]
        if len(start) >= 2:
            a, b = start[0], start[-1]
            due = (b["cmds"] - a["cmds"]) + (b["subst"] - a["subst"])
            return (pct(b["subst"] - a["subst"], due), pct(b["late"] - a["late"], due),
                    pct(b.get("recovered", 0) - a.get("recovered", 0), due), due, f"ticks {a['tick']}-{b['tick']}")
    end = server["clients"].get(client)
    if end and isinstance(end.get("cmds"), int) and isinstance(end.get("subst"), int):
        due = end["cmds"] + end["subst"]
        return (pct(end["subst"], due), pct(end.get("late", 0), due), pct(end.get("recovered", 0), due), due,
                "whole run (no qw-server: cmds samples)")
    return None


def lost_share(share):
    """Lost usercmds (substituted, no copy ever came) from a subst_share
    tuple; late may exceed subst slightly (a59c6a5, 1% loss): clamped at 0."""
    subst, late, recovered = share[0], share[1], share[2]
    if subst is None or late is None:
        return None
    return max(0.0, round(subst - late - (recovered or 0), 3))


def storm_drain(backlog):
    """From one client's `qw-server: backlog` lines: (S, D), S the last tick
    whose frame was cut (the storm's end for this client), D the first tick
    at or after S with an empty backlog (None: never drained in the log);
    None when no frame was cut."""
    cuts = [b["tick"] for b in backlog if b.get("cut") == 1 and isinstance(b.get("tick"), int)]
    if not cuts:
        return None
    end = max(cuts)
    drained = [b["tick"] for b in backlog if b.get("items") == 0 and isinstance(b.get("tick"), int)
               and b["tick"] >= end]
    return end, (min(drained) if drained else None)


def parse_relay(lines):
    """The relay's summary lines: {(client, dir): counters}."""
    out = {}
    for _, line in lines:
        m = re.search(r"relay: summary (client=\d+ dir=\w+.*)$", line)
        if m:
            d = kv(m.group(1))
            out[(d["client"], d["dir"])] = d
    return out


# ---- metrics (11.3) -------------------------------------------------------------------------------------------

def pct(a, b):
    return round(100.0 * a / b, 3) if b and b > 0 else None


def client_metrics(c, server_client=None, server_cost=None):
    st = c.get("stats") or {}
    sv = server_client or {}
    cost = server_cost or {}
    hashes = c["hashes"]
    m = {
        "hash_checks": len(hashes),
        "hash_mismatches": sum(1 for h in hashes if h[3] != 1),
        "pred_exact_pct": pct(st.get("pred_exact", 0), st.get("pred_ticks", 0)),
        "pred_misses_logged": len(c["preds"]),
        "pred_carrier": carrier_misses(c),
        "pred_exact_ex_carrier_pct": pct(st.get("pred_exact", 0), st.get("pred_ticks", 0) - carrier_misses(c)),
        "states": [s[1] for s in c["states"]],
        "end_state": (c.get("end") or {}).get("state"),
        "drop_reason": (c.get("end") or {}).get("drop_reason"),
    }
    for k in ("frames_applied", "frames_late", "frames_lost", "bytes_down", "bytes_up", "bytes_down_max",
              "hash_checks", "hash_mismatches", "refreshes", "pred_ticks", "pred_exact", "pred_substituted",
              "pred_snaps", "replays", "pred_err_p50", "pred_err_p95", "pred_err_max", "events", "events_stale",
              "reliable_applied", "reliable_peak", "slack_min", "slack_max", "render_delay_q16", "join_bytes",
              "join_resent", "join_us", "us_receive", "us_apply", "us_reconcile", "us_interp", "row_peak",
              "row_engine", "row_game", "wide_ticks"):
        if k in st:
            m["client_" + k] = st[k]
    ticks = st.get("pred_ticks", 0) + st.get("pred_substituted", 0)
    if ticks and "bytes_up" in st:
        m["bytes_up_per_tick"] = round(st["bytes_up"] / ticks, 1)
    for k in ("frames", "bytes_down_mean", "bytes_down_p95", "bytes_down_max", "frames_cut", "deferred", "cmds",
              "subst", "late", "recovered", "dropped", "events_stale", "reliable_peak", "hashes", "us_vis", "us_track",
              "us_enc"):
        if k in sv:
            m["server_" + k] = sv[k]
    for k in ("us_vis_avg", "us_track_avg", "us_enc_avg", "join_bytes", "join_fragments", "join_us", "over_budget",
              "cut_essential"):
        if k in cost:
            m["server_" + k] = cost[k]
    if c.get("join"):
        m["join"] = c["join"]
    if c.get("udp"):
        m["udp"] = {k: c["udp"][k] for k in ("udp_out", "udp_in", "server_seq_gaps", "reconnects", "down_resent",
                                             "udp_rtt_us_avg", "udp_rtt_us_max") if k in c["udp"]}
    errs = sorted(p[3] for p in c["preds"] if isinstance(p[3], int))
    if errs:
        m["pred_err_logged_p50"] = errs[len(errs) // 2]
        m["pred_err_logged_p95"] = errs[min(len(errs) - 1, len(errs) * 95 // 100)]
        m["pred_err_logged_max"] = errs[-1]
    return m


# ---- checks ---------------------------------------------------------------------------------------------------

class Verdict:
    def __init__(self):
        self.items = []

    def check(self, what, ok, detail=""):
        self.items.append({"check": what, "ok": bool(ok), "detail": str(detail)})
        return ok

    def note(self, what, detail):
        self.items.append({"check": what, "ok": None, "detail": str(detail)})

    @property
    def ok(self):
        return all(i["ok"] is not False for i in self.items) and any(i["ok"] for i in self.items)

    def lines(self):
        tag = {True: "ok  ", False: "FAIL", None: "note"}
        return [f"  {tag[i['ok']]} {i['check']}: {i['detail']}" for i in self.items]


def state_times(c, name):
    return [t for t, s, _ in c["states"] if s == name]


def check_client_clean(v, k, c, rc, expect_end=True, need_checks=True, server_ended=None):
    """A client that ran its route: exit 0, reached PLAYING, never dropped,
    hash checks > 0 (a note with need_checks False: a frame budget so small
    that no frame carries every dirty field gets no hash), every one equal.
    server_ended (net-custom n64 only: a client whose route may outlast the
    server's --ticks): True when the server's end line is present and it
    exited 0; the client is then also clean when its one drop is "server
    shut down", the session's normal end (as hw-run.sh STOP_ON=end). Any
    other drop, or that one without the server's end, fails."""
    v.check(f"client {k} exit", rc == 0, f"rc={rc}")
    v.check(f"client {k} no fatal", not c["fatal"], "; ".join(c["fatal"])[:200])
    v.check(f"client {k} reached PLAYING", state_times(c, "PLAYING"), [s[1] for s in c["states"]])
    drops, reason = state_times(c, "DROPPED"), (c.get("end") or {}).get("drop_reason", "")
    if server_ended is None:
        v.check(f"client {k} never DROPPED", not drops, reason)
    else:
        v.check(f"client {k} never DROPPED, or once by the server's end (server shut down, server end line, exit 0)",
                not drops or (len(drops) == 1 and reason == "server shut down" and server_ended),
                f"drops={len(drops)} reason={reason or 'none'} server_ended={server_ended}")
    if expect_end:
        v.check(f"client {k} end lines", c["end"] is not None and c["stats"] is not None,
                "qw-client: end / qw-client-stats:")
    check_hashes(v, k, c, need_checks=need_checks)


def check_hashes(v, k, c, after=None, need_checks=True):
    hs = [h for h in c["hashes"] if after is None or h[0] >= after]
    bad = [h for h in hs if h[3] != 1]
    what = f"{len(hs)} checks" + (f" after t={after:.1f}" if after else "")
    if need_checks:
        v.check(f"client {k} hash checks", hs, what)
    else:
        v.note(f"client {k} hash checks", what)
    v.check(f"client {k} hash mismatches 0", not bad,
            f"{len(bad)} of {len(hs)}" + (f", first frame={bad[0][1]} tick={bad[0][2]}" if bad else ""))


def carrier_misses(c):
    """Inexact non-substituted usercmd ticks the client marked `carrier=1`:
    the predicted sector's floor or ceiling moved between the world the
    prediction ran against and the server's (net-qw.md 6.2, v2's
    extrapolation)."""
    return sum(1 for p in c["preds"] if len(p) > 5 and p[5] == 1 and p[4] == 0)


def check_pred(v, k, c):
    """One client's prediction share, noted (the floor is judged pooled:
    check_pred_pooled)."""
    st = c.get("stats") or {}
    share = pct(st.get("pred_exact", 0), st.get("pred_ticks", 0))
    carrier = carrier_misses(c)
    ex = pct(st.get("pred_exact", 0), st.get("pred_ticks", 0) - carrier)
    v.note(f"client {k} prediction exact", f"{share}% ({st.get('pred_exact', 0)}/{st.get('pred_ticks', 0)});"
           f" carrier {carrier}, exact excluding carrier ticks {ex}%")


def check_pred_pooled(v, cs, floor):
    """The 11.2 floor on the raw share of every client's player ticks
    pooled, as blood-net.md 1 measured it (BB1: 95.70% of 12,000 player
    ticks, 4 players x 3,000); each client's own share is a note beside it
    (check_pred)."""
    exact = sum((c.get("stats") or {}).get("pred_exact", 0) for c in cs)
    ticks = sum((c.get("stats") or {}).get("pred_ticks", 0) for c in cs)
    share = pct(exact, ticks)
    v.check(f"prediction exact pooled over {len(cs)} client(s) >= {floor}%", share is not None and share >= floor,
            f"{share}% ({exact}/{ticks})")


def check_server(v, s, rc, clients):
    v.check("server exit", rc == 0, f"rc={rc}")
    v.check("server no fatal", not s["fatal"], "; ".join(s["fatal"])[:200])
    v.check("server end line", s["end"] is not None, s["end"])
    missing = [k for k in clients if k not in s["clients"]]
    v.check("server per-client lines", not missing, f"missing slots {missing}" if missing else f"{len(s['clients'])}")


SND_LOOPS = 2 | 8          # ENG_SND_LOOP | ENG_SND_LOOPALL (include/b64/snd.h)
SND_FAIL = ("seq_repeat", "unsent", "echo", "replay", "other_path", "loop_stacked", "stop_reordered")
SND_CTL_KINDS = ("stop", "end-loop", "stop-all")
# Predicted own starts the server never made (sound_starts' mispredicted), Main 2026-12-05. Measured on the
# 20 exact-* results of evidence/net/NetMaster suite-base (7851dbc) and suite-head (ddf9b07), 72 client runs of
# 36-76 predicted starts each: 0 in 69 runs, 1 of 57 twice (cpbb03-dm4), 3 of 76 once (bb1-dm4 client 3).
# Pooled per case over every client's predicted starts (as the prediction floors are judged): at most 30 per
# 1,000 (measured worst pooled 3 of 229 = 13.1, x2 = 26, rounded up). Per client: at most 4 per case
# (measured worst 3), so one client going bad still fails.
MISPREDICT_POOLED_MAX_PER_1000 = 30
MISPREDICT_CLIENT_MAX = 4


def per_1000(n, of):
    return round(1000.0 * n / of, 1) if of else 0.0


def hexnum(v):
    return int(str(v), 16)


def sound_starts(server_lines, cid, client_lines):
    """One client's sound starts (B64_QW_SNDLOG's qw-snd lines) against the
    server's starts for it (qws-snd, qws-sndctl), per class. A duplicate is
    a start the client makes more than once for one server start:
    seq_repeat (a transient event started twice), unsent (a server-path
    start the server never sent this client), echo (a predicted own sound
    the server also sent, 4.6: a start sent to this client near a predicted
    start of the same effect, unless the server made that start with
    another client as its origin, i.e. another player's own sound), replay
    (a sound from a replayed usercmd,
    6.4), other_path (any other start the client makes itself),
    loop_stacked (a looped start while that owner's loop of that effect
    still plays: a restart without a stop). Also failed: stop_reordered (a
    start the client made before a stop or end of loop of the same frame
    that the server made before the start: the start is cut, or loops on).
    Not duplicates: loops_kept (a server restart of a loop this client
    still plays; the voice is kept), server_loop_restarts (the server's
    looped starts of an owner and effect with no stop sent in between: its
    voice model lost the loop) and mispredicted (a predicted own start the
    server never made: heard once, from a prediction that differed from
    the server, 6.4)."""
    every = [kv(line) for _, line in server_lines if line.startswith(("qws-snd:", "qws-sndctl:"))]
    srv = [d for d in every if d.get("client") == cid]
    # starts another client predicted (the server skipped it as their origin): sent to this client as theirs
    foreign = {(d["tick"], d["sfx"], d["owner"]) for d in every
               if d.get("sent") == "origin" and d.get("client") != cid}
    sent = {d["seq"]: d for d in srv if "sfx" in d and d.get("sent") == "yes"}
    near = {"origin": {}, "yes": {}}
    for d in srv:
        if d.get("sent") == "origin" or (d.get("sent") == "yes" and (d["tick"], d["sfx"], d["owner"]) not in foreign):
            near[d["sent"]].setdefault(d["sfx"], []).append(d["tick"])
    out = {"server_starts": len(sent), "client_starts": 0, "loops_kept": 0, "server_loop_restarts": 0,
           "predicted": 0, "mispredicted": 0}
    out.update({k: 0 for k in SND_FAIL})
    looped = set()
    order = {}
    for i, d in enumerate(srv):
        if "op" in d:
            order[("ctl", d["seq"])] = i
            looped = set() if d["op"] == 3 else {x for x in looped if x[0] != d["owner"]}   # 3: STOP_ALL
        elif d.get("sent") == "yes":
            order[("snd", d["seq"])] = i
            if hexnum(d["flags"]) & SND_LOOPS and hexnum(d["owner"]):
                key = (d["owner"], d["sfx"])
                out["server_loop_restarts"] += key in looped
                looped.add(key)

    def close(kind, sfx, tick):
        return any(abs(t - tick) <= 4 for t in near[kind].get(sfx, ()))
    seen = set()
    frame = (None, [])          # the frame tick and its server-path starts so far: (owner, seq)
    for _, line in client_lines:
        if not line.startswith("qw-snd:"):
            continue
        d = kv(line)
        if d.get("tick") != frame[0]:
            frame = (d.get("tick"), [])
        if d.get("path") == "reliable" and d.get("kind") in SND_CTL_KINDS:
            at = order.get(("ctl", d["seq"]))
            out["stop_reordered"] += sum(1 for owner, seq in frame[1] if at is not None and order.get(("snd", seq), -1) > at
                                         and (d["kind"] == "stop-all" or owner == d["owner"]))
            continue
        if d.get("kind") == "loop-kept":
            out["loops_kept"] += 1
            continue
        if d.get("kind") != "play":
            continue
        out["client_starts"] += 1
        path = d.get("path")
        if path == "server":
            if d["seq"] in seen:
                out["seq_repeat"] += 1
            elif d["seq"] not in sent:
                out["unsent"] += 1
            seen.add(d["seq"])
            frame[1].append((d["owner"], d["seq"]))
        elif path == "predict":
            own = close("origin", d["sfx"], d["tick"])
            out["predicted"] += 1
            out["echo"] += close("yes", d["sfx"], d["tick"]) and not own
            out["mispredicted"] += not own
        elif path == "replay":
            out["replay"] += 1
        else:
            out["other_path"] += 1
        if hexnum(d["flags"]) & SND_LOOPS and hexnum(d["owner"]) and d.get("looping", 0) > 0:
            out["loop_stacked"] += 1
    return out


def check_sounds(v, k, server_lines, cid, client_lines):
    """No duplicate sound start (sound_starts) for client k; the log must
    show the server's starts for it (B64_QW_SNDLOG on both sides)."""
    s = sound_starts(server_lines, cid, client_lines)
    dups = {c: s[c] for c in SND_FAIL if s[c]}
    lost = [line for _, line in list(server_lines) + list(client_lines) if line.startswith("log: ") and "dropped" in line]
    v.check(f"client {k} sound log", s["server_starts"] > 0 and s["client_starts"] > 0,
            f"server {s['server_starts']} client {s['client_starts']} starts")
    v.check(f"client {k} sound log complete", not lost, "; ".join(lost)[:200] or "no log lines dropped")
    v.check(f"client {k} duplicate sound starts 0", not dups,
            " ".join(f"{c}={n}" for c, n in dups.items()) or
            f"of {s['client_starts']}; loops kept {s['loops_kept']}, server loop restarts {s['server_loop_restarts']}")
    s["mispredicted_per_1000"] = per_1000(s["mispredicted"], s["predicted"])
    v.check(f"client {k} mispredicted own sounds <= {MISPREDICT_CLIENT_MAX}", s["mispredicted"] <= MISPREDICT_CLIENT_MAX,
            f"{s['mispredicted']} of {s['predicted']} predicted ({s['mispredicted_per_1000']} per 1,000)")
    return s


def check_mispredicted_pooled(v, sounds):
    """Mispredicted own sounds over every client's predicted starts (sounds:
    check_sounds' results) at most MISPREDICT_POOLED_MAX_PER_1000."""
    n = sum(s["mispredicted"] for s in sounds)
    of = sum(s["predicted"] for s in sounds)
    v.check(f"mispredicted own sounds pooled over {len(sounds)} client(s) <= {MISPREDICT_POOLED_MAX_PER_1000} per 1,000",
            n * 1000 <= MISPREDICT_POOLED_MAX_PER_1000 * of, f"{n} of {of} ({per_1000(n, of)} per 1,000)")
    return per_1000(n, of)


SND_3D = 1          # include/b64/snd.h ENG_SND_3D
GAIN_TOLERANCE = 0.15


def gain_starts(lines):
    """The 3D sound starts of a B64_SND_GAINLOG log (engine/snd/snd.c
    snd-gain lines): each one's louder channel gain and listener count."""
    out = []
    for line in lines:
        if not line.startswith("snd-gain:"):
            continue
        d = dict(w.split("=", 1) for w in line.split()[1:] if "=" in w)
        if int(d["flags"], 16) & SND_3D:
            out.append({"sfx": int(d["sfx"]), "gain": max(int(d["gl"]), int(d["gr"])), "listeners": int(d["lis"])})
    return out


def check_gains(v, k, local, online):
    """Client k's 3D sound starts online against the same route played
    locally (gain_starts of each): every online start has a listener, and
    the median and mean of the starts' gains are within GAIN_TOLERANCE of
    local play's (the sounds differ a little: same input, server timing).
    Online 3D sounds taken from the map origin (no listener: 2026-12-04,
    about 12 times quieter) fail both."""
    def stats(starts):
        g = sorted(s["gain"] for s in starts)
        return {"starts": len(g), "median": g[len(g) // 2] if g else 0, "mean": sum(g) / len(g) if g else 0.0}
    lo, on = stats(local), stats(online)
    deaf = sum(1 for s in online if s["listeners"] < 1)
    v.check(f"client {k} 3D sound starts logged", lo["starts"] > 0 and on["starts"] > 0,
            f"local {lo['starts']} online {on['starts']}")
    v.check(f"client {k} 3D sound starts with a listener", on["starts"] > 0 and not deaf,
            f"{on['starts'] - deaf} of {on['starts']}")
    for what in ("median", "mean"):
        ratio = on[what] / lo[what] if lo[what] else 0.0
        v.check(f"client {k} 3D sound gain {what} online/local within {GAIN_TOLERANCE:.0%}",
                abs(ratio - 1.0) <= GAIN_TOLERANCE, f"{on[what]:.0f} / {lo[what]:.0f} = {ratio:.3f}")
    return {"local": lo, "online": on, "online_without_listener": deaf}


def angle_windows(c):
    """Each qw-angle line with the log's signs, if any, of a death or a
    respawn of the client's own player in its window (the log since the
    previous qw-angle line). They annotate a mismatch; the check excludes
    only lines with alive=0 (the game's word). Signs: a qw-pred sector jump
    (sect=1: the respawn, or a body moved by the server), a non-substituted
    frame other than the qw-angle frame itself inexact first in the angle
    word (the angle drifted without a substitution: dead), an obituary of
    the own player (a priority-0 message naming it last, or "You killed
    yourself!" to it). The angle word: the one substituted frames differ in
    first, the most common. Also each line's run start: the first
    substituted frame logged since the last non-substituted one (else the
    tick after that one, else the line's own tick)."""
    words = [d.get("word") for kind, d in c["seq"] if kind == "pred" and d.get("subst") == 1 and d.get("err") == 0]
    aw = max(set(words), key=words.count) if words else None
    slot = (c["end"] or {}).get("slot")
    own = f"player {slot + 1}" if isinstance(slot, int) else None
    out, window, plain, run, before = [], [], None, None, (None, None)
    for kind, d in c["seq"]:
        tick = d.get("tick") if kind != "obit" else None
        if kind != "angle":
            window.append((kind, d))
            if kind == "pred" and isinstance(tick, int):
                if d.get("subst") == 1:
                    run = tick if run is None else run
                else:
                    before, plain, run = (plain, run), tick, None
            continue
        why = []
        for wk, wd in window:
            if wk == "pred":
                if wd.get("sect") == 1:
                    why.append(f"sect-jump@{wd.get('tick')}")
                elif (aw is not None and wd.get("subst") == 0 and wd.get("word") == aw and wd.get("tick") != d.get("tick")):
                    why.append(f"angle-miss@{wd.get('tick')}")
            elif wk == "obit" and own:
                m = re.search(r'"(.*)"', wd)
                text = m.group(1) if m else ""
                to = re.search(r"\bto=(\d+)", wd)
                names = re.findall(r"player \d+", text)
                if (names and names[-1] == own) or (text == "You killed yourself!" and to and int(to.group(1)) == slot):
                    why.append("death")
        if plain == tick:   # the qw-angle frame's own qw-pred line: the run is the one before it
            plain, run = before
        start = run if run is not None else plain + 1 if plain is not None and plain < tick else tick
        out.append((d, sorted(set(why), key=why.index), start))
        window, plain, run = [], tick, None
    return out


def dead_in(alive, a, b):
    """The first tick in a..b at which the server's `qw-server: alive`
    transitions [(tick, alive)] have the player not alive, or None."""
    now = None
    for t, x in sorted(alive or []):
        if t <= a:
            now = x
        elif t <= b and x == 0:
            return t if now != 0 else a
        else:
            break
    return a if now == 0 else None


def angle_check(v, k, c, alive=None):
    """Every qw-angle line of an alive run equal modulo 2^27. Not alive: the
    line says alive=0 (the client's word: own player not alive at U or at a
    substituted frame of the run) or the server's `qw-server: alive`
    transitions for this client (`alive`, [(tick, 0|1)]; the ground truth,
    which the client learns a round trip late when the frame carrying it is
    lost) have it not alive somewhere from the run's start to U, blood-net.md
    6. Those are counted and listed; a mismatch lists the log's death/respawn
    signs (angle_windows) beside it, never excusing it."""
    def equal(d):
        s, p = d.get("server"), d.get("predicted")
        return isinstance(s, int) and isinstance(p, int) and (s - p) % (1 << 27) == 0

    def signs(why):
        return f" [{','.join(why[:3])}]" if why else ""
    lines, judged, excl = angle_windows(c), [], []
    for d, why, start in lines:
        t = d.get("tick")
        srv = dead_in(alive, start, t) if isinstance(t, int) else None
        if d.get("alive", 1) == 0:
            excl.append((d, ["client-dead"] + why))
        elif srv is not None:
            excl.append((d, [f"server-dead@{srv}"] + why))
        else:
            judged.append((d, why))
    bad = [(d, why) for d, why in judged if not equal(d)]
    v.check(f"client {k} angle restorations seen", judged, f"{len(judged)} judged of {len(lines)} qw-angle lines")
    v.check(f"client {k} angle equal after substitution", not bad,
            f"{len(bad)} of {len(judged)}" + (": " + "; ".join(
                f"tick={d.get('tick')} server={d.get('server')} predicted={d.get('predicted')}{signs(why)}"
                for d, why in bad[:8]) if bad else ""))
    if excl:
        v.note(f"client {k} angle runs excluded (not alive)",
               f"{len(excl)} ({sum(not equal(d) for d, _ in excl)} unequal): " +
               "; ".join(f"tick={d.get('tick')}{'' if equal(d) else ' unequal'}{signs(why)}" for d, why in excl))


def first_hash_after(c, t):
    for h in c["hashes"]:
        if h[0] >= t:
            return h
    return None


def write_summary(path_base, doc):
    with open(path_base + ".json", "w") as f:
        json.dump(doc, f, indent=1, sort_keys=True, default=str)
    with open(path_base + ".txt", "w") as f:
        f.write(summary_text(doc))


def summary_text(doc):
    out = []
    for run in doc.get("runs", []):
        out.append(f"{run['test']}/{run['case']}: {'PASS' if run['ok'] else 'FAIL'}  ({run.get('wall_s', 0):.0f} s, "
                   f"evidence {run.get('dir')})")
        out += run.get("verdict_lines", [])
        for k, m in sorted(run.get("metrics", {}).items()):
            keys = ("hash_checks", "hash_mismatches", "pred_exact_pct", "pred_carrier", "pred_exact_ex_carrier_pct",
                    "server_bytes_down_mean", "server_bytes_down_p95",
                    "server_bytes_down_max", "server_frames_cut", "server_deferred", "server_subst", "server_late",
                    "server_recovered", "server_dropped", "client_pred_err_p50", "client_pred_err_p95",
                    "client_pred_err_max", "client_wide_ticks",
                    "client_pred_snaps", "client_replays", "client_slack_min", "client_slack_max",
                    "client_render_delay_q16", "client_events_stale", "server_reliable_peak", "client_join_bytes",
                    "client_join_resent", "client_join_us", "server_join_bytes", "server_join_fragments",
                    "server_join_us", "server_us_vis", "server_us_track", "server_us_enc", "server_us_vis_avg",
                    "server_us_track_avg", "server_us_enc_avg",
                    "client_us_receive", "client_us_apply", "client_us_reconcile", "client_us_interp", "client_row_peak")
            out.append(f"    client {k}: " + " ".join(f"{x}={m[x]}" for x in keys if x in m))
    total = doc.get("runs", [])
    out.append(f"net-qw: {sum(1 for r in total if r['ok'])} of {len(total)} runs passed")
    return "\n".join(out) + "\n"


def results_table(runs):
    """One markdown row per run (result.json documents): verdict, the
    failed checks, the key metrics over its clients, evidence."""
    rows = ["| test/case | verdict | prediction exact % pooled; raw / ex-carrier (min over clients) | hash checks / mismatches "
            "| server subst / late / recovered / dropped | usercmds late % / lost % (max over clients) | other | evidence |",
            "|---|---|---|---|---|---|---|---|"]
    for run in sorted(runs, key=lambda r: (r["test"], r["case"])):
        ms = run.get("metrics", {}).values()
        raw = [m["pred_exact_pct"] for m in ms if m.get("pred_exact_pct") is not None]
        ex = [m["pred_exact_ex_carrier_pct"] for m in ms if m.get("pred_exact_ex_carrier_pct") is not None]
        pooled = pct(sum(m.get("client_pred_exact") or 0 for m in ms), sum(m.get("client_pred_ticks") or 0 for m in ms))
        pred = f"{pooled}; {min(raw)} / {min(ex) if ex else '-'}" if raw else "-"
        hashes = f"{sum(m.get('hash_checks', 0) for m in ms)} / {sum(m.get('hash_mismatches', 0) for m in ms)}"
        cmds = " / ".join(str(sum(m.get(f"server_{k}", 0) or 0 for m in ms))
                          for k in ("subst", "late", "recovered", "dropped"))
        usercmds = "-"
        log = os.path.join(run.get("dir", ""), "server.log")
        if os.path.exists(log):
            s = parse_server([(0.0, x.rstrip("\n")) for x in open(log, errors="replace")])
            shares = [subst_share(s, c) for c in s["clients"]]
            shares = [x for x in shares if x and x[0] is not None and x[1] is not None]
            if shares:
                usercmds = (f"{max(x[1] for x in shares)} / {max(lost_share(x) for x in shares)}"
                            + ("" if all("whole run" not in x[4] for x in shares) else " (whole run)"))
        failed = [f"{i['check']}: {i['detail'][:90]}" for i in run.get("checks", []) if i["ok"] is False]
        other = "; ".join(failed[:3]) + (f" (+{len(failed) - 3} more)" if len(failed) > 3 else "")
        verdict = "PASS" if run["ok"] else "FAIL"
        if run.get("shortened"):
            verdict += f" (shortened to {run['shortened']} ticks)"
        rows.append(f"| {run['test']}/{run['case']} | {verdict} | {pred} | {hashes} | {cmds} | {usercmds} | {other} "
                    f"| {run.get('dir')} |")
    return "\n".join(rows) + "\n"


# ---- self-test: the parsing and checks on synthetic logs, processes on dummy commands ----------------------

def selftest(say=print):
    fails = []

    def ok(what, cond, detail=""):
        detail = str(detail)
        say(f"net-qw selftest: {what}: {'ok' if cond else 'FAIL'} {detail if not cond else detail[:80].split(chr(10))[0]}")
        if not cond:
            fails.append(what)

    client_log = [(0.1, "net: udp server 127.0.0.1:1"), (0.2, "qw-client: state=LOADING_MAP tick=0"),
                  (0.5, "qw-client: state=JOINING tick=0"), (0.6, "qw-join: bytes=3412 fragments=3 resent=0 us=81234"),
                  (0.7, "qw-client: state=PLAYING tick=0")]
    for i in range(1, 11):
        client_log.append((0.7 + i, f"qw-hash: frame={30 * i} tick={30 * i} ok=1"))
    client_log += [(5.0, "qw-pred: tick=140 exact=0 err=12 subst=0"), (6.0, "qw-pred: tick=170 exact=0 err=3 subst=1"),
                   (6.5, "qw-angle: tick=181 server=123456 predicted=123456"),
                   (6.6, "qw-angle: tick=301 server=134217727 predicted=-1"),
                   (12.0, "qw-client: end slot=0 state=PLAYING drop_reason="),
                   (12.0, "qw-client-stats: frames_applied=300 frames_late=0 frames_lost=1 bytes_down=150000 "
                          "bytes_up=30000 bytes_down_max=700 hash_checks=10 hash_mismatches=0 refreshes=0 pred_ticks=300 "
                          "pred_exact=290 pred_substituted=2 pred_snaps=0 replays=3 pred_err_p50=0 pred_err_p95=4 "
                          "pred_err_max=12 events=40 events_stale=0 reliable_applied=5 reliable_peak=120 slack_min=1 "
                          "slack_max=3 render_delay_q16=65536 join_bytes=3412 join_resent=0 join_us=81234 us_receive=90 "
                          "us_apply=80 us_reconcile=70 us_interp=10 row_peak=150000 row_engine=100000 row_game=50000")]
    c = parse_client(client_log)
    ok("client states", [s[1] for s in c["states"]] == ["LOADING_MAP", "JOINING", "PLAYING"])
    ok("client hashes", len(c["hashes"]) == 10 and all(h[3] == 1 for h in c["hashes"]))
    ok("client stats", c["stats"]["pred_exact"] == 290 and c["stats"]["row_peak"] == 150000)
    ok("client end", c["end"]["slot"] == 0 and c["end"]["drop_reason"] == "")
    m = client_metrics(c, {"bytes_down_mean": 500, "deferred": [0, 0, 1, 2, 0, 0, 0]})
    ok("metrics", m["pred_exact_pct"] == 96.667 and m["server_deferred"] == [0, 0, 1, 2, 0, 0, 0]
       and m["bytes_up_per_tick"] == 99.3, json.dumps(m)[:120])
    v = Verdict()
    check_client_clean(v, 0, c, 0)
    check_pred(v, 0, c)
    check_pred_pooled(v, [c], 95.70)
    ok("clean client passes", v.ok, "\n".join(v.lines()))
    v = Verdict()
    check_pred_pooled(v, [c], 97.0)
    ok("prediction floor fails below", not v.ok)
    low = {"stats": {"pred_exact": 2859, "pred_ticks": 2998}}
    high = {"stats": {"pred_exact": 2990, "pred_ticks": 2998}}
    v = Verdict()
    check_pred_pooled(v, [low, high], 95.70)
    ok("floor pooled: one client under it, the pool over it, passes", v.ok, "\n".join(v.lines()))
    v = Verdict()
    check_pred_pooled(v, [low, low], 95.70)
    ok("floor pooled: the pool under it fails", not v.ok)
    v = Verdict()
    angle_check(v, 0, c)
    ok("angle mod 2^27 equal", v.ok, "\n".join(v.lines()))
    bad = parse_client(client_log[:-2] + [(7.0, "qw-hash: frame=330 tick=330 ok=0"),
                                          (8.0, "qw-client: state=DROPPED tick=400"),
                                          (9.0, "qw-client: end slot=0 state=DROPPED drop_reason=server not responding")])
    v = Verdict()
    check_client_clean(v, 0, bad, 0)
    ok("mismatch, drop and missing stats fail", not v.ok and sum(1 for i in v.items if i["ok"] is False) == 3,
       "\n".join(v.lines()))
    ok("drop reason with spaces", bad["end"]["drop_reason"] == "server not responding")
    # net-custom n64: a lone "server shut down" drop is the session's end only with the server's end
    shut = client_log[:-2] + [(8.0, "qw-client: state=DROPPED tick=400"),
                              (9.0, "qw-client: end slot=0 state=DROPPED drop_reason=server shut down"),
                              client_log[-1]]
    for what, log, ended, want in (("still PLAYING, server ended", client_log, True, True),
                                   ("server shut down, server ended", shut, True, True),
                                   ("server shut down, no server end", shut, False, False),
                                   ("server not responding, server ended", client_log[:-2] +
                                    [(8.0, "qw-client: state=DROPPED tick=400"),
                                     (9.0, "qw-client: end slot=0 state=DROPPED drop_reason=server not responding"),
                                     client_log[-1]], True, False),
                                   ("two drops, server ended", shut[:-2] + [(8.5, "qw-client: state=PLAYING tick=500"),
                                                                            (8.6, "qw-client: state=DROPPED tick=600")]
                                    + shut[-2:], True, False)):
        v = Verdict()
        check_client_clean(v, 0, parse_client(log), 0, server_ended=ended)
        ok(f"server_ended: {what} {'passes' if want else 'fails'}", v.ok == want, "\n".join(v.lines()))
    v = Verdict()
    check_client_clean(v, 0, parse_client(shut), 0)
    ok("server shut down without server_ended fails (every other test)", not v.ok)
    angle_bad = parse_client([(1.0, "qw-angle: tick=5 server=100 predicted=99")])
    v = Verdict()
    angle_check(v, 0, angle_bad)
    ok("angle difference fails", not v.ok)
    v = Verdict()
    angle_check(v, 0, parse_client([(1.0, "qw-angle: tick=5 server=100 predicted=100 alive=1"),
                                    (2.0, "qw-angle: tick=9 server=100 predicted=99 alive=0")]))
    ok("angle alive=0 excluded, listed", v.ok and any(i["ok"] is None and "1 (1 unequal)" in i["detail"] for i in v.items),
       "\n".join(v.lines()))
    dead = [(1.0, "qw-pred: tick=4 exact=0 err=0 subst=1 word=19 dz=0 sect=0 buttons=20 carrier=0"),
            (1.5, 'msg: pal=0 priority=0 "player 2 killed player 1"'),
            (2.0, "qw-angle: tick=5 server=100 predicted=99 alive=1"),
            (3.0, "qw-client: end slot=0 state=PLAYING drop_reason=none")]
    v = Verdict()
    angle_check(v, 0, parse_client(dead))
    ok("angle alive=1 mismatch fails even with a death sign", not v.ok and "[death]" in "\n".join(v.lines()),
       "\n".join(v.lines()))
    run = [(1.0, "qw-pred: tick=10 exact=0 err=0 subst=0 word=0 dz=0 sect=0 buttons=20 carrier=0"),
           (1.1, "qw-pred: tick=14 exact=0 err=0 subst=1 word=19 dz=0 sect=0 buttons=20 carrier=0"),
           (1.2, "qw-angle: tick=20 server=100 predicted=99 alive=1")]
    srv = parse_server([(0.0, "qw-server: alive client=0 tick=1 alive=1"), (0.1, "qw-server: alive client=0 tick=16 alive=0"),
                        (0.2, "qw-server: alive client=0 tick=22 alive=1")])["alive"][0]
    v = Verdict()
    angle_check(v, 0, parse_client(run + [(1.9, "qw-pred: tick=23 exact=0 err=0 subst=0 word=0 dz=0 sect=0 buttons=20 carrier=0"),
                                          (2.0, "qw-angle: tick=25 server=5 predicted=5 alive=1")]), srv)
    ok("angle: server dead in the run excludes", v.ok and "server-dead@16" in "\n".join(v.lines()), "\n".join(v.lines()))
    v = Verdict()
    angle_check(v, 0, parse_client(run), [(1, 1), (12, 0), (13, 1), (60, 0)])
    ok("angle: server dead only before the run or after U still judges", not v.ok, "\n".join(v.lines()))
    ok("dead_in", dead_in([(1, 1), (16, 0), (40, 1)], 14, 20) == 16 and dead_in([(1, 1), (16, 0), (40, 1)], 20, 30) == 20
       and dead_in([(1, 1), (16, 0), (40, 1)], 41, 50) is None and dead_in(None, 1, 5) is None)
    v = Verdict()
    angle_check(v, 0, parse_client([]))
    ok("no angle lines fails (inconclusive)", not v.ok)
    ok("empty verdict is not a pass", not Verdict().ok)

    server_log = [(0.0, "qw-server: start map=bb1 slots=4 port=27500 frame_bytes=1200"),
                  (1.0, "qw-server: join client=0 slot=0 base_crc=1a2b3c4d bytes=3412 fragments=3 resent=0 us=900 tick=0"),
                  (1.1, "qw-server: ready client=0 tick=3"),
                  (2.0, "qw-server: hash client=0 frame=30 tick=30 hash=0123456789abcdef"),
                  (3.0, "qw-server: tick=300 tick_us_avg=1500 tick_us_max=4000"),
                  (4.0, "qw-server: mapchange map=e1m2 reason=EXIT tick=600"),
                  (4.5, "qw-server: timeout client=1"), (4.6, "qw-server: drop client=1 reason=timed out"),
                  (5.0, "qw-server: bye client=0"), (6.0, "qw-server: end ticks=700"),
                  (6.0, "qw-server-client: client=0 frames=700 bytes_down_mean=480 bytes_down_p95=900 bytes_down_max=1190 "
                        "frames_cut=2 deferred=0,0,3,5,7,0,1 cmds=700 subst=4 late=1 dropped=0 events_stale=0 "
                        "reliable_peak=200 hashes=23 us_vis=50 us_track=40 us_enc=30"),
                  (6.0, "qw-server-cost: client=0 us_vis_avg=12 us_track_avg=9 us_enc_avg=7 join_bytes=3412 "
                        "join_fragments=3 join_us=900")]
    s = parse_server(server_log)
    ok("server start", s["start"]["slots"] == 4 and s["start"]["frame_bytes"] == 1200)
    ok("server join", s["joins"][0][1]["bytes"] == 3412 and s["joins"][0][1]["base_crc"] == 0x1a2b3c4d)
    ok("server events", len(s["mapchanges"]) == 1 and s["mapchanges"][0][1]["map"] == "e1m2"
       and len(s["timeouts"]) == 1 and s["drops"][0][1]["client"] == 1 and s["ticks"][0][1]["tick_us_max"] == 4000)
    ok("server client line", s["clients"][0]["deferred"] == [0, 0, 3, 5, 7, 0, 1] and s["clients"][0]["us_enc"] == 30)
    m = client_metrics(parse_client([]), s["clients"][0], s["costs"][0])
    ok("server cost line", m["server_us_vis_avg"] == 12 and m["server_join_fragments"] == 3 and m["server_us_enc"] == 30)
    ok("server hash hex", s["hashes"][0][1]["hash"] == 0x0123456789abcdef)
    bl = parse_server([(1.0, f"qw-server: backlog client=0 tick={t} cut={c} items={n} age=0,0,{n},1,0,0,0")
                       for t, c, n in ((100, 1, 5), (101, 1, 9), (102, 0, 4), (103, 0, 0), (200, 1, 3),
                                       (205, 0, 2), (209, 0, 0))])["backlog"][0]
    ok("storm drain", storm_drain(bl) == (200, 209) and storm_drain(bl[:6]) == (200, None)
       and storm_drain(bl[2:4]) is None, f"{storm_drain(bl)} {storm_drain(bl[:6])}")
    sv = parse_server([(0.0, "qw-server: ready client=1 tick=10")]
                      + [(1.0, f"qw-server: cmds client=1 tick={t} cmds={c} subst={s} late={l} recovered={g} dropped=0")
                         for t, c, s, l, g in ((300, 200, 90, 80, 1), (600, 490, 100, 85, 2),
                                               (900, 785, 105, 87, 5))]
                      + [(2.0, "qw-server-client: client=1 frames=900 cmds=785 subst=105 late=87 recovered=5 "
                               "dropped=0")])
    ok("usercmd shares after convergence", subst_share(sv, 1) == (1.667, 0.667, 1.0, 300, "ticks 600-900")
       and lost_share(subst_share(sv, 1)) == 0.0, subst_share(sv, 1))
    del sv["cmds"][1]
    ok("usercmd shares, whole run", subst_share(sv, 1)[:4] == (11.798, 9.775, 0.562, 890)
       and lost_share(subst_share(sv, 1)) == 1.461, subst_share(sv, 1))
    v = Verdict()
    check_server(v, s, 0, [0])
    ok("server checks", v.ok, "\n".join(v.lines()))
    relay = parse_relay([(1.0, "12:00:00 relay: summary client=0 dir=up in=10 sent=9 lost=1 bursts=0 dup=0 reordered=0 "
                               "cut=0 burst_len_min=0 burst_len_max=0 delay_ms_min=50.0 delay_ms_avg=51.0 delay_ms_max=70.0")])
    ok("relay summary", relay[(0, "up")]["lost"] == 1 and relay[(0, "up")]["delay_ms_avg"] == 51.0)

    # processes: timestamps, waiting for a line, SIGSTOP / SIGCONT, exit codes, kill
    srv_snd = [(0.0, "qws-snd: tick=10 client=0 sfx=35 owner=121 flags=c seq=1 sent=yes again=0"),
               (0.1, "qws-snd: tick=10 client=1 sfx=35 owner=121 flags=c seq=1 sent=yes again=0"),
               (0.2, "qws-snd: tick=11 client=0 sfx=35 owner=121 flags=c seq=2 sent=yes again=0"),
               (0.3, "qws-snd: tick=20 client=0 sfx=700 owner=6 flags=3 seq=0 sent=origin again=0"),
               (0.4, "qws-snd: tick=31 client=0 sfx=600 owner=9 flags=1 seq=3 sent=yes again=0"),
               (0.5, "qws-sndctl: tick=40 client=0 op=1 owner=121 seq=1"),
               (0.6, "qws-snd: tick=41 client=0 sfx=35 owner=121 flags=c seq=4 sent=yes again=0")]
    cl_snd = [(1.0, "qw-snd: tick=10 path=server kind=play sfx=35 owner=121 flags=c seq=1 again=0"),
              (1.1, "qw-snd: tick=11 path=server kind=loop-kept sfx=35 owner=121 flags=c seq=2 again=1 looping=1"),
              (1.2, "qw-snd: tick=20 path=predict kind=play sfx=700 owner=1 flags=3 seq=0 again=0"),
              (1.3, "qw-snd: tick=31 path=server kind=play sfx=600 owner=9 flags=1 seq=3 again=0"),
              (1.4, "qw-snd: tick=40 path=reliable kind=stop sfx=0 owner=121 flags=0 seq=1 again=0"),
              (1.5, "qw-snd: tick=41 path=server kind=play sfx=35 owner=121 flags=c seq=4 again=0")]
    v = Verdict()
    s = check_sounds(v, 0, srv_snd, 0, cl_snd)
    ok("sounds: clean log passes, a kept loop and a server restart counted", v.ok and s["loops_kept"] == 1
       and s["server_loop_restarts"] == 1 and s["server_starts"] == 4 and s["client_starts"] == 4, f"{s}")
    bad_snd = cl_snd + [(2.0, "qw-snd: tick=10 path=server kind=play sfx=35 owner=121 flags=c seq=1 again=1 looping=1"),
                        (2.1, "qw-snd: tick=50 path=server kind=play sfx=2 owner=0 flags=0 seq=9 again=0"),
                        (2.2, "qw-snd: tick=51 path=replay kind=play sfx=700 owner=1 flags=3 seq=0 again=0"),
                        (2.3, "qw-snd: tick=30 path=predict kind=play sfx=600 owner=2 flags=1 seq=0 again=0"),
                        (2.4, "qw-snd: tick=52 path=other kind=play sfx=5 owner=0 flags=0 seq=0 again=0")]
    bad_snd += [(2.5, "qw-snd: tick=60 path=server kind=play sfx=8 owner=77 flags=1 seq=6 again=0"),
                (2.6, "qw-snd: tick=60 path=reliable kind=stop sfx=0 owner=77 flags=0 seq=5 again=0")]
    srv_bad = srv_snd + [(0.7, "qws-sndctl: tick=60 client=0 op=1 owner=77 seq=5"),
                         (0.8, "qws-snd: tick=60 client=0 sfx=8 owner=77 flags=1 seq=6 sent=yes again=0")]
    v = Verdict()
    s = check_sounds(v, 0, srv_bad, 0, bad_snd)
    ok("sounds: every duplicate class counted once and fails", not v.ok and all(s[c] == 1 for c in SND_FAIL), f"{s}")
    v = Verdict()
    s = check_sounds(v, 0, srv_bad, 0, cl_snd + [(2.6, "qw-snd: tick=60 path=reliable kind=stop sfx=0 owner=77 flags=0 seq=5 "
                                                        "again=0"),
                                                 (2.7, "qw-snd: tick=60 path=server kind=play sfx=8 owner=77 flags=1 seq=6 "
                                                       "again=0")])
    ok("sounds: a stop before the start, as the server made them, passes", v.ok, f"{s}")
    # another player's own sound (client 1 its origin) sent to client 0 beside a start client 0 predicted that
    # the server never made (bb1-dm4 client 3, tick 1183, 2026-12-05): no echo, one misprediction
    srv_other = srv_snd + [(0.9, "qws-snd: tick=80 client=0 sfx=700 owner=2 flags=3 seq=7 sent=yes again=0"),
                           (1.0, "qws-snd: tick=80 client=1 sfx=700 owner=2 flags=3 seq=0 sent=origin again=0")]
    v = Verdict()
    s = check_sounds(v, 0, srv_other, 0, cl_snd + [(2.8, "qw-snd: tick=80 path=server kind=play sfx=700 owner=2 flags=3 "
                                                          "seq=7 again=0"),
                                                   (2.9, "qw-snd: tick=83 path=predict kind=play sfx=700 owner=4 flags=3 "
                                                         "seq=0 again=0")])
    ok("sounds: another player's own sound beside a misprediction passes", v.ok and s["echo"] == 0
       and s["mispredicted"] == 1, f"{s}")
    many = cl_snd + [(3.0 + i / 10, f"qw-snd: tick={100 + 10 * i} path=predict kind=play sfx=700 owner=4 flags=3 seq=0 "
                                    "again=0") for i in range(MISPREDICT_CLIENT_MAX + 1)]
    v = Verdict()
    s = check_sounds(v, 0, srv_snd, 0, many)
    ok("sounds: a client over the misprediction cap fails", not v.ok and s["mispredicted"] == MISPREDICT_CLIENT_MAX + 1,
       f"{s}")
    v = Verdict()
    check_mispredicted_pooled(v, [{"mispredicted": 3, "predicted": 100}])
    ok("sounds: pooled mispredictions at the bound pass", v.ok)
    v = Verdict()
    check_mispredicted_pooled(v, [{"mispredicted": 3, "predicted": 50}, {"mispredicted": 1, "predicted": 50}])
    ok("sounds: pooled mispredictions over the bound fail", not v.ok)
    v = Verdict()
    check_sounds(v, 1, srv_snd, 1, [])
    ok("sounds: no client sound lines fails", not v.ok)
    import sys
    import tempfile
    d = tempfile.mkdtemp(prefix="net-qw-selftest-")
    t0 = time.monotonic()
    py = sys.executable
    p = Proc("dummy", [py, "-u", "-c", "import time\nfor i in range(5):\n print(f'qw-hash: frame={i} tick={i*30} ok=1')"
                       "\n time.sleep(0.2)\nraise SystemExit(3)"], dict(os.environ), os.path.join(d, "dummy.log"), t0)
    hit = p.wait_line(r"qw-hash: .*tick=(\d+)", 5, pred=lambda m: int(m.group(1)) >= 60)
    ok("wait_line with predicate", hit is not None and hit[2].group(1) == "60" and 0.3 < hit[1] < 2.0,
       f"{hit[1]:.2f} s" if hit else "")
    rc = p.wait(10)
    ok("exit code", rc == 3, f"rc={rc}")
    ok("all lines", len(p.text()) == 5)
    ok("no line after end returns None", p.wait_line("never", 5) is None)
    p.stop()
    ok("stamped log", sum(1 for _ in open(os.path.join(d, "dummy.log.t"))) == 5)
    p = Proc("pause", [py, "-u", "-c", "import time\nwhile True:\n print('tick', flush=True)\n time.sleep(0.05)"],
             dict(os.environ), os.path.join(d, "pause.log"), t0)
    p.wait_line("tick", 5)
    p.send(signal.SIGSTOP)
    time.sleep(0.3)
    n = len(p.text())
    time.sleep(0.5)
    ok("SIGSTOP stops output", len(p.text()) == n, f"{n} lines")
    p.send(signal.SIGCONT)
    ok("SIGCONT resumes", p.wait_line("tick", 5, start=n) is not None)
    rc = p.stop()
    ok("stop gives the signal", rc == -signal.SIGTERM, f"rc={rc}")
    p = Proc("kill", [py, "-c", "import signal,time\nsignal.signal(signal.SIGTERM, signal.SIG_IGN)\ntime.sleep(60)"],
             dict(os.environ), os.path.join(d, "kill.log"), t0)
    time.sleep(0.3)
    rc = p.stop(timeout=0.5)
    ok("stop escalates to SIGKILL", rc == -signal.SIGKILL, f"rc={rc}")
    for f in os.listdir(d):
        os.unlink(os.path.join(d, f))
    os.rmdir(d)
    say("net-qw selftest:", "PASS" if not fails else "FAIL " + ", ".join(fails))
    return 1 if fails else 0
