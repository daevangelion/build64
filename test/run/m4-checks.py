# SPDX-License-Identifier: MIT
"""M4 audio observables for test/run/scene.py --checks (test/run/m4.sh).

    observe m4-driver NAME          the scene driver linked is NAME
    observe m4-voices K=V K>V ...   fields of the `snd-voices:` line
    observe m4-music  K=V ...       fields of `snd-music:`
    observe m4-io     K=V K<V ...   fields of `snd-io:`
    observe m4-out    K=V ...       fields of `snd-out:` (the report line)
    observe m4-scene  K=V ...       fields of the driver's `snd-scene: NAME` line
    observe m4-expect               the driver's `expect` fields equal the
                                    engine's counts (snd-voices / snd-music)
    observe m4-cost                 records mix cost per tick (cart: emulated)
    observe m4-pool                 records the audio pool peak; fails above
                                    its row
    observe m10-midi  K=V ...       fields of `snd-midi:` (the MIDI sequencer)
"""
import re


def fields(ctx, prefix, last=True):
    lines = re.findall(rf"^{re.escape(prefix)}:? (.*)$", ctx["log"], re.M)
    if not lines:
        raise ValueError(f"missing log line {prefix}:")
    text = lines[-1] if last else lines[0]
    return dict(re.findall(r"(\w+)=(-?\w+)", text))


def compare(name, values, args):
    for arg in args:
        match = re.fullmatch(r"(\w+)(=|<=|>=|<|>)(-?\d+)", arg)
        if not match:
            raise ValueError(f"{name}: bad operand {arg}")
        key, op, want = match[1], match[2], int(match[3])
        if key not in values:
            raise ValueError(f"{name}: no field {key}")
        have = int(values[key])
        ok = {"=": have == want, "<": have < want, ">": have > want,
              "<=": have <= want, ">=": have >= want}[op]
        if not ok:
            raise ValueError(f"{name}: {key}={have}, expected {op}{want}")


def line_check(prefix):
    def check(ctx, args):
        values = fields(ctx, prefix)
        compare(prefix, values, args)
        for arg in args:
            key = re.match(r"\w+", arg)[0]
            ctx["results"][f"{prefix}.{key}"] = values[key]
    return check


def driver(ctx, args):
    if len(args) != 1 or not re.search(rf"^snd-scene: driver={re.escape(args[0])}\b", ctx["log"], re.M):
        raise ValueError(f"scene driver {args} not linked")


def scene(ctx, args):
    lines = re.findall(r"^snd-scene: (\w+) (?!expect)(.*)$", ctx["log"], re.M)
    if not lines:
        raise ValueError("missing driver report")
    values = dict(re.findall(r"(\w+)=(-?\w+)", lines[-1][1]))
    compare("snd-scene", values, args)


def expect(ctx, args):
    lines = re.findall(r"^snd-scene: \w+ expect (.*)$", ctx["log"], re.M)
    if not lines:
        raise ValueError("missing driver expectations")
    want = dict(re.findall(r"(\w+)=(\d+)", lines[-1]))
    have = fields(ctx, "snd-music") if "starts" in want else fields(ctx, "snd-voices")
    for key, value in want.items():
        if have.get(key) != value:
            raise ValueError(f"voice rule: {key}={have.get(key)} expected {value}")
        ctx["results"][key] = value


def cost(ctx, args):
    values = fields(ctx, "snd-cost")
    ctx["results"]["mix-mean-us"] = values["mean_us_per_30hz"]
    ctx["results"]["mix-worst-us"] = values["worst_us_per_tick"]
    ctx["results"]["mix-worst-buffer-us"] = values["worst_us_per_buffer"]
    ctx["results"]["tick-period-us"] = values["tick_period_us"]
    out = fields(ctx, "snd-out")
    for key in ("late", "late_ticking", "latency_max_frames"):
        if key in out:
            ctx["results"][key.replace("_", "-")] = out[key]
    io = fields(ctx, "snd-io")
    ctx["results"]["read-us"] = f"{io['read_us_mean']}/{io['read_us_max']}"
    # Eight loud voices at once saturate the output; reported, not a failure.
    ctx["results"]["clipped"] = values["clipped"]


def pool(ctx, args):
    rows = re.findall(r"^pool: audio base=[0-9a-f]+ size=(\d+) used=(\d+) peak=(\d+)", ctx["log"], re.M)
    if not rows:
        raise ValueError("missing audio pool row")
    size, peak = int(rows[-1][0]), int(rows[-1][2])
    if peak > size:
        raise ValueError(f"audio pool peak {peak} above {size}")
    ctx["results"]["audio-peak"] = peak


CHECKS = {
    "m4-driver": driver,
    "m4-voices": line_check("snd-voices"),
    "m4-music": line_check("snd-music"),
    "m4-io": line_check("snd-io"),
    "m4-out": line_check("snd-out"),
    "m4-scene": scene,
    "m4-expect": expect,
    "m4-cost": cost,
    "m4-pool": pool,
    "m10-midi": line_check("snd-midi"),
}
