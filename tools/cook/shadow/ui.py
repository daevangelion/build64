# SPDX-License-Identifier: MIT
"""Shadow Warrior's UI section (docs/formats/n64-ui.md, version 2) for the
three carts: docs/specs/sw-ui.md 5's mapping with the version 2 features
Main's rulings of section 10 close (G3 cursor, G4 header, G5 list origins,
G6 a font per screen, G7 skipped characters, G8 the end-of-level screen,
G9 the logo, G11 the centred message line, G12 menu sounds and the skill
voices, G13 the loading screen, G14 episode subtitles, G16 long strings),
each edition's title, subtitles and times, and Twin Dragon's own episode
and level names (from dragon/README.TXT's "BUILD Equivalents", the add-on's
map names; the episode named as the add-on's program names it).

Positions are the original's 320 x 200 ones (sw-ui.md 1) with y x 1.2 for
text on the 320 x 240 top layer (5.4). glyph_tiles() gives the tiles to
add to the cart's tile set before it is cooked; logo_animation() the logo
screen's cutscene row; section() the section."""
import re
import types

import numpy as np

from .. import n64_ui, src_art, src_pal
from ..n64_ui import CENTRE, HUD_TOP, LEFT, VIEW
from ..strict import need

# 5.1: (first glyph tile, spacing) of format fonts 0 menu, 1 large, 2 small.
MENU, LARGE, SMALL = 0, 1, 2
FONTS = ((5263, 0), (5525, 1), (2929, 0))
SPACE = (4, 9, 4)                 # each font's blank space glyph, pixels
TRANSPARENT = 255


def _source(font, c):
    """The game tile drawn for character c (33..126) in a format font, or
    None (sw-ui.md 2, 5.1)."""
    if font == MENU:
        return 4608 + c - 33
    if font == SMALL:
        return 2930 + c - 33
    if ord("0") <= c <= ord("9"):
        return 3732 + c - ord("0")
    if ord("A") <= c <= ord("Z"):
        return 3706 + c - ord("A")
    if ord("a") <= c <= ord("z"):
        return 3706 + c - ord("a")
    return None


def glyph_tiles(tiles):
    """{tile number: src_art.Tile} the cart's tile set gains: per font its
    blank space glyph and the copies of the game's glyphs (the small font's
    glyphs 1..94 are the game's tiles in place). Every number must be
    empty in the game's tiles."""
    out = {}
    for font, (first, _) in enumerate(FONTS):
        blank = np.full((1, SPACE[font]), TRANSPARENT, np.uint8)
        out[first] = src_art.Tile(first, SPACE[font], 1, src_art.picanm(0), blank)
        if font == SMALL:
            continue
        for c in range(33, 127):
            source = _source(font, c)
            if source is None:
                continue
            t = tiles[source]
            out[first + c - 32] = src_art.Tile(first + c - 32, t.width, t.height, src_art.picanm(0), t.pixels)
    taken = sorted(n for n in out if n in tiles and tiles[n].width * tiles[n].height)
    need(not taken, "UI glyph tiles over the game's tiles", taken)
    return out


