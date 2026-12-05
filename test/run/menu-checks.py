#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Front-end path checks (test/scenes/cart-blood-menu.route).

As a test/run/scene.py --checks plugin (with test/run/m5-checks.py for
`observe front`):

    observe saves MIN     every save committed (`ui: save done`), none
                          failed, no load refused; every `ui: load done
                          slot=K ... game_tick=N` names the game tick slot
                          K's current save was taken at, and the `tick N`
                          hash logged right after the load equals the one
                          logged at that tick before the save; at least MIN
                          loads
    observe front-paths [PLAYABLE [ABSENT]]
                          the episodes PLAYABLE (comma-separated, default
                          every episode of `ui: front end ... episodes=E
                          skills=S`) each started once or more and no other
                          (the shareware's episodes without levels are
                          listed but not selectable), every skill used,
                          each option at both ends of its range (fx, music
                          0..15 reaching the sound engine as n x 17; layout
                          0..1; turn, look 1..9), every new game quit to
                          the title from the pause menu; with ABSENT (hex),
                          the front end's mask of the episodes not on this
                          cart (`absent=`, tools/cook/carts.py) is that
    observe res-miss      nothing the game asked for was missing from the
                          pack: no `res-miss:` line, and `snd-music: ...
                          missing=0` where the log has one
    observe other-cart N  the two-cart set's save refusal: N slots listed as
                          another cart's (`ui: slot K ... other-cart`), no
                          load started (`ui: load slot=`) or done

As a program (the negative control: a log with one hash changed must fail):

    menu-checks.py saves LOG MIN
