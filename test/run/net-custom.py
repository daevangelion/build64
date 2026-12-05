#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""The host test of custom maps (docs/specs/net-custommaps.md 7 item 2): a
custom BloodBath map with its own ART (test/run/net_custom_fixture.py, made
in the run's directory from the player's data) served by `b64-server --map
--art`, played by

  pc           a PC-model client (b64-host --client over direct UDP: its
               transport downloads, checks, cooks for the PC and mounts);
  pc-cached    the same client again: map, art and cooked map from its cache;
  thin         the host thin client through tools/net/bridge.py --listen (the
               bridge downloads, cooks for the N64 with the fit proof, writes
               the slot with CMD M; the client checks and mounts it);
  thin-cached  the same bridge cache again: no download, no cook;
  big-n64      a map too large for a small slot (bbbig, B64_SLOT_BYTES): the
               bridge's cook refuses it, the thin client is refused with
               MAP TOO LARGE FOR N64, never a fatal error;
  big-pc       the same map played by the PC-model client;
  stock-name   b64-server --map of a map named like a stock one (bb1.map):
               the server refuses to start.
  n64          (item 3; named explicitly, needs --ares-binary and --pack)
               the cart on ares (test/scenes/net-qw-n64-bb1.route, shortened
               to --n64-ticks) joins the bbcustom server through
               tools/net/bridge.py --fifo: the bridge downloads, cooks for
               the cart's HELLO slot and writes it with CMD M into ares's
               SummerCart64 (tools/ares/sc64-slot.patch); the cart checks,
               mounts and plays it (the server's tick stretched for ares,
               58,000 us, as net-qw.py n64).

Each run's clients play net-qw-bb1-pads (--ticks, default 900) with every
world hash equal (net-qw.py's checks). Evidence: --evidence (default
$B64_WORK/evidence/net/NetCustom), result.json per run, summary.json.

    test/run/net-custom.py --build-dir B [--ticks N] [CASE...]

