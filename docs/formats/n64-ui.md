# Native format: the UI section (B64U)

Status: M5 (FrontUI, 2026-11-18); M6 (ViewFx, 2026-11-19: style MESSAGE,
layout MSG_*). Writer `tools/cook/n64_ui.py` (added to a
pack by `python3 -m tools.cook.n64_pack ... --ui`); readers code unit
`front` (`engine/ui/front_text.c`, `engine/ui/front_menu.c`, ids in
`engine/ui/front.h`) and the resident message lines (`engine/ui/msg.c`,
`eng_msg`). Driver and shared block: `include/b64/ui.h`,
`engine/ui/ui.c`. Rules: `docs/architecture.md` 4.4.

The section holds everything game-specific the front end's screens draw:
fonts with their glyph widths (so the cart measures text without tile
metadata), the pictures, the text styles, the layout numbers and every
label. The engine names no tile, font, shade or string. The game's own
names (episodes, skills, level titles) come at run time in `b64_ui`.

## 1. Placement

Pack section id 38. Every game scene reads it once at boot
(`b64_ui_section_load`, from `b64_play_boot`) into a resident buffer of
8,192 bytes (`b64_ui.section`, 16-byte aligned) when the pack has it; the
unit and the message lines read it in place. A pack without it plays with
the messages only logged (`msg: the pack has no UI section`); a front-end
scene requires it. The cook refuses a section over 8,192 bytes. Blood's
section is 1,104 bytes.

## 2. Layout

Big endian; offsets from the section start; tables 4-byte aligned; the
section is padded with zeros to a multiple of 16.

Header, 32 bytes:

| Offset | Type | Field |
|---:|---|---|
| 0 | 4 bytes | `B64U` |
| 4 | u16 | version, 1 |
| 6 | u16 | section bytes (padded) |
| 8, 10 | u16, u16 | font table offset, font count |
| 12, 14 | u16, u16 | picture table offset, count (4) |
| 16, 18 | u16, u16 | style table offset, count (8) |
| 20, 22 | u16, u16 | layout table offset, count (29) |
| 24, 26 | u16, u16 | string table offset, count (84) |
| 28 | u32 | cart id: 0 the whole game on one cart and the shareware; 1 Blood, 2 Plasma Pak & Cryptic Passage (the two-cart set, `tools/cook/carts.py`). Saves carry it (`n64-save.md` 3.1) |

Counts may exceed what the unit uses (a newer cook may append); the unit
refuses (`sys_error` "bad UI section (check N)") a section with: 1 no
section or another magic, 2 another version or a size over the loaded
bytes, 3..7 the font, picture, style, layout or string table outside the
section or shorter than the unit's ids, 8 a font of more than 96 glyphs,
9 a style naming a missing font, 10 a string without its NUL or longer
than 31 characters.

`B64_UI_OP_PRELOAD` (the driver calls it at begin, after quitting to the
title and when the tile arena comes back from a save or load) checks the
section and calls `b64_tile_preload` for every picture tile (-1 skipped)
and every glyph tile of non-zero width of each font a style names: for
Blood tiles 2518, 2049, 2038, 2048 and the glyphs of fonts 1 and 3 (89 +
88). It returns the number of refused preloads (a font named by several
styles is asked once per style; resident tiles are not read again).

**Font**, 104 bytes each, indexed by font number:

| Offset | Type | Field |
|---:|---|---|
| 0 | u16 | first glyph tile |
| 2 | u8 | glyph count (96) |
| 3 | u8 | spacing: pixels added after every glyph but the last |
| 4 | u8 | line height: the tallest glyph tile's height |
| 5 | u8 | cell width (widest glyph) |
| 6 | u16 | 0 |
| 8 | 96 x u8 | width of glyph i (character 32 + i); 0 = no tile |

Character c uses glyph i = (c - 32) and 127 (tile first + i); a glyph of
width 0 or i >= count draws nothing and does not advance. Width of a
string = sum of (width + spacing) over drawn glyphs, minus one spacing.
(blood-view.md 6.)

**Picture**, 16 bytes:

| Offset | Type | Field |
|---:|---|---|
| 0 | i16 | tile, -1 = none |
| 2, 4 | i16, i16 | x, y in the layer's 320x200 units (anchor per stat bit 16) |
| 6 | i8 | shade |
| 7 | u8 | pal |
| 8 | u8 | layer: 0 `ENG_2D_VIEW` (y x 1.2), 1 `ENG_2D_HUD_TOP` (1:1) |
| 9 | u8 | 0 |
| 10 | u16 | rotatesprite stat bits (blood-view.md 5.1) |
| 12 | u32 | zoom, 16.16 |

