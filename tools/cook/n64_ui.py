# SPDX-License-Identifier: MIT
"""The front end's UI section B64U (docs/formats/n64-ui.md): fonts with
their glyph advance widths, the screens' pictures, text styles, layout
numbers and the string table, read in place by code unit `front`
(engine/ui/front_*.c). Every Blood-specific number of the screens lives
here; the engine names none.

    python3 -m tools.cook.n64_ui --data EXTRACT -o FILE [--report JSON]

A look that uses the front end's optional features (n64-ui.md 6: per-menu
looks, cursor and header pictures, name overrides, menu sounds, the
loading and statistics screens' lines, a logo) passes `ext` to build():
the section is then version 2, with the extension tables after the
version 1 header. Blood's looks pass none and stay version 1.
"""
import argparse
import json
import pathlib
import struct
import sys

from . import DATA
from .blood.source import Extract

VERSION = 1
VERSION_EXT = 2
SECTION_ID = 38
LIMIT = 8192                      # the driver's resident buffer
GLYPHS = 96                       # glyph tiles per font (blood-view.md 6)
HEADER = struct.Struct(">4sHHHHHHHHHHHHI")
EXT_HEADER = struct.Struct(">12H8x")   # version 2: menus, names, sounds, lines, sequences, frames (offset, count)
FONT = struct.Struct(">HBBBBH")    # + GLYPHS width bytes
PICTURE = struct.Struct(">hhhbBBBHI")
STYLE = struct.Struct(">BbBBbBH")
MENU = struct.Struct(">bbBBBBBxhhhhhH")
NAME = struct.Struct(">BBHHHHH")
SOUND = struct.Struct(">HhhBB")
LINE = struct.Struct(">BBBBhhHH")
SEQUENCE = struct.Struct(">HBBBxH")
FRAME = struct.Struct(">HH")
VIEW, HUD_TOP = 0, 1              # eng.h ENG_2D_VIEW, ENG_2D_HUD_TOP
SHADOW, PULSE, BLINK = 1, 2, 4    # style flags
ANIMATED = 1                      # picture flag (version 2): the tile's picanm animation by the UI clock
SKIPS = 1                         # font flag (version 2): strings may hold characters the font lacks (skipped)
NONE = 0xFFFF                     # an absent text, string or time in the version 2 tables

# Ids: the order is the contract with engine/ui/front.h (PIC_*, ST_*, L_*, S_*).
PICTURES = ("TITLE", "MENU", "BANNER", "DIM")
STYLES = ("BANNER", "ITEM", "SELECT", "OFF", "DETAIL", "BUSY", "PROMPT", "MESSAGE")
LAYOUT = ("PROMPT_Y", "BANNER_Y", "BANNER_W", "ITEM_X", "ITEM_Y", "ITEM_STEP", "ITEM_ROWS", "OPT_LABEL_X",
          "OPT_VALUE_X", "SLOT_Y", "SLOT_STEP", "SLOT_NUM_X", "SLOT_TEXT_X", "SLOT_DETAIL_DY", "NOTE_Y", "STAT_Y",
          "STAT_STEP", "STAT_LABEL_X", "STAT_VALUE_X", "STAT_PROMPT_Y", "BUSY_Y",
          "MSG_X", "MSG_Y", "MSG_LINES", "MSG_TIME", "MSG_SHADE_TOP", "MSG_SHADE_STEP", "MSG_SHADE_SPREAD",
          "TITLE_Y")
