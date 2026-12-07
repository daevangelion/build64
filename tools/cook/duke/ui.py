# SPDX-License-Identifier: MIT
"""Duke Nukem 3D's UI section (docs/formats/n64-ui.md, version 2) for the
cart: docs/specs/duke-ui.md 5's mapping (DU below). glyph_tiles() gives the
cook-built tiles to add to the cart's tile set before it is cooked (DU 5.1
fonts, 5.2 title still, cursor frames and the figure's idle picture);
tile_pals() the pals the section draws them with; section() the section.

The cook-built tiles follow the run-time tiles 5,120-5,124 (duke-sim.md
3.3): small font 5,125-5,220, big 5,221-5,316, mini 5,317-5,412, TITLE
5,413, CURSOR 5,414-5,420, the figure's idle picture 5,421 (DU 5.1, 5.2).
Positions are the original's 320 x 200 ones, with y x 1.2 on the 320 x 240
top layer (DU 5)."""
import numpy as np

from .. import n64_ui, src_art
from ..n64_ui import CENTRE, HUD_TOP, LEFT, VIEW
from ..strict import need
from .source import RUN_TIME_TILES

TRANSPARENT = 255
FIRST = RUN_TIME_TILES[-1] + 1
SMALL, BIG, MINI = 0, 1, 2
FONTS = ((FIRST, 0), (FIRST + 96, 0), (FIRST + 192, 0))
TITLE_TILE = FIRST + 288
CURSOR_TILE = FIRST + 289         # 7 frames, copies of 2813..2819
IDLE_TILE = FIRST + 296           # the end screen's own figure: 3240's region at (199, 31), 121 x 152
LAST_TILE = IDLE_TILE
SPACE = 5                         # every font's blank space glyph (DU 2)
SMALL_FROM, MINI_FROM = 2822, 3072
SMALL_DIGIT = 8                   # DU 2: the small font's digits advance 8 (D13: 8-wide copies)
MINI_ADVANCE = 4
BIG_TILES = {**{chr(ord("A") + k): 2940 + k for k in range(26)}, **{chr(ord("0") + k): 2930 + k for k in range(10)},
             "-": 2929, ".": 3002, ",": 3003, "!": 3004, "?": 3005, ";": 3006, ":": 3007, "'": 3022}
CURSOR_FRAMES = tuple(range(2813, 2820))
CURSOR_SPEED = 3                  # picanm speed 3: frame (clock >> 3), the original's rate (DU 5.2)
ANIM_FORWARD = 2                  # picanm type bits 6-7
FIGURE_TILE, FIGURE_X, FIGURE_Y, FIGURE_W, FIGURE_H = 3240, 199, 31, 121, 152
# DU 1.1: the title 2493 and its pieces at their final zooms (tile, centre x, centre y, zoom num, den).
TITLE_PICTURE = 2493
TITLE_PIECES = ((2497, 160, 104, 60, 64), (2498, 160, 129, 30, 32), (2502, 160, 151, 30, 32))
TITLE_PALETTE = 3                 # base palette id (duke-data.md 2.3): the title's


def _tile(num, pixels, anim=None):
    pixels = np.ascontiguousarray(pixels, np.uint8)
    pixels.setflags(write=False)
    return src_art.Tile(num, pixels.shape[1], pixels.shape[0], anim or src_art.picanm(0), pixels)


def _blank(num, width):
    return _tile(num, np.full((1, width), TRANSPARENT, np.uint8))


def _width(pixels, width):
    """The glyph cropped or padded (transparent, on the right) to `width`."""
    h, w = pixels.shape
    if w >= width:
        return pixels[:, :width]
    return np.concatenate((pixels, np.full((h, width - w), TRANSPARENT, np.uint8)), axis=1)


def _glyph_source(font, c):
    """(game tile, advance or None) of character c (33..126) in a font, or
    None for a blank (DU 5.1)."""
    ch = chr(c)
    if font == SMALL:
        return SMALL_FROM + c - 33, SMALL_DIGIT if ch.isdigit() else None
    if font == MINI:
        return MINI_FROM + ord(ch.upper()) - 33, MINI_ADVANCE
    tile = BIG_TILES.get(ch.upper())
    return None if tile is None else (tile, None)


