# SPDX-License-Identifier: MIT
"""Observables of the M1 gate (docs/architecture.md section 10), loaded by
test/run/scene.py --checks.

    observe m1-poses   every pose of the route was drawn and reported, every
                       shot pose has its picture, and the picture's frame had
                       every tile piece resident (no stand-in in a picture)
                       (a picture 320x240, or an Expansion Pak screen's
                       640x240 or 640x400, architecture D27)
    observe m1-frame   cart only: no frame of the scene took more than the
                       50,000 microsecond limit of architecture 4.2 (frames
                       over the 33,333 target are reported, not failed)

Both write m1-poses.txt beside the scene's artifacts: one line per pose with
the counts of architecture section 7.
"""
import re

LIMIT_US = 50000
TARGET_US = 33333
FIELDS = re.compile(r"(\w+)=(\d+)")


def records(log, kind):
    out = {}
    for line in log.splitlines():
        if line.startswith(kind + ": "):
            values = {k: int(v) for k, v in FIELDS.findall(line)}
            out[values["index"]] = values
    return out


def table(ctx):
    poses, peaks, cache = (records(ctx["log"], k) for k in ("pose", "pose-max", "pose-cache"))
    lines = []
    for index in sorted(poses):
        p, m, c = poses[index], peaks.get(index, {}), cache.get(index, {})
        lines.append(" ".join(f"{k}={v}" for k, v in (
            ("pose", index), ("triangles", p["triangles"]), ("uploads", p["uploads"]), ("palettes", p["palettes"]),
            ("command_bytes", p["command_bytes"]), ("standins", p["standins"]), ("frame_us", p["frame_us"]),
            ("worst_frame_us", m.get("frame_us", 0)), ("hits", c.get("hits", 0)), ("misses", c.get("misses", 0)),
            ("evictions", c.get("evictions", 0)), ("read_bytes", c.get("read_bytes", 0)),
            ("max_read_frame", m.get("read_bytes", 0)), ("resident_bytes", c.get("resident_bytes", 0)),
            ("working_bytes", c.get("working_bytes", 0)),
            ("flood_us", c.get("flood_us", 0)), ("collect_us", c.get("collect_us", 0)),
            ("draw_us", c.get("draw_us", 0)), ("geometry_us", c.get("geometry_us", 0)),
            ("poly_us", c.get("poly_us", 0)))))
    (ctx["artifacts"] / "m1-poses.txt").write_text("\n".join(lines) + "\n")
    return poses, peaks


def observe_poses(ctx, args):
    if "fatal" in ctx["log"]:
        raise ValueError("the scene ended in a fatal error")
    poses, _ = table(ctx)
    expected = max(1, len(ctx["meta"]["poses"]))
    if sorted(poses) != list(range(expected)):
        raise ValueError(f"pose reports {sorted(poses)}, expected {expected} poses")
    for index, pose in enumerate(ctx["meta"]["poses"]):
        if pose["shot"] and poses[index]["standins"]:
            raise ValueError(f"pose {index} ({pose['name']}): its picture has {poses[index]['standins']} "
                             "surfaces drawn as stand-ins (tile pieces not resident)")
    shots = [p for p in ctx["meta"]["poses"] if p["shot"]]
    if len(ctx["shots"]) != len(shots):
        raise ValueError(f"{len(ctx['shots'])} pictures for {len(shots)} shot poses")
    for pose, path in zip(shots, ctx["shots"]):
        data = path.read_bytes()
        size = re.match(rb"P6\s+(\d+)\s+(\d+)\s+255\n", data)
        width, height = (int(size[1]), int(size[2])) if size else (0, 0)
        pixels = data[size.end():] if size else b""
        if (width, height) not in ((320, 240), (640, 240), (640, 400)) or len(pixels) != width * height * 3:
            raise ValueError(f"pose {pose['name']}: {path.name} is not a 320x240, 640x240 or 640x400 picture")
        # An empty picture (one colour, e.g. the clear colour) is a failure, not a pass.
        if len({pixels[i:i + 3] for i in range(0, len(pixels), 3 * 97)}) < 16:
            raise ValueError(f"pose {pose['name']}: {path.name} is empty (fewer than 16 colours)")
    if not re.search(r"^scene3d: poses=\d+", ctx["log"], re.M):
        raise ValueError("missing scene3d summary")
    ctx["results"]["poses"] = len(poses)
    ctx["results"]["triangles-max"] = max(p["triangles"] for p in poses.values())


def observe_frame(ctx, args):
    poses, peaks = table(ctx)
    if not ctx["cart"]:
        return
    worst = max(peaks.values(), key=lambda m: m["frame_us"])
    ctx["results"]["worst-frame-us"] = worst["frame_us"]
    ctx["results"]["over-target"] = sum(1 for m in peaks.values() if m["frame_us"] > TARGET_US)
    if worst["frame_us"] > LIMIT_US:
        raise ValueError(f"frame of {worst['frame_us']} us at pose {worst['index']} tick {worst['at_tick']} "
                         f"exceeds the {LIMIT_US} us limit")


CHECKS = {"m1-poses": observe_poses, "m1-frame": observe_frame}
