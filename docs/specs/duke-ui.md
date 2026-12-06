# Duke Nukem 3D: the front end's look (UI section)

Status: revision 1 (SpecDuke2.DukeUi, dirty side, 2026-12-06). What the cook
needs to make a UI section (`docs/formats/n64-ui.md`, "the format" below)
for the Duke Nukem 3D cart (D30): the screens the original draws, its
fonts, its pictures, its texts, its menu sounds, how each slot of the
format (version 2) is filled from Duke's data, and what the format lacks
for Duke's look. Written from the game reference and the player's data
(Atomic Edition 1.5), and checked against the oracle's pictures (section
9).

Tags as in `docs/PROVENANCE.md` 6. `[data]` claims are printed by
`test/oracle/duke/ui.py survey`; `[oracle duke/ui/<picture>]` names a
picture fixture of section 9 (`$B64_WORK/fixtures/duke/ui/<picture>.png`).
A position tagged `[oracle]` was checked pixel for pixel: the tiles drawn
at the stated place, with the stated shade and pal lookups, equal the
picture's pixels wherever nothing else covers them. "The original" is Duke
Nukem 3D's game code as the game reference has it (the oracle runs it);
where the reference's maintainer added a feature the 1996 game did not
have, the text says "the reference's own addition" [static]. Episode n is
E n (volume n - 1 in the data), level m of it En Lm. Sound effects are
named by their number and file (`definesound` in `GAME.CON`); their pitch
and volume rules, the music and every cutscene's sound cues are
`docs/specs/duke-audio.md`'s. Paragraphs headed "Proposal" are this
project's design, not statements about the original.

## 0. Conventions

- Positions are in the original's 320 x 200 screen units, x right, y down,
  scaled to the real screen [static]. Every front-end picture and text is
  drawn with `rotatesprite` stat bit 2 (scale to 320 x 200) and bit 8
  (ignore the view's top clip); "corner" means bit 16 as well (the tile's
  top-left at the point, its `picanm` offsets ignored), "centred" means
  without it: the top-left lies at the point minus (w / 2 + x offset,
  h / 2 + y offset), w / 2 and h / 2 rounded down (`build-tiles.md`)
  [static]. Bit 64 (opaque) is set on full-screen pictures [static].
- Texts are drawn glyph by glyph from the corner [static]. A text's y in
  this document is the top of its glyphs. Where the original passes a
  different y to its drawing (the big font draws 12 above the y it is
  given) the text says so once (section 2).
- The clock is the 120 Hz `totalclock`. A game tick is 4 clock units (30
  ticks a second); the original's time displays and the CON times count
  26 ticks to the second, so a shown second is 26 ticks, 0.87 s of real
  time [static].
- "Pal p" is the palette lookup p of `LOOKUP.DAT` (25 lookups, pal 1 to
  25) [data]; pal 0 the game palette unchanged.

## 1. Screens of the original

### 1.1 Order at program start

1. **Logo animation**: `LOGO.ANM` (320 x 200, 65 frames in its header)
   [data], in its own palette, effects and music stopped; one frame every
   9 clock units after a first wait of 10; any key or button ends it
   [static]. Its two sound cues are `duke-audio.md`'s.
2. **3D Realms screen**: the theme music starts (`duke-audio.md`), the
   screen fades to black, tile 2492 (320 x 200) at corner (0, 0), stat
   2 + 8 + 16 + 64, is shown in the fourth palette of `LOOKUP.DAT` (the
   "3D Realms" palette: 753 of its 768 bytes differ from `PALETTE.DAT`,
   203 of the 204 colours the tile uses) [data]. The oracle's picture is
   tile 2492 unchanged, shown in that palette [oracle
   duke/ui/title-logo-320x200]. It is faded in and stays for up to 7 s
   (840 clock units); a key or button ends it early [static].
3. **Title**: fade to black, then tile 2493 (320 x 200) at corner (0, 0)
   in the third palette of `LOOKUP.DAT` (the title palette: 184 bytes
   differ; the title tiles use 205 colours, 53 of them different from the
   game palette) [data]. At clock 0 the picture is tile 2493 unchanged in
   that palette, the line WARNING: ADULT CONTENT at its bottom being part
   of the tile [oracle duke/ui/title-0-320x200]. It is faded in; the clock
   restarts at 0 and the logo pieces come in (table) [static]. The screen
   ends at clock 980 or at a key or button; then sound 213 (goggle12.voc)
   plays and the game palette returns [static].

   | Clock | Piece (all centred, stat 2 + 8) | Zoom | Sound at its first frame |
   |---|---|---|---|
   | 121..179 | tile 2497 "DUKE NUKEM" (187 x 41) at (160, 104) | (clock - 120) / 64 | 14 bombexpl.voc |
   | from 180 | 2497 as above | 60 / 64 | |
   | 221..249 | tile 2498 "3D" (67 x 26) at (160, 129) | (clock - 220) / 32 | 14 bombexpl.voc |
   | from 250 | 2498 | 30 / 32 | |
   | 280..394 | tile 2502 (the Atomic Edition seal, 119 x 66) at (160, 151) | (410 - clock) / 16: from 8.125 down to 1 | 244 flyby.voc |
   | from 395 | 2502 | 30 / 32 | 14 bombexpl.voc |

   Sizes [data]; the clock windows, zooms and sounds [static]. The pictures
   at clocks 150, 235, 300, 400 and 979 show DUKE NUKEM growing, then "3D"
   growing under the full DUKE NUKEM, the seal at about 7 times its size
   over the screen, and all three at rest [oracle duke/ui/title-*-320x200].
   The seal is drawn because Atomic Edition data marks the game as Atomic
   [static].
4. **Menus over the demos**: the original then plays the demo recordings
   `DEMO1.DMO`, `DEMO2.DMO`, ... in turn, with the main menu over them once
   a key was pressed [static]. The Atomic data's three demos carry version
   byte 117 [data]; the game reference plays only demos of its own version
   byte (133 for Atomic data) and skips the others [static], so in the
   reference no demo plays and the main menu opens at once over the tiled
   background (1.2) [static]. (The demos' own headers: E3 L11 skill 2, E4
   L11 skill 2, E4 L2 skill 3 [data].)

After an episode's end (1.7) and after "QUIT TO TITLE", the original goes
back to step 1 and plays the whole sequence again, with the main menu
open from its end [static]. A menu that was open stays open.

### 1.2 Pictures behind the screens