def nearest(source, target):
    """(256,) the index of `target` (6-bit RGB, 768 bytes) nearest each
    colour of `source` by the sum of squared components, colours 0..254
    (255 is the transparent index and maps to itself)."""
    s = np.frombuffer(bytes(source), np.uint8).reshape(256, 3).astype(np.int32)
    t = np.frombuffer(bytes(target), np.uint8).reshape(256, 3)[:255].astype(np.int32)
    d = ((s[:, None, :] - t[None, :, :]) ** 2).sum(axis=2)
    out = d.argmin(axis=1).astype(np.uint8)
    out[TRANSPARENT] = TRANSPARENT
    return out


def _zoomed(tile, num, den):
    """The tile's pixels scaled by num / den (nearest texel)."""
    w, h = max(1, tile.width * num // den), max(1, tile.height * num // den)
    ys = np.arange(h) * den // num
    xs = np.arange(w) * den // num
    return tile.pixels[ys][:, xs]


def title_still(tiles, colours, *, shareware=False):
    """DU 5.2's TITLE: tile 2493 with the three logo pieces drawn on it at
    their final zooms, centred (their top-left at the point less half the
    scaled size and the scaled picanm offsets), the title palette's colours
    mapped to the nearest colours of the game palette (D2)."""
    base = tiles[TITLE_PICTURE]
    need((base.width, base.height) == (320, 200), "title tile 2493 is not 320 x 200")
    picture = np.array(base.pixels)
    # The third piece is the Atomic Edition seal, absent in 1.3d.
    for num, cx, cy, zn, zd in (TITLE_PIECES[:2] if shareware else TITLE_PIECES):
        t = tiles[num]
        piece = _zoomed(t, zn, zd)
        h, w = piece.shape
        x0 = cx - (t.width // 2 + t.anim.xofs) * zn // zd
        y0 = cy - (t.height // 2 + t.anim.yofs) * zn // zd
        ys, xs = slice(max(0, y0), min(200, y0 + h)), slice(max(0, x0), min(320, x0 + w))
        part = piece[ys.start - y0:ys.stop - y0, xs.start - x0:xs.stop - x0]
        region = picture[ys, xs]
        picture[ys, xs] = np.where(part != TRANSPARENT, part, region)
    remap = nearest(colours.stored[TITLE_PALETTE], colours.stored[0])
    return remap[picture]


def glyph_tiles(tiles, colours, *, shareware=False):
    """{tile number: src_art.Tile} the cart's tile set gains (DU 5.1, 5.2).
    Every number must be free in the game's tiles."""
    out = {}
    for font, (first, _) in enumerate(FONTS):
        out[first] = _blank(first, SPACE)
        for c in range(33, 127):
            src = _glyph_source(font, c)
            num = first + c - 32
            # 1.3d has no big-font hyphen; use the font's glyphless advance.
            if src is None or (shareware and font == BIG and c == ord("-")):
                out[num] = _blank(num, SPACE)
                continue
            tile, advance = src
            t = tiles[tile]
            need(t.width * t.height, f"font {font}: glyph tile {tile} is empty")
            out[num] = _tile(num, t.pixels if advance is None else _width(t.pixels, advance))
    out[TITLE_TILE] = _tile(TITLE_TILE, title_still(tiles, colours, shareware=shareware))
    for k, frame in enumerate(CURSOR_FRAMES):
        t = tiles[frame]
        word = t.anim.raw & 0x00FFFF00
        if k == 0:
            word |= (len(CURSOR_FRAMES) - 1) | ANIM_FORWARD << 6 | CURSOR_SPEED << 24
        out[CURSOR_TILE + k] = _tile(CURSOR_TILE + k, t.pixels, src_art.picanm(word))
    figure = tiles[FIGURE_TILE].pixels[FIGURE_Y:FIGURE_Y + FIGURE_H, FIGURE_X:FIGURE_X + FIGURE_W]
    out[IDLE_TILE] = _tile(IDLE_TILE, figure)
    taken = sorted(n for n in out if n in tiles and tiles[n].width * tiles[n].height)
    need(not taken and min(out) == FIRST and max(out) == LAST_TILE, "UI tiles over the game's tiles", taken)
    return out


# DU 5.2 (tile, x, y, shade, pal, layer, stat, zoom[, flags]) in the layer's 320 x 200 units.
FULL = 2 | 8 | 16 | 64
CENTRED = 2 | 8
CENTRED_OPAQUE = 2 | 8 | 64
PICTURES = {
    "TITLE": (TITLE_TILE, 0, 0, 0, 0, VIEW, FULL, 65536),
    "MENU": (2456, 0, 0, 16, 0, VIEW, FULL, 65536),
    "BANNER": (2457, 160, 19, 16, 0, VIEW, CENTRED, 65536),
    "DIM": (-1, 0, 0, 0, 0, VIEW, 0, 65536),
}
EXT_PICTURES = {
    "HEADER": (2499, 160, 28, 0, 0, VIEW, CENTRED, 65536, 0),
    "CURSOR": (CURSOR_TILE, -21, 8, 4, 0, HUD_TOP, CENTRED, 65536, n64_ui.ANIMATED),
    "LOADING": (3281, 160, 100, 0, 0, VIEW, CENTRED_OPAQUE, 65536, 0),
    "STATS": (3240, 0, 0, 0, 0, VIEW, FULL, 65536, 0),
    "FIGURE": (IDLE_TILE, FIGURE_X, FIGURE_Y, 0, 0, VIEW, FULL, 65536, 0),
}
PX = {name: len(n64_ui.PICTURES) + i for i, name in enumerate(n64_ui.EXT_PICTURES)}
# DU 5.3 (font, shade, pal, flags, pulse amplitude, clock shift); the format's
# ALT_* styles are DU's LIST_* ones.
STYLES = {
    "BANNER": (BIG, 0, 0, 0, 0, 0),
    "ITEM": (BIG, 0, 0, 0, 0, 0),
    "SELECT": (BIG, 0, 0, 0, 0, 0),
    "OFF": (BIG, 0, 1, 0, 0, 0),
    "DETAIL": (SMALL, 0, 0, 0, 0, 0),
    "BUSY": (BIG, 0, 0, 0, 0, 0),
    "PROMPT": (SMALL, 16, 0, n64_ui.BLINK, 0, 6),
    "MESSAGE": (SMALL, 0, 0, 0, 0, 0),
}
EXT_STYLES = {
    "ALT_ITEM": (BIG, 0, 0, 0, 0, 0),
    "ALT_SELECT": (BIG, 0, 0, 0, 0, 0),
    "ALT_OFF": (BIG, 0, 1, 0, 0, 0),
    "SUBTITLE": (SMALL, 0, 0, 0, 0, 0),
    "HEADLINE": (BIG, 0, 0, 0, 0, 0),
    "TEXT": (SMALL, 0, 0, 0, 0, 0),
}
ST = {name: i for i, name in enumerate(n64_ui.STYLES + n64_ui.EXT_STYLES)}
# DU 5.4, screen pixels of the 320 x 240 top layer.
LAYOUT = {
    "PROMPT_Y": 230, "BANNER_Y": 14, "BANNER_W": 250,
    "ITEM_X": 160, "ITEM_Y": 66, "ITEM_STEP": 19, "ITEM_ROWS": 7,
    "OPT_LABEL_X": 40, "OPT_VALUE_X": 280,
    "SLOT_Y": 58, "SLOT_STEP": 14, "SLOT_NUM_X": 207, "SLOT_TEXT_X": 224, "SLOT_DETAIL_DY": 8,
    "NOTE_Y": 112,
    "STAT_Y": 82, "STAT_STEP": 12, "STAT_LABEL_X": 10, "STAT_VALUE_X": 151, "STAT_PROMPT_Y": 230,
    "BUSY_Y": 112,
    "MSG_X": 160, "MSG_Y": 0, "MSG_LINES": 1, "MSG_TIME": 396,
    "MSG_SHADE_TOP": 0, "MSG_SHADE_STEP": 0, "MSG_SHADE_SPREAD": 0,
    "TITLE_Y": -1,
}
LOGO_ROW = 0                      # LOGO.ANM, the cutscene section's first row (duke-cook.md 7)
# LOGO_TIME: its length (DU 5.4): the 64 shown frames, picture k at 10 + 9 k, ending as the last shows
# (duke-audio.md 7.2: 577; Main 2026-12-06).
LOGO_TIME = 10 + 63 * 9
SEQ_IDLE, SEQ_MOVES = 0, 1
EXT_LAYOUT = {"MSG_ALIGN": 1, "LOGO_CUT": LOGO_ROW, "LOGO_TIME": LOGO_TIME, "FIGURE_IDLE": SEQ_IDLE,
              "FIGURE_MOVES": SEQ_MOVES, "FIGURE_MOVE_COUNT": 4}
# DU 5.5: the original's text where it has one, else this project's in its
# style; the names DU does not list keep the format's words (in capitals).
STRINGS = {
    "PRESS_START": "PRESS START", "MAIN": "MAIN MENU", "NEW_GAME": "NEW GAME", "LOAD_GAME": "LOAD GAME",
    "SAVE_GAME": "SAVE GAME", "SETTINGS": "OPTIONS", "RESUME": "RESUME", "QUIT": "QUIT TO TITLE",
    "EPISODE": "SELECT AN EPISODE", "SKILL": "SELECT SKILL", "PAUSED": "GAME PAUSED", "EMPTY": "EMPTY",
    "DAMAGED": "DAMAGED", "NO_MEDIUM": "NO SAVE MEDIUM", "SAVING": "SAVING...", "LOADING": "LOADING...",
    "SAVED": "GAME SAVED", "SAVE_FAILED": "SAVE FAILED", "LOAD_FAILED": "LOAD FAILED", "FX": "SOUND VOLUME",
    "MUSIC": "MUSIC VOLUME", "CONTROLS": "CONTROLS", "TURN": "TURN SPEED", "LOOK": "LOOK SPEED",
    "STANDARD": "STANDARD", "SWAPPED": "SWAPPED", "KILLS": "Enemies Killed:", "SECRETS": "Secrets Found:",
    "TIME": "Your Time:", "OF": " / ",
    "MULTIPLAYER": "MULTIPLAYER", "MODE": "GAME TYPE", "COOP": "COOPERATIVE PLAY", "BLOODBATH": "DUKEMATCH (SPAWN)",
    "NO_RESPAWN": "DUKEMATCH (NO SPAWN)", "MAP": "LEVEL", "MONSTERS": "MONSTERS", "NONE": "NONE",
    "MARKERS": "MARKERS", "FF": "FR. FIRE", "ON": "ON", "OFF": "OFF", "START": "START GAME",
    "MATCH_OVER": "MULTIPLAYER TOTALS", "FRAGS": "KILLS", "DEATHS": "DEATHS", "AGAIN": "START: AGAIN   B: QUIT",
    "TITLE": "DUKE NUKEM 3D", "OTHER_CART": "OTHER CART",
}
EXT_STRINGS = {"COMPLETED": "COMPLETED", "BEST_TIME": "3D Realms' Time:", "PAR_TIME": "Par Time:",
               "ENTERING": "ENTERING", "CONTINUE": "PRESS ANY KEY TO CONTINUE", "TIME_SEP": ":"}
# DU 5.6 menus (header picture, cursor picture, flags, item, select, off and
# subtitle styles, x, y, step, value x, subtitle dy).
_PLACED, _LEFT, _VALUES_LEFT = n64_ui.MENU_PLACED, n64_ui.MENU_LEFT, n64_ui.MENU_VALUES_LEFT
_ROWS = (ST["ALT_ITEM"], ST["ALT_SELECT"], ST["ALT_OFF"], ST["SUBTITLE"])
_ROOT = (PX["HEADER"], PX["CURSOR"], _PLACED, *_ROWS, 160, 66, 19, 0, 0)
_PLAYERS = (-1, PX["CURSOR"], _PLACED | _LEFT | _VALUES_LEFT, *_ROWS, 36, 43, 19, 150, 0)
MENUS = {
    **{name: (-1, PX["CURSOR"], 0, *_ROWS, 0, 0, 0, 0, 0) for name in n64_ui.MENUS},
    "MAIN": _ROOT, "PAUSE": _ROOT,
    "EPISODE": (-1, PX["CURSOR"], _PLACED, *_ROWS, 160, 58, 24, 0, 0),
    "SKILL": (-1, PX["CURSOR"], _PLACED, *_ROWS, 160, 70, 23, 0, 0),
    "OPTIONS": (-1, PX["CURSOR"], _PLACED | _LEFT | _VALUES_LEFT, *_ROWS, 40, 46, 19, 240, 0),
    "MP": _PLAYERS, "NET_PAUSE": _PLAYERS,
}
# DU 5.6 lines (screen, style, align, field, x, y, label).
LINES = [
    (n64_ui.LINE_LOADING, ST["ITEM"], CENTRE, "NONE", 160, 94, "ENTERING"),
    (n64_ui.LINE_LOADING, ST["ITEM"], CENTRE, "LEVEL", 160, 122, None),
    (n64_ui.LINE_STATS, ST["HEADLINE"], CENTRE, "LEVEL", 160, 2, None),
    (n64_ui.LINE_STATS, ST["HEADLINE"], CENTRE, "NONE", 160, 22, "COMPLETED"),
    (n64_ui.LINE_STATS, ST["TEXT"], LEFT, "TIME", 10, 82, "TIME"),
    (n64_ui.LINE_STATS, ST["TEXT"], LEFT, "PAR", 10, 94, "PAR_TIME"),
    (n64_ui.LINE_STATS, ST["TEXT"], LEFT, "BEST", 10, 106, "BEST_TIME"),
    (n64_ui.LINE_STATS, ST["TEXT"], LEFT, "KILLS", 10, 136, "KILLS"),
    (n64_ui.LINE_STATS, ST["TEXT"], LEFT, "SECRETS", 10, 166, "SECRETS"),
    (n64_ui.LINE_STATS, ST["PROMPT"], CENTRE, "NONE", 160, 230, "CONTINUE"),
]
# DU 5.6 sounds by the game's sound number (duke-audio.md 7.3) with the file
# DU names for it; 12..15 the exit moves' cues. Listener requests at level
# 149 with the entry's own pitch range and priority (duke-audio.md 3.1),
# read from the compiled scripts' sound table (make duke-con's
# con-sounds.txt). Without it: priority 255 and pitch (0, 0), provisional
# (Main, 2026-12-06).
LEVEL, PRIORITY = 149, 255
CUES = (12, 13, 14, 15)
SOUNDS = {
    "MOVE": (0, "KICKHIT.VOC"), "CHOOSE": (2, "BULITHIT.VOC"), "BACK": (243, "ITEM15.VOC"),
    "SKILL0": (227, "PIECE02.VOC"), "SKILL1": (195, "LETSRK03.VOC"), "SKILL2": (107, "GETSOM1A.VOC"),
    "SKILL3": (226, "IMGOOD12.VOC"),
    **dict(zip(CUES, ((195, "LETSRK03.VOC"), (196, "READY2A.VOC"), (197, "RIPEM08.VOC"), (199, "ROCKIN02.VOC")))),
}
# DU 5.6 sequences: idle, and the four exit moves (cue on frame 1).
SEQUENCES = [(None, None, [(IDLE_TILE, 32), (3241, 32), (3242, 32), (3241, 32)])] + [
    (1, cue, [(IDLE_TILE, 80), (3243, 32), (3244, 32), (3243, 32), (IDLE_TILE, 144)]) for cue in CUES]
# DU 4.3: (3D Realms time, par time) as shown (m:ss of ticks / 26), by level; E1L7 (0:00) and E1L8 (the
# user map slot) carry none (DU 5.6 proposal); E1L9-E1L11 have no map.
TIMES = {
    "e1l1": ("0:53", "1:45"), "e1l2": ("3:21", "5:10"), "e1l3": ("3:41", "5:35"), "e1l4": ("4:40", "7:20"),
    "e1l5": ("5:00", "9:10"), "e1l6": ("2:58", "5:15"),
    "e2l1": ("1:19", "2:30"), "e2l2": ("1:26", "2:30"), "e2l3": ("2:26", "5:00"), "e2l4": ("2:14", "4:30"),
    "e2l5": ("1:26", "3:00"), "e2l6": ("1:04", "2:30"), "e2l7": ("2:15", "4:45"), "e2l8": ("4:59", "11:30"),
    "e2l9": ("2:26", "5:00"), "e2l10": ("1:19", "3:00"), "e2l11": ("0:52", "3:00"),
    "e3l1": ("1:11", "2:30"), "e3l2": ("2:18", "4:45"), "e3l3": ("1:57", "3:00"), "e3l4": ("1:46", "3:15"),
    "e3l5": ("1:04", "2:30"), "e3l6": ("1:30", "3:30"), "e3l7": ("0:55", "2:00"), "e3l8": ("1:09", "2:15"),
    "e3l9": ("1:17", "2:45"), "e3l10": ("0:10", "0:45"), "e3l11": ("1:07", "2:00"),
    "e4l1": ("1:32", "3:04"), "e4l2": ("2:00", "4:00"), "e4l3": ("1:45", "3:30"), "e4l4": ("3:16", "6:32"),
    "e4l5": ("1:01", "2:02"), "e4l6": ("1:52", "3:04"), "e4l7": ("0:42", "1:24"), "e4l8": ("1:59", "3:18"),
    "e4l9": ("2:51", "5:02"), "e4l10": ("5:25", "10:50"), "e4l11": ("2:10", "4:20"),
}
CART = 0                          # one cart (DU 5.5)


def seconds(text):
    m, s = text.split(":")
    return int(m) * 60 + int(s)


def names():
    """DU 5.6 names: one level record per map with its best and par times."""
    return [(n64_ui.NAME_LEVEL, 0, None, name, seconds(best), seconds(par)) for name, (best, par) in TIMES.items()]


def tile_pals():
    """{tile: pals} the section draws (the store judges each tile under them)."""
    out = {}
    for tile, _x, _y, _shade, pal, *_rest in (*PICTURES.values(), *EXT_PICTURES.values()):
        if tile >= 0:
            out.setdefault(tile, set()).add(pal)
    for k in range(len(CURSOR_FRAMES)):
        out.setdefault(CURSOR_TILE + k, set()).add(0)
    for _cue, _sound, rows in SEQUENCES:
        for tile, _units in rows:
            out.setdefault(tile, set()).add(0)
    styles = {**STYLES, **EXT_STYLES}
    for font, (first, _) in enumerate(FONTS):
        pals = {s[2] for s in styles.values() if s[0] == font} or {0}
        for g in range(n64_ui.GLYPHS - 1):
            out.setdefault(first + g, set()).update(pals)
    return out


def sound_records(table):
    """{SOUNDS key: (sample, low, high, level, priority)}; table: {number:
    (file, pitch start, pitch end, priority, flags)} of the compiled
    scripts, or None (the provisional values)."""
    out = {}
    for key, (number, file) in SOUNDS.items():
        if table is None:
            out[key] = (file, 0, 0, LEVEL, PRIORITY)
            continue
        need(number in table, "UI sound number not in the scripts' sound table", number)
        got, low, high, priority, _ = table[number]
        need(got == file, f"UI sound {number}: the scripts name {got}, duke-ui.md {file}")
        need(low <= high, f"UI sound {number}: pitch range {low}..{high} runs backwards (a ruling is needed)")
        out[key] = (file, low, high, LEVEL, priority)
    return out


def section(tiles, vocs, table=None, *, has_logo=True):
    """(bytes, report) of the section from the cart's tile dict with
    glyph_tiles() in it; vocs: the VOC names the cart stores; table: the
    scripts' sound table (sound_records)."""
    strings = tuple((name, STRINGS.get(name, text)) for name, text in n64_ui.TEXTS)
    missing = sorted({file for _, file in SOUNDS.values()} - set(vocs))
    need(not missing, "UI sounds the cart does not store", missing)
    layout = EXT_LAYOUT if has_logo else {**EXT_LAYOUT, "LOGO_CUT": -1, "LOGO_TIME": 0}
    ext = {"pictures": EXT_PICTURES, "styles": EXT_STYLES, "layout": layout, "strings": EXT_STRINGS,
           "menus": MENUS, "names": names(), "sounds": sound_records(table), "lines": LINES,
           "sequences": SEQUENCES}
    body, report = n64_ui.build([tiles], PICTURES, STYLES, LAYOUT, strings, FONTS, CART, ext)
    report["sound_table"] = table is not None
    return body, report