# 5.2, 1.2 (tile, x, y, shade, pal, layer, stat, zoom[, flags]) in the layer's 320 x 200 units.
FULL = 2 | 8 | 16 | 64
CORNER = 2 | 8 | 16
PICTURES = {
    "TITLE": (2324, 0, 0, 0, 0, VIEW, FULL, 65536),
    "MENU": (2324, 0, 0, 20, 0, VIEW, FULL, 65536),
    "BANNER": (2427, 10, 2, 2, 0, VIEW, CORNER, 65536),
    "DIM": (-1, 0, 0, 0, 0, VIEW, 0, 65536),
}
CURSOR = 2870                     # 1.3: frames 2870..2884 by its picanm
EXT_PICTURES = {
    "HEADER": (2366, 160, 15, 2, 0, VIEW, 2 | 8, 65536, 0),                          # 1.2, G4
    # 1.3, G3: centred at (row x - 16, row top + 4 x 1.2), half size, animated
    "CURSOR": (CURSOR, -16, 5, 2, 0, HUD_TOP, 2 | 8, 32768, n64_ui.ANIMATED),
    "LOADING": (2324, 0, 0, 20, 0, VIEW, FULL, 65536, 0),                           # 1.5, G13
    "STATS": (5120, 0, 0, 0, 0, VIEW, FULL, 65536, 0),                              # 1.6, G8
    "FIGURE": (5121, 158, 86, 0, 0, VIEW, FULL, 65536, 0),                          # 1.6, G8
}
PX = {name: len(n64_ui.PICTURES) + i for i, name in enumerate(n64_ui.EXT_PICTURES)}
# Styles (font, shade, pal, flags, pulse amplitude, clock shift), 1.4, 2: the
# large font with pal 0 (its rows not recoloured: the cursor marks the row),
# the menu font white (pal 16) or red (pal 19).
STYLES = {
    "BANNER": (LARGE, 0, 0, 0, 0, 0),
    "ITEM": (LARGE, 0, 0, 0, 0, 0),
    "SELECT": (LARGE, 0, 0, 0, 0, 0),
    "OFF": (LARGE, 20, 0, 0, 0, 0),
    "DETAIL": (MENU, 1, 16, 0, 0, 0),
    "BUSY": (MENU, 1, 16, 0, 0, 0),
    "PROMPT": (MENU, 1, 19, n64_ui.BLINK, 0, 6),
    "MESSAGE": (MENU, 0, 0, 0, 0, 0),
}
EXT_STYLES = {
    "ALT_ITEM": (MENU, 0, 16, 0, 0, 0),
    "ALT_SELECT": (MENU, 0, 16, 0, 0, 0),
    "ALT_OFF": (MENU, 20, 16, 0, 0, 0),
    "SUBTITLE": (MENU, 1, 16, 0, 0, 0),
    "HEADLINE": (MENU, 1, 19, 0, 0, 0),
    "TEXT": (MENU, 1, 16, 0, 0, 0),
}
ST = {name: i for i, name in enumerate(n64_ui.STYLES + n64_ui.EXT_STYLES)}
# 5.4, screen pixels of the 320 x 240 top layer (the original's y x 1.2).
# The save slots (2 on the cart): the number left of the text (the cursor
# left of it), the detail line under it (the original lists 10 slots 13
# apart without numbers, G10).
LAYOUT = {
    "PROMPT_Y": 216, "BANNER_Y": 6, "BANNER_W": 280,
    "ITEM_X": 160, "ITEM_Y": 55, "ITEM_STEP": 19, "ITEM_ROWS": 7,
    "OPT_LABEL_X": 30, "OPT_VALUE_X": 290,
    "SLOT_Y": 34, "SLOT_STEP": 26, "SLOT_NUM_X": 30, "SLOT_TEXT_X": 42, "SLOT_DETAIL_DY": 11,
    "NOTE_Y": 204,
    "STAT_Y": 60, "STAT_STEP": 24, "STAT_LABEL_X": 60, "STAT_VALUE_X": 200, "STAT_PROMPT_Y": 222,
    "BUSY_Y": 204,
    "MSG_X": 160, "MSG_Y": 48, "MSG_LINES": 1, "MSG_TIME": 360,       # 1.8: one line, centred (G11), 3 s
    "MSG_SHADE_TOP": 0, "MSG_SHADE_STEP": 0, "MSG_SHADE_SPREAD": 0,
    "TITLE_Y": -1,
}
LOGO_TIME = 600                   # 1.1: up to 5 s
SEQ_IDLE, SEQ_MOVES = 0, 1
EXT_LAYOUT = {"MSG_ALIGN": 1, "LOGO_TIME": LOGO_TIME, "FIGURE_IDLE": SEQ_IDLE, "FIGURE_MOVES": SEQ_MOVES,
              "FIGURE_MOVE_COUNT": 3}