STRINGS = (
    ("PRESS_START", "PRESS START"), ("MAIN", "MAIN MENU"), ("NEW_GAME", "NEW GAME"), ("LOAD_GAME", "LOAD GAME"),
    ("SAVE_GAME", "SAVE GAME"), ("SETTINGS", "SETTINGS"), ("RESUME", "RESUME"), ("QUIT", "QUIT TO TITLE"),
    ("EPISODE", "EPISODE"), ("SKILL", "DIFFICULTY"), ("PAUSED", "PAUSED"), ("EMPTY", "EMPTY"),
    ("DAMAGED", "DAMAGED"), ("NO_MEDIUM", "NO SAVE MEDIUM"), ("SAVING", "SAVING..."), ("LOADING", "LOADING..."),
    ("SAVED", "SAVED"), ("SAVE_FAILED", "SAVE FAILED"), ("LOAD_FAILED", "LOAD FAILED"),
    ("FX", "EFFECTS VOLUME"), ("MUSIC", "MUSIC VOLUME"), ("CONTROLS", "CONTROLS"), ("TURN", "TURN SPEED"),
    ("LOOK", "LOOK SPEED"), ("STANDARD", "STANDARD"), ("SWAPPED", "SWAPPED"), ("KILLS", "KILLS"),
    ("SECRETS", "SECRETS"), ("TIME", "TIME"), ("UNUSED_E", "E"), ("UNUSED_M", "M"), ("OF", " / "),
    # local multiplayer (docs/architecture.md D23)
    ("MULTIPLAYER", "MULTIPLAYER"), ("MODE", "GAME"), ("COOP", "CO-OP"), ("BLOODBATH", "BLOODBATH"),
    ("TEAMS", "TEAMS"), ("PLAYERS", "PLAYERS"), ("MAP", "MAP"), ("MONSTERS", "MONSTERS"), ("NONE", "NONE"),
    ("ON", "ON"), ("RESPAWN", "RESPAWN"), ("WEAPONS", "WEAPONS"), ("ITEMS", "ITEMS"), ("NO_RESPAWN", "NO RESPAWN"),
    ("PERMANENT", "PERMANENT"), ("MARKERS", "MARKERS"), ("SPAWN", "SPAWN"), ("RANDOM", "RANDOM"),
    ("NEAR_WEAPONS", "NEAR WEAPONS"), ("AWAY", "AWAY FROM ENEMIES"), ("FF", "FRIENDLY FIRE"), ("OFF", "OFF"),
    ("KEYS", "KEYS"), ("LOST", "LOST"), ("KEPT", "KEPT"), ("SHARED", "SHARED"), ("FRAG_LIMIT", "FRAG LIMIT"),
    ("TIME_LIMIT", "TIME LIMIT"), ("MINUTES", " MIN"), ("START", "START"), ("PLAYER", "PLAYER "),
    ("READY", "READY"), ("NO_PAD", "NO CONTROLLER"), ("MATCH_OVER", "MATCH OVER"), ("FRAGS", "FRAGS"),
    ("DEATHS", "DEATHS"), ("RED", "RED"), ("BLUE", "BLUE"), ("AGAIN", "START: AGAIN   B: QUIT"),
    # the cart (n64-ui.md 2): its title line (LOOK_TITLES) and a save slot of another cart
    ("TITLE", "BLOOD"), ("OTHER_CART", "OTHER CART"),
    # the options TEXTURES and SCREEN EDGE (n64-ui.md 2)
    ("TEXTURES", "TEXTURES"), ("SMOOTH", "SMOOTH"), ("SHARP", "SHARP"), ("EDGE", "SCREEN EDGE"),
    # a save whose payload the store cannot hold (n64-save.md 3.1)
    ("SAVE_TOO_LARGE", "SAVE TOO LARGE"),
    # online play (docs/design/net-qw.md, D26): the main menu's entry, the PC's
    # server screen, the online menu
    ("JOIN_SERVER", "JOIN SERVER"), ("ADDRESS", "ADDRESS"), ("NAME", "NAME"), ("CONNECT", "CONNECT"),
    ("DISCONNECT", "DISCONNECT"), ("ONLINE", "ONLINE"),
    # the MULTIPLAYER screen's drop packs option (docs/specs/blood-droppack.md 2)
    ("DROP_PACKS", "DROP PACKS"),
    # the server browser (docs/specs/net-master.md 3)
    ("BROWSER", "SERVER BROWSER"), ("REFRESH", "REFRESH"), ("SEARCHING", "SEARCHING..."),
    ("NO_SERVERS", "NO SERVERS FOUND"), ("NO_REPLY", "NO REPLY"), ("OTHER_VERSION", "OTHER VERSION"),
    ("PC_ONLY", "PC ONLY"), ("MS", " MS"),
)
STRING_MAX = 31
STRING_MAX_EXT = 40               # version 2 (n64-ui.md 6; sw-ui.md G16)
# Ids 99.. (after version 2's six, n64-ui.md 6.1, which a version 1 section
# holds as single spaces): the menus of docs/architecture.md D29,
# MULTIPLAYER's SPLIT SCREEN and ONLINE's reason line, SETTINGS' pages, the
# rows the front labelled itself.
MENU_STRINGS = (
    ("SPLIT_SCREEN", "SPLIT SCREEN"), ("NO_LINK", "NO NETWORK LINK"), ("VIDEO", "VIDEO"), ("AUDIO", "AUDIO"),
    ("LAYOUT", "LAYOUT"), ("RESOLUTION", "RESOLUTION"), ("CROSSHAIR", "CROSSHAIR"),
    ("CROSSHAIR_SIZE", "CROSSHAIR SIZE"),
    ("XHAIR_ORIGINAL", "ORIGINAL"), ("XHAIR_WHITE", "WHITE"), ("XHAIR_CONTRAST", "CONTRAST"),
    ("XHAIR_NORMAL", "NORMAL"), ("XHAIR_LARGE", "LARGE"), ("XHAIR_XL", "XL"),
)
# A look's texts: every string but version 2's, in id order (build puts
# version 2's at EXT_AT, between the two).
TEXTS = STRINGS + MENU_STRINGS
EXT_AT = len(STRINGS)