Drawn with angle 0, clipped to the whole screen. Ids: 0 TITLE (title
screen), 1 MENU (menus with no map), 2 BANNER (behind every menu title),
3 DIM (over the frozen game view, before the menu).

**Style**, 8 bytes: font u8, shade i8, pal u8, flags u8 (1 shadow, 2
pulse, 4 blink), pulse amplitude i8, clock shift u8, u16 0. With
t = `b64_ui.clock` >> shift (clock 120 Hz): blink hides the text while
t is odd; pulse adds tri(t and 31) x amplitude / 16 to the shade, with
tri(k) = k for k < 16 else 31 - k. Shadow: each glyph is drawn first at
(+1, +1) with shade 127 in the same pal (blood-view.md 6). Ids: 0 BANNER
(menu titles), 1 ITEM, 2 SELECT (the cursor's row), 3 OFF (rows that
cannot be chosen), 4 DETAIL (the small font: slot details, and any text
too wide for its style's font), 5 BUSY (busy line, no-medium line), 6
PROMPT (PRESS START), 7 MESSAGE (the message lines: only its font is
used; shade and pal come with each line, blood-view.md 5.7).

**Layout**, i16 each, screen pixels of the 320x240 top HUD layer (text is
always drawn there, 1:1; y is the top of the glyphs):

| Id | Name | Blood | Meaning |
|---:|---|---:|---|
| 0 | PROMPT_Y | 224 | title screen's PRESS START |
| 1 | BANNER_Y | 13 | menu title line |
| 2 | BANNER_W | 134 | widest menu title in BANNER's font; wider ones use the DETAIL font |
| 3 | ITEM_X | 160 | centre column of lists, banner text, busy and prompt lines |
| 4 | ITEM_Y | 52 | first list row; also the first option row |
| 5 | ITEM_STEP | 20 | row step |
| 6 | ITEM_ROWS | 7 | a list of n > 7 rows uses step x 7 / n |
| 7 | OPT_LABEL_X | 64 | option names, left aligned |
| 8 | OPT_VALUE_X | 256 | option values, right aligned |
| 9 | SLOT_Y | 50 | first slot row |
| 10 | SLOT_STEP | 34 | slot step |
| 11 | SLOT_NUM_X | 70 | slot number 1.., left aligned |
| 12 | SLOT_TEXT_X | 84 | slot text, left aligned |
| 13 | SLOT_DETAIL_DY | 16 | detail line below the slot text |
| 14 | NOTE_Y | 158 | NO SAVE MEDIUM |
| 15 | STAT_Y | 64 | first statistics row |
| 16 | STAT_STEP | 22 | statistics row step |
| 17 | STAT_LABEL_X | 84 | statistics labels, left aligned |
| 18 | STAT_VALUE_X | 236 | statistics values, right aligned |
| 19 | STAT_PROMPT_Y | 160 | PRESS START on the statistics screen |
| 20 | BUSY_Y | 180 | busy line |
| 21 | MSG_X | 1 | message lines: x of their left edge (blood-view.md 5.7: view left + 1) |
| 22 | MSG_Y | 6 | y of the top line (5.7, default behaviour, single player, full-screen view: view top + 6; 5.6: top anchor, 1:1) |
| 23 | MSG_LINES | 4 | lines shown at most, 1..16 (5.7 message-count option, default) |
| 24 | MSG_TIME | 600 | clock units (120 a second) a message lives (5.7: 5 s, the default) |
| 25 | MSG_SHADE_TOP | 48 | with n lines shown the top one has shade min(MSG_SHADE_STEP x n, MSG_SHADE_TOP) |
| 26 | MSG_SHADE_STEP | 8 | |
| 27 | MSG_SHADE_SPREAD | 64 | each line below has MSG_SHADE_SPREAD div n less, not below -128 |
| 28 | TITLE_Y | -1 | y of the title screen's line (string TITLE, BANNER style, centred on ITEM_X); negative: no line (the picture names the game). Plasma Pak & Cryptic Passage cart: 4 |

**Strings**: count x u16 offsets of NUL-terminated ASCII strings (32..126,
at most 31 characters), then the strings. Every character must have a
glyph in ITEM's font (the cook checks). Ids and Blood's text:

| Id | Text | Id | Text | Id | Text | Id | Text |
|---:|---|---:|---|---:|---|---:|---|
| 0 | PRESS START | 8 | EPISODE | 16 | SAVED | 24 | STANDARD |
| 1 | MAIN MENU | 9 | DIFFICULTY | 17 | SAVE FAILED | 25 | SWAPPED |
| 2 | NEW GAME | 10 | PAUSED | 18 | LOAD FAILED | 26 | KILLS |
| 3 | LOAD GAME | 11 | EMPTY | 19 | EFFECTS VOLUME | 27 | SECRETS |
| 4 | SAVE GAME | 12 | DAMAGED | 20 | MUSIC VOLUME | 28 | TIME |
| 5 | SETTINGS | 13 | NO SAVE MEDIUM | 21 | CONTROLS | 29 | E (unused) |
| 6 | RESUME | 14 | SAVING... | 22 | TURN SPEED | 30 | M (unused) |
| 7 | QUIT TO TITLE | 15 | LOADING... | 23 | LOOK SPEED | 31 | " / " |

Ids 29 and 30 built the slot detail `E<episode>M<level>` from the
position in the game's combined episode list, which labelled Cryptic
Passage's saves E7M1; the detail now names the saved map as its own game
does (E1M1, CP01; M6 HudPerf). They stay in the table so that the ids
after them, and packs cooked before, keep their meaning.

Ids 32..70, the MULTIPLAYER screens (docs/architecture.md D23, M7):
MULTIPLAYER, GAME, CO-OP, BLOODBATH, TEAMS, PLAYERS, MAP, MONSTERS, NONE,
ON, RESPAWN, WEAPONS, ITEMS, NO RESPAWN, PERMANENT, MARKERS, SPAWN,
RANDOM, NEAR WEAPONS, AWAY FROM ENEMIES, FRIENDLY FIRE, OFF, KEYS, LOST,
KEPT, SHARED, FRAG LIMIT, TIME LIMIT, " MIN", START, "PLAYER ", READY, NO
CONTROLLER, MATCH OVER, FRAGS, DEATHS, RED, BLUE, "START: AGAIN   B:
QUIT". A pack cooked before M7 has 32 strings: the front unit refuses it
(check 7).

Ids 71, 72, the cart (the two-cart set, 2026-12-02): TITLE, the title
screen's line (`n64_ui.LOOK_TITLES`: BLOOD, drawn only on the Plasma Pak
and Cryptic Passage cart as CRYPTIC PASSAGE), and OTHER CART, the slot
text of a save whose cart id is not this cart's. A pack cooked before has
71 strings and 28 layout numbers: the front unit refuses it (checks 6, 7).

