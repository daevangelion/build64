#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Online play left, then local play in the same session (docs/design/net.md
7.4): the front-end scenes test/scenes/net-qw-leave-*.route, written from the
front end's menu rules (test/run/menu-route.py: each press down 2 ticks,
presses 8 apart). Main menu rows: NEW GAME, LOAD GAME, MULTIPLAYER, SETTINGS;
MULTIPLAYER's: SPLIT SCREEN, ONLINE (selectable when the SummerCart64
answers, ARES_SC64=1, or on the host when B64_NET_UDP or B64_NET_SOCKET
names a link; MULTIPLAYER opens with its cursor where it was left).
"JOIN SERVER" below is MULTIPLAYER, ONLINE.

    test/run/net-leave-route.py

disconnect: a local game saved to slot 0 and quit; JOIN SERVER, played,
  DISCONNECT from the online menu; LOAD GAME slot 0; NEW GAME episode 2; JOIN
  SERVER again, DISCONNECT; NEW GAME episode 3. Every local entry after a
  session: a load and two new games (four map loads after online play).
drop: JOIN SERVER, then nothing until the server is gone (it ends, or it is
  killed and the client gives up after 15 s): the client drops to the title
  with the reason; B clears it; NEW GAME episode 1, walked, quit; NEW GAME
  episode 2.
join: JOIN SERVER at once, played, DISCONNECT, NEW GAME episode 1, walked,
  quit: the start orders' scene (test/run/net.sh NET_ORDER: the bridge or
  the server started after the client).
Run by test/run/net-qw.py leave (host) and test/run/net.sh host|ares with
NET_ROUTE.