# Version 2: ids appended to the version 1 tables (the order is engine/ui/front.h's),
# and the extension tables' numbering.
EXT_PICTURES = ("HEADER", "CURSOR", "LOADING", "STATS", "FIGURE")
EXT_STYLES = ("ALT_ITEM", "ALT_SELECT", "ALT_OFF", "SUBTITLE", "HEADLINE", "TEXT")
EXT_LAYOUT = ("MSG_ALIGN", "LOGO_CUT", "LOGO_TIME", "FIGURE_IDLE", "FIGURE_MOVES", "FIGURE_MOVE_COUNT")
EXT_STRINGS = ("COMPLETED", "BEST_TIME", "PAR_TIME", "ENTERING", "CONTINUE", "TIME_SEP")
# Menu records are indexed by the front's screens (engine/ui/front_menu.c MN_*).
MENUS = ("TITLE", "MAIN", "EPISODE", "SKILL", "LOAD", "SAVE", "OPTIONS", "PAUSE", "STATS", "MP", "JOIN",
         "MATCH_END", "SERVER", "NET_PAUSE", "LOADING", "BROWSER", "LEVEL", "MULTI", "SETTINGS")
MENU_LEFT, MENU_VALUES_LEFT, MENU_SUBTITLES, MENU_PLACED = 1, 2, 4, 8
NAME_EPISODE, NAME_SUBTITLE, NAME_LEVEL, NAME_MATCH_ONLY = 0, 1, 2, 3
SOUNDS = ("MOVE", "CHOOSE", "BACK", "CLOSE") + tuple(f"SKILL{k}" for k in range(8))
LINE_LOADING, LINE_STATS = 0, 1
FIELDS = ("NONE", "LEVEL", "TIME", "BEST", "PAR", "SECRETS", "KILLS")
LEFT, CENTRE, RIGHT = 0, 1, 2
EXT_TABLES = ("menus", "names", "sounds", "lines", "sequences", "frames")