| Screen | Tile | Placement | Shade, pal |
|---|---|---|---|
| title | 2493 + pieces (1.1) | corner (0, 0), stat 2 + 8 + 16 + 64, title palette | 0, 0 [oracle duke/ui/title-0-320x200] |
| menus with no game (title-time, after a quit to title) | 1141 (128 x 128) repeated from the screen's top-left in real screen pixels (no bit 2: the number of repeats depends on the resolution: 5 x 4 at 640 x 480) | stat 8 + 16 + 64 + 128 | 8, 0 [oracle duke/ui/menu-main-0-640x480] |
| menus in a game | the running game's frame (3D view, status bar, weapon, messages) as play left it, not darkened; single player is paused | | [oracle duke/ui/pause-main-0-320x200] |
| main menu logo | 2499 (203 x 32) | centred (160, 28): top-left (59, 12); in-game root (160, 32) | 0, 0 [oracle duke/ui/pause-main-0-320x200] |
| main menu seal | 2503 (95 x 47) | centred (260, 36): top-left (213, 13), stat 2 + 8 | shade pulsing -8..8 (below; 0 at clock 0), pal 0 [oracle duke/ui/menu-main-0-320x200] |
| menu title bar | 2457 (256 x 19) | centred (160, 19): top-left (32, 10); the game options list: centred (160, 10) | 16, 0 [oracle duke/ui/menu-episode-0-320x200] |
| load and save screens | 2456 (320 x 200) | centred (160, 100), stat 2 + 8 + 64 | 16, 0 [oracle duke/ui/menu-load-0-320x200] |
| the reference's own port-credits page | 2456 | as above | 0, 0 [static] |
| loading screen | 3281 (320 x 200) | centred (160, 100), stat 2 + 8 + 64 | 0, 0 [oracle duke/ui/loading-1-1-320x200] |
| end of level, E1, E3, E4 | 3240 (320 x 200) | corner (0, 0), stat 2 + 8 + 16 + 64 | 0, 0 [oracle duke/ui/bonus-620-320x200] |
| end of level, E2 | 3245 (320 x 200) | as above | 0, 0 [oracle duke/ui/bonus-e2-620-640x480] |
| end-of-level figure | 3241..3244 (E2: 3246..3249), 121 x 152 | corner (199, 31), same stat | 0, 0 [oracle duke/ui/bonus-620-320x200] |
| dukematch totals | 2456 | corner (0, 0), stat 2 + 8 + 16 + 64 | 16, 0 [static] |
| help pages | 3280, then 2445 (320 x 200) | corner (0, 0), stat 2 + 8 + 16 + 64 | 0, 0 [oracle duke/ui/menu-help-0-320x200] |
| credits pages | 2504, 2505, 2506 (320 x 200) | centred (160, 100), stat 2 + 8 + 64 | 0, 0 [oracle duke/ui/menu-credits-0-320x200] |
| save screen: picture of the saved view | the save's 160 x 100 picture (stored 200 x 320, drawn turned a quarter at zoom 1/2) | centred (101, 97): x 21..181, y 47..147 | -32, 0 [static] |
| save screen: frame | 2496 (2 x 100) at (22, 97) and turned a half at (180, 97); 2494 (2 x 160) turned a quarter at (99, 50) and three quarters at (103, 144) | centred | 24, 0 [static] |
| save screen: name boxes | 2495 (82 x 9, offsets (-11, 6)) at centred (251, 56 + 12 k), k = 0..9: top-left (221, 46 + 12 k) | centred, stat 2 + 8 | 24, 0 [oracle duke/ui/menu-load-0-320x200] |
| sound menu sliders | bar 2489 (80 x 14, offsets (-1, -1)) and knob 2490 (14 x 12, offsets (10, 3)) | centred: bar at (x + 22, y - 5), knob at (x + v + 1, y - 1), x = 247, y the row's, v 0..63 | 0, row's pal [static] |

The tile sizes and offsets in this table and in the rest of this document
are the data's [data]; the placements, stats, shades and pals are the
code's (the tag in each row).

The seal's shade is 0 - (`sintable`[(clock x 16) and 2047] >> 11), a sine of
period 128 clock units between -8 and 8 [static]. Tile 2501 is empty
(0 x 0) [data]; the original uses 2502 on the title and 2503 in the menus
[static].

### 1.3 The cursor

The row the cursor is on is not recoloured [static]. The cursor is the
spinning nuke symbol, tiles 2813..2819 (25, 23, 19, 13, 4, 11, 19 pixels
wide, 21 high, no `picanm` animation) [data]; the original picks the frame
itself: (clock >> 3) mod 7, a turn every 56 clock units [static]. Its
shade is 4 - (`sintable`[(clock x 16) and 2047] >> 11): -4..12, period
128 [static]. Drawn centred at zoom 1, stat 2 + 8, pal 0; at clock 0
frame 2813 at shade 4 [oracle duke/ui/menu-main-0-320x200]:

- **Centred lists** (main, in-game, episode, skill, options): two symbols
  beside the cursor's row, whatever its text's width: one at x 50
  turning forward (frame (clock >> 3) mod 7), one at x 270 turning the
  other way (frame 6 - ((6 + (clock >> 3)) mod 7)), both at y = the row's
  glyph top + 8 [oracle duke/ui/menu-skill-1-320x200].