# 5.5: the original's texts, else this project's in its style.
STRINGS = {
    "PRESS_START": "Press Start", "MAIN": "Main Menu", "NEW_GAME": "New Game", "LOAD_GAME": "Load Game",
    "SAVE_GAME": "Save Game", "SETTINGS": "Settings", "RESUME": "Resume", "QUIT": "Quit", "EPISODE": "Episode",
    "SKILL": "Skill", "PAUSED": "Game Paused", "EMPTY": "Empty", "DAMAGED": "Damaged", "NO_MEDIUM": "No Save Medium",
    "SAVING": "Saving...", "LOADING": "Loading...", "SAVED": "Saved", "SAVE_FAILED": "Save Failed",
    "LOAD_FAILED": "Load Failed", "FX": "Sound Volume", "MUSIC": "Music Volume", "CONTROLS": "Controls",
    "TURN": "Turn Speed", "LOOK": "Look Speed", "STANDARD": "Standard", "SWAPPED": "Swapped", "KILLS": "Kills:  ",
    "SECRETS": "Secrets:  ", "TIME": "Your Time:  ", "UNUSED_E": "E", "UNUSED_M": "M", "OF": " / ",
    "MULTIPLAYER": "Network Game", "MODE": "Game Type", "COOP": "Cooperative", "BLOODBATH": "WangBang",
    "TEAMS": "Team Play", "PLAYERS": "Players", "MAP": "Level", "MONSTERS": "Monsters", "NONE": "No Monsters",
    "ON": "On", "RESPAWN": "Respawn", "WEAPONS": "Weapons", "ITEMS": "Items", "NO_RESPAWN": "No Respawn",
    "PERMANENT": "Permanent", "MARKERS": "Markers", "SPAWN": "Spawn", "RANDOM": "Random",
    "NEAR_WEAPONS": "Near Weapons", "AWAY": "Away From Enemies", "FF": "Hurt Teammate", "OFF": "Off",
    "KEYS": "Keys", "LOST": "Lost", "KEPT": "Kept", "SHARED": "Shared", "FRAG_LIMIT": "Kill Limit",
    "TIME_LIMIT": "Time Limit", "MINUTES": " Minutes", "START": "Start Game", "PLAYER": "Player ",
    "READY": "Ready", "NO_PAD": "No Controller", "MATCH_OVER": "MULTIPLAYER TOTALS", "FRAGS": "KILLS",
    "DEATHS": "DEATHS", "RED": "Red", "BLUE": "Blue", "AGAIN": "Start: Again   B: Quit",
    "TITLE": "Shadow Warrior", "OTHER_CART": "Other Cart",
    "TEXTURES": "Textures", "SMOOTH": "Smooth", "SHARP": "Sharp", "EDGE": "Screen Edge",
    "SAVE_TOO_LARGE": "Save Too Large",
    "JOIN_SERVER": "Join Server", "ADDRESS": "Address", "NAME": "Name", "CONNECT": "Connect",
    "DISCONNECT": "Disconnect", "ONLINE": "Online", "DROP_PACKS": "Drop Packs",
    "BROWSER": "Server Browser", "REFRESH": "Refresh", "SEARCHING": "Searching...",
    "NO_SERVERS": "No Servers Found", "NO_REPLY": "No Reply", "OTHER_VERSION": "Other Version",
    "PC_ONLY": "PC Only", "MS": " ms",
    "SPLIT_SCREEN": "Split Screen", "NO_LINK": "No Network Link", "VIDEO": "Video", "AUDIO": "Audio",
    "LAYOUT": "Layout", "RESOLUTION": "Resolution", "CROSSHAIR": "Crosshair",
    "CROSSHAIR_SIZE": "Crosshair Size",
    "XHAIR_ORIGINAL": "Original", "XHAIR_WHITE": "White", "XHAIR_CONTRAST": "Contrast",
    "XHAIR_NORMAL": "Normal", "XHAIR_LARGE": "Large", "XHAIR_XL": "XL",
}
# 4.4, 1.5; the original's prompt names the PC's space bar.
EXT_STRINGS = {"COMPLETED": "Completed", "BEST_TIME": "3D Realms Best Time:  ", "PAR_TIME": "Par Time:  ",
               "ENTERING": "ENTERING", "CONTINUE": "Press START to continue", "TIME_SEP": " : "}
