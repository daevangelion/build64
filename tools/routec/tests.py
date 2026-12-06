# SPDX-License-Identifier: MIT
# Ported from MIT tr64 fee7054; cases follow build64's route format.
"""Synthetic route compiler controls; no game content."""
import importlib.util
import os
import pathlib
import struct
import subprocess
import sys
import tempfile
import zlib
sys.dont_write_bytecode = True
spec = importlib.util.spec_from_file_location("routec", pathlib.Path(__file__).with_name("routec.py"))
routec = importlib.util.module_from_spec(spec)
spec.loader.exec_module(routec)
good = "scene synthetic\nstart boot\nticks 8\nseed 1\nobserve state\nat 0 pad 1 16 -16\nexpect-state 00000000\nexpect-shot " + "0" * 64 + "\n"
cases = [good.replace("ticks 8", "ticks 0"), good.replace("ticks 8", "ticks 601"),
         good.replace("pad 1", "pad 65536"), good.replace("16 -16", "81 -16"),
         good.replace("at 0", "at 8"), good + "at 0 pad 0 0 0\n",
         good + "seed 2\n", good.replace("start boot", "start unknown"),
         good.replace("expect-state 00000000", "expect-state xyz"), good + "unknown x\n",
         good.replace("observe state\n", ""), good + "observe state\n",
         good + "map UPPER\n", good + "map " + "a" * 32 + "\n", good + "map 1abc\n",
         good + "map e1m1\nmap e1m2\n", good + "probe missing\n", good + "probe pool\nprobe heap\n"]