# Blood's look. Fonts: blood-view.md 6 (first tile, spacing [static];
# widths and heights from the ART tiles [data]).
FONTS = ((4096, 0), (4192, 1), (4288, 1), (4384, 1), (4480, 0))
# Pictures: (tile, x, y, shade, pal, layer, stat, zoom) in the layer's
# 320x200 units. Title and menu pictures fill the screen on the view layer
# (blood-view.md 5.6); the banner is the loading screen's (5.5: 2038 at
# centre (160, 20), shade -128, y-flipped), 1:1 on the top HUD layer; the
# dim is any opaque tile at shade 127, translucent, stretched over the
# frozen game view (this project's choice: 2048, 16x16, zoom 20).
LOOK_PICTURES = {
    "TITLE": (2518, 160, 96, 0, 0, VIEW, 10, 65536),
    "MENU": (2049, 160, 100, 0, 0, VIEW, 10, 65536),
    "BANNER": (2038, 160, 20, -128, 0, HUD_TOP, 14, 65536),
    "DIM": (2048, 160, 100, 127, 0, VIEW, 1 | 2 | 8 | 64, 20 * 65536),
}
# The shareware's ART has no tile 2518: its title is 2046 (the gargoyle over
# the BLOOD logo, 320x200), full screen like the menu picture (Main's choice).
SHAREWARE_PICTURES = {**LOOK_PICTURES, "TITLE": (2046, 160, 100, 0, 0, VIEW, 10, 65536)}
# The two-cart set (tools/cook/carts.py): Blood's cart has no Plasma Pak, so
# its title is the plain BLOOD logo 2046 of the base tile set (its only set);
# the Plasma Pak and Cryptic Passage cart keeps 2518 (BLOOD WITH PLASMA)
# with a title line naming Cryptic Passage.
LOOKS = {"retail": LOOK_PICTURES, "shareware": SHAREWARE_PICTURES, "blood": SHAREWARE_PICTURES,
         "pp-cp": LOOK_PICTURES}
# Per look: the title screen's line (string TITLE) and its y (layout
# TITLE_Y; -1: not drawn, the picture names the game).
LOOK_TITLES = {"retail": ("BLOOD", -1), "shareware": ("BLOOD", -1), "blood": ("BLOOD", -1),
               "pp-cp": ("CRYPTIC PASSAGE", 4)}
# Styles: (font, shade, pal, flags, pulse amplitude, clock shift).
LOOK_STYLES = {
    "BANNER": (1, -128, 0, SHADOW, 0, 0),
    "ITEM": (1, 20, 0, SHADOW, 0, 0),
    "SELECT": (1, 0, 7, SHADOW | PULSE, 16, 2),
    "OFF": (1, 40, 0, SHADOW, 0, 0),
    "DETAIL": (3, 4, 0, SHADOW, 0, 0),
    "BUSY": (1, -128, 0, SHADOW, 0, 0),
    "PROMPT": (1, -128, 0, SHADOW | BLINK, 0, 6),
    "MESSAGE": (3, 0, 0, 0, 0, 0),
}
# Layout, in screen pixels of the 320x240 top HUD layer (1:1). The message
# lines (engine/ui/msg.c, blood-view.md 5.7, default behaviour, single
# player full-screen view): at most MSG_LINES shown, the first at (MSG_X,
# MSG_Y), one glyph height apart, each live for MSG_TIME clock units (120
# a second); with n shown the top one has shade min(MSG_SHADE_STEP n,
# MSG_SHADE_TOP) and each next one MSG_SHADE_SPREAD div n less.
LOOK_LAYOUT = {
    "PROMPT_Y": 224, "BANNER_Y": 13, "BANNER_W": 134,
    "ITEM_X": 160, "ITEM_Y": 52, "ITEM_STEP": 20, "ITEM_ROWS": 7,
    "OPT_LABEL_X": 64, "OPT_VALUE_X": 256,
    "SLOT_Y": 50, "SLOT_STEP": 34, "SLOT_NUM_X": 70, "SLOT_TEXT_X": 84, "SLOT_DETAIL_DY": 16,
    "NOTE_Y": 158,
    "STAT_Y": 64, "STAT_STEP": 22, "STAT_LABEL_X": 84, "STAT_VALUE_X": 236, "STAT_PROMPT_Y": 160,
    "BUSY_Y": 180,
    "MSG_X": 1, "MSG_Y": 6, "MSG_LINES": 4, "MSG_TIME": 600,
    "MSG_SHADE_TOP": 48, "MSG_SHADE_STEP": 8, "MSG_SHADE_SPREAD": 64,
    "TITLE_Y": -1,
}


def _pad(data, n):
    return bytes(data) + bytes(-len(data) % n)