- **Left-aligned lists**: one symbol 21 left of the cursor column each
  list names (40, 40 and 228; 21 is the width of tile 2820 less 4), so
  [static] (the sound menu's checked [oracle duke/ui/menu-sound-0-320x200]):

  | List | Text x | Symbol centre | Relative to the row's glyph top-left |
  |---|---|---|---|
  | sound menu | 40 | (19, 46 + 16 k) | (-21, +8) |
  | multiplayer menu | 36 | (19, 45 + 16 k) | (-17, +9) |
  | save and load slots (mini font) | 224 | (207, 50 + 12 k) | (-17, +2) |
- **Small lists** (the reference's game options): the same at zoom 1/2,
  x - 10.5, y - 2 [static].
- **Yes / no prompts** (quit, load, overwrite): one symbol at (165, 120)
  (quit, abort: below the question) [oracle duke/ui/menu-quit-320x200],
  (165, 129) (load) [static].

### 1.4 Menus

Titles are in the big font, centred on the screen, glyph top 12, over the
title bar [oracle duke/ui/menu-episode-0-320x200]. Every row is in the big font unless the table says
otherwise; centred rows are centred by the big font's own rule (section
2) [oracle duke/ui/menu-main-0-320x200].

| Menu | Title | Rows: font, position | Notes |
|---|---|---|---|
| main (no game running) | none: logo 2499 and seal 2503 | centred, glyph tops 55 + 16 k: NEW GAME, OPTIONS, LOAD GAME, HELP, CREDITS, QUIT | [oracle duke/ui/menu-main-0-320x200] |
| main (in a game) | none: logo at (160, 32), seal | centred, 55 + 16 k: NEW GAME, SAVE GAME, LOAD GAME, OPTIONS, " HELP", QUIT TO TITLE, QUIT GAME; " HELP" has a leading space | [oracle duke/ui/pause-main-0-320x200] |
| episode | SELECT AN EPISODE | centred, 48 + 20 k: the four episode names, USER MAP | [oracle duke/ui/menu-episode-0-320x200] |
| user map | SELECT A USER MAP | the PC's directories and `*.map` files in the mini font | the reference's own addition; no counterpart on the cart [static] |
| skill | SELECT SKILL | centred, 58 + 19 k: the four skill names | [oracle duke/ui/menu-skill-1-320x200] |
| options | OPTIONS | centred, 43 + 18 k: GAME OPTIONS, SOUND OPTIONS, VIDEO SETTINGS, INPUT SETTINGS, PARENTAL LOCK | [oracle duke/ui/menu-options-0-320x200]; the sub-menus are PC settings (section 7) |
| sound | SOUNDS | left-aligned at x 40, 38 + 16 k: SOUND, MUSIC, SOUND VOLUME, MUSIC VOLUME, DUKE TALK, AMBIENCE, FLIP STEREO; values ON / OFF (big font) left-aligned at x 240, the volumes as sliders; with no sound device every row and value in pal 1 | [oracle duke/ui/menu-sound-0-320x200] |
| load, save | LOAD GAME, SAVE GAME | 10 slots: the slot's name in the mini font, pal 2, at (224, 48 + 12 k) inside its box; the cursor at x 207; for the slot under the cursor its picture, and below it, small font, centred: `PLAYERS: n` at y 156, `EPISODE: e / LEVEL: l / SKILL: s` at y 168 (a user map: its file name at y 180); an empty slot shows EMPTY (big font) at (69, 58) instead of the picture | [static]; the empty screen's title, EMPTY, cursor and boxes [oracle duke/ui/menu-load-0-320x200]. Choosing a used slot asks "LOAD game:" / `"name"` / "(Y/N)" (small font, centred, y 90, 99, 108) over the screen; saving to a used slot asks "OVERWRITE previous SAVED game?" / "(Y/N)" (y 90, 99), then the name is typed (up to 19 characters; an empty slot starts as `GAME n`) [static] |
| multiplayer | the player's name on a bar at (160, 26) | labels left-aligned at x 36, glyph tops 36 + 16 k: GAME TYPE, EPISODE n, LEVEL n, MONSTERS, MARKERS, FR. FIRE, USER MAP, START GAME; values in the small font left-aligned at x 150, y 41 + 16 k: DUKEMATCH (SPAWN), DUKEMATCH (NO SPAWN) or COOPERATIVE PLAY; the episode name; the level name; a skill name or NONE; ON / OFF | MARKERS only in dukematch with spawn, FR. FIRE only in co-operative, else pal 1 [static] |
| help | none | the two help pages (1.2), paged with left / right / up / down | [static] |
| credits | none with Atomic data (CREDITS otherwise) | three full-screen pages (1.2), then a fourth, the reference's own port credits | [static] |
| quit | none | "Are you sure you want to quit?" and "(Y/N)", small font, centred, y 90, 99 | [oracle duke/ui/menu-quit-320x200] |
| quit to title | none | "Quit to Title?" / "(Y/N)", y 90, 99 | [static] |
| abort game (NEW GAME in a game) | none | "ABORT this game?" / "(Y/N)", y 90, 99 | [static] |

Row colours [static]: every row shade 0, pal 0 (the big font's own
colours); a row that cannot be chosen pal 1; the selected row as the
others. The original draws no menu background of its own except on the
load, save and credits screens (1.2).

The pause key (not a menu) shows GAME PAUSED in the big font centred at
glyph top 88 while the game is paused and no menu is open [oracle
duke/ui/paused-320x200].

### 1.5 Loading screen

Before a map loads (new game, next level, a loaded save): the game
palette, a fade to black, tile 3281 (1.2), ENTERING in the big font
centred at glyph top 78 and the level's name in the big font centred at
glyph top 102 [oracle duke/ui/loading-1-1-320x200], a fade in [static].
A user map:
ENTERING USER MAP at glyph top 78 and its file name in the small font at
y 100, shade 14, pal 2 [static]. A demo: LOADING... at glyph top 93, no
fade [static]. The reference's own addition shows a progress line
`Loading textures ... n%` (small font, centred, y 180) while its texture
cache fills [static].

### 1.6 End-of-level screen (single player and co-operative)

After a level ends (after an episode's end sequence, 1.7): effects and
music stop, a fade to black, then over picture 3240 (E2: 3245) [static]:

| Text | Font, position | From clock | Sound when it first shows |
|---|---|---|---|
| the level's name (a user map: its file name) | big, centred, glyph top 2 | 0 | 249 bonus.voc (only with music on) |
| COMPLETED | big, centred, glyph top 18 | 0 | |
| PRESS ANY KEY TO CONTINUE | small, centred (x 59), y 192, shade 16 | 0 | |
| labels `Your Time:`, `Par Time:`, `3D Realms' Time:`, `Your Best Time:` | small, x 10, y 68, 78, 88, 98 | 181 | |
| their values | small, x 151 | 241 | 14 bombexpl.voc |
| labels `Enemies Killed:`, `Enemies Left:` | small, x 10, y 113, 123 | 361 | 244 flyby.voc |
| their values | small, x 150 | 421 | 14 bombexpl.voc |
| labels `Secrets Found:`, `Secrets Missed:` | small, x 10, y 138, 148 | 541 | |
| their values | small, x 150 | 601 | 14 bombexpl.voc |

Fonts and positions of every text of the table, checked at clock 620
[oracle duke/ui/bonus-620-320x200]; the rows appearing at the table's
clocks: at 200 the four time labels alone, at 260 their values, at 400 the
kill labels without values, at 440 the kill values, at 620 everything
[oracle duke/ui/bonus-*-640x480]. E1L1 after 100 ticks shows `00:03`,
`01:45`, `00:53`, `None`, kills 0, left 33, secrets 0, missed 8 [oracle
duke/ui/bonus-620-320x200].

Values [static]: times as `mm:ss`, the minutes padded with zeros to as
many digits as the longest of the four times needs (at least 2), each
time in ticks / 26 (shown seconds, section 0), capped at 999:59; Your Time
is the level's play ticks; Par Time and 3D Realms' Time are the CON
values (4.3). Enemies Killed the kills; Enemies Left the level's enemy
count less the kills, at least 0, and `N/A` at skill DAMN I'M GOOD (whose
monsters respawn); Secrets Found and Secrets Missed (count less found).
Numbers are printed left-aligned, padded with spaces to 3 characters.

`Your Best Time:` is the reference's own addition: the best play time it
keeps per map file in its settings, `None` when it has none; when this
play beat a kept time the first and last labels read `New Best Time:` and
`Previous Best:` [static].

The figure [static]: from clock 0 the picture shows frames by
(clock >> 5) mod 4: 0 the picture's own figure (no frame drawn), 1 and 3
tile 3241, 2 tile 3242 (E2: 3246, 3247): 32 clock units each. Frames
3241..3244 are opaque 121 x 152 rectangles; 3241 equals the picture's own
figure region in 15,867 of 18,392 pixels [data]. At clock 620 tile 3241 is
drawn [oracle duke/ui/bonus-620-320x200]; 80 units into the exit, tile
3243 [oracle duke/ui/bonus-e80-320x200].

Keys [static]: a key or button before clock 120 is ignored. A press
before clock 780 sets the clock to 780: everything shows at once and the
waiting sounds of the table play together. A press from clock 780 on
starts the exit, 320 clock units long, then the screen ends; the clock of
the exit counts from a large base whose (clock >> 4) mod 15 starts at 10,
so for its first 80 units only the picture's own figure shows, then
frames 3243, 3243, 3244, 3244, 3243, 3243 (E2: 3248, 3249) for 16 units
each, then the picture's own figure until 320. At the first of those
frames, once all rows have shown, sound 169 (shotgnck.voc) plays with one
of 195 letsrk03.voc, 196 ready2a.voc, 197 ripem08.voc, 199 rockin02.voc,
picked by the C library generator (`rand() and 3`). Without a press the
screen waits for ever (the clock is held between 1024 and 10240).

### 1.7 Episode ends and cutscenes

Single player, when the episode's last level ends, before the end-of-level
screen [static]. "Adult mode" is the parental lock switched off (the
original's default); with the lock on, the parts marked (a) are left out.

| Episode | Sequence |
|---|---|
| E1 | (a) the victory scene in the fifth palette of `LOOKUP.DAT` (739 bytes differ; its tiles use 250 colours, 249 different from the game palette [data]): tile 3260 (320 x 112) at corner (0, 50); the boss (3263..3268, 152 x 103) at corner (86, 59) and Duke breathing (3261, 3262, 59 x 43) at corner (176, 59), animated in 120- and 390-clock cycles, with sounds 230 !boss.voc, 109 shotgun7.voc and 69 squish.voc, 56 duknuk14.voc, until a key; then tile 3292 (320 x 200, game palette) at corner (0, 0) until a key |
| E2 | (a) `CINEOV2.ANM` (158 frames, one every 18 clock units); then sound 14, tile 3293 at corner (0, 0) until a key |
| E3 | (a) `CINEOV3.ANM` (181 frames, every 10) and 200 clock units of its last frame; `RADLOGO.ANM` (2 frames: one still picture); (a) five voice lines in turn, a key cuts them; then up to 120 clock units or a key |
| E4 | (a) `VOL4E1.ANM` (47 frames, every 10), `VOL4E2.ANM` (51, every 14), `VOL4E3.ANM` (81, every 10); then on black in the big font, centred, glyph tops 48, 64, 80, 106, 122: THANKS TO ALL OUR / FANS FOR GIVING / US BIG HEADS. / LOOK FOR A DUKE NUKEM 3D / SEQUEL SOON., until a key; then `DUKETEAM.ANM` (2 frames: a still) until a key |

Starting E4 at its first level in single player plays (a) `VOL41A.ANM`
(47 frames, every 14), `VOL42A.ANM` (42, every 18), `VOL43A.ANM` (42,
every 10) before the loading screen [static]. Every cutscene shows its
frames from the second on, the first after 10 clock units, in its own
palette at 320 x 200; a key or button ends it [static]; frame counts and
sizes from the files' headers [data] (how many frames are drawn is to be
measured, section 9). Their sound cues and music: `duke-audio.md`. The
whole episode-end sequence then returns to the title sequence (1.1).

The oracle's pictures show the victory scene's tile 3260 at (0, 50) in the
ending palette, the boss frame 3263 at (86, 59) at clock 500 and 3268
there with the breathing frame 3261 at (176, 59) at clock 800 [oracle
duke/ui/victory-*-320x200]; with the lock on, tiles 3292 (E1) and 3293 (E2)
filling the screen in the game palette, and E4's text screen with its
five lines at the glyph tops above [oracle duke/ui/end*-0-320x200].

### 1.8 Dukematch totals

At the end of each dukematch level (not co-operative) [static]: 249
bonus.voc (with music on), over 2456 at shade 16: logo 2499 centred (160,
34), seal 2503 centred (260, 36); MULTIPLAYER TOTALS (small, centred, y
60), the level's name (small, centred, y 68), PRESS ANY KEY TO CONTINUE
(small, centred, y 165); a table in the mini font, corner-placed, every
character advancing 4 (space 5): the header `   NAME` ... `KILLS` at (23,
80) in pal 8 with the player numbers at x 92 + 23 j in pal 3; one row per
player from y 90 in steps of 7: number at x 30, name at x 38 in the
player's colour, kills of each other player at x 92 + 23 j (pal 0; the
player's own column: self-kills, pal 2), the total at x 285 in pal 2; a
DEATHS row at y 152 (label at x 45, pal 8; values pal 2). A key ends it.
Co-operative games show the end-of-level screen (1.6) [static].
The oracle's two-player picture shows this screen: 2456 at shade 16, the
logo and seal, the three texts and the table [oracle
duke/ui/totals-0-640x480].

### 1.9 Message lines

**Quotes** (pickups, keys, cheats, status: the CON's `definequote` texts,
4.5): one line, the newest replacing the last, the small font centred on
the screen, shade 0, pal 0, at y 0 in single player (in dukematch with
the status bar shown, below the frag bars: y 8 with up to 4 players, 16
with 5 to 9, 24 with 10 to 13, 32 with more) [static]; in single player
the line's glyphs start at y 0, centred [oracle
duke/ui/message-72-320x200]. A quote lives 100
game ticks and shows while more than 1 remains: 99 ticks, 396 clock units,
3.3 s; with 4 or 3 left it is drawn translucent, with 2 the reversed
translucency [static]. The kill quotes of multiplayer (ids 115, 116) are
not replaced by other quotes while they show and are drawn above the chat
lines [static]. Quotes are shown only while the messages switch is on
(a key toggles it, quotes 23 and 24) [static].

