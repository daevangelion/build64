#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Menu scenes of the two-cart set (tools/cook/carts.py), written from the
front end's menu rules (docs/formats/n64-ui.md section 4): each press is
down 2 ticks, presses 8 ticks apart; a save's write gets 300 ticks before
its result line is cleared; 12 ticks after a pause, a quit or a load.

    test/run/menu-route.py blood|pp-cp|other

blood, pp-cp: test/scenes/cartset-<cart>-menu.route, every path a player of
that cart takes from the pad, on an erased medium:
  - title, main menu; MULTIPLAYER, SPLIT SCREEN: co-op's episodes and maps,
    then BloodBath's, stepped through (pictures: only the cart's own), B
    back twice
  - SETTINGS: AUDIO's and CONTROLS' items past both ends and back to their
    defaults (architecture D29 pages)
  - every listed episode started (the cart's own only: front-paths with
    the cart's episodes and its absent mask), each skill at least once, 60
    ticks walked, paused and quit to the title
  - saves: two games (the first listed episode, then the second: for
    pp-cp across the tile sets, Post Mortem and Cryptic Passage), each
    saved to slots 0 and 1, quit, slot 0 loaded from the main menu and
    slot 1 from the pause menu; then the second game's slot 0 loaded over
    a game of the first
other: test/scenes/cartset-other-saves.route, the other cart's saves refused:
  on a medium written by the other cart's menu scene, both slots are
  listed as OTHER CART, A on them loads nothing (menu-checks.py
  other-cart), B back to the title.
"""
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
START, A, B, UP, DOWN, LEFT, RIGHT = 0x1000, 0x8000, 0x4000, 0x0800, 0x0400, 0x0200, 0x0100
SKILLS, SKILL_DEFAULT = 5, 2
# Per cart: listed episodes (the game's episode numbers, 0-based), their
# first maps, the absent mask (ui: front end ... absent=), the co-op and
# BloodBath episodes and their level counts (the MULTIPLAYER screen).
CARTS = {
    "blood": dict(rows=(0, 1, 2, 3, 4), maps=("e1m1", "e2m1", "e3m1", "e4m1", "bb1"), absent="e0",
                  coop=(8, 9, 8, 9), bloodbath=(11,), title="Blood (episodes 1-4, BloodBath)"),
    "pp-cp": dict(rows=(5, 6, 7), maps=("e6m1", "cp01", "cpbb01"), absent="1f",
                  coop=(9, 10), bloodbath=(4,), title="Blood: Plasma Pak & Cryptic Passage (Post Mortem, "
                                                       "Cryptic Passage, Cryptic BloodBath)"),
}


class Route:
    def __init__(self):
        self.t, self.lines = 20, []

    def press(self, bits, shot=None):
        self.lines += [f"at {self.t} pad 0x{bits:04x} 0 0", f"at {self.t + 2} pad 0x0000 0 0"]
        if shot:
            self.lines.append(f"at {self.t + 7} shot {shot}")
        self.t += 8

    def presses(self, bits, n, shot=None):
        for i in range(n):
            self.press(bits, shot if i == n - 1 else None)

    def wait(self, ticks):
        self.t += ticks

    def walk(self, ticks, x=0, y=60, shot=None):
        self.lines.append(f"at {self.t} pad 0x0000 {x} {y}")
        if shot:
            self.lines.append(f"at {self.t + ticks // 2} shot {shot}")
        self.t += ticks

    def comment(self, text):
        self.lines.append(f"# {text}")

    # From the title: a new game of the episode list's row, at a skill.
    def new_game(self, row, skill=SKILL_DEFAULT, shot=None):
        self.press(START)
        self.press(A, shot)
        self.presses(DOWN, row)
        self.press(A)
        if skill > SKILL_DEFAULT:
            self.presses(DOWN, skill - SKILL_DEFAULT)
        else:
            self.presses(UP, SKILL_DEFAULT - skill)
        self.press(A)
        self.wait(4)

    def pause(self):
        self.press(START)
        self.wait(4)

    def quit(self, shot=None):
        self.pause()
        self.press(UP)          # the pause root's cursor wraps to QUIT TO TITLE
        self.press(A, shot)
        self.wait(4)

    def save(self, slot, shot):
        self.pause()
        self.press(DOWN)        # SAVE GAME
        self.press(A)
        self.presses(DOWN, slot)
        self.press(A, f"saving-{shot}")
        self.wait(294)
        self.press(A, f"saved-{shot}")   # clears the result line
        self.press(B)           # the pause root, cursor on SAVE GAME

    def load_from_pause(self, slot, shot):
        self.pause()
        self.presses(DOWN, 2)   # LOAD GAME
        self.press(A, f"pause-load-{shot}")
        self.presses(DOWN, slot)
        self.press(A, f"loading-{shot}")
        self.wait(4)


def menu(name):
    cart = CARTS[name]
    rows = cart["rows"]
    r = Route()
    r.lines.append("at 16 shot title")
    r.comment("title, main menu, MULTIPLAYER, SPLIT SCREEN: co-op's episodes and maps, then BloodBath's")
    r.press(START, "main")
    r.presses(DOWN, 2)                       # MULTIPLAYER
    r.press(A, "multiplayer")
    r.press(A, "mp-coop")
    r.presses(DOWN, 2)                       # EPISODE
    for k, levels in enumerate(cart["coop"]):
        r.press(DOWN, f"mp-coop-ep{k}-map0")  # MAP
        r.presses(RIGHT, levels - 1, f"mp-coop-ep{k}-last")
        r.press(UP)
        r.press(RIGHT)                       # the next co-op episode (wraps)
    r.presses(UP, 2)                         # GAME
    r.press(RIGHT, "mp-bloodbath")
    r.presses(DOWN, 2)
    for k, levels in enumerate(cart["bloodbath"]):
        r.press(DOWN, f"mp-bb-ep{k}-map0")
        r.presses(RIGHT, levels - 1, f"mp-bb-ep{k}-last")
        r.press(UP)
        r.press(RIGHT, f"mp-bb-ep{k}-next")
    r.press(B, "multiplayer-after-mp")       # MULTIPLAYER, cursor on SPLIT SCREEN
    r.press(B, "main-after-mp")              # main menu, cursor on MULTIPLAYER
    r.comment("SETTINGS: AUDIO's and CONTROLS' items past both ends, back to the defaults")
    r.press(DOWN)                            # SETTINGS
    r.press(A, "settings")
    r.press(DOWN)                            # AUDIO
    r.press(A, "options")
    for low, high, default in ((0, 15, 12), (0, 15, 12)):
        r.presses(RIGHT, high - default + 1)
        r.presses(LEFT, high - low + 1)
        r.presses(RIGHT, default - low)
        r.press(DOWN)
    r.press(B, "settings-after-audio")       # SETTINGS, cursor on AUDIO
    r.press(DOWN)                            # CONTROLS
    r.press(A)
    r.press(RIGHT); r.press(LEFT); r.press(A); r.press(A, "options-controls")
    r.press(DOWN)
    for k in range(2):
        r.presses(RIGHT, 9 - 5 + 1)
        r.presses(LEFT, 9 - 1 + 1)
        r.presses(RIGHT, 5 - 1)
        if not k:
            r.press(DOWN)
    r.press(B)                               # SETTINGS
    r.press(B)                               # main menu
    r.press(B, "title-after-options")
    r.wait(4)
    r.comment("every listed episode started; every skill used")
    games = max(len(rows), SKILLS)
    order = [SKILL_DEFAULT] + [s for s in range(SKILLS) if s != SKILL_DEFAULT]
    for k in range(games):
        row = k % len(rows)
        r.comment(f"episode {rows[row]} ({cart['maps'][row]}) skill {order[k % SKILLS]}")
        r.new_game(row, order[k % SKILLS], "episodes" if not k else None)
        r.walk(60, shot=f"play-{k}-{cart['maps'][row]}")
        r.quit(f"title-{k}")
    loads = 0
    for row, tag in ((0, "a"), (1, "b")):
        r.comment(f"saves on {cart['maps'][row]}: slots 0 and 1, loaded from the main menu and from the pause menu")
        r.new_game(row)
        r.walk(60)
        r.save(0, f"{tag}0")
        r.press(B)                           # resume
        r.wait(4)
        r.walk(60, 40, 60)
        r.save(1, f"{tag}1")
        r.presses(DOWN, 3)                   # QUIT TO TITLE
        r.press(A)
        r.wait(4)
        r.press(START)
        r.press(DOWN)                        # LOAD GAME
        r.press(A, f"load-slots-{tag}")
        r.press(A, f"loading-{tag}0")
        r.wait(4)
        r.walk(30, shot=f"loaded-{tag}0")
        r.load_from_pause(1, f"{tag}1")
        r.walk(30, shot=f"loaded-{tag}1")
        r.quit()
        loads += 2
    r.comment(f"{cart['maps'][1]}'s slot 0 loaded over a game of {cart['maps'][0]} from the pause menu")
    r.new_game(0)
    r.walk(30)
    r.load_from_pause(0, "b0-over-a")
    r.walk(30, shot="loaded-b0-over-a")
    r.quit("end-title")
    loads += 1
    r.wait(12)
    playable = ",".join(str(e) for e in rows)
    head = [
        "# SPDX-License-Identifier: MIT",
        f"# The {cart['title']} cart's front end (the two-cart set, tools/cook/carts.py),",
        "# every path a player can take from the pad, on an erased medium. Written by",
        f"# test/run/menu-route.py {name} (its docstring says what the scene does). Run with",
        f"# the cart's pack (n64_pack --cart {name}, docs/formats/n64-pack.md section 5):",
        "#   B64_GAME=blood ROUTE_PAD=4096 B64_PACK=<cart pack> ARES_TIMEOUT=9000",
        "#   ARES_EXPANSION_PAK=false test/run/scene.sh --ares -j 1 --checks test/run/m5-checks.py",
        f"#   --checks test/run/menu-checks.py test/scenes/cartset-{name}-menu.route",
        "# (under the harness ares starts from an erased FlashRAM unless ARES_FLASH_IN",
        "# names an image, and ARES_FLASH_OUT gets the medium at the scene's end; on the",
        "# host a fresh B64_SAVE_FILE). Its medium is cartset-other-saves.route's input",
        "# on the other cart.",
        f"scene cartset-{name}-menu", "start boot", "map e1m1", f"ticks {r.t}", "seed 0", "game blood front",
        "observe pools", "observe front", f"observe front-paths {playable} {cart['absent']}", "observe res-miss",
        "observe log '^snd-music: .* playing=0 paused=0$'", f"observe saves {loads}",
    ]
    return "\n".join(head + r.lines) + "\n"


def other():
    r = Route()
    r.lines.append("at 16 shot title")
    r.press(START)
    r.press(DOWN)
    r.press(A, "load-slots")
    r.press(A, "slot0-chosen")
    r.press(DOWN)
    r.press(A, "slot1-chosen")
    r.wait(30)
    r.press(B)
    r.press(B, "back-at-title")
    r.wait(12)
    head = [
        "# SPDX-License-Identifier: MIT",
        "# The two-cart set's save refusal (tools/cook/carts.py): run on one cart with",
        "# the medium the other cart's menu scene left (both slots its saves). The load",
        "# list shows both as OTHER CART and A loads nothing. Written by",
        "# test/run/menu-route.py other. Run on either cart's pack, with the other",
        "# cart's medium: ARES_FLASH_IN naming the image that scene's ARES_FLASH_OUT",
        "# wrote (ares), or its B64_SAVE_FILE (host):",
        "#   B64_GAME=blood ROUTE_PAD=4096 B64_PACK=<cart pack> ARES_EXPANSION_PAK=false",
        "#   test/run/scene.sh --ares -j 1 --checks test/run/m5-checks.py",
        "#   --checks test/run/menu-checks.py test/scenes/cartset-other-saves.route",
        "scene cartset-other-saves", "start boot", "map e1m1", f"ticks {r.t}", "seed 0", "game blood front",
        "observe pools", "observe front", "observe other-cart 2",
    ]
    return "\n".join(head + r.lines) + "\n"


def main(argv):
    if len(argv) != 1 or argv[0] not in (*CARTS, "other"):
        raise SystemExit(__doc__)
    name = argv[0]
    path = ROOT / "test/scenes" / ("cartset-other-saves.route" if name == "other" else f"cartset-{name}-menu.route")
    path.write_text(other() if name == "other" else menu(name))
    print(f"menu-route: {path}")


if __name__ == "__main__":
    main(sys.argv[1:])