def fonts(tilesets, specs=FONTS, flags=None):
    """Font records: first tile, glyph count, spacing, height, cell width and
    the advance width of every glyph (0 = no tile: skipped). Every tile set
    must give the same glyphs (a font is measured once for both). The height
    is the tallest glyph tile's (glyphs are drawn from their top-left corner;
    the ART fonts have one height, the shareware's QFN-built ones several).
    flags: {font: flags} (version 2: SKIPS), default 0."""
    out, report = [], []
    for index, (first, spacing) in enumerate(specs):
        rows = []
        for tiles in tilesets:
            widths, heights = [], set()
            for c in range(GLYPHS):
                t = tiles.get(first + c)
                widths.append(0 if t is None else t.width)
                if t is not None:
                    heights.add(t.height)
            rows.append((widths, heights))
        widths, heights = rows[0]
        if any(r != rows[0] for r in rows[1:]):
            raise ValueError(f"font {index}: the tile sets give different glyphs")
        if not heights or max(heights) > 255 or max(widths) > 255:
            raise ValueError(f"font {index}: glyph heights {sorted(heights)}, widest {max(widths)}")
        height = max(heights)
        out.append(FONT.pack(first, GLYPHS, spacing, height, max(widths), (flags or {}).get(index, 0) << 8)
                   + bytes(widths))
        report.append({"first": first, "spacing": spacing, "height": height, "cell": max(widths),
                       "glyphs": sum(1 for w in widths if w)})
    return b"".join(out), report


def width(record, text):
    """A string's width in a cooked font record (blood-view.md 6)."""
    spacing, widths = record[3], record[FONT.size:]
    drawn = [widths[(ord(ch) - 32) & 127] for ch in text if (ord(ch) - 32) & 127 < GLYPHS]
    drawn = [w for w in drawn if w]
    return sum(drawn) + spacing * (len(drawn) - 1) if drawn else 0


def _checked(text, limit, name):
    raw = text.encode("ascii")
    if not raw or len(raw) > limit or any(not 32 <= b < 127 for b in raw):
        raise ValueError(f"string {name}: {text!r}")
    return raw


def _picture(tilesets, name, tile, x, y, shade, pal, layer, stat, zoom, flags=0):
    if tile >= 0:
        sizes = {None if (t := tiles.get(tile)) is None else (t.width, t.height) for tiles in tilesets}
        if None in sizes or len(sizes) != 1:
            raise ValueError(f"picture {name}: tile {tile} missing or different between tile sets")
    return PICTURE.pack(tile, x, y, shade, pal, layer, flags, stat, zoom)