# Menus (header picture, cursor picture, flags, item, select, off and subtitle
# styles, x, y, step, value x, subtitle dy): 1.2, 1.4 (G3 to G6, G14).
_PLACED, _LEFT = n64_ui.MENU_PLACED, n64_ui.MENU_LEFT
_LARGE_ROWS = (ST["ITEM"], ST["SELECT"], ST["OFF"], ST["SUBTITLE"])
_MENU_ROWS = (ST["ALT_ITEM"], ST["ALT_SELECT"], ST["ALT_OFF"], ST["SUBTITLE"])
# screens not in the original: the menu font, the selected row red (no cursor at an 11-pixel step)
_PLAIN_ROWS = (ST["ALT_ITEM"], ST["HEADLINE"], ST["ALT_OFF"], ST["SUBTITLE"])
_ROOT = (PX["HEADER"], PX["CURSOR"], _PLACED | _LEFT, *_LARGE_ROWS, 55, 38, 20, 0, 0)
MENUS = {
    "MAIN": _ROOT, "PAUSE": _ROOT, "NET_PAUSE": _ROOT,
    "EPISODE": (-1, PX["CURSOR"], _PLACED | _LEFT | n64_ui.MENU_SUBTITLES, *_LARGE_ROWS, 30, 55, 38, 0, 20),
    "SKILL": (-1, PX["CURSOR"], _PLACED | _LEFT, *_LARGE_ROWS, 30, 55, 19, 0, 0),
    # MULTIPLAYER and SETTINGS (architecture D29): short lists as the skill list
    "MULTI": (-1, PX["CURSOR"], _PLACED | _LEFT, *_LARGE_ROWS, 30, 55, 19, 0, 0),
    "SETTINGS": (-1, PX["CURSOR"], _PLACED | _LEFT, *_LARGE_ROWS, 30, 55, 19, 0, 0),
    "OPTIONS": (-1, PX["CURSOR"], _PLACED | _LEFT | n64_ui.MENU_VALUES_LEFT, *_MENU_ROWS, 30, 36, 12, 150, 0),
    "LOAD": (-1, PX["CURSOR"], 0, *_MENU_ROWS, 0, 0, 0, 0, 0),
    "SAVE": (-1, PX["CURSOR"], 0, *_MENU_ROWS, 0, 0, 0, 0, 0),
    **{name: (-1, -1, 0, *_PLAIN_ROWS, 0, 0, 0, 0, 0) for name in ("MP", "JOIN", "MATCH_END", "SERVER", "BROWSER")},
}
# 1.5 and 1.6 (screen, style, align, field, x, y, label).
LINES = [
    (n64_ui.LINE_LOADING, ST["TEXT"], CENTRE, "NONE", 160, 204, "ENTERING"),
    (n64_ui.LINE_LOADING, ST["TEXT"], CENTRE, "LEVEL", 160, 216, None),
    (n64_ui.LINE_STATS, ST["HEADLINE"], CENTRE, "LEVEL", 160, 24, None),
    (n64_ui.LINE_STATS, ST["HEADLINE"], CENTRE, "NONE", 160, 36, "COMPLETED"),
    (n64_ui.LINE_STATS, ST["TEXT"], LEFT, "TIME", 60, 60, "TIME"),
    (n64_ui.LINE_STATS, ST["TEXT"], LEFT, "BEST", 40, 84, "BEST_TIME"),
    (n64_ui.LINE_STATS, ST["TEXT"], LEFT, "PAR", 40, 108, "PAR_TIME"),
    (n64_ui.LINE_STATS, ST["TEXT"], LEFT, "SECRETS", 60, 132, "SECRETS"),
    (n64_ui.LINE_STATS, ST["TEXT"], LEFT, "KILLS", 60, 156, "KILLS"),
    (n64_ui.LINE_STATS, ST["HEADLINE"], CENTRE, "NONE", 160, 222, "CONTINUE"),
]
# 3: menu sounds as listener sounds (sw-audio.md 3.1: full level, priority
# 100 in the menus) at their entries' pitch ranges; the skill voices; 1.6's
# cues of the figure's moves (indices from len(n64_ui.SOUNDS)).
LEVEL, PRIORITY = 255, 100
CUE_PUNCH, CUE_KICK, CUE_GRAB = 12, 13, 14
SOUNDS = {
    "MOVE": ("THROW.VOC", -100, 100, LEVEL, PRIORITY), "CHOOSE": ("SWRDSTR1.VOC", -200, 200, LEVEL, PRIORITY),
    "BACK": ("SWRDSTR1.VOC", -200, 200, LEVEL, PRIORITY), "CLOSE": ("STRCLNK.VOC", 0, 0, LEVEL, PRIORITY),
    "SKILL0": ("GHOP07.VOC", 0, 0, LEVEL, PRIORITY), "SKILL1": ("NOFEAR01.VOC", 0, 0, LEVEL, PRIORITY),
    "SKILL2": ("WWANG11.VOC", 0, 0, LEVEL, PRIORITY), "SKILL3": ("NOPAIN.VOC", 0, 0, LEVEL, PRIORITY),
    CUE_PUNCH: ("SWYELL06.VOC", 0, 0, LEVEL, PRIORITY), CUE_KICK: ("SWYELL05.VOC", 0, 0, LEVEL, PRIORITY),
    CUE_GRAB: ("JG2001.VOC", 0, 0, LEVEL, PRIORITY),
}
# 1.6: the figure stands (5121, 5122, 5123, 5122, 50 units each); a move:
# punch 5121 + 0..12 at 8 then 5121 + 14 for 90, kick the same from 5136,
# grab 5151 + 0..9 at 20 then 5151 + 9 for 90; the third frame sounds.
SEQUENCES = [
    (None, None, [(5121, 50), (5122, 50), (5123, 50), (5122, 50)]),
    (2, CUE_PUNCH, [(5121 + k, 8) for k in range(13)] + [(5121 + 14, 90)]),
    (2, CUE_KICK, [(5136 + k, 8) for k in range(13)] + [(5136 + 14, 90)]),
    (2, CUE_GRAB, [(5151 + k, 20) for k in range(10)] + [(5151 + 9, 90)]),
]
TITLES = {"sw": "Shadow Warrior", "td": "Twin Dragon", "wt": "Wanton Destruction"}
# 4.2: the episodes' subtitles by the game's episode index. Twin Dragon's
# game table opens with the add-on's own episode, which the game names
# "Twin Dragon" (measured: the TD cart's episode list, host, sw-front-ep2):
# SW's second subtitle (sw-ui.md 4.2 proposal).
SUBTITLES = {"sw": ("Four levels (Shareware Version)", "Eighteen levels (Full Version Only)"),
             "wt": ("Four levels (Shareware Version)", "Twelve levels (Full Version Only)"),
             "td": ("Eighteen levels (Full Version Only)",)}
