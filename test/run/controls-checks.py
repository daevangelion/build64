# SPDX-License-Identifier: MIT
"""Pad mapping in play (test/scenes/controls-e1m1.route) for
test/run/scene.py --checks, from engine/test/scene-controls.c's
`controls:` lines:

    observe controls crouch=A:B jump=J use=U

  crouch  L held over scene ticks A..B lowers the eye at least 1024 below
          its height at A (Build z grows downward)
  jump    the A press at J raises the eye at least 1024 above that height
          within 30 ticks
  use     the gate's wall point stays put until U (neither the crouch nor
          the jump opens it) and moves within 15 ticks after the B press at
          U, at least 64 units by the scene's end
"""
import re

EYE = re.compile(r"^controls: tick=(\d+) eye=(-?\d+),(-?\d+),(-?\d+) ", re.M)
GATE = re.compile(r"^controls: tick=(\d+) gate=(-?\d+),(-?\d+)$", re.M)
DROP = 1024
MOVE = 64


def controls(ctx, args):
    want = dict(arg.split("=", 1) for arg in args)
    if sorted(want) != ["crouch", "jump", "use"]:
        raise ValueError(f"controls: operands crouch=A:B jump=J use=U, got {args}")
    crouch = [int(v) for v in want["crouch"].split(":")]
    jump, use = int(want["jump"]), int(want["use"])
    eye = [(int(t), int(z)) for t, _, _, z in EYE.findall(ctx["log"])]
    gate = [(int(t), int(x), int(y)) for t, x, y in GATE.findall(ctx["log"])]
    if not eye or not gate:
        raise ValueError("controls: no controls: lines (scene-controls.c not linked?)")
    before = [z for t, z in eye if t <= crouch[0]]
    if not before:
        raise ValueError(f"controls: no eye line by tick {crouch[0]}")
    stand = before[-1]
    low = max((z for t, z in eye if crouch[0] < t <= crouch[1]), default=stand)
    high = min((z for t, z in eye if jump < t <= jump + 30), default=stand)
    moved = [t for t, _, _ in gate[1:]]
    first = moved[0] if moved else None
    x0, y0 = gate[0][1:]
    x1, y1 = gate[-1][1:]
    travel = max(abs(x1 - x0), abs(y1 - y0))
    ctx["results"].update({"controls.stand_z": stand, "controls.crouch_z": low, "controls.jump_z": high,
                           "controls.gate_first_move": first, "controls.gate_travel": travel})
    if low - stand < DROP:
        raise ValueError(f"controls: L held over {crouch[0]}..{crouch[1]}: eye z {stand} -> {low}, not {DROP} lower")
    if stand - high < DROP:
        raise ValueError(f"controls: A at {jump}: eye z {stand} -> {high}, not {DROP} higher")
    if first is not None and first <= use:
        raise ValueError(f"controls: the gate moved at tick {first}, before the B press at {use}")
    if first is None or first > use + 15 or travel < MOVE:
        raise ValueError(f"controls: B at {use}: gate first moved at {first}, travelled {travel}")


CHECKS = {"controls": controls}