**Chat lines** (multiplayer): up to 4 lines, the small font centred, the
newest at the bottom at y 155 (status bar shown; else 192), each older 8
above; each lives 180 game ticks (6 s) with the same translucent end; the
bottom edge slides 1 pixel a tick towards its target [static].

The reference's own addition shows `Time: m:ss`, `Kills: a/b`, `Secrets:
a/b` in the mini font at the screen's bottom left when its level-stats
option is on [static]; the HUD and its digit fonts (tiles 2472..2481, 7
x 10 and 4 x 10 for `1`; 3010..3021, 3 x 5) are the view spec's [data].

## 2. Fonts

Three fonts [data]:

| Font | Tiles | Characters | Space | Advance | Heights |
|---|---|---|---|---|---|
| small | 2822..2915 | `!` (33) .. `~` (126) in ASCII order: char c is tile 2822 + c - 33; upper and lower case are different glyphs | 5, no tile | digits 8 whatever their width; others the glyph's width | 7; 8 for `; Q q`; 6 `` ` ``; 5 `^`; 4 `~` |
| big | `A`-`Z` 2940..2965, `0`-`9` 2930..2939, `-` 2929, `.` 3002, `,` 3003, `!` 3004, `?` 3005, `;` 3006, `:` 3007, `'` 3022 | lower case drawn as upper case; any other character draws nothing and advances 5 | 5, no tile | the glyph's width | 15 |
| mini | 3072..3165: char c is tile 3072 + c - 33, the text upper-cased first | `a`..`z` are empty tiles (never drawn: upper-cased) | 5, no tile | 4 for every character | 5; 6 for `$ Q`; 2 for `" ' ^ ~`; 3 `-`; 4 `+ : =` |

The small font ends a text at the first character outside 32..126; the big
and mini fonts draw every character as the table says [static]. Tiles
2966..3001 hold a second big-font set (lower case and digits, 16 high) the
menus never draw [data]; no front-end text uses it [static].

Widths [data]:

| Font | Widths |
|---|---|
| small | `!`4 `"`7 `#`10 `$`9 `%`9 `&`9 `'`4 `(`6 `)`6 `*`9 `+`7 `,`4 `-`7 `.`4 `/`9 `0`9 `1`6 `2`-`9` 9 `:`4 `;`4 `<`7 `=`7 `>`7 `?`8 `@`9 `A`-`H` 9 `I`6 `J`-`S` 9 `T`8 `U`-`X` 9 `Y`8 `Z`9 `[`6 `\`9 `]`6 `^`10 `_`7 `` ` ``4 `a`-`h` 9 `i`6 `j`-`s` 9 `t`8 `u`-`x` 9 `y`8 `z`9 `{`7 `\|`4 `}`7 `~`7 |
| big | `A`14 `B`13 `C`11 `D`12 `E`13 `F`11 `G`13 `H`12 `I`6 `J`9 `K`12 `L`9 `M`13 `N`12 `O`14 `P`12 `Q`14 `R`14 `S`11 `T`12 `U`13 `V`14 `W`13 `X`12 `Y`12 `Z`13 `0`12 `1`10 `2`11 `3`11 `4`12 `5`10 `6`13 `7`13 `8`12 `9`13 `-`9 `.`6 `,`8 `!`6 `?`12 `;`8 `:`6 `'`8 |
| mini | 3 except `!`1 `'`1 `.`1 `:`1 `` ` ``1 `\|`1 `(`2 `)`2 `,`2 `;`2 `#`4 `_`4 |

**Big font rules** [static]: the original draws a big-font text 12 above
the y it is given. Centred, it starts at x = (320 - m - 10) >> 1, where m
sums (width - 1) over glyphs and 5 per space or glyphless character, and
the measuring counts `:` with the width of `;` (8) while the drawing uses
`:` (6). Worked values [data]: NEW GAME width 96, starts at x 110;
SELECT AN EPISODE 186, x 69; LUNAR APOCALYPSE 189, x 68; COME GET SOME 150,
x 85; COMPLETED 109, x 105; LOOK FOR A DUKE NUKEM 3D 263, x 33.

**Small font rules** [static]: centred on the screen, a text starts at
x = 160 - (w >> 1), w its width by the advance rule. Worked values [data]:
PRESS ANY KEY TO CONTINUE 202 (x 59); `Are you sure you want to quit?`
237 (x 42); MULTIPLAYER TOTALS 151 (x 85); the widest quote, `MAP HAS A
DIFFERENT NUMBER OF PLAYERS`, 304 (x 8).

**Colours** [static]: every text is drawn with pal 0 and the font's own
colours (the big font's, the small font's) except: disabled rows pal 1,
the save names pal 2, the totals table pals 0, 2, 3, 8 and the players'
colours, the user map name pal 2 shade 14, the end-of-level prompt shade
16. The big font is red at pal 0 and blue at pal 1; the small font pale
blue and white at pal 0 [oracle duke/ui/menu-sound-0-320x200]; the
prompt's shade 16 dims it [oracle duke/ui/bonus-620-320x200].

## 3. Behaviour

**Input** [static]: up and down move the cursor with wrap (no row is
passed over: a disabled row can hold the cursor; choosing it does
nothing); in the sound menu left and right move the slider of a volume row
(16 positions, 0..63 in steps of 4: the setting x 4); choose and back act
once per press. Letter keys choose rows directly (N, O, L, H, C, Q on the
main menu; 1..4 on episode and skill), which the cart has no use for.
Back leaves to the parent menu; at the root it closes the menus (in a game
the game resumes; with no game the original leaves the main menu up).
Opening a menu puts its cursor [static]:

| Menu | Cursor on opening |
|---|---|
| main (no game) | the row last chosen there (0 at start) |
| main (in a game) | the row last chosen there |
| load and save | the slot the cursor was last on in either |
| skill | row 1 (LET'S ROCK) |
| options after back from input settings, sound, parental lock | rows 3, 1, 4 |
| every other | row 0 |

How a held direction repeats is the input library's (the game reads a
direction once per press); to be measured if the cart is to match it.

**Sounds** [static]; the file of each number is the one `GAME.CON` gives
it [data]:

| Event | Sound |
|---|---|
| opening the menus during play (the menu key) | effects stop, then the next of a cycle of 17: 17 bombexpl.voc, 38 exert.voc, 200 pain39.voc, 6 chaingun.voc, 69 squish.voc, 0 kickhit.voc, 1 ricochet.voc, 2 bulithit.voc, 3 pistol.voc, 109 shotgun7.voc, 156 thud.voc, 9 bombexpl.voc, 13 pbombbnc.voc, 14 bombexpl.voc, 213 goggle12.voc, 7 rpgfire.voc, 219 WPNSEL21.VOC |
| cursor moved, a slider stepped, a help or credits page turned | 0 kickhit.voc |
| row chosen (not on the skill menu) | 2 bulithit.voc |
| back (and closing the menus from the root, and a "no" to a prompt that resumes the game, and a save completed) | 243 item15.voc |
| skill chosen | its voice: PIECE OF CAKE 227 PIECE02.voc, LET'S ROCK 195 letsrk03.voc, COME GET SOME 107 getsom1a.voc, DAMN I'M GOOD 226 IMGOOD12.voc; the new game starts only when the voice has ended |

