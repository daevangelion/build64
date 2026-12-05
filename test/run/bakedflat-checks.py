# SPDX-License-Identifier: MIT
"""Observable of test/scenes/m8-bakedflat-e1m1.route, loaded by
test/run/scene.py --checks.

    observe bakedflat   in the first picture (the camera entering E1M1's
                        room 150), the coffin lid of sector 9 (pixels x
                        105..144, y 152..169) shows its texture: the mean
                        absolute difference of horizontally adjacent grey
                        levels is at least 9. Drawn from lists baked with
                        the wrong u, v the lid is one colour (6.1, the
                        dither and an edge; today's path 12.2).
"""
BOX = (105, 152, 145, 170)
MIN_ACTIVITY = 9.0


def grey(path):
    data = path.read_bytes()
    parts, at = [], 0
    while len(parts) < 4:
        while data[at:at + 1].isspace():
            at += 1
        end = at
        while not data[end:end + 1].isspace():
            end += 1
        parts.append(data[at:end])
        at = end
    width = int(parts[1])
    pixels = data[at + 1:]
    return width, lambda x, y: sum(pixels[3 * (y * width + x):3 * (y * width + x) + 3]) / 3


def observe_bakedflat(ctx, args):
    if not ctx["shots"]:
        raise ValueError("no pictures")
    width, at = grey(ctx["shots"][0])
    x0, y0, x1, y1 = BOX
    acc = n = 0
    for y in range(y0, y1):
        for x in range(x0, x1 - 1):
            acc += abs(at(x, y) - at(x + 1, y))
            n += 1
    activity = acc / n
    ctx["results"]["lid-activity"] = f"{activity:.2f}"
    if activity < MIN_ACTIVITY:
        raise ValueError(f"coffin lid 9 is flat: texture activity {activity:.2f} < {MIN_ACTIVITY}")


CHECKS = {"bakedflat": observe_bakedflat}