# 4.3: best and par times in seconds by map (SW and WT; none known for Twin Dragon's maps).
TIMES = {"$bullet": (55, 300), "$dozer": (299, 480), "$shrine": (196, 600), "$woods": (426, 960),
         "$whirl": (330, 600), "$tank": (106, 240), "$boat": (116, 240), "$garden": (66, 120),
         "$outpost": (83, 180), "$hidtemp": (125, 250), "$plax1": (392, 720), "$bath": (600, 600),
         "$airport": (179, 360), "$refiner": (160, 300), "$newmine": (168, 360), "$subbase": (122, 240),
         "$rock": (198, 360), "$yamato": (698, 1200), "$seabase": (307, 600), "$volcano": (555, 1200),
         "$shore": (238, 480), "$auto": (247, 480), "tank": (600, 600), "$dmwoods": (600, 600),
         "$dmshrin": (600, 600), "$rush": (600, 600), "shotgun": (600, 600), "$dmdrop": (600, 600)}
TD_README = "README.TXT"
CARTS = {"sw": 0, "td": 0, "wt": 0}   # the format's cart ids name Blood's carts only (sw-ui.md 5.5)
LOGO_TILE, LOGO_PALETTE = 2325, "3DREALMS.PAL"


def td_level_names(readme):
    """[(map directory name, title)] of dragon/README.TXT's "BUILD
    Equivalents": `Title----$name.map` per line."""
    text = readme.decode("latin-1")
    need("- BUILD Equivalents -" in text, "README.TXT: no BUILD Equivalents")
    rows = []
    for line in text.split("- BUILD Equivalents -", 1)[1].splitlines():
        m = re.fullmatch(r"(\S.*?)-{3,}(\S+)\.map\s*", line, re.I)
        if m:
            rows.append((m[2].lower(), m[1].strip()))
    need(rows, "README.TXT: no level names")
    return rows