**New game** [static]: the episode row gives the episode (E1..E4; USER MAP
opens the user map list); the skill row k gives skill k + 1 (1..4), and
DAMN I'M GOOD turns monster respawn on. NEW GAME in a running single
player game first asks "ABORT this game?".

**Pausing** [static]: in single player the menus pause the game (the
frame stays, 1.2); in multiplayer play goes on under them. Saving from the
in-game menu returns to play and shows the quote GAME SAVED.

**Music**: `duke-audio.md` (the theme from the 3D Realms screen through the
title and the title-time menus; the menus do not change the music in play;
the end-of-level and totals screens play the effect 249 bonus.voc, not a
song) [static].

## 4. Texts

Texts are given as the original shows them [static]. The big font shows
them in capitals; the small font as written.

### 4.1 Menus

Main: NEW GAME, OPTIONS, LOAD GAME, HELP, CREDITS, QUIT; in a game: NEW
GAME, SAVE GAME, LOAD GAME, OPTIONS, " HELP", QUIT TO TITLE, QUIT GAME.
Titles: SELECT AN EPISODE, SELECT A USER MAP, SELECT SKILL, OPTIONS, GAME
OPTIONS, SOUNDS, VIDEO SETTINGS, INPUT SETTINGS, ADULT MODE, LOAD GAME,
SAVE GAME, CREDITS, MAP ERROR. Options rows: GAME OPTIONS, SOUND OPTIONS,
VIDEO SETTINGS, INPUT SETTINGS, PARENTAL LOCK. Sound rows: SOUND, MUSIC,
SOUND VOLUME, MUSIC VOLUME, DUKE TALK, AMBIENCE, FLIP STEREO; values ON,
OFF. Multiplayer rows: GAME TYPE, EPISODE n, LEVEL n, MONSTERS, MARKERS,
FR. FIRE, USER MAP, START GAME; values DUKEMATCH (SPAWN), DUKEMATCH (NO
SPAWN), COOPERATIVE PLAY, NONE, ON, OFF. Slots: EMPTY, `GAME n`,
`PLAYERS: n`, `EPISODE: e / LEVEL: l / SKILL: s`. Prompts: `LOAD game:`,
`OVERWRITE previous SAVED game?`, `ABORT this game?`, `Are you sure you
want to quit?`, `Quit to Title?`, `(Y/N)`. Busy and status: ENTERING,
ENTERING USER MAP, LOADING..., GAME PAUSED, GAME SAVED (a quote). [static]

### 4.2 Skills and episodes

From `USER.CON` [data], upper-cased by the game's CON reader [static]:

| Id | Episode | Skill |
|---:|---|---|
| 0 | L.A. MELTDOWN | PIECE OF CAKE |
| 1 | LUNAR APOCALYPSE | LET'S ROCK |
| 2 | SHRAPNEL CITY | COME GET SOME |
| 3 | THE BIRTH | DAMN I'M GOOD |

Every character of these is in the big font [data]. The loose `GAME.CON`,
`DEFS.CON` and `USER.CON` equal the GRP's copies [data].

### 4.3 Level names, par and 3D Realms times

`definelevelname` in `USER.CON` gives per level its file, the par time,
the 3D Realms time and the name (upper-cased, at most 32 characters; the
longest is 19) [data]. The game turns each time field `ab:cd` into ticks
by digit arithmetic, ((a x 10 + b) x 60 + (c x 10 + d)) x 26, with
character codes less 48 even where the field holds letters [static]; the
shown values below follow from that [data] (`m:ss` of ticks / 26; the
end-of-level screen pads the minutes, 1.6):

| Level | Name | Par | 3D Realms | | Level | Name | Par | 3D Realms |
|---|---|---|---|---|---|---|---|---|
| E1L1 | HOLLYWOOD HOLOCAUST | 1:45 | 0:53 | | E3L1 | RAW MEAT | 2:30 | 1:11 |
| E1L2 | RED LIGHT DISTRICT | 5:10 | 3:21 | | E3L2 | BANK ROLL | 4:45 | 2:18 |
| E1L3 | DEATH ROW | 5:35 | 3:41 | | E3L3 | FLOOD ZONE | 3:00 | 1:57 |
| E1L4 | TOXIC DUMP | 7:20 | 4:40 | | E3L4 | L.A. RUMBLE | 3:15 | 1:46 |
| E1L5 | THE ABYSS | 9:10 | 5:00 | | E3L5 | MOVIE SET | 2:30 | 1:04 |
| E1L6 | LAUNCH FACILITY | 5:15 | 2:58 | | E3L6 | RABID TRANSIT | 3:30 | 1:30 |
| E1L7 | FACES OF DEATH | 0:00 | 0:00 | | E3L7 | FAHRENHEIT | 2:00 | 0:55 |
| E1L8 | USER MAP (the user map slot) | 100:39 (field `99:99`) | 100:39 | | E3L8 | HOTEL HELL | 2:15 | 1:09 |
| E1L9 | VOID ZONE | 12:48 | 16:32 | | E3L9 | STADIUM | 2:45 | 1:17 |
| E1L10 | ROACH CONDO | 40:40 (field `0T:HX`) | 11:38 | | E3L10 | TIER DROPS | 0:45 | 0:10 |
| E1L11 | ANTIPROFIT | 9:07 (field `08:67`) | 53:09 | | E3L11 | FREEWAY | 2:00 | 1:07 |
| E2L1 | SPACEPORT | 2:30 | 1:19 | | E4L1 | IT'S IMPOSSIBLE | 3:04 | 1:32 |
| E2L2 | INCUBATOR | 2:30 | 1:26 | | E4L2 | DUKE-BURGER | 4:00 | 2:00 |
| E2L3 | WARP FACTOR | 5:00 | 2:26 | | E4L3 | SHOP-N-BAG | 3:30 | 1:45 |
| E2L4 | FUSION STATION | 4:30 | 2:14 | | E4L4 | BABE LAND | 6:32 | 3:16 |
| E2L5 | OCCUPIED TERRITORY | 3:00 | 1:26 | | E4L5 | PIGSTY | 2:02 | 1:01 |
| E2L6 | TIBERIUS STATION | 2:30 | 1:04 | | E4L6 | GOING POSTAL | 3:04 | 1:52 |
| E2L7 | LUNAR REACTOR | 4:45 | 2:15 | | E4L7 | XXX-STACY | 1:24 | 0:42 |
| E2L8 | DARK SIDE | 11:30 | 4:59 | | E4L8 | CRITICAL MASS | 3:18 | 1:59 |
| E2L9 | OVERLORD | 5:00 | 2:26 | | E4L9 | DERELICT | 5:02 | 2:51 |
| E2L10 | SPIN CYCLE | 3:00 | 1:19 | | E4L10 | THE QUEEN | 10:50 | 5:25 |
| E2L11 | LUNATIC FRINGE | 3:00 | 0:52 | | E4L11 | AREA 51 | 4:20 | 2:10 |

The CON names 44 levels; the maps of 41 are in the data, all but E1L9,
E1L10 and E1L11 (VOID ZONE, ROACH CONDO, ANTIPROFIT) [data]. The slot E1L8
is named USER MAP and its times are `99:99` [data]; a user map plays in
that slot, and the end-of-level screen then shows those times [static].
The multiplayer menu offers E1 levels 1..7 [static].

### 4.4 End-of-level labels

COMPLETED; `Your Time:`; `Par Time:`; `3D Realms' Time:`; `Your Best
Time:` (`New Best Time:`, `Previous Best:`, `None`); `Enemies Killed:`;
`Enemies Left:`; `N/A`; `Secrets Found:`; `Secrets Missed:`; PRESS ANY KEY
TO CONTINUE (1.6) [static]. Dukematch totals: MULTIPLAYER TOTALS, NAME,
KILLS, DEATHS, PRESS ANY KEY TO CONTINUE (1.8) [static].

