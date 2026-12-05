# SPDX-License-Identifier: MIT
"""The two-cart set of the retail game (user, 2026-12-02; docs/formats/
n64-pack.md section 5): which episodes each cart carries, and what its pack
must hold.

    blood   Blood: blood.ini episodes 1-5 (The Way of All Flesh .. Dead
            Reckoning, BloodBath bb1-bb8 and dm1-dm3)
    pp-cp   Blood: Plasma Pak & Cryptic Passage: blood.ini episode 6 (Post
            Mortem) and CRYPTIC.INI episodes 1-2 (Cryptic Passage cp01-cp09,
            cpsl; Cryptic BloodBath cpbb01-cpbb04)

Maps and CD tracks come from the INI files. Tiles: a tile set no map of the
cart uses is left out whole; a set it uses is stored whole. Leaving out the
tiles that only the other cart's maps name (and no SEQ, QAV, HUD or
front-end table, oracle key record or neighbour of a tile its maps name) was
tried and failed: the game draws tile 2635, named only by E6 and BB9 data,
at the end of E4M8 (CartSplit, e4m8-end on the Blood cart: `res-miss: tile
2635`), and the data cannot show which other tiles the game names in its
code. The opacity masks, the voxel models, every sound effect, the game
resources and both INI files are kept whole: the game's level table is the
same on both carts, so episode numbers and saves mean the same; the front end
hides the episodes whose maps are not on the cart (engine/ui/ui.c).
"""
import dataclasses

from . import blood_map, n64_music


@dataclasses.dataclass(frozen=True)
class Cart:
    name: str
    ident: int           # the UI section's cart id; saves carry it (n64-ui.md 2, n64-save.md 3.1)
    look: str            # n64_ui.LOOKS
    episodes: tuple      # (game, episode number in its INI)


CARTS = {
    "blood": Cart("blood", 1, "blood", tuple(("blood", n) for n in range(1, 6))),
    "pp-cp": Cart("pp-cp", 2, "pp-cp", (("blood", 6), ("cryptic", 1), ("cryptic", 2))),
}


def levels(extract, cart):
    out = []
    for game, number in cart.episodes:
        episodes, _ = extract.game_table(game)
        episode = next((e for e in episodes if e.number == number), None)
        if episode is None:
            raise ValueError(f"cart {cart.name}: {game} has no episode {number}")
        out.extend(episode.levels)
    return out


def maps(extract, cart):
    """The cart's maps, lower case, in episode order."""
    return [level.name.lower() for level in levels(extract, cart)]


def tracks(extract, cart):
    """The CD tracks the cart's maps name (n64_music.TRACKS only)."""
    return sorted({level.track for level in levels(extract, cart)} & set(n64_music.TRACKS))


def closure(extract, cart):
    """({tile set index: every tile number of a set the cart's maps use},
    report)."""
    games = extract.games()
    mine = set(maps(extract, cart))
    used, seen = set(), set()
    for name, source, _ in blood_map.all_maps(extract):
        if name.lower() in mine:
            used.add(1 if source == "CP" else 0)
            seen.add(name.lower())
    if seen != mine:
        raise ValueError(f"cart {cart.name}: maps not in the data: {sorted(mine - seen)}")
    keep = {t: set(extract.tileset(games[t]).tiles) for t in sorted(used)}
    report = {"cart": cart.name, "tilesets": {games[t]: len(keep[t]) if t in keep else "left out" for t in range(len(games))}}
    return keep, report


@dataclasses.dataclass(frozen=True)
class Plan:
    """What n64_pack.cook takes for a cart."""
    cart: Cart
    maps: tuple
    keep: dict
    tracks: tuple
    report: dict


def plan(extract, name):
    cart = CARTS[name]
    keep, report = closure(extract, cart)
    report["tracks"] = tracks(extract, cart)
    return Plan(cart, tuple(maps(extract, cart)), keep, tuple(report["tracks"]), report)