def build(tilesets, pictures=None, styles=None, layout=None, strings=TEXTS, specs=FONTS, cart=0, ext=None):
    """The section from tile sets ({num: tile with .width/.height} via .get)
    and a look; `cart` is the cart id of the header (0: the whole game or
    the shareware); raises ValueError for anything the cart could not draw.
    `strings`: the look's texts in id order but version 2's (TEXTS' names);
    version 2's six go in at EXT_AT, single spaces in a version 1 section.

    ext (not None: version 2, n64-ui.md 6), a dict of optional keys:
    "pictures", "styles", "layout", "strings" ({EXT_* name: value}; a
    picture is (tile, x, y, shade, pal, layer, stat, zoom, flags); absent
    pictures tile -1, styles ITEM's, layout numbers -1, strings " "),
    "font_flags" ({font: flags}), "menus" ({MENUS name: (header picture,
    cursor picture, flags, item, select, off and subtitle styles, x, y,
    step, value x, subtitle dy)}; absent menus get the version 1 look),
    "names" ([(kind, episode, text or None, map or None, best seconds or
    None, par seconds or None)]), "sounds" ({SOUNDS name: (sample name,
    lowest and highest pitch in cents, level 0..255, priority)}), "lines"
    ([(screen, style, align, field, x, y, string name or None)]),
    "sequences" ([(cue frame or None, sound index or None, [(tile, clock
    units)])])."""
    pictures = LOOK_PICTURES if pictures is None else pictures
    styles = LOOK_STYLES if styles is None else styles
    layout = LOOK_LAYOUT if layout is None else layout
    if sorted(pictures) != sorted(PICTURES) or sorted(styles) != sorted(STYLES) or sorted(layout) != sorted(LAYOUT):
        raise ValueError("the look does not name every picture, style and layout number")
    version, limit = (VERSION, STRING_MAX) if ext is None else (VERSION_EXT, STRING_MAX_EXT)
    ext = ext or {}
    unknown = set(ext) - {"pictures", "styles", "layout", "strings", "font_flags"} - set(EXT_TABLES) - {"sequences"}
    if unknown:
        raise ValueError(f"unknown extension keys {sorted(unknown)}")
    font_flags = ext.get("font_flags", {})
    font_bytes, font_report = fonts(tilesets, specs, font_flags)
    records = [font_bytes[i * (FONT.size + GLYPHS):(i + 1) * (FONT.size + GLYPHS)] for i in range(len(specs))]
    pics = b""
    for name in PICTURES:
        pics += _picture(tilesets, name, *pictures[name])
    style_names, layout_names = STYLES, LAYOUT
    if version == VERSION_EXT:
        for key, names in (("pictures", EXT_PICTURES), ("styles", EXT_STYLES), ("layout", EXT_LAYOUT),
                           ("strings", EXT_STRINGS)):
            if set(ext.get(key, {})) - set(names):
                raise ValueError(f"unknown {key} {sorted(set(ext[key]) - set(names))}")
        extra = ext.get("pictures", {})
        for name in EXT_PICTURES:
            pics += _picture(tilesets, name, *extra.get(name, (-1, 0, 0, 0, 0, 0, 0, 65536, 0)))
        styles = {**styles, **{name: ext.get("styles", {}).get(name, styles["ITEM"]) for name in EXT_STYLES}}
        layout = {**layout, **{name: ext.get("layout", {}).get(name, -1) for name in EXT_LAYOUT}}
        style_names, layout_names = STYLES + EXT_STYLES, LAYOUT + EXT_LAYOUT
    strings = tuple(strings)
    strings = strings[:EXT_AT] + tuple((name, ext.get("strings", {}).get(name, " ")) for name in EXT_STRINGS) + \
        strings[EXT_AT:]
    sty = b""
    for name in style_names:
        font, shade, pal, flags, amp, shift = styles[name]
        if not 0 <= font < len(specs):
            raise ValueError(f"style {name}: font {font}")
        sty += STYLE.pack(font, shade, pal, flags, amp, shift, 0)
    lay = b"".join(struct.pack(">h", layout[name]) for name in layout_names)
    item_font = styles["ITEM"][0]
    item, skips = records[item_font], font_flags.get(item_font, 0) & SKIPS
    texts = []
    for name, text in strings:
        raw = _checked(text, limit, name)
        missing = [ch for ch in text if ch != " " and not item[FONT.size + ((ord(ch) - 32) & 127)] and not skips]
        if missing:
            raise ValueError(f"string {name}: {missing} have no glyph in the item font")
        texts.append(raw + b"\0")
    at = HEADER.size + (EXT_HEADER.size if version == VERSION_EXT else 0)
    offsets = {}
    for key, blob in (("fonts", font_bytes), ("pictures", pics), ("styles", sty), ("layout", lay)):
        offsets[key] = at
        at += len(_pad(blob, 4))
    tables, text = [], None
    if version == VERSION_EXT:
        tables, text = _ext_tables(ext, strings, len(style_names), len(pics) // PICTURE.size)
        for key, blob in tables:
            offsets[key] = at
            at += len(_pad(blob, 4))
    offsets["strings"] = at
    table, body = b"", b""
    base = at + 2 * len(texts)
    for raw in texts:
        table += struct.pack(">H", base + len(body))
        body += raw
    if text is not None:
        # the extension tables' texts follow the string table's: their offsets from its end
        tables = [(key, _relocate(key, blob, base + len(body))) for key, blob in tables]
        body += text.body
    total = at + len(table) + len(body)
    total += -total % 16
    if total > LIMIT:
        raise ValueError(f"UI section of {total} bytes, the driver holds {LIMIT}")
    head = HEADER.pack(b"B64U", version, total, offsets["fonts"], len(specs), offsets["pictures"],
                       len(pics) // PICTURE.size, offsets["styles"], len(style_names), offsets["layout"],
                       len(layout_names), offsets["strings"], len(texts), cart)
    if version == VERSION_EXT:
        head += EXT_HEADER.pack(*[v for key, blob in tables for v in (offsets[key], len(blob) // _SIZES[key])])
    data = head + b"".join(_pad(b, 4) for b in (font_bytes, pics, sty, lay))
    data += b"".join(_pad(blob, 4) for _, blob in tables) + table + body
    data = _pad(data, 16)
    assert len(data) == total
    report = {"bytes": total, "fonts": font_report, "strings": len(texts),
              "banner_widths": {name: width(records[styles["BANNER"][0]], text) for name, text in strings
                                if name in ("MAIN", "EPISODE", "SKILL", "PAUSED", "LOAD_GAME", "SAVE_GAME",
                                            "SETTINGS", "MULTIPLAYER", "SPLIT_SCREEN", "VIDEO", "AUDIO",
                                            "CONTROLS")}}
    return data, report


_SIZES = {"menus": MENU.size, "names": NAME.size, "sounds": SOUND.size, "lines": LINE.size,
          "sequences": SEQUENCE.size, "frames": FRAME.size}


class _Text:
    """The version 2 tables' texts, after the string table's: each text once,
    offsets from the first until _relocate."""

    def __init__(self):
        self.body, self.at = b"", {}

    def offset(self, value, name):
        if value is None:
            return NONE
        raw = _checked(value, STRING_MAX_EXT, name) + b"\0"
        if raw not in self.at:
            self.at[raw] = len(self.body)
            self.body += raw
        return self.at[raw]


def _relocate(key, blob, shift):
    """The text offset fields of the names and sounds records moved by `shift`."""
    kind, fields = {"names": (NAME, (2, 3)), "sounds": (SOUND, (0,))}.get(key, (None, ()))
    if kind is None:
        return blob
    out = b""
    for at in range(0, len(blob), kind.size):
        row = list(kind.unpack_from(blob, at))
        for f in fields:
            row[f] = row[f] if row[f] == NONE else row[f] + shift
        out += kind.pack(*row)
    return out


def _ext_tables(ext, strings, nstyles, npictures):
    """([(key, blob)] of the version 2 tables in EXT_TABLES order, their
    texts)."""
    text = _Text()
    string_ids = {name: i for i, (name, _) in enumerate(strings)}

    def style(s, where):
        if not 0 <= s < nstyles:
            raise ValueError(f"{where}: style {s}")
        return s

    def picture(p, where):
        if not -1 <= p < npictures:
            raise ValueError(f"{where}: picture {p}")
        return p
    menus = ext.get("menus", {})
    if set(menus) - set(MENUS):
        raise ValueError(f"unknown menus {sorted(set(menus) - set(MENUS))}")
    menu_blob = b""
    for name in MENUS[:max((MENUS.index(m) + 1 for m in menus), default=0)]:
        # a menu the look does not name: the version 1 look (n64-ui.md 6.2)
        head, cursor, flags, item, select, off, sub, x, y, step, value_x, sub_dy = menus.get(
            name, (-1, -1, 0, 1, 2, 3, 4, 0, 0, 0, 0, 0))
        menu_blob += MENU.pack(picture(head, name), picture(cursor, name), flags, style(item, name),
                               style(select, name), style(off, name), style(sub, name), x, y, step, value_x, sub_dy, 0)
    names = b""
    for kind, episode, title, map_name, best, par in ext.get("names", ()):
        if kind not in (NAME_EPISODE, NAME_SUBTITLE, NAME_LEVEL, NAME_MATCH_ONLY) \
                or (kind == NAME_LEVEL) != (map_name is not None) \
                or (kind == NAME_MATCH_ONLY and (title, best, par) != (None, None, None)):
            raise ValueError(f"name {kind} {episode} {title!r} {map_name!r}")
        if map_name is not None and len(map_name) > 16:
            raise ValueError(f"name of map {map_name!r}: over 16 characters")
        names += NAME.pack(kind, episode, text.offset(title, f"name {title}"), text.offset(map_name, "map"),
                           NONE if best is None else best, NONE if par is None else par, 0)
    # by SOUNDS name, or by index from len(SOUNDS) (the sequences' cues)
    sounds = {SOUNDS.index(k) if k in SOUNDS else k: v for k, v in ext.get("sounds", {}).items()}
    if any(not isinstance(k, int) or k < 0 for k in sounds):
        raise ValueError(f"unknown sounds {sorted(map(str, sounds))}")
    sound_blob = b""
    for name in range(max(sounds, default=-1) + 1):
        if name not in sounds:
            sound_blob += SOUND.pack(NONE, 0, 0, 0, 0)
            continue
        sample, low, high, level, priority = sounds[name]
        if low > high or not 0 <= level <= 255 or not 0 <= priority <= 255:
            raise ValueError(f"sound {name}: {sounds[name]}")
        sound_blob += SOUND.pack(text.offset(sample, f"sound {name}"), low, high, level, priority)
    lines = b""
    for screen, sty, align, field, x, y, label in ext.get("lines", ()):
        if screen not in (LINE_LOADING, LINE_STATS) or align not in (LEFT, CENTRE, RIGHT):
            raise ValueError(f"line {screen} {label}")
        lines += LINE.pack(screen, style(sty, "line"), align, FIELDS.index(field), x, y,
                           NONE if label is None else string_ids[label], 0)
    sequences, frames, n = b"", b"", 0
    for cue, sound, rows in ext.get("sequences", ()):
        if not rows or len(rows) > 255 or (cue is not None and cue >= len(rows)):
            raise ValueError(f"sequence of {len(rows)} frames, cue {cue}")
        if sound is not None and not 0 <= sound < len(sound_blob) // SOUND.size:
            raise ValueError(f"sequence sound {sound}")
        sequences += SEQUENCE.pack(n, len(rows), 255 if cue is None else cue, 255 if sound is None else sound, 0)
        frames += b"".join(FRAME.pack(tile, units) for tile, units in rows)
        n += len(rows)
    return [("menus", menu_blob), ("names", names), ("sounds", sound_blob), ("lines", lines),
            ("sequences", sequences), ("frames", frames)], text


def look_strings(look):
    title, _ = LOOK_TITLES[look]
    return tuple((name, title if name == "TITLE" else text) for name, text in TEXTS)


def section(extract, look="retail", cart=0, games=None):
    """The B64U section of the data extract (the tile sets `games`, default
    every one it has) with the look's pictures and title, and the cart id."""
    games = extract.games() if games is None else games
    layout = {**LOOK_LAYOUT, "TITLE_Y": LOOK_TITLES[look][1]}
    return build([extract.tileset(game).tiles for game in games], LOOKS[look], layout=layout,
                 strings=look_strings(look), cart=cart)[0]


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--data", default=str(DATA))
    ap.add_argument("--look", choices=sorted(LOOKS), default="retail")
    ap.add_argument("-o", "--output", required=True, type=pathlib.Path)
    ap.add_argument("--report", type=pathlib.Path)
    ns = ap.parse_args(argv)
    try:
        extract = Extract(ns.data)
        data, report = build([extract.tileset(game).tiles for game in extract.games()], LOOKS[ns.look],
                             layout={**LOOK_LAYOUT, "TITLE_Y": LOOK_TITLES[ns.look][1]}, strings=look_strings(ns.look))
    except (OSError, ValueError, KeyError) as error:
        print(f"n64_ui: {error}", file=sys.stderr)
        return 1
    ns.output.parent.mkdir(parents=True, exist_ok=True)
    ns.output.write_bytes(data)
    if ns.report:
        ns.report.write_text(json.dumps(report, indent=1, sort_keys=True) + "\n")
    print(f"n64_ui: section {SECTION_ID} B64U, {len(data)} bytes")
    return 0


if __name__ == "__main__":
    sys.exit(main())