### 4.5 Message lines

The quotes are game data, not part of the UI section: 125 `definequote`
texts in `USER.CON` (ids 0..124), at most 37 characters (3 over 31, none
over 40), in capitals except 5 (`Press F1 for Help` and four placeholders
`<Please Leave Blank>` that the game fills at run time: the kill quotes
115 and 116, `KILLED BY <name>` / `KILLED <name>`, and 122, `GAME SAVED`
and the multiplayer save and load lines) [data]. Which quotes the game
fills, and with what, is the code's [static]. The game skips the spaces
after the id [static]; every character used is in the small font [data].
The widest is 304 pixels wide (1.9) [data]. **Proposal**: the game passes
each line's text to the front end as Blood and Shadow Warrior do
(`blood-view.md` 5.7).

## 5. Filling the UI section

What each slot of the format (version 2, `n64-ui.md` 6) takes from Duke,
as far as the format can carry it; gaps are numbered D1.. in section 6.
Positions on the 1:1 top layer are the original's y x 1.2, rounded (the
glyphs are then 1 / 1.2 of the original's height, as for Shadow Warrior).

### 5.1 Fonts

**Proposal** (cook): three fonts built as new glyph tiles past the last
tile of the data's ART (0..5119 [data]; the game names no tile above 4943
[static]; the save pictures and the cutscene frame are the game's last
five tile numbers, far above):

| Format font | Glyph tiles | Glyph 0 (space) | Glyphs 1..94 | Glyph 95 | Spacing | Line height | Cell |
|---|---|---|---|---|---|---|---|
| 0 small | 5125..5220 | blank, 5 wide | copies of 2822..2915; widths as section 2 except the digits: width 8 (the advance) | none | 0 | 8 | 10 |
| 1 big | 5221..5316 | blank, 5 wide | `A`-`Z` and `a`-`z`: copies of 2940..2965; `0`-`9`: 2930..2939; `- . , ! ? ; : '`: their tiles; every other character a blank 5 wide | none | 0 | 15 | 14 |
| 2 mini | 5317..5412 | blank, 5 wide | copies of 3072 + c - 33, `a`-`z` copies of `A`-`Z`; width 4 each | none | 0 | 6 | 4 |

A blank is a transparent tile of that width. The small font's tile before
`!` (2821) is not blank (8 x 10) [data], so the font cannot be used in
place. The digits' width 8 is narrower than their 9-pixel tiles (and wider
than the 6-pixel `1`): the next glyph overlaps a digit's last column, as
in the original (D13). With blanks for every glyphless big-font character
no string needs the SKIPS flag. The format's centring (width / 2) puts a
big-font text of n glyphs (n / 2 - 5) pixels left of where the original
starts it (section 2): 1.5 right of it for NEW GAME (n 7), 2.5 left for
SELECT AN EPISODE (n 15) [data]; accepted.

### 5.2 Pictures

| Id | Tile | x, y | Shade | Pal | Layer | Stat | Zoom | Source |
|---|---|---|---|---|---|---:|---|---|
| 0 TITLE | cook-built 5413 (Proposal below) | 0, 0 | 0 | 0 | 0 view | 90 (2 + 8 + 16 + 64) | 65536 | 1.1 |
| 1 MENU | 2456 | 0, 0 | 16 | 0 | 0 view | 90 | 65536 | the original's tiled background is D5; 2456 is its own menu picture (load, save, totals) |
| 2 BANNER | 2457 | 160, 19 | 16 | 0 | 0 view | 10 (2 + 8) | 65536 | 1.2 |
| 3 DIM | -1 | | | | | | | the original does not darken the game under its menus |
| 4 HEADER | 2499 | 160, 28 | 0 | 0 | 0 view | 10 | 65536 | main menu logo; the seal 2503 is D4 |
| 5 CURSOR | cook-built 5414..5420 (copies of 2813..2819 with `picanm` 6 extra frames, forward, speed 3), flags ANIMATED | -21, 8 | 4 | 0 | 1 top | 10 | 65536 | 1.3 left-aligned form; the centred lists' two symbols are D3 |
| 6 LOADING | 3281 | 160, 100 | 0 | 0 | 0 view | 74 (2 + 8 + 64) | 65536 | 1.5 |
| 7 STATS | 3240 | 0, 0 | 0 | 0 | 0 view | 90 | 65536 | 1.6; E2's 3245 is D6 |
| 8 FIGURE | sequences below | 199, 31 | 0 | 0 | 0 view | 90 | 65536 | 1.6 |

`picanm` speed 3 gives frame (clock >> 3), the original's rate [static].

**Proposal** (cook): TITLE is tile 2493 with the three logo pieces drawn
on it at their final zooms (1.1: 2497 at 60 / 64 centred (160, 104), 2498
at 30 / 32 centred (160, 129), 2502 at 30 / 32 centred (160, 151)), its
colours mapped to the nearest colours of the game palette: the title
palette's colours used there are off by up to 53 (sum of squares of 6-bit
components) [data] (D2). The figure's "no frame" is a cook-built copy of
3240's region at (199, 31), 121 x 152, tile 5421.

### 5.3 Styles

| Id | Font | Shade | Pal | Flags | Source |
|---|---|---|---|---|---|
| 0 BANNER | 1 big | 0 | 0 | 0 | 1.4 |
| 1 ITEM | 1 big | 0 | 0 | 0 | 1.4 |
| 2 SELECT | 1 big | 0 | 0 | 0 | the original does not change the row (1.3) |
| 3 OFF | 1 big | 0 | 1 | 0 | 1.4 |
| 4 DETAIL | 0 small | 0 | 0 | 0 | slot details (1.4) |
| 5 BUSY | 1 big | 0 | 0 | 0 | LOADING... (1.5) |
| 6 PROMPT | 0 small | 16 | 0 | **Proposal**: blink (4), shift 6, as Blood | the end-of-level prompt (1.6) |
| 7 MESSAGE | 0 small | (per line: 0) | (per line: 0) | 0 | 1.9 |
| 8 LIST_ITEM | 1 big | 0 | 0 | 0 | 1.4 |
| 9 LIST_SELECT | 1 big | 0 | 0 | 0 | 1.3 |
| 10 LIST_OFF | 1 big | 0 | 1 | 0 | 1.4 |
| 11 SUBTITLE | 0 small | 0 | 0 | 0 | unused (no subtitles) |
| 12 HEADLINE | 1 big | 0 | 0 | 0 | the end screen's level name and COMPLETED |
| 13 TEXT | 0 small | 0 | 0 | 0 | the end screen's rows |

### 5.4 Layout

| Id | Name | Value | Source |
|---:|---|---:|---|
| 0 | PROMPT_Y | 230 | **Proposal**: the end-of-level prompt's y 192; the original's title has no prompt |
| 1 | BANNER_Y | 14 | title glyph top 12 |
| 2 | BANNER_W | 250 | **Proposal**: inside the 256-wide bar; every title of 4.1 fits (widest SELECT AN EPISODE 186) [data] |
| 3 | ITEM_X | 160 | centred lists |
| 4 | ITEM_Y | 66 | main menu glyph top 55 |
| 5 | ITEM_STEP | 19 | 16 |
| 6 | ITEM_ROWS | 7 | the in-game root has 7 rows |
| 7 | OPT_LABEL_X | 40 | the sound menu (1.4) |
| 8 | OPT_VALUE_X | 280 | **Proposal**: the original's values start at x 240, left-aligned (menu flag VALUES_LEFT below) |
| 9 | SLOT_Y | 58 | slot names y 48 |
| 10 | SLOT_STEP | 14 | 12 |
| 11 | SLOT_NUM_X | 207 | the original shows no slot numbers; the cursor's x (D14) |
| 12 | SLOT_TEXT_X | 224 | 1.4 |
| 13 | SLOT_DETAIL_DY | 8 | the original shows the details for the cursor's slot only, below the picture (D14) |
| 14 | NOTE_Y | 112 | **Proposal**: the busy line's place |
| 15 | STAT_Y | 82 | first row y 68 |
| 16 | STAT_STEP | 12 | 10 |
| 17 | STAT_LABEL_X | 10 | 1.6 |
| 18 | STAT_VALUE_X | 151 | the original's values are left-aligned there (lines, 5.6) |
| 19 | STAT_PROMPT_Y | 230 | y 192 |
| 20 | BUSY_Y | 112 | LOADING... glyph top 93 |
| 21 | MSG_X | 160 | centred (MSG_ALIGN 1) |
| 22 | MSG_Y | 0 | y 0 |
| 23 | MSG_LINES | 1 | the newest replaces the last |
| 24 | MSG_TIME | 396 | 99 ticks |
| 25 | MSG_SHADE_TOP | 0 | no fading by shade |
| 26 | MSG_SHADE_STEP | 0 | |
| 27 | MSG_SHADE_SPREAD | 0 | |
| 28 | TITLE_Y | -1 | the picture names the game |
| 29 | MSG_ALIGN | 1 | 1.9 |
| 30 | LOGO_CUT | the cutscene section's row of `LOGO.ANM` | 1.1; the 3D Realms screen is D1 |
| 31 | LOGO_TIME | its length | |
| 32 | FIGURE_IDLE | 0 | sequence 0 |
| 33 | FIGURE_MOVES | 1 | sequences 1..4 |
| 34 | FIGURE_MOVE_COUNT | 4 | one per speech (D9) |