Ids 73..76, the options (M8 TexFilter): TEXTURES, SMOOTH, SHARP, SCREEN
EDGE. A pack cooked before has 73 strings: the front unit refuses it
(check 7).

Id 77, SAVE TOO LARGE (M8 SaveLate, 2026-12-03): the busy line of a save
whose payload the store cannot hold (`n64-save.md` 3.1). A pack cooked
before has 77 strings: the front unit refuses it (check 7).

Ids 78..83, online play (`docs/design/net-qw.md`, D26): JOIN SERVER (the
PC server screen's banner; the main menu's last row until D29 moved the
entry to MULTIPLAYER's ONLINE),
ADDRESS, NAME, CONNECT (the PC's server screen), DISCONNECT and ONLINE
(the online menu and its banner). A pack cooked before has 78 strings: the
front unit refuses it (check 7).

Id 84, DROP PACKS (`docs/specs/blood-droppack.md` 2): the MULTIPLAYER
screen's row after KEYS (OFF / ON, co-op, BloodBath and teams; kept in the
settings record, `n64-save.md` 4). A pack cooked before has 84 strings:
the front unit refuses it (check 7).

Ids 85..92, the server browser (`docs/specs/net-master.md` 3): SERVER
BROWSER (its banner, and the PC server screen's row), REFRESH,
SEARCHING..., NO SERVERS FOUND, NO REPLY, OTHER VERSION, PC ONLY and " MS"
(after a ping). A pack cooked before has 85 strings: the front unit
refuses it (check 7).

Ids 93..98 are version 2's strings (6.1: COMPLETED .. TIME_SEP); a
version 1 section holds them as single spaces, so that the ids after
them are the same in both versions.

Ids 99..105, the menus of architecture D29: SPLIT SCREEN (MULTIPLAYER's
first row and the match settings' banner), NO NETWORK LINK (under
MULTIPLAYER's dimmed ONLINE), VIDEO and AUDIO (SETTINGS' pages; the third
is CONTROLS, id 21), LAYOUT (the CONTROLS page's STANDARD / SWAPPED row,
labelled CONTROLS before), RESOLUTION and CROSSHAIR (rows the front
labelled itself before). Id 5 became SETTINGS (was OPTIONS: the main and
pause menus' row and the SETTINGS banner). A version 1 pack cooked before
has 93 strings, a version 2 pack 99: the front unit refuses either (check
7). The section's version does not change: the string table only grew.
(D29 first numbered these 93..99 and pushed version 2's to 100..105, off
6.1's ids; m9-menus2 put them back.)

Ids 106..112 are VIDEO's CROSSHAIR SIZE label, then ORIGINAL, WHITE,
CONTRAST, NORMAL, LARGE and XL. OFF keeps its existing id. Re-cook a
pack without these strings (front check 7). The settings record's
CROSSHAIR byte 10 remains `0x80 | mode`: older OFF and ON records become
OFF and ORIGINAL, and an absent mode uses the game's default. Byte 11
holds the size (0, 1 or 2); an older record's zero means NORMAL.

## 3. Blood's values and where they come from

| Value | Source |
|---|---|
| fonts 0..4: first tiles 4096 + 96 f, 96 glyphs, spacing 0, 1, 1, 1, 0 | blood-view.md 6 (spacing [static], the rest [data]) |
| glyph widths and heights | the ART tiles of tile set 0, checked equal in tile set 1 by the cook [data]; the shareware's font tiles are built from the colour QFN fonts of its BLOOD.RFF (`tools/cook/blood/gui.py`), one height per glyph, so a font's line height is its tallest glyph's |
| text: corner origin, stat 26, shadow at (+1, +1) shade 127, skip and alignment rules | blood-view.md 6 [static] |
| banner tile 2038 at centre (160, 20), shade -128, y-flipped (stat 14), title in font 1 at y 13 with shadow | blood-view.md 5.5 loading screen [static]; drawn here on the 1:1 HUD layer |
| full-screen pictures on the view layer (y x 1.2) | blood-view.md 5.6 [n64] |
| font 1 for titles and items, font 3 for small text | blood-view.md 6 use [static]; font 2 (large titles) is dark grey on black and unreadable on these backgrounds, so it is not used (this project's choice, by eye) |
| title picture 2518 (320x200, BLOOD with Plasma) at centre (160, 96) | this project: its 4 black top rows are cut to lift the stone by about 5 screen rows (it ends at row 230), so PRESS START at y 224 overlaps only the stone's lower edge, not its lettering |
| shareware title picture 2046 (320x200, the gargoyle over the BLOOD logo) at centre (160, 100) (`n64_ui.LOOKS["shareware"]`) | Main: the shareware's ART has no tile 2518 and the game names no other title |
| the two-cart set (`n64_ui.LOOKS`, `LOOK_TITLES`): Blood's cart has the shareware's title picture 2046 (its tile set 0's: no Plasma Pak on that cart, so not 2518's WITH PLASMA); the Plasma Pak & Cryptic Passage cart 2518 with the line CRYPTIC PASSAGE at y 4 | this project (CartSplit, 2026-12-02), by eye on the cart's title |
| menu picture 2049 (stone frame) at centre (160, 100) | this project: its empty stone middle holds the lists |
| dim: tile 2048 (16x16, opaque) zoom 20, shade 127, stat 1 + 64 (+ 2 + 8) | this project: the frozen view darkened by a third (Blood's maps are dark; two thirds left E1M1 near black on the host run) so text reads over it and the scene still shows |
| ITEM shade 20, SELECT pal 7 (red lookup) shade 0 pulsing to 15 and back every 128 clock ticks, OFF shade 40, PROMPT blinking every 64 clock ticks, DETAIL font 3 shade 4 | this project, by eye on mock pictures; OFF was 44 until M6 HudPerf: EMPTY and DAMAGED rows were barely readable over the dimmed game view (pause lists); 28 read there, 12 was as bright as ITEM (host pictures pause-load-empty, pause-save-empty, viewed). 28 became 40 at M7 MpUiFix: a match's SAVE GAME and LOAD GAME (pause) looked as bright as OPTIONS at 28 and still close at 36; at 40 their brightest pixels are 0.58 of ITEM's over the dimmed view (28: 0.81) and they still read (host pictures mp-menu-coop coop2-pause-p2, viewed) |
| layout numbers, strings | this project |

Every picture tile must exist with the same size in both tile sets; the
UI tiles and fonts are identical in Blood and Cryptic Passage except tile
2046, which is not used [data].

## 4. Screens

All text is on `ENG_2D_HUD_TOP`; menus draw, in order: the background
(TITLE on the title screen; DIM when `b64_ui.in_game`, else MENU), the
banner and its title, the rows, then the busy line when `b64_ui.busy` is
not idle (`SAVING...`, `LOADING...`, `SAVED`, `SAVE FAILED`, `LOAD
FAILED`, `SAVE TOO LARGE` in BUSY at (ITEM_X, BUSY_Y)).

Under DIM is the frozen game view. The pause screens (pause, its save,
load and options lists) keep the game's 2D layer in it: the HUD, the
weapon and the message lines as play left them, dimmed with the world.
The statistics screen dims the world view alone, without the game's 2D
layer and the message lines: the level is over, and the pickup messages
at the top left (MSG_X, MSG_Y) crossed its level-title banner (the E1M1
video of 1cd9b2c, M6 EndScreen). The frames between the level end and
the screen's first frame (the `front` unit loading) still show the game
view as play left it, undimmed.

| Screen | Rows | Choosing |
|---|---|---|
| title | PRESS START (PROMPT; hidden while a busy line shows) | START or A: main menu |
| main menu | NEW GAME, LOAD GAME, MULTIPLAYER, SETTINGS (architecture D29) | episode list, load slots, MULTIPLAYER, SETTINGS; B: title |
| MULTIPLAYER | SPLIT SCREEN, ONLINE; without a link transport (`b64_ui.net` 0) ONLINE in OFF, passed over by the cursor, and NO NETWORK LINK (BUSY) at (ITEM_X, NOTE_Y) | SPLIT SCREEN: the match settings (banner SPLIT SCREEN, D23); ONLINE: the server browser (cart), the server screen (PC), the join (host test client) |
| SETTINGS | VIDEO, AUDIO, CONTROLS | the page |
| episode list | `b64_ui.episode[0..episodes)` but those of `b64_ui.absent` (an episode with levels none of whose maps the pack's directory lists: the other cart's of the two-cart set; not listed at all, also not in MULTIPLAYER); an episode with no levels (`b64_ui.levels[e]` 0: the shareware's episodes 2-4) in OFF | skill list; an episode with no levels cannot be chosen |
| skill list (DIFFICULTY) | `b64_ui.skill[0..skills)`, cursor opens on `skill_default` | action NEW_GAME (episode, skill) |
| load slots | per slot: number, EMPTY / DAMAGED / its level title, detail `<MAP>  m:ss` (DETAIL) for a good slot, MAP the saved map's name in capitals; NO SAVE MEDIUM at NOTE_Y without a medium | action LOAD (slot), only for a B64_SAVE_OK slot (others in OFF) |
| save slots (pause) | as load | action SAVE (slot), any slot with a medium |
| SETTINGS pages (banner: the page's name) | VIDEO: TEXTURES SMOOTH / SHARP, RESOLUTION with an Expansion Pak, SCREEN EDGE X 0..6, SCREEN EDGE Y 0..6 (the section's string EDGE, SCREEN EDGE, and the axis), CROSSHAIR OFF / ORIGINAL / WHITE / CONTRAST (default OFF or ORIGINAL per game), CROSSHAIR SIZE NORMAL / LARGE / XL (100% / 150% / 200%). AUDIO: EFFECTS VOLUME 0..15, MUSIC VOLUME 0..15. CONTROLS: LAYOUT STANDARD / SWAPPED, TURN SPEED 1..9, LOOK SPEED 1..9. Name left, value right; on either SCREEN EDGE row a white one-pixel frame at the HUD's inset edge (`docs/design/render.md` 6.3) | left / right: one step within the range, action OPTIONS per step (SCREEN EDGE X and Y move the HUD and text from the next frame, RESOLUTION changes the screen at once, `docs/design/render.md` 6.3); A cycles LAYOUT, TEXTURES, CROSSHAIR and CROSSHAIR SIZE; B back writes the settings record when a value changed (`n64-save.md` 4) |
| pause (PAUSED) | RESUME, SAVE GAME, LOAD GAME, SETTINGS (the same SETTINGS), QUIT TO TITLE | RESUME and QUIT are actions; START or B: RESUME |
| statistics | banner: the level title; KILLS a / b, SECRETS a / b, TIME m:ss (level ticks / 30); PRESS START | A or START: action CONTINUE |

Lists are centred on ITEM_X; a row wider than the screen less 16 pixels,
or a slot title wider than the space right of SLOT_TEXT_X, is drawn in
the DETAIL font with its row's style.

Cursor rules (the routes depend on them):

- OPEN of a screen gives its root menu with the cursor on item 0.
- Opening a sub-menu puts its cursor on item 0 (the skill list:
  `skill_default`), except MULTIPLAYER, SETTINGS and each SETTINGS page,
  which open with the cursor on the row it was on when that screen was
  last left (from the main menu or the pause menu alike; item 0 after
  power-on); B returns to the parent with the parent's cursor where it
  was. B on the main root goes to the title screen; B on the pause root
  resumes.
- Up / down move the cursor and wrap, passing over rows that cannot be
  chosen (episodes with no levels; NEW GAME opens the episode list on the
  first that has levels). A chooses; START chooses too except
  on the pause root (resume), the title (main menu) and statistics
  (continue). One press does one thing, in the order B, A / START, up,
  down, left / right.
- The stick past 40 in a direction is that D-pad button: one press when
  it crosses, none while it is held (no repeat).
- After a LOAD or SAVE action the menu stays in the slot list. While
  `busy` is SAVING or LOADING input is ignored; a result (SAVED, *_FAILED)
  stays until the next press, which only sets `busy` back to idle and
  leaves the menu as it was.
- Every way back to the title (QUIT TO TITLE, an episode's end, a load
  refused after the map was replaced) stops every voice, the ambient
  sources and the music: the title is silent, as at boot.

State lives in `b64_ui.menu`: byte 0 the stack depth (1..8), byte 1 the
chosen episode, bytes 2..9 the menu ids, 10..17 their cursors; after
version 2's bytes (6) the SETTINGS page open (byte 54) and the remembered
cursors of VIDEO, AUDIO, CONTROLS, MULTIPLAYER and SETTINGS (55..59). The
unit holds no writable data; small constant tables are kept as one
read-only table because the MIPS compiler places const objects of 8
bytes or less in `.sdata`.

## 5. Code units and frames

Measured at M5 (gcc 16.2, cart build of the m5 gate):

| Unit | Objects | Text + read-only data | Pages (4 KiB) |
|---|---|---:|---:|
| `front` | `engine/ui/front_menu.c`, `front_text.c` | 7,744 + 207 = 7,951 B | 2 (241 B spare) |
| `save` | `engine/save/save_*.c`, `plat/n64/save.c` | 13,536 + 894 = 14,430 B | 4 (1,954 B spare) |

The driver (`engine/ui/ui.c`, resident, 16,348 B linked) loads both at
the title and when the game pauses (one unit per frame, after the reads
in flight land: a unit's pages are a synchronous pack read) and unloads
them before every map start and when play resumes, so during play they
take no frame. Code frames on ares, E1M1 (`code: frames used`): 7 of 32
used during play (the game's `ai_cult` 4 and `ai_small` 3), 13 while
paused or in a menu (`front` and `save` take 6 of the 8 frames a map
start keeps free; measured with a log line at the pause, since removed).

The screens' tiles (title picture, menu pictures, the two fonts) are
read into the tile cache when a screen opens (op PRELOAD), and again
after a save or load gave the lent arena back (`n64-save.md` 3.3).

## 6. Version 2: the optional features

A game whose look needs more than sections 2 to 4 give (Shadow Warrior:
`docs/specs/sw-ui.md` 6 and 10; writer `tools/cook/shadow/ui.py`) cooks a
version 2 section. Blood's sections stay version 1, and every screen of a
version 1 section is drawn as sections 2 to 4 say. The features are the
front end's, for any game: a version 2 section that leaves a feature out
gets the version 1 behaviour for it. A build whose game cooks no version
2 section may leave them out (`engine/ui/front.h` `B64_UI_EXT`, default
`B64_SW`: Blood's builds); it refuses a version 2 section (check 2).

In a build with them, the section's check and preload and the version 2
helpers (looks, sounds, animated pictures, the figure, the lines' texts)
are resident (`engine/ui/ext.c`, `engine/ui/check.h`; with the driver's
version 2 steps the Shadow Warrior image went from 978,904 to 987,464
bytes of its 1,007,616-byte row, 2026-12-06), so that code unit `front` keeps its
four pages: a map start keeps the frames of `front` and `save` free for
the pause, and Twin Dragon's `$whirl` keeps 25 of 32 (host, shipping
build: pause 7 = `front` 4 + `save` 3; with `front` at 5 pages the start
was refused). A test build's `save` has 4 pages, so `$whirl`'s pause
does not fit there with or without these features.

### 6.1 Header and checks

Version 2. The header is 64 bytes: the 32 of section 2, then per
extension table (6.2 to 6.6) a u16 offset and a u16 count, in the order
menus, names, sounds, lines, sequences, frames, then 8 zero bytes. The
version 1 tables follow it, with appended entries (their ids continue
the version 1 ids; `tools/cook/n64_ui.py` EXT_*, `front.h` PX_, SX_, LX_,
SS_):

| Table | Appended ids |
|---|---|
| pictures | 4 HEADER, 5 CURSOR, 6 LOADING, 7 STATS, 8 FIGURE (tile -1: none) |
| styles | 8 LIST_ITEM, 9 LIST_SELECT, 10 LIST_OFF, 11 SUBTITLE, 12 HEADLINE, 13 TEXT |
| layout | 29 MSG_ALIGN, 30 LOGO_CUT, 31 LOGO_TIME, 32 FIGURE_IDLE, 33 FIGURE_MOVES, 34 FIGURE_MOVE_COUNT (-1: none) |
| strings | 93 COMPLETED, 94 BEST_TIME, 95 PAR_TIME, 96 ENTERING, 97 CONTINUE, 98 TIME_SEP (version 1: single spaces; ids 99.. are section 2's again) |

Strings (the table's and the extension tables' texts) hold at most 40
characters. Font byte 6 is the font's flags: 1 SKIPS, a string drawn in
the font may hold characters it has no glyph for (they are skipped, as
section 2 draws them); the cook's string check passes them. The
extension tables' texts follow the string table's strings, each named by
its u16 offset from the section start (0xFFFF: none).

Checks after section 2's (the unit's `sys_error` "bad UI section (check
N)"): 11 an extension table outside the section or the header shorter
than 64 bytes; 12 a name or sound text without its NUL within the
section or over 40 characters; 13 a menu or line naming a picture, style
or string the section lacks, or a line field over 6; 14 a sequence of no
frames, past the frame table, or naming a sound the sound table lacks.

Picture byte 9 is the picture's flags: 1 ANIMATED, the tile is the first
of its `picanm` animation (`build-tiles.md`: frame count, type, speed),
drawn at the frame `b64_ui.clock` (120 Hz) gives, every frame preloaded.
Layout MSG_ALIGN 1 centres each message line on MSG_X (else its left edge
is at MSG_X).

### 6.2 Menus

20 bytes each, indexed by the front's screens (`tools/cook/n64_ui.py`
MENUS: 0 TITLE, 1 MAIN, 2 EPISODE, 3 SKILL, 4 LOAD, 5 SAVE, 6 OPTIONS,
7 PAUSE, 8 STATS, 9 MP, 10 JOIN, 11 MATCH_END, 12 SERVER, 13 NET_PAUSE,
14 LOADING, 15 BROWSER, 16 LEVEL, 17 MULTI (MULTIPLAYER), 18 SETTINGS;
OPTIONS is every SETTINGS page's); a screen past the count, or a record
of flags 0 and styles 1, 2, 3, 4, is drawn as section 4 says.

| Offset | Type | Field |
|---:|---|---|
| 0 | i8 | header picture: drawn in place of the banner and its title (-1 none) |
| 1 | i8 | cursor picture: drawn beside the cursor's row, its x, y added to the row text's left edge and top (-1 none: the row's SELECT style alone marks it) |
| 2 | u8 | flags: 1 LEFT rows left-aligned at x (else centred on x); 2 VALUES_LEFT option values left-aligned at value x (else right-aligned); 4 SUBTITLES each episode row with its subtitle (6.3) under it; 8 PLACED x, y, step and value x below replace the layout's |
| 3..6 | u8 x 4 | the rows' item, select, off and subtitle styles (version 1: 1, 2, 3, 4) |
| 7 | u8 | 0 |
| 8, 10, 12, 14 | i16 x 4 | x, y of the first row, row step, value x (with PLACED; otherwise the layout's ITEM_X / OPT_LABEL_X, ITEM_Y, ITEM_STEP, OPT_VALUE_X) |
| 16 | i16 | the subtitle's y below its row |
| 18 | u16 | 0 |

The lists (main, pause, online, MULTIPLAYER, SETTINGS, episode, skill)
take every field; the
options take the styles, cursor, x (labels), y, step and the values'
place; the save and load slots the styles, the cursor (beside the slot
number) and the header; the other screens the styles.

### 6.3 Names

12 bytes each: kind u8 (0 an episode's title, 1 an episode's subtitle,
2 a level, 3 match-only episodes), episode u8 (kinds 0, 1; kind 3 the
first match-only episode), text u16 (0xFFFF: the game's; kind 3 none), map
u16 (kind 2: the map's name as the game's level table gives it, any letter
case; else 0xFFFF), best u16 and par u16 (kind 2: seconds, 0xFFFF none),
u16 0. The game's episodes from a kind 3 record's episode on are
match-only: the single-player episode list leaves them out, the
MULTIPLAYER screen lists them (`front_listed`, Main 2026-12-06; Shadow
Warrior's Multiplayer episode, which on the shareware holds the
shareware's own maps, so no map marks it). An
episode's title or a level's title the table names replaces the
game's (`include/b64/game.h` `game_episode_title`, `game_level_title`)
everywhere the front end shows it: the episode list, the level-end
banner, the saves' titles, the MULTIPLAYER level (`b64_ui_name`,
`b64_ui_level_title`, resident in `engine/ui/ui.c`). Twin Dragon's cart:
its second episode "Twin Dragon" and the titles of its add-on's maps from
its `README.TXT` (`docs/specs/sw-ui.md` 10).

A subtitle (kind 1) is drawn under its episode's row in a menu with
SUBTITLES. A level's best and par times are the end screen's BEST and
PAR fields (6.5); a level the table gives no time leaves that line out.

### 6.4 Sounds

8 bytes each: sample name u16 (a text: the pack's name-keyed sample
directory, `n64-snd.md` 3.1; 0xFFFF none), lowest and highest pitch i16
(cents), level u8 (both channels, 0..255), priority u8. Played as
listener sounds (`eng_snd_voice_play`, a pitch drawn from the range, 2^(c
/ 1200) to the second order); a kind is not started again while its last
play goes on. Ids: 0 MOVE (the cursor moved, an option or match value
stepped), 1 CHOOSE (a row chosen), 2 BACK (back to the parent menu), 3
CLOSE (with BACK when the menus close: B on the main or pause root, START
on the pause root), 4 + k the voice of skill k: the game starts only when
it has ended (the skill list takes no input meanwhile); from 12 the
sequences' cues (6.6). A pack without the name-keyed directory plays
none.

### 6.5 Lines: the loading and end screens

12 bytes each: screen u8 (0 the loading screen, 1 the end screen), style
u8, alignment u8 (0 left, 1 centred, 2 right on x), field u8, x i16, y i16
(top HUD layer, 1:1), label u16 (a string id drawn before the field;
0xFFFF none), u16 0. Fields: 0 none, 1 the level's title, 2 the play time,
3 the level's best time, 4 its par time (6.3; times as `m : ss`: the
minutes padded to two characters with a space, string TIME_SEP, two
digits of seconds; play time in game ticks at 30 a second), 5 secrets `a
OF b`, 6 kills `a OF b`.

**Loading screen** (picture LOADING with a tile): a new game and the step
to the next level first draw a frame of picture LOADING and the loading
screen's lines (`b64_ui.level_title` the level that loads), then load the
map on the next tick; a save or load from the menus draws its busy line
(section 4) over picture LOADING.

**End screen** (lines for screen 1): picture STATS in place of DIM, the
figure (6.6), the end screen's lines in place of section 4's banner, rows
and prompt.

### 6.6 Sequences and the end screen's figure

Sequences, 8 bytes: first frame u16 (an index into the frame table),
frames u8, cue frame u8 (255 none), cue sound u8 (6.4; 255 none), u8 0,
u16 0. Frames, 4 bytes: tile u16, time u16 (clock units, 120 a second).
Picture FIGURE places the figure; layout FIGURE_IDLE is the sequence it
shows looping, FIGURE_MOVES the first of FIGURE_MOVE_COUNT moves. The end
screen's first A or START press picks a move at random (the front's own
generator), plays it once (its cue's sound when the cue frame is reached)
and continues when it has ended; with no moves the press continues at
once.

### 6.7 Logo screen

Layout LOGO_CUT names a row of the cutscene section (`n64_cuts.py`, id 39)
of one frame, LOGO_TIME its time in clock units: at boot, before the
title, the front end plays it (`eng_cut_start`, the frame in its own
palette), and any button ends it early. Shadow Warrior's is row 4 after
the game's four animations: tile 2325 in `3DREALMS.PAL`'s colours, its 200
rows stretched to 240 (`tools/cook/shadow/ui.py` `logo_animation`).