The cart's JOIN SERVER opens the SERVER BROWSER (docs/specs/net-master.md 3),
so the cart scenes are net-qw-leave-*-cart: after JOIN SERVER they wait for
the list and press A on its first row (the bridge's --server). The host's
test clients, given the server's address, join at once.
"""
import pathlib

ROOT = pathlib.Path(__file__).resolve().parents[2]
START, A, B, UP, DOWN = 0x1000, 0x8000, 0x4000, 0x0800, 0x0400


class Route:
    def __init__(self, browser=False):
        self.t, self.lines, self.browser, self.online_row = 20, [], browser, False

    def press(self, bits):
        self.lines += [f"at {self.t} pad 0x{bits:04x} 0 0", f"at {self.t + 2} pad 0x0000 0 0"]
        self.t += 8

    def presses(self, bits, n):
        for _ in range(n):
            self.press(bits)

    def wait(self, ticks):
        self.t += ticks

    def walk(self, ticks, x=0, y=60):
        self.lines.append(f"at {self.t} pad 0x0000 {x} {y}")
        self.t += ticks
        self.lines.append(f"at {self.t} pad 0x0000 0 0")
        self.t += 2

    def comment(self, text):
        self.lines.append(f"# {text}")

    def new_game(self, row):
        self.press(START)
        self.press(A)
        self.presses(DOWN, row)
        self.press(A)
        self.press(A)            # the default skill
        self.wait(30)

    def quit(self):
        self.press(START)
        self.wait(4)
        self.press(UP)           # the pause root's cursor wraps to QUIT TO TITLE
        self.press(A)
        self.wait(20)

    def join(self):
        self.press(START)
        self.presses(DOWN, 2)    # MULTIPLAYER
        self.press(A)
        if not self.online_row:  # the first time: the cursor on SPLIT SCREEN
            self.press(DOWN)
            self.online_row = True
        self.press(A)            # ONLINE

    def pick(self, ticks=150):
        """The cart: the server browser's first row, once its list is in."""
        if self.browser:
            self.wait(ticks)
            self.press(A)

    def play_online(self):
        self.wait(150)           # LOADING, the join (ares loads the map slowly)
        self.walk(120)
        self.walk(40, 50, 0)
        self.lines.append(f"at {self.t} pad 0x2000 0 0")   # Z: fire
        self.t += 20
        self.walk(120)

    def disconnect(self):
        self.press(START)        # the online menu: RESUME, DISCONNECT
        self.wait(4)
        self.press(DOWN)
        self.press(A)
        self.wait(20)


def disconnect(browser):
    r = Route(browser)
    r.comment("a local game, saved to slot 0, quit to the title")
    r.new_game(0)
    r.walk(60)
    r.press(START)
    r.wait(4)
    r.press(DOWN)                # SAVE GAME
    r.press(A)
    r.press(A)                   # slot 0
    r.wait(294)
    r.press(A)                   # clears the result line
    r.press(B)                   # the pause root, cursor on SAVE GAME
    r.presses(DOWN, 3)           # QUIT TO TITLE
    r.press(A)
    r.wait(20)
    r.comment("JOIN SERVER, played, DISCONNECT")
    r.join()
    r.pick()
    r.play_online()
    r.disconnect()
    r.comment("LOAD GAME slot 0 from the main menu, walked, quit")
    r.press(START)
    r.press(DOWN)                # LOAD GAME
    r.press(A)
    r.press(A)                   # slot 0
    r.wait(30)
    r.walk(60)
    r.quit()
    r.comment("NEW GAME episode 2, walked, quit")
    r.new_game(1)
    r.walk(90)
    r.quit()
    r.comment("JOIN SERVER again (the link opened afresh), DISCONNECT")
    r.join()
    r.pick()
    r.play_online()
    r.disconnect()
    r.comment("NEW GAME episode 3, walked, quit")
    r.new_game(2)
    r.walk(90)
    r.quit()
    return r, ("(?s)^ui: save snapshot .*^qw-client: state=PLAYING.*^ui: online end dropped=0 .*^ui: load done slot=0 "
               ".*^ui: new game episode=1 .*^qw-client: state=PLAYING.*^ui: online end dropped=0 "
               ".*^ui: new game episode=2 .*^ui: quit to title")


def drop(browser):
    r = Route(browser)
    r.comment("JOIN SERVER, played a little, then idle until the server is gone (tick 1500 at the latest)")
    r.join()
    r.pick()
    r.play_online()
    r.t = max(r.t, 1500)
    r.press(B)                   # clears the drop reason on the title
    r.comment("NEW GAME episode 1, walked, quit; NEW GAME episode 2, walked, quit")
    r.new_game(0)
    r.walk(90)
    r.quit()
    r.new_game(1)
    r.walk(90)
    r.quit()
    return r, ("(?s)^qw-client: state=PLAYING.*^ui: online end dropped=1 .*^ui: new game episode=0 .*^ui: quit to title"
               ".*^ui: new game episode=1 .*^ui: quit to title")


def join(browser):
    r = Route(browser)
    r.comment("JOIN SERVER at once (a bridge or server started later is waited for), played, DISCONNECT")
    r.join()
    if browser:
        r.pick(450)              # the list: up to 15 s of real time for the bridge
    else:
        r.wait(450)              # up to 15 s of real time for the bridge or server, then LOADING
    r.play_online()
    r.disconnect()
    r.comment("NEW GAME episode 1, walked, quit")
    r.new_game(0)
    r.walk(90)
    r.quit()
    return r, ("(?s)^qw-client: state=PLAYING.*^qw-hash: .*^ui: online end dropped=0 .*^ui: new game episode=0 "
               ".*^ui: quit to title")


HEAD = {
    "disconnect": "JOIN SERVER, DISCONNECT, then LOAD GAME and NEW GAME; JOIN again, DISCONNECT, NEW GAME",
    "drop": "JOIN SERVER until the server ends or stops answering, then two NEW GAMEs",
    "join": "JOIN SERVER at once, DISCONNECT, NEW GAME: the start orders' scene",
}


def main():
    for browser in (False, True):
        for name, make in (("disconnect", disconnect), ("drop", drop), ("join", join)):
            r, pattern = make(browser)
            scene = f"net-qw-leave-{name}" + ("-cart" if browser else "")
            where = ("# (net-qw-server-e1m1). The cart's (the server browser's first row): test/run/net.sh ares\n"
                     "# with NET_ROUTE and NET_SERVER_ROUTE=test/scenes/net-qw-server-e1m1.route." if browser else
                     "# (net-qw-server-e1m1). Host: test/run/net-qw.py leave; the cart's is\n"
                     f"# {scene}-cart.route.")
            head = [
                "# SPDX-License-Identifier: MIT",
                f"# Online play left, then local play ({HEAD[name]}).",
                "# Generated by test/run/net-leave-route.py; the server is co-op E1M1",
                where,
                f"scene {scene}",
                "start boot",
                "map e1m1",
                f"ticks {r.t + 30}",
                "seed 0",
                "game blood front",
                "pads 1",
                "observe pools",
                f"observe log '{pattern}'",
            ]
            (ROOT / "test/scenes" / f"{scene}.route").write_text("\n".join(head + r.lines) + "\n")


if __name__ == "__main__":
    main()