### 5.5 Strings

The original's text where it has one [static]; "P" marks this project's
proposal in the original's style.

| Id | Text | Id | Text | Id | Text |
|---:|---|---:|---|---:|---|
| 0 PRESS_START | PRESS START (P) | 11 EMPTY | EMPTY | 22 TURN | TURN SPEED (P) |
| 1 MAIN | none: header picture; P: MAIN MENU | 12 DAMAGED | DAMAGED (P) | 23 LOOK | LOOK SPEED (P) |
| 2 NEW_GAME | NEW GAME | 13 NO_MEDIUM | NO SAVE MEDIUM (P) | 24 STANDARD | STANDARD (P) |
| 3 LOAD_GAME | LOAD GAME | 14 SAVING | SAVING... (P) | 25 SWAPPED | SWAPPED (P) |
| 4 SAVE_GAME | SAVE GAME | 15 LOADING | LOADING... | 26 KILLS | Enemies Killed: |
| 5 OPTIONS | OPTIONS | 16 SAVED | GAME SAVED | 27 SECRETS | Secrets Found: |
| 6 RESUME | RESUME (P); the original's back | 17 SAVE_FAILED | SAVE FAILED (P) | 28 TIME | Your Time: |
| 7 QUIT | QUIT TO TITLE | 18 LOAD_FAILED | LOAD FAILED (P) | 29, 30 | unused |
| 8 EPISODE | SELECT AN EPISODE | 19 FX | SOUND VOLUME | 31 OF | ` / ` (P: the original prints separate rows, D8) |
| 9 SKILL | SELECT SKILL | 20 MUSIC | MUSIC VOLUME | 71 TITLE | DUKE NUKEM 3D (not drawn) |
| 10 PAUSED | GAME PAUSED | 21 CONTROLS | CONTROLS (P; the original: INPUT SETTINGS) | 72 OTHER_CART | OTHER CART (P) |

Multiplayer (32..70), where the original has a text: MODE GAME TYPE; COOP
COOPERATIVE PLAY; BLOODBATH DUKEMATCH (SPAWN); NO_RESPAWN DUKEMATCH (NO
SPAWN); MAP LEVEL; MONSTERS MONSTERS; NONE NONE; MARKERS MARKERS; FF FR.
FIRE; ON ON; OFF OFF; START START GAME; MATCH_OVER MULTIPLAYER TOTALS;
FRAGS KILLS; DEATHS DEATHS; AGAIN PRESS ANY KEY TO CONTINUE (P, with the
format's two choices: START: AGAIN   B: QUIT). MULTIPLAYER: the original's
banner is the player's name; P MULTIPLAYER. The rest (PLAYERS, RESPAWN,
WEAPONS, ITEMS, PERMANENT, SPAWN, RANDOM, NEAR_WEAPONS, AWAY, KEYS, LOST,
KEPT, SHARED, PLAYER, READY, NO_PAD, RED, BLUE, TIME_LIMIT, FRAG_LIMIT,
MINUTES, 73..92) have no counterpart: P, the same words in capitals.

Version 2 strings: 93 COMPLETED COMPLETED; 94 BEST_TIME `3D Realms'
Time:`; 95 PAR_TIME `Par Time:`; 96 ENTERING ENTERING; 97 CONTINUE PRESS
ANY KEY TO CONTINUE; 98 TIME_SEP `:` (the original prints no spaces
around it, D8).

Strings in BANNER, ITEM and their list styles are big-font texts; the
format's check (every character has a glyph in ITEM's font) passes with
the blanks of 5.1. Cart id 0 (one cart).

### 5.6 Version 2 tables

**Menus** (`n64-ui.md` 6.2; styles LIST_ITEM, LIST_SELECT, LIST_OFF,
SUBTITLE; positions on the top layer):

