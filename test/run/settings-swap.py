#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""The settings swap's checks (test/run/settings-swap.sh): the engine logs
of test/scenes/mp-settings-swap.route and of its power-on scene
mp-settings-swap-boot.route on the same medium.

    settings-swap.py SWAP-LOG BOOT-LOG

SWAP-LOG: a match map start (`code: map ... pause=K`), the record written
by the swap (`ui: settings swap us=...` after `ui: settings written`), the
options changed by the scene (its last `ui: options` line not its first),
and from the map start on `front` and `save` never loaded together and
never more than the map line's frames in use. BOOT-LOG: the record read
at power-on (`ui: settings read`) and its options line equal to SWAP-LOG's
last one. Prints the swap's times (us: total, front out and save in, the
write, front back).
"""
import re
import sys

OPTIONS = re.compile(r"^ui: options .*$", re.M)
SWAP = re.compile(r"^ui: settings swap us=(\d+) out_in_us=(\d+) write_us=(\d+) back_us=(\d+)$", re.M)
MAP = re.compile(r"^code: map (\S+) start used=(\d+) peak=(\d+) of (\d+) pause=(\d+)$", re.M)
CODE = re.compile(r"^code: (load|unload) (\S+) .*?(?:used=(\d+))?$", re.M)


def check(swap_log, boot_log):
    m = MAP.search(swap_log)
    if not m:
        raise ValueError("swap: no map start line")
    frames = int(m.group(4))
    loaded, most = set(), 0
    for c in CODE.finditer(swap_log, m.end()):
        if c.group(1) == "load":
            loaded.add(c.group(2))
            most = max(most, int(c.group(3)))
        else:
            loaded.discard(c.group(2))
        if {"front", "save"} <= loaded:
            raise ValueError("swap: front and save loaded together in the match")
    if most > frames:
        raise ValueError(f"swap: {most} frames in use of {frames}")
    s = SWAP.search(swap_log)
    if not s or "ui: settings written" not in swap_log[:s.start()]:
        raise ValueError("swap: no settings swap after a written record")
    opts = OPTIONS.findall(swap_log)
    if len(opts) < 2 or opts[0] == opts[-1]:
        raise ValueError("swap: the scene changed no option")
    if "ui: settings read" not in boot_log:
        raise ValueError("power-on: the settings record was not read")
    boot = OPTIONS.findall(boot_log)
    if not boot or boot[0] != opts[-1]:
        raise ValueError(f"power-on: options {boot[0] if boot else None!r}, the swap wrote {opts[-1]!r}")
    print(f"settings-swap: {m.group(1)} used={m.group(2)} pause={m.group(5)} most={most} of {frames}; "
          f"swap us={s.group(1)} out_in_us={s.group(2)} write_us={s.group(3)} back_us={s.group(4)}; "
          f"kept at power-on: {boot[0]}")


def main(argv):
    if len(argv) != 3:
        raise SystemExit("usage: settings-swap.py SWAP-LOG BOOT-LOG")
    try:
        check(open(argv[1], errors="replace").read(), open(argv[2], errors="replace").read())
    except ValueError as error:
        raise SystemExit(f"settings-swap FAIL: {error}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