B: BUILD_DIR of `make B64_GAME=blood B64_PACK=... host server rom` (the
pack holds bb1). The cook runs under B64_COOK (default the cook's venv).
"""
import argparse
import importlib.util
import json
import os
import pathlib
import shutil
import subprocess
import sys
import time

ROOT = pathlib.Path(__file__).resolve().parents[2]
WORK = pathlib.Path(os.environ.get("B64_WORK", pathlib.Path.home() / "work/build64"))
sys.dont_write_bytecode = True
sys.path.insert(0, str(ROOT / "test/run"))
_spec = importlib.util.spec_from_file_location("net_qw", ROOT / "test/run/net-qw.py")
nq = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(nq)
lib = nq.lib
CASES = ("pc", "pc-cached", "thin", "thin-cached", "big-n64", "big-pc", "stock-name")
EXTRA = ("n64",)
# bbbig's slot image: 1,063,184 B, 410,624 B at 1/2, 244,128 B at 1/4 (bbcustom's 189,712 B): refused at every shift
BIG_SLOT = 200 * 1024


def lines(proc):
    return [line for _, line in proc.text()]


def has(proc, text):
    return any(text in line for line in lines(proc))


class Custom:
    def __init__(self, ns):
        self.ns = ns
        self.h = nq.Harness(argparse.Namespace(fake=False, build_dir=ns.build_dir, evidence=ns.evidence, ticks=0,
                                               case=None, tick_us=0, seed=1, drop_packs=False))
        self.dir = pathlib.Path(ns.evidence)
        self.fx = self.dir / "fixture"
        self.cache = {k: self.dir / f"cache-{k}" for k in ("server", "pc", "bridge")}
        self.host = str(pathlib.Path(ns.build_dir) / "host/b64-host")

    def setup(self):
        for d in self.cache.values():
            shutil.rmtree(d, ignore_errors=True)
            d.mkdir(parents=True)
        if not (self.fx / "bbbig.map").exists():
            subprocess.run(self.cook_cmd() + [str(ROOT / "test/run/net_custom_fixture.py"), str(self.fx), "--big", "40"],
                           check=True, cwd=ROOT)
        stock = self.fx / "stock"
        stock.mkdir(exist_ok=True)
        shutil.copy(self.fx / "bbcustom.map", stock / "bb1.map")

    def cook_cmd(self):
        return os.environ["B64_COOK"].split()

    def server(self, r, mapfile, art, ticks):
        os.environ["B64_MAP_CACHE"] = str(self.cache["server"])
        extra = ["--map", str(mapfile), "--cook-host", self.host] + (["--art", str(art)] if art else [])
        r.start_server(r.route("net-qw-server-bb1"), ticks + nq.MARGIN, 1, slots=4, extra=extra)

    def pc(self, case, mapfile, art):
        r = nq.Run(self.h, "custom", case)
        try:
            self.server(r, mapfile, art, self.ns.ticks)
            r.start_client(0, r.route("net-qw-bb1-pads", self.ns.ticks), env={"B64_MAP_CACHE": str(self.cache["pc"])},
                           extra=["--input-slot", "0"], direct=True)
            r.finish(r.wall(self.ns.ticks + nq.MARGIN))
        except (RuntimeError, subprocess.CalledProcessError, OSError) as error:
            return r.abort(str(error))
        r.common()
        c = r.clients[0]
        if case.endswith("cached"):
            r.v.check("client: map and art from the cache", has(c, "custom: map from the cache") and
                      has(c, "custom: art from the cache") and not has(c, "custom: downloading"), "")
            r.v.check("client: cooked map from the cache", has(c, "custom: cooked map from the cache"), "")
        else:
            # bbbig's map file is bbcustom's (only its ART differs): from the cache after pc
            r.v.check("client: map and art downloaded (or the same map cached), hashes checked",
                      (has(c, "custom: map downloaded") or has(c, "custom: map from the cache")) and
                      has(c, "custom: art downloaded"), "")
            r.v.check("client: cooked for the PC", has(c, "custom: cook "), "")
        r.v.check("client: overlay mounted", has(c, "overlay: mounted"), "")
        return r.record()

    def thin(self, case, mapfile, art, slot=None, expect_refusal=None):
        r = nq.Run(self.h, "custom", case)
        sock = r.dir / "sock"
        try:
            self.server(r, mapfile, art, self.ns.ticks)
            env = r.env()
            bridge = lib.Proc("bridge", [sys.executable, "-u", str(ROOT / "tools/net/bridge.py"), "--server",
                                         f"127.0.0.1:{r.port}", "--listen", str(sock), "--log", str(r.dir / "bridge.log"),
                                         "--cart", self.h.rom, "--host-bin", self.host, "--map-cache",
                                         str(self.cache["bridge"])], env, str(r.dir / "bridge.out"), r.t0)
            for _ in range(100):
                if sock.exists():
                    break
                time.sleep(0.1)
            e = r.env({"B64_NET_SOCKET": str(sock), **({"B64_SLOT_BYTES": str(slot)} if slot else {})})
            cmd = self.h.client_cmd + ["--cart", self.h.rom, "--route", r.route("net-qw-bb1-pads", self.ns.ticks),
                                       "--client", "--name", "T", "--input-slot", "0"]
            r.clients[0] = lib.Proc("client-0", cmd, e, str(r.dir / "client-0.log"), r.t0)
            if expect_refusal:
                end = time.monotonic() + 300
                while time.monotonic() < end and r.clients[0].wait(1.0) is None:
                    pass
                r.server.stop()
            r.finish(r.wall(self.ns.ticks + nq.MARGIN))
            bridge.stop()
        except (RuntimeError, subprocess.CalledProcessError, OSError) as error:
            return r.abort(str(error))
        blog = (r.dir / "bridge.log").read_text(errors="replace") if (r.dir / "bridge.log").exists() else ""
        c = r.clients[0]
        if expect_refusal:
            r.v.check("client 0 no fatal", not r.c[0]["fatal"], "; ".join(r.c[0]["fatal"])[:200])
            # a dropped client exits 1 (plat/host/main.c), with its end lines and no fatal error
            r.v.check("client 0 exit: dropped", r.rc[0] == 1 and r.c[0]["end"] is not None, f"rc={r.rc[0]}")
            r.v.check(f"bridge refused: {expect_refusal}", f"custom map refused: {expect_refusal}" in blog, "")
            r.v.check(f"client refused: {expect_refusal}",
                      has(c, f"qw-client: bridge refused the custom map: {expect_refusal}"), "")
            r.v.check("client never PLAYING", not lib.state_times(r.c[0], "PLAYING"), "")
            r.v.check("fit proof printed", "custom: fit shift=2" in blog, "")
            return r.record()
        r.common()
        if case.endswith("cached"):
            r.v.check("bridge: map and art from the cache", "custom map: map from the cache" in blog and
                      "custom map: art from the cache" in blog and "downloading" not in blog, "")
            r.v.check("bridge: cooked image from the cache", "cooked image from the cache" in blog, "")
        else:
            r.v.check("bridge: map and art downloaded, hashes checked",
                      "map downloaded" in blog and "art downloaded" in blog, "")
            r.v.check("bridge: cooked for the N64", "custom map: cook exit 0" in blog, "")
        r.v.check("bridge: slot written", "custom map: slot written" in blog, "")
        r.v.check("client: overlay mounted", has(c, "overlay: mounted"), "")
        return r.record()

    def stock_name(self):
        r = nq.Run(self.h, "custom", "stock-name")
        os.environ["B64_MAP_CACHE"] = str(self.cache["server"])
        out = r.dir / "server.log"
        with open(out, "w") as f:
            rc = subprocess.run(self.h.server_cmd + ["--cart", self.h.rom, "--route", r.route("net-qw-server-bb1"),
                                                     "--port", str(nq.free_port()), "--ticks", "10", "--map",
                                                     str(self.fx / "stock" / "bb1.map")], stdout=f,
                                stderr=subprocess.STDOUT, timeout=120).returncode
        text = out.read_text(errors="replace")
        r.v.check("server refuses to start", rc != 0 and "qw-server: start" not in text, f"rc={rc}")
        log = (self.cache["server"] / "cook.log").read_text(errors="replace")
        r.v.check("the readers name the reason", "is a stock map's" in log, "")
        r.server = None
        r.s, r.c, r.ids, r.clients = lib.parse_server([]), {}, {}, {}
        return r.record()

    def n64(self):
        ns = self.ns
        if not ns.ares_binary or not ns.pack or not ns.ares_build:
            raise SystemExit("net-custom: n64 needs --ares-binary, --pack and --ares-build")
        ticks, tick_us = ns.n64_ticks, 58000
        r = nq.Run(self.h, "custom", "n64")
        self.h.ns.tick_us = tick_us
        r.route("net-qw-n64-bb1", ticks)
        source = r.dir / "routes" / f"net-qw-n64-bb1-{ticks}.route"
        scene_build = pathlib.Path(ns.ares_build) / "scene-builds" / "net-qw-n64-bb1"
        rom = scene_build / "build64.z64"
        env = dict(os.environ, BUILD_DIR=str(pathlib.Path(ns.ares_build)), B64_GAME="blood", B64_PACK=ns.pack)
        try:
            # the cart's ROM first: the bridge cooks against its pack
            subprocess.run(["make", "-j4", "--no-print-directory", f"BUILD_DIR={scene_build}", f"SCENE={source}", "rom"],
                           env=env, cwd=ROOT, check=True, stdout=subprocess.DEVNULL)
            self.server(r, self.fx / "bbcustom.map", self.fx / "art", ticks)
            fin, fout = str(r.dir / "usb-in"), str(r.dir / "usb-out")
            bridge = lib.Proc("bridge", [sys.executable, "-u", str(ROOT / "tools/net/bridge.py"), "--server",
                                         f"127.0.0.1:{r.port}", "--fifo", fin, fout, "--log", str(r.dir / "bridge.log"),
                                         "--cart", str(rom), "--host-bin", self.host, "--map-cache",
                                         str(self.cache["bridge"])], r.env(), str(r.dir / "bridge.out"), r.t0)
            for _ in range(50):
                if os.path.exists(fout):
                    break
                time.sleep(0.1)
            ares_env = r.env({"ARES_SC64": "1", "ARES_SC64_USB_IN": fin, "ARES_SC64_USB_OUT": fout,
                              "ARES_BINARY": ns.ares_binary, "BUILD_DIR": env["BUILD_DIR"], "B64_GAME": "blood",
                              "B64_PACK": ns.pack, "ARES_TIMEOUT": str(int(ticks * tick_us / 1e6 * 3 + 600))})
            r.clients[0] = lib.Proc("ares", [str(ROOT / "test/run/scene.sh"), "--ares", str(source)], ares_env,
                                    str(r.dir / "ares.log"), r.t0, cwd=str(ROOT))
            r.finish(r.wall(ticks + nq.MARGIN) * 4 + 900)
            bridge.stop()
        except (RuntimeError, subprocess.CalledProcessError, OSError) as error:
            return r.abort(str(error))
        log = pathlib.Path(env["BUILD_DIR"]) / "scenes/ares/net-qw-n64-bb1/engine.log"
        text = log.read_text(errors="replace").splitlines() if log.exists() else []
        shutil.copy(log, r.dir / "ares-engine.log") if log.exists() else None
        r.c[0] = lib.parse_client([(0.0, x) for x in text])
        r.ids[0] = next((d.get("client") for _, d in r.s["joins"]), None)
        lib.check_server(r.v, r.s, r.server_rc, [i for i in r.ids.values() if i is not None])
        # The cart's route may outlast the server's --ticks under ares's pace: the server's end
        # (DROP "server shut down") is then the session's normal end.
        lib.check_client_clean(r.v, 0, r.c[0], r.rc[0], server_ended=r.s["end"] is not None and r.server_rc == 0)
        blog = (r.dir / "bridge.log").read_text(errors="replace") if (r.dir / "bridge.log").exists() else ""
        r.v.check("bridge: map and art downloaded, hashes checked",
                  "map downloaded" in blog and "art downloaded" in blog, "")
        r.v.check("bridge: cooked for the cart's slot", "custom map: cook exit 0" in blog, "")
        r.v.check("bridge: slot written into ares's SC64", "custom map: slot written" in blog, "")
        r.v.check("cart: overlay checked and mounted", any(x.startswith("overlay: mounted bbcustom") for x in text), "")
        r.v.check("cart: the custom map loaded", any(x.startswith("map: bbcustom ") for x in text), "")
        return r.record()


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("cases", nargs="*", default=list(CASES))
    ap.add_argument("--build-dir", required=True)
    ap.add_argument("--ticks", type=int, default=900)
    ap.add_argument("--evidence", default=str(WORK / "evidence/net/NetCustom"))
    ap.add_argument("--ares-binary", help="n64: ares with tools/ares/sc64-slot.patch")
    ap.add_argument("--ares-build", help="n64: BUILD_DIR of the cart scene's build")
    ap.add_argument("--pack", help="n64: the cart's whole pack (the same as --build-dir's)")
    ap.add_argument("--n64-ticks", type=int, default=1500)
    ns = ap.parse_args()
    bad = [c for c in ns.cases if c not in CASES + EXTRA]
    if bad:
        ap.error(f"unknown cases {bad}; {CASES}")
    if not os.environ.get("B64_COOK"):
        venv = subprocess.run([sys.executable, "-m", "tools.cook.venv"], cwd=ROOT, check=True, stdout=subprocess.PIPE,
                              text=True).stdout.split()
        os.environ["B64_COOK"] = "env " + " ".join(venv)
    os.environ["B64_ROOT"] = str(ROOT)
    t = Custom(ns)
    t.setup()
    fx = t.fx
    runs = []
    for case in ns.cases:
        if case in ("pc", "pc-cached"):
            runs.append(t.pc(case, fx / "bbcustom.map", fx / "art"))
        elif case in ("thin", "thin-cached"):
            runs.append(t.thin(case, fx / "bbcustom.map", fx / "art"))
        elif case == "big-n64":
            runs.append(t.thin(case, fx / "bbbig.map", fx / "bigart", slot=BIG_SLOT,
                               expect_refusal="MAP TOO LARGE FOR N64"))
        elif case == "big-pc":
            runs.append(t.pc(case, fx / "bbbig.map", fx / "bigart"))
        elif case == "stock-name":
            runs.append(t.stock_name())
        elif case == "n64":
            runs.append(t.n64())
    summary = {"ok": all(r["ok"] for r in runs), "runs": [{k: r[k] for k in ("case", "ok", "dir")} for r in runs]}
    (t.dir / "summary.json").write_text(json.dumps(summary, indent=1))
    print(f"net-custom: {'PASS' if summary['ok'] else 'FAIL'} " + " ".join(f"{r['case']}={'ok' if r['ok'] else 'FAIL'}"
                                                                           for r in runs))
    return 0 if summary["ok"] else 1


if __name__ == "__main__":
    sys.exit(main())