with tempfile.TemporaryDirectory(prefix="routec-", dir=os.environ["TMPDIR"]) as temp:
    path = pathlib.Path(temp) / "synthetic.route"
    path.write_text(good)
    meta, data = routec.parse(path)
    assert meta["ticks"] == "8" and meta["map"] is None and meta["probe"] == "none"
    assert data[:4] == b"B64R" and len(data) == 64 + 12
    assert struct.unpack_from(">7I", data, 4) == (1, 76, 8, 1, 1, zlib.crc32(data[32:]), 0)
    assert data[32:64] == bytes(32) and struct.unpack_from(">IHbbI", data, 64) == (0, 1, 16, -16, 0)
    for name, number in routec.PROBES.items():
        if name.startswith("save-") or name == "level-end":
            continue
        path.write_text(good + f"probe {name}\n")
        assert struct.unpack_from(">I", routec.parse(path)[1], 28)[0] == number
    # The retired probe net (9) and a map-less scene above 600 ticks are refused.
    for bad in (good + "probe net\n", good.replace("ticks 8", "ticks 601")):
        path.write_text(bad)
        try:
            routec.parse(path)
        except ValueError:
            pass
        else:
            raise AssertionError("probe net or too many ticks escaped")
    path.write_text(good + "map e1m1\n")
    mapped, mapped_data = routec.parse(path)
    assert mapped["map"] == "e1m1" and mapped_data[32:64] == b"e1m1".ljust(32, b"\0")
    assert struct.unpack_from(">I", mapped_data, 24)[0] == zlib.crc32(mapped_data[32:])
    # Pose flags: 1 shot, 2 TEXTURES SHARP (`sharp` after the pose's operands).
    posed = good.replace("at 0 pad 1 16 -16\n", "") + "map e1m1\nat 0 pose 1 2 3 0 0 4 shot a\nat 2 pose 1 2 3 0 0 4 shot b sharp\n" \
        "at 4 pose 1 2 3 0 0 4 sharp\n"
    path.write_text(posed)
    meta, data = routec.parse(path)
    assert [q["sharp"] for q in meta["poses"]] == [False, True, True]
    flags = [struct.unpack_from(">H", data, 64 + 32 * i + 26)[0] for i in range(3)]
    assert flags == [1, 3, 2], flags
    path.write_text(posed.replace("shot b sharp", "shot b sharp sharp"))
    try:
        routec.parse(path)
    except ValueError:
        pass
    else:
        raise AssertionError("a pose with two flags words escaped")
    for bad in cases:
        path.write_text(bad)
        try:
            routec.parse(path)
        except ValueError:
            continue
        raise AssertionError("malformed route escaped: " + bad)
    # Game traces (version 3): a synthetic input script, absolute path.
    script = pathlib.Path(temp) / "input.txt"
    script.write_text("# count forward strafe turn look jump crouch fire altfire use weapon run\n\n"
                      "2 0 0 0 0 0 0 0 0 0 0 0\n  # comment\n1 0 0 0 0 0 0 0 0 0 0 0\n"
                      "3 2048 -2048 -65536 7 1 0 1 0 1 12 1\n5 1 0 0 0 0 1 0 1 0 0 0\n")
    trace = "scene trace\nstart boot\nticks 8\nseed 0\nmap e1m1\nobserve log x\n" + f"game test input {script}\n"
    path.write_text(trace)
    meta, data = routec.parse(path)
    assert meta["game"] == "test" and meta["map"] == "e1m1"
    # merged 2+1 zero ticks, then 3, then the last run clipped to 8 - 6 = 2
    assert meta["game_runs"] == [(3, 0, 0, 0, 0, 0, 0), (3, 2048, -2048, -65536, 7, 1 | 4 | 16 | 32, 12),
                                 (2, 1, 0, 0, 0, 2 | 8, 0)]
    assert struct.unpack_from(">7I", data, 4) == (3, len(data), 8, 0, 0, zlib.crc32(data[32:]), 0)
    assert len(data) == 64 + 32 + 3 * 24 and data[64:80] == b"test".ljust(16, b"\0")
    assert struct.unpack_from(">I", data, 80) == (3,) and data[84:96] == bytes(12)
    assert struct.unpack_from(">IhhiiIB3x", data, 96 + 24) == (3, 2048, -2048, -65536, 7, 53, 12)
    os.environ["B64_FIXTURES"] = temp
    path.write_text(trace.replace(str(script), "input.txt"))
    assert routec.parse(path)[1] == data, "fixture-relative input path"
    # A play scene: no runs, flags 1 | 32 (the events script the pad), then its pad events.
    play = trace.replace(f"game test input {script}", "game test play") + "at 0 pad 1 2 3\nat 5 pad 0 0 0\n"
    path.write_text(play)
    meta, data = routec.parse(path)
    assert meta["game_play"] and meta["game_runs"] == [] and len(data) == 64 + 32 + 2 * 12
    assert struct.unpack_from(">7I", data, 4) == (3, len(data), 8, 0, 2, zlib.crc32(data[32:]), 0)
    assert struct.unpack_from(">II", data, 80) == (0, 1 | 32) and data[88:96] == bytes(8)
    assert struct.unpack_from(">IHbbI", data, 96) == (0, 1, 2, 3, 0)
    # A front-end scene: a play scene with flags 3; the save probes belong to it only.
    front = play.replace("game test play", "game test front")
    path.write_text(front)
    meta, data = routec.parse(path)
    assert meta["game_front"] and meta["game_play"] and struct.unpack_from(">II", data, 80) == (0, 3 | 32)
    # Shots without pad events: no flag 32, the events carry no pad (the scene reads the pad).
    path.write_text(front.replace("at 0 pad 1 2 3\nat 5 pad 0 0 0\n", "at 2 shot title\n"))
    meta, data = routec.parse(path)
    assert struct.unpack_from(">IIII", data, 80) == (0, 3, 0, 0) and struct.unpack_from(">IHbbI", data, 96) == (2, 0, 0, 0, 1)
    for name in ("save-cut", "save-corrupt", "level-end"):
        path.write_text(front + f"probe {name}\n")
        assert struct.unpack_from(">I", routec.parse(path)[1], 28)[0] == routec.PROBES[name]
        for bad in (play + f"probe {name}\n", good + f"probe {name}\n"):
            path.write_text(bad)
            try:
                routec.parse(path)
            except ValueError:
                continue
            raise AssertionError("save probe outside a front-end scene escaped")
    path.write_text(play.replace("map e1m1\n", ""))
    try:
        routec.parse(path)
        raise AssertionError("play scene without a map escaped")
    except ValueError:
        pass
    # Shots: merged into the pad events (a shot alone repeats the pad of its moment).
    path.write_text(play + "maps e1m2 e1m3\n")
    assert routec.parse(path)[0]["maps"] == ["e1m2", "e1m3"]
    for bad in (play + "maps E1M2\n", play + "maps e1m2\nmaps e1m3\n", good + "maps e1m2\n"):
        path.write_text(bad)
        try:
            routec.parse(path)
        except ValueError:
            continue
        raise AssertionError("malformed maps line escaped: " + bad[-30:])
    path.write_text(play + "at 5 shot door\nat 7 shot gun-1\n")
    meta, data = routec.parse(path)
    assert meta["shots"] == ["door", "gun-1"] and struct.unpack_from(">I", data, 20)[0] == 3
    assert [struct.unpack_from(">IHbbI", data, 96 + 12 * i) for i in range(3)] == [(0, 1, 2, 3, 0), (5, 0, 0, 0, 1), (7, 0, 0, 0, 1)]
    long_play = play.replace("ticks 8", "ticks 20000") + "".join(f"at {100 + 2 * i} pad 0 0 {i % 80}\n" for i in range(4094))
    path.write_text(long_play)
    assert len(routec.parse(path)[1]) == 64 + 32 + 4096 * 12
    for bad in (play.replace("ticks 8", "ticks 20001"), long_play + "at 20000 pad 0 0 0\n", trace + "at 1 shot x\n",
                play + "at 5 shot a\nat 6 shot a\n", play + "at 8 shot late\n",
                long_play + "at 8990 pad 0 0 1\n"):
        path.write_text(bad)
        try:
            routec.parse(path)
        except ValueError:
            continue
        raise AssertionError("malformed play scene escaped: " + bad[-60:])
    # A play scene on input runs with a session and a start picture: flags 5,
    # the session word, the runs, then the shot events (no pad events).
    played = trace.replace(f"game test input {script}", f"game test play input {script}") + \
        "session 4 god give1800 noexit\nstart-shot start\nat 4 shot mid\n"
    path.write_text(played)
    meta, data = routec.parse(path)
    assert meta["game_play"] and len(meta["game_runs"]) == 3 and meta["shots"] == ["start", "mid"]
    assert struct.unpack_from(">III", data, 80) == (3, 5, 0x80000000 | 4 << 8 | 7) and data[92:96] == bytes(4)
    assert len(data) == 64 + 32 + 3 * 24 + 12 and struct.unpack_from(">IHbbI", data, 96 + 3 * 24) == (4, 0, 0, 0, 1)
    path.write_text(trace + "session 2\n")
    assert struct.unpack_from(">III", routec.parse(path)[1], 80) == (3, 0, 0x80000000 | 2 << 8)
    many = "".join(f"1 {i % 2} 0 0 0 0 0 0 0 0 0 0\n" for i in range(2720))
    script.write_text(many)
    path.write_text(played.replace("ticks 8", "ticks 2720"))
    assert len(routec.parse(path)[0]["game_runs"]) == 2720
    for bad_script, bad in ((many + "1 0 0 0 0 0 0 0 0 0 0 0\n", played.replace("ticks 8", "ticks 2721")),
                            (None, played + "at 2 pad 1 0 0\n"), (None, played + "session 1\n"),
                            (None, played.replace("session 4", "session 5")), (None, played.replace("god", "gods")),
                            (None, played.replace("noexit", "god")), (None, trace + "start-shot start\n"),
                            (None, front + "session 4\n"), (None, front + "start-shot s\n"),
                            (None, played.replace("at 4 shot mid", "at 4 shot start"))):
        script.write_text(bad_script or "3 2048 -2048 -65536 7 1 0 1 0 1 12 1\n")
        path.write_text(bad)
        try:
            routec.parse(path)
        except ValueError:
            continue
        raise AssertionError("malformed played scene escaped: " + bad[-60:])
    script.write_text("3 2048 -2048 -65536 7 1 0 1 0 1 12 1\n")
    # The state hash interval of a play scene: flag 8 and the block's word at 28,
    # beside a start picture (flag 4) and a session (word 24).
    for n in (5, 0):
        path.write_text(play + f"hash every {n}\n")
        meta, data = routec.parse(path)
        assert meta["hash_every"] == n and struct.unpack_from(">IIII", data, 80) == (0, 9 | 32, 0, n)
        path.write_text(played + f"hash every {n}\n")
        meta, data = routec.parse(path)
        assert meta["hash_every"] == n and struct.unpack_from(">III", data, 84) == (13, 0x80000000 | 4 << 8 | 7, n)
    path.write_text(play)
    assert routec.parse(path)[0]["hash_every"] == 1 and struct.unpack_from(">III", routec.parse(path)[1], 84) == (1 | 32, 0, 0)
    # A scripted front-end scene's interval: flags 3 | 8 | 32, the same word.
    path.write_text(front + "hash every 0\n")
    meta, data = routec.parse(path)
    assert meta["hash_every"] == 0 and struct.unpack_from(">III", data, 84) == (3 | 8 | 32, 0, 0)
    for bad in (trace + "hash every 2\n", front + "hash every 20001\n", play + "hash every 20001\n",
                play + "hash every 2\nhash every 3\n", play + "hash every x\n", play + "hash 2\n", good + "hash every 2\n"):
        path.write_text(bad)
        try:
            routec.parse(path)
        except ValueError:
            continue
        raise AssertionError("malformed hash interval escaped: " + bad[-40:])
    # One frame per tick (frame-time measurement): flag 16, on any play scene.
    path.write_text(play + "render every-tick\n")
    meta, data = routec.parse(path)
    assert meta["render_every_tick"] and struct.unpack_from(">I", data, 84)[0] == 17 | 32
    path.write_text(played + "render every-tick\nhash every 0\n")
    assert struct.unpack_from(">I", routec.parse(path)[1], 84)[0] == 5 | 8 | 16
    path.write_text(front + "render every-tick\n")
    assert struct.unpack_from(">I", routec.parse(path)[1], 84)[0] == 3 | 16 | 32
    path.write_text(play)
    assert not routec.parse(path)[0]["render_every_tick"]
    for bad in (trace + "render every-tick\n", good + "render every-tick\n", play + "render every-tick\nrender every-tick\n",
                play + "render\n", play + "render every-frame\n"):
        path.write_text(bad)
        try:
            routec.parse(path)
        except ValueError:
            continue
        raise AssertionError("malformed render option escaped: " + bad[-40:])
    path.write_text(played)
    header = pathlib.Path(temp) / "route_blob.h"
    size = len(routec.parse(path)[1])
    for pad, ok in ((size, True), (4096, True), (size - 1, False), (65537, False)):
        run = subprocess.run([sys.executable, str(pathlib.Path(__file__).with_name("routec.py")), str(path), "--header",
                              "--pad", str(pad), "-o", str(header)], capture_output=True, text=True)
        assert (run.returncode == 0) == ok, f"--pad {pad}: {run.stderr}"
        if ok:
            text = header.read_text()
            assert text.count(",") == pad - 1 and f"b64_route_blob_size = {size}u;" in text
    # --head-only: a game scene embeds its 64-byte header and 32-byte game block, the ROM file the whole route;
    # a scene without a game block is refused.
    run = subprocess.run([sys.executable, str(pathlib.Path(__file__).with_name("routec.py")), str(path), "--header",
                          "--head-only", "-o", str(header)], capture_output=True, text=True)
    whole = routec.parse(path)[1]
    assert run.returncode == 0 and "b64_route_blob_size = 96u;" in header.read_text() and \
        header.with_name(header.name + ".bin").read_bytes() == whole.ljust((len(whole) + 1) & ~1, b"\0"), run.stderr
    path.write_text(good)
    run = subprocess.run([sys.executable, str(pathlib.Path(__file__).with_name("routec.py")), str(path), "--header",
                          "--head-only", "-o", str(header)], capture_output=True, text=True)
    assert run.returncode != 0 and "not a game scene" in run.stderr, "--head-only took a scene without a game block"
    script.write_text("3 0 0 0 0 0 0 0 0 0 0 0\n3 2048 -2048 -65536 7 1 0 1 0 1 12 1\n5 1 0 0 0 0 1 0 1 0 0 0\n")
    game_cases = [trace + "at 0 pad 1 0 0\n", trace.replace("map e1m1\n", ""), trace + trace.splitlines()[-1] + "\n",
                  trace.replace("game test", "game Test"), trace.replace("game test", "game " + "a" * 16),
                  trace.replace(" input ", " inputs "), trace.replace(str(script), str(script) + ".missing")]
    bad_lines = ["1 0 0 0 0 0 0 0 0 0 0\n", "0 0 0 0 0 0 0 0 0 0 0 0\n", "1 2049 0 0 0 0 0 0 0 0 0 0\n",
                 "1 0 0 0 0 2 0 0 0 0 0 0\n", "1 0 0 0 0 0 0 0 0 0 13 0\n", "1 x 0 0 0 0 0 0 0 0 0 0\n",
                 "".join(f"1 {i % 2} 0 0 0 0 0 0 0 0 0 0\n" for i in range(129))]
    line_cases = len(bad_lines)
    for bad in game_cases + [None] * line_cases:
        if bad is None:
            script.write_text(bad_lines.pop())
            bad = trace.replace("ticks 8", "ticks 600")
        path.write_text(bad)
        try:
            routec.parse(path)
        except (ValueError, OSError):
            continue
        raise AssertionError("malformed game trace escaped: " + bad)
    # Local matches (D23): a 2-player trace on two input scripts, a 4-player
    # play scene on pad ports, a front-end scene's connected pads.
    script.write_text("3 0 0 0 0 0 0 0 0 0 0 0\n3 2048 -2048 -65536 7 1 0 1 0 1 12 1\n5 1 0 0 0 0 1 0 1 0 0 0\n")
    second = pathlib.Path(temp) / "input-p1.txt"
    second.write_text("8 0 2048 0 0 0 0 1 0 0 0 0\n")
    duo = trace + f"match bloodbath 2 skill 3 ff 1 frags 20\ninput 1 {second}\n"
    path.write_text(duo)
    meta, data = routec.parse(path)
    assert meta["match"] == [2, 2, 0, 0, 3, 0, 0, 0, 0, 1, 0, 20, 0] and meta["pads"] == 3
    assert struct.unpack_from(">II", data, 80) == (4, 64)
    assert struct.unpack_from(">20I", data, 96) == (2, 2, 0, 0, 3, 0, 0, 0, 0, 1, 0, 20, 0, 3, 3, 1, 0, 0, 0, 0)
    assert len(data) == 64 + 32 + 80 + 4 * 24
    assert struct.unpack_from(">IhhiiIB3x", data, 176 + 3 * 24) == (8, 0, 2048, 0, 0, 4, 0)
    # drop_packs: match block word 18
    path.write_text(duo.replace("frags 20", "frags 20 drop_packs 1"))
    meta, data = routec.parse(path)
    assert struct.unpack_from(">20I", data, 96)[18:] == (1, 0) and meta["match"][:13] == [2, 2, 0, 0, 3, 0, 0, 0, 0, 1, 0, 20, 0]
    quad = play.replace("at 0 pad 1 2 3\nat 5 pad 0 0 0\n", "") + "match coop 4 monsters 1\nat 1 shot one\n" \
        "at 0 pad 1 2 3\nat 0 pad 4 5 6 port 3\nat 2 pad 7 0 0 port 1\n"
    path.write_text(quad)
    meta, data = routec.parse(path)
    assert meta["players"] == 4 and meta["pads"] == 15 and struct.unpack_from(">II", data, 80) == (0, 1 | 32 | 64)
    # tick 0 ports 0 and 3; tick 1 the shot on pad 0 (its pad repeated); tick 2 port 1
    events = [struct.unpack_from(">IHbbI", data, 176 + 12 * i) for i in range(4)]
    assert events == [(0, 1, 2, 3, 0), (0, 4, 5, 6, 3 << 8), (1, 1, 2, 3, 1), (2, 7, 0, 0, 1 << 8)]
    front_pads = front.replace("at 5 pad 0 0 0\n", "at 5 pad 0 0 0 port 2\n") + "pads 5\n"
    path.write_text(front_pads)
    meta, data = routec.parse(path)
    assert struct.unpack_from(">II", data, 80) == (0, 3 | 32 | 64) and struct.unpack_from(">20I", data, 96)[13] == 5
    assert struct.unpack_from(">20I", data, 96)[:13] == (0,) * 13
    match_cases = [duo.replace(f"input 1 {second}\n", ""), duo + f"input 2 {second}\n", duo.replace("bloodbath", "deathmatch"),
                   duo.replace("skill 3", "skill 5"), duo.replace("frags 20", "frags 20 frags 2"), duo + "session 2\n",
                   duo.replace("frags 20", "frags 20 drop_packs 2"),
                   duo.replace("match bloodbath 2", "match bloodbath 5"), quad + "pads 7\n",
                   quad.replace("port 3", "port 4"), play + "at 5 pad 0 0 0 port 1\n", trace + "pads 3\n",
                   front + "match coop 2\n", quad.replace("at 2 pad 7 0 0 port 1", "at 0 pad 7 0 0 port 1")]
    for bad in match_cases:
        path.write_text(bad)
        try:
            routec.parse(path)
        except ValueError:
            continue
        raise AssertionError("malformed match scene escaped: " + bad)
    # Packet routes (flag 128): a Shadow Warrior packet file (sw-oracle-fixtures.md 3), runs of
    # ticks, byte count 10, vel svel i16 LE, angvel aimvel i8, bits i32 LE, zeros.
    packet = pathlib.Path(temp) / "packets-p0.txt"
    packet.write_text("# sw packets: count vel svel angvel aimvel bits\n2 0 0 0 0 0\n1 0 0 0 0 0  # merged\n"
                      "3 777 -806 -28 5 -2147221504\n\n5 1 0 127 -128 65536\n")
    sw = trace.replace(f"game test input {script}", f"game sw packets {packet}")
    path.write_text(sw)
    meta, data = routec.parse(path)
    assert meta["game_packets"] and meta["game_runs"] == [(3, 0, 0, 0, 0, 0), (3, 777, -806, -28, 5, -2147221504),
                                                          (2, 1, 0, 127, -128, 65536)]
    assert struct.unpack_from(">II", data, 80) == (3, 128) and len(data) == 64 + 32 + 3 * 24
    assert data[96 + 24:96 + 48] == struct.pack(">IB", 3, 10) + bytes.fromhex("0903dafce405") + \
        (-2147221504).to_bytes(4, "little", signed=True) + bytes(9)
    assert data[96 + 48:96 + 72] == bytes.fromhex("00000002" "0a" "0100" "0000" "7f80" "00000100") + bytes(9)
    path.write_text(sw.replace("game sw packets", "game sw play packets"))
    assert struct.unpack_from(">II", routec.parse(path)[1], 80) == (3, 1 | 128)
    path.write_text(sw.replace("game sw packets", "game sw input"))
    try:
        routec.parse(path)
        raise AssertionError("a packet file under `input` escaped")
    except ValueError:
        pass
    # Over the trace's 128 runs: refused in a trace, compiled in a play scene.
    packet.write_text("".join(f"1 {i % 2} 0 0 0 0\n" for i in range(129)))
    for words, ok in (("game sw packets", False), ("game sw play packets", True)):
        path.write_text(sw.replace("ticks 8", "ticks 129").replace("game sw packets", words))
        try:
            assert len(routec.parse(path)[0]["game_runs"]) == 129 and ok, words
        except ValueError:
            assert not ok, words
    # A 2-player packet match: `input 1 FILE` is a packet file too.
    packet.write_text("8 0 0 0 0 0\n")
    second_packet = pathlib.Path(temp) / "packets-p1.txt"
    second_packet.write_text("4 0 -1120 0 0 0\n4 0 -2240 0 0 65536\n")
    sw_duo = sw + f"match bloodbath 2 respawn 1\ninput 1 {second_packet}\n"
    path.write_text(sw_duo)
    meta, data = routec.parse(path)
    assert struct.unpack_from(">II", data, 80) == (3, 64 | 128) and struct.unpack_from(">4I", data, 96 + 56) == (1, 2, 0, 0)
    assert data[176 + 48:176 + 48 + 15] == struct.pack(">IB", 4, 10) + struct.pack("<hhbbi", 0, -2240, 0, 0, 65536)
    packet_lines = ["1 0 0 0 0\n", "1 0 0 0 0 0 0\n", "0 0 0 0 0 0\n", "-1 0 0 0 0 0\n", "1 32768 0 0 0 0\n",
                    "1 0 -32769 0 0 0\n", "1 0 0 128 0 0\n", "1 0 0 0 -129 0\n", "1 0 0 0 0 2147483648\n",
                    "1 0 0 0 0 -2147483649\n", "1 0 0 0 0 0x10\n", "1 0 0 0 0 0 0 0 0 0 0 0\n"]
    for line in packet_lines:
        packet.write_text("2 0 0 0 0 0\n" + line)
        path.write_text(sw)
        try:
            routec.parse(path)
        except ValueError:
            continue
        raise AssertionError("malformed packet line escaped: " + line)
    packet.write_text("8 0 0 0 0 0\n")
    path.write_text(sw)
    routec.parse(path)  # control: the file the cases below misuse is good
    packet_misuse = [sw + "at 0 pad 1 0 0\n", sw.replace("game sw packets", "game sw play packets") + "at 0 pad 1 0 0\n",
                     sw.replace("game sw packets", "game sw front packets"),
                     sw.replace(f"game sw packets {packet}", "game sw play packets"),
                     sw.replace("game sw packets", "game sw packet"), sw + f"game sw packets {packet}\n",
                     sw_duo.replace(str(second_packet), str(script)), sw.replace("map e1m1\n", "")]
    for bad in packet_misuse:
        path.write_text(bad)
        try:
            routec.parse(path)
        except ValueError:
            continue
        raise AssertionError("packet keyword misuse escaped: " + bad)
print(f"routec PASS (valid synthetic routes and a game trace, {len(routec.PROBES)} probes, "
      f"{len(cases)} rejected inputs, {len(game_cases) + line_cases} rejected game traces, "
      f"3 match scenes, {len(match_cases)} rejected, 4 packet routes, {len(packet_lines)} rejected packet lines, "
      f"{len(packet_misuse)} packet misuses)")