"""
import re
import sys

EVENT = re.compile(r"^(?:tick (\d+) ([0-9a-f]{16})$"
                   r"|ui: save slot=(\d+) at game tick (\d+)"
                   r"|ui: save (done|failed) slot=(\d+) "
                   r"|ui: save (failed)"
                   r"|ui: load done slot=(\d+) .*game_tick=(\d+)"
                   r"|ui: load (refused) )", re.M)


def saves(log, minimum):
    last, pending, slots, loads, after_load = {}, None, {}, [], None
    for m in EVENT.finditer(log):
        if m[1]:
            tick, value = int(m[1]), m[2]
            if after_load is not None:
                slot, want_tick, want = after_load
                if tick != want_tick or value != want:
                    raise ValueError(f"saves: the load of slot {slot} gave tick {tick} {value}, its save tick {want_tick} {want}")
                loads.append((slot, tick, value))
                after_load = None
            last[tick] = value
        elif m[3]:
            tick = int(m[4])
            if tick not in last:
                raise ValueError(f"saves: no hash of game tick {tick} before the save of slot {m[3]}")
            pending = (int(m[3]), tick, last[tick])
        elif m[5]:
            if m[5] == "failed" or pending is None or pending[0] != int(m[6]):
                raise ValueError(f"saves: the save of slot {m[6]} {m[5]}")
            slots[pending[0]] = pending[1:]
            pending = None
        elif m[7]:
            raise ValueError("saves: a save failed")
        elif m[8]:
            slot, tick = int(m[8]), int(m[9])
            if slot not in slots or slots[slot][0] != tick:
                raise ValueError(f"saves: the load of slot {slot} gave game tick {tick}, its save was {slots.get(slot)}")
            after_load = (slot, tick, slots[slot][1])
        else:
            raise ValueError("saves: a load was refused")
    if after_load is not None:
        raise ValueError(f"saves: no hash after the load of slot {after_load[0]}")
    if len(loads) < minimum:
        raise ValueError(f"saves: {len(loads)} loads, need {minimum}")
    return loads


def observe_saves(ctx, args):
    loads = saves(ctx["log"], int(args[0]) if args else 1)
    ctx["results"]["loads"] = ",".join(f"{s}@{t}" for s, t, _ in loads)


def observe_paths(ctx, args):
    log = ctx["log"]
    begin = re.search(r"^ui: front end game \S+ episodes=(\d+) skills=(\d+)", log, re.M)
    if not begin:
        raise ValueError("front-paths: no front-end line")
    episodes, skills = int(begin[1]), int(begin[2])
    playable = {int(e) for e in args[0].split(",")} if args else set(range(episodes))
    if not playable <= set(range(episodes)):
        raise ValueError(f"front-paths: playable episodes {sorted(playable)} of {episodes}")
    games = [(int(e), int(s)) for e, s in re.findall(r"^ui: new game episode=(\d+) skill=(\d+) map \S+$", log, re.M)]
    if {e for e, _ in games} != playable or {s for _, s in games} != set(range(skills)):
        raise ValueError(f"front-paths: new games {games} for episodes {sorted(playable)} of {episodes} "
                         f"and {skills} skills")
    steps = [tuple(int(v) for v in s) for s in
             re.findall(r"^ui: options fx=(\d+) music=(\d+) layout=(\d+) turn=(\d+) look=(\d+) \(volume fx=(\d+) music=(\d+) of 255\)",
                        log, re.M)]
    if any(s[5] != s[0] * 17 or s[6] != s[1] * 17 for s in steps):
        raise ValueError("front-paths: an option step did not reach the sound engine")
    for i, (name, lo, hi) in enumerate((("fx", 0, 15), ("music", 0, 15), ("layout", 0, 1), ("turn", 1, 9), ("look", 1, 9))):
        seen = {s[i] for s in steps}
        if lo not in seen or hi not in seen or min(seen) < lo or max(seen) > hi:
            raise ValueError(f"front-paths: option {name} took {sorted(seen)}, range {lo}..{hi}")
    quits = len(re.findall(r"^ui: quit to title at game tick \d+$", log, re.M))
    if quits < len(games):
        raise ValueError(f"front-paths: {quits} quits to the title for {len(games)} new games")
    ctx["results"]["new-games"] = len(games)
    ctx["results"]["episodes"] = f"{len(playable)}/{episodes}"
    ctx["results"]["option-steps"] = len(steps)
    ctx["results"]["quits"] = quits
    if len(args) > 1:
        absent = re.search(r"^ui: front end game \S+ episodes=\d+ skills=\d+ absent=([0-9a-f]+) ", log, re.M)
        if not absent or int(absent[1], 16) != int(args[1], 16):
            raise ValueError(f"front-paths: absent episodes {absent[1] if absent else 'not logged'}, want {args[1]}")
        ctx["results"]["absent"] = absent[1]


def observe_res_miss(ctx, args):
    log = ctx["log"]
    lines = re.findall(r"^res-miss: .*$", log, re.M)
    music = re.findall(r"^snd-music: .* missing=(\d+) ", log, re.M)
    if lines or any(int(m) for m in music):
        raise ValueError(f"res-miss: {lines[:3]} missing tracks {music}")
    ctx["results"]["res-miss"] = 0


def observe_other_cart(ctx, args):
    log = ctx["log"]
    want = int(args[0]) if args else 1
    other = set(re.findall(r"^ui: slot (\d+) state=1 .* other-cart$", log, re.M))
    if len(other) != want:
        raise ValueError(f"other-cart: {len(other)} slots of another cart listed, want {want}")
    if re.search(r"^ui: load (?:slot=|done)", log, re.M):
        raise ValueError("other-cart: a save of another cart was loaded")
    ctx["results"]["other-cart"] = ",".join(sorted(other))


CHECKS = {"saves": observe_saves, "front-paths": observe_paths, "res-miss": observe_res_miss,
          "other-cart": observe_other_cart}


def main(argv):
    if len(argv) != 3 or argv[0] != "saves":
        raise SystemExit(__doc__)
    with open(argv[1], errors="replace") as f:
        log = f.read()
    try:
        loads = saves(log, int(argv[2]))
    except ValueError as error:
        raise SystemExit(f"menu FAIL: {error}")
    print("menu saves PASS: " + ", ".join(f"slot {s} tick {t} {h}" for s, t, h in loads))


if __name__ == "__main__":
    main(sys.argv[1:])