| Screen | Header | Cursor | Flags | x, y, step, value x |
|---|---|---|---|---|
| 1 MAIN | 4 HEADER | 5 | PLACED | 160, 66, 19, - |
| 7 PAUSE | 4 HEADER (the original's in-game logo is 4 lower, D4) | 5 | PLACED | 160, 66, 19, - |
| 2 EPISODE | -1 (banner) | 5 | PLACED | 160, 58, 24, - |
| 3 SKILL | -1 | 5 | PLACED | 160, 70, 23, - |
| 6 OPTIONS | -1 | 5 | PLACED, LEFT, VALUES_LEFT | 40, 46, 19, 240 |
| 4 LOAD, 5 SAVE | -1 | 5 | | layout |
| 9 MP, 13 NET_PAUSE | -1 | 5 | PLACED, LEFT, VALUES_LEFT | 36, 43, 19, 150 |
| others | -1 | 5 | | layout |

With the centred lists the one cursor sits 21 left of the row's text,
not at x 50 (D3).

**Names** (6.3): none needed for titles (the game's names are the CON's,
4.2, 4.3); one kind 2 record per level giving its best (the 3D Realms
time) and par in seconds as table 4.3 shows them (ticks / 26, rounded
down): E1L1 best 53, par 105, ..., E1L8 6039 and 6039 (Proposal: no
times for E1L8, the user map slot, and E1L7, whose times are 0:00).

**Sounds** (6.4): 0 MOVE 0 kickhit.voc; 1 CHOOSE 2 bulithit.voc; 2 BACK
243 item15.voc; 3 CLOSE none (the original plays only item15.voc when the
menus close); 4..7 the skill voices 227 PIECE02.voc, 195 letsrk03.voc,
107 getsom1a.voc, 226 IMGOOD12.voc; 12..15 the exit moves' cues 195
letsrk03.voc, 196 ready2a.voc, 197 ripem08.voc, 199 rockin02.voc
(shotgnck.voc, which the original plays with each, is D9). Pitch ranges
and levels: `duke-audio.md`.

**Lines** (6.5), style, alignment, x, y on the top layer:

| Screen | Style | Align | Field | x, y | Label |
|---|---|---|---|---|---|
| 0 loading | 1 ITEM (big) | centred | none | 160, 94 | 96 ENTERING |
| 0 loading | 1 ITEM | centred | 1 level title | 160, 122 | none |
| 1 end | 12 HEADLINE | centred | 1 level title | 160, 2 | none |
| 1 end | 12 HEADLINE | centred | none | 160, 22 | 93 COMPLETED |
| 1 end | 13 TEXT | left | 2 play time | 10, 82 | 28 TIME (value at x 151: D8) |
| 1 end | 13 TEXT | left | 4 par | 10, 94 | 95 PAR_TIME |
| 1 end | 13 TEXT | left | 3 best | 10, 106 | 94 BEST_TIME |
| 1 end | 13 TEXT | left | 6 kills | 10, 136 | 26 KILLS |
| 1 end | 13 TEXT | left | 5 secrets | 10, 166 | 27 SECRETS |
| 1 end | 6 PROMPT | centred | none | 160, 230 | 97 CONTINUE |

**Sequences and frames** (6.6), clock units: 0 idle: 5421 32, 3241 32,
3242 32, 3241 32; moves 1..4: 5421 80, 3243 32, 3244 32, 3243 32, 5421
144 (320 in all), cue frame 1 (3243), cue sounds 12, 13, 14, 15 (one per
move).

### 5.7 Run-time names (`b64_ui`)

Episodes, skills and level titles come from the game at run time (4.2,
4.3), already upper-cased by the game's CON reader [static]. The episode
list shows the four episodes; USER MAP has no counterpart [static].

## 6. What the format lacks for Duke

| # | Need | Original | Workaround in 5 |
|---|---|---|---|
| D1 | a logo sequence of several rows: an animation (`LOGO.ANM`, with sound cues) and then a still in its own palette (2492, up to 840 clock units) | 1.1 | LOGO_CUT = `LOGO.ANM` only |
| D2 | a title picture in its own palette, with pieces zooming in at set clocks and sounds | 1.1 | a cook-built still in the game palette (5.2) |
| D3 | two cursor pictures at fixed x 50 and 270 beside centred rows, the right one turning the other way; a cursor whose shade pulses (-4..12, period 128) | 1.3 | one cursor 21 left of the row text, shade 4 |
| D4 | a second header picture with a pulsing shade (the seal 2503 at (260, 36)); a header y per screen (main 28, in-game 32) | 1.2 | header 2499 only, at 28 |
| D5 | a picture repeated over the screen (title-time menus: 1141 at shade 8) | 1.2 | MENU = 2456 at shade 16 |
| D6 | per-episode end-screen picture and figure frames (E2: 3245..3249) | 1.6 | E1's for every episode |
| D7 | the end screen's timed reveal (rows at clocks 181..601 with sounds; a first press reveals, a second exits; presses ignored before 120) and 249 bonus.voc at its start | 1.6 | everything at once; the first press plays the move |
| D8 | the end screen's values as the original prints them: `mm:ss` zero-padded to a common width, play time in 26-tick seconds, kills and secrets as two rows each (found / left or missed, `N/A` at the last skill), values left-aligned at a value x, the reference's best-time row | 1.6 | label / value rows, `a / b`, `m : ss` |
| D9 | two cue sounds on one frame (shotgnck.voc with the picked speech) | 1.6 | the speech only |
| D10 | a message line's translucent end (last 3 ticks); the kill quotes' priority; the chat list (4 lines, bottom-up, translucent end, sliding) | 1.9 | none; chat as for SW (G15, not now) |
| D11 | a sound when the menus open, from a cycle of 17; no choose sound on the skill row | 3 | none; CHOOSE then the voice |
| D12 | episode-end sequences: stills until a key (3292, 3293), the animated E1 victory scene in its own palette, a text screen in the big font, cutscene stills (`RADLOGO.ANM`, `DUKETEAM.ANM`), voice lines in turn | 1.7 | cutscene section rows for the animations (`duke-audio.md`); the rest none |
| D13 | a glyph advance different from the glyph tile's width (small-font digits 8) | 2 | the width table holds the advance (5.1), if the cook allows it; else cook-built 8-wide digit copies (the `1` padded, the others cropped by a column) |
| D14 | the save screen: 10 named slots, the picture of the saved view, the details of the cursor's slot below it, yes / no prompts, typed names | 1.4 | the format's slot list (as Shadow Warrior's G10, not now) |
| D15 | menus with values in another font (multiplayer: big labels, small values); sliders drawn as pictures | 1.4 | values in the list font; numbers for volumes |
| D16 | help and credits pages (full-screen pictures paged with left / right) | 1.4 | none |
| D17 | the dukematch totals table: mini font with a fixed advance, its columns and pals, the logo and seal | 1.8 | the format's MATCH_END screen |
| D18 | palette fades to and from black around screens | 1.1, 1.5, 1.6 | cuts |

## 7. Options the original has

The reference's options are PC settings [static]: game options (crosshair,
level stats, status bar size, mouse aiming, invert mouse, mouse aiming
type, auto-aiming, run key style, auto weapon switch, screen size, detail,
shadows, screen tilting, record demo, startup window: the reference's own
list), sound (sound, music, sound volume, music volume, Duke talk,
ambience, flip stereo), video settings, input settings (keys, mouse,
controller), and the parental lock (adult mode on or off, a password).
Those with a counterpart on the cart: SOUND VOLUME and MUSIC VOLUME
(the format's EFFECTS VOLUME and MUSIC VOLUME, 0..15: the original's
sliders have 16 positions) and CROSSHAIR [static]. The parental lock
changes game content (wall pictures, the (a) parts of 1.7) and has no
cart option (open point 3).

## 8. Proposal summary for the clean side

Section 5 makes a version 2 UI section the current format accepts, with
the cook building the three fonts (5.1), the title still and the cursor
copies (5.2). The look's biggest differences from the original are D2
(the animated title), D3 (the two spinning symbols) and D7 / D8 (the
end-of-level count with its sounds); D1, D5 and D12 decide how much of
the program-start and episode-end flow the cart shows. D13 is a cook
check, not a format change.

## 9. Picture fixtures

`$B64_WORK/fixtures/duke/ui/<picture>.png` (8-bit indexed, the palette
the game showed, before fades) with a `.ui` text beside each (the screen,
its arguments, the frame size, `totalclock`, the game mode, the menu and
cursor, episode, level, skill), and `$B64_WORK/fixtures/duke/manifest/
ui.json` (oracle build and binary hash, patch hashes, the jobs, the data's
hash, every file's size and SHA-256): 68 pictures, 136 files. Made by
`test/oracle/duke/ui.py pics` with the job commands `uipic` and `uiseq` of
patch `test/oracle/patches/duke/0060-duke-oracle-ui.patch` on the oracle's
0001-0004: each screen drawn by the game's own front-end functions; the
title, end-of-level, totals and episode-end screens run by the game's own
functions with the oracle setting the clock at each pass of their loops
(the event hook of 0001). Two runs give the same 136 files byte for byte.
`ui.py check` repeats the pixel checks this document's `[oracle]` positions
rest on.

| Pictures (`-320x200` and `-640x480` unless marked) | Screen |
|---|---|
| title-logo, title-0, -150, -235, -300, -400, -979 | the 3D Realms screen and the title at those clocks |
| menu-main-0, menu-episode-0, menu-skill-1, menu-options-0, menu-sound-0, menu-load-0 (no saves), menu-quit, menu-help-0, menu-credits-0 | the menus with no game, clock 0 |
| loading-1-1, loading-2-1, loading-4-1 | the loading screens of E1L1, E2L1, E4L1 |
| pause-main-0, paused, message-72 | E1L1 after 100 ticks (god mode): the in-game menu over the frame, the pause line, quote 72 (YELLOW ACCESS CARD REQUIRED) |
| bonus-0, -200, -260, -400, -440, -620, -e80, -e112 (640 x 480); bonus-620, bonus-e80 (320 x 200) | E1L1's end-of-level screen at those clocks (eN: N units into the exit) |
| bonus-e2-620 (640 x 480) | E2L1's |
| totals-0 (640 x 480) | a two-player dukematch end of E1L1 after 100 ticks |
| end1-0, end2-0, end4-0 | the episode-end stills with the parental lock on |
| victory-0, -500, -800 | E1's victory scene at those clocks |

Not taken: the cutscenes' frames (how many each draws, 1.7), E3's end (it
plays `RADLOGO.ANM` even with the lock on), the second help page and the
other credits pages, a load or save screen with saves, the multiplayer
menu, the reference's game options list, and the screens' fades.

## 10. Open points

1. The pictures section 9 lists as not taken.
2. Demos: the Atomic demos are refused by the game reference (1.1 step 4).
   Whether the cart plays them behind the menus (as the 1996 game did) is
   a game-side question for D30; the format has no attract mode.
3. The parental lock: the cart has no such option; Proposal: adult mode
   (the original's default), so the (a) parts of 1.7 play.
4. The best-time row (1.6) is the reference's own addition and needs a
   per-map store; Proposal: left out.
5. Help, credits (D16), user maps and the PC options have no place in the
   shared front end; Proposal: left out.
6. The held-direction repeat of the menus is the input library's (3).

**Main's ruling (2026-12-06):** every Proposal in this section is accepted
as written (no demos; adult mode the default, as the original; help,
credits, user maps and PC options left out). Gaps D1-D18 are closed
generically in the one front end where they matter, as SW's G-list was;
the menu labels follow D29.