def names(game, data):
    """The name table (n64-ui.md 6.3): the episodes' subtitles, the levels'
    best and par times, Twin Dragon's level names (its episode the game
    names), and the match-only episodes: the game's episodes after the
    edition's single-player ones (sw-ui.md 4.2: those SUBTITLES gives; the
    game's Multiplayer episode, on the shareware with the shareware's maps)."""
    out = [(n64_ui.NAME_SUBTITLE, e, text, None, None, None) for e, text in enumerate(SUBTITLES[game])]
    out.append((n64_ui.NAME_MATCH_ONLY, len(SUBTITLES[game]), None, None, None, None))
    titles = {}
    if game == "td":
        titles = dict(td_level_names((data.root / "dragon" / TD_README).read_bytes()))
    times = {} if game == "td" else TIMES
    for name in sorted(set(titles) | set(times)):
        best, par = times.get(name, (None, None))
        out.append((n64_ui.NAME_LEVEL, 0, titles.get(name), name, best, par))
    return out


def logo_animation(tiles, palette):
    """The logo screen (1.1, G9) as a one-frame cutscene row: tile 2325 with
    3DREALMS.PAL's colours (`palette`, the file's bytes), its 200 rows
    stretched to the 240 of the screen (row r shows source row r x 200 /
    240), as the original's scaled draw."""
    tile = tiles[LOGO_TILE]
    need((tile.width, tile.height) == (320, 200), "logo tile 2325 is not 320 x 200")
    frame = np.ascontiguousarray(tile.pixels[(np.arange(240) * 200) // 240])
    need(len(palette) >= 768, f"{LOGO_PALETTE}: short")
    colours = src_pal.widen6(np.frombuffer(palette[:768], np.uint8).reshape(256, 3))
    return types.SimpleNamespace(frames=[frame], palette=colours, rate=1)


def tile_pals():
    """{tile: pals} the section draws (the store judges each tile under them)."""
    out = {}
    pictures = list(PICTURES.values()) + list(EXT_PICTURES.values())
    for tile, _x, _y, _shade, pal, *_rest in pictures:
        if tile >= 0:
            out.setdefault(tile, set()).add(pal)
    for k in range(15):
        out.setdefault(CURSOR + k, set()).add(0)
    for _cue, _sound, rows in SEQUENCES:
        for tile, _units in rows:
            out.setdefault(tile, set()).add(0)
    styles = {**STYLES, **EXT_STYLES}
    for font, (first, _) in enumerate(FONTS):
        pals = {s[2] for s in styles.values() if s[0] == font} | ({17} if font == SMALL else set())
        for g in range(96):
            out.setdefault(first + g, set()).update(pals or {0})
    return out


def section(tiles, game, data, logo_row=None):
    """The section (bytes, report) from the cart's tile dict with
    glyph_tiles() in it; logo_row: the cutscene row of logo_animation(),
    None when the cart has no cutscene section (no logo screen)."""
    strings = tuple((name, TITLES[game] if name == "TITLE" else STRINGS[name]) for name, _ in n64_ui.TEXTS)
    voc = data.files(game, ".VOC")
    missing = sorted({s[0] for s in SOUNDS.values()} - set(voc))
    need(not missing, "UI sounds not in the game's files", missing)
    layout = dict(EXT_LAYOUT, LOGO_CUT=-1 if logo_row is None else logo_row)
    ext = {"pictures": EXT_PICTURES, "styles": EXT_STYLES, "layout": layout, "strings": EXT_STRINGS,
           "font_flags": {LARGE: n64_ui.SKIPS}, "menus": MENUS, "names": names(game, data), "sounds": SOUNDS,
           "lines": LINES, "sequences": SEQUENCES}
    return n64_ui.build([tiles], PICTURES, STYLES, LAYOUT, strings, FONTS, CARTS[game], ext)
